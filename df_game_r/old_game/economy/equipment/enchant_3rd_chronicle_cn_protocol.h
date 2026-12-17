#ifndef OLDSRV_ENCHANT_3RD_CHRONICLE_CN_PROTOCOL_H_
#define OLDSRV_ENCHANT_3RD_CHRONICLE_CN_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

namespace enchant_3rd_chronicle_cn {

enum RequestReadResult {
    REQUEST_READ_OK = 0,
    REQUEST_READ_MATERIAL_SLOT,
    REQUEST_READ_MATERIAL_ITEM_ID,
    REQUEST_READ_TARGET_SPACE,
    REQUEST_READ_TARGET_SLOT,
    REQUEST_READ_TARGET_ITEM_ID,
    REQUEST_READ_ENCHANT_TYPE,
    REQUEST_READ_TAIL
};

struct Request {
    Request()
        : material_slot(0),
          material_item_id(0),
          target_space(0),
          target_slot(0),
          target_item_id(0),
          enchant_type(0) {}

    uint16_t material_slot;
    uint32_t material_item_id;
    uint8_t target_space;
    uint16_t target_slot;
    uint32_t target_item_id;
    uint8_t enchant_type;
};

// Current ABACA CMD370 request:
//   u16 material slot, u32 material id, u8 target space,
//   u16 target slot, u32 target id, u8 enchant type.
// The target-space byte is not present in the historical MSG_ENCHANT ABI, so
// decode into this independent record before projecting a supported request.
template <typename Reader>
RequestReadResult ReadRequest(Reader& reader, Request* output) {
    if (!output) return REQUEST_READ_MATERIAL_SLOT;

    Request decoded;
    if (reader.get_short(decoded.material_slot) != 1)
        return REQUEST_READ_MATERIAL_SLOT;
    if (reader.get_int(decoded.material_item_id) != 1)
        return REQUEST_READ_MATERIAL_ITEM_ID;
    if (reader.get_byte(decoded.target_space) != 1)
        return REQUEST_READ_TARGET_SPACE;
    if (reader.get_short(decoded.target_slot) != 1)
        return REQUEST_READ_TARGET_SLOT;
    if (reader.get_int(decoded.target_item_id) != 1)
        return REQUEST_READ_TARGET_ITEM_ID;
    if (reader.get_byte(decoded.enchant_type) != 1)
        return REQUEST_READ_ENCHANT_TYPE;
    if (!reader.is_business_read_complete()) return REQUEST_READ_TAIL;

    *output = decoded;
    return REQUEST_READ_OK;
}

inline bool IsSupportedTargetSpace(const Request& request) {
    // The restored transaction owner only addresses the main equipment bag.
    // Space 3 is a real current-client value, but its storage/mutation owner is
    // not restored; it must fail before material or target mutation.
    return request.target_space == 0u;
}

inline bool IsRewardTripleExtentValid(int reward_count,
                                      size_t flattened_value_count) {
    return reward_count >= 0 && reward_count <= 255 &&
           flattened_value_count == static_cast<size_t>(reward_count) * 3u;
}

template <typename Writer>
bool PutResultPrefix(Writer& writer,
                     uint16_t material_slot,
                     uint16_t remaining_material,
                     bool enchanted,
                     uint8_t target_space) {
    bool ok = true;
    if (writer.put_byte(1) != 1) ok = false;
    if (writer.put_short(material_slot) != 1) ok = false;
    if (writer.put_short(remaining_material) != 1) ok = false;
    if (writer.put_byte(enchanted ? 1 : 0) != 1) ok = false;
    if (writer.put_byte(target_space) != 1) ok = false;
    return ok;
}

template <typename Writer>
bool PutRewardHeader(Writer& writer,
                     uint16_t target_slot,
                     uint8_t reward_count) {
    bool ok = true;
    if (writer.put_short(target_slot) != 1) ok = false;
    if (writer.put_byte(reward_count) != 1) ok = false;
    return ok;
}

template <typename Writer>
bool PutRewardRow(Writer& writer,
                  uint16_t slot,
                  uint32_t item_id,
                  uint32_t count) {
    bool ok = true;
    if (writer.put_short(slot) != 1) ok = false;
    if (writer.put_item_idx(static_cast<unsigned long>(item_id)) != 1) ok = false;
    if (writer.put_int(count) != 1) ok = false;
    return ok;
}

}  // namespace enchant_3rd_chronicle_cn

#endif  // OLDSRV_ENCHANT_3RD_CHRONICLE_CN_PROTOCOL_H_
