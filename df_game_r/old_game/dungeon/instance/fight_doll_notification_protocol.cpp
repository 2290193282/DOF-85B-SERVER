#include "old_game/dungeon/instance/fight_doll_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace fight_doll_notification_protocol {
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

// CLIENT_IDA_EVIDENCE: HandleGiveFightDollTicketNotification @ 0x00B67590
// performs no packet read and only dispatches client event 646.
bool BuildGiveFightDollTicketNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GIVE_FIGHT_DOLL_TICKET) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiFightDollList @ 0x00B522D0 reads u8 row
// count; each row is u16 catalog key, u8 value count and count i32 values.
bool BuildFightDollListNotification(PacketGuard& destination,
                                    const FightDollListRow* rows,
                                    size_t row_count) {
    if (!destination.get() || row_count > kMaximumFightDollRows ||
        (row_count != 0u && !rows)) {
        return false;
    }
    for (size_t index = 0u; index < row_count; ++index) {
        if (rows[index].candidate_value_count >
                kMaximumFightDollValuesPerRow ||
            (rows[index].candidate_value_count != 0u &&
             !rows[index].candidate_values)) {
            return false;
        }
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_FIGHT_DOLL_LIST) != 1 ||
        scratch.put_byte(static_cast<int>(row_count)) != 1) {
        return false;
    }
    for (size_t row_index = 0u; row_index < row_count; ++row_index) {
        const FightDollListRow& row = rows[row_index];
        if (scratch.put_short(static_cast<int>(row.catalog_key)) != 1 ||
            scratch.put_byte(
                static_cast<int>(row.candidate_value_count)) != 1) {
            return false;
        }
        for (size_t value_index = 0u;
             value_index < row.candidate_value_count;
             ++value_index) {
            if (scratch.put_int(row.candidate_values[value_index]) != 1) {
                return false;
            }
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace fight_doll_notification_protocol
