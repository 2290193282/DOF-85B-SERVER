#include "old_game/activity/schedule/event_state_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace event_state {
namespace {

enum {
    kMaximumEventViewPageBytes = 20479,
    kMaximumRevenueSanctionTextBytes = 1024,
};

static_assert(ENUM_NOTIPACKET_EVENT_VIEW_PAGE_INFO == 788,
              "event view-page notification id changed");
static_assert(ENUM_NOTIPACKET_MONSTER_CATCH == 789,
              "monster-catch notification id changed");
static_assert(ENUM_NOTIPACKET_SEVENTH_MISSION_INFO == 790,
              "seventh-mission notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_MOON_FESTIVAL_DATA == 792,
              "Moon Festival notification id changed");
static_assert(ENUM_NOTIPACKET_FIRST_BUY == 794,
              "first-buy notification id changed");
static_assert(ENUM_NOTIPACKET_CHAIN_LETTERS_INFO == 797,
              "chain-letter information notification id changed");
static_assert(ENUM_NOTIPACKET_RECEIVE_CHAIN_LETTERS == 798,
              "chain-letter receive notification id changed");
static_assert(ENUM_NOTIPACKET_REVENUE_SANCTION == 799,
              "revenue-sanction notification id changed");
static_assert(ENUM_NOTIPACKET_LET_ME_HELP_YOU_FRIEND == 825,
              "friend-help notification id changed");
static_assert(ENUM_NOTIPACKET_DNF_SPY_FAN_ACHIEVEMENT == 826,
              "DNF Spy Fan achievement notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // Do not expose a header-only or partially written notification when a
    // body write or finalization step fails.
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsRevenueSanctionTextValid(
    const RevenueSanctionNotification& notification) {
    if (!notification.title_utf16le ||
        notification.title_utf16le_length < 2u ||
        notification.title_utf16le_length >
            kMaximumRevenueSanctionTextBytes ||
        (notification.title_utf16le_length & 1u) != 0u ||
        notification.title_utf16le[
            notification.title_utf16le_length - 2u] != 0u ||
        notification.title_utf16le[
            notification.title_utf16le_length - 1u] != 0u ||
        !notification.reason_cp936 ||
        notification.reason_cp936_length == 0u ||
        notification.reason_cp936_length >
            kMaximumRevenueSanctionTextBytes ||
        memchr(notification.reason_cp936,
               '\0',
               notification.reason_cp936_length) != 0) {
        return false;
    }
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: the registered NOTI616 handler at VA 0x009952B0
// consumes exactly one byte and returns without assigning it to client state.
bool BuildCharacterRewardAsLevelEventInfoNotification(
    PacketGuard& destination,
    const CharacterRewardAsLevelEventInfoNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CHARAC_REWARD_AS_LEVEL_EVENT_INFO) != 1 ||
        scratch.put_byte(
            static_cast<int>(notification.opaque_event_info)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: the registered NOTI619 handler at VA 0x00B67900
// consumes exactly one little-endian u16 and returns without storing it.
bool BuildEventEndNotification(
    PacketGuard& destination,
    const EventEndNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_END) != 1 ||
        scratch.put_short(
            static_cast<int>(notification.opaque_event_end_value)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: the registered NOTI870 wrapper at VA 0x009665E0
// resolves its event UI object and tail-jumps to VA 0x00966490.  That reader
// consumes one four-byte binary block, then projects byte0..byte3 in order.
bool BuildPhoenixWeaponEventDataNotification(
    PacketGuard& destination,
    const PhoenixWeaponEventDataNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_PHOENIX_WEAPON_EVENT_DATA) != 1 ||
        scratch.put_byte(static_cast<int>(notification.opaque_value_0)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.opaque_value_1)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.opaque_value_2)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.opaque_value_3)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventViewPageInfo @ 0x00B46400
// consumes one i32-length-prefixed blob into a 20480-byte stack buffer.  The
// builder reserves one byte of headroom and never publishes a partial blob.
bool BuildEventViewPageInfoNotification(
    PacketGuard& destination,
    const EventViewPageInfoNotification& notification) {
    if (!destination.get() || !notification.page_blob ||
        notification.page_blob_length == 0u ||
        notification.page_blob_length > kMaximumEventViewPageBytes) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_VIEW_PAGE_INFO) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.page_blob_length)) != 1 ||
        scratch.put_binary(
            notification.page_blob,
            static_cast<int>(notification.page_blob_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiMonsterCatch @ 0x00B2F960 consumes u8
// catch_state.  It consumes the i32 token only when state equals one.
bool BuildMonsterCatchNotification(
    PacketGuard& destination,
    const MonsterCatchNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MONSTER_CATCH) != 1 ||
        scratch.put_byte(static_cast<int>(notification.catch_state)) != 1 ||
        (notification.catch_state == 1u &&
         scratch.put_int(notification.event_token) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiSeventhMissionInfo @ 0x009578A0 consumes
// i32 count, then count fixed 12-byte records in the order encoded below.
bool BuildSeventhMissionInfoNotification(
    PacketGuard& destination,
    const SeventhMissionRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > static_cast<size_t>(INT_MAX) ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SEVENTH_MISSION_INFO) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const SeventhMissionRecord& record = records[index];
        if (scratch.put_int(record.mission_id) != 1 ||
            scratch.put_int(record.progress_value) != 1 ||
            scratch.put_byte(static_cast<int>(record.mission_state)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_tail_09)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_tail_0a)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_tail_0b)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventMoonFestivalData @ 0x00962D80
// consumes one exact eight-byte body.  The first u32 drives a milliseconds
// timer; the remaining four bytes are retained without inferred semantics.
bool BuildEventMoonFestivalDataNotification(
    PacketGuard& destination,
    const EventMoonFestivalDataNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_MOON_FESTIVAL_DATA) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.remaining_seconds)) != 1 ||
        scratch.put_short(
            static_cast<int>(notification.opaque_event_value)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.event_state)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.opaque_tail)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiFirstBuy @ 0x00BCE1E0 consumes exactly one
// i32 and stores it in the first-buy singleton state.
bool BuildFirstBuyNotification(PacketGuard& destination, int32_t state) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_FIRST_BUY) != 1 ||
        scratch.put_int(state) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiChainLettersInfo @ 0x0092B260 consumes one
// exact six-byte body and projects it as three consecutive u16 values.
bool BuildChainLettersInfoNotification(
    PacketGuard& destination,
    const ChainLettersInfoNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CHAIN_LETTERS_INFO) != 1 ||
        scratch.put_short(
            static_cast<int>(notification.sequence_value_0)) != 1 ||
        scratch.put_short(
            static_cast<int>(notification.sequence_value_1)) != 1 ||
        scratch.put_short(static_cast<int>(
            notification.rewardable_count_or_state)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiReceiveChainLetters @ 0x0092A010 consumes
// exactly one i32 received-letter sequence and no conditional tail.
bool BuildReceiveChainLettersNotification(
    PacketGuard& destination,
    int32_t received_sequence) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RECEIVE_CHAIN_LETTERS) != 1 ||
        scratch.put_int(received_sequence) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiRevenueSanction @ 0x00B56910 consumes u32
// seconds, i32 state, an i32-length UTF-16LE title, and an i32-length CP936
// reason.  Both client length gates cap their corresponding byte spans at
// 1024; this writer also enforces safe termination before publication.
bool BuildRevenueSanctionNotification(
    PacketGuard& destination,
    const RevenueSanctionNotification& notification) {
    if (!destination.get() || !IsRevenueSanctionTextValid(notification)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_REVENUE_SANCTION) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.remaining_seconds)) != 1 ||
        scratch.put_int(notification.sanction_state) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.title_utf16le_length)) != 1 ||
        scratch.put_binary(
            reinterpret_cast<const char*>(notification.title_utf16le),
            static_cast<int>(notification.title_utf16le_length)) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.reason_cp936_length)) != 1 ||
        scratch.put_binary(
            notification.reason_cp936,
            static_cast<int>(notification.reason_cp936_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiLetMeHelpYouFriend @ 0x00BCC2C0 consumes
// exactly two i32 fields and uses the second as the enabled/state branch.
bool BuildLetMeHelpYouFriendNotification(
    PacketGuard& destination,
    int32_t friend_help_count,
    int32_t help_state) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_LET_ME_HELP_YOU_FRIEND) != 1 ||
        scratch.put_int(friend_help_count) != 1 ||
        scratch.put_int(help_state) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiDnfSpyFanAchievement @ 0x00B46550
// consumes exactly two i32 fields and stores field 1 in a map keyed by field 0.
bool BuildDnfSpyFanAchievementNotification(
    PacketGuard& destination,
    int32_t achievement_key,
    int32_t progress_value) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DNF_SPY_FAN_ACHIEVEMENT) != 1 ||
        scratch.put_int(achievement_key) != 1 ||
        scratch.put_int(progress_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace event_state
}  // namespace activity
