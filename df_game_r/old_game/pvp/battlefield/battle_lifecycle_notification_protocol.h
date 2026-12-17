#ifndef OLDSRV_OLD_GAME_PVP_BATTLEFIELD_BATTLE_LIFECYCLE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_BATTLEFIELD_BATTLE_LIFECYCLE_NOTIFICATION_PROTOCOL_H_

class PacketBuf;

namespace battle_lifecycle_notification_protocol {

// NOTI132 has no packet-specific body bytes in the target client.
bool AppendEndAssaultNotificationBody(PacketBuf& packet);
bool BuildEndAssaultNotification(PacketBuf& packet);

// NOTI159 has no packet-specific body bytes in the target client.
bool AppendPowerWarStartNotificationBody(PacketBuf& packet);
bool BuildPowerWarStartNotification(PacketBuf& packet);

}  // namespace battle_lifecycle_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_BATTLEFIELD_BATTLE_LIFECYCLE_NOTIFICATION_PROTOCOL_H_
