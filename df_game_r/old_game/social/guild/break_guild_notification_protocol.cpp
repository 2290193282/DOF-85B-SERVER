#include "old_game/social/guild/break_guild_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace break_guild_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_BREAK_GUILD == 289,
              "break-guild notification id changed");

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

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiBreakGuild @ 0x00B6A860 consumes i32 result
// code and reads the u16 member id only on the result-code-zero branch.
bool BuildNotification(PacketGuard& destination,
                       int32_t result_code,
                       uint16_t member_unique_id) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BREAK_GUILD) != 1 ||
        scratch.put_int(result_code) != 1 ||
        (result_code == 0 &&
         scratch.put_short(static_cast<int>(member_unique_id)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace break_guild_protocol
