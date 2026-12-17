#ifndef OLDSRV_OLD_GAME_DUNGEON_PROGRESS_TERA_PIECE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_PROGRESS_TERA_PIECE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace tera_piece_notification_protocol {

enum { kTeraPieceRankEntryCount = 3 };

// The client consumes this packet as three columns and transposes them into
// three records.  Column semantics remain neutral until a producer is proven.
struct TeraPieceRankInfo {
    int32_t column_0[kTeraPieceRankEntryCount];
    int32_t column_1[kTeraPieceRankEntryCount];
    int32_t column_2[kTeraPieceRankEntryCount];
};

bool BuildTeraPieceRankInfoNotification(PacketGuard& destination,
                                        const TeraPieceRankInfo& info);
bool BuildTeraPieceClearInfoNotification(PacketGuard& destination,
                                         int32_t clear_value);

}  // namespace tera_piece_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_PROGRESS_TERA_PIECE_NOTIFICATION_PROTOCOL_H_
