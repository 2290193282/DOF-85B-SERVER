#ifndef OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_INTER_KNIGHT_SHIELD_DECK_H_
#define OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_INTER_KNIGHT_SHIELD_DECK_H_

#include "old_data/db/legacy_dispatch/sig_dispatcher.h"


class Inter_KnightShieldDeck : public ISigDispatcher {
public:
    Inter_KnightShieldDeck();
    virtual ~Inter_KnightShieldDeck();

    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(Inter_KnightShieldDeck) == 0x04u,
              "Knight shield Inter dispatcher must remain base-only");
#endif

#endif  // OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_INTER_KNIGHT_SHIELD_DECK_H_
