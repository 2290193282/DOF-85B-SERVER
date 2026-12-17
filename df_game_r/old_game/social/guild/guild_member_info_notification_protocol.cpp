#include "old_game/social/guild/guild_member_info_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace guild_member_info_notification_protocol {

static_assert(ENUM_NOTIPACKET_GUILD_MEMBER_INFO == 127,
              "guild-member-info notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiGuildMemberInfo @0x00B65D60 reads exactly
// one member_grade:u8 and no packet-specific tail.
bool BuildGuildMemberInfoNotification(PacketBuf& destination,
                                      uint8_t member_grade) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_GUILD_MEMBER_INFO) == 1 &&
        candidate->put_byte(static_cast<int>(member_grade)) == 1 &&
        candidate->get_index() == PacketBuf::PACKET_HEADER_SIZE + 1 &&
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

}  // namespace guild_member_info_notification_protocol
