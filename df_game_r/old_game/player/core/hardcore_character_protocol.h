#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace hardcore_character_protocol {

enum {
    kMaximumHardcoreCharacterListEntries = 255,
    kMaximumHardcoreStatueEntries = 3,
    kMaximumHardcoreStatusEntries = 11,
    kMaximumHardcoreStatusIndex = 10,
    kMaximumEncodedCharacterNameLength = 30,
    kMaximumEncodedSecondaryLabelLength = 29,
};

struct EncodedStringView {
    // Wire payload bytes only.  Embedded NUL is rejected because the restored
    // PacketBuf::put_str implementation stops at NUL before the promised size.
    const char* data;
    size_t length;
};

struct HardcoreCharacterStatusEntry {
    uint8_t index;
    int32_t value;
};

// The semantic meaning of the neutral record_value fields is intentionally
// not guessed.  The clean target client proves their order and width, while
// neither the 0828 restored source nor the 86JP reference contains the
// authoritative gameplay/DB owner that assigns them.
struct HardcoreCharacterListEntry {
    EncodedStringView character_name;
    uint8_t character_level;
    uint8_t hardcore_character_state;
    uint8_t packed_job_growth;
    int32_t record_value_0;
    int32_t record_value_1;
    EncodedStringView secondary_label;
    int32_t record_value_2;
    int32_t record_value_3;
    uint16_t record_value_4;
    uint8_t record_flag;
    const HardcoreCharacterStatusEntry* status_entries;
    size_t status_entry_count;
};

// NOTI580 uses a smaller display-only record than CMD648.  The three neutral
// u8 fields are kept in exact target-client wire order; their gameplay names
// stay deliberately unresolved until an authoritative owner is recovered.
struct HardcoreStatueEntry {
    EncodedStringView character_name;
    uint8_t record_value_0;
    uint8_t record_value_1;
    uint8_t packed_job_growth;
    const HardcoreCharacterStatusEntry* status_entries;
    size_t status_entry_count;
};

// CMD647 and CMD648 requests have no packet-specific body.  These readers
// accept only an exact tail and also reject a source already in error.
bool ReadRebirthHardcoreCharacterRequest(PacketBuf& source);
bool ReadHardcoreCharacterListRequest(PacketBuf& source);

// CMD647 has only the common command-response envelope.  No rebirth mutation
// dispatcher is exposed until an authoritative character/DB owner is found.
bool BuildRebirthHardcoreCharacterSuccessResponse(PacketGuard& destination);
bool BuildRebirthHardcoreCharacterFailureResponse(PacketGuard& destination,
                                                  uint8_t error_code);

// CMD648 success carries the target-specific variable-length list.  These
// are wire writers only: collection of authoritative records remains closed.
bool BuildHardcoreCharacterListSuccessResponse(
    PacketGuard& destination,
    const HardcoreCharacterListEntry* entries,
    size_t entry_count);
bool BuildHardcoreCharacterListFailureResponse(PacketGuard& destination,
                                               uint8_t error_code);

// NOTI572 carries one raw u8.  The target client treats zero as false and any
// nonzero value as true; no lifecycle policy is inferred by this codec.
bool BuildCreatableHardcoreCharacterNotification(
    PacketGuard& destination,
    uint8_t creatable_hardcore_character);

// NOTI580 carries at most three statue records.  This is a wire writer only:
// rank selection, persistence and lifecycle ownership remain fail-closed.
bool BuildHardcoreStatueNotification(PacketGuard& destination,
                                    const HardcoreStatueEntry* entries,
                                    size_t entry_count);

}  // namespace hardcore_character_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PROTOCOL_H_
