#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_CLASS_GROWTH_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_CLASS_GROWTH_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace class_growth_protocol {

enum {
    kHelpLevelUpOpaquePaddingSize = 3,
    kHelpGrowthOpaquePaddingSize = 3,
};

// CMD823 success carries one raw sixteen-byte object.  The clean client only
// consumes help_available and help_value.  Keep the remaining words and bytes
// explicit instead of assigning them an unsupported gameplay meaning.
struct HelpLevelUpResponsePayload {
    uint32_t opaque_word_0;
    uint32_t opaque_word_1;
    uint8_t help_available;
    uint8_t opaque_padding[kHelpLevelUpOpaquePaddingSize];
    int32_t help_value;
};

// NOTI848 is one exact eight-byte object.  The first word selects three client
// UI paths (zero, one, or another value); the second is displayed as signed.
struct EventChangeClassNotificationPayload {
    uint32_t state_code;
    int32_t display_value;
};

// NOTI849 uses a naturally aligned eight-byte object.  Only byte zero and the
// signed dword at offset four are consumed; bytes one through three are opaque.
struct HelpGrowthNotificationPayload {
    uint8_t enabled;
    uint8_t opaque_padding[kHelpGrowthOpaquePaddingSize];
    int32_t growth_value;
};

// Both target C2S commands have an exact empty packet-specific request body.
bool ReadHelpLevelUpRequest(PacketBuf& source);
bool ReadEventChangeClassRequest(PacketBuf& source);

bool BuildHelpLevelUpSuccessResponse(
    PacketGuard& destination,
    const HelpLevelUpResponsePayload& response);
bool BuildHelpLevelUpFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

// CMD864 registers a shared one-byte RET callback and therefore has no
// packet-specific response tail beyond the common success/error envelope.
bool BuildEventChangeClassSuccessResponse(PacketGuard& destination);
bool BuildEventChangeClassFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

bool BuildEventChangeClassNotification(
    PacketGuard& destination,
    const EventChangeClassNotificationPayload& notification);
bool BuildHelpGrowthNotification(
    PacketGuard& destination,
    const HelpGrowthNotificationPayload& notification);

// Publication boundary: the two NOTI builders are intentionally transport
// only.  The CHN PVF files and 2013 UI resources prove a client presentation
// schema, but the restored official framework has no matching importer,
// eligibility owner, durable claim/class-change transaction, or world-entry
// replay state.  Keep both notifications unproduced while CMD823/CMD864 return
// their exact failure envelopes.

// No job/class identifier is present in these four wire bodies.  Their future
// gameplay owner must use the repository's direct thirteen-job baseline and
// must not add an eleven- or twelve-job compatibility branch to this codec.

}  // namespace class_growth_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_CLASS_GROWTH_PROTOCOL_H_
