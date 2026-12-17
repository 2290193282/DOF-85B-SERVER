#include "old_game/appearance/avatar/avatar_spec_event_notification_protocol.h"

#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace avatar_spec_event_notification_protocol {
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

// CLIENT_IDA_EVIDENCE: HandleNotiAvatarSpecEventInfo @ 0x00B56710 reads
// one state byte.  States zero and one have no packet tail.
bool BuildAvatarSpecEventStateNotification(PacketGuard& destination,
                                           uint8_t state) {
    if (!destination.get() || state > 1u) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AVATAR_SPEC_EVENT_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(state)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// State two conditionally adds u8 spec type and a u32-length CP936 name.  The
// target helper accepts at most 127 encoded bytes for its 128-byte gate.
bool BuildAvatarSpecEventInfoNotification(PacketGuard& destination,
                                          uint8_t spec_type,
                                          const char* name_cp936,
                                          size_t name_length) {
    if (!destination.get() || name_length > kMaximumAvatarSpecNameBytes ||
        (name_length != 0u &&
         (!name_cp936 || memchr(name_cp936, '\0', name_length) != 0))) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AVATAR_SPEC_EVENT_INFO) != 1 ||
        scratch.put_byte(2) != 1 ||
        scratch.put_byte(static_cast<int>(spec_type)) != 1 ||
        scratch.put_int(static_cast<int>(name_length)) != 1 ||
        (name_length != 0u &&
         scratch.put_binary(name_cp936, static_cast<int>(name_length)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace avatar_spec_event_notification_protocol
