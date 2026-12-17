#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_HUMAN_CERTIFY_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_HUMAN_CERTIFY_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace human_certify {

enum {
    kMaximumPaletteBlobBytes = 64,
    kMaximumPackedImageBlobBytes = 19224,
    kUnavailableError = 1,
};

// DNF12 NOTI125 exact packet-specific body:
//   u8 challenge_symbol_count
//   u32 palette_blob_size; u8 palette_blob[palette_blob_size]
//   u32 packed_image_blob_size; u8 packed_image_blob[packed_image_blob_size]
//   u8 high_risk_flag
//   u16 verification_first
//   u8 verification_shift_count
//   u16 verification_second
//   u8 failure_count
//
// The builder only restores the client-proven transport contract.  A caller
// must still own the authoritative challenge answer and both image blobs.
bool BuildChallengeRequestNotification(
    PacketGuard& destination,
    uint8_t challenge_symbol_count,
    const uint8_t* palette_blob,
    size_t palette_blob_size,
    const uint8_t* packed_image_blob,
    size_t packed_image_blob_size,
    uint8_t high_risk_flag,
    uint16_t verification_first,
    uint8_t verification_shift_count,
    uint16_t verification_second,
    uint8_t failure_count);

// DNF12 CMD142 registered response handler consumes no command-specific tail.
// This is the complete common failure envelope used while the authoritative
// challenge context/verifier is unavailable.
bool BuildReplyFailureResponse(PacketGuard& destination,
                               uint8_t error_code);

}  // namespace human_certify

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_HUMAN_CERTIFY_PROTOCOL_H_
