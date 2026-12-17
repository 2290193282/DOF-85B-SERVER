#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_CHAT_MESSAGE_WIRE_CONTRACT_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_CHAT_MESSAGE_WIRE_CONTRACT_H_

#include <stddef.h>
#include <stdint.h>

#include <cstring>

namespace chat_message_wire {

enum {
    kMessageCapacity = 256,
    kTargetNameCapacity = 30,
    kMaximumHyperlinkCount = 3,
    kLegacyHyperlinkRecordBytes = 104,
    kClientHyperlinkRecordBytes = 120,
    kClientHyperlinkExtensionBytes =
        kClientHyperlinkRecordBytes - kLegacyHyperlinkRecordBytes,
};

struct SendMessageRequest {
    uint8_t chat_type;
    uint16_t item_space;
    uint32_t item_position;
    int32_t message_length;
    char message[kMessageCapacity];
    int32_t target_name_length;
    char target_name[kTargetNameCapacity];
    uint8_t sender_marker;
    bool has_target_name;
    bool has_sender_marker;
};

enum RequestReadStatus {
    kRequestReadSuccess = 0,
    kRequestReadChatType,
    kRequestReadItemSpace,
    kRequestReadItemPosition,
    kRequestReadMessageLength,
    kRequestReadMessage,
    kRequestReadTargetNameLength,
    kRequestReadTargetName,
    kRequestReadSenderMarker,
    kRequestReadHyperlinkCount,
    kRequestReadHyperlinkRecord,
    kRequestReadTrailingBytes,
};

inline bool IsValidHyperlinkCount(uint8_t count) {
    return count > 0u && count <= kMaximumHyperlinkCount;
}

// Inter-service hyperlink replies keep three fixed 104-byte record slots and
// terminate at message + the encoded u8 message length.  Validate the complete
// variable frame before a receiver constructs or sends any client packet.
inline bool ValidateInterHyperlinkReplyFrame(
    const void* payload,
    int payload_size,
    size_t hyperlink_count_offset,
    size_t sender_name_offset,
    size_t sender_name_capacity,
    size_t message_length_offset,
    size_t message_offset) {
    if (payload == 0 || payload_size < 0 ||
        hyperlink_count_offset >= message_offset ||
        message_length_offset >= message_offset ||
        sender_name_offset > message_offset ||
        sender_name_capacity > message_offset - sender_name_offset ||
        static_cast<size_t>(payload_size) < message_offset) {
        return false;
    }

    const uint8_t* const bytes = static_cast<const uint8_t*>(payload);
    if (!IsValidHyperlinkCount(bytes[hyperlink_count_offset]) ||
        std::memchr(bytes + sender_name_offset, 0, sender_name_capacity) == 0) {
        return false;
    }

    const size_t expected_size =
        message_offset + static_cast<size_t>(bytes[message_length_offset]);
    return static_cast<size_t>(payload_size) == expected_size;
}

template <typename Reader>
RequestReadStatus ReadSendMessageRequest(Reader& packet,
                                         SendMessageRequest& request) {
    request.chat_type = 0;
    request.item_space = 0;
    request.item_position = 0;
    request.message_length = 0;
    request.target_name_length = 0;
    request.sender_marker = 0;
    request.has_target_name = false;
    request.has_sender_marker = false;
    std::memset(request.message, 0, sizeof(request.message));
    std::memset(request.target_name, 0, sizeof(request.target_name));

    if (packet.get_byte(request.chat_type) != 1) {
        return kRequestReadChatType;
    }
    if (packet.get_short(request.item_space) != 1) {
        return kRequestReadItemSpace;
    }
    if (packet.get_int(request.item_position) != 1) {
        return kRequestReadItemPosition;
    }
    if (packet.get_int(request.message_length) != 1 ||
        request.message_length < 0 ||
        request.message_length >= static_cast<int32_t>(sizeof(request.message))) {
        return kRequestReadMessageLength;
    }
    if (packet.get_str(request.message,
                       static_cast<int>(sizeof(request.message)),
                       request.message_length) != 1 ||
        std::strlen(request.message) !=
            static_cast<size_t>(request.message_length)) {
        return kRequestReadMessage;
    }

    // DNF12 has both registered SEND_MESSAGE writer forms.  The chat-window
    // writer ends after the message (or an optional direct-target dstr), while
    // the legacy channel writers append targetName:dstr + senderMarker:u8.
    // Accept only those exact ends; do not let arbitrary trailing bytes flow
    // into the chat state machine.
    if (packet.is_business_read_complete()) {
        return request.chat_type == 1u || request.chat_type == 7u
                   ? kRequestReadTargetNameLength
                   : kRequestReadSuccess;
    }
    if (packet.get_int(request.target_name_length) != 1 ||
        request.target_name_length < 0 ||
        request.target_name_length >=
            static_cast<int32_t>(sizeof(request.target_name))) {
        return kRequestReadTargetNameLength;
    }
    if (packet.get_str(request.target_name,
                       static_cast<int>(sizeof(request.target_name)),
                       request.target_name_length) != 1 ||
        std::strlen(request.target_name) !=
            static_cast<size_t>(request.target_name_length)) {
        return kRequestReadTargetName;
    }
    request.has_target_name = true;
    if (packet.is_business_read_complete()) {
        return request.chat_type == 1u || request.chat_type == 7u
                   ? kRequestReadSuccess
                   : kRequestReadSenderMarker;
    }
    if (packet.get_byte(request.sender_marker) != 1) {
        return kRequestReadSenderMarker;
    }
    request.has_sender_marker = true;
    return packet.is_business_read_complete() ? kRequestReadSuccess
                                              : kRequestReadTrailingBytes;
}

template <typename Reader, typename Request>
RequestReadStatus ReadItemHyperlinkMessageRequest(Reader& packet,
                                                  Request& request) {
    request.chat_type = 0;
    request.item_space = 0;
    request.item_position = 0;
    request.message_length = 0;
    request.target_name_length = 0;
    request.hyperlink_count = 0;
    std::memset(request.message, 0, sizeof(request.message));
    std::memset(request.target_name, 0, sizeof(request.target_name));
    std::memset(request.hyperlinks, 0, sizeof(request.hyperlinks));

    if (packet.get_byte(request.chat_type) != 1) {
        return kRequestReadChatType;
    }
    if (packet.get_short(request.item_space) != 1) {
        return kRequestReadItemSpace;
    }
    if (packet.get_int(request.item_position) != 1) {
        return kRequestReadItemPosition;
    }
    if (packet.get_int(request.message_length) != 1 ||
        request.message_length < 0 ||
        request.message_length >= static_cast<int32_t>(sizeof(request.message))) {
        return kRequestReadMessageLength;
    }
    if (packet.get_str(request.message,
                       static_cast<int>(sizeof(request.message)),
                       request.message_length) != 1 ||
        std::strlen(request.message) !=
            static_cast<size_t>(request.message_length)) {
        return kRequestReadMessage;
    }

    // The DNF12 CMD425 writer appends targetName only for chat types 1 and 7;
    // unlike the 0828 writer it does not append senderMarker.
    if (request.chat_type == 1u || request.chat_type == 7u) {
        if (packet.get_int(request.target_name_length) != 1 ||
            request.target_name_length < 0 ||
            request.target_name_length >=
                static_cast<int32_t>(sizeof(request.target_name))) {
            return kRequestReadTargetNameLength;
        }
        if (packet.get_str(request.target_name,
                           static_cast<int>(sizeof(request.target_name)),
                           request.target_name_length) != 1 ||
            std::strlen(request.target_name) !=
                static_cast<size_t>(request.target_name_length)) {
            return kRequestReadTargetName;
        }
    }

    if (packet.get_byte(request.hyperlink_count) != 1 ||
        !IsValidHyperlinkCount(request.hyperlink_count)) {
        return kRequestReadHyperlinkCount;
    }
    for (uint8_t index = 0; index < request.hyperlink_count; ++index) {
        if (packet.get_binary(
                reinterpret_cast<char*>(request.hyperlinks[index]),
                kClientHyperlinkRecordBytes) != 1) {
            return kRequestReadHyperlinkRecord;
        }
    }
    return packet.is_business_read_complete() ? kRequestReadSuccess
                                              : kRequestReadTrailingBytes;
}

// Monitor/community service packets remain the proven 0828 104-byte ABI.
// When one is projected to a DNF12 client, preserve that prefix and append a
// zeroed target-only extension so the following fields stay aligned.
template <typename Writer>
bool PutLegacyHyperlinkRecordAsClientRecord(
    Writer& packet,
    const uint8_t* legacy_record) {
    static const char kZeroExtension[kClientHyperlinkExtensionBytes] = {};
    return legacy_record != 0 &&
           packet.put_binary(reinterpret_cast<const char*>(legacy_record),
                             kLegacyHyperlinkRecordBytes) == 1 &&
           packet.put_binary(kZeroExtension,
                             kClientHyperlinkExtensionBytes) == 1;
}

inline bool CopyClientHyperlinkRecordsToLegacy(
    uint8_t (&legacy_records)[kMaximumHyperlinkCount]
                             [kLegacyHyperlinkRecordBytes],
    const uint8_t (&client_records)[kMaximumHyperlinkCount]
                                    [kClientHyperlinkRecordBytes],
    uint8_t count) {
    if (!IsValidHyperlinkCount(count)) {
        return false;
    }
    std::memset(legacy_records, 0, sizeof(legacy_records));
    for (uint8_t index = 0; index < count; ++index) {
        std::memcpy(legacy_records[index],
                    client_records[index],
                    kLegacyHyperlinkRecordBytes);
    }
    return true;
}

}  // namespace chat_message_wire

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_CHAT_MESSAGE_WIRE_CONTRACT_H_
