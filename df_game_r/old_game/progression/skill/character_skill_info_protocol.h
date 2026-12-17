#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_CHARACTER_SKILL_INFO_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_CHARACTER_SKILL_INFO_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace character_skill_info_protocol {

enum {
    kCharacterSlotCount = 36,
    kMaximumMasteredSkillEntries = 204,
};

struct RequestCharacSkillInfoRequest {
    uint8_t character_slot;
};

struct MasteredSkillEntry {
    uint8_t skill_slot_index;
    uint8_t skill_id;
    uint8_t skill_level;
};

struct RequestCharacSkillInfoResponse {
    bool success;
    uint8_t error_code;
    uint8_t character_slot;
    uint8_t character_job;
    uint8_t character_growth_type;
    uint8_t mastered_skill_count;
    MasteredSkillEntry mastered_skills[kMaximumMasteredSkillEntries];
};

// CMD485 request body: character_slot:u8 in [0, 35].  Malformed, truncated,
// out-of-range, or trailing input restores the PacketBuf cursor and leaves the
// request unchanged.
bool ReadRequestCharacSkillInfoRequest(
    PacketBuf& packet,
    RequestCharacSkillInfoRequest* request);

// CMD485 response:
//   failure: success:u8(0), error_code:u8
//   success: success:u8(1), character_slot:u8, character_job:u8,
//            character_growth_type:u8, mastered_skill_count:u8,
//            repeated count { skill_slot_index:u8, skill_id:u8,
//                             skill_level:u8 }
// The destination is replaced only after the complete scratch packet has
// finalized successfully.
bool BuildRequestCharacSkillInfoResponse(
    PacketGuard& destination,
    const RequestCharacSkillInfoResponse& response);

}  // namespace character_skill_info_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_CHARACTER_SKILL_INFO_PROTOCOL_H_
