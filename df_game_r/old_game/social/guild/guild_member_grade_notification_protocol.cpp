#include "old_game/social/guild/guild_member_grade_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace guild_member_grade_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kBodySize = 1,
};

static_assert(ENUM_NOTIPACKET_CHANGE_GUILD_MEMBER_GRADE == 140,
              "CHANGE_GUILD_MEMBER_GRADE notification id changed");

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + kBodySize &&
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

// CLIENT_IDA_EVIDENCE: registered handler 0x00B69E60 consumes one u8 at
// 0x00B69E7D, then reaches the function epilogue without another packet read.
bool BuildChangeGuildMemberGradeNotification(PacketBuf& packet,
                                             uint8_t member_grade) {
    static_assert(PacketBuf::PACKET_BUFFER_LIMIT -
                          PacketBuf::PACKET_HEADER_SIZE -
                          kPacketIntegrityReserveBytes >=
                      kBodySize,
                  "PacketBuf cannot hold NOTI140");
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_CHANGE_GUILD_MEMBER_GRADE) == 1 &&
        candidate->put_byte(static_cast<int>(member_grade)) == 1 &&
        FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace guild_member_grade_notification_protocol
