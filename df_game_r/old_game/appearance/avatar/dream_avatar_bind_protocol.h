#ifndef OLDSRV_DREAM_AVATAR_BIND_PROTOCOL_H_
#define OLDSRV_DREAM_AVATAR_BIND_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class CUser;
class PacketBuf;


namespace dream_avatar_bind_protocol {

enum { kCommand = 926, kMaterialCount = 8, kRequestBytes = 188,
       kSuccessBytes = 60 };

struct Material {
    uint16_t slot;
    uint32_t item_id;
};

struct Request {
    uint16_t recipe_slot;
    uint8_t mode;
    uint32_t result_item;
    uint16_t option;
    uint16_t material_count;
    Material materials[kMaterialCount];
};

struct Success {
    uint16_t result_slot;
    uint32_t result_item;
    uint16_t option;
    uint16_t material_slots[kMaterialCount];
};

// Native sender 0x503220 copies a 188-byte legacy object, including unused
// prefix/padding and 20 material-capacity entries; only the first eight slots
// are meaningful for this fixed-count recipe. Never interpret ignored bytes
// as addresses or additional material commands.
bool DecodeRequestBytes(const uint8_t* bytes, size_t size, Request* output);
bool ReadRequest(PacketBuf& packet, Request* output);
// Native receiver 0x507F30 reads exactly 60 bytes after its success byte.
// 0x507760 removes the eight slots, then constructs/inserts the chosen result.
// The stackable recipe count is synchronized separately through NOTI14.
bool BuildSuccess(PacketBuf& packet, const Success& result);
bool BuildFailure(PacketBuf& packet, uint8_t error);
bool SendSuccess(CUser* user, int result_slot, uint32_t result_item,
                 uint16_t option, const uint16_t* material_slots);
bool SendFailure(CUser* user, uint8_t error);

}  // namespace dream_avatar_bind_protocol

#endif
