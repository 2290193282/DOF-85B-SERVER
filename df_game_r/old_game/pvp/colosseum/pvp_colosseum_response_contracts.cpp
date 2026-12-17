#include "old_game/pvp/colosseum/pvp_colosseum_response_contracts.h"

#include <stddef.h>
#include <stdint.h>

#include "infra/network/packet/packet_buf.h"

namespace pvp {
namespace colosseum {
namespace {

bool HasCapacity(PacketBuf& packet, size_t bytes) {
    const int start = packet.get_index();
    if (start < 0 || start > PacketBuf::PACKET_BUFFER_LIMIT) {
        return false;
    }
    return bytes <= static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT - start);
}

bool Rollback(PacketBuf& packet, int start) {
    packet.set_index(start);
    return false;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: CMD527's registered response handler consumes two
// int32 values only after the common result code is zero.  The common result
// or error envelope is intentionally excluded from this body writer.
bool WriteRequestColosseumPurchaseTicketSuccess(
    PacketBuf& packet,
    const RequestColosseumPurchaseTicketResponse& response) {
    const int start = packet.get_index();
    if (!HasCapacity(packet, 8u)) {
        return false;
    }
    if (packet.put_int(static_cast<int>(response.value_00)) != 1) {
        return Rollback(packet, start);
    }
    if (packet.put_int(static_cast<int>(response.value_04)) != 1) {
        return Rollback(packet, start);
    }
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD628's registered response handler consumes two
// int32 values only after the common result code is zero.  Meanings remain
// opaque until a server-side semantic owner is proven.
bool WriteUsePvpDollSkillSuccess(PacketBuf& packet,
                                 const UsePvpDollSkillResponse& response) {
    const int start = packet.get_index();
    if (!HasCapacity(packet, 8u)) {
        return false;
    }
    if (packet.put_int(static_cast<int>(response.value_00)) != 1) {
        return Rollback(packet, start);
    }
    if (packet.put_int(static_cast<int>(response.value_04)) != 1) {
        return Rollback(packet, start);
    }
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD672's registered response handler consumes an u8
// count followed by {u16,u8,i32} records after result == 0.  Count and size
// checks happen before the first write so an invalid vector cannot emit a
// partial body.
bool WriteDisjointColosseumItemSuccess(
    PacketBuf& packet,
    const DisjointColosseumItemResponse& response) {
    const size_t count = response.items.size();
    const size_t record_width = 7u;
    const size_t max_size = static_cast<size_t>(-1);
    if (count > UINT8_MAX || count > (max_size - 1u) / record_width) {
        return false;
    }

    const size_t body_size = 1u + count * record_width;
    const int start = packet.get_index();
    if (!HasCapacity(packet, body_size)) {
        return false;
    }

    if (packet.put_byte(static_cast<int>(count)) != 1) {
        return Rollback(packet, start);
    }
    for (std::vector<DisjointColosseumItemResponseEntry>::const_iterator it =
             response.items.begin();
         it != response.items.end();
         ++it) {
        if (packet.put_short(static_cast<int>(it->value_00)) != 1 ||
            packet.put_byte(static_cast<int>(it->value_02)) != 1 ||
            packet.put_int(static_cast<int>(it->value_03)) != 1) {
            return Rollback(packet, start);
        }
    }
    return true;
}

}  // namespace colosseum
}  // namespace pvp
