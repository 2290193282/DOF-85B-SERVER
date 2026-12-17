#include "old_game/appearance/knight_shield/inter_knight_shield_deck.h"

#include "old_data/db/character/knight_shield/db_knight_shield_deck.h"
#include "old_game/appearance/knight_shield/knight_shield_runtime.h"


Inter_KnightShieldDeck::Inter_KnightShieldDeck() : ISigDispatcher() {}

Inter_KnightShieldDeck::~Inter_KnightShieldDeck() {}

int Inter_KnightShieldDeck::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(
                            sizeof(knight_shield_deck_db::Message))) {
        return 0;
    }
    const knight_shield_deck_db::Message* const response =
        reinterpret_cast<const knight_shield_deck_db::Message*>(payload);
    knight_shield::ApplyDatabaseResult(user, *response);
    // Feature failure is local and fail-closed. A nonzero Inter return would
    // incorrectly promote an optional deck reply into a fatal disconnect.
    return 0;
}
