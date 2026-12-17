#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_MERCENARY_PACKET_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_MERCENARY_PACKET_PROTOCOL_H_

#include <stdint.h>

#include <string>
#include <vector>

class InterfacePacketBuf;
class PacketBuf;

namespace mercenary_packet_protocol {

enum {
    // The target client passes capacity 100 to its length-prefixed byte-string
    // reader.  The reader accepts only lengths strictly below that capacity.
    kMaximumMercenaryNameBytes = 99,
    kMaximumMercenaryCount = 255,
};

struct ReturnRequest {
    uint8_t reason;
    uint32_t charac_no;
};

struct ReturnSuccessBody {
    uint8_t reason;
    uint32_t charac_no;
    int32_t reward_value0;
    int32_t reward_value1;
    uint8_t reward_success;
};

struct MercenaryInfoEntry {
    uint32_t charac_no;
    std::string name_cp936;
    uint8_t state;
    int32_t remaining_seconds;
    uint8_t competition_area;
    uint8_t competition_period;
    uint8_t avatar_bonus_index;
};

struct MercenaryInfoSuccessBody {
    uint8_t manage_level;
    int32_t manage_point;
    std::vector<MercenaryInfoEntry> entries;
};

// CMD441 request body: u8 reason, u32 charac_no.  Failure restores the read
// cursor and does not mutate the destination; success requires the exact tail.
bool ReadReturnRequest(PacketBuf& packet, ReturnRequest* request);

// CMD442 has no packet-specific C2S body.  Validate the semantic C2S header
// length instead of treating physical cipher padding as request data.
bool IsExactEmptyInfoRequest(PacketBuf& packet);

// Append only the packet-specific success body.  Both routines pre-serialize
// and commit once, so validation/write failure leaves the caller's cursor and
// existing bytes unchanged.
bool AppendReturnSuccessBody(InterfacePacketBuf& packet,
                             const ReturnSuccessBody& body);
bool AppendInfoSuccessBody(InterfacePacketBuf& packet,
                           const MercenaryInfoSuccessBody& body);

// Complete CMD441 response frames.  The target common envelope is exactly
// success:u8; failure adds error_code:u8 and has no packet-specific tail.
bool BuildReturnSuccessResponse(InterfacePacketBuf& packet,
                                const ReturnSuccessBody& body);
bool BuildReturnFailureResponse(InterfacePacketBuf& packet,
                                uint8_t error_code);

}  // namespace mercenary_packet_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_MERCENARY_PACKET_PROTOCOL_H_
