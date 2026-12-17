#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class InterfacePacketBuf;
class PacketBuf;

namespace tournament_reward {

enum {
    kCardGroupCount = 2,
    kRewardKindCount = 2,
    kPartySeatCount = 4,
    kSelectionStateValueCount = 8,
    kSelectionValueCount = kCardGroupCount * kRewardKindCount,
};

const int8_t kUnselectedMemberSlot = -1;

struct SelectionRequest {
    uint8_t card_group;
    uint8_t reward_kind;
};

// CMD458 has no packet-specific request body.  This checks the semantic C2S
// header length rather than the bound cipher buffer's padded physical tail.
bool IsExactEmptySelectionStateRequest(PacketBuf& packet);

// Reads the complete CMD459 packet-specific request body and rejects a
// truncated frame, an unsupported group/kind, or any appended byte.
bool ReadSelectionRequest(PacketBuf& packet, SelectionRequest* request);

// Appends the eight CMD458 packet-specific success bytes.  Valid values are
// -1 (wire 0xff), 0, and 1.
bool AppendSelectionStateBody(InterfacePacketBuf& packet,
                              const int8_t* seat_states,
                              size_t state_count);

// Appends the CMD459 packet-specific success grammar in group-major order:
// [count=2, group0 slots x2, count=2, group1 slots x2].  Each slot is -1
// (wire 0xff) or a party member slot in the range 0..3.
bool AppendSelectionBody(InterfacePacketBuf& packet,
                         const int8_t* selected_member_slots,
                         size_t selection_count);

// The base reward group is available after every tournament clear.  The
// second reward group is available only for the tournament winner.
bool IsCardGroupEnabled(uint8_t card_group, bool tournament_victory);

// Completion follows the same active-group policy as CMD458 and CMD459.
bool IsRequiredSelectionComplete(bool tournament_victory,
                                 bool base_group_complete,
                                 bool winner_group_complete);

}  // namespace tournament_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_PROTOCOL_H_
