#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_CN_RENTAL_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_CN_RENTAL_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

// CN12 native clients already provide this UI and these packet consumers.
// This module only transports validated state; it does not charge or grant.
namespace cn_rental_protocol {

enum { kRequestBytes = 24, kMaximumRentalRows = 10, kStarActionType = 103 };

struct RentRequest {
    int32_t item_id;
    uint32_t group_key;
};

struct ChargeRequest {
    int32_t mode;
    int32_t count;
};

struct RentalRecord {
    int32_t item_id;
    uint32_t expires_at;
};

// Exact business bodies. The first 16 native bytes are opaque, not reserved
// zeroes. On failure both the read cursor and caller's output are unchanged.
bool ReadRentRequest(PacketBuf& packet, RentRequest* request);
bool ReadChargeRequest(PacketBuf& packet, ChargeRequest* request);

// 805/806 failure is only [0,error]. Success is [1] plus the native fixed
// eight/sixteen-byte tail; the first dword of each tail is unused and zeroed.
bool BuildRentReply(PacketGuard& destination, bool success, uint8_t error,
                    int32_t business_result = 0);
bool BuildChargeReply(PacketGuard& destination, bool success, uint8_t error,
                      int32_t mode, int32_t result, int32_t balance);

// CMD516 has its own slot/space/action tail even on failure. Reuse the same
// codec as ordinary stackable actions rather than the 805/806 failure shape.
bool BuildStarUseReply(PacketGuard& destination, bool success, uint8_t error,
                      int16_t slot, uint8_t item_space);

// Complete current-character rental list plus account lucky-star balance.
// No hardcoded account balance cap: that policy comes from the current PVF.
bool BuildSnapshot(PacketGuard& destination, int32_t balance,
                   const RentalRecord* records, size_t count);

}  // namespace cn_rental_protocol

#endif
