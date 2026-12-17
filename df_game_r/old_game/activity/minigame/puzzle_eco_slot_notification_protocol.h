#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINIGAME_PUZZLE_ECO_SLOT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINIGAME_PUZZLE_ECO_SLOT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace activity {
namespace minigame {

enum {
    kEcoEventRewardPairCount = 6,
};

struct PuzzleGameInfoNotification {
    uint16_t state_value_00;
    uint32_t opaque_value_02;
    uint32_t opaque_value_06;
    uint16_t progress_value_0a;
    uint16_t opaque_value_0c;
};

struct EcoEventRewardPair {
    int32_t item_template_id;
    int32_t quantity;
};

struct EcoEventResponseNotification {
    // The target consumer proves only branch/storage roles for these values.
    // Keep neutral names until an authoritative event transaction is found.
    int32_t branch_value_00;
    int32_t branch_value_04;
    int32_t message_selector_08;
    int32_t ui_value_0c;
    int32_t opaque_value_10;
    int16_t inventory_index;
    uint16_t opaque_value_16;
    int32_t expected_item_template_id;
    uint32_t resulting_stack_count;
    EcoEventRewardPair rewards[kEcoEventRewardPairCount];
};

struct EventSlotMachineDataNotification {
    int32_t value_00;
    int32_t value_04;
    int32_t value_08;
};

bool BuildPuzzleGameInfoNotification(
    PacketGuard& destination,
    const PuzzleGameInfoNotification& notification);

bool BuildEcoEventResponseNotification(
    PacketGuard& destination,
    const EcoEventResponseNotification& notification);

bool BuildEventSlotMachineDataNotification(
    PacketGuard& destination,
    const EventSlotMachineDataNotification& notification);

}  // namespace minigame
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINIGAME_PUZZLE_ECO_SLOT_NOTIFICATION_PROTOCOL_H_
