#include "old_game/world/region/village_attacked_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>
#include <stddef.h>

namespace village_attacked {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kByteWireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
    kVillageMonsterListEntryWireBytes = 22,
    kVillageMonsterPositionEntryWireBytes = 6,
    kVillageMonsterListUpdateWireBytes = 10,
    kVillageMonsterCreateEntryWireBytes = 20,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_VILLAGE_MONSTER_LIST == 238,
              "VILLAGE_MONSTER_LIST notification id changed");
static_assert(ENUM_NOTIPACKET_VILLAGE_MONSTER_POSITION == 239,
              "VILLAGE_MONSTER_POSITION notification id changed");
static_assert(ENUM_NOTIPACKET_UPDATE_VILLAGE_MONSTER_LIST == 240,
              "UPDATE_VILLAGE_MONSTER_LIST notification id changed");
static_assert(ENUM_NOTIPACKET_START_VILLAGE_ATTACKED == 241,
              "START_VILLAGE_ATTACKED notification id changed");
static_assert(ENUM_NOTIPACKET_END_VILLAGE_ATTACKED == 242,
              "END_VILLAGE_ATTACKED notification id changed");
static_assert(ENUM_NOTIPACKET_FIGHT_VILLAGE_MONSTER == 243,
              "FIGHT_VILLAGE_MONSTER notification id changed");
static_assert(ENUM_NOTIPACKET_TAKE_SCREEN_SHOT == 244,
              "TAKE_SCREEN_SHOT notification id changed");
static_assert(ENUM_NOTIPACKET_CREATE_VILLAGE_MONSTER == 246,
              "CREATE_VILLAGE_MONSTER notification id changed");
static_assert(ENUM_NOTIPACKET_UPDATE_VILLAGE_ATTACKED == 247,
              "UPDATE_VILLAGE_ATTACKED notification id changed");
static_assert(ENUM_NOTIPACKET_STARTED_VILLAGE_ATTACKED == 248,
              "STARTED_VILLAGE_ATTACKED notification id changed");
static_assert(ENUM_NOTIPACKET_FINISH_VILLAGE_MONSTER_FIGHTING == 249,
              "FINISH_VILLAGE_MONSTER_FIGHTING notification id changed");
static_assert(ENUM_NOTIPACKET_VILLAGE_ATTACKED_MY_INFO == 531,
              "VILLAGE_ATTACKED_MY_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_VILLAGE_ATTACKED_COMBINE == 662,
              "VILLAGE_ATTACKED_COMBINE notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t* body_size, size_t byte_count) {
    if (!body_size || *body_size > MaximumBodySize() ||
        byte_count > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += byte_count;
    return true;
}

bool HasWriteCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 && index <= PacketBuf::PACKET_BUFFER_LIMIT &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index);
}

bool HasAppendCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 &&
           index <= PacketBuf::PACKET_BUFFER_LIMIT -
                        kPacketIntegrityReserveBytes &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index -
                             kPacketIntegrityReserveBytes);
}

bool BeginNotification(PacketBuf& packet,
                       int packet_id,
                       size_t body_size) {
    return body_size <= MaximumBodySize() && packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& packet, size_t body_size) {
    return packet.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(body_size) &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    PacketBuf& committed = destination;
    committed.clear();
    committed.copy(*candidate);
    return committed.is_finallized() &&
           committed.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

// Retained for the already-closed NOTI242 owner.  That prior evidence batch
// validates this stack-scratch spelling independently of the heap candidates
// used by the variable-length notifications in this provider.
bool FinalizeNotification(PacketBuf& destination, PacketBuf& scratch) {
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildEmptyNotification(PacketBuf& packet, int packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = BeginNotification(*candidate, packet_id, 0u) &&
                       FinalizeCandidate(*candidate, 0u);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool AppendVillageMonsterListEntryBody(
    PacketBuf& packet,
    const VillageMonsterListEntry& entry) {
    return HasAppendCapacity(packet, kVillageMonsterListEntryWireBytes) &&
           packet.put_short(static_cast<int>(entry.unique_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.monster_id)) == 1 &&
           packet.put_byte(static_cast<int>(entry.state)) == 1 &&
           packet.put_short(static_cast<int>(entry.position_x)) == 1 &&
           packet.put_short(static_cast<int>(entry.position_y)) == 1 &&
           packet.put_short(static_cast<int>(entry.attribute_0e)) == 1 &&
           packet.put_short(static_cast<int>(entry.attribute_10)) == 1 &&
           packet.put_short(static_cast<int>(entry.attribute_12)) == 1 &&
           packet.put_short(static_cast<int>(entry.attribute_14)) == 1 &&
           packet.put_byte(
               static_cast<int>(entry.presentation_state)) == 1 &&
           packet.put_short(static_cast<int>(entry.attribute_18)) == 1;
}

bool AppendVillageMonsterPositionEntryBody(
    PacketBuf& packet,
    const VillageMonsterPositionEntry& entry) {
    return HasAppendCapacity(packet, kVillageMonsterPositionEntryWireBytes) &&
           packet.put_short(static_cast<int>(entry.unique_id)) == 1 &&
           packet.put_short(static_cast<int>(entry.position_x)) == 1 &&
           packet.put_short(static_cast<int>(entry.position_y)) == 1;
}

bool AppendVillageAttackProgressBody(PacketBuf& packet,
                                     const VillageAttackProgress& progress) {
    return HasAppendCapacity(packet, 3u * kInt32WireBytes) &&
           packet.put_int(static_cast<int>(progress.value_1)) == 1 &&
           packet.put_int(static_cast<int>(progress.value_2)) == 1 &&
           packet.put_int(static_cast<int>(progress.value_3)) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: handler 0x00B66490 reads u8 count, then count *
// (u16,i32,u8,6*u16,u8,u16), with no tail field after the loop.
bool BuildVillageMonsterListNotification(
    PacketBuf& packet,
    const VillageMonsterListEntry* entries,
    size_t entry_count) {
    if (entry_count > kMaximumVillageMonsterEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    size_t body_size = kByteWireBytes;
    if (!AddBodyBytes(
            &body_size, entry_count * kVillageMonsterListEntryWireBytes)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_VILLAGE_MONSTER_LIST,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0; built && index < entry_count; ++index) {
        built = AppendVillageMonsterListEntryBody(*candidate, entries[index]);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B67BB0 reads u8 count and exactly
// count * (u16 unique id,u16 x,u16 y).
bool BuildVillageMonsterPositionNotification(
    PacketBuf& packet,
    const VillageMonsterPositionEntry* entries,
    size_t entry_count) {
    if (entry_count > kMaximumVillageMonsterEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    size_t body_size = kByteWireBytes;
    if (!AddBodyBytes(
            &body_size, entry_count * kVillageMonsterPositionEntryWireBytes)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_VILLAGE_MONSTER_POSITION,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0; built && index < entry_count; ++index) {
        built = AppendVillageMonsterPositionEntryBody(
            *candidate, entries[index]);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B66640 reads
// u8,u16,u16,u16,u8,u16, unconditionally and in that order.
bool BuildUpdateVillageMonsterListNotification(
    PacketBuf& packet,
    const VillageMonsterListUpdate& update) {
    const size_t body_size = kVillageMonsterListUpdateWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate,
            ENUM_NOTIPACKET_UPDATE_VILLAGE_MONSTER_LIST,
            body_size) &&
        candidate->put_byte(static_cast<int>(update.update_kind)) == 1 &&
        candidate->put_short(static_cast<int>(update.unique_id)) == 1 &&
        candidate->put_short(static_cast<int>(update.attribute_12)) == 1 &&
        candidate->put_short(static_cast<int>(update.attribute_14)) == 1 &&
        candidate->put_byte(
            static_cast<int>(update.presentation_state)) == 1 &&
        candidate->put_short(static_cast<int>(update.attribute_18)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B667A0 reads one i32; a positive value
// is the exact tail, while a non-positive value requires four more i32.
bool BuildStartVillageAttackedNotification(
    PacketBuf& packet,
    int32_t countdown_or_start_marker,
    const VillageAttackStartState* start_state) {
    const bool countdown_form = countdown_or_start_marker > 0;
    if ((countdown_form && start_state) ||
        (!countdown_form && !start_state)) {
        return false;
    }
    const size_t body_size = countdown_form
        ? static_cast<size_t>(kInt32WireBytes)
        : static_cast<size_t>(5 * kInt32WireBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_START_VILLAGE_ATTACKED,
                     body_size) &&
                 candidate->put_int(
                     static_cast<int>(countdown_or_start_marker)) == 1;
    if (built && !countdown_form) {
        built = AppendVillageAttackProgressBody(
                    *candidate, start_state->progress) &&
                candidate->put_int(static_cast<int>(
                    start_state->personal_progress_value)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B66890 performs no packet read.
bool BuildFightVillageMonsterNotification(PacketBuf& packet) {
    return BuildEmptyNotification(
        packet, ENUM_NOTIPACKET_FIGHT_VILLAGE_MONSTER);
}

// CLIENT_IDA_EVIDENCE: HandleNotiTakeScreenShot @0x00B452D0 reads exactly
// one signed i32 capture value and no packet-specific tail.
bool BuildTakeScreenShotNotification(PacketBuf& packet,
                                     int32_t capture_value) {
    const size_t body_size = kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate, ENUM_NOTIPACKET_TAKE_SCREEN_SHOT, body_size) &&
        candidate->put_int(static_cast<int>(capture_value)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B668B0 reads
// u16,i32,u8,6*u16,u8. Unlike NOTI238, no final attribute_18 is read.
bool BuildCreateVillageMonsterNotification(
    PacketBuf& packet,
    const VillageMonsterCreateEntry& entry) {
    const size_t body_size = kVillageMonsterCreateEntryWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate,
            ENUM_NOTIPACKET_CREATE_VILLAGE_MONSTER,
            body_size) &&
        candidate->put_short(static_cast<int>(entry.unique_id)) == 1 &&
        candidate->put_int(static_cast<int>(entry.monster_id)) == 1 &&
        candidate->put_byte(static_cast<int>(entry.state)) == 1 &&
        candidate->put_short(static_cast<int>(entry.position_x)) == 1 &&
        candidate->put_short(static_cast<int>(entry.position_y)) == 1 &&
        candidate->put_short(static_cast<int>(entry.attribute_0e)) == 1 &&
        candidate->put_short(static_cast<int>(entry.attribute_10)) == 1 &&
        candidate->put_short(static_cast<int>(entry.attribute_12)) == 1 &&
        candidate->put_short(static_cast<int>(entry.attribute_14)) == 1 &&
        candidate->put_byte(
            static_cast<int>(entry.presentation_state)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B66960 reads exactly three i32.
bool BuildUpdateVillageAttackedNotification(
    PacketBuf& packet,
    const VillageAttackProgress& progress) {
    const size_t body_size = 3u * kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate,
            ENUM_NOTIPACKET_UPDATE_VILLAGE_ATTACKED,
            body_size) &&
        AppendVillageAttackProgressBody(*candidate, progress) &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B669D0 reads exactly four i32. The
// fourth value is consumed from the wire even though this handler does not
// apply it after parsing.
bool BuildStartedVillageAttackedNotification(
    PacketBuf& packet,
    const VillageAttackProgress& progress,
    int32_t personal_progress_value) {
    const size_t body_size = 4u * kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate,
            ENUM_NOTIPACKET_STARTED_VILLAGE_ATTACKED,
            body_size) &&
        AppendVillageAttackProgressBody(*candidate, progress) &&
        candidate->put_int(static_cast<int>(personal_progress_value)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B72730 always reads u8+i32 and, when
// client feature 0x173 is enabled, additionally reads u8+i32.
bool BuildFinishVillageMonsterFightingNotification(
    PacketBuf& packet,
    uint8_t fight_clear,
    int32_t personal_progress_value,
    const VillageMonsterFightFeatureResult* feature_result) {
    const size_t body_size = feature_result
        ? static_cast<size_t>(2 * kByteWireBytes + 2 * kInt32WireBytes)
        : static_cast<size_t>(kByteWireBytes + kInt32WireBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_FINISH_VILLAGE_MONSTER_FIGHTING,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(fight_clear)) == 1 &&
                 candidate->put_int(
                     static_cast<int>(personal_progress_value)) == 1;
    if (built && feature_result) {
        built = candidate->put_byte(
                    static_cast<int>(feature_result->status)) == 1 &&
                candidate->put_int(
                    static_cast<int>(feature_result->value)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: NOTI242's registered handler performs only the village
// attack end-state transition and reaches no packet reader; the body is empty.
bool AppendEndVillageAttackedNotificationBody(PacketBuf& packet) {
    return HasWriteCapacity(packet, 0u);
}

bool BuildEndVillageAttackedNotification(PacketBuf& packet) {
    PacketBuf scratch;
    if (!BeginNotification(
            scratch, ENUM_NOTIPACKET_END_VILLAGE_ATTACKED, 0u) ||
        !AppendEndVillageAttackedNotificationBody(scratch)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B66A50 reads one i32 and stops.
bool BuildVillageAttackedMyInfoNotification(PacketBuf& packet,
                                            int32_t personal_state_value) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) return false;
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_VILLAGE_ATTACKED_MY_INFO,
                          kInt32WireBytes) &&
        candidate->put_int(personal_state_value) == 1 &&
        FinalizeCandidate(*candidate, kInt32WireBytes);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: HandleNotiVillageAttackedCombine @ 0x00B71A00 reads
// u8, u8, i32, i32 in this exact order.
bool BuildVillageAttackedCombineNotification(
    PacketBuf& packet,
    const VillageAttackedCombineNotification& notification) {
    PacketBuf scratch;
    if (scratch.clear() == 0 ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_VILLAGE_ATTACKED_COMBINE) != 1 ||
        scratch.put_byte(static_cast<int>(notification.operation)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.state)) != 1 ||
        scratch.put_int(notification.value) != 1 ||
        scratch.put_int(notification.reward_item_id) != 1) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

}  // namespace village_attacked
