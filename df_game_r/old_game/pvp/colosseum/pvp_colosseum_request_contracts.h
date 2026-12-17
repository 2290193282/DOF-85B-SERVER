#ifndef OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_REQUEST_CONTRACTS_H_
#define OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_REQUEST_CONTRACTS_H_

#include <stdint.h>

class PacketBuf;

namespace pvp {
namespace colosseum {

// CMD527 carries one wire boolean.  The field stays offset-neutral until the
// target client's business consumer is recovered.
struct RequestColosseumPurchaseTicketRequest {
    uint8_t value_00;
};

// Reads exactly the CMD527 packet-specific body.
bool ReadRequestColosseumPurchaseTicket(
    PacketBuf& packet,
    RequestColosseumPurchaseTicketRequest* request);

// CMD628 carries one signed int32 field whose business meaning is not yet
// proven by the server-side owner.
struct UsePvpDollSkillRequest {
    int32_t value_00;
};

// Reads exactly the CMD628 packet-specific body.
bool ReadUsePvpDollSkillRequest(PacketBuf& packet,
                                UsePvpDollSkillRequest* request);

// CMD672 is a fixed three-byte body: uint16 followed by uint8.
struct DisjointColosseumItemRequest {
    uint16_t value_00;
    uint8_t value_02;
};

// Reads exactly the CMD672 packet-specific body.
bool ReadDisjointColosseumItemRequest(
    PacketBuf& packet,
    DisjointColosseumItemRequest* request);

}  // namespace colosseum
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_REQUEST_CONTRACTS_H_
