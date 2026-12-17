#include "old_game/activity/return_user/return_user_reward_dispatchers.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>

#include "common/manager/global_lifecycle.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/event/return_user_reward_event_script.h"
#include "old_data/db/event/db_return_user_reward.h"
#include "old_game/activity/return_user/return_user_eligibility_pending.h"
#include "old_game/activity/return_user/return_user_eligibility_lifecycle.h"
#include "old_game/activity/return_user/return_user_login_signal_gate.h"
#include "old_game/activity/return_user/return_user_reward_pending.h"
#include "old_game/activity/return_user/return_user_reward_policy.h"
#include "old_game/activity/return_user/return_user_reward_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/timer_return_user_timeout.h"

namespace return_user_reward {
namespace {

PendingRegistry g_pending_requests;
EligibilityPendingRegistry g_eligibility_pending_requests;
ReturnUserLoginSignalGate g_login_signal_gate;
std::atomic<uint32_t> g_operation_sequence(1u);

uint32_t MakeProcessNonce() {
    const uint64_t ticks = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const uintptr_t address =
        reinterpret_cast<uintptr_t>(&g_operation_sequence);
    uint32_t nonce = static_cast<uint32_t>(ticks) ^
                     static_cast<uint32_t>(ticks >> 32u) ^
                     static_cast<uint32_t>(address) ^
                     static_cast<uint32_t>(address >> 16u);
    return nonce == 0u ? 0x72777264u : nonce;
}

const uint32_t g_process_nonce = MakeProcessNonce();

uint64_t AllocateOperationToken() {
    uint32_t sequence =
        g_operation_sequence.fetch_add(1u, std::memory_order_relaxed);
    if (sequence == 0u) {
        sequence =
            g_operation_sequence.fetch_add(1u, std::memory_order_relaxed);
    }
    const uint64_t epoch = static_cast<uint64_t>(std::time(0));
    const uint32_t process_unique_sequence =
        sequence * 0x9e3779b9u ^ g_process_nonce;
    const uint64_t token = (epoch << 32u) | process_unique_sequence;
    return token == 0u ? 1u : token;
}

bool IsSelectedCharacter(CUser* user) {
    return user && user->get_state() == 3 && user->GetUID() >= 0 &&
           user->get_acc_id() > 0 && user->getCurCharacR() &&
           user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 &&
           user->GetServerGroup() <
               return_user_reward_db::kMaximumServerGroupCount &&
           user->GetLoginTime() > 0 && user->GetLoginTick() > 0;
}

bool IsCurrentAccountSession(CUser* user) {
    return user && user->GetUID() >= 0 && user->get_acc_id() > 0 &&
           user->GetServerGroup() >= 0 &&
           user->GetServerGroup() <
               return_user_reward_db::kMaximumServerGroupCount &&
           user->GetLoginTime() > 0;
}

bool BuildLoginSignalSession(CUser* user,
                             ReturnUserLoginSignalSession* session) {
    if (!session || !IsSelectedCharacter(user)) return false;
    session->owner_user_idx = user->GetUID();
    session->server_group = user->GetServerGroup();
    session->account_id = static_cast<uint32_t>(user->get_acc_id());
    session->charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    session->login_time = static_cast<uint32_t>(user->GetLoginTime());
    session->login_tick = static_cast<uint32_t>(user->GetLoginTick());
    session->unique_id = user->get_unique_id();
    return true;
}

uint8_t CurrentRewardState(CUser* user) {
    if (!user || !user->IsReturnUser()) {
        return static_cast<uint8_t>(
            return_user_reward_db::kRewardStateNotTarget);
    }
    return static_cast<uint8_t>(
        user->IsReturnUserFirstLogin()
            ? return_user_reward_db::kRewardStateEligible
            : return_user_reward_db::kRewardStateReceived);
}

bool SendGuard(CUser* user, PacketGuard& packet) {
    return user && packet.get() && user->Send(packet) != 0;
}

void SendFailure(CUser* user, uint8_t error_code) {
    if (!user) return;
    PacketBuf storage;
    PacketGuard packet(&storage);
    if (BuildRewardResponse(packet, false, error_code)) {
        (void)SendGuard(user, packet);
    }
}

bool BuildRequest(CUser* user,
                  return_user_reward_db::Request& request) {
    CDataManager* const data_manager = G_CDataManager();
    const ReturnUserRewardEventConfig* const config =
        data_manager
            ? data_manager->get_return_user_reward_event_config()
            : 0;
    const int expire_time = user ? user->GetReturnUserExpireTime() : 0;
    const int current_time = GlobalData::s_systemTime_.getCurSec();
    if (!IsSelectedCharacter(user) || !user->IsReturnUser() ||
        !user->IsReturnUserFirstLogin() || expire_time <= current_time ||
        !config || !config->isValid() ||
        !data_manager->find_item(
            static_cast<int>(config->return_reward_item_id))) {
        return false;
    }

    std::memset(&request, 0, sizeof(request));
    request.header.magic = return_user_reward_db::kMessageMagic;
    request.header.version = return_user_reward_db::kMessageVersion;
    request.header.command_id =
        return_user_reward_db::kCommandRequestReward;
    request.header.operation_token = AllocateOperationToken();
    request.header.server_group = user->GetServerGroup();
    request.header.owner_user_idx = user->GetUID();
    request.header.account_id =
        static_cast<uint32_t>(user->get_acc_id());
    request.header.charac_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    request.header.login_time =
        static_cast<uint32_t>(user->GetLoginTime());
    request.header.login_tick =
        static_cast<uint32_t>(user->GetLoginTick());
    request.expected_return_expire_time =
        static_cast<uint32_t>(expire_time);
    request.reward_item_id = config->return_reward_item_id;
    request.reward_item_count = config->return_reward_item_count;
    return return_user_reward_db::IsValidRequest(
        request, user->GetUID());
}

bool BuildEligibilityRequest(
    CUser* user, int proposed_expire_time,
    return_user_reward_db::EligibilityRequest& request) {
    const int current_time = GlobalData::s_systemTime_.getCurSec();
    if (!IsCurrentAccountSession(user) ||
        proposed_expire_time <= current_time) {
        return false;
    }
    std::memset(&request, 0, sizeof(request));
    request.header.magic = return_user_reward_db::kMessageMagic;
    request.header.version = return_user_reward_db::kMessageVersion;
    request.header.command_id =
        return_user_reward_db::kInternalCommandPrepareEligibility;
    request.header.operation_token = AllocateOperationToken();
    request.header.server_group = user->GetServerGroup();
    request.header.owner_user_idx = user->GetUID();
    request.header.account_id =
        static_cast<uint32_t>(user->get_acc_id());
    request.header.charac_no = 0u;
    request.header.login_time =
        static_cast<uint32_t>(user->GetLoginTime());
    // Eligibility is discovered before a character is selected.  A zero
    // login tick is the explicit account-session discriminator; CMD640 keeps
    // the non-zero character login tick contract.
    request.header.login_tick = 0u;
    request.proposed_return_expire_time =
        static_cast<uint32_t>(proposed_expire_time);
    return return_user_reward_db::IsValidEligibilityRequest(
        request, user->GetUID());
}

bool SameCurrentSession(CUser* user,
                        const return_user_reward_db::Result& result) {
    return IsSelectedCharacter(user) &&
           user->GetUID() == result.header.owner_user_idx &&
           user->GetServerGroup() == result.header.server_group &&
           static_cast<uint32_t>(user->get_acc_id()) ==
               result.header.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) ==
               result.header.charac_no &&
           static_cast<uint32_t>(user->GetLoginTime()) ==
               result.header.login_time &&
           static_cast<uint32_t>(user->GetLoginTick()) ==
               result.header.login_tick;
}

bool SameCurrentAccountSession(
    CUser* user,
    const return_user_reward_db::EligibilityResult& result) {
    return IsCurrentAccountSession(user) &&
           user->GetUID() == result.header.owner_user_idx &&
           user->GetServerGroup() == result.header.server_group &&
           static_cast<uint32_t>(user->get_acc_id()) ==
               result.header.account_id &&
           static_cast<uint32_t>(user->GetLoginTime()) ==
               result.header.login_time &&
           result.header.login_tick == 0u;
}

uint8_t QueueRewardRequest(CUser* user) {
    return_user_reward_db::Request request;
    if (!BuildRequest(user, request)) {
        return return_user_reward_db::kResultNotEligible;
    }
    const PendingRegistrationResult registration =
        g_pending_requests.Register(request);
    if (registration == PENDING_REGISTRATION_CONFLICT) {
        return return_user_reward_db::kResultConflictingReplay;
    }
    if (registration == PENDING_REGISTRATION_BUSY) {
        return return_user_reward_db::kResultRequestPending;
    }
    if (registration != PENDING_REGISTRATION_ACCEPTED) {
        return return_user_reward_db::kResultInvalidRequest;
    }
    if (!return_user_reward_db::DBReturnUserReward::QueueRequest(
            user->GetUID(), request)) {
        (void)g_pending_requests.Cancel(
            request.header.owner_user_idx,
            request.header.operation_token);
        return return_user_reward_db::kResultDatabaseFailure;
    }
    return return_user_reward_db::kResultSuccess;
}

}  // namespace

bool SendCurrentRewardState(CUser* user) {
    if (!user) return false;
    PacketBuf storage;
    PacketGuard packet(&storage);
    return BuildRewardStateNotification(packet, CurrentRewardState(user)) &&
           SendGuard(user, packet);
}

bool ShouldPreserveAccountLastPlayTime(uint32_t account_id) {
    return g_eligibility_pending_requests.HasAccount(account_id);
}

void ResolveAccountEligibilityIntent(uint32_t account_id) {
    (void)g_eligibility_pending_requests.CancelAccount(account_id);
}

bool SendReturnUserRemainingTime(CUser* user,
                                 uint32_t remaining_seconds) {
    if (!user) return false;
    PacketBuf storage;
    PacketGuard packet(&storage);
    return BuildReturnUserRemainingTimeNotification(
               packet, remaining_seconds) &&
           SendGuard(user, packet);
}

bool SendReturnUserLoginSignal(CUser* user) {
    if (!user) return false;
    PacketBuf storage;
    PacketGuard packet(&storage);
    return BuildReturnUserLoginNotification(packet) &&
           SendGuard(user, packet);
}

bool SendReturnUserLoginSignalOnce(CUser* user) {
    ReturnUserLoginSignalSession session;
    if (!BuildLoginSignalSession(user, &session)) return false;
    if (!g_login_signal_gate.TryReserve(session)) return true;
    if (SendReturnUserLoginSignal(user)) return true;
    (void)g_login_signal_gate.Cancel(session);
    return false;
}

bool BeginEligibilityPrepare(CUser* user, int proposed_expire_time) {
    return_user_reward_db::EligibilityRequest request;
    if (!BuildEligibilityRequest(user, proposed_expire_time, request)) {
        return false;
    }
    const EligibilityPendingRegistrationResult registration =
        g_eligibility_pending_requests.Register(request);
    if (registration == ELIGIBILITY_PENDING_BUSY) {
        // Account-login identity is second-granularity and intentionally has
        // character login_tick=0. If a routed UID is reused in that same
        // second, move the retry driver to the current socket generation;
        // the old timer will fail its unique-id guard and stop.
        Timer_ReturnUserTimeout::registEligibilityRetry(
            user->GetUID(), user->get_unique_id());
        return true;
    }
    if (registration != ELIGIBILITY_PENDING_ACCEPTED) return false;
    // Keep the pending owner even if this particular queue insertion fails:
    // the retry timer will rotate the token and replay the idempotent period.
    (void)return_user_reward_db::DBReturnUserReward::
        QueueEligibilityRequest(user->GetUID(), request);
    Timer_ReturnUserTimeout::registEligibilityRetry(
        user->GetUID(), user->get_unique_id());
    return true;
}

bool RetryEligibilityPrepare(CUser* user) {
    if (!IsCurrentAccountSession(user)) return false;
    return_user_reward_db::EligibilityRequest request;
    const EligibilityPendingRecoveryResult recovery =
        g_eligibility_pending_requests.PrepareRetry(
            user->GetUID(), user->GetServerGroup(),
            static_cast<uint32_t>(user->get_acc_id()),
            static_cast<uint32_t>(user->GetLoginTime()),
            AllocateOperationToken(), &request);
    if (recovery == ELIGIBILITY_RECOVERY_NONE) return true;
    if (recovery == ELIGIBILITY_RECOVERY_INVALID) return false;
    if (recovery == ELIGIBILITY_RECOVERY_READY) {
        if (request.header.server_group != user->GetServerGroup() ||
            request.header.owner_user_idx != user->GetUID() ||
            request.header.account_id !=
                static_cast<uint32_t>(user->get_acc_id()) ||
            request.header.login_time !=
                static_cast<uint32_t>(user->GetLoginTime()) ||
            request.header.login_tick != 0u) {
            (void)g_eligibility_pending_requests.Cancel(
                request.header.owner_user_idx,
                request.header.operation_token);
            return false;
        }
        (void)return_user_reward_db::DBReturnUserReward::
            QueueEligibilityRequest(user->GetUID(), request);
    }
    Timer_ReturnUserTimeout::registEligibilityRetry(
        user->GetUID(), user->get_unique_id());
    return true;
}

bool PublishCurrentRewardState(CUser* user) {
    if (!IsSelectedCharacter(user)) return false;
    if (g_eligibility_pending_requests.HasSession(
            user->GetUID(), user->GetServerGroup(),
            static_cast<uint32_t>(user->get_acc_id()),
            static_cast<uint32_t>(user->GetLoginTime()))) {
        return true;
    }
    const int current_time = GlobalData::s_systemTime_.getCurSec();
    if (user->IsReturnUser()) {
        if (user->GetReturnUserExpireTime() <= current_time) {
            user->ResetReturnUser();
        }
    }
    ReturnUserClientSnapshot snapshot;
    if (!TryBuildClientSnapshot(
            true, false, user->IsReturnUser() != 0,
            user->IsReturnUserFirstLogin() != 0, current_time,
            user->GetReturnUserExpireTime(), &snapshot)) {
        return false;
    }
    if (snapshot.schedule_expiry) {
        Timer_ReturnUserTimeout::registNextTimer(
            user->GetUID(), user->get_unique_id(),
            user->GetReturnUserExpireTime());
    }
    return SendReturnUserRemainingTime(user, snapshot.remaining_seconds) &&
           SendCurrentRewardState(user);
}

bool DrainMissingUserReply(int code, int user_idx,
                           const char* payload, int payload_size) {
    if (code != return_user_reward_db::kTaiwanInnerCode || !payload ||
        user_idx < 0) {
        return false;
    }
    if (payload_size == static_cast<int>(
                            sizeof(return_user_reward_db::Result))) {
        return_user_reward_db::Result result;
        std::memcpy(&result, payload, sizeof(result));
        if (result.header.owner_user_idx != user_idx) return false;
        return_user_reward_db::Request request;
        return g_pending_requests.Consume(result, &request);
    }
    if (payload_size == static_cast<int>(sizeof(
                            return_user_reward_db::EligibilityResult))) {
        return_user_reward_db::EligibilityResult result;
        std::memcpy(&result, payload, sizeof(result));
        if (result.header.owner_user_idx != user_idx) return false;
        return_user_reward_db::EligibilityRequest request;
        bool retained_for_retry = false;
        const bool consumed = g_eligibility_pending_requests.
            ConsumeOrRetainDatabaseFailure(
                result, AllocateOperationToken(), &request,
                &retained_for_retry);
        // Consume only the exact missing-user owner. A reconnect may already
        // have a distinct pending session for the same account; deleting it
        // here would strand that live session after its own result arrives.
        return consumed;
    }
    return false;
}

}  // namespace return_user_reward

Dispatcher_ReturnUserRewardRequest::Dispatcher_ReturnUserRewardRequest()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_ReturnUserRewardRequest::~Dispatcher_ReturnUserRewardRequest() {}

int Dispatcher_ReturnUserRewardRequest::dispatch_sig(CUser* user,
                                                       PacketBuf& packet) {
    if (!return_user_reward::ReadRewardRequest(packet)) {
        return_user_reward::SendFailure(
            user, return_user_reward_db::kResultInvalidRequest);
        return 0;
    }
    const uint8_t failure =
        return_user_reward::QueueRewardRequest(user);
    if (failure != return_user_reward_db::kResultSuccess) {
        return_user_reward::SendFailure(user, failure);
    }
    return 0;
}

int Dispatcher_ReturnUserRewardRequest::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_ReturnUserRewardRequest::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

InterReturnUserReward::InterReturnUserReward()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              return_user_reward_db::kTaiwanInnerCode)) {}

InterReturnUserReward::~InterReturnUserReward() {}

int InterReturnUserReward::dispatch_sig(CUser* user,
                                        char* payload,
                                        int payload_size) {
    (void)user;
    if (!payload) {
        return 0;
    }
    if (payload_size == static_cast<int>(sizeof(
                            return_user_reward_db::EligibilityResult))) {
        return_user_reward_db::EligibilityResult result;
        std::memcpy(&result, payload, sizeof(result));
        if (!return_user_reward_db::IsValidEligibilityResult(result)) {
            return 0;
        }
        return_user_reward_db::EligibilityRequest request;
        bool retained_for_retry = false;
        if (!return_user_reward::g_eligibility_pending_requests.
                ConsumeOrRetainDatabaseFailure(
                    result, return_user_reward::AllocateOperationToken(),
                    &request, &retained_for_retry)) {
            return 0;
        }
        CGameManager* const manager = G_CGameManager();
        CUser* const current = manager
            ? manager->getUser(result.header.owner_user_idx, 0)
            : 0;
        if (!return_user_reward::SameCurrentAccountSession(
                current, result)) {
            return 0;
        }
        if (result.result != return_user_reward_db::kResultSuccess) {
            if (retained_for_retry) {
                // The initial/previous retry timer is already the sole
                // driver.  Renewing the pending deadline above is enough;
                // adding another timer here would multiply under DB faults.
                return 0;
            }
            current->ResetReturnUser();
            if (return_user_reward::IsSelectedCharacter(current)) {
                (void)return_user_reward::PublishCurrentRewardState(current);
            }
            return 0;
        }
        current->SetReturnUser();
        current->SetReturnUserExpireTime(
            static_cast<int>(result.return_expire_time));
        current->SetReturnUserFirstUserLogin(
            result.reward_state ==
            return_user_reward_db::kRewardStateEligible);
        // Only an exact live-session success proves that this account has
        // converged on durable authority. Clear older disconnected intents
        // now; missing-user and failure replies intentionally never do this.
        (void)return_user_reward::g_eligibility_pending_requests.
            CancelAccount(result.header.account_id);
        if (return_user_reward::IsSelectedCharacter(current) &&
            return_user_reward::PublishCurrentRewardState(current)) {
            current->sendReturnUserFirstLogin();
        }
        return 0;
    }
    if (payload_size !=
        static_cast<int>(sizeof(return_user_reward_db::Result))) {
        return 0;
    }
    return_user_reward_db::Result result;
    std::memcpy(&result, payload, sizeof(result));
    if (!return_user_reward_db::IsValidResultEnvelope(result)) return 0;

    return_user_reward_db::Request request;
    if (!return_user_reward::g_pending_requests.Consume(result, &request)) {
        return 0;
    }
    // Consume the exact owner/token before resolving the live CUser. A DB
    // result that arrives after disconnect must drain its pending entry and
    // must never retain a stale UID/session owner indefinitely.
    CGameManager* const manager = G_CGameManager();
    CUser* const current = manager
        ? manager->getUser(result.header.owner_user_idx, 0)
        : 0;
    if (!return_user_reward::SameCurrentSession(current, result)) {
        return 0;
    }

    if (result.result != return_user_reward_db::kResultSuccess) {
        if (result.result ==
            return_user_reward_db::kResultAlreadyReceived) {
            current->SetReturnUserFirstUserLogin(false);
        } else if (result.result ==
                   return_user_reward_db::kResultNotEligible) {
            current->ResetReturnUser();
        }
        return_user_reward::SendFailure(current, result.result);
        (void)return_user_reward::PublishCurrentRewardState(current);
        return 0;
    }

    PacketBuf storage;
    PacketGuard response(&storage);
    if (!return_user_reward::BuildRewardResponse(
            response, true, return_user_reward_db::kResultSuccess) ||
        !return_user_reward::SendGuard(current, response)) {
        // Delivery is durable.  The same CMD640 can safely retry and recover
        // the response through its deterministic claim/mail identity.
        return 0;
    }
    current->SetReturnUserFirstUserLogin(false);
    (void)return_user_reward::PublishCurrentRewardState(current);
    return 0;
}
