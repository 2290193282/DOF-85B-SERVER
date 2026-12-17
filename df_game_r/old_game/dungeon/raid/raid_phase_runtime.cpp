#include "old_game/dungeon/raid/raid_phase_runtime.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <limits>
#include <new>
#include <set>
#include <utility>

#include "old_data/PVF/etc/raid/raid_script_validation.h"

namespace raid {
namespace {

const size_t kMaximumRuntimeEvents = 4096u;
const size_t kMaximumRuntimeOperations = 16384u;

bool IsTriggerControlTag(const std::string& tag) {
    return tag == "IF" || tag == "ON CHANGE DUNGEON STATE" ||
           tag == "ON CHANGE SYMBOL" || tag == "CHECK DUNGEON STATE" ||
           tag == "CHECK TIMER END";
}

bool IsBehaviorControlTag(const std::string& tag) {
    return tag == "SET" || tag == "SET DUNGEON STATE" ||
           tag == "RESERVE DUNGEON STATE" || tag == "SET TIMER" ||
           tag == "RESET TIMER" || tag == "CLEAR PHASE";
}

}  // namespace

RaidDungeonRuntimeSnapshot::RaidDungeonRuntimeSnapshot()
    : dungeon_index(0),
      phase_index(-1),
      state(),
      hp_symbol(),
      hp_value(0),
      party_max(0) {}

RaidSymbolRuntimeSnapshot::RaidSymbolRuntimeSnapshot()
    : symbol(), value(0), symbol_id(0) {}

RaidTimerRuntimeSnapshot::RaidTimerRuntimeSnapshot()
    : timer_type(0), dungeon_index(0), deadline_seconds(0u) {}

RaidReservedDungeonStateSnapshot::RaidReservedDungeonStateSnapshot()
    : dungeon_index(0), state(), deadline_seconds(0u) {}

RaidPhaseRuntimeSnapshot::RaidPhaseRuntimeSnapshot()
    : raid_id(0),
      raid_config_index(-1),
      lifecycle(RAID_PHASE_CREATED),
      phase_index(-1),
      phase_sequence(0u),
      instance_revision(0u),
      current_time_seconds(0u),
      phase_deadline_seconds(0u),
      break_deadline_seconds(0u),
      dungeons(),
      symbols(),
      timers(),
      reserved_states() {}

void RaidPhaseRuntimeSnapshot::Swap(RaidPhaseRuntimeSnapshot* other) {
    if (!other || other == this) {
        return;
    }
    using std::swap;
    swap(raid_id, other->raid_id);
    swap(raid_config_index, other->raid_config_index);
    swap(lifecycle, other->lifecycle);
    swap(phase_index, other->phase_index);
    swap(phase_sequence, other->phase_sequence);
    swap(instance_revision, other->instance_revision);
    swap(current_time_seconds, other->current_time_seconds);
    swap(phase_deadline_seconds, other->phase_deadline_seconds);
    swap(break_deadline_seconds, other->break_deadline_seconds);
    dungeons.swap(other->dungeons);
    symbols.swap(other->symbols);
    timers.swap(other->timers);
    reserved_states.swap(other->reserved_states);
}

RaidPhaseRuntime::DungeonState::DungeonState()
    : phase_index(-1),
      initial_state(),
      state(),
      hp_symbol(),
      hp_value(0),
      party_max(0) {}

RaidPhaseRuntime::TimerKey::TimerKey()
    : timer_type(0), dungeon_index(0) {}

RaidPhaseRuntime::TimerKey::TimerKey(int32_t timer_type_value,
                                     int32_t dungeon_index_value)
    : timer_type(timer_type_value), dungeon_index(dungeon_index_value) {}

bool RaidPhaseRuntime::TimerKey::operator<(const TimerKey& other) const {
    return timer_type < other.timer_type ||
           (timer_type == other.timer_type &&
            dungeon_index < other.dungeon_index);
}

RaidPhaseRuntime::ReservedDungeonState::ReservedDungeonState()
    : state(), deadline_seconds(0u) {}

RaidPhaseRuntime::RuntimeEvent::RuntimeEvent()
    : kind(RUNTIME_EVENT_EVALUATE),
      dungeon_index(0),
      timer_type(0),
      symbol(),
      event_time_seconds(0u) {}

RaidPhaseRuntime::RaidPhaseRuntime()
    : definition_(),
      raid_id_(0),
      lifecycle_(RAID_PHASE_CREATED),
      phase_index_(-1),
      phase_sequence_(0u),
      instance_revision_(0u),
      current_time_seconds_(0u),
      phase_deadline_seconds_(0u),
      break_deadline_seconds_(0u),
      dungeons_(),
      symbols_(),
      timers_(),
      reserved_states_() {
    InitializeDefinitionScalars(&definition_);
}

void RaidPhaseRuntime::InitializeDefinitionScalars(
    RaidDefinition* definition) {
    if (!definition) {
        return;
    }
    definition->list_entry.raid_id = -1;
    definition->script.phase_max = 0;
    definition->script.raid_member_max = 0;
    definition->script.raid_start_minimum_member = 0;
    definition->script.waiting_room_values[0] = 0;
    definition->script.waiting_room_values[1] = 0;
    definition->script.waiting_room_npc_values[0] = 0;
    definition->script.waiting_room_npc_values[1] = 0;
    definition->script.disconnect_member_wait_time = 0;
    definition->script.start_delay_time = 0;
    definition->script.entry_cost.item_id = 0u;
    definition->script.entry_cost.item_count = 0u;
    definition->status_board.screen_position.x = 0;
    definition->status_board.screen_position.y = 0;
    definition->status_board.video_position.x = 0;
    definition->status_board.video_position.y = 0;
}

void RaidPhaseRuntime::PublishDefinition(RaidDefinition* destination,
                                         RaidDefinition* staged) {
    if (!destination || !staged || destination == staged) {
        return;
    }
    destination->list_entry.raid_id = staged->list_entry.raid_id;
    destination->list_entry.script_path.swap(
        staged->list_entry.script_path);
    destination->script.phase_max = staged->script.phase_max;
    destination->script.raid_member_max = staged->script.raid_member_max;
    destination->script.raid_start_minimum_member =
        staged->script.raid_start_minimum_member;
    destination->script.waiting_room_values[0] =
        staged->script.waiting_room_values[0];
    destination->script.waiting_room_values[1] =
        staged->script.waiting_room_values[1];
    destination->script.waiting_room_npc_values[0] =
        staged->script.waiting_room_npc_values[0];
    destination->script.waiting_room_npc_values[1] =
        staged->script.waiting_room_npc_values[1];
    destination->script.disconnect_member_wait_time =
        staged->script.disconnect_member_wait_time;
    destination->script.start_delay_time = staged->script.start_delay_time;
    destination->script.entry_cost.item_id =
        staged->script.entry_cost.item_id;
    destination->script.entry_cost.item_count =
        staged->script.entry_cost.item_count;
    destination->script.phase_time_over_values.swap(
        staged->script.phase_time_over_values);
    destination->script.phase_break_time_values.swap(
        staged->script.phase_break_time_values);
    destination->script.phases.swap(staged->script.phases);
    destination->status_board.screen_position.x =
        staged->status_board.screen_position.x;
    destination->status_board.screen_position.y =
        staged->status_board.screen_position.y;
    destination->status_board.video_position.x =
        staged->status_board.video_position.x;
    destination->status_board.video_position.y =
        staged->status_board.video_position.y;
    destination->status_board.entries.swap(staged->status_board.entries);
    destination->symbol_ids.swap(staged->symbol_ids);
}

void RaidPhaseRuntime::SwapDefinition(RaidDefinition* left,
                                      RaidDefinition* right) {
    if (!left || !right || left == right) {
        return;
    }
    using std::swap;
    swap(left->list_entry.raid_id, right->list_entry.raid_id);
    left->list_entry.script_path.swap(right->list_entry.script_path);
    swap(left->script.phase_max, right->script.phase_max);
    swap(left->script.raid_member_max, right->script.raid_member_max);
    swap(left->script.raid_start_minimum_member,
         right->script.raid_start_minimum_member);
    swap(left->script.waiting_room_values[0],
         right->script.waiting_room_values[0]);
    swap(left->script.waiting_room_values[1],
         right->script.waiting_room_values[1]);
    swap(left->script.waiting_room_npc_values[0],
         right->script.waiting_room_npc_values[0]);
    swap(left->script.waiting_room_npc_values[1],
         right->script.waiting_room_npc_values[1]);
    swap(left->script.disconnect_member_wait_time,
         right->script.disconnect_member_wait_time);
    swap(left->script.start_delay_time, right->script.start_delay_time);
    swap(left->script.entry_cost.item_id, right->script.entry_cost.item_id);
    swap(left->script.entry_cost.item_count,
         right->script.entry_cost.item_count);
    left->script.phase_time_over_values.swap(
        right->script.phase_time_over_values);
    left->script.phase_break_time_values.swap(
        right->script.phase_break_time_values);
    left->script.phases.swap(right->script.phases);
    swap(left->status_board.screen_position.x,
         right->status_board.screen_position.x);
    swap(left->status_board.screen_position.y,
         right->status_board.screen_position.y);
    swap(left->status_board.video_position.x,
         right->status_board.video_position.x);
    swap(left->status_board.video_position.y,
         right->status_board.video_position.y);
    left->status_board.entries.swap(right->status_board.entries);
    left->symbol_ids.swap(right->symbol_ids);
}

bool RaidPhaseRuntime::ParseInt32(const std::string& text, int32_t* value) {
    if (!value || text.empty() || text.find('\0') != std::string::npos) {
        return false;
    }
    errno = 0;
    char* end = 0;
    const int base = text.size() > 2u && text[0] == '0' &&
                             (text[1] == 'x' || text[1] == 'X')
                         ? 16
                         : 10;
    const long parsed = std::strtol(text.c_str(), &end, base);
    if (errno == ERANGE || end == text.c_str() || !end || *end != '\0' ||
        parsed < static_cast<long>(INT_MIN) ||
        parsed > static_cast<long>(INT_MAX)) {
        return false;
    }
    *value = static_cast<int32_t>(parsed);
    return true;
}

bool RaidPhaseRuntime::IsDungeonState(const std::string& state) {
    return state == "open" || state == "hide" || state == "close" ||
           state == "clear";
}

bool RaidPhaseRuntime::CheckedAddSeconds(uint64_t base,
                                         int32_t seconds,
                                         uint64_t* result) {
    if (!result || seconds < 0 ||
        base > std::numeric_limits<uint64_t>::max() -
                   static_cast<uint64_t>(seconds)) {
        return false;
    }
    *result = base + static_cast<uint64_t>(seconds);
    return true;
}

bool RaidPhaseRuntime::FindBlockRange(
    const std::vector<RaidOperation>& operations,
    size_t begin,
    size_t* end) {
    if (!end || begin >= operations.size()) {
        return false;
    }
    const int32_t block = operations[begin].block_index;
    size_t cursor = begin + 1u;
    while (cursor < operations.size() &&
           operations[cursor].block_index == block) {
        ++cursor;
    }
    *end = cursor;
    return true;
}

bool RaidPhaseRuntime::ValidateTriggerBlock(
    const std::vector<RaidOperation>& operations,
    size_t begin,
    size_t end,
    const SymbolMap& symbols) const {
    bool has_condition = false;
    bool has_event_gate = false;
    for (size_t index = begin; index < end; ++index) {
        const RaidOperation& operation = operations[index];
        if (operation.operation_tag == "IF") {
            if (!operation.raw_arguments.empty() || index + 1u >= end) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "ON CHANGE DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (has_event_gate || operation.raw_arguments.size() != 1u ||
                !ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                dungeons_.find(dungeon_index) == dungeons_.end()) {
                return false;
            }
            has_event_gate = true;
            has_condition = true;
            continue;
        }
        if (operation.operation_tag == "ON CHANGE SYMBOL") {
            if (has_event_gate || !operation.raw_arguments.empty() ||
                index + 1u >= end) {
                return false;
            }
            const RaidOperation& symbol = operations[++index];
            if (!symbol.raw_arguments.empty() ||
                symbols.find(symbol.operation_tag) == symbols.end()) {
                return false;
            }
            has_event_gate = true;
            has_condition = true;
            continue;
        }
        if (operation.operation_tag == "CHECK DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (operation.raw_arguments.size() != 2u ||
                !ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                dungeons_.find(dungeon_index) == dungeons_.end() ||
                !IsDungeonState(operation.raw_arguments[1])) {
                return false;
            }
            has_condition = true;
            continue;
        }
        if (operation.operation_tag == "CHECK TIMER END") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            if (has_event_gate || operation.raw_arguments.size() != 2u ||
                !ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index) ||
                timer_type <= 0 ||
                dungeons_.find(dungeon_index) == dungeons_.end()) {
                return false;
            }
            has_event_gate = true;
            has_condition = true;
            continue;
        }
        int32_t expected = 0;
        if (IsTriggerControlTag(operation.operation_tag) ||
            symbols.find(operation.operation_tag) == symbols.end() ||
            operation.raw_arguments.size() != 1u ||
            !ParseInt32(operation.raw_arguments[0], &expected)) {
            return false;
        }
        has_condition = true;
    }
    return has_condition;
}

bool RaidPhaseRuntime::ValidateBehaviorBlock(
    const std::vector<RaidOperation>& operations,
    size_t begin,
    size_t end,
    const SymbolMap& symbols,
    const DungeonStateMap& dungeons) const {
    for (size_t index = begin; index < end; ++index) {
        const RaidOperation& operation = operations[index];
        if (operation.operation_tag == "SET") {
            if (!operation.raw_arguments.empty() || index + 1u >= end) {
                return false;
            }
            const RaidOperation& assignment = operations[++index];
            int32_t value = 0;
            if (IsBehaviorControlTag(assignment.operation_tag) ||
                symbols.find(assignment.operation_tag) == symbols.end() ||
                assignment.raw_arguments.size() != 1u ||
                !ParseInt32(assignment.raw_arguments[0], &value)) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "SET DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (operation.raw_arguments.size() != 2u ||
                !ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                dungeons.find(dungeon_index) == dungeons.end() ||
                !IsDungeonState(operation.raw_arguments[1])) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "RESERVE DUNGEON STATE") {
            int32_t dungeon_index = 0;
            int32_t seconds = 0;
            if (operation.raw_arguments.size() != 3u ||
                !ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                dungeons.find(dungeon_index) == dungeons.end() ||
                !IsDungeonState(operation.raw_arguments[1]) ||
                !ParseInt32(operation.raw_arguments[2], &seconds) ||
                seconds < 0) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "SET TIMER") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            int32_t seconds = 0;
            if (operation.raw_arguments.size() != 3u ||
                !ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index) ||
                !ParseInt32(operation.raw_arguments[2], &seconds) ||
                timer_type <= 0 || seconds < 0 ||
                dungeons.find(dungeon_index) == dungeons.end()) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "RESET TIMER") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            if (operation.raw_arguments.size() != 2u ||
                !ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index) ||
                timer_type <= 0 ||
                dungeons.find(dungeon_index) == dungeons.end()) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "CLEAR PHASE") {
            if (!operation.raw_arguments.empty() || index + 1u != end) {
                return false;
            }
            continue;
        }
        return false;
    }
    return begin < end;
}

bool RaidPhaseRuntime::ValidatePhaseDungeonReferences(
    const RaidPhase& phase,
    int32_t phase_index) const {
    const std::vector<RaidOperation>* containers[2] = {
        &phase.triggers, &phase.behaviors};
    for (size_t container = 0u; container < 2u; ++container) {
        const std::vector<RaidOperation>& operations = *containers[container];
        for (size_t index = 0u; index < operations.size(); ++index) {
            const RaidOperation& operation = operations[index];
            size_t argument_index = 0u;
            bool references_dungeon =
                operation.operation_tag == "ON CHANGE DUNGEON STATE" ||
                operation.operation_tag == "CHECK DUNGEON STATE" ||
                operation.operation_tag == "SET DUNGEON STATE" ||
                operation.operation_tag == "RESERVE DUNGEON STATE";
            if (operation.operation_tag == "CHECK TIMER END" ||
                operation.operation_tag == "SET TIMER" ||
                operation.operation_tag == "RESET TIMER") {
                references_dungeon = true;
                argument_index = 1u;
            }
            if (!references_dungeon) {
                continue;
            }
            int32_t dungeon_index = 0;
            if (argument_index >= operation.raw_arguments.size() ||
                !ParseInt32(operation.raw_arguments[argument_index],
                            &dungeon_index)) {
                return false;
            }
            const DungeonStateMap::const_iterator dungeon =
                dungeons_.find(dungeon_index);
            if (dungeon == dungeons_.end() ||
                dungeon->second.phase_index != phase_index) {
                return false;
            }
        }
    }
    return true;
}

bool RaidPhaseRuntime::ValidateRuntimeGrammar(
    const RaidDefinition& definition) const {
    if (!ValidateRaidDefinition(definition) ||
        definition.script.phase_max != 2 ||
        definition.script.phases.size() != 2u ||
        definition.script.phase_time_over_values.size() != 2u ||
        definition.script.phase_break_time_values.empty() ||
        definition.script.phase_break_time_values[0] <= 0 ||
        dungeons_.size() != static_cast<size_t>(kStatusBoardEntryCount)) {
        return false;
    }
    for (size_t phase_index = 0u;
         phase_index < definition.script.phases.size(); ++phase_index) {
        const RaidPhase& phase = definition.script.phases[phase_index];
        if (!ValidatePhaseDungeonReferences(
                phase, static_cast<int32_t>(phase_index))) {
            return false;
        }
        size_t trigger_begin = 0u;
        size_t behavior_begin = 0u;
        while (trigger_begin < phase.triggers.size() &&
               behavior_begin < phase.behaviors.size()) {
            size_t trigger_end = 0u;
            size_t behavior_end = 0u;
            if (!FindBlockRange(phase.triggers, trigger_begin, &trigger_end) ||
                !FindBlockRange(phase.behaviors,
                                behavior_begin,
                                &behavior_end) ||
                phase.triggers[trigger_begin].block_index !=
                    phase.behaviors[behavior_begin].block_index ||
                !ValidateTriggerBlock(phase.triggers,
                                      trigger_begin,
                                      trigger_end,
                                      symbols_) ||
                !ValidateBehaviorBlock(phase.behaviors,
                                       behavior_begin,
                                       behavior_end,
                                       symbols_,
                                       dungeons_)) {
                return false;
            }
            trigger_begin = trigger_end;
            behavior_begin = behavior_end;
        }
        if (trigger_begin != phase.triggers.size() ||
            behavior_begin != phase.behaviors.size()) {
            return false;
        }
    }
    return true;
}

bool RaidPhaseRuntime::InitializeOwnedDefinition(
    RaidDefinition* owned_definition) {
    if (!owned_definition || raid_id_ <= 0) {
        return false;
    }
    for (size_t phase_index = 0u;
         phase_index < owned_definition->script.phases.size(); ++phase_index) {
        const RaidPhase& phase = owned_definition->script.phases[phase_index];
        for (size_t index = 0u; index < phase.dungeons.size(); ++index) {
            const RaidDungeonInfo& source = phase.dungeons[index];
            DungeonState state;
            state.phase_index = static_cast<int32_t>(phase_index);
            state.initial_state = source.initial_state;
            state.state = source.initial_state;
            state.hp_symbol = source.hp_symbol;
            // CLIENT 0x53C6F0: symbol 0 draws every HP segment; symbol==the
            // PVF maximum hides the depleted gauge. It counts completed
            // clears. Copying the PVF maximum here starts a depleted board.
            state.hp_value = 0;
            state.party_max = source.party_max;
            if (!IsDungeonState(state.initial_state) ||
                !dungeons_.insert(std::make_pair(source.index, state)).second ||
                !symbols_.insert(
                     std::make_pair(source.hp_symbol, 0)).second) {
                return false;
            }
        }
        for (size_t index = 0u; index < phase.behaviors.size(); ++index) {
            if (phase.behaviors[index].operation_tag == "SET" &&
                index + 1u < phase.behaviors.size() &&
                phase.behaviors[index + 1u].block_index ==
                    phase.behaviors[index].block_index) {
                symbols_.insert(std::make_pair(
                    phase.behaviors[index + 1u].operation_tag, 0));
                ++index;
            }
        }
    }
    if (!ValidateRuntimeGrammar(*owned_definition)) {
        return false;
    }
    PublishDefinition(&definition_, owned_definition);
    instance_revision_ = 1u;
    return true;
}

bool RaidPhaseRuntime::Initialize(int32_t raid_id,
                                  const RaidDefinition& definition) {
    if (raid_id <= 0 || raid_id_ != 0) {
        return false;
    }
    try {
        RaidDefinition owned(definition);
        RaidPhaseRuntime staged;
        staged.raid_id_ = raid_id;
        if (!staged.InitializeOwnedDefinition(&owned)) {
            return false;
        }
        Swap(&staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool RaidPhaseRuntime::BeginPhase(int32_t phase_index,
                                  uint64_t event_time_seconds) {
    if (phase_index < 0 ||
        static_cast<size_t>(phase_index) >= definition_.script.phases.size() ||
        !CheckedAddSeconds(
            event_time_seconds,
            definition_.script.phase_time_over_values[phase_index],
            &phase_deadline_seconds_)) {
        return false;
    }
    phase_index_ = phase_index;
    phase_sequence_ = static_cast<uint32_t>(phase_index + 1);
    lifecycle_ = RAID_PHASE_RUNNING;
    current_time_seconds_ = event_time_seconds;
    break_deadline_seconds_ = 0u;
    timers_.clear();
    reserved_states_.clear();
    // Only the current phase's dungeons are live.  Every dungeon of the other
    // phases must read as hidden for the whole phase; the initial states in
    // the PVF apply from the moment their owning phase begins.
    for (DungeonStateMap::iterator dungeon = dungeons_.begin();
         dungeon != dungeons_.end(); ++dungeon) {
        dungeon->second.state = dungeon->second.phase_index == phase_index_
                                    ? dungeon->second.initial_state
                                    : "hide";
    }
    BumpRevision();

    RuntimeEvent initial;
    initial.kind = RUNTIME_EVENT_EVALUATE;
    initial.event_time_seconds = event_time_seconds;
    std::vector<RuntimeEvent> events;
    events.push_back(initial);
    return ProcessEvents(&events);
}

bool RaidPhaseRuntime::StartInPlace(uint64_t now_seconds) {
    if (raid_id_ <= 0 || lifecycle_ != RAID_PHASE_CREATED ||
        phase_index_ != -1 || phase_sequence_ != 0u) {
        return false;
    }
    current_time_seconds_ = now_seconds;
    return BeginPhase(0, now_seconds);
}

bool RaidPhaseRuntime::Start(uint64_t now_seconds) {
    try {
        RaidPhaseRuntime staged(*this);
        if (!staged.StartInPlace(now_seconds)) {
            return false;
        }
        Swap(&staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool RaidPhaseRuntime::MatchTriggerBlock(
    const std::vector<RaidOperation>& operations,
    size_t begin,
    size_t end,
    const RuntimeEvent& event) const {
    for (size_t index = begin; index < end; ++index) {
        const RaidOperation& operation = operations[index];
        if (operation.operation_tag == "IF") {
            continue;
        }
        if (operation.operation_tag == "ON CHANGE DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (!ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                event.kind != RUNTIME_EVENT_DUNGEON_STATE_CHANGED ||
                event.dungeon_index != dungeon_index) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "ON CHANGE SYMBOL") {
            const RaidOperation& symbol = operations[++index];
            if (event.kind != RUNTIME_EVENT_SYMBOL_CHANGED ||
                event.symbol != symbol.operation_tag) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "CHECK DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (!ParseInt32(operation.raw_arguments[0], &dungeon_index)) {
                return false;
            }
            const DungeonStateMap::const_iterator dungeon =
                dungeons_.find(dungeon_index);
            if (dungeon == dungeons_.end() ||
                dungeon->second.state != operation.raw_arguments[1]) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "CHECK TIMER END") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            if (!ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index) ||
                event.kind != RUNTIME_EVENT_TIMER_ENDED ||
                event.timer_type != timer_type ||
                event.dungeon_index != dungeon_index) {
                return false;
            }
            continue;
        }
        int32_t expected = 0;
        const SymbolMap::const_iterator symbol =
            symbols_.find(operation.operation_tag);
        if (symbol == symbols_.end() ||
            !ParseInt32(operation.raw_arguments[0], &expected) ||
            symbol->second != expected) {
            return false;
        }
    }
    return true;
}

bool RaidPhaseRuntime::SetDungeonState(
    int32_t dungeon_index,
    const std::string& state,
    uint64_t event_time_seconds,
    std::vector<RuntimeEvent>* events) {
    DungeonStateMap::iterator dungeon = dungeons_.find(dungeon_index);
    if (!events || lifecycle_ != RAID_PHASE_RUNNING ||
        dungeon == dungeons_.end() ||
        dungeon->second.phase_index != phase_index_ || !IsDungeonState(state)) {
        return false;
    }
    if (dungeon->second.state == state) {
        return true;
    }
    // Reopening begins a fresh clear-count cycle. The client state handler
    // changes only visibility and does not reset its cached symbol value.
    if (state == "open" &&
        !SetSymbol(dungeon->second.hp_symbol, 0, event_time_seconds, events)) {
        return false;
    }
    dungeon->second.state = state;
    BumpRevision();
    RuntimeEvent changed;
    changed.kind = RUNTIME_EVENT_DUNGEON_STATE_CHANGED;
    changed.dungeon_index = dungeon_index;
    changed.event_time_seconds = event_time_seconds;
    events->push_back(changed);
    return true;
}

bool RaidPhaseRuntime::SetSymbol(const std::string& symbol,
                                 int32_t value,
                                 uint64_t event_time_seconds,
                                 std::vector<RuntimeEvent>* events) {
    SymbolMap::iterator found = symbols_.find(symbol);
    if (!events || lifecycle_ != RAID_PHASE_RUNNING ||
        found == symbols_.end()) {
        return false;
    }
    if (found->second == value) {
        return true;
    }
    found->second = value;
    for (DungeonStateMap::iterator dungeon = dungeons_.begin();
         dungeon != dungeons_.end(); ++dungeon) {
        if (dungeon->second.hp_symbol == symbol) {
            dungeon->second.hp_value = value;
            break;
        }
    }
    BumpRevision();
    RuntimeEvent changed;
    changed.kind = RUNTIME_EVENT_SYMBOL_CHANGED;
    changed.symbol = symbol;
    changed.event_time_seconds = event_time_seconds;
    events->push_back(changed);
    return true;
}

bool RaidPhaseRuntime::ClearCurrentPhase(uint64_t event_time_seconds) {
    if (lifecycle_ != RAID_PHASE_RUNNING || phase_index_ < 0) {
        return false;
    }
    timers_.clear();
    reserved_states_.clear();
    phase_deadline_seconds_ = 0u;
    if (static_cast<size_t>(phase_index_ + 1) <
        definition_.script.phases.size()) {
        if (static_cast<size_t>(phase_index_) >=
                definition_.script.phase_break_time_values.size() ||
            !CheckedAddSeconds(
                event_time_seconds,
                definition_.script.phase_break_time_values[phase_index_],
                &break_deadline_seconds_)) {
            return false;
        }
        lifecycle_ = RAID_PHASE_BREAK;
    } else {
        lifecycle_ = RAID_PHASE_CLEARED;
        break_deadline_seconds_ = 0u;
    }
    BumpRevision();
    return true;
}

bool RaidPhaseRuntime::ExecuteBehaviorBlock(
    const std::vector<RaidOperation>& operations,
    size_t begin,
    size_t end,
    const RuntimeEvent& event,
    std::vector<RuntimeEvent>* events,
    size_t* operation_budget) {
    if (!events || !operation_budget) {
        return false;
    }
    for (size_t index = begin; index < end; ++index) {
        if (++(*operation_budget) > kMaximumRuntimeOperations ||
            lifecycle_ != RAID_PHASE_RUNNING) {
            return false;
        }
        const RaidOperation& operation = operations[index];
        if (operation.operation_tag == "SET") {
            const RaidOperation& assignment = operations[++index];
            int32_t value = 0;
            if (!ParseInt32(assignment.raw_arguments[0], &value) ||
                !SetSymbol(assignment.operation_tag,
                           value,
                           event.event_time_seconds,
                           events)) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "SET DUNGEON STATE") {
            int32_t dungeon_index = 0;
            if (!ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                !SetDungeonState(dungeon_index,
                                 operation.raw_arguments[1],
                                 event.event_time_seconds,
                                 events)) {
                return false;
            }
            continue;
        }
        if (operation.operation_tag == "RESERVE DUNGEON STATE") {
            int32_t dungeon_index = 0;
            int32_t seconds = 0;
            uint64_t deadline = 0u;
            if (!ParseInt32(operation.raw_arguments[0], &dungeon_index) ||
                !ParseInt32(operation.raw_arguments[2], &seconds) ||
                !IsCurrentPhaseDungeon(dungeon_index) ||
                !CheckedAddSeconds(event.event_time_seconds,
                                   seconds,
                                   &deadline)) {
                return false;
            }
            ReservedDungeonState state;
            state.state = operation.raw_arguments[1];
            state.deadline_seconds = deadline;
            reserved_states_[dungeon_index] = state;
            BumpRevision();
            continue;
        }
        if (operation.operation_tag == "SET TIMER") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            int32_t seconds = 0;
            uint64_t deadline = 0u;
            if (!ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index) ||
                !ParseInt32(operation.raw_arguments[2], &seconds) ||
                !IsCurrentPhaseDungeon(dungeon_index) ||
                !CheckedAddSeconds(event.event_time_seconds,
                                   seconds,
                                   &deadline)) {
                return false;
            }
            timers_[TimerKey(timer_type, dungeon_index)] = deadline;
            BumpRevision();
            continue;
        }
        if (operation.operation_tag == "RESET TIMER") {
            int32_t timer_type = 0;
            int32_t dungeon_index = 0;
            if (!ParseInt32(operation.raw_arguments[0], &timer_type) ||
                !ParseInt32(operation.raw_arguments[1], &dungeon_index)) {
                return false;
            }
            const TimerKey key(timer_type, dungeon_index);
            const TimerMap::iterator timer = timers_.find(key);
            if (timer != timers_.end()) {
                timers_.erase(timer);
                BumpRevision();
            }
            continue;
        }
        if (operation.operation_tag == "CLEAR PHASE") {
            return ClearCurrentPhase(event.event_time_seconds);
        }
        return false;
    }
    return true;
}

bool RaidPhaseRuntime::EvaluateEvent(const RuntimeEvent& event,
                                     std::vector<RuntimeEvent>* events,
                                     size_t* operation_budget) {
    if (!events || !operation_budget || lifecycle_ != RAID_PHASE_RUNNING ||
        phase_index_ < 0 ||
        static_cast<size_t>(phase_index_) >= definition_.script.phases.size()) {
        return false;
    }
    const RaidPhase& phase = definition_.script.phases[phase_index_];
    size_t trigger_begin = 0u;
    size_t behavior_begin = 0u;
    while (trigger_begin < phase.triggers.size() &&
           behavior_begin < phase.behaviors.size()) {
        size_t trigger_end = 0u;
        size_t behavior_end = 0u;
        if (!FindBlockRange(phase.triggers, trigger_begin, &trigger_end) ||
            !FindBlockRange(phase.behaviors,
                            behavior_begin,
                            &behavior_end)) {
            return false;
        }
        if (MatchTriggerBlock(phase.triggers,
                              trigger_begin,
                              trigger_end,
                              event) &&
            !ExecuteBehaviorBlock(phase.behaviors,
                                  behavior_begin,
                                  behavior_end,
                                  event,
                                  events,
                                  operation_budget)) {
            return false;
        }
        if (lifecycle_ != RAID_PHASE_RUNNING) {
            return true;
        }
        trigger_begin = trigger_end;
        behavior_begin = behavior_end;
    }
    return trigger_begin == phase.triggers.size() &&
           behavior_begin == phase.behaviors.size();
}

bool RaidPhaseRuntime::ProcessEvents(std::vector<RuntimeEvent>* events) {
    if (!events) {
        return false;
    }
    size_t operation_budget = 0u;
    for (size_t index = 0u; index < events->size(); ++index) {
        if (events->size() > kMaximumRuntimeEvents) {
            return false;
        }
        if (lifecycle_ != RAID_PHASE_RUNNING) {
            return true;
        }
        // Behavior execution appends derived events and may reallocate the
        // vector.  Keep an owned event copy so later operations in the same
        // behavior block retain the exact triggering timestamp/source.
        const RuntimeEvent event = (*events)[index];
        if (!EvaluateEvent(event,
                           events,
                           &operation_budget)) {
            return false;
        }
    }
    return true;
}

bool RaidPhaseRuntime::AdvanceInPlace(uint64_t now_seconds) {
    if (now_seconds < current_time_seconds_ ||
        lifecycle_ == RAID_PHASE_CREATED) {
        return false;
    }
    while (current_time_seconds_ < now_seconds) {
        if (lifecycle_ == RAID_PHASE_CLEARED ||
            lifecycle_ == RAID_PHASE_TIMED_OUT) {
            current_time_seconds_ = now_seconds;
            return true;
        }
        if (lifecycle_ == RAID_PHASE_BREAK) {
            if (break_deadline_seconds_ == 0u) {
                return false;
            }
            if (break_deadline_seconds_ > now_seconds) {
                current_time_seconds_ = now_seconds;
                return true;
            }
            lifecycle_ = RAID_PHASE_TIMED_OUT;
            break_deadline_seconds_ = 0u;
            phase_deadline_seconds_ = 0u;
            timers_.clear();
            reserved_states_.clear();
            BumpRevision();
            current_time_seconds_ = now_seconds;
            return true;
        }
        if (lifecycle_ != RAID_PHASE_RUNNING ||
            phase_deadline_seconds_ == 0u) {
            return false;
        }

        // The phase cap is the hard upper bound.  Strictly-earlier timer or
        // reservation work runs first; an equal deadline deterministically
        // times the phase out without applying same-second side effects.
        uint64_t next_deadline = phase_deadline_seconds_;
        for (ReservedStateMap::const_iterator state =
                 reserved_states_.begin();
             state != reserved_states_.end(); ++state) {
            if (state->second.deadline_seconds < next_deadline) {
                next_deadline = state->second.deadline_seconds;
            }
        }
        for (TimerMap::const_iterator timer = timers_.begin();
             timer != timers_.end(); ++timer) {
            if (timer->second < next_deadline) {
                next_deadline = timer->second;
            }
        }
        if (next_deadline > now_seconds) {
            current_time_seconds_ = now_seconds;
            return true;
        }
        current_time_seconds_ = next_deadline;
        if (phase_deadline_seconds_ == next_deadline) {
            lifecycle_ = RAID_PHASE_TIMED_OUT;
            timers_.clear();
            reserved_states_.clear();
            phase_deadline_seconds_ = 0u;
            BumpRevision();
            current_time_seconds_ = now_seconds;
            return true;
        }

        std::vector<RuntimeEvent> events;
        for (ReservedStateMap::iterator state = reserved_states_.begin();
             state != reserved_states_.end();) {
            ReservedStateMap::iterator current = state++;
            if (current->second.deadline_seconds != next_deadline) {
                continue;
            }
            const int32_t dungeon_index = current->first;
            const std::string next_state = current->second.state;
            reserved_states_.erase(current);
            BumpRevision();
            if (!SetDungeonState(dungeon_index,
                                 next_state,
                                 next_deadline,
                                 &events)) {
                return false;
            }
        }
        for (TimerMap::iterator timer = timers_.begin();
             timer != timers_.end();) {
            TimerMap::iterator current = timer++;
            if (current->second != next_deadline) {
                continue;
            }
            RuntimeEvent ended;
            ended.kind = RUNTIME_EVENT_TIMER_ENDED;
            ended.timer_type = current->first.timer_type;
            ended.dungeon_index = current->first.dungeon_index;
            ended.event_time_seconds = next_deadline;
            timers_.erase(current);
            BumpRevision();
            events.push_back(ended);
        }
        if (!events.empty() && !ProcessEvents(&events)) {
            return false;
        }
    }
    return true;
}

bool RaidPhaseRuntime::StartNextPhase(uint64_t now_seconds) {
    if (lifecycle_ != RAID_PHASE_BREAK ||
        now_seconds < current_time_seconds_ ||
        break_deadline_seconds_ == 0u ||
        now_seconds >= break_deadline_seconds_) {
        return false;
    }
    try {
        RaidPhaseRuntime staged(*this);
        if (!staged.BeginPhase(staged.phase_index_ + 1, now_seconds)) {
            return false;
        }
        Swap(&staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool RaidPhaseRuntime::ResetBreakDeadline(uint64_t now_seconds) {
    uint64_t deadline = 0u;
    if (lifecycle_ != RAID_PHASE_BREAK || now_seconds < current_time_seconds_ || phase_index_ < 0 ||
        static_cast<size_t>(phase_index_) >= definition_.script.phase_break_time_values.size() ||
        !CheckedAddSeconds(now_seconds, definition_.script.phase_break_time_values[phase_index_], &deadline)) return false;
    current_time_seconds_ = now_seconds;
    break_deadline_seconds_ = deadline;
    BumpRevision();
    return true;
}

bool RaidPhaseRuntime::AdvanceTo(uint64_t now_seconds) {
    try {
        RaidPhaseRuntime staged(*this);
        if (!staged.AdvanceInPlace(now_seconds)) {
            return false;
        }
        Swap(&staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool RaidPhaseRuntime::IsCurrentPhaseDungeon(int32_t dungeon_index) const {
    const DungeonStateMap::const_iterator dungeon =
        dungeons_.find(dungeon_index);
    return lifecycle_ == RAID_PHASE_RUNNING &&
           dungeon != dungeons_.end() &&
           dungeon->second.phase_index == phase_index_;
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonEnter(
    int32_t dungeon_index) {
    const DungeonStateMap::const_iterator dungeon =
        dungeons_.find(dungeon_index);
    return IsCurrentPhaseDungeon(dungeon_index) &&
                   dungeon->second.state == "open"
               ? RAID_PHASE_EVENT_APPLIED
               : RAID_PHASE_EVENT_REJECTED;
}

int32_t RaidPhaseRuntime::RequiredDungeonClears(int32_t dungeon_index) const {
    const DungeonStateMap::const_iterator found = dungeons_.find(dungeon_index);
    if (found == dungeons_.end() || found->second.phase_index < 0 ||
        static_cast<size_t>(found->second.phase_index) >= definition_.script.phases.size()) {
        return 0;
    }
    const std::vector<RaidDungeonInfo>& entries =
        definition_.script.phases[found->second.phase_index].dungeons;
    for (size_t i = 0u; i < entries.size(); ++i) {
        if (entries[i].index == dungeon_index) return entries[i].hp_value;
    }
    return 0;
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonClearInPlace(
    int32_t dungeon_index) {
    const DungeonStateMap::const_iterator dungeon =
        dungeons_.find(dungeon_index);
    if (!IsCurrentPhaseDungeon(dungeon_index) ||
        dungeon->second.state != "open") {
        return RAID_PHASE_EVENT_REJECTED;
    }
    const int32_t required = RequiredDungeonClears(dungeon_index);
    if (required <= 0 || dungeon->second.hp_value < 0 ||
        dungeon->second.hp_value >= required) {
        return RAID_PHASE_EVENT_REJECTED;
    }
    const int32_t completed = dungeon->second.hp_value + 1;
    std::vector<RuntimeEvent> events;
    // Increment and the terminal state transition share one staged mutation;
    // every caller (including concurrently clearing parties) uses this owner.
    if (!SetSymbol(dungeon->second.hp_symbol, completed,
                   current_time_seconds_, &events) ||
        (completed == required &&
         !SetDungeonState(dungeon_index, "clear", current_time_seconds_, &events)) ||
        !ProcessEvents(&events)) {
        return RAID_PHASE_EVENT_REJECTED;
    }
    return RAID_PHASE_EVENT_APPLIED;
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonClear(
    int32_t dungeon_index) {
    try {
        RaidPhaseRuntime staged(*this);
        const RaidPhaseEventResult result =
            staged.OnDungeonClearInPlace(dungeon_index);
        if (result == RAID_PHASE_EVENT_APPLIED) {
            Swap(&staged);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return RAID_PHASE_EVENT_REJECTED;
    }
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonFailure(
    int32_t dungeon_index) {
    const DungeonStateMap::const_iterator dungeon =
        dungeons_.find(dungeon_index);
    if (!IsCurrentPhaseDungeon(dungeon_index) ||
        dungeon->second.state != "open") {
        return RAID_PHASE_EVENT_REJECTED;
    }
    return RAID_PHASE_EVENT_UNSUPPORTED;
}

RaidPhaseEventResult RaidPhaseRuntime::OnEnergyDeviceDestroyed() {
    try {
        RaidPhaseRuntime staged(*this);
        const std::string symbol("BLACK VOLCANO BARRIER");
        SymbolMap::const_iterator value = staged.symbols_.find(symbol);
        DungeonStateMap::const_iterator energy = staged.dungeons_.find(218);
        if (staged.lifecycle_ != RAID_PHASE_RUNNING || staged.phase_index_ != 1 ||
            energy == staged.dungeons_.end() || energy->second.state != "open" ||
            value == staged.symbols_.end() || value->second < 0 || value->second > 10000)
            return RAID_PHASE_EVENT_REJECTED;
        std::vector<RuntimeEvent> events;
        const int next = value->second < 100 ? 0 : value->second - 100;
        if (!staged.SetSymbol(symbol, next, staged.current_time_seconds_, &events) ||
            !staged.ProcessEvents(&events)) return RAID_PHASE_EVENT_REJECTED;
        Swap(&staged);
        return RAID_PHASE_EVENT_APPLIED;
    } catch (const std::bad_alloc&) { return RAID_PHASE_EVENT_REJECTED; }
}

RaidPhaseEventResult RaidPhaseRuntime::OnEnergyDungeonClear(int32_t credited_small_devices) {
    if (credited_small_devices < 0 || credited_small_devices > 5) return RAID_PHASE_EVENT_REJECTED;
    try {
        RaidPhaseRuntime staged(*this);
        const std::string symbol("BLACK VOLCANO BARRIER");
        SymbolMap::const_iterator value = staged.symbols_.find(symbol);
        if (staged.lifecycle_ != RAID_PHASE_RUNNING || staged.phase_index_ != 1 ||
            value == staged.symbols_.end() || value->second < 0 || value->second > 10000)
            return RAID_PHASE_EVENT_REJECTED;
        // Completing the actual dungeon proves the five-device native gate
        // was passed. Account for missing reports without double subtracting
        // previously accepted device reports; total credit per clear is 25%.
        const int remaining = 2500 - credited_small_devices * 100;
        const int next = value->second < remaining ? 0 : value->second - remaining;
        std::vector<RuntimeEvent> events;
        if (!staged.SetSymbol(symbol, next, staged.current_time_seconds_, &events) ||
            !staged.ProcessEvents(&events) ||
            staged.OnDungeonClearInPlace(218) != RAID_PHASE_EVENT_APPLIED)
            return RAID_PHASE_EVENT_REJECTED;
        Swap(&staged);
        return RAID_PHASE_EVENT_APPLIED;
    } catch (const std::bad_alloc&) { return RAID_PHASE_EVENT_REJECTED; }
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonHitPointInPlace(
    int32_t dungeon_index,
    int32_t hit_point) {
    DungeonStateMap::const_iterator dungeon = dungeons_.find(dungeon_index);
    if (hit_point < 0 || hit_point > RequiredDungeonClears(dungeon_index) ||
        !IsCurrentPhaseDungeon(dungeon_index) ||
        dungeon->second.state != "open") {
        return RAID_PHASE_EVENT_REJECTED;
    }
    std::vector<RuntimeEvent> events;
    if (!SetSymbol(dungeon->second.hp_symbol,
                   hit_point,
                   current_time_seconds_,
                   &events) ||
        !ProcessEvents(&events)) {
        return RAID_PHASE_EVENT_REJECTED;
    }
    return RAID_PHASE_EVENT_APPLIED;
}

RaidPhaseEventResult RaidPhaseRuntime::OnDungeonHitPoint(
    int32_t dungeon_index,
    int32_t hit_point) {
    try {
        RaidPhaseRuntime staged(*this);
        const RaidPhaseEventResult result =
            staged.OnDungeonHitPointInPlace(dungeon_index, hit_point);
        if (result == RAID_PHASE_EVENT_APPLIED) {
            Swap(&staged);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return RAID_PHASE_EVENT_REJECTED;
    }
}

bool RaidPhaseRuntime::GetSnapshot(RaidPhaseRuntimeSnapshot* snapshot) const {
    if (!snapshot || raid_id_ <= 0) {
        return false;
    }
    try {
        RaidPhaseRuntimeSnapshot staged;
        staged.raid_id = raid_id_;
        staged.raid_config_index = definition_.list_entry.raid_id;
        staged.lifecycle = lifecycle_;
        staged.phase_index = phase_index_;
        staged.phase_sequence = phase_sequence_;
        staged.instance_revision = instance_revision_;
        staged.current_time_seconds = current_time_seconds_;
        staged.phase_deadline_seconds = phase_deadline_seconds_;
        staged.break_deadline_seconds = break_deadline_seconds_;
        for (DungeonStateMap::const_iterator dungeon = dungeons_.begin();
             dungeon != dungeons_.end(); ++dungeon) {
            RaidDungeonRuntimeSnapshot value;
            value.dungeon_index = dungeon->first;
            value.phase_index = dungeon->second.phase_index;
            value.state = dungeon->second.state;
            value.hp_symbol = dungeon->second.hp_symbol;
            value.hp_value = dungeon->second.hp_value;
            value.party_max = dungeon->second.party_max;
            staged.dungeons.push_back(value);
        }
        for (SymbolMap::const_iterator symbol = symbols_.begin();
             symbol != symbols_.end(); ++symbol) {
            RaidSymbolRuntimeSnapshot value;
            value.symbol = symbol->first;
            value.value = symbol->second;
            const std::map<std::string, int32_t>::const_iterator wire_id =
                definition_.symbol_ids.find(symbol->first);
            value.symbol_id = wire_id == definition_.symbol_ids.end()
                                  ? 0
                                  : wire_id->second;
            staged.symbols.push_back(value);
        }
        for (TimerMap::const_iterator timer = timers_.begin();
             timer != timers_.end(); ++timer) {
            RaidTimerRuntimeSnapshot value;
            value.timer_type = timer->first.timer_type;
            value.dungeon_index = timer->first.dungeon_index;
            value.deadline_seconds = timer->second;
            staged.timers.push_back(value);
        }
        for (ReservedStateMap::const_iterator state =
                 reserved_states_.begin();
             state != reserved_states_.end(); ++state) {
            RaidReservedDungeonStateSnapshot value;
            value.dungeon_index = state->first;
            value.state = state->second.state;
            value.deadline_seconds = state->second.deadline_seconds;
            staged.reserved_states.push_back(value);
        }
        snapshot->Swap(&staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

const RaidDefinition& RaidPhaseRuntime::definition() const {
    return definition_;
}

int32_t RaidPhaseRuntime::raid_id() const { return raid_id_; }

uint64_t RaidPhaseRuntime::instance_revision() const {
    return instance_revision_;
}

RaidPhaseLifecycle RaidPhaseRuntime::lifecycle() const {
    return lifecycle_;
}

void RaidPhaseRuntime::BumpRevision() {
    if (instance_revision_ != std::numeric_limits<uint64_t>::max()) {
        ++instance_revision_;
    }
}

void RaidPhaseRuntime::Swap(RaidPhaseRuntime* other) {
    if (!other || other == this) {
        return;
    }
    using std::swap;
    SwapDefinition(&definition_, &other->definition_);
    swap(raid_id_, other->raid_id_);
    swap(lifecycle_, other->lifecycle_);
    swap(phase_index_, other->phase_index_);
    swap(phase_sequence_, other->phase_sequence_);
    swap(instance_revision_, other->instance_revision_);
    swap(current_time_seconds_, other->current_time_seconds_);
    swap(phase_deadline_seconds_, other->phase_deadline_seconds_);
    swap(break_deadline_seconds_, other->break_deadline_seconds_);
    dungeons_.swap(other->dungeons_);
    symbols_.swap(other->symbols_);
    timers_.swap(other->timers_);
    reserved_states_.swap(other->reserved_states_);
}

}  // namespace raid
