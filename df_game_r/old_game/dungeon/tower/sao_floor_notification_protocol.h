#ifndef OLDSRV_OLD_GAME_DUNGEON_TOWER_SAO_FLOOR_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_TOWER_SAO_FLOOR_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace sao_floor_notification_protocol {

// Exact NOTI833 transport.  The available server tree has no authoritative
// SAO-floor progression owner, so this codec intentionally has no caller.
bool BuildSaoCurrentFloorNotification(PacketGuard& destination,
                                      int32_t current_floor_value,
                                      int32_t floor_limit_value);

}  // namespace sao_floor_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_TOWER_SAO_FLOOR_NOTIFICATION_PROTOCOL_H_
