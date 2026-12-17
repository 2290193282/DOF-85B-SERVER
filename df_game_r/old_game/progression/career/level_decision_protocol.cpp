#include "old_game/progression/career/level_decision_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace level_decision_protocol {
namespace {

enum {
    kCommonSuccessBodySize = 1,
    kCommonFailureBodySize = 2,
};

static_assert(ENUM_CMDPACKET_LEVEL_DECISION == 875,
              "level-decision command id changed");
static_assert(sizeof(LevelDecisionRequest) ==
                  kLevelDecisionRequestBodySize,
              "CMD875 request must retain the clean-client wire size");
static_assert(sizeof(LevelDecisionResponse) ==
                  kLevelDecisionResponseBodySize,
              "CMD875 response must retain the clean-client wire size");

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

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       int expected_body_size) {
    if (!destination.get() || !candidate.get() || expected_body_size < 0 ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildCommonFailureResponse(PacketGuard& destination,
                                uint8_t error_code) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_LEVEL_DECISION) != 1 ||
        candidate.put_byte(0) != 1 ||
        candidate.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, kCommonFailureBodySize);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: LevelDecisionDialog_HandleEventAndSendRequest
// @0x00959F20 begins CMD875 at 0x0095A0E5 and writes exactly 0x18 bytes
// from level_decision_request_body at 0x0095A103.
bool ReadLevelDecisionRequest(PacketBuf& source,
                              LevelDecisionRequest* request) {
    if (!request ||
        source.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    PacketCursorRollback cursor(source);
    LevelDecisionRequest parsed = {};
    if (source.get_binary(
            reinterpret_cast<char*>(parsed.opaque_body),
            kLevelDecisionRequestBodySize) != 1 ||
        !source.is_business_read_complete()) {
        return false;
    }

    *request = parsed;
    cursor.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: HandleCmdLevelDecisionResponse @0x0095A320 reads
// exactly 0x0C bytes at 0x0095A365 when the common success flag is set.
bool BuildLevelDecisionSuccessResponse(
    PacketGuard& destination,
    const LevelDecisionResponse& response) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_LEVEL_DECISION) != 1 ||
        candidate.put_byte(1) != 1 ||
        candidate.put_binary(
            reinterpret_cast<const char*>(response.opaque_body),
            kLevelDecisionResponseBodySize) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        kCommonSuccessBodySize + kLevelDecisionResponseBodySize);
}

bool BuildLevelDecisionFailureResponse(PacketGuard& destination,
                                       uint8_t error_code) {
    return BuildCommonFailureResponse(destination, error_code);
}

}  // namespace level_decision_protocol
