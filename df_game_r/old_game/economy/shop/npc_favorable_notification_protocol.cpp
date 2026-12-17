#include "old_game/economy/shop/npc_favorable_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace npc_favorable_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
};

static_assert(ENUM_NOTIPACKET_NPC_FAVOR == 194,
              "NPC_FAVOR notification id changed");
static_assert(ENUM_NOTIPACKET_NPC_MOOD == 195,
              "NPC_MOOD notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool HasAppendCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 &&
           index <= PacketBuf::PACKET_BUFFER_LIMIT -
                        kPacketIntegrityReserveBytes &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index -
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

bool ValidateCountAndSize(size_t entry_count,
                          size_t entry_wire_size,
                          size_t* body_size) {
    if (!body_size || entry_count > 65535u || entry_wire_size == 0u ||
        entry_count >
            (MaximumBodySize() - kUInt16WireBytes) / entry_wire_size) {
        return false;
    }
    *body_size = kUInt16WireBytes + entry_count * entry_wire_size;
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered handler 0x00B6CFC0 reads u16 count,
// then count repetitions of u16 npc_id and u16 favor_value, exact tail.
bool BuildNpcFavorNotification(PacketBuf& packet,
                               const NpcFavorEntry* entries,
                               size_t entry_count) {
    size_t body_size = 0u;
    if ((entry_count != 0u && !entries) ||
        !ValidateCountAndSize(entry_count, 2u * kUInt16WireBytes,
                              &body_size)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate, ENUM_NOTIPACKET_NPC_FAVOR, body_size) &&
                 candidate->put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(entries[index].npc_id)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entries[index].favor_value)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool AppendNpcMoodEntryBody(PacketBuf& packet, const NpcMoodEntry& entry) {
    const size_t entry_size = kUInt16WireBytes + kUInt8WireBytes;
    return HasAppendCapacity(packet, entry_size) &&
           packet.put_short(static_cast<int>(entry.npc_id)) == 1 &&
           packet.put_byte(static_cast<int>(entry.mood_value)) == 1;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B66100 reads u16 count,
// then count repetitions of u16 npc_id and u8 mood_value, exact tail.
bool BuildNpcMoodNotification(PacketBuf& packet,
                              const NpcMoodEntry* entries,
                              size_t entry_count) {
    size_t body_size = 0u;
    if ((entry_count != 0u && !entries) ||
        !ValidateCountAndSize(
            entry_count, kUInt16WireBytes + kUInt8WireBytes, &body_size)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate, ENUM_NOTIPACKET_NPC_MOOD, body_size) &&
                 candidate->put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = AppendNpcMoodEntryBody(*candidate, entries[index]);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace npc_favorable_notification_protocol
