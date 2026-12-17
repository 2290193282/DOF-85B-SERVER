#include "old_game/progression/skill/skill_command_response_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace skill_command_response {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kUInt32WireBytes = 4,
    kBuySkillFixedBodyBytes = 7,
    kBuySkillResultFixedBytes = 4,
};

static_assert(ENUM_CMDPACKET_CHANGE_SKILLSLOT == 28,
              "change-skill-slot command id changed");
static_assert(ENUM_CMDPACKET_BUY_SKILL == 29,
              "buy-skill command id changed");
static_assert(ENUM_CMDPACKET_INCREASE_STATUS == 30,
              "increase-status command id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t amount, size_t* body_size) {
    if (!body_size || *body_size > MaximumBodySize() ||
        amount > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += amount;
    return true;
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

bool IsSkillCommand(int command) {
    return command == ENUM_CMDPACKET_CHANGE_SKILLSLOT ||
           command == ENUM_CMDPACKET_BUY_SKILL ||
           command == ENUM_CMDPACKET_INCREASE_STATUS;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered CMD28 handler at VA 0x00B0B1B0 reads
// exactly current tree/source slot/destination slot after the common success
// byte.  Its final read is Packet_ReadByte at 0x00B0B20B.
bool BuildChangeSkillSlotSuccess(PacketBuf& destination,
                                 uint8_t current_skill_tree,
                                 uint8_t source_slot,
                                 uint8_t destination_slot) {
    const size_t body_size = 4u * kUInt8WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_CHANGE_SKILLSLOT) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_byte(static_cast<int>(current_skill_tree)) == 1 &&
        candidate->put_byte(static_cast<int>(source_slot)) == 1 &&
        candidate->put_byte(static_cast<int>(destination_slot)) == 1 &&
        CommitCandidate(destination, *candidate, body_size);
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered CMD29 handler at VA 0x00B1B4E0 reads the
// fixed projection followed by result_count entries.  Only entries whose
// has-command byte is nonzero read command_count and command_count key bytes.
bool BuildBuySkillSuccess(PacketBuf& destination,
                          uint8_t current_skill_tree,
                          uint16_t remaining_sp,
                          uint16_t remaining_sfp,
                          const BuySkillResult* results,
                          size_t result_count) {
    if (result_count > 255u || (result_count != 0u && !results)) {
        return false;
    }
    size_t body_size = kBuySkillFixedBodyBytes;
    for (size_t index = 0u; index < result_count; ++index) {
        const BuySkillResult& result = results[index];
        if ((!result.has_command && result.command_key_count != 0u) ||
            (result.has_command && result.command_key_count > 255u) ||
            (result.has_command && result.command_key_count != 0u &&
             !result.command_keys) ||
            !AddBodyBytes(kBuySkillResultFixedBytes, &body_size) ||
            (result.has_command &&
             (!AddBodyBytes(kUInt8WireBytes, &body_size) ||
              !AddBodyBytes(result.command_key_count, &body_size)))) {
            return false;
        }
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_BUY_SKILL) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_byte(static_cast<int>(current_skill_tree)) == 1 &&
        candidate->put_short(static_cast<int>(remaining_sp)) == 1 &&
        candidate->put_short(static_cast<int>(remaining_sfp)) == 1 &&
        candidate->put_byte(static_cast<int>(result_count)) == 1;
    for (size_t index = 0u; built && index < result_count; ++index) {
        const BuySkillResult& result = results[index];
        built = candidate->put_byte(static_cast<int>(result.result_slot)) == 1 &&
                candidate->put_byte(static_cast<int>(result.skill_id)) == 1 &&
                candidate->put_byte(static_cast<int>(result.skill_level)) == 1 &&
                candidate->put_byte(result.has_command ? 1 : 0) == 1;
        if (built && result.has_command) {
            built = candidate->put_byte(
                        static_cast<int>(result.command_key_count)) == 1;
            for (size_t command_index = 0u;
                 built && command_index < result.command_key_count;
                 ++command_index) {
                built = candidate->put_byte(static_cast<int>(
                            result.command_keys[command_index])) == 1;
            }
        }
    }
    if (built) {
        built = CommitCandidate(destination, *candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered CMD30 handler at VA 0x00B1BF30 reads
// u16/u8/u32/u16/u16, ending at Packet_ReadInt16(0x00B1BFC2).
bool BuildIncreaseStatusSuccess(PacketBuf& destination,
                                uint16_t item_slot,
                                uint8_t status_kind,
                                uint32_t applied_value,
                                uint16_t level_delta,
                                uint16_t gained_skill_point) {
    const size_t body_size = kUInt8WireBytes + kUInt16WireBytes +
                             kUInt8WireBytes + kUInt32WireBytes +
                             2u * kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_INCREASE_STATUS) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_short(static_cast<int>(item_slot)) == 1 &&
        candidate->put_byte(static_cast<int>(status_kind)) == 1 &&
        candidate->put_int(static_cast<int>(applied_value)) == 1 &&
        candidate->put_short(static_cast<int>(level_delta)) == 1 &&
        candidate->put_short(static_cast<int>(gained_skill_point)) == 1 &&
        CommitCandidate(destination, *candidate, body_size);
    delete candidate;
    return built;
}

bool BuildSkillCommandFailure(PacketBuf& destination,
                              int command,
                              uint8_t error_code) {
    if (!IsSkillCommand(command)) {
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

}  // namespace skill_command_response
