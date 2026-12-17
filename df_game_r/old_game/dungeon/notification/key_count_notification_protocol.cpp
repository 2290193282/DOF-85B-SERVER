#include "old_game/dungeon/notification/key_count_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace key_count_notification_protocol {

static_assert(ENUM_NOTIPACKET_KEY_COUNT == 50,
              "key-count notification id changed");

// CLIENT_IDA_EVIDENCE: HandleKeyCountNotification @ VA 0x00B445D0
// consumes exactly one u8 key_count and performs no conditional or trailing
// packet reads before publishing the value to the client battle-field state.
bool BuildKeyCountNotification(PacketBuf& destination, uint8_t key_count) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0) {
        delete candidate;
        return false;
    }

    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_KEY_COUNT) == 1 &&
        candidate->put_byte(static_cast<int>(key_count)) == 1;
    if (built) {
        built =
            candidate->get_index() == PacketBuf::PACKET_HEADER_SIZE + 1 &&
            candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
            candidate->finalize(true) != 0 && candidate->is_finallized() &&
            candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    }
    if (built) {
        destination.clear();
        destination.copy(*candidate);
        built = destination.is_finallized() &&
                destination.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE;
    }
    delete candidate;
    return built;
}

}  // namespace key_count_notification_protocol
