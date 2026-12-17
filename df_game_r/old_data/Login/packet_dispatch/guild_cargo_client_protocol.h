#ifndef OLDSRV_OLD_DATA_LOGIN_PACKET_DISPATCH_GUILD_CARGO_CLIENT_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_PACKET_DISPATCH_GUILD_CARGO_CLIENT_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace guild_cargo_client_protocol {

struct PushItemRequest {
    uint8_t item_space;
    uint16_t inventory_slot;
    int32_t item_id;
    int32_t add_info;
    uint16_t item_count;
};

struct PopItemRequest {
    uint16_t cargo_slot;
    int32_t item_id;
    int32_t add_info;
    uint8_t item_count;
};

// The target writer for CMD249 remains a source-close gate.  This record is
// the retained 0828 owner contract and is kept isolated so the unresolved
// target attribution cannot silently authorize another layout.
struct MoveItemRequest {
    uint16_t from_slot;
    int32_t from_item_key;
    uint16_t to_slot;
    int32_t to_item_key;
};

// Each reader consumes an exact body.  Failure restores the PacketBuf cursor
// and leaves the destination object unchanged.
bool ReadEmptyRequest(PacketBuf& packet);
bool ReadPushItemRequest(PacketBuf& packet, PushItemRequest* request);
bool ReadPopItemRequest(PacketBuf& packet, PopItemRequest* request);
bool ReadMoveItemRequest(PacketBuf& packet, MoveItemRequest* request);

}  // namespace guild_cargo_client_protocol

#endif  // OLDSRV_OLD_DATA_LOGIN_PACKET_DISPATCH_GUILD_CARGO_CLIENT_PROTOCOL_H_
