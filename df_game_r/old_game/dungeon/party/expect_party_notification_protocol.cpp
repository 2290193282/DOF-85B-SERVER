#include "old_game/dungeon/party/expect_party_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace expect_party_notification_protocol {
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

bool IsRecordValid(const ExpectPartyRecord& record) {
    return record.related_id_count <= kMaximumExpectPartyRelatedIds &&
           record.detail_count <= kMaximumExpectPartyDetails &&
           (record.related_id_count == 0u || record.related_ids) &&
           (record.detail_count == 0u || record.details);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiExpectPartyList @ 0x00B675B0 reads u8
// mode and u8 entry_count.  Modes zero/one use the nested record below;
// mode two instead consumes one u16 per entry.
bool BuildExpectPartyListNotification(PacketGuard& destination,
                                      uint8_t mode,
                                      const ExpectPartyRecord* records,
                                      size_t record_count) {
    if (!destination.get() || mode > 1u ||
        record_count > kMaximumExpectPartyEntries ||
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
                           ENUM_NOTIPACKET_EXPECT_PARTY_LIST) != 1 ||
        scratch.put_byte(static_cast<int>(mode)) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const ExpectPartyRecord& record = records[index];
        if (scratch.put_short(static_cast<int>(record.value_00)) != 1 ||
            scratch.put_short(static_cast<int>(record.value_02)) != 1 ||
            scratch.put_byte(static_cast<int>(record.value_04)) != 1 ||
            scratch.put_byte(static_cast<int>(record.related_id_count)) != 1) {
            return false;
        }
        for (size_t related = 0u;
             related < record.related_id_count;
             ++related) {
            if (scratch.put_short(
                    static_cast<int>(record.related_ids[related])) != 1) {
                return false;
            }
        }
        const bool has_details = record.detail_count != 0u;
        if (scratch.put_byte(static_cast<int>(record.value_after_ids)) != 1 ||
            scratch.put_byte(
                static_cast<int>(record.active_quest_trigger)) != 1 ||
            scratch.put_byte(has_details ? 1 : 0) != 1) {
            return false;
        }
        if (has_details) {
            if (scratch.put_byte(static_cast<int>(record.detail_count)) != 1) {
                return false;
            }
            for (size_t detail = 0u; detail < record.detail_count; ++detail) {
                if (scratch.put_int(record.details[detail].value_00) != 1 ||
                    scratch.put_byte(
                        static_cast<int>(record.details[detail].value_04)) != 1 ||
                    scratch.put_byte(
                        static_cast<int>(record.details[detail].value_05)) != 1) {
                    return false;
                }
            }
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildExpectPartyIdListNotification(PacketGuard& destination,
                                        const uint16_t* ids,
                                        size_t id_count) {
    if (!destination.get() || id_count > kMaximumExpectPartyEntries ||
        (id_count != 0u && !ids)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EXPECT_PARTY_LIST) != 1 ||
        scratch.put_byte(2) != 1 ||
        scratch.put_byte(static_cast<int>(id_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < id_count; ++index) {
        if (scratch.put_short(static_cast<int>(ids[index])) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace expect_party_notification_protocol
