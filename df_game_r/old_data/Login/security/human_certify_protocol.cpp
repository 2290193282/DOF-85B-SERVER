#include "old_data/Login/security/human_certify_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace human_certify {
namespace {

static_assert(ENUM_CMDPACKET_RPY_HUMAN_CERTIFY == 142,
              "DNF12 human-certify reply command id changed");
static_assert(ENUM_NOTIPACKET_REQ_HUMAN_CERTIFY == 125,
              "DNF12 human-certify request notification id changed");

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

bool IsValidBlob(const uint8_t* bytes, size_t size, size_t maximum) {
    return bytes && size != 0u && size <= maximum && size <= INT_MAX;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI125 consumer 0x00B44960 reads the
// fields below at 0x00B4499B..0x00B44A5B and performs no packet read after
// failure_count.  The two destination regions have capacities 64 and 19224.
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
    uint8_t failure_count) {
    if (!destination.get() || challenge_symbol_count == 0u ||
        !IsValidBlob(palette_blob, palette_blob_size,
                     static_cast<size_t>(kMaximumPaletteBlobBytes)) ||
        !IsValidBlob(packed_image_blob, packed_image_blob_size,
                     static_cast<size_t>(kMaximumPackedImageBlobBytes)) ||
        verification_shift_count > 15u) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_REQ_HUMAN_CERTIFY) != 1 ||
        scratch.put_byte(static_cast<int>(challenge_symbol_count)) != 1 ||
        scratch.put_int(static_cast<int>(palette_blob_size)) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(palette_blob),
                           static_cast<int>(palette_blob_size)) != 1 ||
        scratch.put_int(static_cast<int>(packed_image_blob_size)) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(packed_image_blob),
                           static_cast<int>(packed_image_blob_size)) != 1 ||
        scratch.put_byte(high_risk_flag ? 1 : 0) != 1 ||
        scratch.put_short(static_cast<int>(verification_first)) != 1 ||
        scratch.put_byte(static_cast<int>(verification_shift_count)) != 1 ||
        scratch.put_short(static_cast<int>(verification_second)) != 1 ||
        scratch.put_byte(static_cast<int>(failure_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered CMD142 response handler 0x00AFFB80 only
// inspects the common success flag and never calls Packet_Read*.
bool BuildReplyFailureResponse(PacketGuard& destination,
                               uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_RPY_HUMAN_CERTIFY) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace human_certify
