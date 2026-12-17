#include "old_game/social/guild/timer_schedule_guild_war_end.h"

#include <stdint.h>

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "old_game/social/guild/guild_war_protocol.h"
#include "old_game/world/region/game_world.h"

namespace {

const int kGuildWarChannelType = 6;
const int kGuildWarEventId = 33;
const int kGuildWarEndTimerMessage = 98;

bool GetNextGuildWarEndPhase(unsigned int phase,
                             int* delay_seconds,
                             unsigned int* next_phase) {
    if (!delay_seconds || !next_phase) {
        return false;
    }
    switch (phase) {
        case 10u:
            *delay_seconds = 300;
            *next_phase = 5u;
            return true;
        case 5u:
            *delay_seconds = 60;
            *next_phase = 4u;
            return true;
        case 4u:
            *delay_seconds = 60;
            *next_phase = 3u;
            return true;
        case 3u:
            *delay_seconds = 60;
            *next_phase = 2u;
            return true;
        case 2u:
            *delay_seconds = 60;
            *next_phase = 1u;
            return true;
        case 1u:
            *delay_seconds = 60;
            *next_phase = 0u;
            return true;
        default:
            return false;
    }
}

}  // namespace

// IDA_EA: 0x86331D0
// IDA_NAME: _ZN24TimerScheduleGuildWarEnd12dispatch_sigEiij
// DEMANGLED: TimerScheduleGuildWarEnd::dispatch_sig(int,int,unsigned int)
int TimerScheduleGuildWarEnd::dispatch_sig(int /*object_id*/,
                                           int /*param1*/,
                                           unsigned int phase) {
    GameWorld* const world = G_GameWorld();
    CEventManager* const events = GlobalData::s_event_manager;
    CEventBase* const guild_war =
        events ? events->GetRepeatEvent(kGuildWarEventId) : 0;
    if (!world || world->GetChannelType() != kGuildWarChannelType ||
        !guild_war || guild_war->IsEventing(0) != 1) {
        return 1;
    }

    if (phase == 0u) {
        events->TriggerEventEnd(kGuildWarEventId);
        return 1;
    }

    int delay_seconds = 0;
    unsigned int next_phase = 0u;
    if (!GetNextGuildWarEndPhase(
            phase, &delay_seconds, &next_phase)) {
        return 1;
    }

    // The official lifecycle has six NOTI109 producers (10,5,4,3,2,1).
    // Serialization is scratch-buffer atomic.  A transient send/build failure
    // must not strand the server-side event; the official next phase remains
    // scheduled independently of fan-out success.
    PacketGuard packet;
    if (guild_war_protocol::BuildGuildWarEndNotification(
            packet, static_cast<uint8_t>(phase))) {
        world->send_all(packet);
    }
    G_TimerQueue()->InsertTimer(2,
                                0,
                                kGuildWarEndTimerMessage,
                                delay_seconds,
                                next_phase,
                                0);
    return 1;
}

// IDA_EA: 0x863C7A6 / 0x8640EA2 / 0x8640ED2
TimerScheduleGuildWarEnd::TimerScheduleGuildWarEnd() : TimerSig() {}
TimerScheduleGuildWarEnd::~TimerScheduleGuildWarEnd() {}
