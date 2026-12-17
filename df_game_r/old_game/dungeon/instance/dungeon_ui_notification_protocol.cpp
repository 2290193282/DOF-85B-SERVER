#include "old_game/dungeon/instance/dungeon_ui_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_ui_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_ELEVATOR_CLEAR_TIME_CHECK == 254,
              "ELEVATOR_CLEAR_TIME_CHECK notification id changed");
static_assert(ENUM_NOTIPACKET_EXERCISE_MODE_CLEAR == 255,
              "EXERCISE_MODE_CLEAR notification id changed");
static_assert(ENUM_NOTIPACKET_ZERO_EXP == 264,
              "ZERO_EXP notification id changed");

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

bool Begin(PacketGuard& scratch, int packet_id) {
    return scratch.get() &&
           scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: handler 0x00B2EDB0 reads two u8 values and stops.
bool BuildElevatorClearTimeCheckNotification(PacketGuard& destination,
                                             uint8_t value_0,
                                             uint8_t value_1) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!Begin(scratch, ENUM_NOTIPACKET_ELEVATOR_CLEAR_TIME_CHECK) ||
        scratch.put_byte(static_cast<int>(value_0)) != 1 ||
        scratch.put_byte(static_cast<int>(value_1)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B30160 reads one i32 and stops.
bool BuildExerciseModeClearNotification(PacketGuard& destination,
                                        int32_t clear_value) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!Begin(scratch, ENUM_NOTIPACKET_EXERCISE_MODE_CLEAR) ||
        scratch.put_int(clear_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B45400 performs no packet read.
bool BuildZeroExperienceNotification(PacketGuard& destination) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!Begin(scratch, ENUM_NOTIPACKET_ZERO_EXP)) return false;
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon_ui_notification_protocol
