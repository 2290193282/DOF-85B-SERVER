#include "old_data/PVF/etc/raid/raid_script_validation.h"

#include <cstddef>
#include <map>
#include <set>

namespace raid {
namespace {

bool CollectOperationBlocks(const std::vector<RaidOperation>& operations,
                            std::set<int32_t>* blocks) {
    if (!blocks) {
        return false;
    }
    if (operations.empty()) {
        return true;
    }
    std::map<int32_t, std::set<int32_t> > ordinals;
    int32_t previous_block = -1;
    int32_t previous_ordinal = -1;
    for (std::vector<RaidOperation>::const_iterator it = operations.begin();
         it != operations.end(); ++it) {
        if (it->block_index < 0 || it->operation_ordinal < 0 ||
            it->operation_tag.empty() ||
            !ordinals[it->block_index].insert(it->operation_ordinal).second) {
            return false;
        }
        if (previous_block < 0) {
            if (it->block_index != 0 || it->operation_ordinal != 0) {
                return false;
            }
        } else if (it->block_index == previous_block) {
            if (static_cast<int64_t>(it->operation_ordinal) !=
                static_cast<int64_t>(previous_ordinal) + 1) {
                return false;
            }
        } else if (static_cast<int64_t>(it->block_index) !=
                       static_cast<int64_t>(previous_block) + 1 ||
                   it->operation_ordinal != 0) {
            return false;
        }
        previous_block = it->block_index;
        previous_ordinal = it->operation_ordinal;
    }

    int32_t expected_block = 0;
    for (std::map<int32_t, std::set<int32_t> >::const_iterator block =
             ordinals.begin();
         block != ordinals.end(); ++block, ++expected_block) {
        if (block->first != expected_block || block->second.empty()) {
            return false;
        }
        int32_t expected_ordinal = 0;
        for (std::set<int32_t>::const_iterator ordinal = block->second.begin();
             ordinal != block->second.end(); ++ordinal, ++expected_ordinal) {
            if (*ordinal != expected_ordinal) {
                return false;
            }
        }
        blocks->insert(block->first);
    }
    return true;
}

bool ValidatePhase(const RaidPhase& phase, std::set<int32_t>* dungeon_indexes) {
    if (!dungeon_indexes || phase.phase_name.empty() ||
        phase.title_image_path.empty() || phase.dungeons.empty()) {
        return false;
    }

    std::set<int32_t> trigger_blocks;
    std::set<int32_t> behavior_blocks;
    if (!CollectOperationBlocks(phase.triggers, &trigger_blocks) ||
        !CollectOperationBlocks(phase.behaviors, &behavior_blocks) ||
        trigger_blocks != behavior_blocks) {
        return false;
    }

    for (std::vector<RaidRewardEntry>::const_iterator reward =
             phase.clear_reward_entries.begin();
         reward != phase.clear_reward_entries.end(); ++reward) {
        if (reward->reward_kind.empty()) {
            return false;
        }
    }

    for (std::vector<RaidDungeonInfo>::const_iterator dungeon =
             phase.dungeons.begin();
         dungeon != phase.dungeons.end(); ++dungeon) {
        if (dungeon->index <= 0 || dungeon->initial_state.empty() ||
            dungeon->party_max <= 0 ||
            dungeon->party_max > kMaximumDungeonPartyCount ||
            (dungeon->party_member_max.present &&
             (dungeon->party_member_max.value <= 0 ||
              dungeon->party_member_max.value > kMaximumMemberCount)) ||
            dungeon->hp_symbol.empty() || dungeon->hp_value <= 0 ||
            !dungeon_indexes->insert(dungeon->index).second) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool ValidateRaidPvfPath(const std::string& path) {
    if (path.empty() || path.size() >= 260u || path[0] == '/' ||
        path.find(':') != std::string::npos ||
        path.find('\\') != std::string::npos ||
        path.find('\0') != std::string::npos ||
        path.find("//") != std::string::npos) {
        return false;
    }

    std::string::size_type segment_start = 0;
    for (;;) {
        const std::string::size_type slash = path.find('/', segment_start);
        const std::string::size_type segment_length =
            slash == std::string::npos ? path.size() - segment_start
                                       : slash - segment_start;
        if (segment_length == 0u ||
            (segment_length == 1u && path[segment_start] == '.') ||
            (segment_length == 2u && path[segment_start] == '.' &&
             path[segment_start + 1u] == '.')) {
            return false;
        }
        if (slash == std::string::npos) {
            return true;
        }
        segment_start = slash + 1;
    }
}

bool ValidateRaidListEntry(const RaidListEntry& entry) {
    return entry.raid_id >= 0 && ValidateRaidPvfPath(entry.script_path);
}

bool ValidateRaidScript(const RaidScript& script) {
    if (script.phase_max <= 0 ||
        static_cast<std::size_t>(script.phase_max) != script.phases.size() ||
        script.raid_member_max <= 0 ||
        script.raid_member_max > kMaximumMemberCount ||
        script.raid_start_minimum_member <= 0 ||
        script.raid_start_minimum_member > script.raid_member_max ||
        script.disconnect_member_wait_time < 0 || script.start_delay_time < 0 ||
        script.phase_time_over_values.size() != script.phases.size() ||
        script.phase_break_time_values.empty() ||
        // A zeroed entry-cost pair is a deliberate "no ticket" policy (the
        // runtime StageAdmissions and the start barrier both accept it);
        // only a half-filled pair is malformed.
        (script.entry_cost.item_id == 0u) !=
            (script.entry_cost.item_count == 0u)) {
        return false;
    }

    for (std::vector<int32_t>::const_iterator value =
             script.phase_time_over_values.begin();
         value != script.phase_time_over_values.end(); ++value) {
        if (*value <= 0) {
            return false;
        }
    }
    for (std::vector<int32_t>::const_iterator value =
             script.phase_break_time_values.begin();
         value != script.phase_break_time_values.end(); ++value) {
        if (*value < 0) {
            return false;
        }
    }

    std::set<int32_t> dungeon_indexes;
    for (std::vector<RaidPhase>::const_iterator phase = script.phases.begin();
         phase != script.phases.end(); ++phase) {
        if (!ValidatePhase(*phase, &dungeon_indexes)) {
            return false;
        }
    }
    return dungeon_indexes.size() == kStatusBoardEntryCount;
}

bool ValidateRaidStatusBoard(const RaidStatusBoard& board) {
    if (board.entries.size() != kStatusBoardEntryCount) {
        return false;
    }
    std::set<int32_t> dungeon_indexes;
    for (std::vector<RaidStatusBoardEntry>::const_iterator entry =
             board.entries.begin();
         entry != board.entries.end(); ++entry) {
        if (entry->dungeon_index <= 0 ||
            static_cast<uint32_t>(entry->x) != entry->x_raw ||
            static_cast<uint32_t>(entry->y) != entry->y_raw ||
            !dungeon_indexes.insert(entry->dungeon_index).second) {
            return false;
        }
    }
    return true;
}

bool ValidateRaidDefinition(const RaidDefinition& definition) {
    if (!ValidateRaidListEntry(definition.list_entry) ||
        !ValidateRaidScript(definition.script) ||
        !ValidateRaidStatusBoard(definition.status_board)) {
        return false;
    }

    std::set<int32_t> script_dungeons;
    for (std::vector<RaidPhase>::const_iterator phase =
             definition.script.phases.begin();
         phase != definition.script.phases.end(); ++phase) {
        for (std::vector<RaidDungeonInfo>::const_iterator dungeon =
                 phase->dungeons.begin();
             dungeon != phase->dungeons.end(); ++dungeon) {
            script_dungeons.insert(dungeon->index);
        }
    }

    std::set<int32_t> board_dungeons;
    for (std::vector<RaidStatusBoardEntry>::const_iterator entry =
             definition.status_board.entries.begin();
         entry != definition.status_board.entries.end(); ++entry) {
        board_dungeons.insert(entry->dungeon_index);
    }
    return script_dungeons == board_dungeons;
}

}  // namespace raid
