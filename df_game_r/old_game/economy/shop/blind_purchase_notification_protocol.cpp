#include "old_game/economy/shop/blind_purchase_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace blind_purchase_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kBlindPurchaseFixedBodyBytes = 24,
};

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

// CLIENT_IDA_EVIDENCE: HandleNotiBlindPurchase @ 0x004E4B80 reads a fixed
// 24-byte prefix whose u32 at +20 is record_count, then exactly count fixed
// 16-byte records.  The private panel consumes each record as two i64 values.
bool BuildBlindPurchaseNotification(
    PacketGuard& destination,
    const BlindPurchaseNotification& notification) {
    const size_t maximum_body_size = MaximumBodySize();
    if (!destination.get() ||
        (notification.record_count != 0u && !notification.records) ||
        maximum_body_size < kBlindPurchaseFixedBodyBytes ||
        notification.record_count >
            (maximum_body_size - kBlindPurchaseFixedBodyBytes) /
                kBlindPurchaseRecordBytes) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BLIND_PURCHASE) != 1 ||
        scratch.put_binary(
            reinterpret_cast<const char*>(
                notification.encoded_header_prefix),
            kBlindPurchaseHeaderPrefixBytes) != 1 ||
        scratch.put_int(static_cast<int>(notification.record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < notification.record_count; ++index) {
        if (scratch.put_binary(
                reinterpret_cast<const char*>(
                    notification.records[index].encoded),
                kBlindPurchaseRecordBytes) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace blind_purchase_protocol
