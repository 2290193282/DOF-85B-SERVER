#ifndef OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_RESPONSE_CONTRACTS_H_
#define OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_RESPONSE_CONTRACTS_H_

#include <stdint.h>

class PacketBuf;

namespace pvp {
namespace season {

// The common CMD result/error envelope is owned by CUser.  This is the
// packet-specific success value observed for CMD625.
struct PvpDailyWinCountResponse {
    int32_t value_00;
};

// Writes exactly the CMD625 success body (one little-endian int32 value).
bool WritePvpDailyWinCountSuccess(PacketBuf& packet,
                                  const PvpDailyWinCountResponse& response);

}  // namespace season
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_RESPONSE_CONTRACTS_H_
