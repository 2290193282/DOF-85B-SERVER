#ifndef OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_RANKERS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_RANKERS_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace tournament_rankers_notification_protocol {

enum { kTournamentRankerCount = 3 };

struct TournamentRankerRecord {
    uint8_t rank_state;
    const char* character_name_cp936;
    size_t character_name_length;
};

// NOTI690: exactly three records; each {u8 rank_state; LP CP936 name}.
bool BuildTournamentRankersNotification(
    PacketGuard& destination,
    const TournamentRankerRecord records[kTournamentRankerCount]);

}  // namespace tournament_rankers_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_RANKERS_NOTIFICATION_PROTOCOL_H_
