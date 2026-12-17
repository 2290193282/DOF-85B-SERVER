#include "old_game/social/guild/guild_board_write_protocol.h"

#include <limits.h>
#include <cstring>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace oldsrv {
namespace guild_board {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool AddPacketSize(size_t addition, size_t* packet_size) {
    if (!packet_size || addition > static_cast<size_t>(SIZE_MAX) - *packet_size) {
        return false;
    }
    *packet_size += addition;
    return *packet_size <= static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT);
}

bool IsWriteEntryValid(const BoardEntry& entry) {
    return entry.can_delete <= 1u && entry.is_self <= 1u &&
           entry.author_name_length >= 1u &&
           entry.author_name_length <= 29u &&
           entry.text_length >= 1u && entry.text_length <= 119u &&
           entry.author_name_cp936 != 0 && entry.text_cp936 != 0 &&
           entry.author_name_length <= static_cast<size_t>(INT_MAX) &&
           entry.text_length <= static_cast<size_t>(INT_MAX);
}

bool PutEntry(PacketGuard& packet, const BoardEntry& entry) {
    return packet.put_byte(static_cast<int>(entry.can_delete)) == 1 &&
           packet.put_byte(static_cast<int>(entry.author_job)) == 1 &&
           packet.put_byte(static_cast<int>(entry.is_self)) == 1 &&
           packet.put_int(static_cast<int>(entry.author_name_length)) == 1 &&
           packet.put_binary(entry.author_name_cp936,
                             static_cast<int>(entry.author_name_length)) == 1 &&
           packet.put_int(static_cast<int>(entry.board_index)) == 1 &&
           packet.put_int(static_cast<int>(entry.elapsed_seconds)) == 1 &&
           packet.put_int(static_cast<int>(entry.text_length)) == 1 &&
           packet.put_binary(entry.text_cp936,
                             static_cast<int>(entry.text_length)) == 1;
}

}  // namespace

bool ReadWriteRequest(PacketBuf& packet,
                      char* text,
                      size_t text_capacity,
                      uint32_t* text_length) {
    if (!text || !text_length ||
        text_capacity <= static_cast<size_t>(kGuildBoardWriteTextMaximumBytes)) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned int local_length = 0u;
    char local_text[kGuildBoardWriteTextMaximumBytes + 1] = {0};
    if (packet.get_int(local_length) != 1 ||
        local_length < static_cast<unsigned int>(
                           kGuildBoardWriteTextMinimumBytes) ||
        local_length > static_cast<unsigned int>(
                           kGuildBoardWriteTextMaximumBytes) ||
        packet.get_binary(local_text, static_cast<int>(local_length)) != 1 ||
        std::memchr(local_text, 0, static_cast<size_t>(local_length)) != 0 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    std::memset(text, 0, text_capacity);
    std::memcpy(text, local_text, static_cast<size_t>(local_length));
    *text_length = static_cast<uint32_t>(local_length);
    cursor.commit();
    return true;
}

bool BuildWriteSuccessResponse(PacketGuard& destination,
                               uint8_t total_count,
                               const BoardEntry* entries,
                               size_t entry_count) {
    if (!destination.get() || entry_count > UCHAR_MAX ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    size_t packet_size = static_cast<size_t>(PacketBuf::PACKET_HEADER_SIZE);
    if (!AddPacketSize(3u, &packet_size)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!IsWriteEntryValid(entries[index]) ||
            !AddPacketSize(19u, &packet_size) ||
            !AddPacketSize(entries[index].author_name_length, &packet_size) ||
            !AddPacketSize(entries[index].text_length, &packet_size)) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_WRITE_ON_THE_GUILDBOARD) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<int>(total_count)) != 1 ||
        scratch.put_byte(static_cast<int>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!PutEntry(scratch, entries[index])) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildWriteFailureResponse(PacketGuard& destination,
                               uint16_t error_code) {
    if (!destination.get() || error_code == 0u || error_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_WRITE_ON_THE_GUILDBOARD) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace guild_board
}  // namespace oldsrv
