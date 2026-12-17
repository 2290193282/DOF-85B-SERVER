#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_LEGACY_IDENTITY_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_LEGACY_IDENTITY_H_

#include <stddef.h>
#include <stdint.h>

#include "old_game/social/guild/guild_member_packet_runtime.h"

class CUser;

// The deployed 2013 df_guild_r still emits the old 0x3f-byte member record
// (ST_Guild_Mem_Info, no member_charac_no).  DNF12 clients require the
// identity field, so the game server upgrades legacy rosters in place:
// the requesting character resolves without a DB round-trip and the rest of
// the names are looked up in charac_info through a dedicated game-thread
// connection.
namespace guild_legacy_identity {

// Validates that payload+payload_size is exactly the legacy layout
// (prefix_size + member_count * sizeof(ST_Guild_Mem_Info)) and converts it.
// On success returns the number of records written to *records (records
// whose name could not be resolved are dropped); storage is process-lifetime
// and reused by every call.  Returns -1 when the payload is not the legacy
// layout at all, so callers keep rejecting genuinely malformed frames.
int ResolveLegacyRecords(const char* payload,
                         int payload_size,
                         size_t prefix_size,
                         uint8_t member_count,
                         const CUser* requester,
                         const GuildMemberRecordWithIdentity*& records);

}  // namespace guild_legacy_identity

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_LEGACY_IDENTITY_H_
