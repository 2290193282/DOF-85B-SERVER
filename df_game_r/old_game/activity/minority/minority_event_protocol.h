#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PROTOCOL_H_

#include <stdint.h>

#include <vector>

class PacketBuf;
class PacketGuard;

namespace activity {
namespace minority {

enum {
    MINORITY_QUESTION_SELECTION_COUNT = 3,
    // CLIENT_IDA_EVIDENCE: MinorityEvent_RenderFiveQuestionResults at
    // 0x00BB0AB0 refuses to render unless CMD564 produced exactly five
    // records.  Each record is the result counterpart of one CMD565 offer.
    MINORITY_DETAIL_RECORD_COUNT = 5,
    MINORITY_DETAIL_SELECTION_COUNT = 3,
};

struct QuestionAnswerRequest {
    uint16_t question_sequence;
    uint16_t selected_choice;
};

struct QuestionResponse {
    uint16_t question_sequence;
    uint16_t question_id;
    uint16_t selection_ids[MINORITY_QUESTION_SELECTION_COUNT];
};

struct DetailSelection {
    uint16_t selection_id;

    // The client multiplies this unsigned value by 0.01 and truncates the
    // result to u16 for display.  Preserve the target wire value instead of
    // guessing whether the producer calls it a count, ratio, or percentage.
    uint32_t raw_vote_ratio;
};

struct DetailRecord {
    uint16_t question_id;
    std::vector<DetailSelection> selections;

    // CLIENT_IDA_EVIDENCE: the result renderer reads +0x40/+0x41, subtracts
    // one from each and uses them as 0..2 UI-slot indices.  It applies the
    // success style when the two non-zero ordinals match.  Zero means that
    // no player choice/minority result is available.
    uint8_t player_selection_ordinal;
    uint8_t minority_selection_ordinal;
};

struct DetailResultResponse {
    uint8_t event_round;
    std::vector<DetailRecord> records;
};

enum MinorityStatePhase {
    MINORITY_STATE_PHASE_1 = 1,
    MINORITY_STATE_PHASE_2 = 2,
    MINORITY_STATE_PHASE_3 = 3,
};

struct StateNotification {
    uint8_t phase;
    uint8_t event_round;

    // These fields are serialized only for phase 3.  For phase 1/2 the
    // notification ends immediately after event_round.
    uint8_t result_code;
    uint8_t reward_progress;
};

// CMD564, CMD565 and CMD567 have empty request bodies.  CMD566 is exactly two
// little-endian u16 fields.  Every reader rejects trailing bytes and leaves
// the packet cursor/output unchanged on failure.
bool ReadDetailResultRequest(PacketBuf& packet);
bool ReadQuestionRequest(PacketBuf& packet);
bool ReadQuestionAnswerRequest(PacketBuf& packet,
                               QuestionAnswerRequest* request);
bool ReadRewardRequest(PacketBuf& packet);

bool BuildDetailResultSuccessResponse(
    PacketGuard& destination,
    const DetailResultResponse& response);
bool BuildDetailResultFailureResponse(PacketGuard& destination,
                                      uint16_t error_code);

bool BuildQuestionSuccessResponse(PacketGuard& destination,
                                  const QuestionResponse& response);
bool BuildQuestionFailureResponse(PacketGuard& destination,
                                  uint16_t error_code);

bool BuildQuestionAnswerSuccessResponse(PacketGuard& destination);
bool BuildQuestionAnswerFailureResponse(PacketGuard& destination,
                                        uint16_t error_code);

bool BuildRewardSuccessResponse(PacketGuard& destination);
bool BuildRewardFailureResponse(PacketGuard& destination,
                                uint16_t error_code);

bool BuildStateNotification(PacketGuard& destination,
                            const StateNotification& notification);

}  // namespace minority
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PROTOCOL_H_
