#include "old_game/appearance/avatar/dream_avatar_bind_protocol.h"

#include <cstring>

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"


namespace dream_avatar_bind_protocol {
namespace {


uint16_t Read16(const uint8_t* bytes) {
    return static_cast<uint16_t>(bytes[0]) |
        static_cast<uint16_t>(static_cast<uint16_t>(bytes[1]) << 8);
}


uint32_t Read32(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
        (static_cast<uint32_t>(bytes[1]) << 8) |
        (static_cast<uint32_t>(bytes[2]) << 16) |
        (static_cast<uint32_t>(bytes[3]) << 24);
}


void Write16(uint8_t* bytes, uint16_t value) {
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8);
}


void Write32(uint8_t* bytes, uint32_t value) {
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8);
    bytes[2] = static_cast<uint8_t>(value >> 16);
    bytes[3] = static_cast<uint8_t>(value >> 24);
}


bool ValidSlots(const uint16_t* slots) {
    if (!slots) return false;
    for (int index = 0; index < kMaterialCount; ++index) {
        if (slots[index] > 0x7fffu) return false;
        for (int other = 0; other < index; ++other)
            if (slots[index] == slots[other]) return false;
    }
    return true;
}


bool Finalized(PacketBuf& packet) {
    return packet.finalize(true) && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


}  // namespace


bool DecodeRequestBytes(const uint8_t* bytes, size_t size, Request* output) {
    if (!bytes || size != kRequestBytes || !output) return false;
    Request decoded = {};
    decoded.recipe_slot = Read16(bytes + 14);
    decoded.mode = bytes[16];
    decoded.result_item = Read32(bytes + 20);
    decoded.option = Read16(bytes + 24);
    decoded.material_count = Read16(bytes + 26);
    if (decoded.recipe_slot > 0x7fffu || decoded.mode != 0u ||
        !decoded.result_item || decoded.result_item > 0x7fffffffu ||
        decoded.option > 255u || decoded.material_count != kMaterialCount)
        return false;
    uint16_t slots[kMaterialCount];
    for (int index = 0; index < kMaterialCount; ++index) {
        const uint8_t* const material = bytes + 28 + 8 * index;
        decoded.materials[index].slot = Read16(material);
        decoded.materials[index].item_id = Read32(material + 4);
        slots[index] = decoded.materials[index].slot;
        if (!decoded.materials[index].item_id ||
            decoded.materials[index].item_id > 0x7fffffffu) return false;
    }
    if (!ValidSlots(slots)) return false;
    *output = decoded;
    return true;
}


bool ReadRequest(PacketBuf& packet, Request* output) {
    uint8_t bytes[kRequestBytes];
    Request decoded = {};
    if (!output || packet.get_binary(reinterpret_cast<char*>(bytes),
            sizeof(bytes)) != 1 || !packet.is_business_read_complete() ||
        !DecodeRequestBytes(bytes, sizeof(bytes), &decoded)) return false;
    *output = decoded;
    return true;
}


bool BuildSuccess(PacketBuf& packet, const Success& result) {
    if (result.result_slot > 0x7fffu || !result.result_item ||
        result.result_item > 0x7fffffffu || result.option > 255u ||
        !ValidSlots(result.material_slots)) return false;
    uint8_t bytes[kSuccessBytes] = {};
    Write32(bytes + 8, result.result_slot);
    Write32(bytes + 12, result.result_item);
    Write16(bytes + 16, result.option);
    Write16(bytes + 18, 1u);
    for (int index = 0; index < kMaterialCount; ++index)
        Write16(bytes + 20 + 2 * index, result.material_slots[index]);
    return packet.clear() != 0 && packet.put_header(1, kCommand) == 1 &&
        packet.put_byte(1) == 1 &&
        packet.put_binary(reinterpret_cast<const char*>(bytes),
            sizeof(bytes)) == 1 && Finalized(packet);
}


bool BuildFailure(PacketBuf& packet, uint8_t error) {
    return error && packet.clear() != 0 &&
        packet.put_header(1, kCommand) == 1 && packet.put_byte(0) == 1 &&
        packet.put_byte(error) == 1 && Finalized(packet);
}


bool SendSuccess(CUser* user, int result_slot, uint32_t result_item,
                 uint16_t option, const uint16_t* material_slots) {
    if (!user || result_slot < 0 || result_slot > 0x7fff ||
        !material_slots) return false;
    Success result = {};
    result.result_slot = static_cast<uint16_t>(result_slot);
    result.result_item = result_item;
    result.option = option;
    std::memcpy(result.material_slots, material_slots,
                sizeof(result.material_slots));
    PacketGuard packet;
    return packet.get() && BuildSuccess(*packet.get(), result) &&
        user->Send(packet) == 1;
}


bool SendFailure(CUser* user, uint8_t error) {
    PacketGuard packet;
    return user && packet.get() && BuildFailure(*packet.get(), error) &&
        user->Send(packet) == 1;
}


}  // namespace dream_avatar_bind_protocol
