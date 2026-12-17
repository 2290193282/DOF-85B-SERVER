#include "old_game/world/broadcast/server_message_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace server_message_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kFixedBodySize = 2,
    kEntryFixedBodySize = 9,
    kMaximumEntryCount = 255,
    kMaximumEncodedStringLength = 255,
};

static_assert(ENUM_NOTIPACKET_SERVER_MESSAGE_INFO == 192,
              "server-message notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool ValidateEntries(const ServerMessageEntry* entries,
                     size_t entry_count,
                     size_t* body_size) {
    if (!body_size || entry_count > kMaximumEntryCount ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    size_t total = kFixedBodySize;
    for (size_t index = 0u; index < entry_count; ++index) {
        const ServerMessageEntry& entry = entries[index];
        if (entry.encoded_message_length > kMaximumEncodedStringLength ||
            entry.encoded_character_name_length >
                kMaximumEncodedStringLength ||
            (entry.encoded_message_length != 0u &&
             !entry.encoded_message) ||
            (entry.encoded_character_name_length != 0u &&
             !entry.encoded_character_name)) {
            return false;
        }
        const size_t variable = entry.encoded_message_length +
                                entry.encoded_character_name_length;
        if (total > MaximumBodySize() - kEntryFixedBodySize ||
            variable > MaximumBodySize() - total - kEntryFixedBodySize) {
            return false;
        }
        total += kEntryFixedBodySize + variable;
    }
    *body_size = total;
    return true;
}

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t body_size) {
    if (!candidate ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI192 handler VA 0x00B44E00 reads u8
// operation_flag and u8 entry_count, then each entry as u8 message_index,
// u32 message length + bytes, and u32 character-name length + bytes.
bool BuildServerMessageInfoNotification(PacketBuf& destination,
                                        uint8_t operation_flag,
                                        const ServerMessageEntry* entries,
                                        size_t entry_count) {
    size_t body_size = 0u;
    if (!ValidateEntries(entries, entry_count, &body_size)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_SERVER_MESSAGE_INFO) == 1 &&
        candidate->put_byte(static_cast<int>(operation_flag)) == 1 &&
        candidate->put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        const ServerMessageEntry& entry = entries[index];
        built = candidate->put_byte(
                    static_cast<int>(entry.message_index)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entry.encoded_message_length)) == 1;
        if (built && entry.encoded_message_length != 0u) {
            built = candidate->put_str(
                        entry.encoded_message,
                        static_cast<int>(entry.encoded_message_length)) == 1;
        }
        if (built) {
            built = candidate->put_int(static_cast<int>(
                        entry.encoded_character_name_length)) == 1;
        }
        if (built && entry.encoded_character_name_length != 0u) {
            built = candidate->put_str(
                        entry.encoded_character_name,
                        static_cast<int>(
                            entry.encoded_character_name_length)) == 1;
        }
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace server_message_notification_protocol
