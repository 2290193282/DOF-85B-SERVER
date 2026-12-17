#include "old_game/progression/career/job_level_decision_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace job_level_decision_protocol {
namespace {

enum {
    kCommonSuccessBodySize = 1,
    kCommonFailureBodySize = 2,
    kJobLevelDecisionSelectRequestBodySize = 20,
    kJobLevelDecisionChangeRequestBodySize = 24,
    kJobLevelDecisionSelectResponseBodySize = 40,
    kJobLevelDecisionInfoResponseBodySize = 12,
};

static_assert(ENUM_CMDPACKET_JOB_LEVEL_DECISION_SELECT == 885,
              "job-level-decision-select command id changed");
static_assert(ENUM_CMDPACKET_JOB_LEVEL_DECISION_INFO == 886,
              "job-level-decision-info command id changed");
static_assert(ENUM_CMDPACKET_JOB_LEVEL_DECISION_CHANGE == 887,
              "job-level-decision-change command id changed");
static_assert(ENUM_NOTIPACKET_JOB_LEVEL_DECISION == 886,
              "job-level-decision notification id changed");

static_assert(
    sizeof(JobLevelDecisionSelectRequest) ==
        kJobLevelDecisionSelectRequestBodySize,
    "CMD885 request structure must retain the clean-client wire size");
static_assert(
    sizeof(JobLevelDecisionChangeRequest) ==
        kJobLevelDecisionChangeRequestBodySize,
    "CMD887 request structure must retain the clean-client wire size");
static_assert(
    sizeof(JobLevelDecisionSelectResponse) ==
        kJobLevelDecisionSelectResponseBodySize,
    "CMD885 response structure must retain the clean-client wire size");
static_assert(
    sizeof(JobLevelDecisionInfoResponse) ==
        kJobLevelDecisionInfoResponseBodySize,
    "CMD886 response structure must retain the clean-client wire size");
static_assert(
    sizeof(JobLevelDecisionChangeResponse) ==
        kJobLevelDecisionChangeResponseBodySize,
    "CMD887 response structure must retain the clean-client wire size");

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

bool BuildFailureResponse(PacketGuard& destination,
                          int command_id,
                          uint8_t error_code) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        candidate.put_byte(0) != 1 ||
        candidate.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, kCommonFailureBodySize);
}

bool BeginSuccessResponse(PacketGuard& candidate, int command_id) {
    return candidate.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1 &&
           candidate.put_byte(1) == 1;
}

bool PutOpaqueBytes(PacketGuard& candidate,
                    const uint8_t* bytes,
                    int byte_count) {
    return bytes != 0 && byte_count > 0 &&
           candidate.put_binary(reinterpret_cast<const char*>(bytes),
                                byte_count) == 1;
}

}  // namespace

bool IsClientSelectableJobLevel(int32_t selected_job_level) {
    return selected_job_level == 21 || selected_job_level == 31 ||
           selected_job_level == 41 || selected_job_level == 51 ||
           selected_job_level == 61;
}

// CLIENT_IDA_EVIDENCE: Client_SendJobLevelDecisionSelectRequest @0x00960200
// begins CMD885 and writes exactly 20 bytes at 0x0096023E.
bool ReadJobLevelDecisionSelectRequest(
    PacketBuf& source,
    JobLevelDecisionSelectRequest* request) {
    if (!request ||
        source.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    PacketCursorRollback cursor(source);
    JobLevelDecisionSelectRequest parsed = {};
    int selected_job_level = 0;
    if (source.get_binary(
            reinterpret_cast<char*>(parsed.opaque_prefix),
            kJobLevelDecisionOpaqueRequestPrefixSize) != 1 ||
        source.get_int(selected_job_level) != 1 ||
        !source.is_business_read_complete() ||
        !IsClientSelectableJobLevel(selected_job_level)) {
        return false;
    }

    parsed.selected_job_level = selected_job_level;
    *request = parsed;
    cursor.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: Client_SendJobLevelDecisionInfoRequest @0x009601E0
// begins CMD886 and immediately finalizes it without a packet-specific body.
bool ReadJobLevelDecisionInfoRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: Client_SendJobLevelDecisionChangeRequest @0x00960270
// begins CMD887 and writes exactly 24 bytes at 0x009602D0.
bool ReadJobLevelDecisionChangeRequest(
    PacketBuf& source,
    JobLevelDecisionChangeRequest* request) {
    if (!request ||
        source.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    PacketCursorRollback cursor(source);
    JobLevelDecisionChangeRequest parsed = {};
    int selected_job_level = 0;
    unsigned short inventory_item_index = 0u;
    if (source.get_binary(
            reinterpret_cast<char*>(parsed.opaque_prefix),
            kJobLevelDecisionOpaqueRequestPrefixSize) != 1 ||
        source.get_int(selected_job_level) != 1 ||
        source.get_short(inventory_item_index) != 1 ||
        source.get_binary(
            reinterpret_cast<char*>(parsed.opaque_tail),
            kJobLevelDecisionChangeOpaqueTailSize) != 1 ||
        !source.is_business_read_complete() ||
        !IsClientSelectableJobLevel(selected_job_level) ||
        // The clean client proves this domain: item lookup at 0x009602A9 is
        // followed by test eax,eax / jle at 0x009602AE/0x009602B0, and the
        // u16 write at 0x009602C0 is reachable only for an index greater than
        // zero.  This is a wire-sender constraint, not a guessed slot rule.
        inventory_item_index == 0u) {
        return false;
    }

    parsed.selected_job_level = selected_job_level;
    parsed.inventory_item_index = inventory_item_index;
    *request = parsed;
    cursor.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: Client_HandleJobLevelDecisionSelectResponse
// @0x00961DE0 reads a 40-byte packet-specific body after common success.
bool BuildJobLevelDecisionSelectSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionSelectResponse& response) {
    // 0x00961E38 proves only the status==0 branch.  The clean client does not
    // impose a closed status range, so nonzero values remain wire-opaque.
    if (response.status == 0u &&
        !IsClientSelectableJobLevel(response.selected_job_level)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (!BeginSuccessResponse(
            candidate, ENUM_CMDPACKET_JOB_LEVEL_DECISION_SELECT) ||
        candidate.put_int(static_cast<int>(response.opaque_word_0)) != 1 ||
        candidate.put_int(static_cast<int>(response.status)) != 1 ||
        candidate.put_int(response.selected_job_level) != 1 ||
        !PutOpaqueBytes(
            candidate,
            response.opaque_tail,
            kJobLevelDecisionSelectResponseOpaqueTailSize)) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        kCommonSuccessBodySize + kJobLevelDecisionSelectResponseBodySize);
}

bool BuildJobLevelDecisionSelectFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    return BuildFailureResponse(
        destination, ENUM_CMDPACKET_JOB_LEVEL_DECISION_SELECT, error_code);
}

// CLIENT_IDA_EVIDENCE: Client_HandleJobLevelDecisionInfoResponse @0x00961EB0
// reads a 12-byte packet-specific body after common success.
bool BuildJobLevelDecisionInfoSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionInfoResponse& response) {
    // 0x00961F06 branches on status==0; 0x00961F78 separately consumes the
    // status==1 path.  No writer-side range restriction is inferred.
    if (response.status == 0u &&
        !IsClientSelectableJobLevel(response.selected_job_level)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (!BeginSuccessResponse(
            candidate, ENUM_CMDPACKET_JOB_LEVEL_DECISION_INFO) ||
        candidate.put_int(static_cast<int>(response.opaque_word_0)) != 1 ||
        candidate.put_int(static_cast<int>(response.status)) != 1 ||
        candidate.put_int(response.selected_job_level) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        kCommonSuccessBodySize + kJobLevelDecisionInfoResponseBodySize);
}

bool BuildJobLevelDecisionInfoFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    return BuildFailureResponse(
        destination, ENUM_CMDPACKET_JOB_LEVEL_DECISION_INFO, error_code);
}

// CLIENT_IDA_EVIDENCE: Client_HandleJobLevelDecisionChangeResponse
// @0x00960300 reads a 12-byte packet-specific body after common success and
// deliberately does not inspect it.
bool BuildJobLevelDecisionChangeSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionChangeResponse& response) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (!BeginSuccessResponse(
            candidate, ENUM_CMDPACKET_JOB_LEVEL_DECISION_CHANGE) ||
        !PutOpaqueBytes(
            candidate,
            response.opaque_body,
            kJobLevelDecisionChangeResponseBodySize)) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        kCommonSuccessBodySize + kJobLevelDecisionChangeResponseBodySize);
}

bool BuildJobLevelDecisionChangeFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    return BuildFailureResponse(
        destination, ENUM_CMDPACKET_JOB_LEVEL_DECISION_CHANGE, error_code);
}

// CLIENT_IDA_EVIDENCE: Client_HandleJobLevelDecisionNotification @0x00960150
// reads exactly one byte at 0x0096015E.
bool BuildJobLevelDecisionNotification(
    PacketGuard& destination,
    uint8_t enabled) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_JOB_LEVEL_DECISION) != 1 ||
        candidate.put_byte(static_cast<int>(enabled)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, 1);
}

}  // namespace job_level_decision_protocol
