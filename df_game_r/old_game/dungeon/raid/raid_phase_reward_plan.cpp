#include "old_game/dungeon/raid/raid_phase_reward_plan.h"

#include <limits.h>
#include <new>

#include "common/manager/data_manager.h"
#include "common/manager/server_utility.h"
#include "old_game/dungeon/raid/raid_definition_catalog.h"
#include "old_game/economy/inventory/item_list.h"

namespace raid {
namespace {

const uint32_t kDefaultRewardRank = 0xffffffffu;

struct RewardCategory {
    const char* tag;
    RaidPhaseRewardKind kind;
};

const RewardCategory kRewardCategories[] = {
    {"gold", RAID_PHASE_REWARD_GOLD},
    {"party_card", RAID_PHASE_REWARD_PARTY_CARD},
    {"squad_item", RAID_PHASE_REWARD_SQUAD_ITEM},
    {"pcroom_card", RAID_PHASE_REWARD_PCROOM_CARD},
};

bool ChooseContainer(const RaidPhase& phase,
                     const char* kind,
                     int32_t rank,
                     const RaidRewardEntry** selected) {
    bool exact = false;
    for (size_t index = 0u; index < phase.clear_reward_entries.size(); ++index) {
        const RaidRewardEntry& entry = phase.clear_reward_entries[index];
        if (entry.reward_kind == kind && entry.values[1] > 0u &&
            entry.values[0] == static_cast<uint32_t>(rank)) exact = true;
    }
    const uint32_t wanted_rank = exact ? static_cast<uint32_t>(rank)
                                       : kDefaultRewardRank;
    uint64_t total = 0u;
    for (size_t index = 0u; index < phase.clear_reward_entries.size(); ++index) {
        const RaidRewardEntry& entry = phase.clear_reward_entries[index];
        if (entry.reward_kind != kind || entry.values[0] != wanted_rank ||
            entry.values[1] == 0u) continue;
        if (entry.values[2] == 0u || entry.values[2] > static_cast<uint32_t>(INT_MAX))
            return false;
        total += entry.values[1];
        if (total > static_cast<uint64_t>(INT_MAX)) return false;
    }
    if (total == 0u) return false;

    // The existing global RNG can return its upper endpoint. Reject that
    // endpoint instead of assigning it extra probability to any reward row.
    uint32_t roll = 0u;
    if (total > 1u) {
        bool valid = false;
        for (unsigned attempt = 0u; attempt < 64u; ++attempt) {
            roll = get_rand_int(static_cast<int>(total));
            if (roll < total) { valid = true; break; }
        }
        if (!valid) return false;
    }
    for (size_t index = 0u; index < phase.clear_reward_entries.size(); ++index) {
        const RaidRewardEntry& entry = phase.clear_reward_entries[index];
        if (entry.reward_kind != kind || entry.values[0] != wanted_rank ||
            entry.values[1] == 0u) continue;
        if (roll < entry.values[1]) { *selected = &entry; return true; }
        roll -= entry.values[1];
    }
    return false;
}

bool ExpandContainer(CItemList* items,
                     const RaidRewardEntry& selected,
                     RaidPhaseRewardKind kind,
                     RaidPhaseRewardPlanEntry* destination) {
    CItem* const container = items->find_item(static_cast<int>(selected.values[2]));
    if (!container || !container->is_stackable() ||
        static_cast<CStackableItem*>(container)->GetItemType() != 13) return false;

    RaidPhaseRewardPlanEntry staged;
    staged.kind = kind;
    staged.container_item_id = selected.values[2];
    staged.rare_flag = selected.values[3];
    if (items->get_lotto_item(static_cast<int>(selected.values[2]),
                              reinterpret_cast<char*>(&staged.item)) != &staged.item)
        return false;
    const int item_id = staged.item.getKey();
    if (item_id < 0) return false;
    staged.item_id = static_cast<uint32_t>(item_id);
    staged.is_gold = item_id == 0;
    int quantity = staged.item.get_add_info();
    if (item_id != 0) {
        CItem* const prototype = items->find_item(item_id);
        if (!prototype) return false;
        if (!prototype->is_stackable()) quantity = 1;
    }
    if (quantity <= 0) return false;
    staged.quantity = static_cast<uint32_t>(quantity);
    *destination = staged;
    return true;
}

}  // namespace

RaidPhaseRewardPlanRequest::RaidPhaseRewardPlanRequest()
    : raid_config_index(-1), phase_index(-1), completed_clear_count(0),
      phase_death_count(-1), pcroom(false) {}

RaidPhaseRewardPlanEntry::RaidPhaseRewardPlanEntry()
    : kind(RAID_PHASE_REWARD_GOLD), container_item_id(0u), item_id(0u),
      quantity(0u), is_gold(false), rare_flag(0u), item() {}

RaidPhaseRewardPlan::RaidPhaseRewardPlan() : rank(-1), count(0u), entries() {}

bool ResolveRaidPhaseRewardRank(const RaidPhase& phase,
                                int32_t phase_death_count,
                                int32_t* rank) {
    if (!rank || phase_death_count < 0 || phase.rank_conditions.empty()) return false;
    int32_t highest_maximum = -1;
    int32_t highest_rank = -1;
    int32_t matched_rank = -1;
    for (size_t index = 0u; index < phase.rank_conditions.size(); ++index) {
        const RaidRankCondition& condition = phase.rank_conditions[index];
        if (condition.values[0] < 0 || condition.values[1] < condition.values[0] ||
            condition.values[2] < 0) return false;
        for (size_t other = 0u; other < index; ++other) {
            const RaidRankCondition& previous = phase.rank_conditions[other];
            if (condition.values[0] <= previous.values[1] &&
                previous.values[0] <= condition.values[1]) return false;
        }
        if (condition.values[1] > highest_maximum) {
            highest_maximum = condition.values[1];
            highest_rank = condition.values[2];
        }
        if (phase_death_count >= condition.values[0] &&
            phase_death_count <= condition.values[1]) matched_rank = condition.values[2];
    }
    if (matched_rank < 0 && phase_death_count > highest_maximum) matched_rank = highest_rank;
    if (matched_rank < 0) return false;
    *rank = matched_rank;
    return true;
}

bool BuildRaidPhaseRewardPlan(const RaidPhaseRewardPlanRequest& request,
                              RaidPhaseRewardPlan* destination) {
    if (!destination || request.raid_config_index < 0 || request.phase_index < 0 ||
        request.phase_death_count < 0 || request.completed_clear_count < 0) return false;
    try {
        RaidDefinition definition;
        if (!CopyRaidDefinition(request.raid_config_index, &definition) ||
            static_cast<size_t>(request.phase_index) >= definition.script.phases.size())
            return false;
        CDataManager* const data = G_CDataManager();
        CItemList* const items = data ? data->get_item_list() : 0;
        if (!items) return false;
        const RaidPhase& phase = definition.script.phases[request.phase_index];
        RaidPhaseRewardPlan staged;
        if (!ResolveRaidPhaseRewardRank(phase, request.phase_death_count, &staged.rank))
            return false;
        const size_t count = request.pcroom ? 4u : 3u;
        for (size_t index = 0u; index < count; ++index) {
            const RaidRewardEntry* selected = 0;
            if (!ChooseContainer(phase, kRewardCategories[index].tag, staged.rank, &selected) ||
                !ExpandContainer(items, *selected, kRewardCategories[index].kind,
                                 &staged.entries[index])) return false;
            ++staged.count;
        }
        *destination = staged;
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

}  // namespace raid
