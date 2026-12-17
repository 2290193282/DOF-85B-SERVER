#include "old_data/Login/inter_returns/inter_breakaway_return_dispatcher.h"

#include <cstring>
#include <stdint.h>

#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/break_away_notification_protocol.h"
#include "infra/network/packet/packet_guard.h"

namespace {

uint32_t ReadU32(const char* payload, int offset) {
    uint32_t value = 0;
    std::memcpy(&value, payload + offset, sizeof(value));
    return value;
}

}  // namespace

// IDA_EA: 0x84D92B4
// IDA_NAME: _ZN33Inter_LoadBreakAwayPreventMessage12dispatch_sigEP5CUserPci
int Inter_LoadBreakAwayPreventMessage::dispatch_sig(CUser* user,
                                                    char* payload,
                                                    int) {
    if (!user) {
        return 0;
    }

    const uint32_t quest_time = ReadU32(payload, 0);
    const uint32_t reason = ReadU32(payload, 4);

    PacketGuard reason_packet;
    if (break_away::BuildBreakAwayRewardNotification(
            reason_packet, static_cast<uint8_t>(reason))) {
        user->Send(reason_packet);
    }

    if (reason && reason != 2) {
        return 0;
    }

    PacketGuard reset_packet;
    if (break_away::BuildBreakAwayQuestDataNotification(
            reset_packet, 86400, 0u)) {
        user->Send(reset_packet);
    }
    user->setBreakAwayDungeonClearCnt(3);
    user->setBreakAwayQuestTime(quest_time);
    return 0;
}

// IDA_EA: 0x84EDF34 / 0x84F8238 / 0x84F8268
// IDA_NAME: _ZN33Inter_LoadBreakAwayPreventMessageC2Ev / D2Ev / D0Ev
Inter_LoadBreakAwayPreventMessage::Inter_LoadBreakAwayPreventMessage()
    : ISigDispatcher() {}
Inter_LoadBreakAwayPreventMessage::~Inter_LoadBreakAwayPreventMessage() {}
