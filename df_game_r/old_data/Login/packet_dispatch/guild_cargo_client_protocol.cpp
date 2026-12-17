#include "old_data/Login/packet_dispatch/guild_cargo_client_protocol.h"

#include "infra/network/packet/packet_buf.h"

namespace guild_cargo_client_protocol {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
};

}  // namespace

bool ReadEmptyRequest(PacketBuf& packet) {
    PacketCursorRollback cursor(packet);
    if (!packet.is_business_read_complete()) {
        return false;
    }
    cursor.Commit();
    return true;
}

bool ReadPushItemRequest(PacketBuf& packet, PushItemRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    PushItemRequest decoded = {};
    if (packet.get_byte(decoded.item_space) != 1 ||
        packet.get_short(decoded.inventory_slot) != 1 ||
        packet.get_int(decoded.item_id) != 1 ||
        packet.get_int(decoded.add_info) != 1 ||
        packet.get_short(decoded.item_count) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    *request = decoded;
    cursor.Commit();
    return true;
}

bool ReadPopItemRequest(PacketBuf& packet, PopItemRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    PopItemRequest decoded = {};
    if (packet.get_short(decoded.cargo_slot) != 1 ||
        packet.get_int(decoded.item_id) != 1 ||
        packet.get_int(decoded.add_info) != 1 ||
        packet.get_byte(decoded.item_count) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    *request = decoded;
    cursor.Commit();
    return true;
}

bool ReadMoveItemRequest(PacketBuf& packet, MoveItemRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    MoveItemRequest decoded = {};
    if (packet.get_short(decoded.from_slot) != 1 ||
        packet.get_int(decoded.from_item_key) != 1 ||
        packet.get_short(decoded.to_slot) != 1 ||
        packet.get_int(decoded.to_item_key) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    *request = decoded;
    cursor.Commit();
    return true;
}

}  // namespace guild_cargo_client_protocol
