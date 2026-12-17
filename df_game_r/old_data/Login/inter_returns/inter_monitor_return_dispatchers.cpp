#include "old_data/Login/inter_returns/inter_monitor_return_dispatchers.h"
#include "infra/network/packet/PacketEnum.h"

#include <cstring>
#include <ctime>
#include <stdint.h>

#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/social/friend/blacklist_response_wire.h"
#include "old_game/world/broadcast/megaphone_notification_protocol.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"

namespace {

uint32_t ReadU32(const char* payload, int offset) {
    uint32_t value = 0;
    std::memcpy(&value, payload + offset, sizeof(value));
    return value;
}

}  // namespace

// IDA_EA: 0x84D09AA
// IDA_NAME: _ZN26Inter_Monitor_MegaphoneMsg12dispatch_sigEP5CUserPci
int Inter_Monitor_MegaphoneMsg::dispatch_sig(CUser*,
                                              char* payload,
                                              int payload_size) {
    if (payload_size < 0) {
        return 0;
    }
    megaphone_notification_protocol::MonitorMegaphoneView message = {};
    if (!megaphone_notification_protocol::ParseMonitorMegaphonePacket(
            payload, static_cast<size_t>(payload_size), message)) {
        return 0;
    }

    PacketGuard packet;
    if (!megaphone_notification_protocol::BuildMegaphoneMessageNotification(
            packet,
            message.chat_type,
            message.channel_no,
            message.unique_id,
            message.encoded_speaker_name,
            message.encoded_speaker_name_length,
            message.encoded_message,
            message.encoded_message_length)) {
        return 0;
    }
    GameWorld* const world = G_GameWorld();
    if (!world) {
        return 0;
    }
    if (world->IsIntegratedPvPBaseChannel()) {
        world->send_server_group(packet, message.server_group);
    } else {
        world->send_all(packet);
    }
    return 0;
}

// IDA_EA: 0x84ED738 / 0x84F99AE / 0x84F99DE
Inter_Monitor_MegaphoneMsg::Inter_Monitor_MegaphoneMsg() : ISigDispatcher() {}
Inter_Monitor_MegaphoneMsg::~Inter_Monitor_MegaphoneMsg() {}

// IDA_EA: 0x84D0BA6
// IDA_NAME: _ZN36Inter_Monitor_RequestBlackListResult12dispatch_sigEP5CUserPci
int Inter_Monitor_RequestBlackListResult::dispatch_sig(CUser* user,
                                                       char* payload,
                                                       int payload_size) {
    if (!user || !user->get_state())
        return 0;

    blacklist_wire::MonitorBlacklistRowView rows[
        blacklist_wire::kMaximumBlacklistEntries];
    size_t count = 0;
    if (!blacklist_wire::ParseMonitorBlacklistRows(
            payload,
            payload_size,
            rows,
            blacklist_wire::kMaximumBlacklistEntries,
            count)) {
        return 0;
    }

    blacklist_wire::BlacklistEntry entries[10];
    uint32_t character_numbers[10];
    for (size_t index = 0; index < count; ++index) {
        if (!rows[index].name_length) {
            LogManager::logFormat(
                1, "InterDispatcher.cpp",
                "virtual int Inter_Monitor_RequestBlackListResult::dispatch_sig(CUser*, char*, int)",
                0x2F6D, "BlackListNameLen Err charno(%d)",
                user->getCurCharacNo());
        }

        const time_t timestamp = static_cast<time_t>(rows[index].timestamp);
        std::tm local_time;
        if (!localtime_r(&timestamp, &local_time))
            return 0;

        entries[index].name = rows[index].name;
        entries[index].name_length = rows[index].name_length;
        entries[index].year_since_1900 =
            static_cast<uint8_t>(local_time.tm_year);
        entries[index].month_zero_based =
            static_cast<uint8_t>(local_time.tm_mon);
        entries[index].day_of_month =
            static_cast<uint8_t>(local_time.tm_mday);
        character_numbers[index] = rows[index].character_number;
    }

    // Build and finalize the complete target wire before replacing the
    // authoritative in-memory set.  A write/finalize failure leaves both the
    // user state and the network untouched.
    PacketGuard reply;
    if (!blacklist_wire::WriteListSuccessResponse(
            reply,
            ENUM_CMDPACKET_REQUEST_BLACKLIST,
            entries,
            count)) {
        return 0;
    }

    user->resetBlackList();
    for (size_t index = 0; index < count; ++index)
        user->registerToBlackList(character_numbers[index]);
    user->Send(reply);
    return 0;
}

// IDA_EA: 0x84ED78C / 0x84F9912 / 0x84F9942
Inter_Monitor_RequestBlackListResult::Inter_Monitor_RequestBlackListResult()
    : ISigDispatcher() {}
Inter_Monitor_RequestBlackListResult::~Inter_Monitor_RequestBlackListResult() {}

// IDA_EA: 0x84D0B3A
// IDA_NAME: _ZN28Inter_MonitorNoticeBlackList12dispatch_sigEP5CUserPci
int Inter_MonitorNoticeBlackList::dispatch_sig(CUser* user,
                                               char* payload,
                                               int payload_size) {
    if (!user || !user->get_state() || !payload || payload_size < 19)
        return 0;
    const unsigned char count = static_cast<unsigned char>(payload[18]);
    if (count > blacklist_wire::kMaximumBlacklistEntries ||
        payload_size < 19 + static_cast<int>(4u * count)) {
        return 0;
    }
    for (unsigned int index = 0; index < count; ++index) {
        user->registerToBlackList(ReadU32(payload, 19 + static_cast<int>(4u * index)));
    }
    return 0;
}

// IDA_EA: 0x84ED7C4 / 0x84F9960 / 0x84F9990
Inter_MonitorNoticeBlackList::Inter_MonitorNoticeBlackList() : ISigDispatcher() {}
Inter_MonitorNoticeBlackList::~Inter_MonitorNoticeBlackList() {}

// IDA_EA: 0x84D1218
// IDA_NAME: _ZN26Inter_DB_RequestBlackCount12dispatch_sigEP5CUserPci
int Inter_DB_RequestBlackCount::dispatch_sig(CUser* user,
                                             char* payload,
                                             int payload_size) {
    if (!user || !user->get_state() || !payload || payload_size < 16)
        return 0;
    if (ReadU32(payload, 4) != 0) {
        user->setCurrCharacBlackCount(0);
    } else {
        user->setCurrCharacBlackCount(ReadU32(payload, 8));
    }
    user->EnableCharacInfo(static_cast<CACHE_SECTION>(7));
    if (ReadU32(payload, 12) != 0) {
        PacketGuard reply;
        if (blacklist_wire::WriteProblemChildTimeNotification(
                reply,
                ENUM_NOTIPACKET_BLACKLIST_PROBLEM_CHILD_TIME,
                ReadU32(payload, 12),
                ReadU32(payload, 8))) {
            user->Send(reply);
        }
    }
    return 0;
}

// IDA_EA: 0x84ED7A8 / 0x84F9828 / 0x84F9858
Inter_DB_RequestBlackCount::Inter_DB_RequestBlackCount() : ISigDispatcher() {}
Inter_DB_RequestBlackCount::~Inter_DB_RequestBlackCount() {}

// IDA_EA: 0x84D1344
// IDA_NAME: _ZN21Inter_WebNoticeSingle12dispatch_sigEP5CUserPci
int Inter_WebNoticeSingle::dispatch_sig(CUser*, char* payload, int) {
    PacketGuard packet;
    const unsigned char length = static_cast<unsigned char>(payload[10]);
    if (client_basic_notification_protocol::BuildMessageNotification(
            *packet.get(), 0u, 0u, 0u, payload + 11, length)) {
        G_GameWorld()->send_all(packet);
    }
    return 0;
}

// IDA_EA: 0x84ED7E0 / 0x84F97DA / 0x84F980A
Inter_WebNoticeSingle::Inter_WebNoticeSingle() : ISigDispatcher() {}
Inter_WebNoticeSingle::~Inter_WebNoticeSingle() {}

// IDA_EA: 0x84D1448
// IDA_NAME: _ZN22Inter_MemberExpLevelUp12dispatch_sigEP5CUserPci
int Inter_MemberExpLevelUp::dispatch_sig(CUser* user, char* payload, int) {
    if (user->get_state() &&
        user->getCurCharacNo() == static_cast<int>(ReadU32(payload, 14))) {
        user->set_uppermember_exp_level(static_cast<unsigned char>(payload[18]));
    }
    return 0;
}

// IDA_EA: 0x84ED7FC / 0x84F978C / 0x84F97BC
Inter_MemberExpLevelUp::Inter_MemberExpLevelUp() : ISigDispatcher() {}
Inter_MemberExpLevelUp::~Inter_MemberExpLevelUp() {}

// IDA_EA: 0x84D279E
// IDA_NAME: _ZN18Inter_GMRequestMid12dispatch_sigEP5CUserPci
int Inter_GMRequestMid::dispatch_sig(CUser* user,
                                    char* payload,
                                    int payload_size) {
    if (!user || !user->get_state() || !payload || payload_size < 0) {
        return 0;
    }
    client_basic_notification_protocol::MonitorGmRequestMidReplyView view = {};
    if (!client_basic_notification_protocol::ParseMonitorGmRequestMidReply(
            payload, static_cast<size_t>(payload_size), view)) {
        return 0;
    }
    PacketGuard reply;
    if (client_basic_notification_protocol::BuildGmRequestMidNotification(
            *reply.get(),
            view.member_database_id,
            view.encoded_character_name,
            view.encoded_character_name_length)) {
        user->Send(reply);
    }
    return 0;
}

// IDA_EA: 0x84ED8F8 / 0x84F94CE / 0x84F94FE
Inter_GMRequestMid::Inter_GMRequestMid() : ISigDispatcher() {}
Inter_GMRequestMid::~Inter_GMRequestMid() {}
