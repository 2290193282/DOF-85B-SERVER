#ifndef OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_PROTOCOL_H_

#include "old_game/appearance/knight_shield/knight_shield_deck.h"

#include <stdint.h>


class PacketBuf;

namespace knight_shield {

enum DeckChangeReadResult {
    DECK_CHANGE_READ_SUCCESS = 0,
    DECK_CHANGE_READ_MISSING_SLOT = 1,
    DECK_CHANGE_READ_TRAILING_DATA = 2,
};

// CLIENT_EA: KnightShieldWindow_SubmitShieldLayoutChange @0x009A97F0.
// Its CMD658 branch begins at 0x009A98ED and writes exactly five little-
// endian i32 item IDs before committing at 0x009A991B.  Failed reads restore
// the cursor and leave `deck` unchanged.
DeckChangeReadResult ReadDeckChangeRequest(PacketBuf& packet, Deck& deck);

// CLIENT_EA: Client_HandleChangeDeckInfoCommandResponse @0x00B00430.
// Success is common u8=1, reserved u8=0, then five i32 IDs. Failure is common
// u8=0 plus one error byte and carries no deck-specific tail.
bool BuildDeckChangeSuccess(PacketBuf& destination, const Deck& deck);
bool BuildDeckChangeFailure(PacketBuf& destination, uint8_t error_code);

// CLIENT_EA: Client_HandleSendDeckInfoNotification @0x00B67860.
// NOTI579 carries exactly the five i32 item IDs, without count or prefix.
bool BuildDeckInfoNotification(PacketBuf& destination, const Deck& deck);

}  // namespace knight_shield

#endif  // OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_PROTOCOL_H_
