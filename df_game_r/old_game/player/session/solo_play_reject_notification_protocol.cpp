#include "old_game/player/session/solo_play_reject_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace solo_play_reject_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kFixedBodyBytes = 12,
    kMaximumEncodedCharacterNameLength = 30,
    kMinimumRejectMode = 0,
    kMaximumRejectMode = 1,
    kMinimumMessageType = 0,
    kMaximumMessageType = 6,
};

static_assert(ENUM_NOTIPACKET_SOLOPLAY_REJECT_MSG == 382,
              "solo-play reject notification id changed");

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiSoloPlayRejectMessage @0x00B4B860 reads
// one length-prefixed string followed by two i32 values; message_type 0..6 is
// the complete handled switch domain.
bool BuildSoloPlayRejectNotification(PacketBuf& destination,
                                     const char* encoded_character_name,
                                     size_t encoded_name_length,
                                     int reject_mode,
                                     int message_type) {
    if (encoded_name_length > kMaximumEncodedCharacterNameLength ||
        (encoded_name_length != 0u && !encoded_character_name) ||
        reject_mode < kMinimumRejectMode ||
        reject_mode > kMaximumRejectMode ||
        message_type < kMinimumMessageType ||
        message_type > kMaximumMessageType) {
        return false;
    }
    const size_t body_size = kFixedBodyBytes + encoded_name_length;
    if (body_size > static_cast<size_t>(
            PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
            kIntegrityReserveBytes)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_SOLOPLAY_REJECT_MSG) == 1 &&
        candidate->put_int(static_cast<int>(encoded_name_length)) == 1;
    if (built && encoded_name_length != 0u) {
        built = candidate->put_str(
                    encoded_character_name,
                    static_cast<int>(encoded_name_length)) == 1;
    }
    built = built && candidate->put_int(reject_mode) == 1 &&
            candidate->put_int(message_type) == 1 &&
            candidate->get_index() ==
                PacketBuf::PACKET_HEADER_SIZE +
                    static_cast<int>(body_size) &&
            candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
            candidate->finalize(true) != 0 && candidate->is_finallized() &&
            candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace solo_play_reject_notification_protocol
