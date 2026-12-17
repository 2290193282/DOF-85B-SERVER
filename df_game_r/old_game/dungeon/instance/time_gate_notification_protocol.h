#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_TIME_GATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_TIME_GATE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace time_gate_notification_protocol {

bool BuildTimeGateInfoNotification(PacketGuard& destination,
                                   uint8_t time_gate_level);

}  // namespace time_gate_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_TIME_GATE_NOTIFICATION_PROTOCOL_H_
