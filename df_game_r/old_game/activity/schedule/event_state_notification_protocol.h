#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_STATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace activity {
namespace event_state {

struct CharacterRewardAsLevelEventInfoNotification {
    // The registered client consumes this byte but does not use it locally.
    // The authoritative activity owner must supply it; transport does not
    // infer an active/inactive meaning.
    uint8_t opaque_event_info;
};

struct EventEndNotification {
    // The registered client consumes this value but does not use it locally.
    // Keep the field opaque until the event owner proves whether it is an
    // event id or another event-end key.
    uint16_t opaque_event_end_value;
};

struct PhoenixWeaponEventDataNotification {
    // The target reader consumes four consecutive bytes and stores them in
    // this order.  Their business meanings are deliberately not guessed.
    uint8_t opaque_value_0;
    uint8_t opaque_value_1;
    uint8_t opaque_value_2;
    uint8_t opaque_value_3;
};

struct EventViewPageInfoNotification {
    const char* page_blob;
    size_t page_blob_length;
};

struct MonsterCatchNotification {
    uint8_t catch_state;
    // Present on wire only when catch_state == 1.
    int32_t event_token;
};

struct SeventhMissionRecord {
    int32_t mission_id;
    int32_t progress_value;
    uint8_t mission_state;
    // The handler consumes all three bytes but does not prove their meanings.
    uint8_t opaque_tail_09;
    uint8_t opaque_tail_0a;
    uint8_t opaque_tail_0b;
};

struct EventMoonFestivalDataNotification {
    uint32_t remaining_seconds;
    uint16_t opaque_event_value;
    uint8_t event_state;
    uint8_t opaque_tail;
};

struct ChainLettersInfoNotification {
    // The client computes sequence_value_0 - sequence_value_1.
    uint16_t sequence_value_0;
    uint16_t sequence_value_1;
    uint16_t rewardable_count_or_state;
};

struct RevenueSanctionNotification {
    uint32_t remaining_seconds;
    int32_t sanction_state;
    // The client treats this as UTF-16LE.  The encoded byte span must include
    // its two-byte terminator so the client's wcslen path stays in bounds.
    const uint8_t* title_utf16le;
    size_t title_utf16le_length;
    // This byte string is converted from the runtime CN code page after the
    // client appends its own one-byte terminator.
    const char* reason_cp936;
    size_t reason_cp936_length;
};

bool BuildCharacterRewardAsLevelEventInfoNotification(
    PacketGuard& destination,
    const CharacterRewardAsLevelEventInfoNotification& notification);

bool BuildEventEndNotification(
    PacketGuard& destination,
    const EventEndNotification& notification);

bool BuildPhoenixWeaponEventDataNotification(
    PacketGuard& destination,
    const PhoenixWeaponEventDataNotification& notification);

bool BuildEventViewPageInfoNotification(
    PacketGuard& destination,
    const EventViewPageInfoNotification& notification);

bool BuildMonsterCatchNotification(
    PacketGuard& destination,
    const MonsterCatchNotification& notification);

bool BuildSeventhMissionInfoNotification(
    PacketGuard& destination,
    const SeventhMissionRecord* records,
    size_t record_count);

bool BuildEventMoonFestivalDataNotification(
    PacketGuard& destination,
    const EventMoonFestivalDataNotification& notification);

bool BuildFirstBuyNotification(PacketGuard& destination, int32_t state);

bool BuildChainLettersInfoNotification(
    PacketGuard& destination,
    const ChainLettersInfoNotification& notification);

bool BuildReceiveChainLettersNotification(
    PacketGuard& destination,
    int32_t received_sequence);

bool BuildRevenueSanctionNotification(
    PacketGuard& destination,
    const RevenueSanctionNotification& notification);

bool BuildLetMeHelpYouFriendNotification(
    PacketGuard& destination,
    int32_t friend_help_count,
    int32_t help_state);

bool BuildDnfSpyFanAchievementNotification(
    PacketGuard& destination,
    int32_t achievement_key,
    int32_t progress_value);

}  // namespace event_state
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_STATE_NOTIFICATION_PROTOCOL_H_
