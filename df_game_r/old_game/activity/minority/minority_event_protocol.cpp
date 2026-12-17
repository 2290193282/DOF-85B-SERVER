#include "old_game/activity/minority/minority_event_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace minority {
namespace {

enum {
    kCommandSuccessEnvelopeSize = 1,
    kCommandFailureEnvelopeSize = 2,
    kQuestionSuccessBodySize =
        kCommandSuccessEnvelopeSize + 2 + 2 +
        MINORITY_QUESTION_SELECTION_COUNT * 2,
};

static_assert(ENUM_CMDPACKET_MINORITY_DETAIL_RESULT == 564,
              "minority detail-result command id changed");
static_assert(ENUM_CMDPACKET_MINORITY_REQUEST_QUESTION == 565,
              "minority question command id changed");
static_assert(ENUM_CMDPACKET_MINORITY_QUESTION_ANSWER == 566,
              "minority answer command id changed");
static_assert(ENUM_CMDPACKET_MINORITY_REQUIRE_REWARD == 567,
              "minority reward command id changed");
static_assert(ENUM_NOTIPACKET_MINORITY_STATE == 490,
              "minority state notification id changed");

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

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& scratch,
                       int expected_body_size) {
    if (!destination.get() || !scratch.get() || expected_body_size < 0 ||
        scratch.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // A failed write/finalize never exposes a header-only or partial packet.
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
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, packet_id) != 1 ||
        scratch.put_byte(1) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch,
                             kCommandSuccessEnvelopeSize);
}

bool BuildCommandFailure(PacketGuard& destination,
                         int packet_id,
                         uint16_t error_code) {
    if (!destination.get() || error_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, packet_id) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch,
                             kCommandFailureEnvelopeSize);
}

bool IsSupportedStatePhase(uint8_t phase) {
    return phase == MINORITY_STATE_PHASE_1 ||
           phase == MINORITY_STATE_PHASE_2 ||
           phase == MINORITY_STATE_PHASE_3;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: target send sites at VA 0x00BB0210 and related UI
// paths begin CMD564 and finalize without writing a packet-specific body.
bool ReadDetailResultRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: target send sites at VA 0x00BB0210, 0x00BB4A10,
// 0x00D35060 and the CMD566 handler begin CMD565 with an empty body.
bool ReadQuestionRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: target writer VA 0x00BB4340 begins CMD566 at
// 0x00BB44E4 and writes exactly u16 question_sequence at 0x00BB44F5 followed
// by u16 selected_choice at 0x00BB4509.
bool ReadQuestionAnswerRequest(PacketBuf& packet,
                               QuestionAnswerRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned short question_sequence = 0;
    unsigned short selected_choice = 0;
    if (packet.get_short(question_sequence) != 1 ||
        packet.get_short(selected_choice) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    QuestionAnswerRequest decoded;
    decoded.question_sequence = static_cast<uint16_t>(question_sequence);
    decoded.selected_choice = static_cast<uint16_t>(selected_choice);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: the target CMD567 sender finalizes immediately after
// beginning the command, so the packet-specific request body is empty.
bool ReadRewardRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: registered CMD564 handler VA 0x00B2BFD0 reads:
// u8 round, u16 record_count, then each record as u16 question_id,
// u16 selection_count, repeated (u16 selection_id, u32 raw_vote_ratio), and
// two trailing u8 one-based selection ordinals.  The wire loops are
// count-driven, but the result renderer at 0x00BB0AB0 has a hard five-record
// gate and renders exactly the same three choices supplied by CMD565.
bool BuildDetailResultSuccessResponse(
    PacketGuard& destination,
    const DetailResultResponse& response) {
    if (!destination.get() ||
        response.records.size() != MINORITY_DETAIL_RECORD_COUNT) {
        return false;
    }

    int expected_body_size = kCommandSuccessEnvelopeSize + 1 + 2;
    for (std::vector<DetailRecord>::const_iterator record =
             response.records.begin();
         record != response.records.end(); ++record) {
        if (record->selections.size() !=
                MINORITY_DETAIL_SELECTION_COUNT ||
            record->player_selection_ordinal >
                MINORITY_DETAIL_SELECTION_COUNT ||
            record->minority_selection_ordinal >
                MINORITY_DETAIL_SELECTION_COUNT) {
            return false;
        }
        expected_body_size +=
            2 + 2 + static_cast<int>(record->selections.size()) * (2 + 4) +
            1 + 1;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_MINORITY_DETAIL_RESULT) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<int>(response.event_round)) != 1 ||
        scratch.put_short(static_cast<int>(response.records.size())) != 1) {
        return false;
    }

    for (std::vector<DetailRecord>::const_iterator record =
             response.records.begin();
         record != response.records.end(); ++record) {
        if (scratch.put_short(static_cast<int>(record->question_id)) != 1 ||
            scratch.put_short(
                static_cast<int>(record->selections.size())) != 1) {
            return false;
        }
        for (std::vector<DetailSelection>::const_iterator selection =
                 record->selections.begin();
             selection != record->selections.end(); ++selection) {
            if (scratch.put_short(
                    static_cast<int>(selection->selection_id)) != 1 ||
                scratch.put_int(
                    static_cast<int>(selection->raw_vote_ratio)) != 1) {
                return false;
            }
        }
        if (scratch.put_byte(static_cast<int>(
                record->player_selection_ordinal)) != 1 ||
            scratch.put_byte(static_cast<int>(
                record->minority_selection_ordinal)) != 1) {
            return false;
        }
    }

    return FinalizeAndCommit(destination, scratch, expected_body_size);
}

bool BuildDetailResultFailureResponse(PacketGuard& destination,
                                      uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MINORITY_DETAIL_RESULT,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered CMD565 handler VA 0x00B0A820 consumes the
// success envelope and exactly u16 sequence, u16 question id and three u16
// selection ids (reads at 0x00B0A837, 0x00B0A889 and 0x00B0A8E3).
bool BuildQuestionSuccessResponse(PacketGuard& destination,
                                  const QuestionResponse& response) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_MINORITY_REQUEST_QUESTION) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_short(
            static_cast<int>(response.question_sequence)) != 1 ||
        scratch.put_short(static_cast<int>(response.question_id)) != 1) {
        return false;
    }
    for (int index = 0; index < MINORITY_QUESTION_SELECTION_COUNT; ++index) {
        if (scratch.put_short(
                static_cast<int>(response.selection_ids[index])) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch, kQuestionSuccessBodySize);
}

bool BuildQuestionFailureResponse(PacketGuard& destination,
                                  uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MINORITY_REQUEST_QUESTION,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered CMD566 handler VA 0x00B0AA90 reads no
// packet-specific success body.
bool BuildQuestionAnswerSuccessResponse(PacketGuard& destination) {
    return BuildCommandSuccess(destination,
                               ENUM_CMDPACKET_MINORITY_QUESTION_ANSWER);
}

bool BuildQuestionAnswerFailureResponse(PacketGuard& destination,
                                        uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MINORITY_QUESTION_ANSWER,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered CMD567 handler VA 0x00B0AC20 reads no
// packet-specific success body.
bool BuildRewardSuccessResponse(PacketGuard& destination) {
    return BuildCommandSuccess(destination,
                               ENUM_CMDPACKET_MINORITY_REQUIRE_REWARD);
}

bool BuildRewardFailureResponse(PacketGuard& destination,
                                uint16_t error_code) {
    return BuildCommandFailure(destination,
                               ENUM_CMDPACKET_MINORITY_REQUIRE_REWARD,
                               error_code);
}

// CLIENT_IDA_EVIDENCE: registered NOTI490 handler VA 0x00B45D20 always reads
// u8 phase and u8 event_round; only phase 3 reads u8 result_code and u8
// reward_progress (0x00B45DF3/0x00B45E4B).
bool BuildStateNotification(PacketGuard& destination,
                            const StateNotification& notification) {
    if (!destination.get() || !IsSupportedStatePhase(notification.phase)) {
        return false;
    }

    const bool has_phase_3_tail =
        notification.phase == MINORITY_STATE_PHASE_3;
    const int expected_body_size = has_phase_3_tail ? 4 : 2;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MINORITY_STATE) != 1 ||
        scratch.put_byte(static_cast<int>(notification.phase)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.event_round)) != 1) {
        return false;
    }
    if (has_phase_3_tail &&
        (scratch.put_byte(static_cast<int>(notification.result_code)) != 1 ||
         scratch.put_byte(
             static_cast<int>(notification.reward_progress)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch, expected_body_size);
}

}  // namespace minority
}  // namespace activity
