#include "old_game/social/guild/guild_board_open_protocol.h"

#include <limits.h>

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
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsEntryValid(const BoardEntry& entry) {
    return entry.can_delete <= 1u && entry.is_self <= 1u &&
           entry.author_name_length <= 29u && entry.text_length <= 119u &&
           (entry.author_name_length == 0u || entry.author_name_cp936 != 0) &&
           (entry.text_length == 0u || entry.text_cp936 != 0) &&
           entry.author_name_length <= static_cast<size_t>(INT_MAX) &&
           entry.text_length <= static_cast<size_t>(INT_MAX);
}

bool PutEntry(PacketGuard& packet, const BoardEntry& entry) {
    return packet.put_byte(static_cast<int>(entry.can_delete)) == 1 &&
           packet.put_byte(static_cast<int>(entry.author_job)) == 1 &&
           packet.put_byte(static_cast<int>(entry.is_self)) == 1 &&
           packet.put_int(static_cast<int>(entry.author_name_length)) == 1 &&
           (entry.author_name_length == 0u ||
            packet.put_str(entry.author_name_cp936,
                           static_cast<int>(entry.author_name_length)) == 1) &&
           packet.put_int(static_cast<int>(entry.board_index)) == 1 &&
           packet.put_int(static_cast<int>(entry.elapsed_seconds)) == 1 &&
           packet.put_int(static_cast<int>(entry.text_length)) == 1 &&
           (entry.text_length == 0u ||
            packet.put_str(entry.text_cp936,
                           static_cast<int>(entry.text_length)) == 1);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: target CMD340 senders at VA 0x01C4C37D and
// 0x01C4A5BA write respectively u8(0) and u8(1), then finalize immediately.
bool ReadOpenRequest(PacketBuf& packet, OpenRequestKind* request_kind) {
    if (!request_kind) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned char raw_kind = 0u;
    if (packet.get_byte(raw_kind) != 1 ||
        !packet.is_business_read_complete() ||
        raw_kind > static_cast<unsigned char>(OPEN_REQUEST_NEXT_PAGE)) {
        return false;
    }

    cursor.commit();
    *request_kind = static_cast<OpenRequestKind>(raw_kind);
    return true;
}

// CLIENT_IDA_EVIDENCE: registered CMD340 handler VA 0x00B1F880 tail-jumps
// to the shared list reader at VA 0x00B1E510. After the framework success
// byte, that reader consumes the fields emitted below and no further field.
bool BuildOpenSuccessResponse(PacketGuard& destination,
                              uint8_t total_count,
                              const BoardEntry* entries,
                              size_t entry_count) {
    if (!destination.get() || entry_count > UCHAR_MAX ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!IsEntryValid(entries[index])) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_OPEN_GUILD_BOARD) != 1 ||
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

bool BuildOpenFailureResponse(PacketGuard& destination, uint16_t error_code) {
    if (!destination.get() || error_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_OPEN_GUILD_BOARD) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace guild_board
}  // namespace oldsrv
