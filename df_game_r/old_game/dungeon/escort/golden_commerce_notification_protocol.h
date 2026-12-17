#ifndef OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_NOTIFICATION_PROTOCOL_H_

class PacketGuard;

namespace golden_commerce {

// Builds the registered target ENUM_NOTIPACKET_GOLDEN_COMMERCE_START frame.
// The target client consumes no packet-specific body bytes. Failure leaves
// destination unchanged.
bool BuildGoldenCommerceStartNotification(PacketGuard& destination);

}  // namespace golden_commerce

#endif  // OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_NOTIFICATION_PROTOCOL_H_
