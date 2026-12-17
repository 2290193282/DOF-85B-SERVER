#include "old_game/economy/inventory/inventory_catalog_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace inventory_catalog_notification_protocol {
namespace {

enum { kPacketIntegrityReserveBytes = 4 };

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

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

// CLIENT_IDA_EVIDENCE: HandleNotiSetUsableCountInfo @ 0x00B61AB0 reads
// u8 count and count repetitions of i32 item id plus u8 usable count.
bool BuildSetUsableCountInfoNotification(PacketGuard& destination,
                                         const UsableCountRecord* records,
                                         size_t record_count) {
    if (!destination.get() || record_count > kMaximumUsableCountRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SET_USABLE_COUNT_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].item_template_id) != 1 ||
            scratch.put_byte(static_cast<int>(records[index].usable_count)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiCardBookInfo @ 0x009D8B50 reads i32 count
// followed by exactly count i32 card template ids.
bool BuildCardBookInfoNotification(PacketGuard& destination,
                                   const int32_t* card_template_ids,
                                   size_t card_count) {
    const size_t maximum_records =
        MaximumBodySize() >= 4u ? (MaximumBodySize() - 4u) / 4u : 0u;
    if (!destination.get() || card_count > maximum_records ||
        card_count > static_cast<size_t>(INT_MAX) ||
        (card_count != 0u && !card_template_ids)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CARD_BOOK_INFO) != 1 ||
        scratch.put_int(static_cast<int>(card_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < card_count; ++index) {
        if (scratch.put_int(card_template_ids[index]) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace inventory_catalog_notification_protocol
