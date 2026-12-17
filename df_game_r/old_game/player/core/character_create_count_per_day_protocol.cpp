#include "old_game/player/core/character_create_count_per_day_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace character_create_count_per_day_protocol {
namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& candidate) {
    if (!destination.get() || !candidate.get() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

static_assert(ENUM_CMDPACKET_CHARACTER_CREATE_COUNT_PER_DAY == 773,
              "character-create-count-per-day command id changed");

// CLIENT_IDA_EVIDENCE: Client_RequestCharacterCreateCountPerDay @0x00BC7FD0
// begins CMD773 at 0x00BC7FE9 and immediately finalizes it without a body.
bool ReadCharacterCreateCountPerDayRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: HandleCharacterCreateCountPerDayResponse @0x00BC80A0
// branches on the common success byte.  Its failure branch performs no
// packet-specific read.  The common error byte remains part of the command
// envelope consumed before this callback.
bool BuildCharacterCreateCountPerDayFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_CHARACTER_CREATE_COUNT_PER_DAY) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }

    return FinalizeAndCommit(destination, scratch);
}

}  // namespace character_create_count_per_day_protocol
