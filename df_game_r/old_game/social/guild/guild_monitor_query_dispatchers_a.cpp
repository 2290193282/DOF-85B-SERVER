#include "old_game/social/guild/guild_monitor_query_dispatchers_a.h"

#include <cstddef>
#include <cstring>
#include <stdint.h>

#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "old_game/social/guild/guild_member_legacy_identity.h"
#include "old_game/social/guild/guild_member_packet_runtime.h"
#include "old_game/social/guild/guild_info_create_notification_protocol.h"
#include "old_game/social/guild/guild_monitor_state_dispatchers_a.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_guard.h"

namespace {

// Every response handled in this unit starts with the ten-byte Monitor
// PacketHeader, then its four-byte routing uid and the recipient character
// number.  The raw dispatchers compare m_uCharID at +0x0e, not the routing uid
// at +0x0a.
#pragma pack(push, 1)
struct GuildMonitorRecipientPrefix {
    PacketHeader header;          // +0x00
    uint32_t routing_uid;         // +0x0a
    uint32_t charac_no;           // +0x0e, recv->m_uCharID
};

struct GuildMonitorGuildPrefix {
    GuildMonitorRecipientPrefix recipient;
    uint32_t guild_key;           // +0x12, recv->m_uGuildKey
};

// Packet_Monitor_Call_Guild_Members return prefix.  Member data starts at
// +0x34.  The DNF12 client path accepts only identity-bearing 0x43-byte
// records; the legacy 0x3f provider form remains a deployment blocker.
struct GuildMembersReplyPrefix {
    GuildMonitorGuildPrefix target;
    char guild_name[23];          // +0x16
    uint8_t member_count;         // +0x2d
    uint32_t member_list_cursor;  // +0x2e
    uint16_t member_list_page;    // +0x32
};

// Packet_Monitor_Notice_Guild_Char_Names return prefix.  The following wire
// tail has member_count fixed 30-byte names; unlike normal client strings the
// old sender copies all thirty bytes for every name.
struct GuildNamesReplyPrefix {
    GuildMonitorGuildPrefix target;
    uint8_t member_count;         // +0x16
};

// Packet_Monitor_Call_Guild_Info return prefix.  The response rows begin at
// +0x13 and are packed at the original 29-byte stride.
struct GuildInfoReplyPrefix {
    GuildMonitorRecipientPrefix recipient;
    uint8_t guild_count;          // +0x12
};

struct GuildInfoReplyRow {
    uint32_t guild_key;           // +0x00
    uint8_t guild_level;          // +0x04
    uint8_t guild_flag;           // +0x05
    char guild_name[23];          // +0x06
};

// Packet_Monitor_Notice_Guild_Info contains a live STGuildDBInfoOnly image
// at +0x16.  The one byte at +0xd3 is part of the Monitor record; the final
// text supplied to the client begins at +0xd4.
struct GuildInfoNoticeReplyPrefix {
    GuildMonitorGuildPrefix target;
    STGuildDBInfoOnly guild_info; // +0x16
    uint8_t reserved_d3;          // +0xd3
};
#pragma pack(pop)

// Official CDispatchServerPacket routes opcode 0x040a as one complete fixed
// 0x139-byte frame.  The bytes after the 0xd4 prefix are the bounded legacy
// extra-text buffer, not an open-ended packet tail.
const size_t kGuildInfoNoticePayloadSize = 0x0139u;

static_assert(sizeof(GuildMonitorRecipientPrefix) == 0x12u,
              "Guild Monitor recipient prefix changed");
static_assert(sizeof(GuildMonitorGuildPrefix) == 0x16u,
              "Guild Monitor guild prefix changed");
static_assert(offsetof(GuildMembersReplyPrefix, guild_name) == 0x16u &&
                  offsetof(GuildMembersReplyPrefix, member_count) == 0x2du &&
                  sizeof(GuildMembersReplyPrefix) == 0x34u,
              "Guild-members reply offsets changed");
static_assert(sizeof(GuildNamesReplyPrefix) == 0x17u,
              "Guild-names reply prefix changed");
static_assert(sizeof(GuildInfoReplyPrefix) == 0x13u &&
                  sizeof(GuildInfoReplyRow) == 0x1du,
              "Guild-info reply row ABI changed");
static_assert(offsetof(GuildInfoNoticeReplyPrefix, guild_info) == 0x16u &&
                  sizeof(GuildInfoNoticeReplyPrefix) == 0xd4u,
              "Guild-info notice prefix changed");

bool GetBoundedStringLength(const char* value,
                            size_t capacity,
                            int& length) {
    const void* const terminator = std::memchr(value, 0, capacity);
    if (terminator == 0) {
        return false;
    }
    length = static_cast<int>(
        static_cast<const char*>(terminator) - value);
    return true;
}

bool GetGuildMemberRecords(
    const char* payload,
    int payload_size,
    size_t prefix_size,
    uint8_t member_count,
    const GuildMemberRecordWithIdentity*& records) {
    if (payload == 0 || payload_size < 0 ||
        static_cast<size_t>(payload_size) < prefix_size) {
        return false;
    }
    const size_t record_bytes =
        static_cast<size_t>(member_count) *
        sizeof(GuildMemberRecordWithIdentity);
    if (static_cast<size_t>(payload_size) != prefix_size + record_bytes) {
        return false;
    }
    records = reinterpret_cast<const GuildMemberRecordWithIdentity*>(
        payload + prefix_size);
    return true;
}

}  // namespace

// IDA_EA: 0x84CA7E6
// IDA_NAME: _ZN29Inter_MonitorCallGuildMembers12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallGuildMembers::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallGuildMembers::dispatch_sig(CUser* user,
                                                 char* payload,
                                                 int payload_size) {
    if (user == 0 || !user->get_state() || payload == 0 ||
        payload_size < static_cast<int>(sizeof(GuildMembersReplyPrefix))) {
        return 0;
    }

    GuildMembersReplyPrefix* const reply =
        reinterpret_cast<GuildMembersReplyPrefix*>(payload);
    if (user->get_charac_no(-1) != static_cast<int>(reply->target.recipient.charac_no)) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildMembers::dispatch_sig(CUser*, char*, int)",
            0x24b9,
            "Inter_MonitorCallGuildMembers::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply->target.recipient.charac_no);
        return 0;
    }

    int guild_name_length = 0;
    const GuildMemberRecordWithIdentity* members = 0;
    int member_count = reply->member_count;
    if (!GetBoundedStringLength(reply->guild_name,
                                sizeof(reply->guild_name),
                                guild_name_length)) {
        return 0;
    }
    if (!GetGuildMemberRecords(payload,
                               payload_size,
                               sizeof(GuildMembersReplyPrefix),
                               reply->member_count,
                               members)) {
        // The deployed 2013 df_guild_r still answers with legacy 0x3f-byte
        // records (no member_charac_no); upgrade them in place instead of
        // dropping the roster.
        member_count = guild_legacy_identity::ResolveLegacyRecords(
            payload,
            payload_size,
            sizeof(GuildMembersReplyPrefix),
            reply->member_count,
            user,
            members);
        if (member_count < 0) {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorCallGuildMembers::dispatch_sig(CUser*, char*, int)",
                0x24bf,
                "Inter_MonitorCallGuildMembers::dispatch_sig() : malformed or legacy member record payload (size=%d count=%u; DNF12 requires member_charac_no)",
                payload_size,
                static_cast<unsigned int>(reply->member_count));
            return 0;
        }
    }

    PacketGuard packet;
    if (packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                          ENUM_CMDPACKET_GUILD_MEMER_LIST) == 0 ||
        packet.put_byte(1) == 0 ||
        packet.put_int(reply->target.guild_key) == 0 ||
        packet.put_int(guild_name_length) == 0 ||
        packet.put_str(reply->guild_name, guild_name_length) == 0 ||
        packet.put_int(reply->member_list_cursor) == 0 ||
        packet.put_short(reply->member_list_page) == 0 ||
        !FunctionGuildMember::MakePacketGuildMembersInfoWithIdentity(
            packet,
            static_cast<unsigned char>(member_count),
            members) ||
        packet.finalize(true) == 0) {
        return 0;
    }

    const GuildKeySync::Result key_sync =
        GuildKeySync::SynchronizeAuthoritativeNonZero(
            user,
            reply->target.recipient.charac_no,
            reply->target.guild_key,
            GuildKeySync::kSnapshotRepair);
    if (key_sync != GuildKeySync::kSynchronized) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildMembers::dispatch_sig(CUser*, char*, int)",
            0x24bf,
            "Inter_MonitorCallGuildMembers::dispatch_sig() : guild key sync rejected (cached=%u authoritative=%u result=%d)",
            static_cast<unsigned int>(user->get_charac_guildkey()),
            static_cast<unsigned int>(reply->target.guild_key),
            static_cast<int>(key_sync));
        return 0;
    }

    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EA77A / 0x84EA796 / 0x84EA7C6
// IDA_NAME: _ZN29Inter_MonitorCallGuildMembersC2Ev / D2Ev / D0Ev
Inter_MonitorCallGuildMembers::Inter_MonitorCallGuildMembers()
    : ISigDispatcher() {}
Inter_MonitorCallGuildMembers::~Inter_MonitorCallGuildMembers() {}

// IDA_EA: 0x84CAFCE
// IDA_NAME: _ZN29Inter_MonitorNoticeGuildNames12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeGuildNames::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeGuildNames::dispatch_sig(CUser* user,
                                                char* payload,
                                                int) {
    if (!user->get_state()) {
        return 0;
    }

    GuildNamesReplyPrefix* const reply =
        reinterpret_cast<GuildNamesReplyPrefix*>(payload);
    if (user->get_charac_no(-1) != static_cast<int>(reply->target.recipient.charac_no)) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorNoticeGuildNames::dispatch_sig(CUser*, char*, int)",
            0x255f,
            "Packet_Monitor_Notice_Guild_Char_Names::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply->target.recipient.charac_no);
        return 0;
    }

    if (user->get_charac_guildkey() != static_cast<int>(reply->target.guild_key)) {
        // This message names CallGuildMembers in the original binary, even
        // though it is emitted from the GuildNames dispatcher.
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorNoticeGuildNames::dispatch_sig(CUser*, char*, int)",
            0x2565,
            "Inter_MonitorCallGuildMembers::dispatch_sig() : pUser->get_charac_guildkey() != recv->m_uGuildKey");
        return 0;
    }

    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_GUILD_CHAR_NAMES);
    packet.put_byte(static_cast<unsigned char>(reply->member_count));
    const char* const member_names = payload + sizeof(GuildNamesReplyPrefix);
    for (int index = 0; index < static_cast<unsigned char>(reply->member_count);
         ++index) {
        packet.put_str(member_names + 30 * index, 30);
    }
    packet.finalize(true);
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EA922 / 0x84EA93E / 0x84EA96E
// IDA_NAME: _ZN29Inter_MonitorNoticeGuildNamesC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeGuildNames::Inter_MonitorNoticeGuildNames()
    : ISigDispatcher() {}
Inter_MonitorNoticeGuildNames::~Inter_MonitorNoticeGuildNames() {}

// IDA_EA: 0x84CC006
// IDA_NAME: _ZN26Inter_MonitorCallGuildInfo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallGuildInfo::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallGuildInfo::dispatch_sig(CUser* user,
                                             char* payload,
                                             int) {
    if (!user->get_state()) {
        return 0;
    }

    GuildInfoReplyPrefix* const reply =
        reinterpret_cast<GuildInfoReplyPrefix*>(payload);
    if (user->get_charac_no(-1) != static_cast<int>(reply->recipient.charac_no)) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildInfo::dispatch_sig(CUser*, char*, int)",
            0x26e4,
            "Inter_MonitorCallGuildInfo::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply->recipient.charac_no);
        return 0;
    }

    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_CMDPACKET, ENUM_CMDPACKET_GUILD_INFO);
    packet.put_byte(1);
    packet.put_byte(static_cast<unsigned char>(reply->guild_count));
    const GuildInfoReplyRow* const guilds =
        reinterpret_cast<const GuildInfoReplyRow*>(payload + sizeof(GuildInfoReplyPrefix));
    for (int index = 0; index < static_cast<unsigned char>(reply->guild_count);
         ++index) {
        const GuildInfoReplyRow& guild = guilds[index];
        packet.put_int(guild.guild_key);
        packet.put_byte(static_cast<unsigned char>(guild.guild_level));
        packet.put_byte(static_cast<unsigned char>(guild.guild_flag));
        const int guild_name_length = static_cast<int>(std::strlen(guild.guild_name));
        packet.put_int(guild_name_length);
        packet.put_str(guild.guild_name, guild_name_length);
    }
    packet.finalize(true);
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EA9F6 / 0x84EAA12 / 0x84EAA42
// IDA_NAME: _ZN26Inter_MonitorCallGuildInfoC2Ev / D2Ev / D0Ev
Inter_MonitorCallGuildInfo::Inter_MonitorCallGuildInfo()
    : ISigDispatcher() {}
Inter_MonitorCallGuildInfo::~Inter_MonitorCallGuildInfo() {}

// IDA_EA: 0x84CB726
// IDA_NAME: _ZN28Inter_MonitorNoticeGuildInfo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeGuildInfo::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeGuildInfo::dispatch_sig(CUser* user,
                                                char* payload,
                                                int payload_size) {
    if (!user || !payload || !user->get_state() ||
        payload_size != static_cast<int>(kGuildInfoNoticePayloadSize)) {
        return 0;
    }

    // SetGuildDBInfo keeps the original ABI and accepts a mutable
    // STGuildDBInfoOnly reference, so retain the monitor payload's mutable
    // view through the final authoritative-state commit.
    GuildInfoNoticeReplyPrefix* const reply =
        reinterpret_cast<GuildInfoNoticeReplyPrefix*>(payload);
    if (user->get_charac_no(-1) != static_cast<int>(reply->target.recipient.charac_no)) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorNoticeGuildInfo::dispatch_sig(CUser*, char*, int)",
            0x2613,
            "Inter_MonitorNoticeGuildInfo::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply->target.recipient.charac_no);
        return 0;
    }

    int guild_name_length = 0;
    int guild_extra_text_length = 0;
    int guild_tail_text_length = 0;
    const char* const guild_extra_text =
        payload + sizeof(GuildInfoNoticeReplyPrefix);
    const size_t guild_extra_text_capacity =
        static_cast<size_t>(payload_size) -
        sizeof(GuildInfoNoticeReplyPrefix);
    if (reply->guild_info.skill_count > 16u ||
        !GetBoundedStringLength(reply->guild_info.guild_name,
                                sizeof(reply->guild_info.guild_name),
                                guild_name_length) ||
        !GetBoundedStringLength(guild_extra_text,
                                guild_extra_text_capacity,
                                guild_extra_text_length) ||
        !GetBoundedStringLength(
            reinterpret_cast<const char*>(reply->guild_info.raw_a4),
            sizeof(reply->guild_info.raw_a4),
            guild_tail_text_length)) {
        return 0;
    }

    guild_notification::GuildInfo notification = {};
    notification.guild_name = reply->guild_info.guild_name;
    notification.guild_name_length =
        static_cast<size_t>(guild_name_length);
    notification.is_guild_master =
        user->get_charac_no(-1) ==
                static_cast<int>(reply->guild_info.guild_master_charac_no)
            ? 1u
            : 0u;
    notification.guild_level =
        static_cast<uint8_t>(reply->guild_info.guild_level);
    notification.guild_flag =
        (reply->guild_info.guild_flag & 2u) != 0u ? 1u : 0u;
    notification.guild_member_count = reply->guild_info.guild_member_count;
    notification.guild_create_right =
        static_cast<uint8_t>(user->get_guild_create_right());
    notification.guild_info_value_a =
        static_cast<int32_t>(reply->guild_info.raw_24);
    notification.guild_info_flag_a =
        static_cast<uint8_t>(reply->guild_info.raw_28);
    notification.guild_experience =
        static_cast<int32_t>(reply->guild_info.guild_experience);
    notification.guild_info_value_b = reply->guild_info.raw_42;
    for (int index = 0;
         index < static_cast<unsigned char>(reply->guild_info.skill_count);
         ++index) {
        const STGuildSkill& skill = reply->guild_info.skills[index];
        // The old body invokes getGuildMemberGrade twice in the condition.
        if (static_cast<unsigned char>(user->getGuildMemberGrade()) &&
            static_cast<unsigned char>(user->getGuildMemberGrade()) &&
            skill.skill_id > 199) {
            if (notification.guild_skill_count >=
                guild_notification::kMaximumGuildInfoSkills) {
                return 0;
            }
            guild_notification::GuildInfoSkill& projected_skill =
                notification.guild_skills[
                    notification.guild_skill_count++];
            projected_skill.skill_id = skill.skill_id;
            projected_skill.skill_level = skill.level;
        }
    }
    notification.guild_extra_text = guild_extra_text;
    notification.guild_extra_text_length =
        static_cast<size_t>(guild_extra_text_length);
    notification.power_side =
        static_cast<uint8_t>(reply->guild_info.power_side);
    notification.guild_info_flag_b =
        static_cast<uint8_t>(reply->guild_info.raw_9f);
    notification.guild_fund =
        static_cast<int32_t>(reply->guild_info.guild_fund);
    notification.guild_tail_text =
        reinterpret_cast<const char*>(reply->guild_info.raw_a4);
    notification.guild_tail_text_length =
        static_cast<size_t>(guild_tail_text_length);
    // DNF12 adds one LP string and one byte after the official 0828 fields.
    // The Taiwan Monitor reply has no authoritative provider for either; the
    // transport is exact, while this owner deliberately projects the safe
    // disabled state until a CN provider capture establishes the source.
    notification.target_added_text = 0;
    notification.target_added_text_length = 0u;
    notification.target_added_state_flag = 0u;

    PacketGuard packet;
    if (!guild_notification::BuildGuildInfoNotification(packet,
                                                          notification)) {
        return 0;
    }

    // CN12 HandleNotiGuildInfo resolves guild_name using the character's
    // current guild key. A full info reply can arrive before the separate
    // key transition. Publish the authoritative key first, and reject a
    // delayed snapshot belonging to another nonzero guild.
    if (reply->target.guild_key != 0u &&
        GuildKeySync::SynchronizeAuthoritativeNonZero(
            user, reply->target.recipient.charac_no,
            reply->target.guild_key, GuildKeySync::kSnapshotRepair) !=
            GuildKeySync::kSynchronized) {
        return 0;
    }
    // Commit the authoritative DB image only after every client field has
    // been prepared and finalized successfully.
    user->SetGuildDBInfo(reply->guild_info);
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EAA60 / 0x84EAA7C / 0x84EAAAC
// IDA_NAME: _ZN28Inter_MonitorNoticeGuildInfoC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeGuildInfo::Inter_MonitorNoticeGuildInfo()
    : ISigDispatcher() {}
Inter_MonitorNoticeGuildInfo::~Inter_MonitorNoticeGuildInfo() {}
