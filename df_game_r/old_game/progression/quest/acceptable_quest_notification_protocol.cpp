#include "old_game/progression/quest/acceptable_quest_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace acceptable_quest_notification {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
};

static_assert(ENUM_NOTIPACKET_ACCEPTABLE_QUEST_LIST == 21,
              "acceptable-quest notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI21 handler at VA 0x00B59140 reads
// u8 character level, u16 count and exactly count u16 quest ids.  The final
// packet read is the loop read at 0x00B59217; no tail follows.
bool BuildAcceptableQuestListNotification(PacketBuf& destination,
                                          uint8_t character_level,
                                          const uint16_t* quest_ids,
                                          size_t quest_count) {
    // PacketBuf::copy preserves last_error_.  Reject a poisoned destination
    // before candidate construction so all caller-visible state is unchanged
    // when this builder reports failure.
    if (destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        quest_count > 65535u || (quest_count != 0u && !quest_ids)) {
        return false;
    }
    const size_t body_size =
        kUInt8WireBytes + kUInt16WireBytes +
        quest_count * static_cast<size_t>(kUInt16WireBytes);
    if (body_size > MaximumBodySize()) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_ACCEPTABLE_QUEST_LIST) == 1 &&
        candidate->put_byte(static_cast<int>(character_level)) == 1 &&
        candidate->put_short(static_cast<int>(quest_count)) == 1;
    for (size_t index = 0u; built && index < quest_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(quest_ids[index])) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    if (built) {
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace acceptable_quest_notification
