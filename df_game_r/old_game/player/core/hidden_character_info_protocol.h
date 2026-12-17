#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace hidden_character_info_protocol {

enum {
    kMaximumHiddenCharacterCount = 255,
    kMaximumEncodedCharacterNameLength = 29,
};

struct EncodedStringView {
    EncodedStringView() : data(0), length(0u) {}
    EncodedStringView(const char* value, size_t value_length)
        : data(value), length(value_length) {}

    const char* data;
    size_t length;
};

struct HiddenCharacterInfoEntry {
    uint16_t character_slot_index;
    EncodedStringView character_name;
    uint8_t character_level;
    uint8_t packed_job_growth;
};

// CLIENT_IDA_EVIDENCE: the CMD646 writers at 0x00AFF59A and 0x00B027AD
// begin the command and immediately finalize it; the C2S body is empty.
bool ReadHiddenCharacterInfoRequest(PacketBuf& source);

// CLIENT_IDA_EVIDENCE: Client_HandleHiddenCharacterInfoResponse @0x00B05920.
// Success body:
//   success:u8=1, count:u8,
//   repeated {slot_index:u16, name:DSTR, level:u8, packed_job_growth:u8}.
// The packed byte is decoded as job=(value&0x0f), growth=((value>>4)&0x07).
bool BuildHiddenCharacterInfoSuccessResponse(
    PacketGuard& destination,
    const HiddenCharacterInfoEntry* entries,
    size_t entry_count);

// The same target handler consumes only the common {success=0,error:u8}
// envelope on failure and clears its hidden-character snapshot.
bool BuildHiddenCharacterInfoFailureResponse(PacketGuard& destination,
                                             uint8_t error_code);

}  // namespace hidden_character_info_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PROTOCOL_H_
