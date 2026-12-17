#include "old_game/economy/inventory/inventory_status_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace inventory_status_notification {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
};

static_assert(ENUM_NOTIPACKET_USE_SHARED_EFFECT_ITEM == 219,
              "shared-effect notification id changed");
static_assert(ENUM_NOTIPACKET_ITEM_LOCK_LIST == 251,
              "item-lock-list notification id changed");
static_assert(ENUM_NOTIPACKET_ITEM_UNLOCK == 252,
              "item-unlock notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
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

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool AddBodyBytes(size_t amount, size_t* body_size) {
    if (!body_size || amount > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += amount;
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered handler 0x00B4FDC0 reads u16 user id,
// i32 item id and u8 effect variant in that order.
bool BuildUseSharedEffectItemNotification(PacketBuf& packet,
                                          uint16_t user_unique_id,
                                          int32_t item_id,
                                          uint8_t effect_variant) {
    const size_t body_size =
        kUInt16WireBytes + kInt32WireBytes + kUInt8WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_USE_SHARED_EFFECT_ITEM,
                          body_size) &&
        candidate->put_short(static_cast<int>(user_unique_id)) == 1 &&
        candidate->put_int(static_cast<int>(item_id)) == 1 &&
        candidate->put_byte(static_cast<int>(effect_variant)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B45300 reads u16 count, then
// {u8 item space,u16 slot,u8 lock state,[i32 remaining seconds if state==2]}.
bool BuildItemLockListNotification(PacketBuf& packet,
                                   const ItemLockEntry* entries,
                                   size_t entry_count) {
    if ((entry_count != 0u && !entries) || entry_count > 65535u) {
        return false;
    }
    size_t body_size = kUInt16WireBytes;
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!AddBodyBytes(kUInt8WireBytes + kUInt16WireBytes +
                              kUInt8WireBytes,
                          &body_size) ||
            (entries[index].lock_state == 2u &&
             !AddBodyBytes(kInt32WireBytes, &body_size))) {
            return false;
        }
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate, ENUM_NOTIPACKET_ITEM_LOCK_LIST, body_size) &&
                 candidate->put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        const ItemLockEntry& entry = entries[index];
        built = candidate->put_byte(static_cast<int>(entry.item_space)) == 1 &&
                candidate->put_short(static_cast<int>(entry.item_slot)) == 1 &&
                candidate->put_byte(static_cast<int>(entry.lock_state)) == 1;
        if (built && entry.lock_state == 2u) {
            built = candidate->put_int(
                        static_cast<int>(entry.remaining_seconds)) == 1;
        }
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B453B0 reads exactly
// u8 item space and u16 slot.
bool BuildItemUnlockNotification(PacketBuf& packet,
                                 uint8_t item_space,
                                 uint16_t item_slot) {
    const size_t body_size = kUInt8WireBytes + kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate, ENUM_NOTIPACKET_ITEM_UNLOCK, body_size) &&
        candidate->put_byte(static_cast<int>(item_space)) == 1 &&
        candidate->put_short(static_cast<int>(item_slot)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace inventory_status_notification
