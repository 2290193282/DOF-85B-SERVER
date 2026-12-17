#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_TIME_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_TIME_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace session_time {

// Builds ENUM_NOTIPACKET_TIME_SYNC exactly as consumed by the registered
// DNF12 CN client handler:
//   u16 first_time_value; u16 second_time_value
// Failure leaves destination unchanged.
bool BuildTimeSyncNotification(PacketGuard& destination,
                               uint16_t first_time_value,
                               uint16_t second_time_value);

// Builds ENUM_NOTIPACKET_PC_ROOM_PLAY_TIME.  The registered DNF12 CN client
// handler consumes no payload bytes; this notification therefore has an empty
// body.  Failure leaves destination unchanged.
bool BuildPcRoomPlayTimeNotification(PacketGuard& destination);

}  // namespace session_time

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_TIME_NOTIFICATION_PROTOCOL_H_
