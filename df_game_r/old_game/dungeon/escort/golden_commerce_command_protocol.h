#ifndef OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_COMMAND_PROTOCOL_H_

class PacketBuf;

namespace golden_commerce {

// Reads the registered target ENUM_CMDPACKET_GOLDEN_COMMERCE_START request.
// The target request has no packet-specific body, so success requires exactly
// the packet terminator and failure leaves the input cursor unchanged.
bool ReadGoldenCommerceStartRequest(PacketBuf& packet);

}  // namespace golden_commerce

#endif  // OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_COMMAND_PROTOCOL_H_
