#include "old_game/activity/reward/tournament_reward_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace tournament_reward {
namespace {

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

bool HasOnlyPacketTerminator(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

bool IsSelectionStateValue(int8_t value) {
    return value == kUnselectedMemberSlot || value == 0 || value == 1;
}

bool IsSelectedMemberSlot(int8_t value) {
    return value == kUnselectedMemberSlot ||
           (value >= 0 && value < kPartySeatCount);
}

}  // namespace

bool IsExactEmptySelectionStateRequest(PacketBuf& packet) {
    if (packet.get_index() != static_cast<int>(sizeof(CS_Header))) {
        return false;
    }
    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
           header->type == ENUM_CMDPACKET_TOURNAMENT_REWARD_SELECT_STATE &&
           header->length == sizeof(CS_Header);
}

bool ReadSelectionRequest(PacketBuf& packet, SelectionRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char card_group = 0u;
    unsigned char reward_kind = 0u;
    if (packet.get_byte(card_group) != 1 ||
        card_group >= kCardGroupCount ||
        packet.get_byte(reward_kind) != 1 ||
        reward_kind >= kRewardKindCount ||
        !HasOnlyPacketTerminator(packet)) {
        return false;
    }

    request->card_group = static_cast<uint8_t>(card_group);
    request->reward_kind = static_cast<uint8_t>(reward_kind);
    cursor_rollback.Commit();
    return true;
}

bool AppendSelectionStateBody(InterfacePacketBuf& packet,
                              const int8_t* seat_states,
                              size_t state_count) {
    if (!seat_states || state_count != kSelectionStateValueCount) {
        return false;
    }
    for (size_t index = 0; index < state_count; ++index) {
        if (!IsSelectionStateValue(seat_states[index])) {
            return false;
        }
    }
    for (size_t index = 0; index < state_count; ++index) {
        if (packet.put_byte(static_cast<int>(seat_states[index])) != 1) {
            return false;
        }
    }
    return true;
}

bool AppendSelectionBody(InterfacePacketBuf& packet,
                         const int8_t* selected_member_slots,
                         size_t selection_count) {
    if (!selected_member_slots || selection_count != kSelectionValueCount) {
        return false;
    }
    for (size_t index = 0; index < selection_count; ++index) {
        if (!IsSelectedMemberSlot(selected_member_slots[index])) {
            return false;
        }
    }
    for (int card_group = 0; card_group < kCardGroupCount; ++card_group) {
        if (packet.put_byte(kRewardKindCount) != 1) {
            return false;
        }
        for (int reward_kind = 0; reward_kind < kRewardKindCount;
             ++reward_kind) {
            const size_t index =
                static_cast<size_t>(card_group * kRewardKindCount +
                                    reward_kind);
            if (packet.put_byte(
                    static_cast<int>(selected_member_slots[index])) != 1) {
                return false;
            }
        }
    }
    return true;
}

bool IsCardGroupEnabled(uint8_t card_group, bool tournament_victory) {
    if (card_group >= kCardGroupCount) {
        return false;
    }
    return card_group == 0u || tournament_victory;
}

bool IsRequiredSelectionComplete(bool tournament_victory,
                                 bool base_group_complete,
                                 bool winner_group_complete) {
    return base_group_complete &&
           (!tournament_victory || winner_group_complete);
}

}  // namespace tournament_reward
