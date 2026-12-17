#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INDEX_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INDEX_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace progression {

struct SkillIndexEntry {
    uint8_t skill_index;
    uint8_t enabled;
};

struct SkillIndexGroup {
    uint8_t group_index;
    const SkillIndexEntry* entries;
    size_t entry_count;
};

// NOTI851: u8 group_count; group_count * {
//   u8 group_index; u16 entry_count; entry_count * {u8 skill_index; u8 enabled}
// }.
bool BuildSkillIndexNotification(PacketGuard& destination,
                                 const SkillIndexGroup* groups,
                                 size_t group_count);

}  // namespace progression

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_SKILL_INDEX_NOTIFICATION_PROTOCOL_H_
