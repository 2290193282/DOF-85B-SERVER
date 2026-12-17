#include "old_game/activity/reward/gunner_second_awakening_event_packet_dispatchers.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/activity/reward/gunner_second_awakening_event_protocol.h"
#include "old_game/player/core/cuser.h"

#include <stdint.h>

namespace {

// Both target handlers explicitly recognize framework error 1.  The name is
// intentionally transport-local: no unsupported business meaning is assigned
// to this byte.
const uint8_t kClientHandledUnavailableError = 1u;

bool SendUserRewardUnavailable(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !gunner_second_awakening_event_protocol::BuildUserRewardResponse(
            *response.get(), false, kClientHandledUnavailableError)) {
        return false;
    }
    return user->Send(response) != 0;
}

bool SendClearRewardUnavailable(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !gunner_second_awakening_event_protocol::BuildClearRewardResponse(
            *response.get(), false, kClientHandledUnavailableError)) {
        return false;
    }
    return user->Send(response) != 0;
}

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

}  // namespace

Dispatcher_GunnerSecondAwakeningUserReward::
    Dispatcher_GunnerSecondAwakeningUserReward()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_GunnerSecondAwakeningUserReward::
    ~Dispatcher_GunnerSecondAwakeningUserReward() {}

int Dispatcher_GunnerSecondAwakeningUserReward::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    (void)packet;

    // P1 fail-closed before parsing or mutation.  The target proves the CMD677
    // registration and response envelope, but its protected/dynamic request
    // producer is not attributable, so even a zero-length request must not be
    // assumed.  The official baseline also has no user-reward state owner,
    // idempotency key, DB transaction or reconnect recovery contract.
    (void)SendUserRewardUnavailable(user);
    return 0;
}

int Dispatcher_GunnerSecondAwakeningUserReward::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_GunnerSecondAwakeningUserReward::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_GunnerSecondAwakeningClearReward::
    Dispatcher_GunnerSecondAwakeningClearReward()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_GunnerSecondAwakeningClearReward::
    ~Dispatcher_GunnerSecondAwakeningClearReward() {}

int Dispatcher_GunnerSecondAwakeningClearReward::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    gunner_second_awakening_event_protocol::ClearRewardRequest request;
    const bool exact_target_request =
        gunner_second_awakening_event_protocol::ReadClearRewardRequest(
            packet, &request);
    (void)exact_target_request;

    // P1 fail-closed after exact transport decoding.  The target PVF proves
    // five item identifiers and nine clear-count thresholds, and the baseline
    // can persist the raw clear count.  It does not prove the claimed-mask
    // owner, eligibility transaction, inventory grant/mail fallback,
    // at-most-once DB commit or reconnect recovery.  Never grant from the PVF
    // list alone.
    (void)SendClearRewardUnavailable(user);
    return 0;
}

int Dispatcher_GunnerSecondAwakeningClearReward::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_GunnerSecondAwakeningClearReward::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    return ProcessUnused(user, message, param);
}
