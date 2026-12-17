#include "old_game/player/core/inform_notice_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace inform_notice_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_INFORM_NOTICE == 417,
              "INFORM_NOTICE notification id changed");
static_assert(ENUM_NOTIPACKET_INFORM_NOTICE_2ND == 441,
              "INFORM_NOTICE_2ND notification id changed");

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

bool Build(PacketGuard& destination,
           int packet_id,
           const uint8_t* flag_indexes,
           size_t flag_index_count) {
    if (!destination.get() || flag_index_count > 0xffu ||
        (flag_index_count != 0u && !flag_indexes)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1 ||
        scratch.put_byte(static_cast<int>(flag_index_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < flag_index_count; ++index) {
        if (scratch.put_byte(static_cast<int>(flag_indexes[index])) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleInformNoticeNotification @ 0x00B66E00 reads
// u8 count and exactly count u8 flag indexes before returning.
bool BuildInformNoticeNotification(PacketGuard& destination,
                                   const uint8_t* flag_indexes,
                                   size_t flag_index_count) {
    return Build(destination,
                 ENUM_NOTIPACKET_INFORM_NOTICE,
                 flag_indexes,
                 flag_index_count);
}

// CLIENT_IDA_EVIDENCE: HandleCharacterInformNoticeNotification @ 0x00B66E60
// has the same counted-u8 body and writes it into the second flag namespace.
bool BuildCharacterInformNoticeNotification(PacketGuard& destination,
                                            const uint8_t* flag_indexes,
                                            size_t flag_index_count) {
    return Build(destination,
                 ENUM_NOTIPACKET_INFORM_NOTICE_2ND,
                 flag_indexes,
                 flag_index_count);
}

}  // namespace inform_notice_protocol
