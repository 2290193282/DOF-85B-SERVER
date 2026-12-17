#include "old_game/gm/item/gm_item_simulation_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace gm_item_simulation_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kHeaderWireBytes = 12,
    kRecordWireBytes = 12,
};

static_assert(ENUM_NOTIPACKET_GM_ITEM_SIMULATION == 873,
              "GM_ITEM_SIMULATION notification id changed");

size_t MaximumRecordCount() {
    const size_t body_capacity = static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
    return body_capacity >= kHeaderWireBytes
               ? (body_capacity - kHeaderWireBytes) / kRecordWireBytes
               : 0u;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiGmItemSimulation @ 0x00B67920 reads three
// i32 header values, treats header[2] as an unsigned loop count, and consumes
// exactly count records of three i32 values.  Exact body: 12 + 12*count.
bool BuildGmItemSimulationNotification(
    PacketGuard& destination,
    int32_t header_value,
    uint32_t percentage_denominator,
    const GmItemSimulationRecord* records,
    size_t record_count) {
    if (!destination.get() || percentage_denominator == 0u ||
        record_count > MaximumRecordCount() ||
        record_count > static_cast<size_t>(INT_MAX) ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built =
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GM_ITEM_SIMULATION) == 1 &&
        scratch.put_int(static_cast<int>(header_value)) == 1 &&
        scratch.put_int(static_cast<int>(percentage_denominator)) == 1 &&
        scratch.put_int(static_cast<int>(record_count)) == 1;
    for (size_t index = 0u; built && index < record_count; ++index) {
        built = scratch.put_int(
                    static_cast<int>(records[index].record_key)) == 1 &&
                scratch.put_int(
                    static_cast<int>(records[index].sample_count)) == 1 &&
                scratch.put_int(
                    static_cast<int>(records[index].hit_count)) == 1;
    }
    if (!built || scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace gm_item_simulation_notification_protocol
