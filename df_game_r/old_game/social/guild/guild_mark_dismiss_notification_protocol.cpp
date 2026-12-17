#include "old_game/social/guild/guild_mark_dismiss_notification_protocol.h"

#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace guild_mark_dismiss_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kGuildMarkChangeBodySize = 4,
    kGuildDismissBodySize = 0,
};

static_assert(ENUM_NOTIPACKET_GUILD_MARK_CHANGE == 60,
              "GUILD_MARK_CHANGE notification id changed");
static_assert(ENUM_NOTIPACKET_GUILD_DISMISS == 61,
              "GUILD_DISMISS notification id changed");

bool FinalizeCandidate(PacketBuf& candidate, int body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + body_size &&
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

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI60 handler 0x00B659E0 performs its
// only packet read at 0x00B659E8 (i32 guild_mark_id), then refreshes the
// corresponding client guild-mark object without consuming a tail.
bool BuildGuildMarkChangeNotification(PacketBuf& destination,
                                      int32_t guild_mark_id) {
    static_assert(PacketBuf::PACKET_BUFFER_LIMIT -
                          PacketBuf::PACKET_HEADER_SIZE -
                          kPacketIntegrityReserveBytes >=
                      kGuildMarkChangeBodySize,
                  "PacketBuf cannot hold NOTI60");
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_GUILD_MARK_CHANGE) == 1 &&
        candidate->put_int(static_cast<int>(guild_mark_id)) == 1 &&
        FinalizeCandidate(*candidate, kGuildMarkChangeBodySize);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered NOTI61 handler 0x00B69210 contains no
// packet-read call.  Its complete target body length is therefore zero.
bool BuildGuildDismissNotification(PacketBuf& destination) {
    static_assert(PacketBuf::PACKET_BUFFER_LIMIT -
                          PacketBuf::PACKET_HEADER_SIZE -
                          kPacketIntegrityReserveBytes >=
                      kGuildDismissBodySize,
                  "PacketBuf cannot hold NOTI61");
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_GUILD_DISMISS) == 1 &&
        FinalizeCandidate(*candidate, kGuildDismissBodySize);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

}  // namespace guild_mark_dismiss_notification_protocol
