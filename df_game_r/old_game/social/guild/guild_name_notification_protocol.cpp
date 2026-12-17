#include "old_game/social/guild/guild_name_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace guild_name_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kLengthPrefixBytes = 4,
    kMaximumEncodedGuildNameLength = 63,
};

static_assert(ENUM_NOTIPACKET_CHANGE_GUILD_NAME_TO_GUILD_MEMBERS == 218,
              "guild-name notification id changed");

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t body_size) {
    if (!candidate ||
        body_size > static_cast<size_t>(
            PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
            kIntegrityReserveBytes) ||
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

// CLIENT_IDA_EVIDENCE: HandleNotiGuildNameChanged @0x00B6A490 performs
// exactly one Packet_ReadLengthPrefixedStringToWide(..., 0x40, ...) call.
bool BuildGuildNameChangedNotification(PacketBuf& destination,
                                       const char* encoded_guild_name,
                                       size_t encoded_length) {
    if (encoded_length > kMaximumEncodedGuildNameLength ||
        (encoded_length != 0u && !encoded_guild_name)) {
        return false;
    }
    const size_t body_size = kLengthPrefixBytes + encoded_length;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CHANGE_GUILD_NAME_TO_GUILD_MEMBERS) == 1 &&
        candidate->put_int(static_cast<int>(encoded_length)) == 1;
    if (built && encoded_length != 0u) {
        built = candidate->put_str(
                    encoded_guild_name,
                    static_cast<int>(encoded_length)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace guild_name_notification_protocol
