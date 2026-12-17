#include "old_game/social/guild/guild_member_memo_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace guild_member_memo_notification_protocol {
namespace {

enum {
    kFixedBodySize = 8,
    kMaximumEncodedTextLength = 63,
};

static_assert(ENUM_NOTIPACKET_GUILD_MEMBER_MEMO == 197,
              "guild-member memo notification id changed");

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

// CLIENT_IDA_EVIDENCE: registered NOTI197 handler VA 0x00B6A3F0 reads two
// consecutive u32-length-prefixed code-page strings at 0x00B6A40C and
// 0x00B6A41C.  Each helper call has a 64-byte encoded scratch boundary.
bool BuildGuildMemberMemoNotification(PacketBuf& destination,
                                      const char* member_name,
                                      size_t member_name_length,
                                      const char* member_memo,
                                      size_t member_memo_length) {
    if (member_name_length > kMaximumEncodedTextLength ||
        member_memo_length > kMaximumEncodedTextLength ||
        (member_name_length != 0u && !member_name) ||
        (member_memo_length != 0u && !member_memo)) {
        return false;
    }
    const size_t body_size =
        kFixedBodySize + member_name_length + member_memo_length;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_GUILD_MEMBER_MEMO) == 1 &&
        candidate->put_int(static_cast<int>(member_name_length)) == 1;
    if (built && member_name_length != 0u) {
        built = candidate->put_str(
                    member_name, static_cast<int>(member_name_length)) == 1;
    }
    if (built) {
        built = candidate->put_int(
                    static_cast<int>(member_memo_length)) == 1;
    }
    if (built && member_memo_length != 0u) {
        built = candidate->put_str(
                    member_memo, static_cast<int>(member_memo_length)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace guild_member_memo_notification_protocol
