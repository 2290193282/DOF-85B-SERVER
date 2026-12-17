#ifndef OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_OCCUPY_DUNGEON_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_OCCUPY_DUNGEON_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace occupy_dungeon_protocol {

struct Info { uint8_t bytes[20]; };
struct InfoAndMyRecord { uint8_t bytes[28]; };

bool BuildInfoNotification(PacketGuard& destination, const Info& info);
bool BuildInfoAndMyRecordNotification(PacketGuard& destination,
                                      const InfoAndMyRecord& info);
bool BuildCompleteInfoNotification(PacketGuard& destination,
                                   uint8_t completion_state);

}  // namespace occupy_dungeon_protocol
#endif
