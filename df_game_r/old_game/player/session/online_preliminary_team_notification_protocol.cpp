#include "old_game/player/session/online_preliminary_team_notification_protocol.h"

#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace online_preliminary {
namespace {

enum { kMaximumTeamNameBytes = 255 };

static_assert(ENUM_NOTIPACKET_ONLIE_PRELIMINARY_TEAM == 283,
              "online-preliminary team notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiOnlinePreliminaryTeam @ 0x00B4B5A0
// consumes u16 user id, i32 team id, then an i32-length runtime-codepage name
// into a 256-wide-character destination.
bool BuildTeamNotification(PacketGuard& destination,
                           uint16_t user_unique_id,
                           int32_t team_id,
                           const char* team_name,
                           size_t team_name_length) {
    if (!destination.get() || team_name_length > kMaximumTeamNameBytes ||
        (team_name_length != 0u &&
         (!team_name || memchr(team_name, '\0', team_name_length) != 0))) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ONLIE_PRELIMINARY_TEAM) != 1 ||
        scratch.put_short(static_cast<int>(user_unique_id)) != 1 ||
        scratch.put_int(team_id) != 1 ||
        scratch.put_int(static_cast<int>(team_name_length)) != 1 ||
        (team_name_length != 0u &&
         scratch.put_binary(team_name,
                            static_cast<int>(team_name_length)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace online_preliminary
