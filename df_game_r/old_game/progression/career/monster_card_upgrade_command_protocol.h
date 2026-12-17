#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_MONSTER_CARD_UPGRADE_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_MONSTER_CARD_UPGRADE_COMMAND_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace monster_card_upgrade_protocol {

enum {
    // Native controls 8/108 select target 0 and 9/109 select material 1
    // (0x01B255C0); 0x01B2A320 rejects selector 2.  The request uses a
    // counted list, but this client has one material slot, not four.
    // The comparison with 4 at 0x01B267F0 is the item's upgrade count.
    kMaximumMaterialCount = 1,
    // Retain the existing request object's storage ABI independently from
    // the accepted wire count; an input constraint must not shrink it.
    kMaterialStorageCount = 4,
    kUnavailableError = 19,
};

struct MaterialSlotRequest {
    uint8_t item_space;
    int16_t inventory_slot;
};

struct UpgradeCardRequest {
    uint8_t target_space;
    int16_t target_inventory_slot;
    uint8_t material_count;
    MaterialSlotRequest materials[kMaterialStorageCount];
};

static_assert(sizeof(MaterialSlotRequest) == 4u &&
                  sizeof(UpgradeCardRequest) == 22u,
              "CMD604 private request storage ABI must remain unchanged");

// Publishes only after the complete client-authored body is consumed.  The
// target writer uses item-space zero for both the target and every material;
// other spaces, truncation and trailing bytes are rejected.
bool ReadUpgradeCardRequest(PacketBuf& packet,
                            UpgradeCardRequest* request);

// The target callback recognizes framework error 19 and reads no additional
// failure tail.  No success writer is exposed until the durable item owner,
// probability producer and transaction are authoritative.
bool BuildUpgradeCardUnavailableResponse(PacketBuf& destination);
bool BuildUpgradeCardFailureResponse(PacketBuf& destination,
                                     uint8_t error_code);
bool BuildUpgradeCardResultResponse(PacketBuf& destination,
                                    bool attempt_succeeded,
                                    int32_t card_item_id,
                                    uint8_t resulting_grade);

// Single-material, same-rarity compatibility rule published by Neople.
// Cross-rarity combinations have no authoritative rate and are rejected by
// the business owner. This table is not claimed byte-identical to CN 2015.
int PublishedSingleCardSuccessPercent(int rarity);

}  // namespace monster_card_upgrade_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_MONSTER_CARD_UPGRADE_COMMAND_PROTOCOL_H_
