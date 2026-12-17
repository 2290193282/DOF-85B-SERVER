#ifndef OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_REQUEST_CONTRACTS_H_
#define OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_REQUEST_CONTRACTS_H_

#include <stdint.h>

class PacketBuf;

namespace pvp {
namespace season {

// CMD625 has no packet-specific request fields.
bool ReadPvpDailyWinCountRequest(PacketBuf& packet);

// CMD676 carries one uint16 field.  Its business name is not inferred here.
struct PvpSeasonRewardRequest {
    uint16_t value_00;
};

// Reads exactly the CMD676 packet-specific body.
bool ReadPvpSeasonRewardRequest(PacketBuf& packet,
                                PvpSeasonRewardRequest* request);

}  // namespace season
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_REQUEST_CONTRACTS_H_
