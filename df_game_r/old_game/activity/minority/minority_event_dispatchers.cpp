#include "old_game/activity/minority/minority_event_dispatchers.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>

#include "common/manager/global_lifecycle.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/db/event/db_minority_event.h"
#include "old_game/activity/minority/minority_event_pending.h"
#include "old_game/activity/minority/minority_event_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"

namespace activity {
namespace minority {
namespace {

MinorityEventPendingRegistry g_pending_requests;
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
    return nonce == 0u ? 0x6d6e7279u : nonce;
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
    const uint64_t token =
        (epoch << 32u) | process_unique_sequence;
    return token == 0u ? 1u : token;
}

bool IsSelectedCharacter(CUser* user) {
    return user && user->GetUID() >= 0 && user->get_acc_id() > 0 &&
           user->getCurCharacR() && user->getCurCharacNo() > 0 &&
           user->GetServerGroup() >= 0 &&
           user->GetServerGroup() <
               minority_event_db::kMaximumServerGroupCount &&
           user->GetLoginTime() > 0 && user->GetLoginTick() > 0;
}

bool BuildRequest(CUser* user,
                  uint8_t operation,
                  uint16_t command_id,
                  uint16_t question_sequence,
                  uint16_t selected_choice,
                  minority_event_db::Request& request) {
    if (!IsSelectedCharacter(user) ||
        (!minority_event_db::IsOperationCommandPair(operation, command_id) &&
         !minority_event_db::IsStateNotificationOperation(
             operation, command_id))) {
        return false;
    }
    std::memset(&request, 0, sizeof(request));
    request.header.magic = minority_event_db::kMessageMagic;
    request.header.version = minority_event_db::kMessageVersion;
    request.header.operation = operation;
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
    request.header.command_id = command_id;
    request.question_sequence = question_sequence;
    request.selected_choice = selected_choice;
    return minority_event_db::IsValidRequest(request, user->GetUID());
}

bool SendGuard(CUser* user, PacketGuard& packet) {
    return user && packet.get() && user->Send(packet) != 0;
}

bool BuildFailure(PacketGuard& packet,
                  uint16_t command_id,
                  uint8_t error_code) {
    switch (command_id) {
    case minority_event_db::kCommandDetailResult:
        return BuildDetailResultFailureResponse(packet, error_code);
    case minority_event_db::kCommandRequestQuestion:
        return BuildQuestionFailureResponse(packet, error_code);
    case minority_event_db::kCommandQuestionAnswer:
        return BuildQuestionAnswerFailureResponse(packet, error_code);
    case minority_event_db::kCommandRequireReward:
        return BuildRewardFailureResponse(packet, error_code);
    default:
        return false;
    }
}

void SendFailure(CUser* user, uint16_t command_id, uint8_t error_code) {
    if (!user) return;
    PacketBuf storage;
    PacketGuard packet(&storage);
    if (BuildFailure(packet, command_id, error_code)) {
        (void)SendGuard(user, packet);
    }
}

uint8_t QueueRequest(CUser* user,
                     uint8_t operation,
                     uint16_t command_id,
                     uint16_t question_sequence,
                     uint16_t selected_choice) {
    minority_event_db::Request request;
    if (!BuildRequest(user, operation, command_id, question_sequence,
                      selected_choice, request)) {
        return minority_event_db::kResultInvalidRequest;
    }
    const PendingRegistrationResult registration =
        g_pending_requests.Register(request);
    if (registration == PENDING_REGISTRATION_CONFLICT) {
        return minority_event_db::kResultConflictingReplay;
    }
    if (registration != PENDING_REGISTRATION_ACCEPTED) {
        return minority_event_db::kResultInvalidRequest;
    }
    if (!minority_event_db::DBMinorityEvent::QueueRequest(
            user->GetUID(), request)) {
        (void)g_pending_requests.Cancel(
            request.header.owner_user_idx,
            request.header.operation_token);
        return minority_event_db::kResultDatabaseFailure;
    }
    return minority_event_db::kResultSuccess;
}

bool SameCurrentSession(CUser* user,
                        const minority_event_db::Result& result) {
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

bool SendStateNotification(CUser* user,
                           const minority_event_db::Result& result) {
    StateNotification notification;
    notification.phase = result.phase;
    notification.event_round = result.event_round;
    notification.result_code = result.result_code;
    notification.reward_progress = result.reward_progress;
    PacketBuf storage;
    PacketGuard packet(&storage);
    return BuildStateNotification(packet, notification) &&
           SendGuard(user, packet);
}

bool SendSuccess(CUser* user,
                 const minority_event_db::Result& result) {
    PacketBuf storage;
    PacketGuard packet(&storage);
    bool built = false;
    if (result.header.operation ==
        minority_event_db::kOperationDetailResult) {
        DetailResultResponse response;
        response.event_round = result.event_round;
        for (int sequence = 0;
             sequence < minority_event_db::kQuestionCount; ++sequence) {
            DetailRecord record;
            record.question_id = result.detail[sequence].question_id;
            for (int selection = 0;
                 selection < minority_event_db::kSelectionCount;
                 ++selection) {
                DetailSelection value;
                value.selection_id =
                    result.detail[sequence].selection_ids[selection];
                value.raw_vote_ratio =
                    result.detail[sequence].raw_vote_ratios[selection];
                record.selections.push_back(value);
            }
            record.player_selection_ordinal =
                result.detail[sequence].player_selection_ordinal;
            record.minority_selection_ordinal =
                result.detail[sequence].minority_selection_ordinal;
            response.records.push_back(record);
        }
        built = BuildDetailResultSuccessResponse(packet, response);
    } else if (result.header.operation ==
               minority_event_db::kOperationRequestQuestion) {
        QuestionResponse response;
        response.question_sequence = result.question_sequence;
        response.question_id = result.question_id;
        for (int selection = 0;
             selection < minority_event_db::kSelectionCount; ++selection) {
            response.selection_ids[selection] =
                result.question_selection_ids[selection];
        }
        built = BuildQuestionSuccessResponse(packet, response);
    } else if (result.header.operation ==
               minority_event_db::kOperationQuestionAnswer) {
        built = BuildQuestionAnswerSuccessResponse(packet);
    } else if (result.header.operation ==
               minority_event_db::kOperationRequireReward) {
        built = BuildRewardSuccessResponse(packet);
    }
    if (!built || !SendGuard(user, packet)) return false;
    // The command response is deliberately sent first.  The target client
    // applies the response handler state before consuming NOTI490.
    (void)SendStateNotification(user, result);
    return true;
}

bool QueueStateNotification(CUser* user) {
    minority_event_db::Request request;
    if (!BuildRequest(
            user, minority_event_db::kOperationStateNotification, 0u,
            0u, 0u, request)) {
        return false;
    }
    return minority_event_db::DBMinorityEvent::QueueRequest(
        user->GetUID(), request);
}

struct UserScheduleObservation {
    UserScheduleObservation()
        : account_id(0u), charac_no(0u), unique_id(0u), login_time(0u),
          login_tick(0u), schedule_id(0u), round_id(0u), phase(0u),
          delivered(false) {}

    uint32_t account_id;
    uint32_t charac_no;
    uint32_t unique_id;
    uint32_t login_time;
    uint32_t login_tick;
    uint64_t schedule_id;
    uint64_t round_id;
    uint32_t phase;
    uint32_t delivered;
};

typedef std::map<int, UserScheduleObservation> UserScheduleObservationMap;
UserScheduleObservationMap g_user_schedule_observations;

bool SameObservationSession(
    CUser* user,
    const UserScheduleObservation& observed) {
    return IsSelectedCharacter(user) &&
           observed.account_id ==
               static_cast<uint32_t>(user->get_acc_id()) &&
           observed.charac_no ==
               static_cast<uint32_t>(user->getCurCharacNo()) &&
           observed.unique_id ==
               static_cast<uint32_t>(user->get_unique_id()) &&
           observed.login_time ==
               static_cast<uint32_t>(user->GetLoginTime()) &&
           observed.login_tick ==
               static_cast<uint32_t>(user->GetLoginTick());
}

bool IsObservedScheduleState(
    CUser* user,
    const minority_event_db::ScheduleControlResult& state) {
    if (!user) return false;
    const UserScheduleObservationMap::const_iterator found =
        g_user_schedule_observations.find(user->GetUID());
    if (found == g_user_schedule_observations.end()) return false;
    const UserScheduleObservation& observed = found->second;
    return observed.delivered && SameObservationSession(user, observed) &&
           observed.schedule_id == state.schedule_id &&
           observed.round_id == state.round_id &&
           observed.phase == state.phase;
}

void RecordScheduleState(
    CUser* user,
    const minority_event_db::ScheduleControlResult& state,
    bool delivered) {
    if (!user) return;
    UserScheduleObservation& observed =
        g_user_schedule_observations[user->GetUID()];
    observed.account_id = static_cast<uint32_t>(user->get_acc_id());
    observed.charac_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    observed.unique_id =
        static_cast<uint32_t>(user->get_unique_id());
    observed.login_time = static_cast<uint32_t>(user->GetLoginTime());
    observed.login_tick = static_cast<uint32_t>(user->GetLoginTick());
    observed.schedule_id = state.schedule_id;
    observed.round_id = state.round_id;
    observed.phase = state.phase;
    observed.delivered = delivered;
}

void MarkStateNotificationDelivered(
    CUser* user,
    const minority_event_db::Result& result) {
    if (!user) return;
    UserScheduleObservationMap::iterator found =
        g_user_schedule_observations.find(user->GetUID());
    if (found == g_user_schedule_observations.end()) return;
    UserScheduleObservation& observed = found->second;
    if (SameObservationSession(user, observed) &&
        observed.round_id == result.round_id &&
        observed.phase == result.phase) {
        observed.delivered = true;
    }
}

bool IsExpectedStateNotification(
    CUser* user,
    const minority_event_db::Result& result) {
    if (!user) return false;
    const UserScheduleObservationMap::const_iterator found =
        g_user_schedule_observations.find(user->GetUID());
    if (found == g_user_schedule_observations.end()) return false;
    const UserScheduleObservation& observed = found->second;
    return !observed.delivered && SameObservationSession(user, observed) &&
           observed.round_id == result.round_id &&
           observed.phase == result.phase;
}

struct BroadcastScheduleState {
    explicit BroadcastScheduleState(
        const minority_event_db::ScheduleControlResult& value)
        : state(value) {}

    void operator()(CUser* user) const {
        if (!IsSelectedCharacter(user) ||
            user->GetServerGroup() != state.server_group ||
            IsObservedScheduleState(user, state)) {
            return;
        }
        if (state.phase == minority_event_db::kPhaseResult) {
            if (QueueStateNotification(user)) {
                // Mark pending, not delivered.  A lost DB response is retried
                // on the next poll and only the actual NOTI490 send closes it.
                RecordScheduleState(user, state, false);
            }
            return;
        }
        minority_event_db::Result result;
        std::memset(&result, 0, sizeof(result));
        result.phase = state.phase;
        result.event_round = state.event_round;
        if (SendStateNotification(user, result)) {
            RecordScheduleState(user, state, true);
        }
    }

    minority_event_db::ScheduleControlResult state;
};

void PublishScheduleState(
    const minority_event_db::ScheduleControlResult& result) {
    GameWorld* const world = G_GameWorld();
    if (world) {
        world->ProcessAllUsers(BroadcastScheduleState(result));
    }
}

void DispatchEmptyRequest(CUser* user,
                          PacketBuf& packet,
                          uint8_t operation,
                          uint16_t command_id,
                          bool (*reader)(PacketBuf&)) {
    if (!reader(packet)) {
        SendFailure(user, command_id,
                    minority_event_db::kResultInvalidRequest);
        return;
    }
    const uint8_t failure = QueueRequest(
        user, operation, command_id, 0u, 0u);
    if (failure != minority_event_db::kResultSuccess) {
        SendFailure(user, command_id, failure);
    }
}

}  // namespace
}  // namespace minority
}  // namespace activity

Dispatcher_MinorityDetailResult::Dispatcher_MinorityDetailResult()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}
Dispatcher_MinorityDetailResult::~Dispatcher_MinorityDetailResult() {}

int Dispatcher_MinorityDetailResult::dispatch_sig(CUser* user,
                                                    PacketBuf& packet) {
    activity::minority::DispatchEmptyRequest(
        user, packet, minority_event_db::kOperationDetailResult,
        minority_event_db::kCommandDetailResult,
        activity::minority::ReadDetailResultRequest);
    return 0;
}

int Dispatcher_MinorityDetailResult::read(PacketBuf& packet,
                                           MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_MinorityDetailResult::process(CUser* user,
                                              MSG_BASE& message,
                                              ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_MinorityRequestQuestion::Dispatcher_MinorityRequestQuestion()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}
Dispatcher_MinorityRequestQuestion::~Dispatcher_MinorityRequestQuestion() {}

int Dispatcher_MinorityRequestQuestion::dispatch_sig(CUser* user,
                                                       PacketBuf& packet) {
    activity::minority::DispatchEmptyRequest(
        user, packet, minority_event_db::kOperationRequestQuestion,
        minority_event_db::kCommandRequestQuestion,
        activity::minority::ReadQuestionRequest);
    return 0;
}

int Dispatcher_MinorityRequestQuestion::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_MinorityRequestQuestion::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_MinorityQuestionAnswer::Dispatcher_MinorityQuestionAnswer()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}
Dispatcher_MinorityQuestionAnswer::~Dispatcher_MinorityQuestionAnswer() {}

int Dispatcher_MinorityQuestionAnswer::dispatch_sig(CUser* user,
                                                      PacketBuf& packet) {
    activity::minority::QuestionAnswerRequest answer;
    if (!activity::minority::ReadQuestionAnswerRequest(packet, &answer)) {
        activity::minority::SendFailure(
            user, minority_event_db::kCommandQuestionAnswer,
            minority_event_db::kResultInvalidRequest);
        return 0;
    }
    const uint8_t failure = activity::minority::QueueRequest(
        user, minority_event_db::kOperationQuestionAnswer,
        minority_event_db::kCommandQuestionAnswer,
        answer.question_sequence, answer.selected_choice);
    if (failure != minority_event_db::kResultSuccess) {
        activity::minority::SendFailure(
            user, minority_event_db::kCommandQuestionAnswer, failure);
    }
    return 0;
}

int Dispatcher_MinorityQuestionAnswer::read(PacketBuf& packet,
                                             MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_MinorityQuestionAnswer::process(CUser* user,
                                                MSG_BASE& message,
                                                ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_MinorityRequireReward::Dispatcher_MinorityRequireReward()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}
Dispatcher_MinorityRequireReward::~Dispatcher_MinorityRequireReward() {}

int Dispatcher_MinorityRequireReward::dispatch_sig(CUser* user,
                                                     PacketBuf& packet) {
    activity::minority::DispatchEmptyRequest(
        user, packet, minority_event_db::kOperationRequireReward,
        minority_event_db::kCommandRequireReward,
        activity::minority::ReadRewardRequest);
    return 0;
}

int Dispatcher_MinorityRequireReward::read(PacketBuf& packet,
                                            MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_MinorityRequireReward::process(CUser* user,
                                               MSG_BASE& message,
                                               ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

InterMinorityEvent::InterMinorityEvent()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              minority_event_db::kTaiwanInnerCode)) {}
InterMinorityEvent::~InterMinorityEvent() {}

int InterMinorityEvent::dispatch_sig(CUser* user,
                                     char* payload,
                                     int payload_size) {
    (void)user;
    if (!payload) {
        return 0;
    }
    if (payload_size == static_cast<int>(
            sizeof(minority_event_db::ScheduleControlResult))) {
        minority_event_db::ScheduleControlResult control;
        std::memcpy(&control, payload, sizeof(control));
        if (minority_event_db::IsValidScheduleControlResult(control) &&
            control.result == minority_event_db::kResultSuccess) {
            // DISPATCH_Q has one game-thread owner.  Per-session observations
            // allow late joins and retry a lost DB/result fan-out without
            // duplicating a state already delivered to the same login.
            activity::minority::PublishScheduleState(control);
        }
        return 0;
    }
    if (payload_size !=
        static_cast<int>(sizeof(minority_event_db::Result))) {
        return 0;
    }
    minority_event_db::Result result;
    std::memcpy(&result, payload, sizeof(result));
    if (!minority_event_db::IsValidResultEnvelope(result)) return 0;

    // Resolve the current owner from the routed UID before consulting any
    // response field.  No DB-thread CUser pointer is ever retained.
    CGameManager* const manager = G_CGameManager();
    CUser* const current = manager
        ? manager->getUser(result.header.owner_user_idx, 0) : 0;
    if (!activity::minority::SameCurrentSession(current, result)) {
        return 0;
    }
    if (minority_event_db::IsStateNotificationOperation(
            result.header.operation, result.header.command_id)) {
        if (result.result == minority_event_db::kResultSuccess &&
            activity::minority::IsExpectedStateNotification(
                current, result)) {
            if (activity::minority::SendStateNotification(
                    current, result)) {
                activity::minority::MarkStateNotificationDelivered(
                    current, result);
            }
        }
        return 0;
    }
    minority_event_db::Request request;
    if (!activity::minority::g_pending_requests.Consume(result, &request)) {
        return 0;
    }
    if (result.result != minority_event_db::kResultSuccess) {
        activity::minority::SendFailure(
            current, result.header.command_id, result.result);
        return 0;
    }
    (void)activity::minority::SendSuccess(current, result);
    return 0;
}
