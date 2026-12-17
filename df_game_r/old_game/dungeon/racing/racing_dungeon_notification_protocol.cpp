#include "old_game/dungeon/racing/racing_dungeon_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace racing_dungeon {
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

bool BuildRacingDungeonResultNotification(
    PacketGuard& destination,
    ENUM_NOTIPACKET packet_id,
    const RacingDungeonResultRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1 ||
        scratch.put_byte(static_cast<uint8_t>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_short(records[index].member_unique_id) != 1 ||
            scratch.put_byte(records[index].rank) != 1 ||
            scratch.put_int(records[index].elapsed_milliseconds) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI469 handler at VA 0x00B2F8D0
// makes no Packet_Read* call, so the body is exactly empty.
bool BuildEnterRacingDungeonFailNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ENTER_RACING_DUNGEON_FAIL) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI470 handler at VA 0x00B2F7D0
// reads u8 count then count * {u16, u8, u32}, with no later packet read.
bool BuildRacingDungeonGoalInPlayerNotification(
    PacketGuard& destination,
    const RacingDungeonResultRecord* records,
    size_t record_count) {
    return BuildRacingDungeonResultNotification(
        destination, ENUM_NOTIPACKET_RACING_DUNGEON_GOAL_IN_PLAYER, records,
        record_count);
}

// CLIENT_IDA_EVIDENCE: registered NOTI471 handler at VA 0x00B2F830
// reads u8 count then count * {u16, u8, u32}, with no later packet read.
bool BuildRacingDungeonPlayResultNotification(
    PacketGuard& destination,
    const RacingDungeonResultRecord* records,
    size_t record_count) {
    return BuildRacingDungeonResultNotification(
        destination, ENUM_NOTIPACKET_RACING_DUNGEON_PLAY_RESULT, records,
        record_count);
}

// CLIENT_IDA_EVIDENCE: registered NOTI472 handler at VA 0x00B2F8B0
// reads exactly one byte and performs no later packet read.
bool BuildRacingDungeonJoinCountNotification(PacketGuard& destination,
                                              uint8_t join_count) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RACING_DUNGEON_JOIN_COUNT) != 1 ||
        scratch.put_byte(join_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI759 handler at VA 0x00B2F940
// reads exactly one little-endian u16 and performs no later packet read.
bool BuildRacingDungeonEnterCountNotification(PacketGuard& destination,
                                               uint16_t enter_count) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RACING_DUNGEON_ENTER_COUNT) != 1 ||
        scratch.put_short(enter_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace racing_dungeon
