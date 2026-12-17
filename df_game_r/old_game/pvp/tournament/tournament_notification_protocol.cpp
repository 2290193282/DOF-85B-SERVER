#include "old_game/pvp/tournament/tournament_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace tournament_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kTournamentMatrixValueBytes = 6,
    kTournamentDetailRecordBytes = 8,
    kTournamentMapMonsterBytes = 14,
    kTournamentMapItemBytes = 18,
};

static_assert(ENUM_NOTIPACKET_TOURNAMENT_INFO == 387,
              "TOURNAMENT_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_MAP_INFO == 388,
              "TOURNAMENT_MAP_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_CLEAR_REWARD == 389,
              "TOURNAMENT_CLEAR_REWARD notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_JOIN_BEGIN == 684,
              "TOURNAMENT_JOIN_BEGIN notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_JOIN_END == 685,
              "TOURNAMENT_JOIN_END notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_BEGIN == 686,
              "TOURNAMENT_BEGIN notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_END == 687,
              "TOURNAMENT_END notification id changed");
static_assert(ENUM_NOTIPACKET_TOURNAMENT_WINNER == 689,
              "TOURNAMENT_WINNER notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool AddBodyBytes(size_t* body_size, size_t bytes) {
    if (!body_size || *body_size > MaximumBodySize() ||
        bytes > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += bytes;
    return true;
}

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

bool PutTournamentMapMonster(PacketGuard& packet,
                             const TournamentMapMonsterEntry& entry) {
    return packet.put_short(static_cast<int>(entry.monster_unique_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.monster_id)) == 1 &&
           packet.put_short(static_cast<int>(entry.value_u16_0)) == 1 &&
           packet.put_short(static_cast<int>(entry.value_u16_1)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_0)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_1)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_2)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_3)) == 1;
}

bool PutTournamentMapItem(PacketGuard& packet,
                          const TournamentMapItemEntry& entry) {
    return packet.put_byte(static_cast<int>(entry.packet_kind)) == 1 &&
           packet.put_short(static_cast<int>(entry.unique_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.item_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.add_info)) == 1 &&
           packet.put_short(static_cast<int>(entry.avatar_select)) == 1 &&
           packet.put_byte(static_cast<int>(entry.amplify_type)) == 1 &&
           packet.put_short(static_cast<int>(entry.amplify_value)) == 1 &&
           packet.put_short(static_cast<int>(entry.origin_monster_type)) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiTournamentInfo @ 0x00B3CC60 consumes a
// global u8 value_count, four participant matrices, then four detail matrices.
bool BuildTournamentInfoNotification(
    PacketGuard& destination,
    uint16_t tournament_index,
    uint8_t tournament_state,
    const TournamentMatrixGroup groups[kTournamentGroupCount],
    const TournamentDetailGroup detail_groups[kTournamentGroupCount],
    size_t value_count) {
    if (!destination.get() || !groups || !detail_groups ||
        value_count > kMaximumTournamentCount) {
        return false;
    }
    size_t body_size = 4u;
    for (size_t group = 0u; group < kTournamentGroupCount; ++group) {
        if (groups[group].participant_count > kMaximumTournamentCount ||
            (groups[group].participant_count != 0u &&
             !groups[group].participants) ||
            (value_count != 0u && !detail_groups[group].records) ||
            !AddBodyBytes(&body_size, 2u) ||
            !AddBodyBytes(
                &body_size,
                groups[group].participant_count *
                    (1u + value_count * kTournamentMatrixValueBytes)) ||
            !AddBodyBytes(
                &body_size,
                1u + value_count * kTournamentDetailRecordBytes)) {
            return false;
        }
        for (size_t participant = 0u;
             participant < groups[group].participant_count;
             ++participant) {
            if (value_count != 0u &&
                !groups[group].participants[participant].values) {
                return false;
            }
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_TOURNAMENT_INFO) == 1 &&
                 scratch.put_short(static_cast<int>(tournament_index)) == 1 &&
                 scratch.put_byte(static_cast<int>(tournament_state)) == 1 &&
                 scratch.put_byte(static_cast<int>(value_count)) == 1;
    for (size_t group = 0u; built && group < kTournamentGroupCount; ++group) {
        built = scratch.put_byte(
                    static_cast<int>(groups[group].group_state)) == 1 &&
                scratch.put_byte(static_cast<int>(
                    groups[group].participant_count)) == 1;
        for (size_t participant = 0u;
             built && participant < groups[group].participant_count;
             ++participant) {
            const TournamentMatrixParticipant& row =
                groups[group].participants[participant];
            built = scratch.put_byte(
                        static_cast<int>(row.participant_state)) == 1;
            for (size_t value = 0u;
                 built && value < value_count;
                 ++value) {
                built = scratch.put_int(
                            static_cast<int>(row.values[value].value_i32)) == 1 &&
                        scratch.put_short(
                            static_cast<int>(row.values[value].value_u16)) == 1;
            }
        }
    }
    for (size_t group = 0u; built && group < kTournamentGroupCount; ++group) {
        built = scratch.put_byte(
                    static_cast<int>(detail_groups[group].group_state)) == 1;
        for (size_t value = 0u;
             built && value < value_count;
             ++value) {
            const TournamentDetailRecord& record =
                detail_groups[group].records[value];
            built = scratch.put_short(
                        static_cast<int>(record.value_u16)) == 1 &&
                    scratch.put_int(
                        static_cast<int>(record.value_i32)) == 1 &&
                    scratch.put_byte(
                        static_cast<int>(record.value_u8_0)) == 1 &&
                    scratch.put_byte(
                        static_cast<int>(record.value_u8_1)) == 1;
        }
    }
    return built && FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiTournamentMapInfo @ 0x00B40710 reads the
// fixed 8-byte prefix.  Detail states 1/2 add counted 14-byte monster and
// 18-byte item records, plus the final tail byte.
bool BuildTournamentMapInfoNotification(
    PacketGuard& destination,
    uint8_t map_position_x,
    uint8_t map_position_y,
    int32_t random_map_seed,
    uint8_t entry_flag,
    uint8_t detail_state,
    uint16_t map_index,
    const TournamentMapMonsterEntry* monsters,
    size_t monster_count,
    const TournamentMapItemEntry* items,
    size_t item_count,
    uint8_t tail_flag) {
    const bool has_detail = detail_state == 1u || detail_state == 2u;
    if (!destination.get() || monster_count > kMaximumTournamentCount ||
        item_count > kMaximumTournamentCount ||
        (monster_count != 0u && !monsters) ||
        (item_count != 0u && !items) ||
        (!has_detail && (monster_count != 0u || item_count != 0u))) {
        return false;
    }
    size_t body_size = 8u;
    if (has_detail &&
        (!AddBodyBytes(&body_size, 5u) ||
         !AddBodyBytes(&body_size,
                       monster_count * kTournamentMapMonsterBytes) ||
         !AddBodyBytes(&body_size,
                       item_count * kTournamentMapItemBytes))) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_TOURNAMENT_MAP_INFO) == 1 &&
                 scratch.put_byte(static_cast<int>(map_position_x)) == 1 &&
                 scratch.put_byte(static_cast<int>(map_position_y)) == 1 &&
                 scratch.put_int(static_cast<int>(random_map_seed)) == 1 &&
                 scratch.put_byte(static_cast<int>(entry_flag)) == 1 &&
                 scratch.put_byte(static_cast<int>(detail_state)) == 1;
    if (built && has_detail) {
        built = scratch.put_short(static_cast<int>(map_index)) == 1 &&
                scratch.put_byte(static_cast<int>(monster_count)) == 1;
        for (size_t index = 0u; built && index < monster_count; ++index) {
            built = PutTournamentMapMonster(scratch, monsters[index]);
        }
        if (built) {
            built = scratch.put_byte(static_cast<int>(item_count)) == 1;
        }
        for (size_t index = 0u; built && index < item_count; ++index) {
            built = PutTournamentMapItem(scratch, items[index]);
        }
        if (built) {
            built = scratch.put_byte(static_cast<int>(tail_flag)) == 1;
        }
    }
    return built && FinalizeAndCommit(destination, scratch);
}

static bool BuildEmptyTournamentLifecycleNotification(
    PacketGuard& destination,
    int packet_id) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handlers 0x00B2F4B0/4C0/4D0/4E0 consume no body.
bool BuildTournamentJoinBeginNotification(PacketGuard& destination) {
    return BuildEmptyTournamentLifecycleNotification(
        destination, ENUM_NOTIPACKET_TOURNAMENT_JOIN_BEGIN);
}

bool BuildTournamentJoinEndNotification(PacketGuard& destination) {
    return BuildEmptyTournamentLifecycleNotification(
        destination, ENUM_NOTIPACKET_TOURNAMENT_JOIN_END);
}

bool BuildTournamentBeginNotification(PacketGuard& destination) {
    return BuildEmptyTournamentLifecycleNotification(
        destination, ENUM_NOTIPACKET_TOURNAMENT_BEGIN);
}

bool BuildTournamentEndNotification(PacketGuard& destination) {
    return BuildEmptyTournamentLifecycleNotification(
        destination, ENUM_NOTIPACKET_TOURNAMENT_END);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2F590 reads two consecutive i32 values.
bool BuildTournamentWinnerNotification(
    PacketGuard& destination,
    const TournamentWinnerNotification& notification) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TOURNAMENT_WINNER) != 1 ||
        scratch.put_int(notification.opaque_value) != 1 ||
        scratch.put_int(notification.winner_display_slot) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace tournament_notification_protocol
