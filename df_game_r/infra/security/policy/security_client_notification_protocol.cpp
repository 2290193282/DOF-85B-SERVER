#include "infra/security/policy/security_client_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace security_notification {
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

// CLIENT_IDA_EVIDENCE: registered NOTI381 handler 0x00B42050 reads u8, u16,
// then exactly count * {u16, i32, i32}; the loop exits without another read.
bool BuildSecurityRewardNotification(PacketGuard& destination,
                                     uint8_t reward_type,
                                     const SecurityRewardRecord* records,
                                     size_t record_count) {
    if (!destination.get() || record_count > 0xffffu ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SECURITY_REWARD) != 1 ||
        scratch.put_byte(static_cast<int>(reward_type)) != 1 ||
        scratch.put_short(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_short(static_cast<int>(records[index].inventory_slot)) !=
                1 ||
            scratch.put_int(records[index].item_template_id) != 1 ||
            scratch.put_int(records[index].item_count) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI740 handler 0x00B60B40 reads two u8
// values followed by Packet_ReadLengthPrefixedStringToWide.  Its helper at
// 0x01E5E950 consumes u32 byte length plus the exact encoded byte sequence.
bool BuildInspectionNoticeNotification(PacketGuard& destination,
                                       uint8_t inspection_mode,
                                       uint8_t notice_kind,
                                       const char* encoded_text,
                                       size_t encoded_text_length) {
    if (!destination.get() || encoded_text_length > INT_MAX ||
        (encoded_text_length != 0u && !encoded_text)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_INSPECTION_NOTICE) != 1 ||
        scratch.put_byte(static_cast<int>(inspection_mode)) != 1 ||
        scratch.put_byte(static_cast<int>(notice_kind)) != 1 ||
        scratch.put_int(static_cast<int>(encoded_text_length)) != 1 ||
        (encoded_text_length != 0u &&
         scratch.put_binary(encoded_text,
                            static_cast<int>(encoded_text_length)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace security_notification
