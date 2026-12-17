#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_COMBO_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_COMBO_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace skill_command_combo_protocol {

enum {
    kMaximumSkillCommandRequests = 49,
    kMaximumSkillCommandLength = 5,
};

struct ChangeAnotherSkillTreeRequest {
    uint8_t skill_tree_index;
};

struct SkillCommandRequestEntry {
    uint16_t skill_index;
    uint8_t command_length;
    uint8_t command[kMaximumSkillCommandLength];
};

struct SkillCommandCustomizingRequest {
    uint8_t request_count;
    SkillCommandRequestEntry requests[kMaximumSkillCommandRequests];
};

struct RefundSkillRequest {
    uint32_t refund_item_id;
    uint8_t skill_tree_index;
    uint8_t skill_index;
    uint8_t refund_count;
};

struct ComboSkillQuickSlotResetRequest {
    uint8_t skill_tree_index;
};

struct RefundSkillResponse {
    bool success;
    uint8_t error_code;
    uint8_t special_skill;
    uint8_t skill_tree_index;
    uint16_t remaining_points;
    uint8_t skill_slot;
    uint8_t skill_index;
    uint8_t skill_level;
    uint32_t refund_item_id;
    uint8_t refund_count;
};

typedef int (*AppendComboSkillTrees)(PacketGuard& packet,
                                    const void* context);

// Each reader is failure-atomic: malformed/truncated/trailing input restores
// the PacketBuf cursor and leaves the destination message unchanged.
bool ReadChangeAnotherSkillTreeRequest(
    PacketBuf& packet,
    ChangeAnotherSkillTreeRequest* request);
bool ReadSkillCommandCustomizingRequest(PacketBuf& packet,
                                        SkillCommandCustomizingRequest* request);
bool ReadEmptySkillCommandRequest(PacketBuf& packet);
bool ReadRefundSkillRequest(PacketBuf& packet, RefundSkillRequest* request);
bool ReadComboSkillQuickSlotResetRequest(
    PacketBuf& packet,
    ComboSkillQuickSlotResetRequest* request);

// CMD260: u8 success followed by u8 authoritative skill-tree index on
// success, or u8 error_code on failure.
bool BuildChangeAnotherSkillTreeResponse(PacketGuard& destination,
                                         bool success,
                                         uint8_t error_code,
                                         uint8_t skill_tree_index);

// CMD331/CMD332/CMD511 common response.  Success ends after u8 1; failure
// ends after u8 0 + u8 error_code, matching the target common envelope.
bool BuildCommonSkillCommandResponse(PacketGuard& destination,
                                     int command,
                                     bool success,
                                     uint8_t error_code);

// CMD427 success: u8 success followed by the eight fields consumed by the
// target handler.  Failure uses the same common u8 error envelope.
bool BuildRefundSkillResponse(PacketGuard& destination,
                              const RefundSkillResponse& result);

// NOTI426 has an exact empty packet-specific body.
bool BuildSkillInitNotification(PacketGuard& destination);

// NOTI446:
//   u8 replace_existing_state, u8 tree_count(2),
//   repeat tree_count { u8 tree_kind, u8 skill_count,
//     repeat skill_count { u16 skill_id, u8 command_count,
//       repeat command_count { u16 command_code } } }.
bool BuildComboSkillInfoNotification(PacketGuard& destination,
                                     bool replace_existing_state,
                                     AppendComboSkillTrees append_trees,
                                     const void* context);

}  // namespace skill_command_combo_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_COMMAND_COMBO_PROTOCOL_H_
