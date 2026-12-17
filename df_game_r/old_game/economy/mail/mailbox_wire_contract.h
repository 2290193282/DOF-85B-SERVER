#ifndef OLDSRV_OLD_GAME_ECONOMY_MAIL_MAILBOX_WIRE_CONTRACT_H_
#define OLDSRV_OLD_GAME_ECONOMY_MAIL_MAILBOX_WIRE_CONTRACT_H_

#include <cstring>
#include <stdint.h>

namespace mailbox_wire {

enum RequestReadStatus {
    kRequestReadSuccess = 0,
    kRequestReadReceiverNameLength,
    kRequestReadReceiverName,
    kRequestReadAttachment,
    kRequestReadContentsLength,
    kRequestReadContents,
    kRequestReadTrailingWord,
    kRequestReadTrailingBytes,
    kRequestReadMailIndex
};

// This header is the single owner of the target CMD94/95/96 request wire.
// PacketBuf and the focused fixture both satisfy this narrow reader concept;
// production and validation therefore cannot silently drift into two models.
template <typename Reader, typename Request>
RequestReadStatus ReadMailboxSendRequest(Reader& packet, Request& request) {
    if (packet.get_int(request.receiver_name_length) != 1) {
        return kRequestReadReceiverNameLength;
    }
    if (request.receiver_name_length >= sizeof(request.receiver_name)) {
        return kRequestReadReceiverNameLength;
    }
    std::memset(request.receiver_name, 0, sizeof(request.receiver_name));
    if (packet.get_str(request.receiver_name,
                       sizeof(request.receiver_name),
                       request.receiver_name_length) != 1 ||
        std::strlen(request.receiver_name) != request.receiver_name_length) {
        // PacketBuf::get_str stops at an embedded NUL.  Reject it explicitly
        // so bytes after the NUL cannot be reinterpreted as money/attachment.
        return kRequestReadReceiverName;
    }
    if (packet.get_int(request.money) != 1 ||
        packet.get_byte(request.inventory_type) != 1 ||
        packet.get_short(request.inventory_slot) != 1 ||
        packet.get_int(request.item_id) != 1 ||
        packet.get_int(request.item_add_info) != 1) {
        return kRequestReadAttachment;
    }

    request.contents_length = 0u;
    request.unknown_32 = 0u;
    std::memset(request.contents, 0, sizeof(request.contents));
    if (packet.get_int(request.contents_length) != 1) {
        return kRequestReadContentsLength;
    }
    if (request.contents_length >= sizeof(request.contents)) {
        return kRequestReadContentsLength;
    }
    if (packet.get_str(request.contents,
                       sizeof(request.contents),
                       request.contents_length) != 1 ||
        std::strlen(request.contents) != request.contents_length) {
        return kRequestReadContents;
    }
    if (packet.get_int(request.unknown_32) != 1) {
        return kRequestReadTrailingWord;
    }
    return packet.is_business_read_complete() ? kRequestReadSuccess
                                              : kRequestReadTrailingBytes;
}

template <typename Reader, typename Request>
RequestReadStatus ReadMailboxExtractRequest(Reader& packet,
                                            Request& request) {
    if (packet.get_int(request.mail_index) != 1) {
        return kRequestReadMailIndex;
    }
    // CMD95 owns only the u32 mail index.  Validate but do not consume the CN
    // command envelope's block padding.
    return packet.is_business_read_complete() ? kRequestReadSuccess
                                              : kRequestReadTrailingBytes;
}

template <typename Reader>
RequestReadStatus ReadMailboxOpenRequest(Reader& packet) {
    return packet.is_business_read_complete() ? kRequestReadSuccess
                                              : kRequestReadTrailingBytes;
}

// CMD94 command responses always begin with the common success byte.  The
// successful body ends there; only the failure body adds its u8 error code.
template <typename Writer>
bool PutMailboxSendResult(Writer& packet, unsigned char error_code) {
    if (error_code == 0u) {
        return packet.put_byte(1) == 1;
    }
    return packet.put_byte(0) == 1 && packet.put_byte(error_code) == 1;
}

// The common command envelope is part of each response contract.  Success
// carries the command-specific value; failure ends immediately after one u8
// error code.  Keeping these writers here makes both production and the x86
// fixture exercise the same exact-tail model.
template <typename Writer>
bool PutMailboxExtractResult(Writer& packet,
                             unsigned char error_code,
                             uint32_t mail_index) {
    if (error_code != 0u) {
        return packet.put_byte(0) == 1 &&
               packet.put_byte(error_code) == 1;
    }
    return packet.put_byte(1) == 1 &&
           packet.put_int(static_cast<int32_t>(mail_index)) == 1;
}

template <typename Writer>
bool PutMailboxOpenResult(Writer& packet,
                          unsigned char error_code,
                          int not_loaded_mail_count) {
    if (error_code != 0u) {
        return packet.put_byte(0) == 1 &&
               packet.put_byte(error_code) == 1;
    }
    if (not_loaded_mail_count < 0 || not_loaded_mail_count > 0xffff) {
        return false;
    }
    return packet.put_byte(1) == 1 &&
           packet.put_short(not_loaded_mail_count) == 1;
}

}  // namespace mailbox_wire

#endif  // OLDSRV_OLD_GAME_ECONOMY_MAIL_MAILBOX_WIRE_CONTRACT_H_
