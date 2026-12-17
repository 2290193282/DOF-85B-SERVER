#include "old_game/player/session/timer_return_user_timeout.h"

#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/social/party/party.h"
#include "old_game/activity/return_user/return_user_reward_dispatchers.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "common/manager/system_time.h"

#include <map>
#include <mutex>

namespace {

struct ReturnUserExpiryTimerOwner {
    ReturnUserExpiryTimerOwner() : unique_id(0u), expire_time(0u) {}
    ReturnUserExpiryTimerOwner(uint16_t value_unique_id,
                               uint32_t value_expire_time)
        : unique_id(value_unique_id), expire_time(value_expire_time) {}
    uint16_t unique_id;
    uint32_t expire_time;
};

std::mutex g_return_user_expiry_timer_mutex;
std::map<int, ReturnUserExpiryTimerOwner> g_return_user_expiry_timers;

bool OwnExpiryTimer(int user_uid, int unique_id, uint32_t expire_time) {
    std::lock_guard<std::mutex> lock(g_return_user_expiry_timer_mutex);
    const uint16_t session = static_cast<uint16_t>(unique_id);
    std::map<int, ReturnUserExpiryTimerOwner>::iterator found =
        g_return_user_expiry_timers.find(user_uid);
    if (found != g_return_user_expiry_timers.end() &&
        found->second.unique_id == session &&
        found->second.expire_time == expire_time) {
        return false;
    }
    g_return_user_expiry_timers[user_uid] =
        ReturnUserExpiryTimerOwner(session, expire_time);
    return true;
}

void ReleaseExpiryTimer(int user_uid, int unique_id,
                        uint32_t expire_time) {
    std::lock_guard<std::mutex> lock(g_return_user_expiry_timer_mutex);
    std::map<int, ReturnUserExpiryTimerOwner>::iterator found =
        g_return_user_expiry_timers.find(user_uid);
    if (found != g_return_user_expiry_timers.end() &&
        found->second.unique_id == static_cast<uint16_t>(unique_id) &&
        found->second.expire_time == expire_time) {
        g_return_user_expiry_timers.erase(found);
    }
}

}  // namespace

// IDA_EA: 0x863CF8A
// IDA_NAME: _ZN23Timer_ReturnUserTimeoutC2Ev
// DEMANGLED: Timer_ReturnUserTimeout::Timer_ReturnUserTimeout(void)
Timer_ReturnUserTimeout::Timer_ReturnUserTimeout() : TimerSig() {}

// IDA_EA: 0x863E96A
// IDA_NAME: _ZN23Timer_ReturnUserTimeoutD2Ev
// DEMANGLED: Timer_ReturnUserTimeout::~Timer_ReturnUserTimeout()
Timer_ReturnUserTimeout::~Timer_ReturnUserTimeout() {}

// IDA_EA: 0x863A4C8
// IDA_NAME: _ZN23Timer_ReturnUserTimeout12dispatch_sigEiij
// DEMANGLED: Timer_ReturnUserTimeout::dispatch_sig(int,int,unsigned int)
int Timer_ReturnUserTimeout::dispatch_sig(int user_uid,
                                          int unique_id,
                                          unsigned int timer_purpose) {
    // Old dispatch uses the manager's signal-bias value 2 for this timer.
    CUser* const user = G_CGameManager()->getUser(user_uid, 2);
    if (!user) {
        if (timer_purpose !=
            static_cast<unsigned int>(kEligibilityRetryMarker)) {
            ReleaseExpiryTimer(user_uid, unique_id, timer_purpose);
        }
        return 0;
    }
    if (static_cast<uint16_t>(user->get_unique_id()) !=
        static_cast<uint16_t>(unique_id)) {
        if (timer_purpose !=
            static_cast<unsigned int>(kEligibilityRetryMarker)) {
            ReleaseExpiryTimer(user_uid, unique_id, timer_purpose);
        }
        return 0;
    }

    if (timer_purpose ==
        static_cast<unsigned int>(kEligibilityRetryMarker)) {
        return return_user_reward::RetryEligibilityPrepare(user) ? 1 : 0;
    }

    // The expiry epoch travels with the timer.  This turns duplicate timers
    // into harmless no-ops and prevents an old eligibility period from
    // clearing a newly prepared one for a reused UID/session.
    if (timer_purpose != 0u &&
        (!user->IsReturnUser() ||
         static_cast<unsigned int>(user->GetReturnUserExpireTime()) !=
             timer_purpose)) {
        ReleaseExpiryTimer(user_uid, unique_id, timer_purpose);
        return 0;
    }
    if (timer_purpose != 0u &&
        GlobalData::s_systemTime_.getCurSec() <
            static_cast<int>(timer_purpose)) {
        ReleaseExpiryTimer(user_uid, unique_id, timer_purpose);
        return registNextTimer(user_uid, unique_id, timer_purpose);
    }

    ReleaseExpiryTimer(user_uid, unique_id, timer_purpose);
    user->ResetReturnUser();

    // DNF12 registers the remaining-time channel as NOTI304. NOTI301 is the
    // unrelated premium-gold-card packet and must never receive this u32.
    (void)return_user_reward::SendReturnUserRemainingTime(user, 0u);
    (void)return_user_reward::SendCurrentRewardState(user);

    PacketGuard packet;
    packet.clear();
    packet.put_header(0, 2);
    packet.put_byte(0);
    packet.put_short(1);
    user->make_basic_info(packet, 0);
    packet.finalize(true);

    CParty* const party = user->GetParty();
    if (user->get_state() == 5) {
        if (party) {
            party->send_to_party(packet);
        } else {
            user->Send(packet);
        }
    } else {
        G_GameWorld()->send_all(packet, user);
    }

    if (party &&
        (party->IsReturnUserParty() != 1 ||
         party->IsEventCharacParty() != 1)) {
        G_GameWorld()->send_party_info_to_all(party, 1);
    }
    return 1;
}

// IDA_EA: 0x863A706
// IDA_NAME: _ZN23Timer_ReturnUserTimeout15registNextTimerEiij
// DEMANGLED: Timer_ReturnUserTimeout::registNextTimer(int,int,unsigned int)
int Timer_ReturnUserTimeout::registNextTimer(int user_uid,
                                             int unique_id,
                                             unsigned int expire_time) {
    const int delay_seconds =
        static_cast<int>(expire_time) - GlobalData::s_systemTime_.getCurSec();
    TimerQueue* const timer_queue = G_TimerQueue();
    if (!timer_queue || user_uid < 0 || expire_time == 0u ||
        delay_seconds <= 0 ||
        !OwnExpiryTimer(user_uid, unique_id, expire_time)) {
        return 0;
    }
    timer_queue->InsertTimer(
        2, user_uid, 149, delay_seconds, static_cast<unsigned int>(unique_id),
        static_cast<int>(expire_time));
    return 1;
}

int Timer_ReturnUserTimeout::registEligibilityRetry(int user_uid,
                                                     int unique_id) {
    TimerQueue* const timer_queue = G_TimerQueue();
    if (!timer_queue || user_uid < 0) return 0;
    timer_queue->InsertTimer(
        2, user_uid, 149, kEligibilityRetryDelaySeconds,
        static_cast<unsigned int>(unique_id),
        static_cast<int>(kEligibilityRetryMarker));
    return 1;
}
