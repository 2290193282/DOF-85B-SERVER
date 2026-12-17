#include "old_game/appearance/avatar/avatar_spec_event_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace avatar_spec_event {
namespace {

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

// CLIENT_IDA_EVIDENCE:
// - 0x00D36240 selects command 0x027A and supplies only generic zero
//   arguments on both request-trigger paths.
// - factory case 634 at 0x01B4E21D allocates exactly 0x124 bytes.
// - 0x004E1950 initializes the shared 0x124-byte base, then replaces only
//   vtable pointers; it adds no request member or packet-field writer.
bool ReadGetAvatarSpecEventRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE:
// - the common command parser consumes u8 is_success and, only on failure,
//   u8 error_code before invoking a registered response callback;
// - registered handler 0x00B0EFE0 and tail block 0x00A13820 perform no
//   Packet_Read* operation, proving both CMD634-specific tails are empty.
bool BuildGetAvatarSpecEventResponse(PacketGuard& destination,
                                     bool is_success,
                                     uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_GET_AVATAR_SPEC_EVENT) != 1 ||
        scratch.put_byte(is_success ? 1 : 0) != 1 ||
        (!is_success &&
         scratch.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace avatar_spec_event
