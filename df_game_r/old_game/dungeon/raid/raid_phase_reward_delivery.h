#ifndef OLDSRV_RAID_PHASE_REWARD_DELIVERY_H_
#define OLDSRV_RAID_PHASE_REWARD_DELIVERY_H_

#include <stddef.h>
#include <stdint.h>
#include "old_game/economy/inventory/inventory.h"

class CUser;

namespace raid_phase_reward_delivery {
enum {
    kTaiwanInnerCode = 38,
    kMaximumEntries = 4,
    kMaximumServerGroups = 18,
    kOperationDeliver = 1,
    kOperationRecover = 2,
    kResultSuccess = 0,
    kResultAlreadyDelivered = 1,
    kResultInvalidIdentity = 2,
    kResultPlanConflict = 3,
    kResultDatabase = 255
};

#pragma pack(push, 1)
struct Entry {
    Inven_Item item;
    uint32_t gold;
    uint8_t kind;
    uint8_t rare;
    uint8_t card_index;
    uint8_t reserved;
};

// Zero the complete message before assigning fields. Each canonical item is
// copied by value; no gameplay pointer or temporary buffer crosses DB queues.
// item_id == 0 is a gold-only attachment and requires a zeroed item record.
struct Message {
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t grant_token[4];
    int32_t server_group;
    int32_t reply_user_idx;
    uint8_t operation;
    uint8_t phase;
    uint8_t result;
    uint8_t entry_count;
    uint8_t delivered_mask;
    uint8_t reserved[3];
    Entry entries[kMaximumEntries];
};
#pragma pack(pop)

static_assert(sizeof(Inven_Item) == 61u && sizeof(Entry) == 69u,
              "Raid reward entries require the canonical pointer-free item ABI");
static_assert(offsetof(Message, entries) == 40u && sizeof(Message) == 316u,
              "Raid reward queue message layout drift");
static_assert(sizeof(Message) + 8u <= 2048u,
              "Raid reward frame must fit the legacy Stream block");
}  // namespace raid_phase_reward_delivery

namespace raid {
bool QueuePhaseRewardDelivery(
    int user_idx, const raid_phase_reward_delivery::Message& request);
// Call after stable character login. Recovery only reads persisted plans;
// it never regenerates item attributes or random rewards.
bool RecoverPhaseRewardsForCharacter(CUser* user);
void OnPhaseRewardDelivery(
    CUser* user, const raid_phase_reward_delivery::Message& result);
// The DB Inter owner invokes this callback with user == 0. It must match the
// full durable plan and stable identity before optionally resolving a live
// recipient; an offline member's acknowledgement still completes the grant.
}  // namespace raid

#endif
