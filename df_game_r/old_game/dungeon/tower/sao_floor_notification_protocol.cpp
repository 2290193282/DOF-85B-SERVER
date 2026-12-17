#include "old_game/dungeon/tower/sao_floor_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace sao_floor_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_SAO_CURRENT_FLOOR == 833,
              "SAO_CURRENT_FLOOR notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiSaoCurrentFloor @ 0x00B46590 reads
// exactly two consecutive i32 values and performs no later packet read.
bool BuildSaoCurrentFloorNotification(PacketGuard& destination,
                                      int32_t current_floor_value,
                                      int32_t floor_limit_value) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SAO_CURRENT_FLOOR) != 1 ||
        scratch.put_int(static_cast<int>(current_floor_value)) != 1 ||
        scratch.put_int(static_cast<int>(floor_limit_value)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace sao_floor_notification_protocol
