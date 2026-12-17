#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_ONLINE_PRELIMINARY_TEAM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_ONLINE_PRELIMINARY_TEAM_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace online_preliminary {

bool BuildTeamNotification(PacketGuard& destination,
                           uint16_t user_unique_id,
                           int32_t team_id,
                           const char* team_name,
                           size_t team_name_length);

}  // namespace online_preliminary

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_ONLINE_PRELIMINARY_TEAM_NOTIFICATION_PROTOCOL_H_
