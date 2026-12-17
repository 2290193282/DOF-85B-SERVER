#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_DISPATCHERS_H_

#include <stdint.h>

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_ReturnUserRewardRequest
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_ReturnUserRewardRequest();
    virtual ~Dispatcher_ReturnUserRewardRequest();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class InterReturnUserReward : public TaiwanInterfaceInterDispatcher {
public:
    InterReturnUserReward();
    virtual ~InterReturnUserReward();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

namespace return_user_reward {

// Sends the DNF12 one-byte NOTI565 snapshot.  It is safe to call both at
// account-login completion and again after character selection; the target
// handler treats it as an idempotent state assignment.
bool SendCurrentRewardState(CUser* user);
bool SendReturnUserRemainingTime(CUser* user, uint32_t remaining_seconds);
bool SendReturnUserLoginSignal(CUser* user);
bool SendReturnUserLoginSignalOnce(CUser* user);

// Starts the account-only durable eligibility prepare discovered during
// login. No eligible NOTI is published before its DB acknowledgement.
bool BeginEligibilityPrepare(CUser* user, int proposed_expire_time);

// TIMER_MESSAGE 149 calls this only for the private eligibility-retry marker.
// It rotates the operation token after the pending deadline and replays the
// idempotent account-period prepare until its durable acknowledgement arrives.
bool RetryEligibilityPrepare(CUser* user);

// Character-ready idempotent snapshot publisher. It withholds both NOTI304
// and NOTI565 while an eligibility prepare is in flight, then publishes the
// remaining time before the reward state so early/late DB acknowledgements
// converge on the same client-visible snapshot.
bool PublishCurrentRewardState(CUser* user);

// Called by the outer Taiwan Inter router before it drops a result whose
// routed CUser disconnected. Only an exact owner/token result is consumed.
bool DrainMissingUserReply(int code, int user_idx,
                           const char* payload, int payload_size);

}  // namespace return_user_reward

#if defined(__i386__)
static_assert(sizeof(Dispatcher_ReturnUserRewardRequest) == 0x04u,
              "CMD640 dispatcher must remain vptr-only on i386");
static_assert(sizeof(InterReturnUserReward) == 0x08u,
              "return-user reward Inter owner must preserve base ABI");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_DISPATCHERS_H_
