#include "old_game/economy/equipment/item_growth_state.h"

#include "common/manager/global_data.h"
#include "old_data/PVF/etc/equipment_growth.h"
#include "old_game/economy/equipment/item_option.h"

#include <cstring>
#include <utility>


namespace item_growth_state {

State::State() : progress(0), fatigue_state(0) {}

State::State(uint16_t progress_value, uint8_t fatigue_value)
    : progress(progress_value), fatigue_state(fatigue_value) {}

StageTransition::StageTransition()
    : correlation(0u),
      user_idx(-1),
      account_id(0),
      charac_no(0),
      server_group(0),
      phase(kStageTransitionNone),
      action(0u),
      item_space(0u),
      slot(0u),
      source_item_id(0u),
      output_item_id(0u),
      previous_state(),
      error(0u),
      error_sent(false) {
    std::memset(guid, 0, sizeof(guid));
}

StagePersistenceAck::StagePersistenceAck()
    : current_user_idx(-1),
      current_account_id(0),
      current_charac_no(0),
      current_server_group(0),
      correlation(0u),
      owner_user_idx(-1),
      message_server_group(0),
      operation(kStagePersistenceOperationUnknown),
      succeeded(false) {
    std::memset(guid, 0, sizeof(guid));
}

CItemGrowthStateManager::CItemGrowthStateManager()
    : mutex_(), states_(), stage_transitions_() {}

CItemGrowthStateManager::~CItemGrowthStateManager() {
    Clear();
}

bool CItemGrowthStateManager::ItemGuid::operator<(
    const ItemGuid& other) const {
    return std::memcmp(bytes, other.bytes, kGuidBytes) < 0;
}

bool IsValidGuid(const void* guid_bytes) {
    if (!guid_bytes) return false;
    const uint8_t* const bytes = static_cast<const uint8_t*>(guid_bytes);
    for (int index = 0; index < kGuidBytes; ++index) {
        if (bytes[index] != 0) return true;
    }
    return false;
}

bool CItemGrowthStateManager::MakeKey(const void* guid_bytes,
                                      ItemGuid* key) {
    if (!key || !IsValidGuid(guid_bytes)) return false;
    std::memcpy(key->bytes, guid_bytes, kGuidBytes);
    return true;
}

bool CItemGrowthStateManager::FindBytes(const void* guid_bytes,
                                        State* state) {
    if (state) *state = State();
    ItemGuid key = {};
    if (!MakeKey(guid_bytes, &key)) return false;

    MutexGuard guard(&mutex_);
    const StateMap::const_iterator found = states_.find(key);
    if (found == states_.end()) return false;
    if (state) *state = found->second;
    return true;
}

bool CItemGrowthStateManager::Find(
    const itemGloballyUniqueIdentifier_t& guid,
    State* state) {
    return FindBytes(&guid, state);
}

bool CItemGrowthStateManager::InstallBytes(const void* guid_bytes,
                                           const State& state) {
    ItemGuid key = {};
    if (!MakeKey(guid_bytes, &key)) return false;
    MutexGuard guard(&mutex_);
    try {
        states_[key] = state;
        return true;
    } catch (...) {
        return false;
    }
}

bool CItemGrowthStateManager::Install(
    const itemGloballyUniqueIdentifier_t& guid,
    const State& state) {
    return InstallBytes(&guid, state);
}

bool CItemGrowthStateManager::InstallInitial(
    const itemGloballyUniqueIdentifier_t& guid) {
    ItemGuid key = {};
    if (!MakeKey(&guid, &key)) return false;
    MutexGuard guard(&mutex_);
    try {
        return states_.insert(std::make_pair(key, State())).second;
    } catch (...) {
        return false;
    }
}

bool CItemGrowthStateManager::Update(
    const itemGloballyUniqueIdentifier_t& guid,
    const State& state) {
    return UpdateBytes(&guid, state);
}

bool CItemGrowthStateManager::UpdateBytes(const void* guid_bytes,
                                          const State& state) {
    ItemGuid key = {};
    if (!MakeKey(guid_bytes, &key)) return false;
    MutexGuard guard(&mutex_);
    StateMap::iterator found = states_.find(key);
    if (found == states_.end()) return false;
    found->second = state;
    return true;
}

bool CItemGrowthStateManager::HasStageTransition(int32_t user_idx) {
    if (user_idx < 0) return false;
    MutexGuard guard(&mutex_);
    return stage_transitions_.find(user_idx) != stage_transitions_.end();
}

bool CItemGrowthStateManager::BeginStageTransition(
    const StageTransition& transition) {
    if (transition.user_idx < 0 || transition.correlation == 0u ||
        !IsValidGuid(transition.guid)) {
        return false;
    }
    MutexGuard guard(&mutex_);
    try {
        return stage_transitions_
            .insert(std::make_pair(transition.user_idx, transition))
            .second;
    } catch (...) {
        return false;
    }
}

bool CItemGrowthStateManager::PrepareStageCompensation(
    int32_t user_idx,
    uint8_t error,
    StageTransition* transition) {
    if (transition) *transition = StageTransition();
    if (user_idx < 0) return false;

    MutexGuard guard(&mutex_);
    StageTransitionMap::iterator found = stage_transitions_.find(user_idx);
    if (found == stage_transitions_.end()) return false;
    if (found->second.phase == kStageTransitionWaitingCompensation ||
        found->second.phase == kStageTransitionBlocked) {
        if (transition) *transition = found->second;
        return false;
    }
    found->second.phase = kStageTransitionWaitingCompensation;
    found->second.error = error;
    found->second.error_sent = false;
    if (transition) *transition = found->second;
    return true;
}

StagePersistenceClaim CItemGrowthStateManager::ClaimStagePersistenceAck(
    const StagePersistenceAck& ack,
    uint8_t failure_error,
    StageTransition* transition) {
    if (transition) *transition = StageTransition();
    if (ack.current_user_idx < 0 || ack.correlation == 0u) {
        return kStagePersistenceClaimUnknown;
    }

    MutexGuard guard(&mutex_);
    StageTransitionMap::iterator found =
        stage_transitions_.find(ack.current_user_idx);
    if (found == stage_transitions_.end() ||
        found->second.correlation != ack.correlation) {
        return kStagePersistenceClaimUnknown;
    }

    StageTransition& value = found->second;
    if (transition) *transition = value;
    if (ack.current_user_idx != value.user_idx ||
        ack.current_account_id != value.account_id ||
        ack.current_charac_no != value.charac_no ||
        ack.current_server_group != value.server_group) {
        value.phase = kStageTransitionBlocked;
        value.error = failure_error;
        value.error_sent = false;
        return kStagePersistenceClaimStaleIdentity;
    }
    if (ack.owner_user_idx != value.user_idx ||
        ack.message_server_group != value.server_group ||
        std::memcmp(ack.guid, value.guid, sizeof(value.guid)) != 0) {
        value.phase = kStageTransitionBlocked;
        value.error = failure_error;
        value.error_sent = false;
        return kStagePersistenceClaimMessageMismatch;
    }

    if (!ack.succeeded) {
        if (value.phase == kStageTransitionWaitingReset &&
            ack.operation == kStagePersistenceOperationReset) {
            if (transition) *transition = value;
            stage_transitions_.erase(found);
            return kStagePersistenceClaimResetFailed;
        }
        value.phase = kStageTransitionBlocked;
        value.error_sent = false;
        if (transition) *transition = value;
        return kStagePersistenceClaimFailedRetained;
    }
    if (value.phase == kStageTransitionWaitingReset &&
        ack.operation == kStagePersistenceOperationReset) {
        value.phase = kStageTransitionApplyingReset;
        if (transition) *transition = value;
        return kStagePersistenceClaimApplyReset;
    }
    if (value.phase == kStageTransitionWaitingCompensation &&
        ack.operation == kStagePersistenceOperationCompensate) {
        if (transition) *transition = value;
        stage_transitions_.erase(found);
        return kStagePersistenceClaimCompensated;
    }
    if (value.phase == kStageTransitionWaitingPersistedProof &&
        ack.operation == kStagePersistenceOperationFinalize) {
        if (transition) *transition = value;
        stage_transitions_.erase(found);
        return kStagePersistenceClaimFinalized;
    }

    value.phase = kStageTransitionBlocked;
    value.error = failure_error;
    value.error_sent = false;
    if (transition) *transition = value;
    return kStagePersistenceClaimOutOfOrder;
}

void CItemGrowthStateManager::EraseStageTransition(
    int32_t user_idx,
    uint32_t correlation) {
    MutexGuard guard(&mutex_);
    StageTransitionMap::iterator found = stage_transitions_.find(user_idx);
    if (found != stage_transitions_.end() &&
        found->second.correlation == correlation) {
        stage_transitions_.erase(found);
    }
}

bool CItemGrowthStateManager::SetStageTransitionPhase(
    int32_t user_idx,
    uint32_t correlation,
    uint8_t phase,
    uint8_t error,
    bool error_sent) {
    MutexGuard guard(&mutex_);
    StageTransitionMap::iterator found = stage_transitions_.find(user_idx);
    if (found == stage_transitions_.end() ||
        found->second.correlation != correlation) {
        return false;
    }
    found->second.phase = phase;
    found->second.error = error;
    found->second.error_sent = error_sent;
    return true;
}

void CItemGrowthStateManager::Clear() {
    MutexGuard guard(&mutex_);
    states_.clear();
    stage_transitions_.clear();
}

bool LookupBytes(const void* guid_bytes, State* state) {
    if (state) *state = State();
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->FindBytes(
               guid_bytes, state);
}

bool Lookup(const itemGloballyUniqueIdentifier_t& guid, State* state) {
    return LookupBytes(&guid, state);
}

bool ResolveForSerialization(
    int item_id,
    const itemGloballyUniqueIdentifier_t& guid,
    State* state) {
    return ResolveForSerializationBytes(item_id, &guid, state);
}

bool ResolveForSerializationBytes(int item_id,
                                  const void* guid_bytes,
                                  State* state) {
    if (state) *state = State();
    if (item_id <= 0) return true;
    if (!equipment_growth::IsConfigLoaded()) return false;
    equipment_growth::PrototypeIdentity identity;
    if (!equipment_growth::FindPrototype(item_id, &identity)) return true;
    return LookupBytes(guid_bytes, state);
}

bool InstallBytes(const void* guid_bytes, const State& state) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->InstallBytes(
               guid_bytes, state);
}

bool Install(const itemGloballyUniqueIdentifier_t& guid,
             const State& state) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->Install(guid, state);
}

bool InstallInitial(const itemGloballyUniqueIdentifier_t& guid) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->InstallInitial(guid);
}

bool Update(const itemGloballyUniqueIdentifier_t& guid, const State& state) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->Update(guid, state);
}

bool UpdateBytes(const void* guid_bytes, const State& state) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->UpdateBytes(
               guid_bytes, state);
}

bool HasStageTransition(int32_t user_idx) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->HasStageTransition(
               user_idx);
}

bool BeginStageTransition(const StageTransition& transition) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->BeginStageTransition(
               transition);
}

bool PrepareStageCompensation(int32_t user_idx,
                              uint8_t error,
                              StageTransition* transition) {
    if (transition) *transition = StageTransition();
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->PrepareStageCompensation(
               user_idx, error, transition);
}

StagePersistenceClaim ClaimStagePersistenceAck(
    const StagePersistenceAck& ack,
    uint8_t failure_error,
    StageTransition* transition) {
    if (transition) *transition = StageTransition();
    return GlobalData::s_itemGrowthStateManager
               ? GlobalData::s_itemGrowthStateManager
                     ->ClaimStagePersistenceAck(
                         ack, failure_error, transition)
               : kStagePersistenceClaimUnknown;
}

void EraseStageTransition(int32_t user_idx, uint32_t correlation) {
    if (GlobalData::s_itemGrowthStateManager) {
        GlobalData::s_itemGrowthStateManager->EraseStageTransition(
            user_idx, correlation);
    }
}

bool SetStageTransitionPhase(int32_t user_idx,
                             uint32_t correlation,
                             uint8_t phase,
                             uint8_t error,
                             bool error_sent) {
    return GlobalData::s_itemGrowthStateManager &&
           GlobalData::s_itemGrowthStateManager->SetStageTransitionPhase(
               user_idx, correlation, phase, error, error_sent);
}

}  // namespace item_growth_state
