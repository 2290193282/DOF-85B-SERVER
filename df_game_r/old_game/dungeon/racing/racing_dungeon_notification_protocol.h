#ifndef OLDSRV_OLD_GAME_DUNGEON_RACING_RACING_DUNGEON_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_RACING_RACING_DUNGEON_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace racing_dungeon {

struct RacingDungeonResultRecord {
    uint16_t member_unique_id;
    uint8_t rank;
    uint32_t elapsed_milliseconds;
};

// Registered target NOTI469 has an empty body.  Failure leaves destination
// unchanged.
bool BuildEnterRacingDungeonFailNotification(PacketGuard& destination);

// Registered target NOTI470 body:
// u8 count; repeat count {u16 member_unique_id; u8 rank; u32 elapsed_ms}.
// Failure leaves destination unchanged.
bool BuildRacingDungeonGoalInPlayerNotification(
    PacketGuard& destination,
    const RacingDungeonResultRecord* records,
    size_t record_count);

// Registered target NOTI471 has the same counted result body as NOTI470.
// Failure leaves destination unchanged.
bool BuildRacingDungeonPlayResultNotification(
    PacketGuard& destination,
    const RacingDungeonResultRecord* records,
    size_t record_count);

// Registered target NOTI472 body: one u8 queue/join count.
// Failure leaves destination unchanged.
bool BuildRacingDungeonJoinCountNotification(PacketGuard& destination,
                                              uint8_t join_count);

// Registered target NOTI759 body: one little-endian u16 enter count.
// The authoritative producer is deliberately selected by the caller.
// Failure leaves destination unchanged.
bool BuildRacingDungeonEnterCountNotification(PacketGuard& destination,
                                               uint16_t enter_count);

}  // namespace racing_dungeon

#endif  // OLDSRV_OLD_GAME_DUNGEON_RACING_RACING_DUNGEON_NOTIFICATION_PROTOCOL_H_
