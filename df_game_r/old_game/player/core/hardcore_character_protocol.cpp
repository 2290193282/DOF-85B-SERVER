#include "old_game/player/core/hardcore_character_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace hardcore_character_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kCommandSuccessEnvelopeSize = 1,
    kCommandFailureEnvelopeSize = 2,
    kListSuccessFixedBodySize = 2,
    kListEntryFixedBodySize = 31,
    kStatueFixedBodySize = 1,
    kStatueEntryFixedBodySize = 8,
    kStatusEntryBodySize = 5,
};

static_assert(ENUM_CMDPACKET_REBIRTH_HARDCORE_CHARAC == 647,
              "rebirth-hardcore-character command id changed");
static_assert(ENUM_CMDPACKET_HARDCORE_CHARAC_LIST == 648,
              "hardcore-character-list command id changed");
static_assert(ENUM_NOTIPACKET_CREATABLE_HARDCORE_CHARAC == 572,
              "creatable-hardcore-character notification id changed");
static_assert(ENUM_NOTIPACKET_HARDCORE_STATUE == 580,
              "hardcore-statue notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool IsValidString(const EncodedStringView& value, size_t maximum_length) {
    if (value.length > maximum_length ||
        (value.length != 0u && value.data == 0)) {
        return false;
    }
    for (size_t index = 0u; index < value.length; ++index) {
        if (value.data[index] == '\0') {
            return false;
        }
    }
    return true;
}

bool IsValidStatusEntries(const HardcoreCharacterStatusEntry* entries,
                          size_t entry_count) {
    if (entry_count > kMaximumHardcoreStatusEntries ||
        (entry_count != 0u && entries == 0)) {
        return false;
    }

    uint16_t used_indices = 0u;
    for (size_t index = 0u; index < entry_count; ++index) {
        const uint8_t status_index = entries[index].index;
        if (status_index > kMaximumHardcoreStatusIndex) {
            return false;
        }
        const uint16_t bit = static_cast<uint16_t>(1u << status_index);
        if ((used_indices & bit) != 0u) {
            return false;
        }
        used_indices = static_cast<uint16_t>(used_indices | bit);
    }
    return true;
}

bool CalculateListBodySize(const HardcoreCharacterListEntry* entries,
                           size_t entry_count,
                           size_t* body_size) {
    if (!body_size || entry_count > kMaximumHardcoreCharacterListEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    size_t calculated = kListSuccessFixedBodySize;
    for (size_t index = 0u; index < entry_count; ++index) {
        const HardcoreCharacterListEntry& entry = entries[index];
        if (!IsValidString(entry.character_name,
                           kMaximumEncodedCharacterNameLength) ||
            !IsValidString(entry.secondary_label,
                           kMaximumEncodedSecondaryLabelLength) ||
            !IsValidStatusEntries(entry.status_entries,
                                  entry.status_entry_count)) {
            return false;
        }

        const size_t entry_size =
            kListEntryFixedBodySize + entry.character_name.length +
            entry.secondary_label.length +
            entry.status_entry_count * kStatusEntryBodySize;
        if (entry_size > MaximumBodySize() - calculated) {
            return false;
        }
        calculated += entry_size;
    }

    *body_size = calculated;
    return true;
}

bool CalculateStatueBodySize(const HardcoreStatueEntry* entries,
                             size_t entry_count,
                             size_t* body_size) {
    if (!body_size || entry_count > kMaximumHardcoreStatueEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    size_t calculated = kStatueFixedBodySize;
    for (size_t index = 0u; index < entry_count; ++index) {
        const HardcoreStatueEntry& entry = entries[index];
        if (!IsValidString(entry.character_name,
                           kMaximumEncodedCharacterNameLength) ||
            !IsValidStatusEntries(entry.status_entries,
                                  entry.status_entry_count)) {
            return false;
        }

        const size_t entry_size =
            kStatueEntryFixedBodySize + entry.character_name.length +
            entry.status_entry_count * kStatusEntryBodySize;
        if (entry_size > MaximumBodySize() - calculated) {
            return false;
        }
        calculated += entry_size;
    }

    *body_size = calculated;
    return true;
}

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       size_t expected_body_size) {
    if (!destination.get() || !candidate.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        expected_body_size > MaximumBodySize() ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE +
                static_cast<int>(expected_body_size) ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool PutLengthPrefixedString(PacketGuard& packet,
                             const EncodedStringView& value) {
    if (packet.put_int(static_cast<int>(value.length)) != 1) {
        return false;
    }
    return value.length == 0u ||
           packet.put_str(value.data, static_cast<int>(value.length)) == 1;
}

bool BuildCommonCommandResponse(PacketGuard& destination,
                                int command_id,
                                bool success,
                                uint8_t error_code) {
    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    bool built =
        candidate.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1 &&
        candidate.put_byte(success ? 1 : 0) == 1;
    if (built && !success) {
        built = candidate.put_byte(static_cast<int>(error_code)) == 1;
    }
    if (!built) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        success ? kCommandSuccessEnvelopeSize : kCommandFailureEnvelopeSize);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_SendRebirthHardcoreCharacterCommand
// @0x012C0500 begins CMD647 and writes no request fields.
bool ReadRebirthHardcoreCharacterRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: Client_RequestHardcoreCharacterList @0x0099A7A0
// begins CMD648 and writes no request fields.
bool ReadHardcoreCharacterListRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: CMD647 handler @0x00B0EFF0 consumes only the common
// success/error envelope and reads no packet-specific response fields.
bool BuildRebirthHardcoreCharacterSuccessResponse(PacketGuard& destination) {
    return BuildCommonCommandResponse(
        destination, ENUM_CMDPACKET_REBIRTH_HARDCORE_CHARAC, true, 0u);
}

bool BuildRebirthHardcoreCharacterFailureResponse(PacketGuard& destination,
                                                  uint8_t error_code) {
    return BuildCommonCommandResponse(
        destination,
        ENUM_CMDPACKET_REBIRTH_HARDCORE_CHARAC,
        false,
        error_code);
}

// CLIENT_IDA_EVIDENCE: CMD648 handler @0x0099AE30 reads the exact success
// layout emitted below.  DSTR reads at 0x0099AF2A/0x0099B014 prove u32 length
// plus exact bytes; the nested status tuple is read at 0x0099B059/0x0099B062.
bool BuildHardcoreCharacterListSuccessResponse(
    PacketGuard& destination,
    const HardcoreCharacterListEntry* entries,
    size_t entry_count) {
    size_t expected_body_size = 0u;
    if (!CalculateListBodySize(entries, entry_count, &expected_body_size)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    bool built =
        candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_HARDCORE_CHARAC_LIST) == 1 &&
        candidate.put_byte(1) == 1 &&
        candidate.put_byte(static_cast<int>(entry_count)) == 1;

    for (size_t index = 0u; built && index < entry_count; ++index) {
        const HardcoreCharacterListEntry& entry = entries[index];
        built = PutLengthPrefixedString(candidate, entry.character_name) &&
                candidate.put_byte(entry.character_level) == 1 &&
                candidate.put_byte(entry.hardcore_character_state) == 1 &&
                candidate.put_byte(entry.packed_job_growth) == 1 &&
                candidate.put_int(entry.record_value_0) == 1 &&
                candidate.put_int(entry.record_value_1) == 1 &&
                PutLengthPrefixedString(candidate, entry.secondary_label) &&
                candidate.put_int(entry.record_value_2) == 1 &&
                candidate.put_int(entry.record_value_3) == 1 &&
                candidate.put_short(entry.record_value_4) == 1 &&
                candidate.put_byte(entry.record_flag) == 1 &&
                candidate.put_byte(
                    static_cast<int>(entry.status_entry_count)) == 1;
        for (size_t status = 0u;
             built && status < entry.status_entry_count;
             ++status) {
            built = candidate.put_byte(entry.status_entries[status].index) ==
                        1 &&
                    candidate.put_int(entry.status_entries[status].value) ==
                        1;
        }
    }

    return built && FinalizeAndCommit(
                        destination, candidate, expected_body_size);
}

bool BuildHardcoreCharacterListFailureResponse(PacketGuard& destination,
                                               uint8_t error_code) {
    return BuildCommonCommandResponse(
        destination,
        ENUM_CMDPACKET_HARDCORE_CHARAC_LIST,
        false,
        error_code);
}

// CLIENT_IDA_EVIDENCE: NOTI572 handler @0x00B4BF10 reads exactly one u8 at
// 0x00B4BF1D and normalizes nonzero to true before updating protected state.
bool BuildCreatableHardcoreCharacterNotification(
    PacketGuard& destination,
    uint8_t creatable_hardcore_character) {
    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CREATABLE_HARDCORE_CHARAC) != 1 ||
        candidate.put_byte(creatable_hardcore_character) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, 1u);
}

// CLIENT_IDA_EVIDENCE: Client_HandleHardcoreStatueNotification
// @0x00B6C040 (RVA 0x0076C040) reads u8 statue_count at 0x00B6C091.
// Its record loop is bounded by three 0x3C4-byte client slots; the 0x0C
// initializer bound at 0x00B6C060 is three dwords, not a character-job count.
// Each record then reads a length-prefixed name, three raw u8 fields, a u8
// status count and repeated {u8 status_index, i32 status_value} tuples.
bool BuildHardcoreStatueNotification(PacketGuard& destination,
                                    const HardcoreStatueEntry* entries,
                                    size_t entry_count) {
    size_t expected_body_size = 0u;
    if (!CalculateStatueBodySize(entries, entry_count, &expected_body_size)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    bool built =
        candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_HARDCORE_STATUE) == 1 &&
        candidate.put_byte(static_cast<int>(entry_count)) == 1;

    for (size_t index = 0u; built && index < entry_count; ++index) {
        const HardcoreStatueEntry& entry = entries[index];
        built = PutLengthPrefixedString(candidate, entry.character_name) &&
                candidate.put_byte(entry.record_value_0) == 1 &&
                candidate.put_byte(entry.record_value_1) == 1 &&
                candidate.put_byte(entry.packed_job_growth) == 1 &&
                candidate.put_byte(
                    static_cast<int>(entry.status_entry_count)) == 1;
        for (size_t status = 0u;
             built && status < entry.status_entry_count;
             ++status) {
            built = candidate.put_byte(entry.status_entries[status].index) ==
                        1 &&
                    candidate.put_int(entry.status_entries[status].value) ==
                        1;
        }
    }

    return built && FinalizeAndCommit(
                        destination, candidate, expected_body_size);
}

}  // namespace hardcore_character_protocol
