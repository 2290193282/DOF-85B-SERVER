#include "old_game/player/core/cuser.h"

#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/activity/condition/condition_event_manager_runtime.h"
#include "old_game/activity/condition/condition_event_notification_protocol.h"
#include "old_game/pvp/battlefield/power_war_notification_protocol.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x8681820
// IDA_NAME: _ZN5CUser27SendProperDungeonClearCountEv
// DEMANGLED: CUser::SendProperDungeonClearCount(void)
void CUser::SendProperDungeonClearCount() {
    if (get_state() <= 2 || !getCurCharacR()) {
        return;
    }

    PacketGuard packet;
    PacketBuf* const packet_buffer = packet.get();
    if (packet_buffer && power_war_notification_protocol::
            BuildProperDungeonClearCountNotification(
                *packet_buffer,
                static_cast<uint16_t>(GetProperDungeonClearCount()))) {
        Send(packet);
    }
}

// IDA_EA: 0x86818FC
// IDA_NAME: _ZN5CUser22SendConditionEventInfoEv
// DEMANGLED: CUser::SendConditionEventInfo(void)
void CUser::SendConditionEventInfo() {
    PacketGuard packet;
    if (!packet.get()) {
        return;
    }

    CGameManager* const game_manager = G_CGameManager();
    CConditionEventManager* const manager = game_manager
        ? game_manager->GetConditionEventManager() : 0;
    if (!manager) {
        return;
    }

    if (condition_event_notification_protocol::
            BuildConditionEventClearInfoNotification(
                *packet.get(),
                static_cast<uint16_t>(manager->GetCurEventIndex()),
                static_cast<uint8_t>(GetCurConditionEventStep()),
                static_cast<uint8_t>(GetCurConditionEventRewardStep()))) {
        Send(packet);
    }
}
