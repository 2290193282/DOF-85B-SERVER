#ifndef OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_RUNTIME_H_
#define OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_RUNTIME_H_

#include "old_data/db/character/knight_shield/db_knight_shield_deck.h"
#include "old_game/appearance/knight_shield/knight_shield_deck.h"


class CUser;

namespace knight_shield {

enum {
    // The target common command layer consumes one non-zero error byte.  No
    // target evidence assigns feature-specific localized meanings, so every
    // fail-closed rejection uses this single generic value.
    kDeckChangeRejected = 1,
};

// Called after the official inventory/ETC character-load barrier has installed
// the selected character and set its login tick. Non-Knight users are a no-op.
bool RequestDeckLoad(CUser* user);

// Validates the configured Knight job, grow type and frozen PVF/prototype
// catalog before queueing an atomic CAS write. Repeated slots are preserved;
// no unproven current-inventory rule is applied. The committed owner and
// CMD658 success are published only from ApplyDatabaseResult.
bool RequestDeckChange(CUser* user, const Deck& candidate);

// Called before ResetCurCharac clears the selected identity. Pending and
// cached state are removed only when user index, character and login tick all
// match, so a stale teardown cannot erase a newer reused session.
void EndDeckSession(CUser* user);

void ApplyDatabaseResult(
    CUser* user,
    const knight_shield_deck_db::Message& response);

bool SendDeckNotification(CUser* user, const Deck& deck);

}  // namespace knight_shield

#endif  // OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_RUNTIME_H_
