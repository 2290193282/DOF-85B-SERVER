#include "old_game/player/session/pcroom_player_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace pcroom_player_notification_protocol {
namespace {

enum {
    kFixedBodySize = 6,
    kMaximumEncodedTextLength = 31,
};

static_assert(ENUM_NOTIPACKET_PCROOM_PLAYER_LOGIN_LOGOUT == 186,
              "PC-room login/logout notification id changed");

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

// CLIENT_IDA_EVIDENCE: registered NOTI186 handler VA 0x00B44D40 reads u8
// event_kind, u8 logout_kind, then u32 encoded_length plus exactly that many
// bytes.  Its string helper only consumes payload when encoded_length < 32.
bool BuildPcRoomPlayerLoginLogoutNotification(PacketBuf& destination,
                                              uint8_t event_kind,
                                              uint8_t logout_kind,
                                              const char* encoded_text,
                                              size_t encoded_length) {
    if (encoded_length > kMaximumEncodedTextLength ||
        (encoded_length != 0u && !encoded_text)) {
        return false;
    }
    const size_t body_size = kFixedBodySize + encoded_length;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_PCROOM_PLAYER_LOGIN_LOGOUT) == 1 &&
        candidate->put_byte(static_cast<int>(event_kind)) == 1 &&
        candidate->put_byte(static_cast<int>(logout_kind)) == 1 &&
        candidate->put_int(static_cast<int>(encoded_length)) == 1;
    if (built && encoded_length != 0u) {
        built = candidate->put_str(
                    encoded_text, static_cast<int>(encoded_length)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace pcroom_player_notification_protocol
