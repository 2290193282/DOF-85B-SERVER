#include "old_game/progression/quest/break_away_quest_check_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace break_away {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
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

}  // namespace

// CLIENT_IDA_EVIDENCE: the sole target-client CMD364 writer at 0x00A7D090
// calls Packet_BeginCommand(364), writes one byte at 0x00A7D0B8 and then
// immediately finalizes at 0x00A7D0BD.
bool ReadBreakAwayQuestCheckRequest(
    PacketBuf& packet,
    BreakAwayQuestCheckRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char accept_reward = 0u;
    if (packet.get_byte(accept_reward) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->accept_reward = static_cast<uint8_t>(accept_reward);
    cursor_rollback.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: the common response parser at 0x00FC77C5 reads u8
// is_success and, only when zero, u8 error_code.  Registered CMD364 handler
// 0x00B0DCE0 performs no packet read on either branch.
bool BuildBreakAwayQuestCheckResponse(PacketGuard& destination,
                                      bool is_success,
                                      uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_BREAK_AWAY_QUEST_CHECK) != 1 ||
        scratch.put_byte(is_success ? 1 : 0) != 1 ||
        (!is_success && scratch.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace break_away
