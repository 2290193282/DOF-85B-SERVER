#ifndef OLDSRV_OLD_GAME_ECONOMY_ACCOUNT_CARGO_ACCOUNT_CARGO_REQUEST_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_ACCOUNT_CARGO_ACCOUNT_CARGO_REQUEST_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace account_cargo_protocol {

// CMD305 and CMD306 have no packet-specific request body.  The readers accept
// only the exact end of the command frame.
bool ReadCreateAccountCargoRequest(PacketBuf& packet);
bool ReadUpgradeAccountCargoRequest(PacketBuf& packet);

// CMD307 and CMD308 each carry exactly one signed little-endian i32.  A
// failed read restores the packet cursor and leaves the caller's output
// unchanged.
bool ReadDepositMoneyRequest(PacketBuf& packet, int32_t* money);
bool ReadWithdrawMoneyRequest(PacketBuf& packet, int32_t* money);

}  // namespace account_cargo_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_ACCOUNT_CARGO_ACCOUNT_CARGO_REQUEST_PROTOCOL_H_
