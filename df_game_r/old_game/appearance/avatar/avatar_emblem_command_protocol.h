#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_COMMAND_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace avatar_emblem_command_protocol {

enum { kMaximumUseEmblemCount = 5 };

struct UseEmblemMaterialRequest {
    uint16_t material_slot;
    uint32_t emblem_item_id;
    uint8_t target_socket;
};

struct UseEmblemRequest {
    uint16_t avatar_slot;
    uint32_t avatar_item_id;
    uint8_t material_count;
    UseEmblemMaterialRequest materials[kMaximumUseEmblemCount];
};

struct DisjointAvatarRequest {
    uint16_t avatar_slot;
    uint32_t avatar_item_id;
};

struct AddAvatarSocketRequest {
    uint16_t avatar_slot;
    uint32_t avatar_item_id;
    uint16_t material_slot;
};

// Readers publish their projection only after every field and the exact tail
// have been consumed.  Truncated and overlong payloads are both rejected.
bool ReadUseEmblemRequest(PacketBuf& packet, UseEmblemRequest& request);
bool ReadDisjointAvatarRequest(PacketBuf& packet,
                               DisjointAvatarRequest& request);
bool ReadAddAvatarSocketRequest(PacketBuf& packet,
                                AddAvatarSocketRequest& request);

struct UseEmblemMaterialResult {
    uint16_t material_slot;
    uint32_t remaining_count;
};

struct DisjointAvatarItemResult {
    uint16_t inventory_slot;
    uint32_t item_id;
    uint32_t count;
};

// Whole success frames are built in scratch storage and copied into the
// destination only after finalization.  A writer failure leaves destination
// unchanged, so dispatchers can prepare the exact S2C frame before commit.
bool BuildUseEmblemSuccess(PacketBuf& destination,
                           const UseEmblemMaterialResult* materials,
                           size_t material_count);
bool BuildDisjointAvatarSuccess(PacketBuf& destination,
                                uint16_t avatar_slot,
                                const DisjointAvatarItemResult* items,
                                size_t item_count);
bool BuildAddAvatarSocketSuccess(PacketBuf& destination,
                                 uint16_t avatar_slot,
                                 uint16_t material_slot);

}  // namespace avatar_emblem_command_protocol

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_COMMAND_PROTOCOL_H_
