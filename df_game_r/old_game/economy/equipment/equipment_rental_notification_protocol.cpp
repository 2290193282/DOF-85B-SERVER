#include "old_game/economy/equipment/equipment_rental_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace equipment_rental_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_EQUIPMENT_RENTAL_LIST == 793,
              "equipment rental notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiEquipmentRentalList @ 0x00946330
// consumes i32 rental context, i32 record count, then count records of
// {i32 item id, u32 rental value}.  No trailing packet field is read.
bool BuildRentalListNotification(
    PacketGuard& destination,
    int32_t rental_context,
    const RentalRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > static_cast<size_t>(INT_MAX) ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EQUIPMENT_RENTAL_LIST) != 1 ||
        scratch.put_int(rental_context) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }

    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].item_id) != 1 ||
            scratch.put_int(
                static_cast<int>(records[index].rental_value)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace equipment_rental_protocol
