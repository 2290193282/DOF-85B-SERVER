#include "old_game/activity/reward/gunner_second_awakening_event_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <stddef.h>
#include <new>

namespace gunner_second_awakening_event_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kEventInfoBodyBytes = 6,
    kTrackedClearRewardMask = (1 << kTrackedClearRewardCount) - 1,
};

static_assert(sizeof(int) == 4,
              "PacketBuf i32 writer requires a 32-bit int");
static_assert(ENUM_CMDPACKET_GUNNER_2_AWAKENING_USER_REWARD == 677,
              "gunner second-awakening user-reward command id changed");
static_assert(ENUM_CMDPACKET_GUNNER_2_AWAKENING_CLEAR_REWARD == 678,
              "gunner second-awakening clear-reward command id changed");
static_assert(ENUM_NOTIPACKET_GUNNER_2_AWAKENING_EVENT_INFO == 615,
              "gunner second-awakening event-info notification id changed");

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

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool BeginPacket(PacketBuf& candidate,
                 int packet_class,
                 int packet_id,
                 size_t body_size) {
    return body_size <= MaximumBodySize() && candidate.clear() != 0 &&
           candidate.put_header(packet_class, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

PacketBuf* AllocateCandidate() {
    return new (std::nothrow) PacketBuf;
}

bool IsUserRewardFailureCode(uint8_t error_code) {
    // CLIENT_IDA_EVIDENCE:
    // HandleCmdGunnerSecondAwakeningUserRewardResponse@0x009950C0.
    return error_code == 1u || error_code == 8u || error_code == 22u;
}

bool IsClearRewardFailureCode(uint8_t error_code) {
    // CLIENT_IDA_EVIDENCE:
    // HandleCmdGunnerSecondAwakeningClearRewardResponse@0x00995110.
    return error_code == 1u || error_code == 8u || error_code == 18u ||
           error_code == 22u || error_code == 23u;
}

typedef bool (*FailureCodePredicate)(uint8_t error_code);

bool BuildCommonCommandResponse(PacketBuf& destination,
                                int command_id,
                                bool success,
                                uint8_t framework_error_code,
                                FailureCodePredicate is_failure_code) {
    if (!is_failure_code ||
        (success && framework_error_code != 0u) ||
        (!success && !is_failure_code(framework_error_code))) {
        return false;
    }

    const size_t body_size = success ? 1u : 2u;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_CMDPACKET,
                    command_id,
                    body_size) &&
        candidate->put_byte(success ? 1 : 0) == 1 &&
        (success || candidate->put_byte(framework_error_code) == 1) &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

}  // namespace

ClearRewardRequest::ClearRewardRequest() : reward_slot(0) {}

// CLIENT_IDA_EVIDENCE:
// SendGunnerSecondAwakeningClearRewardRequest@0x00995C20 begins CMD678,
// writes zero_based_reward_slot + 1 as exactly one byte at 0x00995C6B and
// immediately finalizes.  Its UI caller supplies indices 0..4.
bool ReadClearRewardRequest(PacketBuf& packet,
                            ClearRewardRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned char reward_slot = 0;
    if (packet.get_byte(reward_slot) != 1 ||
        !packet.is_business_read_complete() || reward_slot == 0u ||
        reward_slot > kDirectRewardSlotCount) {
        return false;
    }

    ClearRewardRequest decoded;
    decoded.reward_slot = static_cast<uint8_t>(reward_slot);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: the common response parser supplies success/error;
// HandleCmdGunnerSecondAwakeningUserRewardResponse@0x009950C0 performs no
// Packet_Read call on either path.
bool BuildUserRewardResponse(PacketBuf& destination,
                             bool success,
                             uint8_t framework_error_code) {
    return BuildCommonCommandResponse(
        destination,
        ENUM_CMDPACKET_GUNNER_2_AWAKENING_USER_REWARD,
        success,
        framework_error_code,
        IsUserRewardFailureCode);
}

// CLIENT_IDA_EVIDENCE:
// HandleCmdGunnerSecondAwakeningClearRewardResponse@0x00995110 performs no
// Packet_Read call after the common response parser.
bool BuildClearRewardResponse(PacketBuf& destination,
                              bool success,
                              uint8_t framework_error_code) {
    return BuildCommonCommandResponse(
        destination,
        ENUM_CMDPACKET_GUNNER_2_AWAKENING_CLEAR_REWARD,
        success,
        framework_error_code,
        IsClearRewardFailureCode);
}

// CLIENT_IDA_EVIDENCE:
// HandleNotiGunnerSecondAwakeningEventInfo@0x009977D0 reads u8, u8, u32le.
// ApplyGunnerSecondAwakeningEventInfo@0x00996130 consumes only the low nine
// reward bits, matching the nine thresholds in gunner2awakeningevent.evt.
bool BuildEventInfoNotification(
    PacketBuf& destination,
    uint8_t user_reward_state,
    uint8_t proper_dungeon_clear_count,
    uint32_t proper_dungeon_clear_reward_mask) {
    if (user_reward_state > 1u ||
        (proper_dungeon_clear_reward_mask &
         ~static_cast<uint32_t>(kTrackedClearRewardMask)) != 0u) {
        return false;
    }

    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_NOTIPACKET,
                    ENUM_NOTIPACKET_GUNNER_2_AWAKENING_EVENT_INFO,
                    kEventInfoBodyBytes) &&
        candidate->put_byte(user_reward_state) == 1 &&
        candidate->put_byte(proper_dungeon_clear_count) == 1 &&
        candidate->put_int(
            static_cast<int>(proper_dungeon_clear_reward_mask)) == 1 &&
        FinalizeCandidate(*candidate, kEventInfoBodyBytes);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

}  // namespace gunner_second_awakening_event_protocol
