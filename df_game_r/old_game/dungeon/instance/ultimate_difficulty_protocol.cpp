#include "old_game/dungeon/instance/ultimate_difficulty_protocol.h"

#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace ultimate_difficulty {
namespace {

static_assert(ENUM_NOTIPACKET_ULTIMATE_DIFFICULTY_UI == 297,
              "ultimate-difficulty UI notification id changed");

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

bool HasOnlyPacketTerminator(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

bool IsSupportedDifficulty(uint8_t difficulty) {
    return difficulty == 1u || difficulty == 2u;
}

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

bool ReadSelectionRequest(PacketBuf& packet, SelectionRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char difficulty = 0u;
    if (packet.get_byte(difficulty) != 1 ||
        !IsSupportedDifficulty(static_cast<uint8_t>(difficulty)) ||
        !HasOnlyPacketTerminator(packet)) {
        return false;
    }

    request->difficulty = static_cast<uint8_t>(difficulty);
    cursor_rollback.Commit();
    return true;
}

bool AppendSelectionResultBody(InterfacePacketBuf& packet,
                               uint8_t difficulty) {
    return IsSupportedDifficulty(difficulty) &&
           packet.put_byte(static_cast<int>(difficulty)) == 1;
}

// CLIENT_IDA_EVIDENCE: HandleNotiUltimateDifficultyUi @ 0x00B67C60 reads
// u8 difficulty.  It stops immediately for nonzero values; only zero reads
// the u8 transition value and u16 transition delay tail.
bool BuildUiNotification(PacketGuard& destination,
                         uint8_t difficulty,
                         uint8_t transition_value,
                         uint16_t transition_delay) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ULTIMATE_DIFFICULTY_UI) != 1 ||
        scratch.put_byte(static_cast<int>(difficulty)) != 1 ||
        (difficulty == 0u &&
         (scratch.put_byte(static_cast<int>(transition_value)) != 1 ||
          scratch.put_short(static_cast<int>(transition_delay)) != 1))) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace ultimate_difficulty
