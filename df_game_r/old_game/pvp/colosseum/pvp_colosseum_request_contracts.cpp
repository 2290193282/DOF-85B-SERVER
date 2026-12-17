#include "old_game/pvp/colosseum/pvp_colosseum_request_contracts.h"

#include "infra/network/packet/packet_buf.h"

namespace pvp {
namespace colosseum {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

}  // namespace

// CLIENT_IDA_EVIDENCE: CMD527 registration/handler reads one byte and the
// client writer emits a boolean.  Only the wire domain (0/1) is enforced;
// ticket ownership and the response envelope remain outside this reader.
bool ReadRequestColosseumPurchaseTicket(
    PacketBuf& packet,
    RequestColosseumPurchaseTicketRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned char value_00 = 0u;
    if (packet.get_byte(value_00) != 1) {
        return false;
    }
    if (value_00 > 1u) {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    RequestColosseumPurchaseTicketRequest decoded;
    decoded.value_00 = static_cast<uint8_t>(value_00);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD628 reads one signed int32 and finalizes at the
// packet boundary.  The value is intentionally offset-neutral here.
bool ReadUsePvpDollSkillRequest(PacketBuf& packet,
                                UsePvpDollSkillRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int value_00 = 0;
    if (packet.get_int(value_00) != 1) {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    UsePvpDollSkillRequest decoded;
    decoded.value_00 = static_cast<int32_t>(value_00);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD672 reads a uint16 followed by a uint8 and then
// finalizes; no fourth byte belongs to this request body.
bool ReadDisjointColosseumItemRequest(
    PacketBuf& packet,
    DisjointColosseumItemRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short value_00 = 0u;
    if (packet.get_short(value_00) != 1) {
        return false;
    }

    unsigned char value_02 = 0u;
    if (packet.get_byte(value_02) != 1) {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    DisjointColosseumItemRequest decoded;
    decoded.value_00 = static_cast<uint16_t>(value_00);
    decoded.value_02 = static_cast<uint8_t>(value_02);
    cursor.commit();
    *request = decoded;
    return true;
}

}  // namespace colosseum
}  // namespace pvp
