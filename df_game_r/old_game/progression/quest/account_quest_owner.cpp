#include "old_game/progression/quest/account_quest_owner.h"

#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/quest/account_quest_state.h"
#include "old_data/db/quest/db_update_quest.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_command_response_protocol.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/progression/quest/special_quest_status.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <atomic>
#include <chrono>
#include <cstring>

int checkAcceptableQuest(
    const Quest* quest,
    const WongWork::CQuestClear& cleared_quests,
    const stSelectQuestParam& parameter);

namespace account_quest {
namespace {

static_assert(account_quest_db::kTaiwanInnerCode ==
                  static_cast<int>(TaiwanInternalPack::ACCOUNT_QUEST_STATE),
              "account quest Inter inner-code owner drifted");

std::atomic<uint32_t> g_operation_sequence(1u);

uint64_t AllocateOperationToken() {
    uint32_t sequence = g_operation_sequence.fetch_add(
        1u, std::memory_order_relaxed);
    if (sequence == 0u) {
        sequence = g_operation_sequence.fetch_add(
            1u, std::memory_order_relaxed);
    }
    const uint64_t ticks = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const uint64_t token =
        (ticks << 17u) ^ static_cast<uint64_t>(sequence) ^
        0x4151535400000000ULL;
    return token != 0u ? token : 0x4151535400000001ULL;
}

void FillHeader(CUser* user,
                uint8_t operation,
                uint16_t command,
                account_quest_db::MessageHeader& header) {
    std::memset(&header, 0, sizeof(header));
    header.magic = account_quest_db::kMessageMagic;
    header.version = account_quest_db::kMessageVersion;
    header.operation = operation;
    header.operation_token = AllocateOperationToken();
    header.server_group = user->GetServerGroup();
    header.owner_user_idx = user->GetUID();
    header.session_increment_id =
        static_cast<uint32_t>(user->GetIncreID());
    header.account_id = static_cast<uint32_t>(user->get_acc_id());
    header.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    header.command_id = command;
}

bool SameHeader(const account_quest_db::MessageHeader& left,
                const account_quest_db::MessageHeader& right) {
    return std::memcmp(&left, &right, sizeof(left)) == 0;
}

bool SameLiveIdentity(CUser* user,
                      const account_quest_db::MessageHeader& header) {
    return user && user->GetUID() == header.owner_user_idx &&
           static_cast<uint32_t>(user->GetIncreID()) ==
               header.session_increment_id &&
           static_cast<uint32_t>(user->get_acc_id()) == header.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) == header.charac_no &&
           user->GetServerGroup() == header.server_group;
}

Quest* FindAccountQuest(uint32_t quest_index) {
    Quest* const quest = G_CDataManager()
                             ? G_CDataManager()->find_quest(
                                   static_cast<int>(quest_index))
                             : 0;
    return quest && quest->account_quest ? quest : 0;
}

int FindProjectionSlot(const UserQuest& projection, uint32_t quest_index) {
    for (int slot = 0; slot < 20; ++slot) {
        if (projection.play_quest[slot] == quest_index) return slot;
    }
    return -1;
}

int FindFreeProjectionSlot(const UserQuest& projection) {
    for (int slot = 0; slot < 20; ++slot) {
        if (projection.play_quest[slot] == 0u) return slot;
    }
    return -1;
}

uint8_t ErrorForResult(uint8_t result) {
    switch (result) {
        case account_quest_db::kResultOwnerRevisionConflict:
        case account_quest_db::kResultStateRevisionConflict:
            return 22u;
        case account_quest_db::kResultCollisionQuestCleared:
            return 18u;
        case account_quest_db::kResultCapacityExceeded:
            return 4u;
        case account_quest_db::kResultFeatureDisabled:
            return 22u;
        default:
            return 1u;
    }
}

bool BuildMutationSuccess(
    const account_quest_db::MutationResult& result,
    PacketGuard& response) {
    if (result.quest_index > 0xffffu) return false;
    const uint16_t quest_index = static_cast<uint16_t>(result.quest_index);
    if (result.header.operation == account_quest_db::kOperationAccept) {
        return quest_command_response::BuildAcceptQuestSuccess(
            *response.get(), quest_index, result.trigger_value, 0, 0u);
    }
    if (result.header.operation == account_quest_db::kOperationGiveup) {
        return quest_command_response::BuildGiveUpQuestSuccess(
            *response.get(), quest_index);
    }
    if (result.header.operation == account_quest_db::kOperationTrigger) {
        return quest_command_response::BuildSetQuestTriggerSuccess(
            *response.get(), quest_index, result.trigger_value);
    }
    return false;
}

bool SendMutationFailure(CUser* user,
                         uint16_t command,
                         uint8_t error_code) {
    PacketGuard response;
    return user && quest_command_response::BuildQuestCommandFailure(
                       *response.get(), command, error_code) &&
           user->Send(response);
}

bool QueueAcknowledgeWithRetry(
    const account_quest_db::AcknowledgeRequest& request) {
    for (unsigned int attempt = 0u; attempt < 3u; ++attempt) {
        if (account_quest_db::DBAccountQuestState::QueueAcknowledge(request)) {
            return true;
        }
    }
    return false;
}

}  // namespace

AccountQuestOwner::AccountQuestOwner() : sessions_() {}

AccountQuestOwner& AccountQuestOwner::Instance() {
    static AccountQuestOwner owner;
    return owner;
}

bool AccountQuestOwner::BeginLoad(CUser* user) {
    if (!user || user->GetUID() < 0 || user->GetIncreID() <= 0 ||
        user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0 ||
        user->GetServerGroup() < 0 || user->GetServerGroup() >= 18) {
        return false;
    }
    account_quest_db::LoadRequest request;
    std::memset(&request, 0, sizeof(request));
    FillHeader(user,
               account_quest_db::kOperationLoad,
               account_quest_db::kInternalCommandLoad,
               request.header);
    if (!account_quest_db::IsValidLoadRequest(
            request, request.header.owner_user_idx)) {
        return false;
    }

    SessionState pending;
    pending.pending_header = request.header;
    pending.load_pending = true;
    sessions_[user] = pending;
    if (!account_quest_db::DBAccountQuestState::QueueLoad(request)) {
        sessions_.erase(user);
        return false;
    }
    return true;
}

bool AccountQuestOwner::ApplyLoadResult(
    CUser* user,
    const account_quest_db::LoadResult& result) {
    SessionMap::iterator found = sessions_.find(user);
    if (found == sessions_.end() || !found->second.load_pending ||
        !account_quest_db::IsValidLoadResult(result) ||
        !SameHeader(found->second.pending_header, result.header) ||
        !SameLiveIdentity(user, result.header) ||
        result.result != account_quest_db::kResultSuccess ||
        !user->getCurCharacQuestW()) {
        return false;
    }

    SessionState staged;
    staged.pending_header = result.header;
    staged.owner_revision = result.owner_revision;
    staged.loaded = true;
    for (uint16_t index = 0u; index < result.record_count; ++index) {
        const account_quest_db::StateRecord& record = result.records[index];
        if (!FindAccountQuest(record.quest_index)) return false;
        State state;
        state.persisted_state = record.state;
        state.trigger_value = record.trigger_value;
        state.revision = record.revision;
        if (!staged.states.insert(std::make_pair(record.quest_index, state))
                 .second) {
            return false;
        }
    }

    UserQuest& projection = *user->getCurCharacQuestW();
    RemoveAccountProjection(projection);
    for (std::map<uint32_t, State>::const_iterator it = staged.states.begin();
         it != staged.states.end(); ++it) {
        const uint32_t quest_index = it->first;
        const State& state = it->second;
        if (state.persisted_state == account_quest_db::kStateCleared) {
            projection.clear_quest.clear_quest[quest_index].clear_flag = 1u;
            continue;
        }
        int free_slot = -1;
        for (int slot = 0; slot < 20; ++slot) {
            if (projection.play_quest[slot] == 0u) {
                free_slot = slot;
                break;
            }
        }
        if (free_slot < 0) {
            RemoveAccountProjection(projection);
            return false;
        }
        projection.play_quest[free_slot] = quest_index;
        projection.play_quest_trigger[free_slot] = state.trigger_value;
    }
    projection.clear_quest.resetSaveFlags();
    found->second = staged;
    account_quest_db::AcknowledgeRequest acknowledge;
    std::memset(&acknowledge, 0, sizeof(acknowledge));
    acknowledge.header = result.header;
    acknowledge.header.operation = account_quest_db::kOperationAcknowledge;
    acknowledge.header.command_id =
        account_quest_db::kInternalCommandAcknowledge;
    acknowledge.applied_operation = account_quest_db::kOperationLoad;
    acknowledge.projected_owner_revision = result.owner_revision;
    if (!QueueAcknowledgeWithRetry(acknowledge)) {
        LogManager::logFormat(1, "account_quest_owner.cpp",
                              "AccountQuestOwner::ApplyLoadResult",
                              __LINE__,
                              "account quest load ACK queue failed uid(%d)",
                              user->GetUID());
    }
    return true;
}

bool AccountQuestOwner::BeginMutation(CUser* user,
                                      const Quest& quest,
                                      int command,
                                      int trigger_state,
                                      int trigger_value,
                                      uint8_t& error_code) {
    error_code = 1u;
    SessionMap::iterator found = sessions_.find(user);
    UserQuest* const projection = user ? user->getCurCharacQuestW() : 0;
    if (!user || !quest.account_quest || !projection ||
        found == sessions_.end() || !found->second.loaded ||
        found->second.load_pending || found->second.mutation_pending ||
        !MutationsEnabled()) {
        return false;
    }

    uint8_t operation = 0u;
    if (command == ENUM_CMDPACKET_ACCEPT_QUEST) {
        operation = account_quest_db::kOperationAccept;
    } else if (command == ENUM_CMDPACKET_GIVEUP_QUEST) {
        operation = account_quest_db::kOperationGiveup;
    } else if (command == ENUM_CMDPACKET_SET_QUEST_TRIGGER) {
        operation = account_quest_db::kOperationTrigger;
    } else if (command == ENUM_CMDPACKET_FINISH_QUEST) {
        // Every registered DNF12 account quest carries an item or creature
        // reward plus the normal growth reward.  The official online producer
        // spans asynchronous Inventory/Pet/Growth persistence and therefore
        // cannot yet be bound to this single InnoDB operation outbox.
        error_code = 22u;
        if (!FinishRewardsEnabled()) return false;
        return false;
    } else {
        return false;
    }

    // The official accept/give-up producer grants/removes these items.  Until
    // that inventory post-image is part of the same durable operation, both
    // directions remain fail-closed instead of silently skipping the effect.
    if ((operation == account_quest_db::kOperationAccept ||
         operation == account_quest_db::kOperationGiveup) &&
        !quest.depend_give_items.empty()) {
        error_code = 17u;
        return false;
    }

    account_quest_db::MutationRequest request;
    std::memset(&request, 0, sizeof(request));
    FillHeader(user, operation, static_cast<uint16_t>(command),
               request.header);
    request.quest_index = static_cast<uint32_t>(quest.quest_index);
    request.expected_owner_revision = found->second.owner_revision;
    int projection_slot = -1;

    if (operation == account_quest_db::kOperationAccept) {
        if (found->second.states.size() >=
            account_quest_db::kMaximumStateRecords) {
            error_code = 4u;
            return false;
        }
        if (!CanAccept(user, quest)) {
            error_code = 18u;
            return false;
        }
        if (!user->getCurCharacR()) return false;
        if (user->IsGameMasterMode() != 1) {
            const stSelectQuestParam parameter(user);
            if (!checkAcceptableQuest(&quest, projection->clear_quest,
                                      parameter)) {
                error_code = 1u;
                return false;
            }
        }
        projection_slot = FindFreeProjectionSlot(*projection);
        if (projection_slot < 0) {
            error_code = 4u;
            return false;
        }
        if (quest.account_collision_quest_indices.size() >
            account_quest_db::kMaximumCollisionQuests) {
            error_code = 4u;
            return false;
        }
        request.expected_state = account_quest_db::kStateAbsent;
        request.desired_state = account_quest_db::kStateActive;
        request.desired_trigger_value = static_cast<uint32_t>(
            quest.get_init_trigger());
        for (std::set<int>::const_iterator collision =
                 quest.account_collision_quest_indices.begin();
             collision != quest.account_collision_quest_indices.end();
             ++collision) {
            if (*collision <= 0 || *collision > 29999 ||
                *collision == quest.quest_index) {
                return false;
            }
            request.collision_quest_indices[request.collision_count++] =
                static_cast<uint32_t>(*collision);
        }
    } else {
        std::map<uint32_t, State>::const_iterator current =
            found->second.states.find(request.quest_index);
        projection_slot = FindProjectionSlot(*projection,
                                             request.quest_index);
        if (current == found->second.states.end() || projection_slot < 0 ||
            current->second.persisted_state !=
                account_quest_db::kStateActive ||
            current->second.revision == 0u) {
            error_code = 19u;
            return false;
        }
        request.expected_state = account_quest_db::kStateActive;
        request.expected_state_revision = current->second.revision;
        request.expected_trigger_value = current->second.trigger_value;
        if (operation == account_quest_db::kOperationGiveup) {
            request.desired_state = account_quest_db::kStateAbsent;
            request.desired_trigger_value = 0u;
        } else {
            UserQuest shadow = *projection;
            const int desired_trigger = shadow.set_trigger(
                quest.quest_index,
                static_cast<char>(trigger_state),
                trigger_value != 0);
            if (desired_trigger < 0) {
                error_code = 22u;
                return false;
            }
            request.desired_state = account_quest_db::kStateActive;
            request.desired_trigger_value =
                static_cast<uint32_t>(desired_trigger);
        }
    }

    if (!account_quest_db::IsValidMutationRequest(
            request, request.header.owner_user_idx)) {
        return false;
    }
    found->second.pending_mutation = request;
    found->second.mutation_pending = true;
    found->second.pending_projection_slot = projection_slot;
    if (!account_quest_db::DBAccountQuestState::QueueMutation(request)) {
        found->second.mutation_pending = false;
        found->second.pending_projection_slot = -1;
        std::memset(&found->second.pending_mutation, 0,
                    sizeof(found->second.pending_mutation));
        return false;
    }
    return true;
}

bool AccountQuestOwner::ApplyMutationResult(
    CUser* user,
    const account_quest_db::MutationResult& result) {
    SessionMap::iterator found = sessions_.find(user);
    if (found == sessions_.end() || !found->second.loaded ||
        !found->second.mutation_pending ||
        !account_quest_db::IsValidMutationResult(result) ||
        !SameHeader(found->second.pending_mutation.header, result.header) ||
        found->second.pending_mutation.quest_index != result.quest_index ||
        !SameLiveIdentity(user, result.header)) {
        return false;
    }

    const account_quest_db::MutationRequest request =
        found->second.pending_mutation;
    const int projection_slot = found->second.pending_projection_slot;
    if (result.result != account_quest_db::kResultSuccess) {
        found->second.mutation_pending = false;
        found->second.pending_projection_slot = -1;
        std::memset(&found->second.pending_mutation, 0,
                    sizeof(found->second.pending_mutation));
        (void)SendMutationFailure(user, result.header.command_id,
                                  ErrorForResult(result.result));
        if (result.result ==
                account_quest_db::kResultOwnerRevisionConflict ||
            result.result ==
                account_quest_db::kResultStateRevisionConflict) {
            (void)BeginLoad(user);
        } else if (result.result ==
                   account_quest_db::kResultIdentityMismatch) {
            found->second.loaded = false;
        }
        return true;
    }

    const uint64_t desired_revision =
        request.expected_owner_revision + 1u;
    if (result.owner_revision != desired_revision ||
        result.state != request.desired_state ||
        result.trigger_value != request.desired_trigger_value ||
        ((result.state == account_quest_db::kStateAbsent &&
          result.state_revision != 0u) ||
         (result.state != account_quest_db::kStateAbsent &&
          result.state_revision != desired_revision))) {
        return false;
    }

    PacketGuard response;
    if (!BuildMutationSuccess(result, response)) return false;
    UserQuest* const projection = user->getCurCharacQuestW();
    Quest* const quest = FindAccountQuest(result.quest_index);
    if (!projection || !quest || projection_slot < 0 ||
        projection_slot >= 20) {
        return false;
    }

    if (result.header.operation == account_quest_db::kOperationAccept) {
        if (projection->play_quest[projection_slot] != 0u) return false;
        projection->play_quest[projection_slot] = result.quest_index;
        projection->play_quest_trigger[projection_slot] =
            result.trigger_value;
        projection->clear_quest.clear_quest[result.quest_index].clear_flag =
            0u;
        State state;
        state.persisted_state = result.state;
        state.trigger_value = result.trigger_value;
        state.revision = result.state_revision;
        found->second.states[result.quest_index] = state;
    } else {
        if (projection->play_quest[projection_slot] != result.quest_index) {
            return false;
        }
        if (result.header.operation ==
            account_quest_db::kOperationGiveup) {
            projection->play_quest[projection_slot] = 0u;
            projection->play_quest_trigger[projection_slot] = 0u;
            found->second.states.erase(result.quest_index);
        } else if (result.header.operation ==
                   account_quest_db::kOperationTrigger) {
            std::map<uint32_t, State>::iterator state =
                found->second.states.find(result.quest_index);
            if (state == found->second.states.end()) return false;
            projection->play_quest_trigger[projection_slot] =
                result.trigger_value;
            state->second.persisted_state = result.state;
            state->second.trigger_value = result.trigger_value;
            state->second.revision = result.state_revision;
        } else {
            return false;
        }
    }

    found->second.owner_revision = result.owner_revision;
    found->second.mutation_pending = false;
    found->second.pending_projection_slot = -1;
    std::memset(&found->second.pending_mutation, 0,
                sizeof(found->second.pending_mutation));
    const bool sent = user->Send(response);
    if (!sent) {
        LogManager::logFormat(1, "account_quest_owner.cpp",
                              "AccountQuestOwner::ApplyMutationResult",
                              __LINE__,
                              "account quest response send failed uid(%d)",
                              user->GetUID());
    }

    account_quest_db::AcknowledgeRequest acknowledge;
    std::memset(&acknowledge, 0, sizeof(acknowledge));
    acknowledge.header = result.header;
    acknowledge.header.operation = account_quest_db::kOperationAcknowledge;
    acknowledge.header.command_id =
        account_quest_db::kInternalCommandAcknowledge;
    acknowledge.applied_operation = result.header.operation;
    acknowledge.quest_index = result.quest_index;
    acknowledge.projected_owner_revision = result.owner_revision;
    const bool acknowledged = QueueAcknowledgeWithRetry(acknowledge);
    if (!acknowledged) {
        LogManager::logFormat(1, "account_quest_owner.cpp",
                              "AccountQuestOwner::ApplyMutationResult",
                              __LINE__,
                              "account quest ACK queue failed uid(%d) token(%llu)",
                              user->GetUID(),
                              static_cast<unsigned long long>(
                                  result.header.operation_token));
    }

    if (result.header.operation == account_quest_db::kOperationGiveup ||
        (result.header.operation == account_quest_db::kOperationTrigger &&
         result.trigger_value == 0u)) {
        user->SendHasNoGoWithApcQuestInParty(quest);
    }
    return true;
}

void AccountQuestOwner::Detach(CUser* user) {
    if (user) sessions_.erase(user);
}

bool AccountQuestOwner::IsLoaded(const CUser* user) const {
    SessionMap::const_iterator found = sessions_.find(
        const_cast<CUser*>(user));
    return found != sessions_.end() && found->second.loaded &&
           !found->second.load_pending;
}

bool AccountQuestOwner::HasPendingMutation(const CUser* user) const {
    SessionMap::const_iterator found = sessions_.find(
        const_cast<CUser*>(user));
    return found != sessions_.end() && found->second.mutation_pending;
}

bool AccountQuestOwner::CanAccept(const CUser* user,
                                  const Quest& quest) const {
    if (!quest.account_quest) return true;
    SessionMap::const_iterator found = sessions_.find(
        const_cast<CUser*>(user));
    if (found == sessions_.end() || !found->second.loaded ||
        found->second.load_pending) {
        return false;
    }
    if (found->second.states.find(
            static_cast<uint32_t>(quest.quest_index)) !=
        found->second.states.end()) {
        return false;
    }
    // 86JP authority checks account collisions against CLEARED only.  An
    // ACTIVE collision row does not suppress acceptance of this quest.
    for (std::set<int>::const_iterator collision =
             quest.account_collision_quest_indices.begin();
         collision != quest.account_collision_quest_indices.end();
         ++collision) {
        std::map<uint32_t, State>::const_iterator state =
            found->second.states.find(static_cast<uint32_t>(*collision));
        if (state != found->second.states.end() &&
            state->second.persisted_state ==
                account_quest_db::kStateCleared) {
            return false;
        }
    }
    return true;
}

void AccountQuestOwner::RemoveAccountProjection(UserQuest& quest) const {
    for (int slot = 0; slot < 20; ++slot) {
        if (quest.play_quest[slot] != 0u &&
            FindAccountQuest(quest.play_quest[slot])) {
            quest.play_quest[slot] = 0u;
            quest.play_quest_trigger[slot] = 0u;
        }
    }
    for (uint32_t quest_index = 1u; quest_index <= 29999u; ++quest_index) {
        if (quest.clear_quest.clear_quest[quest_index].clear_flag != 0u &&
            FindAccountQuest(quest_index)) {
            quest.clear_quest.clear_quest[quest_index].clear_flag = 0u;
        }
    }
    if (quest.urgent_quest_index != static_cast<uint32_t>(-1) &&
        FindAccountQuest(quest.urgent_quest_index)) {
        quest.urgent_quest_index = static_cast<uint32_t>(-1);
    }
}

void AccountQuestOwner::FilterCharacterSavePayload(
    SIG_UPDATE_QUEST& payload) const {
    for (int slot = 0; slot < 20; ++slot) {
        if (payload.play[slot] > 0 &&
            FindAccountQuest(static_cast<uint32_t>(payload.play[slot]))) {
            payload.play[slot] = 0;
            payload.play_trigger[slot] = 0;
        }
    }
    for (uint32_t quest_index = 1u; quest_index <= 29999u; ++quest_index) {
        if (payload.clear_quest[quest_index] != 0 &&
            FindAccountQuest(quest_index)) {
            payload.clear_quest[quest_index] = 0;
        }
    }
    if (payload.urgent_quest_index > 0 &&
        FindAccountQuest(static_cast<uint32_t>(payload.urgent_quest_index))) {
        payload.urgent_quest_index = -1;
    }
}

bool AccountQuestOwner::MutationsEnabled() {
    return true;
}

bool AccountQuestOwner::FinishRewardsEnabled() {
    return false;
}


bool AccountQuestOwner::_stagePureRebaseAccount(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& image,
                                               const gm_reward_owner::AccountQuestCacheAuthority& authority,
                                               SessionState& staged, UserQuest& shadow, const UserQuest* raw_seed) const {
    const gm_reward_owner::Identity& id = image.current_identity;
    if (!user || !gm_reward_owner::ValidIdentity(id) || image.records.size() > account_quest_db::kMaximumStateRecords ||
        user->GetUID() != id.routing_user || static_cast<uint32_t>(user->get_acc_id()) != id.member_id ||
        static_cast<uint32_t>(user->getCurCharacNo()) != id.character_no || user->GetServerGroup() != id.server_group ||
        user->GetIncreID() != id.session_increment || user->get_unique_id() != id.character_unique ||
        !authority.Authorize(user, image) || !user->getCurCharacQuestR()) return false;
    SessionMap::const_iterator previous = sessions_.find(user);
    if (previous != sessions_.end() && (previous->second.mutation_pending ||
        previous->second.owner_revision > image.account_revision)) return false;
    staged = SessionState(); staged.owner_revision = image.account_revision; staged.loaded = true;
    std::memset(&staged.pending_header, 0, sizeof(staged.pending_header));
    std::memset(&staged.pending_mutation, 0, sizeof(staged.pending_mutation));
    shadow = raw_seed ? *raw_seed : *user->getCurCharacQuestR();
    if (shadow.parent != user) return false;
    RemoveAccountProjection(shadow);
    uint32_t previous_quest = 0u;
    for (size_t i = 0u; i < image.records.size(); ++i) {
        const gm_reward_owner::AccountQuestCacheRecord& record = image.records[i];
        if (!record.quest || record.quest >= 30000u || record.quest <= previous_quest || !FindAccountQuest(record.quest) ||
            (record.state != account_quest_db::kStateActive && record.state != account_quest_db::kStateCleared) ||
            !record.revision || record.revision > image.account_revision || (record.state == account_quest_db::kStateCleared && record.trigger)) return false;
        previous_quest = record.quest; State state; state.persisted_state = record.state; state.trigger_value = record.trigger; state.revision = record.revision;
        staged.states[record.quest] = state;
        if (record.state == account_quest_db::kStateCleared) shadow.clear_quest.clear_quest[record.quest].clear_flag = 1u;
        else {
            const int slot = FindFreeProjectionSlot(shadow); if (slot < 0) return false;
            shadow.play_quest[slot] = record.quest; shadow.play_quest_trigger[slot] = record.trigger;
        }
    }
    shadow.clear_quest.resetSaveFlags();
    return true;
}


bool AccountQuestOwner::PreflightPureRebaseAccount(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& image,
                                                   const gm_reward_owner::AccountQuestCacheAuthority& authority) const {
    SessionState staged; UserQuest shadow;
    return _stagePureRebaseAccount(user, image, authority, staged, shadow);
}


bool AccountQuestOwner::PreflightPureRebaseAccountWithQuest(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& image,
                                                          const gm_reward_owner::AccountQuestCacheAuthority& authority,
                                                          const UserQuest& raw_shadow) const {
    SessionState staged;
    UserQuest shadow;
    return _stagePureRebaseAccount(user, image, authority, staged, shadow, &raw_shadow);
}


bool AccountQuestOwner::PureRebaseAccountWithQuest(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& image,
                                                 const gm_reward_owner::AccountQuestCacheAuthority& authority,
                                                 const UserQuest& raw_shadow) {
    SessionState staged;
    UserQuest shadow;
    if (!_stagePureRebaseAccount(user, image, authority, staged, shadow, &raw_shadow)) return false;
    UserQuest* projection = user->getCurCharacQuestR();
    if (!projection) return false;
    *projection = shadow;
    sessions_[user] = staged;
    return true;
}


bool AccountQuestOwner::ReadPureAccountCache(CUser* user, uint64_t& revision,
                                             std::vector<gm_reward_owner::AccountQuestCacheRecord>& records,
                                             bool& loaded, bool& pending_load, bool& pending_mutation) const {
    revision = 0u; records.clear(); loaded = false; pending_load = false; pending_mutation = false;
    if (!user) return false;
    SessionMap::const_iterator it = sessions_.find(user); if (it == sessions_.end()) return true;
    revision = it->second.owner_revision; loaded = it->second.loaded; pending_load = it->second.load_pending; pending_mutation = it->second.mutation_pending;
    for (std::map<uint32_t, State>::const_iterator state = it->second.states.begin(); state != it->second.states.end(); ++state) {
        const gm_reward_owner::AccountQuestCacheRecord record = {state->first, state->second.persisted_state, state->second.trigger_value, state->second.revision};
        records.push_back(record);
    }
    return records.size() <= account_quest_db::kMaximumStateRecords;
}


bool AccountQuestOwner::PureRebaseAccount(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& image,
                                         const gm_reward_owner::AccountQuestCacheAuthority& authority) {
    SessionState staged; UserQuest shadow;
    if (!_stagePureRebaseAccount(user, image, authority, staged, shadow)) return false;
    // Every validation/reservation precedes the first live write. Authority
    // owns the epoch proof; the legacy account owner contains no epoch field.
    UserQuest* projection = user->getCurCharacQuestR(); if (!projection) return false;
    // A trusted section5 raw-load permit may supersede a denied/in-flight
    // ORDINARY load on cold recovery. Its eventual old reply is rejected by
    // load_pending=false and cannot overwrite this attested cache. A pending
    // mutation is never cancelled this way.
    *projection = shadow; sessions_[user] = staged; return true;
}

InterAccountQuestState::InterAccountQuestState()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              account_quest_db::kTaiwanInnerCode)) {}

InterAccountQuestState::~InterAccountQuestState() {}

int InterAccountQuestState::dispatch_sig(CUser* user,
                                          char* payload,
                                          int payload_size) {
    if (!user || !payload) {
        return 0;
    }
    if (payload_size == static_cast<int>(
                            sizeof(account_quest_db::LoadResult))) {
        account_quest_db::LoadResult result;
        std::memcpy(&result, payload, sizeof(result));
        if (!AccountQuestOwner::Instance().ApplyLoadResult(user, result)) {
            LogManager::logFormat(1, "account_quest_owner.cpp",
                                  "InterAccountQuestState::dispatch_sig",
                                  __LINE__,
                                  "account quest load rejected uid(%d)",
                                  user->GetUID());
            return 0;
        }
        user->EnableCharacInfo(static_cast<CACHE_SECTION>(3));
        special_quest_status::OnQuestCacheReady(user);
        return 0;
    }
    if (payload_size == static_cast<int>(
                            sizeof(account_quest_db::MutationResult))) {
        account_quest_db::MutationResult result;
        std::memcpy(&result, payload, sizeof(result));
        if (AccountQuestOwner::Instance().ApplyMutationResult(user, result)) {
            return 0;
        }
        LogManager::logFormat(1, "account_quest_owner.cpp",
                              "InterAccountQuestState::dispatch_sig",
                              __LINE__,
                              "account quest mutation rejected uid(%d)",
                              user->GetUID());
    }
    return 0;
}

}  // namespace account_quest
