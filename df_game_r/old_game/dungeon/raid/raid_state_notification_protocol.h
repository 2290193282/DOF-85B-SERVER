#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace raid {

struct RaidSymbolValue {
    int32_t symbol_id;
    int32_t symbol_value;
};

struct RaidDungeonParticipationEntry {
    int32_t dungeon_id;
    int32_t operation;
    const int32_t* member_user_ids;
    size_t member_count;
};

struct RaidDungeonStateEntry {
    int32_t dungeon_id;
    int32_t dungeon_state;
};

// NOTI581: int32 target_object_id, int32 behavior_id.
bool BuildRaidDoBehaviorNotification(PacketBuf& destination,
                                     int32_t target_object_id,
                                     int32_t behavior_id);

// NOTI582: int32 count followed by count int32/int32 symbol pairs.
// The ordinary list rejects the target client's (0,0) early-termination
// sentinel so a caller cannot accidentally truncate later entries.
bool BuildRaidSetSymbolNotification(PacketBuf& destination,
                                    const RaidSymbolValue* symbols,
                                    size_t symbol_count);
bool BuildRaidClearSymbolsNotification(PacketBuf& destination);

// NOTI583: counted dungeon participation rows with a nested member-id list.
bool BuildRaidDungeonParticipationInfoNotification(
    PacketBuf& destination,
    const RaidDungeonParticipationEntry* entries,
    size_t entry_count);

// NOTI584: reserved zero, counted dungeon/state pairs.  The target reader
// consumes no trailing infection/context field.
bool BuildRaidDungeonStateNotification(
    PacketBuf& destination,
    const RaidDungeonStateEntry* states,
    size_t state_count);

// NOTI585: dungeon id, reserved zero, new dungeon state.
bool BuildRaidChangeDungeonStateNotification(PacketBuf& destination,
                                             int32_t dungeon_id,
                                             int32_t dungeon_state);

// NOTI586: state and state argument.  Only states 0..4 have target-client
// control-flow evidence; the argument remains an opaque protocol value.
bool BuildRaidStateNotification(PacketBuf& destination,
                                int32_t raid_state,
                                int32_t state_argument);

// NOTI587: message type, uint32 byte length, then encoded client bytes.
// The target reader's scratch path accepts fewer than 256 bytes.
bool BuildRaidMessageNotification(PacketBuf& destination,
                                  uint8_t message_type,
                                  const char* encoded_text,
                                  size_t encoded_length);

// NOTI588: uint16 member id and uint8 state.  Only state zero has a proven
// client-side cleanup meaning; nonzero values remain opaque on this boundary.
bool BuildRaidMemberStateNotification(PacketBuf& destination,
                                      uint16_t member_user_id,
                                      uint8_t member_state);

// NOTI595: two signed timer-key dwords, absolute end epoch seconds and the
// duration in seconds.  The target stores [end-duration,end] under the key.
bool BuildRaidSetTimerNotification(PacketBuf& destination,
                                   int32_t timer_key0,
                                   int32_t timer_key1,
                                   int32_t end_epoch_seconds,
                                   int32_t duration_seconds);

// NOTI596: one timer-type byte followed by signed remaining seconds.  The
// target converts this to a local timeGetTime deadline.
bool BuildRaidRemainTimeNotification(PacketBuf& destination,
                                     uint8_t timer_type,
                                     int32_t remaining_seconds);

// NOTI622: two non-empty i32-length-prefixed client-encoded strings.  The
// target uses them only as arguments to localized notice 60454; this codec
// deliberately does not claim or mutate a Raid-buff lifecycle.
bool BuildClearRaidBuffNotification(PacketBuf& destination,
                                    const char* first_argument_cp936,
                                    size_t first_argument_length,
                                    const char* second_argument_cp936,
                                    size_t second_argument_length);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_NOTIFICATION_PROTOCOL_H_
