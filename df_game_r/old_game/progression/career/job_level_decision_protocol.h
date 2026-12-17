#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_JOB_LEVEL_DECISION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_JOB_LEVEL_DECISION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace job_level_decision_protocol {

enum {
    kJobLevelDecisionOpaqueRequestPrefixSize = 16,
    kJobLevelDecisionChangeOpaqueTailSize = 2,
    kJobLevelDecisionSelectResponseOpaqueTailSize = 28,
    kJobLevelDecisionChangeResponseBodySize = 12,
};

// The target client emits these sixteen bytes without initializing or
// interpreting them in the recovered sender.  Preserve the bytes exactly and
// do not assign a business meaning until an authoritative owner is recovered.
struct JobLevelDecisionSelectRequest {
    uint8_t opaque_prefix[kJobLevelDecisionOpaqueRequestPrefixSize];
    int32_t selected_job_level;
};

struct JobLevelDecisionChangeRequest {
    uint8_t opaque_prefix[kJobLevelDecisionOpaqueRequestPrefixSize];
    int32_t selected_job_level;
    uint16_t inventory_item_index;
    uint8_t opaque_tail[kJobLevelDecisionChangeOpaqueTailSize];
};

// CMD885 success body, excluding the common success byte.  The clean client
// proves status at +4 and selected_job_level at +8; it does not consume the
// first word or the final 28 bytes.
struct JobLevelDecisionSelectResponse {
    uint32_t opaque_word_0;
    uint32_t status;
    int32_t selected_job_level;
    uint8_t opaque_tail[kJobLevelDecisionSelectResponseOpaqueTailSize];
};

// CMD886 success body, excluding the common success byte.  The client branches
// on status values 0 and 1 and applies selected_job_level only for status 0.
struct JobLevelDecisionInfoResponse {
    uint32_t opaque_word_0;
    uint32_t status;
    int32_t selected_job_level;
};

// CMD887 consumes twelve bytes without inspecting any member.  Keep the body
// opaque rather than inventing a result or persistence field.
struct JobLevelDecisionChangeResponse {
    uint8_t opaque_body[kJobLevelDecisionChangeResponseBodySize];
};

bool IsClientSelectableJobLevel(int32_t selected_job_level);

// CMD885 request: opaque_prefix[16], selected_job_level:i32.
bool ReadJobLevelDecisionSelectRequest(
    PacketBuf& source,
    JobLevelDecisionSelectRequest* request);

// CMD886 request has no packet-specific body.
bool ReadJobLevelDecisionInfoRequest(PacketBuf& source);

// CMD887 request: opaque_prefix[16], selected_job_level:i32,
// inventory_item_index:u16, opaque_tail[2].
bool ReadJobLevelDecisionChangeRequest(
    PacketBuf& source,
    JobLevelDecisionChangeRequest* request);

bool BuildJobLevelDecisionSelectSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionSelectResponse& response);
bool BuildJobLevelDecisionSelectFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

bool BuildJobLevelDecisionInfoSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionInfoResponse& response);
bool BuildJobLevelDecisionInfoFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

bool BuildJobLevelDecisionChangeSuccessResponse(
    PacketGuard& destination,
    const JobLevelDecisionChangeResponse& response);
bool BuildJobLevelDecisionChangeFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

// NOTI886 body: enabled:u8.  The client stores the raw byte and treats zero as
// disabled at its dialog gate; lifecycle policy remains outside this codec.
bool BuildJobLevelDecisionNotification(
    PacketGuard& destination,
    uint8_t enabled);

}  // namespace job_level_decision_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_JOB_LEVEL_DECISION_PROTOCOL_H_
