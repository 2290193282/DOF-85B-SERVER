#include "old_game/dungeon/notification/dungeon_account_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon {
namespace account_event {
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

// CLIENT_IDA_EVIDENCE: HandleNotiHellPartyBoosterGauge @ 0x004DA310
// consumes one exact eight-byte body and forwards both u32 values, in order,
// to the booster panel.  The source tree does not prove numerator/limit roles.
bool BuildHellPartyBoosterGaugeNotification(
    PacketGuard& destination,
    uint32_t value_00,
    uint32_t value_04) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_HELL_PARTY_BOOSTER_GAGE) != 1 ||
        scratch.put_int(static_cast<int>(value_00)) != 1 ||
        scratch.put_int(static_cast<int>(value_04)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiDungeonEnterCountInfoInAccount @
// 0x00B46230 consumes u8 count and count repetitions of i32,i16,i16.
bool BuildDungeonEnterCountInfoInAccountNotification(
    PacketGuard& destination,
    const DungeonEnterCountRecord* records,
    size_t record_count) {
    if (!destination.get() ||
        record_count > kMaximumDungeonEnterCountRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DUNGEON_ENTER_COUNT_INFO_INACCOUNT) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const DungeonEnterCountRecord& record = records[index];
        if (scratch.put_int(record.dungeon_index) != 1 ||
            scratch.put_short(static_cast<int>(
                static_cast<uint16_t>(record.value_04))) != 1 ||
            scratch.put_short(static_cast<int>(
                static_cast<uint16_t>(record.value_06))) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace account_event
}  // namespace dungeon
