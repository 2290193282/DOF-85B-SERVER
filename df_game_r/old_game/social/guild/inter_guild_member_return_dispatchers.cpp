#include "old_game/social/guild/inter_guild_member_return_dispatchers.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <ctime>
#include <stdint.h>
#include <utility>
#include <vector>

#include "old_data/PVF/data/datamanager/server_parameter_script.h"
#include "common/manager/common_time_game_option_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/monitor_server_proxy_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/activity/schedule/fatigue_notification_protocol.h"
#include "old_game/social/party/party.h"
#include "old_game/social/guild/guild_authority_response_wire.h"
#include "old_game/social/guild/guild_member_legacy_identity.h"
#include "old_game/social/guild/guild_member_packet_runtime.h"
#include "old_game/social/guild/guild_member_info_notification_protocol.h"
#include "old_game/social/guild/guild_monitor_state_dispatchers_a.h"
#include "old_game/social/guild/guild_war_protocol.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"

namespace {

uint32_t ReadU32(const char* payload, int offset) {
    uint32_t value = 0;
    std::memcpy(&value, payload + offset, sizeof(value));
    return value;
}

uint16_t ReadU16(const char* payload, int offset) {
    uint16_t value = 0;
    std::memcpy(&value, payload + offset, sizeof(value));
    return value;
}

#pragma pack(push, 1)
struct MonitorSetSubGuildMasterReplyPayload {
    uint8_t server_packet_header[10];
    uint32_t result;                  // +0x0a
    uint32_t reserved_0e;             // +0x0e
    uint32_t requester_charac_no;     // +0x12
    uint8_t new_member_grade;         // +0x16
    char target_name[30];             // +0x17, NUL-terminated CP936
    uint8_t previous_member_grade;    // +0x35
    uint32_t target_charac_no;        // +0x36
};
#pragma pack(pop)

static_assert(sizeof(MonitorSetSubGuildMasterReplyPayload) == 0x3au &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload, result) ==
                      0x0au &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload,
                           requester_charac_no) == 0x12u &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload,
                           new_member_grade) == 0x16u &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload,
                           target_name) == 0x17u &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload,
                           previous_member_grade) == 0x35u &&
                  offsetof(MonitorSetSubGuildMasterReplyPayload,
                           target_charac_no) == 0x36u,
              "Set-sub-guild-master monitor reply ABI changed");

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

bool PutMemberRelationshipRecord(PacketGuard& packet, const char* record) {
    int member_name_length = 0;
    if (record == 0 ||
        !GetBoundedStringLength(record + 2, 30u, member_name_length)) {
        return false;
    }
    return packet.put_byte(static_cast<uint8_t>(record[0])) != 0 &&
           packet.put_byte(static_cast<uint8_t>(record[1])) != 0 &&
           packet.put_int(member_name_length) != 0 &&
           packet.put_str(record + 2, member_name_length) != 0 &&
           packet.put_byte(static_cast<uint8_t>(record[32])) != 0 &&
           packet.put_byte(static_cast<uint8_t>(record[33])) != 0 &&
           packet.put_int(static_cast<int>(ReadU32(record, 34))) != 0 &&
           packet.put_int(static_cast<int>(ReadU32(record, 38))) != 0;
}

bool PrepareMemberRelationshipListPacket(
    PacketGuard& packet,
    const Packet_Monitor_Call_Member_List& reply) {
    const char* const upper_member =
        reinterpret_cast<const char*>(reply.upper_member_record);
    const uint8_t member_count = reply.upper_member_record[42];
    if (member_count > 10u) {
        return false;
    }

    // Validate every fixed provider name before writing a partial client
    // response.  The monitor owns one upper-member row and at most ten
    // contiguous lower-member rows.
    int unused_name_length = 0;
    if (!GetBoundedStringLength(upper_member + 2, 30u,
                                unused_name_length)) {
        return false;
    }
    for (uint8_t index = 0; index < member_count; ++index) {
        const char* const member =
            reinterpret_cast<const char*>(reply.member_records[index]);
        if (!GetBoundedStringLength(member + 2, 30u,
                                    unused_name_length)) {
            return false;
        }
    }

    if (packet.put_header(1, ENUM_CMDPACKET_CALL_MEMER_LIST) == 0 ||
        packet.put_byte(1) == 0 ||
        !PutMemberRelationshipRecord(packet, upper_member) ||
        packet.put_byte(member_count) == 0) {
        return false;
    }
    for (uint8_t index = 0; index < member_count; ++index) {
        if (!PutMemberRelationshipRecord(
                packet,
                reinterpret_cast<const char*>(reply.member_records[index]))) {
            return false;
        }
    }
    return packet.finalize(true) != 0;
}

}  // namespace

// IDA_EA: 0x84CAA16
// IDA_NAME: _ZN33Inter_MonitorCallGuildMembersNext12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallGuildMembersNext::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallGuildMembersNext::dispatch_sig(CUser* user,
                                                     char* payload,
                                                     int payload_size) {
    const size_t prefix_size = 23u;
    if (user == 0 || !user->get_state() || payload == 0 ||
        payload_size < static_cast<int>(prefix_size)) {
        return 0;
    }
    if (user->get_charac_no(-1) != static_cast<int>(ReadU32(payload, 14))) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildMembersNext::dispatch_sig(CUser*, char*, int)",
            0x24E7,
            "Inter_MonitorCallGuildMembersNext::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1), ReadU32(payload, 14));
        return 0;
    }
    const uint8_t member_count = static_cast<uint8_t>(payload[22]);
    const GuildMemberRecordWithIdentity* members = 0;
    int resolved_count = member_count;
    if (!GetGuildMemberRecords(payload,
                               payload_size,
                               prefix_size,
                               member_count,
                               members)) {
        // The deployed 2013 df_guild_r still answers with legacy 0x3f-byte
        // records (no member_charac_no); upgrade them in place instead of
        // dropping the roster.
        resolved_count = guild_legacy_identity::ResolveLegacyRecords(
            payload,
            payload_size,
            prefix_size,
            member_count,
            user,
            members);
        if (resolved_count < 0) {
            LogManager::logFormat(
                1, "InterDispatcher.cpp",
                "virtual int Inter_MonitorCallGuildMembersNext::dispatch_sig(CUser*, char*, int)",
                0x24ED,
                "Inter_MonitorCallGuildMembersNext::dispatch_sig() : malformed or legacy member record payload (size=%d count=%u; DNF12 requires member_charac_no)",
                payload_size,
                static_cast<unsigned int>(member_count));
            return 0;
        }
    }

    const uint32_t authoritative_key = ReadU32(payload, 18);
    PacketGuard packet;
    if (packet.put_header(1, ENUM_CMDPACKET_GUILD_MEMER_LIST_NEXT) == 0 ||
        packet.put_byte(1) == 0 ||
        packet.put_int(authoritative_key) == 0 ||
        !FunctionGuildMember::MakePacketGuildMembersInfoWithIdentity(
            packet, resolved_count, members) ||
        packet.finalize(true) == 0) {
        return 0;
    }

    const GuildKeySync::Result key_sync =
        GuildKeySync::SynchronizeAuthoritativeNonZero(
            user,
            ReadU32(payload, 14),
            authoritative_key,
            GuildKeySync::kSnapshotRepair);
    if (key_sync != GuildKeySync::kSynchronized) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildMembersNext::dispatch_sig(CUser*, char*, int)",
            0x24ED,
            "Inter_MonitorCallGuildMembersNext::dispatch_sig() : guild key sync rejected (cached=%u authoritative=%u result=%d)",
            static_cast<unsigned int>(user->get_charac_guildkey()),
            static_cast<unsigned int>(authoritative_key),
            static_cast<int>(key_sync));
        return 0;
    }

    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84CABDA
// IDA_NAME: _ZN32Inter_MonitorCallGuildAllMembers12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallGuildAllMembers::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallGuildAllMembers::dispatch_sig(CUser* user,
                                                    char* payload,
                                                    int payload_size) {
    const size_t prefix_size = 52u;
    if (user == 0 || !user->get_state() || payload == 0 ||
        payload_size < static_cast<int>(prefix_size)) {
        return 0;
    }
    if (user->get_charac_no(-1) != static_cast<int>(ReadU32(payload, 14))) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildAllMembers::dispatch_sig(CUser*, char*, int)",
            0x250C,
            "Inter_MonitorCallGuildAllMembers::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1), ReadU32(payload, 14));
        return 0;
    }
    if (user->get_charac_guildkey() != static_cast<int>(ReadU32(payload, 18))) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildAllMembers::dispatch_sig(CUser*, char*, int)",
            0x2512,
            "Inter_MonitorCallGuildAllMembers::dispatch_sig() : pUser->get_charac_guildkey() != recv->m_uGuildKey");
        return 0;
    }

    int guild_name_length = 0;
    const uint8_t member_count = static_cast<uint8_t>(payload[51]);
    const GuildMemberRecordWithIdentity* members = 0;
    int resolved_count = member_count;
    if (!GetBoundedStringLength(payload + 22, 23u, guild_name_length)) {
        return 0;
    }
    if (!GetGuildMemberRecords(payload,
                               payload_size,
                               prefix_size,
                               member_count,
                               members)) {
        // The deployed 2013 df_guild_r still answers with legacy 0x3f-byte
        // records (no member_charac_no); upgrade them in place instead of
        // dropping the roster.
        resolved_count = guild_legacy_identity::ResolveLegacyRecords(
            payload,
            payload_size,
            prefix_size,
            member_count,
            user,
            members);
        if (resolved_count < 0) {
            return 0;
        }
    }

    PacketGuard packet;
    if (packet.put_header(1, ENUM_CMDPACKET_GUILD_ALL_MEMBER_LIST) == 0 ||
        packet.put_byte(1) == 0 ||
        packet.put_int(ReadU32(payload, 18)) == 0 ||
        packet.put_int(guild_name_length) == 0 ||
        packet.put_str(payload + 22, guild_name_length) == 0 ||
        packet.put_int(ReadU32(payload, 45)) == 0 ||
        packet.put_short(ReadU16(payload, 49)) == 0 ||
        !FunctionGuildMember::MakePacketGuildMembersInfoWithIdentity(
            packet, resolved_count, members) ||
        packet.finalize(true) == 0) {
        return 0;
    }
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84CAE0A
// IDA_NAME: _ZN36Inter_MonitorCallGuildAllMembersNext12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallGuildAllMembersNext::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallGuildAllMembersNext::dispatch_sig(CUser* user,
                                                       char* payload,
                                                       int payload_size) {
    const size_t prefix_size = 23u;
    if (user == 0 || !user->get_state() || payload == 0 ||
        payload_size < static_cast<int>(prefix_size)) {
        return 0;
    }
    if (user->get_charac_no(-1) != static_cast<int>(ReadU32(payload, 14))) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildAllMembersNext::dispatch_sig(CUser*, char*, int)",
            0x2539,
            "Inter_MonitorCallGuildAllMembersNext::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1), ReadU32(payload, 14));
        return 0;
    }
    if (user->get_charac_guildkey() != static_cast<int>(ReadU32(payload, 18))) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "virtual int Inter_MonitorCallGuildAllMembersNext::dispatch_sig(CUser*, char*, int)",
            0x253F,
            "Inter_MonitorCallGuildAllMembersNext::dispatch_sig() : pUser->get_charac_guildkey() != recv->m_uGuildKey");
        return 0;
    }

    const uint8_t member_count = static_cast<uint8_t>(payload[22]);
    const GuildMemberRecordWithIdentity* members = 0;
    int resolved_count = member_count;
    if (!GetGuildMemberRecords(payload,
                               payload_size,
                               prefix_size,
                               member_count,
                               members)) {
        // The deployed 2013 df_guild_r still answers with legacy 0x3f-byte
        // records (no member_charac_no); upgrade them in place instead of
        // dropping the roster.
        resolved_count = guild_legacy_identity::ResolveLegacyRecords(
            payload,
            payload_size,
            prefix_size,
            member_count,
            user,
            members);
        if (resolved_count < 0) {
            return 0;
        }
    }

    PacketGuard packet;
    if (packet.put_header(1, ENUM_CMDPACKET_GUILD_ALL_MEMBER_LIST_NEXT) == 0 ||
        packet.put_byte(1) == 0 ||
        packet.put_int(ReadU32(payload, 18)) == 0 ||
        !FunctionGuildMember::MakePacketGuildMembersInfoWithIdentity(
            packet, resolved_count, members) ||
        packet.finalize(true) == 0) {
        return 0;
    }
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EA7E4 / 0x84EA800 / 0x84EA830
// IDA_NAME: _ZN33Inter_MonitorCallGuildMembersNextC2Ev / D2Ev / D0Ev
Inter_MonitorCallGuildMembersNext::Inter_MonitorCallGuildMembersNext()
    : ISigDispatcher() {}
Inter_MonitorCallGuildMembersNext::~Inter_MonitorCallGuildMembersNext() {}

// IDA_EA: 0x84EA84E / 0x84EA86A / 0x84EA89A
// IDA_NAME: _ZN32Inter_MonitorCallGuildAllMembersC2Ev / D2Ev / D0Ev
Inter_MonitorCallGuildAllMembers::Inter_MonitorCallGuildAllMembers()
    : ISigDispatcher() {}
Inter_MonitorCallGuildAllMembers::~Inter_MonitorCallGuildAllMembers() {}

// IDA_EA: 0x84EA8B8 / 0x84EA8D4 / 0x84EA904
// IDA_NAME: _ZN36Inter_MonitorCallGuildAllMembersNextC2Ev / D2Ev / D0Ev
Inter_MonitorCallGuildAllMembersNext::Inter_MonitorCallGuildAllMembersNext()
    : ISigDispatcher() {}
Inter_MonitorCallGuildAllMembersNext::~Inter_MonitorCallGuildAllMembersNext() {}

// IDA_EA: 0x84CC35C
// IDA_NAME: _ZN35Inter_MonitorSetSubGuildMasterReply12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorSetSubGuildMasterReply::dispatch_sig(CUser *,char *,int)
int Inter_MonitorSetSubGuildMasterReply::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (user && user->get_state() && payload &&
        payload_size == static_cast<int>(
                            sizeof(MonitorSetSubGuildMasterReplyPayload))) {
        const MonitorSetSubGuildMasterReplyPayload& reply =
            *reinterpret_cast<const MonitorSetSubGuildMasterReplyPayload*>(
                payload);
        if (user->get_charac_no(-1) !=
            static_cast<int>(reply.requester_charac_no)) {
            return 0;
        }

        const int target_name_length =
            guild_authority_wire::BoundedStringLength(
                reply.target_name,
                static_cast<int>(sizeof(reply.target_name)));
        if (reply.result == 0u &&
            (target_name_length <= 0 || target_name_length >= 30)) {
            return 0;
        }

        PacketGuard packet;
        if (!guild_authority_wire::WriteSetSubGuildMasterResponse(
                packet,
                ENUM_CMDPACKET_SET_SUB_GUILD_MASTER,
                reply.result,
                reply.target_name,
                target_name_length,
                reply.new_member_grade)) {
            return 0;
        }

        // Build and finalize the complete client response before recording
        // the durable audit side effect.  Failure replies do not mutate it.
        if (reply.result == 0u) {
            user->history_log().GuildChangeGrade(
                static_cast<unsigned int>(user->get_charac_guildkey()),
                user->GetGuildDBInfo()->guild_name,
                reply.requester_charac_no,
                reply.target_charac_no,
                reply.previous_member_grade,
                reply.new_member_grade);
        }
        user->Send(packet);
    }
    return 0;
}

// IDA_EA: 0x84CC768
// IDA_NAME: _ZN34Inter_MonitorNoticeGuildMemberInfo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeGuildMemberInfo::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeGuildMemberInfo::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (user && payload && payload_size >= 40 && user->get_state() > 2 &&
        user->get_charac_no(-1) == static_cast<int>(ReadU32(payload, 14))) {
        const uint8_t member_grade = static_cast<uint8_t>(payload[39]);
        PacketGuard packet;
        if (!packet.get() ||
            !guild_member_info_notification_protocol::
                BuildGuildMemberInfoNotification(
                    *packet.get(), member_grade) ||
            user->Send(packet) == 0) {
            return 0;
        }
        user->setGuildMemberGrade(member_grade);

        user->send_skill_info();

        packet.clear();
        packet.put_header(0, ENUM_NOTIPACKET_USERINFO);
        packet.put_byte(1);
        packet.put_short(1);
        user->make_basic_info(packet, 1);
        packet.finalize(true);
        user->Send(packet);
    }
    return 0;
}

// IDA_EA: 0x84CCBA0
// IDA_NAME: _ZN48Inter_MonitorNoticeRequestMemberEnterToRequester12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeRequestMemberEnterToRequester::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeRequestMemberEnterToRequester::dispatch_sig(
    CUser* user,
    char* payload,
    int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(
                sizeof(Packet_Monitor_Request_Member_Enter_To_Requester)) &&
        user->get_state()) {
        const Packet_Monitor_Request_Member_Enter_To_Requester& reply =
            *reinterpret_cast<
                const Packet_Monitor_Request_Member_Enter_To_Requester*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            int character_name_length = 0;
            if (!GetBoundedStringLength(reply.member_name,
                                        sizeof(reply.member_name),
                                        character_name_length)) {
                return 0;
            }
            PacketGuard packet;
            if (packet.put_header(1, ENUM_CMDPACKET_REQUEST_MEMBER_ENTER) == 0) {
                return 0;
            }
            if (reply.result_code != 0u) {
                if (packet.put_byte(0) == 0 ||
                    packet.put_byte(reply.result_code) == 0) {
                    return 0;
                }
            } else if (packet.put_byte(1) == 0) {
                return 0;
            }
            if (packet.put_int(character_name_length) == 0 ||
                packet.put_str(reply.member_name, character_name_length) == 0 ||
                packet.finalize(true) == 0) {
                return 0;
            }
            user->Send(packet);
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeRequestMemberEnterToRequester::dispatch_sig(CUser*, char*, int)",
                0x27E8,
                "MEMBER : Inter_MonitorNoticeRequestMemberEnterToRequester::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 14)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CCD54
// IDA_NAME: _ZN48Inter_MonitorNoticeRequestMemberEnterToResponser12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeRequestMemberEnterToResponser::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeRequestMemberEnterToResponser::dispatch_sig(
    CUser* user,
    char* payload,
    int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(
                sizeof(Packet_Monitor_Request_Member_Enter_To_Responder)) &&
        user->get_state()) {
        const Packet_Monitor_Request_Member_Enter_To_Responder& reply =
            *reinterpret_cast<
                const Packet_Monitor_Request_Member_Enter_To_Responder*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            int character_name_length = 0;
            if (!GetBoundedStringLength(reply.member_name,
                                        sizeof(reply.member_name),
                                        character_name_length)) {
                return 0;
            }
            if (user->alonePlay_Mode()) {
                Packet_Monitor_Member_Enter_Reply reply;
                reply.uid = static_cast<uint32_t>(user->GetUID());
                reply.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
                reply.reply_kind = 3;
                GlobalData::s_monitor_proxy_mgr
                    ->GetServerProxy(static_cast<ENUM_SERVER_GROUP>(
                        user->GetServerGroup()))
                    ->SendTcpPacket(reinterpret_cast<char*>(&reply), 0x13u);
            } else if (user->GetGameOptionRef()->get_etc_option(0x1d) == 1) {
                Packet_Monitor_Member_Enter_Reply reply;
                reply.uid = static_cast<uint32_t>(user->GetUID());
                reply.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
                reply.reply_kind = 4;
                GlobalData::s_monitor_proxy_mgr
                    ->GetServerProxy(static_cast<ENUM_SERVER_GROUP>(
                        user->GetServerGroup()))
                    ->SendTcpPacket(reinterpret_cast<char*>(&reply), 0x13u);
            } else {
                PacketGuard packet;
                if (packet.put_header(
                        0,
                        ENUM_NOTIPACKET_REQUEST_MEMBER_ENTER_TO_RESPONSER) ==
                        0 ||
                    packet.put_short(reply.relation_request_id) == 0 ||
                    packet.put_int(character_name_length) == 0 ||
                    packet.put_str(reply.member_name, character_name_length) ==
                        0 ||
                    packet.finalize(true) == 0) {
                    return 0;
                }
                user->Send(packet);
            }
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeRequestMemberEnterToResponser::dispatch_sig(CUser*, char*, int)",
                0x280C,
                "MEMBER : Inter_MonitorNoticeRequestMemberEnterToResponser::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 14)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CD218
// IDA_NAME: _ZN32Inter_MonitorNoticeMemberEnterOk12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeMemberEnterOk::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeMemberEnterOk::dispatch_sig(CUser* user,
                                                   char* payload,
                                                   int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Member_Enter_Result)) &&
        user->get_state()) {
        const Packet_Monitor_Member_Enter_Result& reply =
            *reinterpret_cast<const Packet_Monitor_Member_Enter_Result*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            int character_name_length = 0;
            if (!GetBoundedStringLength(reply.member_name,
                                        sizeof(reply.member_name),
                                        character_name_length)) {
                return 0;
            }
            switch (reply.action) {
            case 2: {
                PacketGuard packet;
                if (packet.put_header(0, ENUM_NOTIPACKET_MEMBER_ENTER_OK) == 0 ||
                    packet.put_byte(reply.action) == 0 ||
                    packet.put_byte(reply.relation_type) == 0 ||
                    packet.put_byte(reply.result_code) == 0 ||
                    packet.put_int(character_name_length) == 0 ||
                    packet.put_str(reply.member_name, character_name_length) ==
                        0 ||
                    packet.finalize(true) == 0) {
                    return 0;
                }
                user->Send(packet);
                break;
            }
            case 3:
                user->Send_SoloPlay_Reject_NotiPack(reply.member_name, 1, 6);
                break;
            case 4:
                user->Send_SoloPlay_Reject_NotiPack(reply.member_name, 0, 6);
                break;
            default: {
                PacketGuard packet;
                if (packet.put_header(0, ENUM_NOTIPACKET_MEMBER_ENTER_OK) == 0 ||
                    packet.put_byte(reply.action) == 0 ||
                    packet.put_byte(reply.relation_type) == 0 ||
                    packet.put_byte(reply.result_code) == 0 ||
                    packet.put_int(character_name_length) == 0 ||
                    packet.put_str(reply.member_name, character_name_length) ==
                        0 ||
                    packet.finalize(true) == 0) {
                    return 0;
                }

                if (reply.relation_type == 1u &&
                    reply.upper_member_connected == 1u) {
                    user->set_connect_upper_member(reply.upper_member_key);
                    user->set_uppermember_exp_level(
                        reply.upper_member_exp_level);
                    CParty* const party = user->GetParty();
                    if (party) {
                        party->send_party_realtime_info();
                    }
                }
                user->set_charac_memberkey(reply.target_charac_no);
                user->Send(packet);
                break;
            }
            }
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeMemberEnterOk::dispatch_sig(CUser*, char*, int)",
                0x288B,
                "MEMBER : Inter_MonitorNoticeMemberEnterOk::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 17)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CD5CA
// IDA_NAME: _ZN35Inter_MonitorNoticeMemberEnterReply12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeMemberEnterReply::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeMemberEnterReply::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Member_Enter_Result)) &&
        user->get_state()) {
        const Packet_Monitor_Member_Enter_Result& reply =
            *reinterpret_cast<const Packet_Monitor_Member_Enter_Result*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            const uint8_t action = reply.action;
            if (action != 2 && action != 3 && action != 4) {
                int character_name_length = 0;
                if (!GetBoundedStringLength(reply.member_name,
                                            sizeof(reply.member_name),
                                            character_name_length)) {
                    return 0;
                }
                PacketGuard packet;
                if (packet.put_header(1, ENUM_CMDPACKET_MEMBER_ENTER_REPLY) ==
                        0 ||
                    packet.put_byte(1) == 0 ||
                    packet.put_byte(reply.relation_type) == 0 ||
                    packet.put_byte(reply.result_code) == 0 ||
                    packet.put_int(character_name_length) == 0 ||
                    packet.put_str(reply.member_name, character_name_length) ==
                        0 ||
                    packet.finalize(true) == 0) {
                    return 0;
                }

                if (reply.relation_type == 1u || reply.relation_type == 2u) {
                    if (reply.relation_type == 1u &&
                        reply.upper_member_connected == 1u) {
                        user->set_uppermember_exp_level(
                            reply.upper_member_exp_level);
                        user->set_connect_upper_member(
                            reply.upper_member_key);
                        CParty* const party = user->GetParty();
                        if (party) {
                            party->send_party_realtime_info();
                        }
                    }
                    user->set_charac_memberkey(reply.target_charac_no);
                }
                user->Send(packet);
            }
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeMemberEnterReply::dispatch_sig(CUser*, char*, int)",
                0x28D9,
                "MEMBER : Inter_MonitorNoticeMemberEnterReply::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 17)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CD83A
// IDA_NAME: _ZN31Inter_MonitorNoticeMemberSecede12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeMemberSecede::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeMemberSecede::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Member_Secede_Result)) &&
        user->get_state()) {
        const Packet_Monitor_Member_Secede_Result& reply =
            *reinterpret_cast<const Packet_Monitor_Member_Secede_Result*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            int character_name_length = 0;
            if (!GetBoundedStringLength(reply.member_name,
                                        sizeof(reply.member_name),
                                        character_name_length)) {
                return 0;
            }
            const bool success = reply.reason == 1u || reply.reason == 2u;
            PacketGuard packet;
            if (packet.put_header(1, ENUM_CMDPACKET_MEMBER_SECEDE) == 0 ||
                packet.put_byte(success ? 1 : 0) == 0 ||
                (success &&
                 (packet.put_int(character_name_length) == 0 ||
                  packet.put_str(reply.member_name, character_name_length) ==
                      0)) ||
                (!success && packet.put_byte(reply.reason) == 0) ||
                packet.finalize(true) == 0) {
                return 0;
            }

            if (reply.reason == 1u) {
                user->set_connect_upper_member(0);
                user->set_uppermember_exp_level(0);
                CParty* const party = user->GetParty();
                if (party) {
                    party->send_party_realtime_info();
                }
            }
            user->Send(packet);
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeMemberSecede::dispatch_sig(CUser*, char*, int)",
                0x2914,
                "MEMBER : Inter_MonitorNoticeMemberSecede::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCallerCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 14)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CDA74
// IDA_NAME: _ZN40Inter_MonitorNoticeMemberSecedeToSeceder12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeMemberSecedeToSeceder::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeMemberSecedeToSeceder::dispatch_sig(CUser* user,
                                                           char* payload,
                                                           int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Member_Secede_Result)) &&
        user->get_state()) {
        const Packet_Monitor_Member_Secede_Result& reply =
            *reinterpret_cast<const Packet_Monitor_Member_Secede_Result*>(
                payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            int character_name_length = 0;
            if (!GetBoundedStringLength(reply.member_name,
                                        sizeof(reply.member_name),
                                        character_name_length)) {
                return 0;
            }
            PacketGuard packet;
            if (packet.put_header(0, ENUM_NOTIPACKET_MEMBER_SECEDE) == 0 ||
                packet.put_int(character_name_length) == 0 ||
                packet.put_str(reply.member_name, character_name_length) == 0 ||
                packet.finalize(true) == 0) {
                return 0;
            }

            if (reply.reason == 1u) {
                user->set_connect_upper_member(0);
                user->set_uppermember_exp_level(0);
                CParty* const party = user->GetParty();
                if (party) {
                    party->send_party_realtime_info();
                }
            }
            user->Send(packet);
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeMemberSecedeToSeceder::dispatch_sig(CUser*, char*, int)",
                0x2947,
                "MEMBER : Inter_MonitorNoticeMemberSecede::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uSecededCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 14)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CDC2C
// IDA_NAME: _ZN33Inter_MonitorNoticeDeleteMemberId12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeDeleteMemberId::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeDeleteMemberId::dispatch_sig(CUser* user,
                                                    char* payload,
                                                    int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Delete_Member_Id)) &&
        user->get_state()) {
        const Packet_Monitor_Delete_Member_Id& reply =
            *reinterpret_cast<const Packet_Monitor_Delete_Member_Id*>(payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply.target_charac_no)) {
            PacketGuard packet;
            if (packet.put_header(0, ENUM_NOTIPACKET_DELETE_MEMBER_ID) == 0 ||
                packet.finalize(true) == 0) {
                return 0;
            }
            user->set_connect_upper_member(0);
            user->set_uppermember_exp_level(0);
            user->set_charac_memberkey(0);
            CParty* const party = user->GetParty();
            if (party) {
                party->send_party_realtime_info();
            }
            user->Send(packet);
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeDeleteMemberId::dispatch_sig(CUser*, char*, int)",
                0x296D,
                "MEMBER : Inter_MonitorNoticeDeleteMemberId::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(ReadU32(payload, 14)));
        }
    }
    return 0;
}

// IDA_EA: 0x84CCFDA
// IDA_NAME: _ZN32Inter_MonitorNoticeMemberChatMsg12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeMemberChatMsg::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeMemberChatMsg::dispatch_sig(CUser* user,
                                                   char* payload,
                                                   int payload_size) {
    if (user == 0 || payload == 0 ||
        payload_size < static_cast<int>(
                           sizeof(Packet_Monitor_Notice_Member_Chat_Message_Prefix)) ||
        !user->get_state()) {
        return 0;
    }

    const Packet_Monitor_Notice_Member_Chat_Message_Prefix& reply =
        *reinterpret_cast<
            const Packet_Monitor_Notice_Member_Chat_Message_Prefix*>(payload);
    int sender_name_length = 0;
    if (reply.header.type != 0x04BFu ||
        static_cast<int>(reply.header.size) != payload_size ||
        payload_size !=
            static_cast<int>(
                sizeof(Packet_Monitor_Notice_Member_Chat_Message_Prefix)) +
                static_cast<int>(reply.message_length) ||
        !GetBoundedStringLength(reply.sender_name,
                                sizeof(reply.sender_name),
                                sender_name_length)) {
        return 0;
    }

    if (user->get_state()) {
        if (user->get_charac_memberkey()) {
            if (user->get_charac_no(-1) ==
                static_cast<int>(reply.target_charac_no)) {
                PacketGuard packet;
                const int message_length =
                    static_cast<int>(reply.message_length);
                const char* const message =
                    payload +
                    sizeof(Packet_Monitor_Notice_Member_Chat_Message_Prefix);
                if (packet.put_header(
                        0, ENUM_NOTIPACKET_MESSAGE_OTHER_CHANNEL) == 0 ||
                    packet.put_byte(8) == 0 || packet.put_byte(0) == 0 ||
                    packet.put_int(sender_name_length) == 0 ||
                    packet.put_str(reply.sender_name, sender_name_length) ==
                        0 ||
                    packet.put_int(message_length) == 0 ||
                    (message_length != 0 &&
                     packet.put_binary(message, message_length) == 0) ||
                    packet.finalize(true) == 0) {
                    return 0;
                }
                user->Send(packet);
            } else {
                LogManager::logFormat(
                    1,
                    "InterDispatcher.cpp",
                    "virtual int Inter_MonitorNoticeMemberChatMsg::dispatch_sig(CUser*, char*, int)",
                    0x2859,
                    "MEMBER : Inter_MonitorNoticeMemberChatMsg::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                    user->get_charac_no(-1),
                    static_cast<int>(reply.target_charac_no));
            }
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorNoticeMemberChatMsg::dispatch_sig(CUser*, char*, int)",
                0x2852,
                "MEMBER : Inter_MonitorNoticeMemberChatMsg::dispatch_sig() : 0 == pUser->get_charac_memberkey() (Char id : %d)",
                user->get_charac_no(-1));
        }
    }
    return 0;
}

// IDA_EA: 0x84CDDAC
// IDA_NAME: _ZN27Inter_MonitorCallMemberList12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorCallMemberList::dispatch_sig(CUser *,char *,int)
int Inter_MonitorCallMemberList::dispatch_sig(CUser* user,
                                              char* payload,
                                              int payload_size) {
    if (user != 0 && payload != 0 &&
        payload_size ==
            static_cast<int>(sizeof(Packet_Monitor_Call_Member_List)) &&
        user->get_state()) {
        if (user->get_charac_memberkey()) {
            const Packet_Monitor_Call_Member_List& reply =
                *reinterpret_cast<const Packet_Monitor_Call_Member_List*>(
                    payload);
            if (user->get_charac_no(-1) ==
                static_cast<int>(reply.target_charac_no)) {
                PacketGuard packet;
                if (!PrepareMemberRelationshipListPacket(packet, reply)) {
                    return 0;
                }
                user->Send(packet);
            } else {
                LogManager::logFormat(
                    1,
                    "InterDispatcher.cpp",
                    "virtual int Inter_MonitorCallMemberList::dispatch_sig(CUser*, char*, int)",
                    0x2993,
                    "MEMBER : Inter_MonitorCallMemberList::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                    user->get_charac_no(-1),
                    static_cast<int>(ReadU32(payload, 14)));
            }
        } else {
            LogManager::logFormat(
                1,
                "InterDispatcher.cpp",
                "virtual int Inter_MonitorCallMemberList::dispatch_sig(CUser*, char*, int)",
                0x298C,
                "MEMBER : Inter_MonitorCallMemberList::dispatch_sig() : 0 == pUser->get_charac_memberkey() (Char id : %d)",
                user->get_charac_no(-1));
        }
    }
    return 0;
}

// IDA_EA: 0x84CE164
// IDA_NAME: _ZN26Inter_MonitorPayTaxToUpper12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorPayTaxToUpper::dispatch_sig(CUser *,char *,int)
int Inter_MonitorPayTaxToUpper::dispatch_sig(CUser* user,
                                             char* payload,
                                             int payload_size) {
    if (user == 0 || payload == 0 ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Monitor_Pay_Tax_To_Upper)) ||
        !user->get_state()) {
        return 0;
    }
    const Packet_Monitor_Pay_Tax_To_Upper& reply =
        *reinterpret_cast<const Packet_Monitor_Pay_Tax_To_Upper*>(payload);
    if (!user->get_charac_memberkey()) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorPayTaxToUpper::dispatch_sig(CUser*, char*, int)",
            0x29E7,
            "MEMBER : Inter_MonitorPayTaxToUpper::dispatch_sig() : 0 == pUser->get_charac_memberkey() (Char id : %d)",
            user->get_charac_no(-1));
        return 0;
    }
    if (user->get_charac_no(-1) !=
        static_cast<int>(reply.target_charac_no)) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorPayTaxToUpper::dispatch_sig(CUser*, char*, int)",
            0x29ED,
            "MEMBER : Inter_MonitorCallMemberList::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            static_cast<int>(ReadU32(payload, 14)));
        return 0;
    }

    int character_name_length = 0;
    if (!GetBoundedStringLength(reply.member_name,
                                sizeof(reply.member_name),
                                character_name_length)) {
        return 0;
    }

    const uint32_t money = reply.money;

    int granted_fatigue = 0;
    bool member_bonus_fatigue_limit_hit = false;
    const uint32_t requested_fatigue = reply.fatigue;
    if (requested_fatigue) {
        const ServerParameterScript* const script =
            G_CDataManager()->get_server_parameter_script();
        const int charac_remaining =
            script->get_member_bonus_fatigue_charac_limit() -
            static_cast<int>(static_cast<int16_t>(
                user->getCurCharacMemberBonusFatigue()));
        const int account_remaining =
            script->get_member_bonus_fatigue_account_limit() -
            static_cast<int>(static_cast<int16_t>(
                user->getAccountMemberBonusFatigue()));
        const unsigned int available_fatigue =
            static_cast<unsigned int>(std::max(
                0, std::min(charac_remaining, account_remaining)));
        if (available_fatigue) {
            if (available_fatigue <= requested_fatigue) {
                granted_fatigue = static_cast<int>(available_fatigue);
                member_bonus_fatigue_limit_hit = true;
            } else {
                granted_fatigue = static_cast<int>(requested_fatigue);
            }
        }

    }

    if (money || granted_fatigue) {
        PacketGuard packet;
        if (packet.put_header(0, ENUM_NOTIPACKET_PAY_TAX_TO_UPPER) == 0 ||
            packet.put_int(static_cast<int>(money)) == 0 ||
            packet.put_short(granted_fatigue) == 0 ||
            packet.put_int(character_name_length) == 0 ||
            packet.put_str(reply.member_name, character_name_length) == 0 ||
            packet.finalize(true) == 0) {
            return 0;
        }
        PacketGuard limit_packet;
        if (member_bonus_fatigue_limit_hit) {
            if (!fatigue_notification_protocol::
                    BuildMemberBonusFatigueLimitNotification(limit_packet)) {
                return 0;
            }
        }

        // Both client packets are complete before inventory/fatigue state is
        // changed.  The existing inventory and persistence APIs still own
        // the business transaction and are tracked by the runtime blocker.
        if (money) {
            user->getCurCharacInvenW()->gain_money(
                static_cast<int>(money),
                static_cast<eMoneyAddReason>(10),
                true,
                0);
        }
        if (granted_fatigue > 0) {
            user->gainCurCharacFatigue(granted_fatigue);
            user->incCurCharacMemberBonusFatigue(
                static_cast<int16_t>(granted_fatigue));
            user->EnableSaveMemberBonusFatigue();
            user->incAccountMemberBonusFatigue(
                static_cast<int16_t>(granted_fatigue));
        }

        user->Send(packet);
        if (member_bonus_fatigue_limit_hit) {
            user->Send(limit_packet);
        }
    }
    return 0;
}

// IDA_EA: 0x84CE7F6
// IDA_NAME: _ZN25Inter_MonitorGuildWarInfo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorGuildWarInfo::dispatch_sig(CUser *,char *,int)
int Inter_MonitorGuildWarInfo::dispatch_sig(CUser* user,
                                            char* payload,
                                            int payload_size) {
    // The retained owner reads charac_no at +0x0E before building CMD109.
    // Reject truncated service frames before any positional read; the protocol
    // builder below performs the exact 0x015C/type/identity validation.
    if (!user || !payload || payload_size < 0x12) {
        return 0;
    }
    if (user->get_state()) {
        GameWorld* const game_world = G_GameWorld();
        if (game_world && game_world->GetChannelType() == 6) {
            if (user->get_charac_no(-1) ==
                static_cast<int>(ReadU32(payload, 14))) {
                PacketGuard packet;
                if (guild_war_protocol::BuildGuildWarInfoResponse(
                        packet,
                        payload,
                        payload_size,
                        static_cast<uint32_t>(user->GetUID()),
                        static_cast<uint32_t>(user->get_charac_no(-1)))) {
                    user->Send(packet);
                } else {
                    LogManager::logFormat(
                        1,
                        "InterDispatcher.cpp",
                        "virtual int Inter_MonitorGuildWarInfo::dispatch_sig(CUser*, char*, int)",
                        __LINE__,
                        "GuildWarInfo : invalid service frame or client response serialization failure");
                }
            } else {
                LogManager::logFormat(
                    1, "InterDispatcher.cpp",
                    "virtual int Inter_MonitorGuildWarInfo::dispatch_sig(CUser*, char*, int)",
                    0x2AD4,
                    "GuildWarInfo : Inter_MonitorGuildWarInfo::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                    user->get_charac_no(-1), ReadU32(payload, 14));
            }
        }
    }
    return 0;
}

// IDA_EA: 0x82A5A4C
// IDA_NAME: _ZN26Inter_MonitorGuildPointDel17getLastDeleteTimeEv
// DEMANGLED: Inter_MonitorGuildPointDel::getLastDeleteTime(void)
int Inter_MonitorGuildPointDel::getLastDeleteTime() {
    return static_cast<int>(g_lastDeleteTime);
}

// IDA_EA: 0x84CE6D2
// IDA_NAME: _ZN26Inter_MonitorGuildPointDel16_makeDefaultTimeEv
// DEMANGLED: Inter_MonitorGuildPointDel::_makeDefaultTime(void)
time_t Inter_MonitorGuildPointDel::_makeDefaultTime() {
    time_t timer = ::time(0);
    struct tm local_time;
    struct tm* const local = ::localtime_r(&timer, &local_time);
    local->tm_mday = 1;
    local->tm_hour = 5;
    local->tm_min = 0;
    local->tm_sec = 0;
    if (local->tm_mon == 6 && local->tm_year == 106) {
        local->tm_mday = 6;
    }
    return ::mktime(local);
}

time_t Inter_MonitorGuildPointDel::g_lastDeleteTime =
    Inter_MonitorGuildPointDel::_makeDefaultTime();

// IDA_EA: 0x84CE756
// IDA_NAME: _ZN26Inter_MonitorGuildPointDel12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorGuildPointDel::dispatch_sig(CUser *,char *,int)
int Inter_MonitorGuildPointDel::dispatch_sig(CUser*, char*, int) {
    std::vector<std::pair<int, int> > matched_items;
    matched_items.push_back(std::make_pair(3204, 0));
    G_GameWorld()->deleteSpecificItems(&matched_items);
    setLastDeleteTime();
    return 0;
}

// IDA_EA: 0x84EB100
// IDA_NAME: _ZN26Inter_MonitorGuildPointDel17setLastDeleteTimeEv
// DEMANGLED: Inter_MonitorGuildPointDel::setLastDeleteTime(void)
time_t Inter_MonitorGuildPointDel::setLastDeleteTime() {
    g_lastDeleteTime = ::time(0);
    return g_lastDeleteTime;
}

// IDA_EA: 0x84ED540 / 0x84FA014 / 0x84FA044
// IDA_NAME: _ZN35Inter_MonitorSetSubGuildMasterReplyC2Ev / D2Ev / D0Ev
Inter_MonitorSetSubGuildMasterReply::Inter_MonitorSetSubGuildMasterReply()
    : ISigDispatcher() {}
Inter_MonitorSetSubGuildMasterReply::~Inter_MonitorSetSubGuildMasterReply() {}

// IDA_EA: 0x84ED55C / 0x84F9F2A / 0x84F9F5A
// IDA_NAME: _ZN34Inter_MonitorNoticeGuildMemberInfoC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeGuildMemberInfo::Inter_MonitorNoticeGuildMemberInfo()
    : ISigDispatcher() {}
Inter_MonitorNoticeGuildMemberInfo::~Inter_MonitorNoticeGuildMemberInfo() {}

// IDA_EA: 0x84EAC08 / 0x84EAC24 / 0x84EAC54
// IDA_NAME: _ZN48Inter_MonitorNoticeRequestMemberEnterToRequesterC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeRequestMemberEnterToRequester::
    Inter_MonitorNoticeRequestMemberEnterToRequester()
    : ISigDispatcher() {}
Inter_MonitorNoticeRequestMemberEnterToRequester::
    ~Inter_MonitorNoticeRequestMemberEnterToRequester() {}

// IDA_EA: 0x84EAC72 / 0x84EAC8E / 0x84EACBE
// IDA_NAME: _ZN48Inter_MonitorNoticeRequestMemberEnterToResponserC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeRequestMemberEnterToResponser::
    Inter_MonitorNoticeRequestMemberEnterToResponser()
    : ISigDispatcher() {}
Inter_MonitorNoticeRequestMemberEnterToResponser::
    ~Inter_MonitorNoticeRequestMemberEnterToResponser() {}

// IDA_EA: 0x84EACDC / 0x84EACF8 / 0x84EAD28
// IDA_NAME: _ZN32Inter_MonitorNoticeMemberEnterOkC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeMemberEnterOk::Inter_MonitorNoticeMemberEnterOk()
    : ISigDispatcher() {}
Inter_MonitorNoticeMemberEnterOk::~Inter_MonitorNoticeMemberEnterOk() {}

// IDA_EA: 0x84EAD46 / 0x84EAD62 / 0x84EAD92
// IDA_NAME: _ZN35Inter_MonitorNoticeMemberEnterReplyC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeMemberEnterReply::Inter_MonitorNoticeMemberEnterReply()
    : ISigDispatcher() {}
Inter_MonitorNoticeMemberEnterReply::~Inter_MonitorNoticeMemberEnterReply() {}

// IDA_EA: 0x84EADB0 / 0x84EADCC / 0x84EADFC
// IDA_NAME: _ZN31Inter_MonitorNoticeMemberSecedeC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeMemberSecede::Inter_MonitorNoticeMemberSecede()
    : ISigDispatcher() {}
Inter_MonitorNoticeMemberSecede::~Inter_MonitorNoticeMemberSecede() {}

// IDA_EA: 0x84EAE1A / 0x84EAE36 / 0x84EAE66
// IDA_NAME: _ZN40Inter_MonitorNoticeMemberSecedeToSecederC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeMemberSecedeToSeceder::
    Inter_MonitorNoticeMemberSecedeToSeceder()
    : ISigDispatcher() {}
Inter_MonitorNoticeMemberSecedeToSeceder::
    ~Inter_MonitorNoticeMemberSecedeToSeceder() {}

// IDA_EA: 0x84EAE84 / 0x84EAEA0 / 0x84EAED0
// IDA_NAME: _ZN33Inter_MonitorNoticeDeleteMemberIdC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeDeleteMemberId::Inter_MonitorNoticeDeleteMemberId()
    : ISigDispatcher() {}
Inter_MonitorNoticeDeleteMemberId::~Inter_MonitorNoticeDeleteMemberId() {}

// IDA_EA: 0x84EAEEE / 0x84EAF0A / 0x84EAF3A
// IDA_NAME: _ZN32Inter_MonitorNoticeMemberChatMsgC2Ev / D2Ev / D0Ev
Inter_MonitorNoticeMemberChatMsg::Inter_MonitorNoticeMemberChatMsg()
    : ISigDispatcher() {}
Inter_MonitorNoticeMemberChatMsg::~Inter_MonitorNoticeMemberChatMsg() {}

// IDA_EA: 0x84EAF58 / 0x84EAF74 / 0x84EAFA4
// IDA_NAME: _ZN27Inter_MonitorCallMemberListC2Ev / D2Ev / D0Ev
Inter_MonitorCallMemberList::Inter_MonitorCallMemberList()
    : ISigDispatcher() {}
Inter_MonitorCallMemberList::~Inter_MonitorCallMemberList() {}

// IDA_EA: 0x84EAFC2 / 0x84EAFDE / 0x84EB00E
// IDA_NAME: _ZN26Inter_MonitorPayTaxToUpperC2Ev / D2Ev / D0Ev
Inter_MonitorPayTaxToUpper::Inter_MonitorPayTaxToUpper()
    : ISigDispatcher() {}
Inter_MonitorPayTaxToUpper::~Inter_MonitorPayTaxToUpper() {}

// IDA_EA: 0x84EB184 / 0x84EB1A0 / 0x84EB1D0
// IDA_NAME: _ZN25Inter_MonitorGuildWarInfoC2Ev / D2Ev / D0Ev
Inter_MonitorGuildWarInfo::Inter_MonitorGuildWarInfo()
    : ISigDispatcher() {}
Inter_MonitorGuildWarInfo::~Inter_MonitorGuildWarInfo() {}

// IDA_EA: 0x84EB11A / 0x84EB136 / 0x84EB166
// IDA_NAME: _ZN26Inter_MonitorGuildPointDelC2Ev / D2Ev / D0Ev
Inter_MonitorGuildPointDel::Inter_MonitorGuildPointDel()
    : ISigDispatcher() {}
Inter_MonitorGuildPointDel::~Inter_MonitorGuildPointDel() {}
