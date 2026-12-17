#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INFO_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INFO_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace skill_info_notification {

struct SkillEntry {
    uint8_t slot_index;
    uint8_t skill_id;
    uint8_t skill_level;
    const uint8_t* command_keys;
    size_t command_key_count;
};

struct SkillTreeBlock {
    uint16_t remaining_sp;
    const SkillEntry* skills;
    size_t skill_count;
};

// Builds the complete ENUM_NOTIPACKET_SKILLINFO body:
//   repeat exactly twice {
//     u16 remaining_sp;
//     u8 skill_count;
//     repeat skill_count {
//       u8 slot_index;
//       u8 skill_id;
//       u8 skill_level;
//       u8 command_key_count;
//       repeat command_key_count { u8 command_key; }
//     }
//   }
//   u16 remaining_sfp_tree0;
//   u16 remaining_sfp_tree1;
//
// Invalid views, unrepresentable counts and write/finalize failures leave the
// destination packet unchanged.
bool BuildSkillInfoNotification(PacketBuf& destination,
                                const SkillTreeBlock& tree0,
                                const SkillTreeBlock& tree1,
                                uint16_t remaining_sfp_tree0,
                                uint16_t remaining_sfp_tree1);

}  // namespace skill_info_notification

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INFO_NOTIFICATION_PROTOCOL_H_
