#ifndef OLDSRV_OLD_GAME_PLAYER_SETTING_CHARACTER_OPTION_NOTIFICATION_H_
#define OLDSRV_OLD_GAME_PLAYER_SETTING_CHARACTER_OPTION_NOTIFICATION_H_

class InterfacePacketBuf;
struct CharacterOption;
struct CHotkeyOption;

#include <stdint.h>

namespace character_option {

enum {
    kHotkeyWireSlotCount = 96,
    kHotkeyWireSlotBytes = kHotkeyWireSlotCount * 2,
};

bool IsHotkeyWireSlotPayload(const CHotkeyOption& option,
                             unsigned int payload_length);
bool IsValidHotkeyOptionPayload(const CHotkeyOption& option,
                                unsigned int payload_length);

// Builds the complete registered CHARACTER_OPTION notification.  The target
// packet is published only after a temporary frame has been finalized.
bool BuildCharacterOptionNotification(InterfacePacketBuf& packet,
                                      const CharacterOption& option);

// NOTI447 target body is exactly one u8 visibility flag.
bool BuildCharacterQuestPieceNotification(InterfacePacketBuf& packet,
                                          uint8_t grow_avatar_visible);

// NOTI453 carries the selected keyboard family followed by exactly 96
// little-endian u16 key slots. The internal 0828 text representation is
// projected at this boundary; it is never sent directly.
bool BuildHotkeyOptionNotification(InterfacePacketBuf& packet,
                                   uint8_t key_type,
                                   const CHotkeyOption& option,
                                   unsigned int option_length);

}  // namespace character_option

#endif  // OLDSRV_OLD_GAME_PLAYER_SETTING_CHARACTER_OPTION_NOTIFICATION_H_
