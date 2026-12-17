#include "old_game/dungeon/raid/raid_definition_catalog.h"

#include <map>
#include <new>
#include <utility>
#include <vector>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "infra/concurrent/thread/mutex.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/etc/raid/raid_list_importer.h"
#include "old_data/PVF/etc/raid/raid_script_importer.h"
#include "old_game/dungeon/raid/raid_manager.h"

namespace raid {
namespace {

typedef std::map<int32_t, RaidDefinition> RaidDefinitionMap;

// CDataManager initializes this catalog before service threads start.  The
// mutex also makes accidental duplicate initialization fail deterministically
// and serializes safe owned-copy reads.
Mutex g_raid_definition_catalog_mutex;
RaidDefinitionMap g_raid_definitions;
bool g_raid_definition_catalog_loaded = false;

// Optional operator overrides for PVF raid policies.  The CN PVF Anton
// definition requires 10 members and one entry-cost item per member; small
// test environments cannot meet either bar.  A missing file or missing key
// keeps the official PVF value untouched.
struct RaidPolicyOverride {
    RaidPolicyOverride()
        : start_minimum_member(-1),
          entry_cost_item_id(-1),
          entry_cost_item_count(-1) {}
    int32_t start_minimum_member;
    int32_t entry_cost_item_id;
    int32_t entry_cost_item_count;
};

std::string TrimOverrideField(const std::string& text) {
    const size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return std::string();
    const size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

RaidPolicyOverride LoadRaidPolicyOverride() {
    RaidPolicyOverride result;
    FILE* const file = std::fopen("cfg/raid_policy_override.cfg", "rb");
    if (!file) return result;
    char line[256];
    while (std::fgets(line, sizeof(line), file)) {
        std::string text(line);
        const size_t comment = text.find_first_of("#;");
        if (comment != std::string::npos) text.erase(comment);
        const size_t equals = text.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = TrimOverrideField(text.substr(0, equals));
        const std::string value = TrimOverrideField(text.substr(equals + 1));
        if (key.empty() || value.empty()) continue;
        const long parsed = std::strtol(value.c_str(), 0, 10);
        if (key == "start_minimum_member" && parsed >= 1) {
            result.start_minimum_member = static_cast<int32_t>(parsed);
        } else if (key == "entry_cost_item_id" && parsed >= 0) {
            result.entry_cost_item_id = static_cast<int32_t>(parsed);
        } else if (key == "entry_cost_item_count" && parsed >= 0) {
            result.entry_cost_item_count = static_cast<int32_t>(parsed);
        }
    }
    std::fclose(file);
    return result;
}

void ApplyRaidPolicyOverride(const RaidPolicyOverride& policy_override,
                             RaidDefinitionPolicy* policy) {
    if (!policy) return;
    if (policy_override.start_minimum_member >= 1 &&
        policy_override.start_minimum_member <= policy->member_max) {
        policy->start_minimum_member = policy_override.start_minimum_member;
    }
    if (policy_override.entry_cost_item_id >= 0) {
        policy->entry_cost_item_id =
            static_cast<uint32_t>(policy_override.entry_cost_item_id);
        if (policy_override.entry_cost_item_id == 0) {
            policy->entry_cost_item_count = 0u;
        } else if (policy_override.entry_cost_item_count > 0) {
            policy->entry_cost_item_count =
                static_cast<uint32_t>(policy_override.entry_cost_item_count);
        }
    }
}

void PublishRaidDefinition(RaidDefinition* destination,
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
    destination->status_board.entries.swap(
        staged->status_board.entries);
    destination->symbol_ids.swap(staged->symbol_ids);
}

}  // namespace

bool LoadRaidDefinitionCatalog(const char* raid_list_filename,
                               const char* status_board_filename) {
    if (!raid_list_filename || raid_list_filename[0] == '\0' ||
        !status_board_filename || status_board_filename[0] == '\0') {
        return false;
    }

    MutexGuard catalog_guard(&g_raid_definition_catalog_mutex);
    if (g_raid_definition_catalog_loaded) {
        return false;
    }

    std::vector<RaidListEntry> list_entries;
    if (!ImportRaidList(&list_entries, raid_list_filename) ||
        list_entries.empty()) {
        return false;
    }

    RaidDefinitionMap staged_definitions;
    std::vector<RaidDefinitionPolicy> staged_policies;
    const RaidPolicyOverride policy_override = LoadRaidPolicyOverride();
    try {
        staged_policies.reserve(list_entries.size());
        for (std::vector<RaidListEntry>::const_iterator entry =
                 list_entries.begin();
             entry != list_entries.end(); ++entry) {
            RaidDefinition definition;
            if (!ImportRaidDefinition(&definition,
                                      *entry,
                                      status_board_filename)) {
                return false;
            }
            const std::pair<RaidDefinitionMap::iterator, bool> inserted =
                staged_definitions.insert(
                    std::make_pair(entry->raid_id, definition));
            if (!inserted.second) {
                return false;
            }
            RaidDefinitionPolicy policy;
            policy.raid_config_index = entry->raid_id;
            policy.member_max = definition.script.raid_member_max;
            policy.start_minimum_member =
                definition.script.raid_start_minimum_member;
            policy.disconnect_wait_seconds =
                definition.script.disconnect_member_wait_time;
            policy.start_delay_seconds =
                definition.script.start_delay_time;
            policy.entry_cost_item_id =
                definition.script.entry_cost.item_id;
            policy.entry_cost_item_count =
                definition.script.entry_cost.item_count;
            ApplyRaidPolicyOverride(policy_override, &policy);
            if (!policy.IsValid()) {
                return false;
            }
            staged_policies.push_back(policy);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }

    if (staged_definitions.size() != list_entries.size() ||
        !GetRaidManager().ReplaceRaidDefinitions(staged_policies)) {
        return false;
    }

    g_raid_definitions.swap(staged_definitions);
    g_raid_definition_catalog_loaded = true;
    {
        cMyTrace trace("raid::LoadRaidDefinitionCatalog", 0, 0);
        trace("[RAID_POLICY_OVERRIDE] definitions=%u min_member_override=%d entry_cost_override=%d",
              static_cast<unsigned int>(g_raid_definitions.size()),
              policy_override.start_minimum_member,
              policy_override.entry_cost_item_id);
    }
    return true;
}

bool CopyRaidDefinition(int32_t raid_config_index,
                        RaidDefinition* destination) {
    if (!destination || raid_config_index < 0) {
        return false;
    }
    MutexGuard catalog_guard(&g_raid_definition_catalog_mutex);
    if (!g_raid_definition_catalog_loaded) {
        return false;
    }
    const RaidDefinitionMap::const_iterator definition =
        g_raid_definitions.find(raid_config_index);
    if (definition == g_raid_definitions.end()) {
        return false;
    }
    RaidDefinition copied;
    try {
        copied = definition->second;
    } catch (const std::bad_alloc&) {
        return false;
    }
    PublishRaidDefinition(destination, &copied);
    return true;
}

size_t GetRaidDefinitionCount() {
    MutexGuard catalog_guard(&g_raid_definition_catalog_mutex);
    return g_raid_definitions.size();
}

}  // namespace raid
