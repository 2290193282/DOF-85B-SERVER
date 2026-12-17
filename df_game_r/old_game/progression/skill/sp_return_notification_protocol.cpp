#include "old_game/progression/skill/sp_return_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace sp_return_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kFixedBodyBytes = 11,
    kEntryBodyBytes = 12,
    kMaximumEntryCount = 65535,
};

static_assert(ENUM_NOTIPACKET_SP_RETURN_INFO == 122,
              "SP return notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t body_size) {
    if (!candidate ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiSpReturnInfo @0x00B3A370 reads u8,
// i32,i32,u16, then repeats u16,u16,i32,i32 exactly count times.
bool BuildSpReturnInfoNotification(PacketBuf& destination,
                                   uint8_t skill_tree_index,
                                   int32_t returned_sfp,
                                   int32_t returned_sp,
                                   const SpReturnEntry* entries,
                                   size_t entry_count) {
    if (entry_count > kMaximumEntryCount ||
        (entry_count != 0u && !entries) ||
        entry_count > (MaximumBodySize() - kFixedBodyBytes) /
                          kEntryBodyBytes) {
        return false;
    }
    const size_t body_size =
        kFixedBodyBytes + entry_count * kEntryBodyBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_SP_RETURN_INFO) == 1 &&
        candidate->put_byte(static_cast<int>(skill_tree_index)) == 1 &&
        candidate->put_int(static_cast<int>(returned_sfp)) == 1 &&
        candidate->put_int(static_cast<int>(returned_sp)) == 1 &&
        candidate->put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(entries[index].skill_id)) == 1 &&
                candidate->put_short(static_cast<int>(
                    entries[index].skill_level_or_type)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_a)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_b)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace sp_return_notification_protocol
