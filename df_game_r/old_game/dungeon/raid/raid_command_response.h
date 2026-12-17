#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_COMMAND_RESPONSE_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_COMMAND_RESPONSE_H_

#include "infra/network/packet/PacketEnum.h"
#include "old_game/dungeon/raid/raid_manager.h"

class InterfacePacketBuf;

namespace raid {

// Builds the common command-response envelope plus only the packet-specific
// fields proven by the target handlers for CMD665-CMD670.
bool BuildRaidCommandResponse(InterfacePacketBuf& packet,
                              ENUM_CMDPACKET command,
                              const RaidCommandResult& result);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_COMMAND_RESPONSE_H_
