#include "old_game/progression/skill/character_skill_info_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace character_skill_info_protocol {
namespace {

static_assert(ENUM_CMDPACKET_REQUEST_CHARAC_SKILL_INFO == 485,
              "request-character-skill-info command id changed");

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
                       PacketGuard& scratch,
                       int expected_body_size) {
    if (!destination.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !scratch.get() || expected_body_size < 0 ||
        scratch.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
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

bool ReadRequestCharacSkillInfoRequest(
    PacketBuf& packet,
    RequestCharacSkillInfoRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned char character_slot = 0u;
    if (packet.get_byte(character_slot) != 1 ||
        character_slot >= kCharacterSlotCount ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->character_slot = static_cast<uint8_t>(character_slot);
    cursor.Commit();
    return true;
}

bool BuildRequestCharacSkillInfoResponse(
    PacketGuard& destination,
    const RequestCharacSkillInfoResponse& response) {
    if (response.mastered_skill_count > kMaximumMasteredSkillEntries) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_REQUEST_CHARAC_SKILL_INFO) != 1 ||
        scratch.put_byte(response.success ? 1 : 0) != 1) {
        return false;
    }

    if (!response.success) {
        if (scratch.put_byte(static_cast<int>(response.error_code)) != 1) {
            return false;
        }
        return FinalizeAndCommit(destination, scratch, 2);
    }

    if (scratch.put_byte(static_cast<int>(response.character_slot)) != 1 ||
        scratch.put_byte(static_cast<int>(response.character_job)) != 1 ||
        scratch.put_byte(
            static_cast<int>(response.character_growth_type)) != 1 ||
        scratch.put_byte(
            static_cast<int>(response.mastered_skill_count)) != 1) {
        return false;
    }

    for (unsigned int index = 0u;
         index < response.mastered_skill_count;
         ++index) {
        const MasteredSkillEntry& skill = response.mastered_skills[index];
        if (scratch.put_byte(static_cast<int>(skill.skill_slot_index)) != 1 ||
            scratch.put_byte(static_cast<int>(skill.skill_id)) != 1 ||
            scratch.put_byte(static_cast<int>(skill.skill_level)) != 1) {
            return false;
        }
    }

    return FinalizeAndCommit(
        destination,
        scratch,
        5 + 3 * static_cast<int>(response.mastered_skill_count));
}

}  // namespace character_skill_info_protocol
