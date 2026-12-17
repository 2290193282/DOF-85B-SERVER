#include "old_game/dungeon/instance/specific_monster_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon {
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

bool IsRecordValid(const SpecificMonsterAppearanceRecord& record) {
    if (record.display_name_kind != 0u) {
        return record.encoded_display_name_length == 0u;
    }
    return record.encoded_display_name_length <= INT_MAX &&
           (record.encoded_display_name_length == 0u ||
            record.encoded_display_name != 0);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI526 handler 0x00B60870 reads u8 count,
// loops by that count, and consumes each fixed prefix in the declared order.
// Only display_name_kind zero reaches the u32-length byte-string helper; the
// handler returns after the count loop without another packet read.
bool BuildSpecificMonsterAppearNotification(
    PacketGuard& destination,
    const SpecificMonsterAppearanceRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (!IsRecordValid(records[index])) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SPECIFIC_MONSTER_APPEAR) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const SpecificMonsterAppearanceRecord& record = records[index];
        if (scratch.put_short(static_cast<int>(record.opaque_index)) != 1 ||
            scratch.put_int(record.opaque_value_0) != 1 ||
            scratch.put_int(record.opaque_value_1) != 1 ||
            scratch.put_int(record.opaque_value_2) != 1 ||
            scratch.put_int(record.opaque_value_3) != 1 ||
            scratch.put_byte(static_cast<int>(record.display_name_kind)) != 1) {
            return false;
        }
        if (record.display_name_kind == 0u &&
            (scratch.put_int(
                 static_cast<int>(record.encoded_display_name_length)) != 1 ||
             (record.encoded_display_name_length != 0u &&
              scratch.put_binary(
                  record.encoded_display_name,
                  static_cast<int>(record.encoded_display_name_length)) != 1))) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon
