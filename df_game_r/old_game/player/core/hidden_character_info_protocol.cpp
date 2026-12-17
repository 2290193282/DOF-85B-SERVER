#include "old_game/player/core/hidden_character_info_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace hidden_character_info_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kSuccessFixedBodySize = 2,
    kFailureBodySize = 2,
    kEntryFixedBodySize = 8,
};

static_assert(ENUM_CMDPACKET_CHARAC_VIEW_HIDDEN_CHARAC_INFO == 646,
              "hidden-character-info command id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool IsValidString(const EncodedStringView& value) {
    if (value.length > kMaximumEncodedCharacterNameLength ||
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

bool CalculateSuccessBodySize(const HiddenCharacterInfoEntry* entries,
                              size_t entry_count,
                              size_t* body_size) {
    if (!body_size || entry_count > kMaximumHiddenCharacterCount ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    size_t calculated = kSuccessFixedBodySize;
    for (size_t index = 0u; index < entry_count; ++index) {
        const HiddenCharacterInfoEntry& entry = entries[index];
        if (!IsValidString(entry.character_name)) {
            return false;
        }
        const size_t entry_size =
            kEntryFixedBodySize + entry.character_name.length;
        if (entry_size > MaximumBodySize() - calculated) {
            return false;
        }
        calculated += entry_size;
    }
    *body_size = calculated;
    return true;
}

bool PutLengthPrefixedString(PacketGuard& packet,
                             const EncodedStringView& value) {
    if (packet.put_int(static_cast<int>(value.length)) != 1) {
        return false;
    }
    return value.length == 0u ||
           packet.put_str(value.data, static_cast<int>(value.length)) == 1;
}

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       size_t expected_body_size) {
    if (!destination.get() || !candidate.get() ||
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

}  // namespace

bool ReadHiddenCharacterInfoRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

bool BuildHiddenCharacterInfoSuccessResponse(
    PacketGuard& destination,
    const HiddenCharacterInfoEntry* entries,
    size_t entry_count) {
    size_t expected_body_size = 0u;
    if (!CalculateSuccessBodySize(entries, entry_count,
                                  &expected_body_size)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    bool built =
        candidate.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_CHARAC_VIEW_HIDDEN_CHARAC_INFO) == 1 &&
        candidate.put_byte(1) == 1 &&
        candidate.put_byte(static_cast<int>(entry_count)) == 1;

    for (size_t index = 0u; built && index < entry_count; ++index) {
        const HiddenCharacterInfoEntry& entry = entries[index];
        built = candidate.put_short(entry.character_slot_index) == 1 &&
                PutLengthPrefixedString(candidate, entry.character_name) &&
                candidate.put_byte(entry.character_level) == 1 &&
                candidate.put_byte(entry.packed_job_growth) == 1;
    }

    return built &&
           FinalizeAndCommit(destination, candidate, expected_body_size);
}

bool BuildHiddenCharacterInfoFailureResponse(PacketGuard& destination,
                                             uint8_t error_code) {
    if (error_code == 0u) {
        return false;
    }
    std::unique_ptr<PacketBuf> candidate_storage(
        new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_CHARAC_VIEW_HIDDEN_CHARAC_INFO) != 1 ||
        candidate.put_byte(0) != 1 ||
        candidate.put_byte(error_code) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, kFailureBodySize);
}

}  // namespace hidden_character_info_protocol
