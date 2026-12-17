#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_CONTRACT_OF_CUBE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_CONTRACT_OF_CUBE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace contract_of_cube_protocol {

// NOTI706: u8 selected; u8 cube_type.
bool BuildContractOfCubeInfoNotification(PacketGuard& destination,
                                         uint8_t selected,
                                         uint8_t cube_type);

}  // namespace contract_of_cube_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_CONTRACT_OF_CUBE_NOTIFICATION_PROTOCOL_H_
