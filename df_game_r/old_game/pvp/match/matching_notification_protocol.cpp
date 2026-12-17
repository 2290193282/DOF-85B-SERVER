#include "old_game/pvp/match/matching_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace matching_notification_protocol {
namespace {

enum { kMaximumReadyUsers = 6, kMaximumCharacterNameBytes = 255 };

static_assert(ENUM_NOTIPACKET_MATCHING_COMPLETE == 459,
              "MATCHING_COMPLETE notification id changed");
static_assert(ENUM_NOTIPACKET_INTEGRATE_MATCHING_USER_COUNT == 508,
              "INTEGRATE_MATCHING_USER_COUNT notification id changed");
static_assert(ENUM_NOTIPACKET_READY_USER_INFO == 704,
              "READY_USER_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_CANCEL_USER == 705,
              "CANCEL_USER notification id changed");
static_assert(ENUM_NOTIPACKET_CHANNEL_MOVE_FOR_MATCHING == 713,
              "CHANNEL_MOVE_FOR_MATCHING notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsReadyUserValid(const ReadyUserRecord& record) {
    return record.ready_key != 0u && record.character_name_cp936 &&
           record.character_name_length > 0u &&
           record.character_name_length <= kMaximumCharacterNameBytes &&
           record.character_name_length <= static_cast<size_t>(INT_MAX) &&
           memchr(record.character_name_cp936,
                  '\0',
                  record.character_name_length) == 0;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleMatchingCompleteNotification @ 0x00871EF0
// reads u8 matching bound followed by u16 matching mode and stops.
bool BuildMatchingCompleteNotification(PacketGuard& destination,
                                       uint8_t matching_bound,
                                       uint16_t matching_mode) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MATCHING_COMPLETE) != 1 ||
        scratch.put_byte(static_cast<int>(matching_bound)) != 1 ||
        scratch.put_short(static_cast<int>(matching_mode)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleIntegratedMatchingUserCountNotification
// @0x00C62F80 reads {u32 ignored_header,u8 count,count*{u32,u32}}.
// IntegratedMatchingGuidePanel_ApplyUserCountSnapshot @0x00C62D90 never
// references ignored_header.  It uses each first record value only in
// animation_scale = numerator/(500*count), then stores the second value in
// matching-state group 1 as the queued-player count.
bool BuildIntegratedMatchingUserCountNotification(
    PacketGuard& destination,
    uint32_t client_ignored_header,
    const IntegratedMatchingUserCountRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_INTEGRATE_MATCHING_USER_COUNT) != 1 ||
        scratch.put_int(static_cast<int>(client_ignored_header)) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(static_cast<int>(
                records[index].ui_animation_numerator)) != 1 ||
            scratch.put_int(static_cast<int>(
                records[index].queued_player_count)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleReadyUserInfoNotification @ 0x00872200 reads
// the declared counted record and performs no packet read after the loop.
bool BuildReadyUserInfoNotification(PacketGuard& destination,
                                    const ReadyUserRecord* records,
                                    size_t record_count) {
    if (!destination.get() || record_count > kMaximumReadyUsers ||
        (record_count != 0u && !records)) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (!IsReadyUserValid(records[index])) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_READY_USER_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const ReadyUserRecord& record = records[index];
        if (scratch.put_int(static_cast<int>(record.ready_key)) != 1 ||
            scratch.put_int(
                static_cast<int>(record.character_name_length)) != 1 ||
            scratch.put_binary(
                record.character_name_cp936,
                static_cast<int>(record.character_name_length)) != 1 ||
            scratch.put_byte(static_cast<int>(record.lobby_side)) != 1 ||
            scratch.put_byte(static_cast<int>(record.job)) != 1 ||
            scratch.put_byte(static_cast<int>(record.packed_grow_type)) != 1 ||
            scratch.put_short(static_cast<int>(record.level)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleCancelMatchingUserNotification @ 0x00872430
// reads exactly one u32 ready key and stops.
bool BuildCancelUserNotification(PacketGuard& destination,
                                 uint32_t ready_key) {
    if (!destination.get() || ready_key == 0u) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CANCEL_USER) != 1 ||
        scratch.put_int(static_cast<int>(ready_key)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleChannelMoveForMatchingNotification @ 0x00746090
// consumes exactly u8 field0 followed by cohort_id, endpoint_key,
// endpoint_port_like and handoff_id as four u32 values.
bool BuildChannelMoveForMatchingNotification(
    PacketGuard& packet,
    const ChannelMoveForMatchingNotification& notification) {
    if (notification.cohort_id == 0u || notification.handoff_id == 0u ||
        notification.endpoint_port_like > 0xffffu) {
        return false;
    }

    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }

    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CHANNEL_MOVE_FOR_MATCHING) != 1 ||
        staged.put_byte(static_cast<int>(notification.field0)) != 1 ||
        staged.put_int(static_cast<int>(notification.cohort_id)) != 1 ||
        staged.put_int(static_cast<int>(notification.endpoint_key)) != 1 ||
        staged.put_int(
            static_cast<int>(notification.endpoint_port_like)) != 1 ||
        staged.put_int(static_cast<int>(notification.handoff_id)) != 1 ||
        staged.finalize(true) == 0 || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace matching_notification_protocol
