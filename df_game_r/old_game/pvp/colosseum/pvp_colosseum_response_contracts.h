#ifndef OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_RESPONSE_CONTRACTS_H_
#define OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_RESPONSE_CONTRACTS_H_

#include <stdint.h>

#include <vector>

class PacketBuf;

namespace pvp {
namespace colosseum {

// The common CMD result/error envelope is owned by CUser.  These values are
// only the packet-specific success body observed after result == 0.
struct RequestColosseumPurchaseTicketResponse {
    int32_t value_00;
    int32_t value_04;
};

// Writes exactly the CMD527 success body (two little-endian int32 values).
bool WriteRequestColosseumPurchaseTicketSuccess(
    PacketBuf& packet,
    const RequestColosseumPurchaseTicketResponse& response);

// CMD628 has the same observed two-int32 success body, but remains a separate
// contract because its command owner and request are distinct.
struct UsePvpDollSkillResponse {
    int32_t value_00;
    int32_t value_04;
};

// Writes exactly the CMD628 success body.
bool WriteUsePvpDollSkillSuccess(PacketBuf& packet,
                                 const UsePvpDollSkillResponse& response);

struct DisjointColosseumItemResponseEntry {
    uint16_t value_00;
    uint8_t value_02;
    int32_t value_03;
};

struct DisjointColosseumItemResponse {
    std::vector<DisjointColosseumItemResponseEntry> items;
};

// Writes exactly the CMD672 success body:
// u8 count; repeat count {u16, u8, i32}.
bool WriteDisjointColosseumItemSuccess(
    PacketBuf& packet,
    const DisjointColosseumItemResponse& response);

}  // namespace colosseum
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_RESPONSE_CONTRACTS_H_
