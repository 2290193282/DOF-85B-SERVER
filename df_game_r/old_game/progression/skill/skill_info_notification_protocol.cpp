#include "old_game/progression/skill/skill_info_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace skill_info_notification {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kSkillEntryFixedWireBytes = 4,
};

static_assert(ENUM_NOTIPACKET_SKILLINFO == 19,
              "skill-info notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t amount, size_t* body_size) {
    if (!body_size || amount > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += amount;
    return true;
}

bool MeasureTree(const SkillTreeBlock& tree, size_t* body_size) {
    if (!body_size || tree.skill_count > 255u ||
        (tree.skill_count != 0u && !tree.skills) ||
        !AddBodyBytes(kUInt16WireBytes + kUInt8WireBytes, body_size)) {
        return false;
    }
    for (size_t index = 0u; index < tree.skill_count; ++index) {
        const SkillEntry& skill = tree.skills[index];
        if (skill.command_key_count > 255u ||
            (skill.command_key_count != 0u && !skill.command_keys) ||
            !AddBodyBytes(kSkillEntryFixedWireBytes, body_size) ||
            !AddBodyBytes(skill.command_key_count, body_size)) {
            return false;
        }
    }
    return true;
}

bool WriteTree(PacketBuf& candidate, const SkillTreeBlock& tree) {
    if (candidate.put_short(static_cast<int>(tree.remaining_sp)) != 1 ||
        candidate.put_byte(static_cast<int>(tree.skill_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < tree.skill_count; ++index) {
        const SkillEntry& skill = tree.skills[index];
        if (candidate.put_byte(static_cast<int>(skill.slot_index)) != 1 ||
            candidate.put_byte(static_cast<int>(skill.skill_id)) != 1 ||
            candidate.put_byte(static_cast<int>(skill.skill_level)) != 1 ||
            candidate.put_byte(
                static_cast<int>(skill.command_key_count)) != 1) {
            return false;
        }
        for (size_t command_index = 0u;
             command_index < skill.command_key_count;
             ++command_index) {
            if (candidate.put_byte(static_cast<int>(
                    skill.command_keys[command_index])) != 1) {
                return false;
            }
        }
    }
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

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI19 handler at VA 0x00B57600
// consumes two identical tree blocks and then exactly two u16 SFP values.
// Its final packet reads are at 0x00B57D56 and 0x00B57D62.
bool BuildSkillInfoNotification(PacketBuf& destination,
                                const SkillTreeBlock& tree0,
                                const SkillTreeBlock& tree1,
    uint16_t remaining_sfp_tree0,
    uint16_t remaining_sfp_tree1) {
    size_t body_size = 0u;
    // PacketBuf::copy preserves last_error_.  Reject a poisoned destination
    // before candidate construction so bytes, cursor and finalized state stay
    // an exact caller-owned snapshot on failure.
    if (destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !MeasureTree(tree0, &body_size) ||
        !MeasureTree(tree1, &body_size) ||
        !AddBodyBytes(2u * kUInt16WireBytes, &body_size)) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_SKILLINFO) == 1 &&
        WriteTree(*candidate, tree0) && WriteTree(*candidate, tree1) &&
        candidate->put_short(
            static_cast<int>(remaining_sfp_tree0)) == 1 &&
        candidate->put_short(
            static_cast<int>(remaining_sfp_tree1)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    if (built) {
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace skill_info_notification
