#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_LEVEL_UP_SYNC_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_LEVEL_UP_SYNC_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace character_level_up_sync_protocol {

// CMD484 has no packet-specific request fields.  The reader is intentionally
// strict so a stale or later-version body cannot silently enter the 0828 owner.
bool ReadTutorialLevelUpRequest(PacketBuf& source);

// The target client consumes no body for either empty notification.  These
// builders remain separate because their gameplay owners and lifecycle differ.
bool BuildMaxLevelLetheRewardNotification(PacketGuard& destination);
bool BuildManageLevelUpNotification(PacketGuard& destination);

// NOTI559 consumes current progress first and the positive completion
// threshold second.  No producer is wired until an authoritative owner exists.
bool BuildCollectSkillCountInfoNotification(
    PacketGuard& destination,
    uint32_t current_skill_count,
    uint32_t required_skill_count);

// No job/class field occurs in these four packet bodies.  The production tree
// uses the direct Knight=12 / JobCount=13 baseline; do not add 11/12 fallback,
// protocol-version branching, or downgrade behavior here.

}  // namespace character_level_up_sync_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_LEVEL_UP_SYNC_PROTOCOL_H_
