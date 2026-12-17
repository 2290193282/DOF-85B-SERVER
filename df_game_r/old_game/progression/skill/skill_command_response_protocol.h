#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_RESPONSE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_RESPONSE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace skill_command_response {

struct BuySkillResult {
    uint8_t result_slot;
    uint8_t skill_id;
    uint8_t skill_level;
    bool has_command;
    const uint8_t* command_keys;
    size_t command_key_count;
};

// CMD28 success body:
//   u8 success(1), u8 current_skill_tree, u8 source_slot,
//   u8 destination_slot.
bool BuildChangeSkillSlotSuccess(PacketBuf& destination,
                                 uint8_t current_skill_tree,
                                 uint8_t source_slot,
                                 uint8_t destination_slot);

// CMD29 success body:
//   u8 success(1), u8 current_skill_tree, u16 remaining_sp,
//   u16 remaining_sfp, u8 result_count,
//   repeat result_count {
//     u8 result_slot, u8 skill_id, u8 skill_level, u8 has_command,
//     if has_command { u8 command_count; repeat command_count { u8 key; } }
//   }.
bool BuildBuySkillSuccess(PacketBuf& destination,
                          uint8_t current_skill_tree,
                          uint16_t remaining_sp,
                          uint16_t remaining_sfp,
                          const BuySkillResult* results,
                          size_t result_count);

// CMD30 success body:
//   u8 success(1), u16 item_slot, u8 status_kind, u32 applied_value,
//   u16 level_delta, u16 gained_skill_point.
bool BuildIncreaseStatusSuccess(PacketBuf& destination,
                                uint16_t item_slot,
                                uint8_t status_kind,
                                uint32_t applied_value,
                                uint16_t level_delta,
                                uint16_t gained_skill_point);

// CMD28-CMD30 failures all end after u8 success(0), u8 error_code.
// Unsupported command ids and write/finalize failures leave destination
// unchanged.
bool BuildSkillCommandFailure(PacketBuf& destination,
                              int command,
                              uint8_t error_code);

}  // namespace skill_command_response

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_RESPONSE_PROTOCOL_H_
