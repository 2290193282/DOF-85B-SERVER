#include "old_game/player/session/activate_character_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace player_session {
namespace {

static_assert(ENUM_NOTIPACKET_ACTIVATE_CHARACTER == 862,
              "ACTIVATE_CHARACTER notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleActivateCharacterNotification @ 0x006C9310
// reads a four-byte signed count and, while count is positive, repeats one
// fixed eight-byte record.  The target consumer does not expose stable names
// for either record half, so the transport keeps them opaque.
bool BuildActivateCharacterNotification(
    PacketGuard& destination,
    const ActivateCharacterRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > static_cast<size_t>(INT_MAX) ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACTIVATE_CHARACTER) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(static_cast<int>(records[index].opaque_value_low)) !=
                1 ||
            scratch.put_int(
                static_cast<int>(records[index].opaque_value_high)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace player_session
