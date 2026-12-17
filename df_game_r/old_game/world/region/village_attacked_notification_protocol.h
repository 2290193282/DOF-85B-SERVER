#ifndef OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_ATTACKED_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_ATTACKED_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace village_attacked {

enum {
    kMaximumVillageMonsterEntries = 255,
};

// The target client stores the list record as a 0x1a-byte in-memory value,
// but its wire order places state before the position and attribute fields.
// Attribute names intentionally retain the proven client-structure offsets;
// no gameplay meaning is assigned without an authoritative source owner.
struct VillageMonsterListEntry {
    uint16_t unique_id;
    int32_t monster_id;
    uint8_t state;
    uint16_t position_x;
    uint16_t position_y;
    uint16_t attribute_0e;
    uint16_t attribute_10;
    uint16_t attribute_12;
    uint16_t attribute_14;
    uint8_t presentation_state;
    uint16_t attribute_18;
};

struct VillageMonsterPositionEntry {
    uint16_t unique_id;
    uint16_t position_x;
    uint16_t position_y;
};

struct VillageMonsterListUpdate {
    uint8_t update_kind;
    uint16_t unique_id;
    uint16_t attribute_12;
    uint16_t attribute_14;
    uint8_t presentation_state;
    uint16_t attribute_18;
};

struct VillageAttackProgress {
    int32_t value_1;
    int32_t value_2;
    int32_t value_3;
};

struct VillageAttackStartState {
    VillageAttackProgress progress;
    int32_t personal_progress_value;
};

// NOTI246 initializes the final +0x18 attribute to zero client-side and does
// not carry it on the wire. Keep a distinct type so the absent field cannot
// accidentally be serialized.
struct VillageMonsterCreateEntry {
    uint16_t unique_id;
    int32_t monster_id;
    uint8_t state;
    uint16_t position_x;
    uint16_t position_y;
    uint16_t attribute_0e;
    uint16_t attribute_10;
    uint16_t attribute_12;
    uint16_t attribute_14;
    uint8_t presentation_state;
};

struct VillageMonsterFightFeatureResult {
    uint8_t status;
    int32_t value;
};

struct VillageAttackedCombineNotification {
    uint8_t operation;
    uint8_t state;
    int32_t value;
    int32_t reward_item_id;
};

bool BuildVillageMonsterListNotification(
    PacketBuf& packet,
    const VillageMonsterListEntry* entries,
    size_t entry_count);
bool BuildVillageMonsterPositionNotification(
    PacketBuf& packet,
    const VillageMonsterPositionEntry* entries,
    size_t entry_count);
bool BuildUpdateVillageMonsterListNotification(
    PacketBuf& packet,
    const VillageMonsterListUpdate& update);

// A positive first value selects the four-byte countdown form and requires
// start_state == 0. A non-positive marker selects the 20-byte start-state
// form and requires start_state != 0.
bool BuildStartVillageAttackedNotification(
    PacketBuf& packet,
    int32_t countdown_or_start_marker,
    const VillageAttackStartState* start_state);

bool BuildFightVillageMonsterNotification(PacketBuf& packet);
bool BuildTakeScreenShotNotification(PacketBuf& packet,
                                     int32_t capture_value);
bool BuildCreateVillageMonsterNotification(
    PacketBuf& packet,
    const VillageMonsterCreateEntry& entry);
bool BuildUpdateVillageAttackedNotification(
    PacketBuf& packet,
    const VillageAttackProgress& progress);
bool BuildStartedVillageAttackedNotification(
    PacketBuf& packet,
    const VillageAttackProgress& progress,
    int32_t personal_progress_value);

// The feature tail is controlled by the target client's feature 0x173. A
// caller must pass it exactly when that feature is enabled for the recipient.
bool BuildFinishVillageMonsterFightingNotification(
    PacketBuf& packet,
    uint8_t fight_clear,
    int32_t personal_progress_value,
    const VillageMonsterFightFeatureResult* feature_result);

// NOTI242 has no packet-specific body bytes in the target client.
bool AppendEndVillageAttackedNotificationBody(PacketBuf& packet);
bool BuildEndVillageAttackedNotification(PacketBuf& packet);

// NOTI531: one i32 personal-state value.
bool BuildVillageAttackedMyInfoNotification(PacketBuf& packet,
                                            int32_t personal_state_value);

bool BuildVillageAttackedCombineNotification(
    PacketBuf& packet,
    const VillageAttackedCombineNotification& notification);

}  // namespace village_attacked

#endif  // OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_ATTACKED_NOTIFICATION_PROTOCOL_H_
