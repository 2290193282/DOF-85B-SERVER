#include "old_game/activity/schedule/marble_dice_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace marble_dice {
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

bool BuildCommandSuccess(PacketGuard& destination, int packet_id) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, packet_id) != 1 ||
        scratch.put_byte(1) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildCommandFailure(PacketGuard& destination,
                         int packet_id,
                         uint16_t error_code) {
    if (!destination.get() || error_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, packet_id) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: target sender VA 0x0095D380 begins CMD880 at
// 0x0095D417 and calls the finalizer at 0x0095D428 without a body write.
bool ReadInfoRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: target sender VA 0x0095A450 begins CMD881, then at
// 0x0095A48A/0x0095A497 appends exactly 0x0E bytes from its local stack.
// Only the last byte has an initializing store in the complete function.
bool ReadThrowRequest(PacketBuf& packet, ThrowRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    char raw[MARBLE_DICE_THROW_REQUEST_SIZE];
    if (packet.get_binary(raw, MARBLE_DICE_THROW_REQUEST_SIZE) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    ThrowRequest decoded;
    memcpy(decoded.opaque_prefix, raw,
           MARBLE_DICE_THROW_OPAQUE_PREFIX_SIZE);
    decoded.scaled_ui_gauge = static_cast<uint8_t>(
        static_cast<unsigned char>(
            raw[MARBLE_DICE_THROW_OPAQUE_PREFIX_SIZE]));
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: target sender VA 0x0095A8A0 begins CMD882 at
// 0x0095A8DD and calls the finalizer at 0x0095A8EE without a body write.
bool ReadExitRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: registered CMD880 handler VA 0x0095C960 consumes
// the framework success flag and performs no packet-specific body read.
bool BuildInfoSuccessResponse(PacketGuard& destination) {
    return BuildCommandSuccess(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_INFO);
}

bool BuildInfoFailureResponse(PacketGuard& destination, uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_INFO,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered CMD881 handler VA 0x0095DFD0 consumes
// only the framework success/error bytes and has no packet-specific tail.
bool BuildThrowSuccessResponse(PacketGuard& destination) {
    return BuildCommandSuccess(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_THROW);
}

bool BuildThrowFailureResponse(PacketGuard& destination,
                               uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_THROW,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered CMD882 handler VA 0x0095A540 consumes
// the framework success flag and performs no packet-specific body read.
bool BuildExitSuccessResponse(PacketGuard& destination) {
    return BuildCommandSuccess(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_EXIT);
}

bool BuildExitFailureResponse(PacketGuard& destination, uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MARBLE_DICE_EXIT,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered NOTI869 handler VA 0x0095A4F0 contains
// no Packet_Read* operation; the notification body is empty.
bool BuildHeartRewardNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_MARBLE_DICE_HEART_REWARD) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace marble_dice
}  // namespace activity
