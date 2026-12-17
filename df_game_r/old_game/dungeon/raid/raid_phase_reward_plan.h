#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_REWARD_PLAN_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_REWARD_PLAN_H_

#include <stddef.h>
#include <stdint.h>

#include "old_game/economy/inventory/inventory.h"

namespace raid {

struct RaidPhase;

// Local plan categories only. These values are not packet list types or
// positions of cards in NOTI599; that mapping belongs to the result owner.
enum RaidPhaseRewardKind {
    RAID_PHASE_REWARD_GOLD = 0,
    RAID_PHASE_REWARD_PARTY_CARD = 1,
    RAID_PHASE_REWARD_PCROOM_CARD = 2,
    RAID_PHASE_REWARD_SQUAD_ITEM = 3,
};

struct RaidPhaseRewardPlanRequest {
    RaidPhaseRewardPlanRequest();
    int32_t raid_config_index;
    int32_t phase_index;
    // Informational: eligibility (at least one participating clear) remains
    // the caller's responsibility. Never use this number as the phase rank.
    int32_t completed_clear_count;
    // Required authoritative phase-wide death count. Default -1 rejects an
    // uninitialized request instead of silently treating it as zero deaths.
    int32_t phase_death_count;
    bool pcroom;
};

struct RaidPhaseRewardPlanEntry {
    RaidPhaseRewardPlanEntry();
    RaidPhaseRewardKind kind;
    uint32_t container_item_id;
    uint32_t item_id;
    uint32_t quantity;
    bool is_gold;
    // Preserve STATE REWARD's final value; do not infer it from item rarity.
    uint32_t rare_flag;
    // Already expanded by the authoritative lottery. Preserve equipment
    // attributes when granting; never create/re-roll this item a second time.
    // Equipment add_info encodes item data and is not its quantity.
    Inven_Item item;
};

struct RaidPhaseRewardPlan {
    enum { kMaximumRewards = 4 };
    RaidPhaseRewardPlan();
    int32_t rank;
    size_t count;
    RaidPhaseRewardPlanEntry entries[kMaximumRewards];
};

// Reads the imported DEAD COUNT intervals. Deaths beyond the last interval
// retain that interval's rank, matching the inspected reference rank owner.
// Malformed/overlapping intervals or gaps fail without changing output.
bool ResolveRaidPhaseRewardRank(const RaidPhase& phase,
                                int32_t phase_death_count,
                                int32_t* rank);

// Copies the authoritative catalog definition, chooses one container for each
// of gold/party_card/squad_item and optional pcroom_card, then expands each
// exactly once through CItemList::get_lotto_item. Exact-rank rows override -1
// defaults; all weights and item IDs come from the imported PVF.
// No inventory grant, DB, mail, packet, eligibility or phase-state mutation.
// On failure the destination stays unchanged; consumed random draws are not
// rolled back. The caller must cache a successful plan before any grant.
bool BuildRaidPhaseRewardPlan(const RaidPhaseRewardPlanRequest& request,
                              RaidPhaseRewardPlan* destination);

}  // namespace raid

#endif
