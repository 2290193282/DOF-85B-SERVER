#include "old_game/progression/quest/quest_command_response_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace quest_command_response {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kUInt32WireBytes = 4,
    kAcceptedItemWireBytes = 10,
    kFinishFixedPrefixBytes = 8,
    kDeletedRewardItemWireBytes = 7,
    kInsertedRewardItemWireBytes = 17,
};

static_assert(ENUM_CMDPACKET_ACCEPT_QUEST == 31,
              "accept-quest command id changed");
static_assert(ENUM_CMDPACKET_GIVEUP_QUEST == 32,
              "give-up-quest command id changed");
static_assert(ENUM_CMDPACKET_SET_QUEST_TRIGGER == 33,
              "set-quest-trigger command id changed");
static_assert(ENUM_CMDPACKET_FINISH_QUEST == 34,
              "finish-quest command id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination,
                     PacketBuf& candidate,
                     size_t expected_body_size) {
    if (!FinalizeCandidate(candidate, expected_body_size)) {
        return false;
    }
    destination.clear();
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsQuestCommand(int command) {
    return command >= ENUM_CMDPACKET_ACCEPT_QUEST &&
           command <= ENUM_CMDPACKET_FINISH_QUEST;
}

bool ValidateCountedRows(const PacketBuf& candidate,
                         int& cursor,
                         int end,
                         int row_size) {
    if (cursor >= end || row_size <= 0) {
        return false;
    }
    PacketBuf& readable = const_cast<PacketBuf&>(candidate);
    const int count = readable.at(cursor++);
    const int remaining = end - cursor;
    if (count > remaining / row_size) {
        return false;
    }
    cursor += count * row_size;
    return true;
}

bool ValidateFinishPrefix(const PacketBuf& candidate,
                          int reward_type_index) {
    const int fixed_prefix_end =
        PacketBuf::PACKET_HEADER_SIZE + kFinishFixedPrefixBytes;
    if (reward_type_index < fixed_prefix_end) {
        return false;
    }
    PacketBuf& readable = const_cast<PacketBuf&>(candidate);
    const int trigger_type = readable.at(
        PacketBuf::PACKET_HEADER_SIZE + kUInt8WireBytes +
        kUInt16WireBytes);
    int cursor = fixed_prefix_end;
    if (trigger_type == 0 || trigger_type == 25) {
        return ValidateCountedRows(candidate,
                                   cursor,
                                   reward_type_index,
                                   kDeletedRewardItemWireBytes) &&
               cursor == reward_type_index;
    }
    return cursor == reward_type_index;
}

bool ValidateFinishRewardTail(const PacketBuf& candidate,
                              uint8_t reward_type,
                              int reward_body_index) {
    const int end = const_cast<PacketBuf&>(candidate).get_index();
    int cursor = reward_body_index;
    switch (reward_type) {
        case 0:
            return ValidateCountedRows(candidate,
                                       cursor,
                                       end,
                                       kInsertedRewardItemWireBytes) &&
                   cursor == end;
        case 1:
        case 2:
        case 20:
            // Target HandleCmdFinishQuestResponse@0x00B29B50 joins reward
            // types 1/2/20 at 0x00B2A5C2.  It consumes one shared byte and
            // then exactly two u8-counted trees of u8/u8/u8 rows.
            if (cursor >= end) {
                return false;
            }
            ++cursor;
            return ValidateCountedRows(candidate, cursor, end, 3) &&
                   ValidateCountedRows(candidate, cursor, end, 3) &&
                   cursor == end;
        // PVF [hell challenge] (3): B29B50 falls through the no-tail
        // reward switch, then tests type 3 to publish client event 356.
        case 3:
        case 10:
        // CN12 HandleCmdFinishQuestResponse@0x00B29B50 consumes no tail
        // for title rewards before its quest-completed/title-book event.
        case 24:
        case 25:
            return cursor == end;
        case 21:
            return end - cursor == kUInt16WireBytes;
        case 22:
            return end - cursor == 2 * kUInt8WireBytes;
        default:
            return false;
    }
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered CMD31 handler at VA 0x00B22980 reads
// u16 quest/u32 trigger/u8 count and exactly count u16/u32/u32 entries.
bool BuildAcceptQuestSuccess(PacketBuf& destination,
                             uint16_t quest_id,
                             uint32_t initial_trigger,
                             const AcceptedQuestItem* inserted_items,
                             size_t inserted_count) {
    if (inserted_count > 255u ||
        (inserted_count != 0u && !inserted_items)) {
        return false;
    }
    const size_t fixed_body_size = kUInt8WireBytes + kUInt16WireBytes +
                                   kUInt32WireBytes + kUInt8WireBytes;
    if (inserted_count >
        (MaximumBodySize() - fixed_body_size) / kAcceptedItemWireBytes) {
        return false;
    }
    const size_t body_size =
        fixed_body_size + inserted_count * kAcceptedItemWireBytes;

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = candidate->clear() != 0 &&
                 candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                                       ENUM_CMDPACKET_ACCEPT_QUEST) == 1 &&
                 candidate->put_byte(1) == 1 &&
                 candidate->put_short(static_cast<int>(quest_id)) == 1 &&
                 candidate->put_int(static_cast<int>(initial_trigger)) == 1 &&
                 candidate->put_byte(
                     static_cast<int>(inserted_count)) == 1;
    for (size_t index = 0u; built && index < inserted_count; ++index) {
        const AcceptedQuestItem& item = inserted_items[index];
        built = candidate->put_short(
                    static_cast<int>(item.inventory_slot)) == 1 &&
                candidate->put_int(static_cast<int>(item.item_id)) == 1 &&
                candidate->put_int(static_cast<int>(item.add_info)) == 1;
    }
    if (built) {
        built = CommitCandidate(destination, *candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered CMD32 handler at VA 0x00B18E30 has one
// successful packet read, u16 quest id at 0x00B18E5F.
bool BuildGiveUpQuestSuccess(PacketBuf& destination, uint16_t quest_id) {
    const size_t body_size = kUInt8WireBytes + kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_GIVEUP_QUEST) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_short(static_cast<int>(quest_id)) == 1 &&
        CommitCandidate(destination, *candidate, body_size);
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered CMD33 handler at VA 0x00B19160 reads
// u16 quest id followed by u32 trigger result and has no success tail.
bool BuildSetQuestTriggerSuccess(PacketBuf& destination,
                                 uint16_t quest_id,
                                 uint32_t trigger_result) {
    const size_t body_size = kUInt8WireBytes + kUInt16WireBytes +
                             kUInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_SET_QUEST_TRIGGER) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_short(static_cast<int>(quest_id)) == 1 &&
        candidate->put_int(static_cast<int>(trigger_result)) == 1 &&
        CommitCandidate(destination, *candidate, body_size);
    delete candidate;
    return built;
}

bool BuildQuestCommandFailure(PacketBuf& destination,
                              int command,
                              uint8_t error_code) {
    if (!IsQuestCommand(command)) {
        return false;
    }
    const size_t body_size = 2u * kUInt8WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = candidate->clear() != 0 &&
                       candidate->put_header(
                           ENUM_PACKETCLASS_CMDPACKET, command) == 1 &&
                       candidate->put_byte(0) == 1 &&
                       candidate->put_byte(
                           static_cast<int>(error_code)) == 1 &&
                       CommitCandidate(destination, *candidate, body_size);
    delete candidate;
    return built;
}

QuestFinishResponseWriter::QuestFinishResponseWriter(PacketBuf& destination)
    : destination_(destination),
      candidate_(0),
      ready_(false),
      reward_body_started_(false),
      committed_(false),
      reward_type_(0),
      reward_body_index_(0) {}

QuestFinishResponseWriter::~QuestFinishResponseWriter() {
    delete candidate_;
}

bool QuestFinishResponseWriter::Begin(uint16_t quest_id) {
    if (candidate_ || committed_) {
        return false;
    }
    candidate_ = new (std::nothrow) PacketBuf;
    if (!candidate_) {
        return false;
    }
    ready_ = candidate_->clear() != 0 &&
             candidate_->put_header(ENUM_PACKETCLASS_CMDPACKET,
                                    ENUM_CMDPACKET_FINISH_QUEST) == 1 &&
             candidate_->put_byte(1) == 1 &&
             candidate_->put_short(static_cast<int>(quest_id)) == 1 &&
             candidate_->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    return ready_;
}

bool QuestFinishResponseWriter::BeginRewardBody(uint8_t reward_type) {
    if (!ready_ || committed_ || reward_body_started_ || !candidate_) {
        return false;
    }
    if (!ValidateFinishPrefix(*candidate_, candidate_->get_index())) {
        return false;
    }
    if (candidate_->put_byte(static_cast<int>(reward_type)) != 1 ||
        candidate_->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    reward_type_ = reward_type;
    reward_body_index_ = candidate_->get_index();
    reward_body_started_ = true;
    return true;
}

PacketBuf* QuestFinishResponseWriter::packet() {
    return ready_ && !committed_ ? candidate_ : 0;
}

// CLIENT_IDA_EVIDENCE: registered CMD34 handler at VA 0x00B29B50 consumes
// the retained quest-reward branch body.  The common prefix is u16 quest,
// then u8 trigger type/u32 exp, optional deletion projection, u8 reward type,
// and the reward-type-specific tail.  This owner deliberately validates and
// commits that existing projection without inventing reward semantics.
bool QuestFinishResponseWriter::Commit() {
    if (!ready_ || !reward_body_started_ || committed_ || !candidate_ ||
        candidate_->get_index() < reward_body_index_ ||
        candidate_->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !ValidateFinishRewardTail(*candidate_,
                                  reward_type_,
                                  reward_body_index_) ||
        candidate_->finalize(true) == 0 || !candidate_->is_finallized() ||
        candidate_->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination_.clear();
    destination_.copy(*candidate_);
    committed_ = destination_.is_finallized() &&
                 destination_.getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE;
    return committed_;
}

}  // namespace quest_command_response
