#include "old_game/economy/equipment/equipment_growth_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace equipment_growth_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_MAX_EQUIP_LEVEL == 439,
              "max-equipment-level notification id changed");
static_assert(ENUM_NOTIPACKET_GROWTH_ITEM_RENEW_DATA == 479,
              "growth-item renew notification id changed");
static_assert(ENUM_NOTIPACKET_GROWTH_ITEM_CHANGE_DATA == 480,
              "growth-item change notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE - 4);
}

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       size_t expected_body_size) {
    if (!destination.get() || !candidate.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        expected_body_size > MaximumBodySize() ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE +
                static_cast<int>(expected_body_size) ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination.get_index() == candidate.get_index();
}

std::unique_ptr<PacketBuf> AllocateCandidate() {
    return std::unique_ptr<PacketBuf>(new (std::nothrow) PacketBuf);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_HandleMaxEquipLevelNotification
// @0x00B4BCE0 reads exactly u16 max_equip_level at 0x00B4BD04.  The handler
// is registered once for NOTI439 at 0x00B64EBB.
bool BuildMaxEquipLevelNotification(PacketGuard& destination,
                                    uint16_t max_equip_level) {
    std::unique_ptr<PacketBuf> candidate_storage = AllocateCandidate();
    if (!candidate_storage.get()) return false;

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_MAX_EQUIP_LEVEL) != 1 ||
        candidate.put_short(static_cast<int>(max_equip_level)) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kMaxEquipLevelBodySize);
}

// CLIENT_IDA_EVIDENCE: Client_HandleGrowthItemRenewDataNotification
// @0x00B64110 reads u8,u16,u16,u16,u8 in this exact order and performs no
// later Packet_Read operation.  It is registered once at 0x00B65037.
bool BuildGrowthItemRenewDataNotification(
    PacketGuard& destination,
    const GrowthItemRenewData& notification) {
    std::unique_ptr<PacketBuf> candidate_storage = AllocateCandidate();
    if (!candidate_storage.get()) return false;

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_GROWTH_ITEM_RENEW_DATA) != 1 ||
        candidate.put_byte(static_cast<int>(notification.item_space)) != 1 ||
        candidate.put_short(static_cast<int>(notification.slot)) != 1 ||
        candidate.put_short(
            static_cast<int>(notification.awarded_delta)) != 1 ||
        candidate.put_short(
            static_cast<int>(notification.absolute_progress)) != 1 ||
        candidate.put_byte(
            static_cast<int>(notification.fatigue_state)) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kGrowthItemRenewBodySize);
}

// CLIENT_IDA_EVIDENCE: Client_HandleGrowthItemChangeDataNotification
// @0x00B4DD40 reads u8 mode,u8 count, then repeats the exact 10-byte record.
// It is registered once at 0x00B6504A.  The current official-restored owner
// sends mode=1,count=1, while this codec preserves the handler's counted form.
bool BuildGrowthItemChangeDataNotification(
    PacketGuard& destination,
    uint8_t mode,
    const GrowthItemChangeData* records,
    size_t record_count) {
    if (record_count > 255u ||
        (record_count != 0u && records == 0)) {
        return false;
    }
    const size_t body_size =
        static_cast<size_t>(kGrowthItemChangeEnvelopeBodySize) +
        record_count *
            static_cast<size_t>(kGrowthItemChangeRecordBodySize);
    if (body_size > MaximumBodySize()) return false;

    std::unique_ptr<PacketBuf> candidate_storage = AllocateCandidate();
    if (!candidate_storage.get()) return false;
    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_GROWTH_ITEM_CHANGE_DATA) != 1 ||
        candidate.put_byte(static_cast<int>(mode)) != 1 ||
        candidate.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }

    for (size_t index = 0u; index < record_count; ++index) {
        const GrowthItemChangeData& record = records[index];
        if (candidate.put_byte(static_cast<int>(record.item_space)) != 1 ||
            candidate.put_short(static_cast<int>(record.slot)) != 1 ||
            candidate.put_int(
                static_cast<int>(record.replacement_item_id)) != 1 ||
            candidate.put_short(
                static_cast<int>(record.absolute_progress)) != 1 ||
            candidate.put_byte(
                static_cast<int>(record.fatigue_state)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, candidate, body_size);
}

}  // namespace equipment_growth_notification_protocol
