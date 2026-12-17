#include "old_game/dungeon/instance/dungeon_mission_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_mission_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_DUNGEON_CLEAR_LIMIT_TIME_START == 602,
              "DUNGEON_CLEAR_LIMIT_TIME_START notification id changed");
static_assert(ENUM_NOTIPACKET_MISSION_CAPTURE_OBJECT_START == 612,
              "MISSION_CAPTURE_OBJECT_START notification id changed");
static_assert(ENUM_NOTIPACKET_MISSION_CAPTURE_OBJECT_RESULT == 613,
              "MISSION_CAPTURE_OBJECT_RESULT notification id changed");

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

// CLIENT_IDA_EVIDENCE: handler 0x00B2FB80 reads two i32 and stops.
bool BuildDungeonClearLimitTimeStartNotification(PacketGuard& destination,
                                                 int32_t limit_time_0,
                                                 int32_t limit_time_1) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DUNGEON_CLEAR_LIMIT_TIME_START) != 1 ||
        scratch.put_int(limit_time_0) != 1 ||
        scratch.put_int(limit_time_1) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B389E0 reads u8 count and count i32.
bool BuildMissionCaptureObjectStartNotification(PacketGuard& destination,
                                                const int32_t* object_ids,
                                                size_t object_count) {
    if (!destination.get() || object_count > 0xffu ||
        (object_count != 0u && !object_ids)) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_MISSION_CAPTURE_OBJECT_START) != 1 ||
        scratch.put_byte(static_cast<int>(object_count)) != 1) return false;
    for (size_t index = 0u; index < object_count; ++index) {
        if (scratch.put_int(object_ids[index]) != 1) return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B38B60 reads u8 count, count u8 values,
// then two final u8 state values and reaches the exact tail.
bool BuildMissionCaptureObjectResultNotification(PacketGuard& destination,
                                                 const uint8_t* results,
                                                 size_t result_count,
                                                 uint8_t state_0,
                                                 uint8_t state_1) {
    if (!destination.get() || result_count > 0xffu ||
        (result_count != 0u && !results)) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_MISSION_CAPTURE_OBJECT_RESULT) != 1 ||
        scratch.put_byte(static_cast<int>(result_count)) != 1) return false;
    for (size_t index = 0u; index < result_count; ++index) {
        if (scratch.put_byte(static_cast<int>(results[index])) != 1)
            return false;
    }
    if (scratch.put_byte(static_cast<int>(state_0)) != 1 ||
        scratch.put_byte(static_cast<int>(state_1)) != 1) return false;
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon_mission_notification_protocol
