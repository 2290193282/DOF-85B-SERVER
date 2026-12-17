#include "old_game/dungeon/instance/dungeon_overlay_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_overlay_notification_protocol {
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

// CLIENT_IDA_EVIDENCE: HandleNotiGaugeObjectBarData @ 0x00B45CC0 reads
// exactly one i32 and forwards it to the gauge-object overlay.
bool BuildGaugeObjectBarDataNotification(PacketGuard& destination,
                                         int32_t gauge_value) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GAUGE_OBJECT_BAR_DATA) != 1 ||
        scratch.put_int(gauge_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiMinimapIconInfo @ 0x00B34810 reads signed
// i16 count and count repetitions of u8,u8,i32.  Positive i16 bounds the
// client loop to 32767 records.
bool BuildMinimapIconInfoNotification(PacketGuard& destination,
                                      const MinimapIconInfoRecord* records,
                                      size_t record_count) {
    if (!destination.get() || record_count > kMaximumMinimapIconRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MINIMAP_ICON_INFO) != 1 ||
        scratch.put_short(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_byte(static_cast<int>(records[index].icon_value_00)) != 1 ||
            scratch.put_byte(static_cast<int>(records[index].icon_value_01)) != 1 ||
            scratch.put_int(records[index].monster_code) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiPhaseStartSummonLine @ 0x00B38690 reads
// i32 summon line id, u8 state and i32 duration seconds.  The client converts
// the duration to milliseconds after the dungeon phase owner is available.
bool BuildPhaseStartSummonLineNotification(PacketGuard& destination,
                                           int32_t summon_line_id,
                                           uint8_t phase_state,
                                           int32_t duration_seconds) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PHASE_START_SUMMON_LINE) != 1 ||
        scratch.put_int(summon_line_id) != 1 ||
        scratch.put_byte(static_cast<int>(phase_state)) != 1 ||
        scratch.put_int(duration_seconds) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon_overlay_notification_protocol
