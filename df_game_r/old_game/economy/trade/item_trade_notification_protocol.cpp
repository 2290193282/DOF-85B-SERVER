#include "old_game/economy/trade/item_trade_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace item_trade_notification {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
};

static_assert(ENUM_NOTIPACKET_ITEM_LIST == 13,
              "item-list notification id changed");
static_assert(ENUM_NOTIPACKET_UPDATE_ITEM_LIST == 14,
              "update-item-list notification id changed");
static_assert(ENUM_NOTIPACKET_CHANGE_ITEMTRADE_ITEM == 15,
              "change-item-trade notification id changed");
static_assert(ENUM_NOTIPACKET_CANCEL_ITEMTRADE == 16,
              "cancel-item-trade notification id changed");
static_assert(ENUM_NOTIPACKET_STATE_ITEMTRADE == 17,
              "item-trade-state notification id changed");
static_assert(ENUM_NOTIPACKET_FINISH_ITEMTRADE == 18,
              "finish-item-trade notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t amount, size_t* body_size) {
    if (!body_size || *body_size > MaximumBodySize() ||
        amount > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += amount;
    return true;
}

size_t RawRandomOptionWireSize(
    const RawRandomOptionWire& options,
    ItemNotificationRawOptionProfile profile) {
    const size_t count = options.option_count;
    size_t size = kUInt8WireBytes + count * 3u;
    if (count == 0u) {
        return size;
    }
    size += 1u;  // initial seed
    if (profile == ITEM_NOTIFICATION_RAW_OPTION_COMPACT) {
        return size;
    }
    size += 1u;  // changed-slot selector/0xFF
    if (options.changed_slot != 0xffu) {
        size += 4u;  // changed seed + changed option triple
    }
    return size;
}

bool TailBodySize(const ItemNotificationTail& tail, size_t* body_size) {
    if (!body_size ||
        tail.random_option_count > kMaximumRandomOptionValues ||
        tail.raw_random_option.option_count > 3u) {
        return false;
    }
    const size_t fixed_size =
        kInt32WireBytes + kUInt8WireBytes + kUInt16WireBytes +
        kUInt8WireBytes + kUInt8WireBytes + kUInt8WireBytes +
        kUInt16WireBytes + kUInt8WireBytes + kUInt8WireBytes +
        RawRandomOptionWireSize(
            tail.raw_random_option, ITEM_NOTIFICATION_RAW_OPTION_FULL);
    return AddBodyBytes(
        fixed_size + static_cast<size_t>(tail.random_option_count) *
                         kInt32WireBytes,
        body_size);
}

bool BeginNotification(PacketBuf& candidate,
                       int packet_id,
                       size_t body_size) {
    return body_size <= MaximumBodySize() && candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    // Production PacketBuf::copy transfers frame bytes/cursors/finalized state
    // but deliberately does not reset last_error_.  Clear first so a reusable
    // destination with a stale prior write error can accept a valid candidate.
    destination.clear();
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool PutRawRandomOption(PacketBuf& packet,
                        const RawRandomOptionWire& options,
                        ItemNotificationRawOptionProfile profile) {
    if (options.option_count > 3u ||
        packet.put_byte(options.option_count) != 1) {
        return false;
    }
    for (uint8_t index = 0u; index < options.option_count; ++index) {
        if (packet.put_byte(options.option_index[index]) != 1 ||
            packet.put_byte(options.first_value[index]) != 1 ||
            packet.put_byte(options.second_value[index]) != 1) {
            return false;
        }
    }
    if (options.option_count == 0u) return true;
    if (packet.put_byte(options.initial_seed) != 1) return false;
    if (profile == ITEM_NOTIFICATION_RAW_OPTION_COMPACT) return true;
    if (packet.put_byte(options.changed_slot) != 1) return false;
    return options.changed_slot == 0xffu ||
           (packet.put_byte(options.changed_seed) == 1 &&
            packet.put_byte(options.changed_option_index) == 1 &&
            packet.put_byte(options.changed_first_value) == 1 &&
            packet.put_byte(options.changed_second_value) == 1);
}

bool PutItemNotificationTail(PacketBuf& packet,
                             const ItemNotificationTail& tail,
                             ItemNotificationRawOptionProfile profile) {
    if (tail.random_option_count > kMaximumRandomOptionValues ||
        packet.put_int(static_cast<int>(tail.chronicle_random_value)) != 1 ||
        packet.put_byte(static_cast<int>(tail.random_option_count)) != 1) {
        return false;
    }
    for (size_t index = 0u;
         index < static_cast<size_t>(tail.random_option_count);
         ++index) {
        if (packet.put_int(
                static_cast<int>(tail.random_option_values[index])) != 1) {
            return false;
        }
    }
    if (packet.put_short(static_cast<int>(tail.equipment_effect_id)) != 1) {
        return false;
    }
    if (!PutRawRandomOption(packet, tail.raw_random_option, profile)) {
        return false;
    }
    return packet.put_byte(static_cast<int>(tail.upgrade_separate)) == 1 &&
           packet.put_byte(static_cast<int>(tail.trade_restriction)) == 1 &&
           packet.put_byte(static_cast<int>(tail.reserved0)) == 1 &&
           packet.put_short(static_cast<int>(tail.growth_progress)) == 1 &&
           packet.put_byte(static_cast<int>(tail.growth_fatigue)) == 1 &&
           packet.put_byte(static_cast<int>(tail.reserved4)) == 1;
}

}  // namespace

bool AppendRawRandomOption(PacketBuf& packet,
                           const RawRandomOptionWire& raw,
                           ItemNotificationRawOptionProfile profile) {
    return PutRawRandomOption(packet, raw, profile) &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool AppendItemNotificationTail(PacketBuf& packet,
                                const ItemNotificationTail& tail) {
    return AppendItemNotificationTail(
        packet, tail, ITEM_NOTIFICATION_RAW_OPTION_FULL);
}

bool AppendItemNotificationTail(PacketBuf& packet,
                                const ItemNotificationTail& tail,
                                ItemNotificationRawOptionProfile profile) {
    return PutItemNotificationTail(packet, tail, profile) &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool AppendEmptyItemNotificationRecord(PacketBuf& packet,
                                       uint16_t item_slot,
                                       int32_t item_id,
                                       int32_t item_value,
                                       const ItemNotificationTail& tail) {
    return AppendEmptyItemNotificationRecord(
        packet,
        item_slot,
        item_id,
        item_value,
        tail,
        ITEM_NOTIFICATION_RAW_OPTION_FULL);
}

bool AppendEmptyItemNotificationRecord(PacketBuf& packet,
                                       uint16_t item_slot,
                                       int32_t item_id,
                                       int32_t item_value,
                                       const ItemNotificationTail& tail,
                                       ItemNotificationRawOptionProfile profile) {
    // Full NOTI13/14 record with zero item details and an empty Third-
    // Chronicle list.  Keeping this formal avoids the legacy writers'
    // missing amplify-lock byte and shifted tail.
    return packet.put_short(static_cast<int>(item_slot)) == 1 &&
           packet.put_int(static_cast<int>(item_id)) == 1 &&
           packet.put_int(static_cast<int>(item_value)) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_short(0) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_int(0) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_short(0) == 1 &&
           packet.put_byte(0) == 1 &&
           AppendItemNotificationTail(packet, tail, profile);
}

bool CommitItemNotificationRecord(PacketBuf& destination,
                                  PacketBuf& record) {
    const int record_size =
        record.get_index() - PacketBuf::PACKET_INDEX_BEGIN;
    if (record_size <= 0 ||
        record.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    return destination.put_binary(
               record.get_buf_ptr(PacketBuf::PACKET_INDEX_BEGIN),
               record_size) == 1 &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitFinalizedItemNotification(PacketBuf& destination,
                                     const PacketBuf& candidate) {
    return candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           CommitCandidate(destination, candidate);
}

// CLIENT_IDA_EVIDENCE: HandleChangeItemTradeItemNotification @ 0x00B5CE00.
bool BuildChangeItemTradeItemNotification(
    PacketBuf& destination,
    const ChangeItemTradeItemRecord& record) {
    size_t body_size =
        kUInt16WireBytes + kInt32WireBytes + kInt32WireBytes +
        kUInt8WireBytes + kUInt16WireBytes + kInt32WireBytes +
        kUInt8WireBytes + kUInt8WireBytes + kUInt16WireBytes;
    if (record.has_creature_period &&
        !AddBodyBytes(kInt32WireBytes, &body_size)) {
        return false;
    }
    if (!TailBodySize(record.tail, &body_size)) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_CHANGE_ITEMTRADE_ITEM,
                          body_size) &&
        candidate->put_short(static_cast<int>(record.trade_slot)) == 1 &&
        candidate->put_int(static_cast<int>(record.item_id)) == 1 &&
        candidate->put_int(static_cast<int>(record.item_value)) == 1 &&
        candidate->put_byte(static_cast<int>(record.item_attr)) == 1 &&
        candidate->put_short(static_cast<int>(record.avatar_select)) == 1 &&
        candidate->put_int(static_cast<int>(record.extend_info)) == 1 &&
        candidate->put_byte(static_cast<int>(record.amplify_type)) == 1 &&
        candidate->put_byte(static_cast<int>(record.amplify_lock)) == 1 &&
        candidate->put_short(static_cast<int>(record.amplify_value)) == 1;
    if (built && record.has_creature_period) {
        built = candidate->put_int(
                    static_cast<int>(record.creature_period)) == 1;
    }
    if (built) {
        built = PutItemNotificationTail(
                    *candidate,
                    record.tail,
                    ITEM_NOTIFICATION_RAW_OPTION_FULL) &&
                FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: HandleCancelItemTradeNotification @ 0x00B487F0.
bool PrepareCancelItemTradeNotification(PacketBuf& candidate,
                                        const CancelItemTradeEntry* entries,
                                        size_t entry_count) {
    if ((entry_count != 0u && !entries) || entry_count > 65535u) {
        return false;
    }
    size_t body_size = kUInt16WireBytes;
    if (!AddBodyBytes(entry_count *
                          (kUInt16WireBytes + kUInt8WireBytes +
                           kUInt16WireBytes),
                      &body_size)) {
        return false;
    }

    bool built = BeginNotification(candidate,
                                   ENUM_NOTIPACKET_CANCEL_ITEMTRADE,
                                   body_size) &&
                 candidate.put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate.put_short(
                    static_cast<int>(entries[index].trade_slot)) == 1 &&
                candidate.put_byte(static_cast<int>(
                    entries[index].destination_item_space)) == 1 &&
                candidate.put_short(static_cast<int>(
                    entries[index].destination_slot)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(candidate, body_size);
    }
    return built;
}

bool BuildCancelItemTradeNotification(PacketBuf& destination,
                                      const CancelItemTradeEntry* entries,
                                      size_t entry_count) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool committed =
        PrepareCancelItemTradeNotification(*candidate, entries, entry_count) &&
        CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: HandleItemTradeStateNotification @ 0x00B48AF0.
bool BuildItemTradeStateNotification(PacketBuf& destination,
                                     uint16_t participant_unique_id,
                                     uint8_t trade_state) {
    const size_t body_size = kUInt16WireBytes + kUInt8WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_STATE_ITEMTRADE,
                          body_size) &&
        candidate->put_short(static_cast<int>(participant_unique_id)) == 1 &&
        candidate->put_byte(static_cast<int>(trade_state)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: HandleFinishItemTradeNotification @ 0x00B515A0.
bool PrepareFinishItemTradeNotification(PacketBuf& candidate,
                                        const FinishItemTradeEntry* entries,
                                        size_t entry_count) {
    if ((entry_count != 0u && !entries) || entry_count > 65535u) {
        return false;
    }
    size_t body_size = kUInt16WireBytes;
    if (!AddBodyBytes(entry_count *
                          (kUInt16WireBytes + kUInt16WireBytes),
                      &body_size)) {
        return false;
    }

    bool built = BeginNotification(candidate,
                                   ENUM_NOTIPACKET_FINISH_ITEMTRADE,
                                   body_size) &&
                 candidate.put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate.put_short(static_cast<int>(
                    entries[index].source_trade_slot)) == 1 &&
                candidate.put_short(static_cast<int>(
                    entries[index].destination_inventory_slot)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(candidate, body_size);
    }
    return built;
}

bool BuildFinishItemTradeNotification(PacketBuf& destination,
                                      const FinishItemTradeEntry* entries,
                                      size_t entry_count) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool committed =
        PrepareFinishItemTradeNotification(*candidate, entries, entry_count) &&
        CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

}  // namespace item_trade_notification
