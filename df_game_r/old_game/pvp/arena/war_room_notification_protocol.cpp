#include "old_game/pvp/arena/war_room_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace pvp {
namespace arena {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kWarRoomSeatCount = 6,
    kWpPerMonsterBodyBytes = 12,
    kPenaltyCountBytes = 1,
    kPenaltyEntryBytes = 5,
    kChangeHostBodyBytes = 1,
};

static_assert(ENUM_NOTIPACKET_WARROOM_WP_PER_MONSTER == 340,
              "WARROOM_WP_PER_MONSTER notification id changed");
static_assert(ENUM_NOTIPACKET_WARROOM_PENALTY_WP == 345,
              "WARROOM_PENALTY_WP notification id changed");
static_assert(ENUM_NOTIPACKET_CHANGE_HOST_WARROOM == 353,
              "CHANGE_HOST_WARROOM notification id changed");

bool HasNotificationBodyCapacity(size_t body_size) {
    const size_t maximum_body_size = static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
    return body_size <= maximum_body_size;
}

bool BeginNotification(PacketBuf& candidate,
                       int packet_id,
                       size_t body_size) {
    return HasNotificationBodyCapacity(body_size) &&
           candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool ValidatePenaltyEntries(const WarRoomPenaltyPointEntry* entries,
                            size_t entry_count) {
    if (entry_count > static_cast<size_t>(kWarRoomSeatCount) ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    bool seen[kWarRoomSeatCount] = {false, false, false,
                                    false, false, false};
    for (size_t index = 0; index < entry_count; ++index) {
        const uint8_t seat = entries[index].room_seat;
        if (seat >= kWarRoomSeatCount || seen[seat]) {
            return false;
        }
        seen[seat] = true;
    }
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: target registered handler 0x00B2DBE0 calls the packet
// readers in this exact order and consumes a fixed twelve-byte body.
bool BuildWarRoomWpPerMonsterNotification(PacketBuf& packet,
                                          int32_t monster_index,
                                          uint16_t target_unique_id,
                                          int32_t monster_hp,
                                          uint16_t war_point_delta) {
    const size_t body_size = static_cast<size_t>(kWpPerMonsterBodyBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built = BeginNotification(
        *candidate, ENUM_NOTIPACKET_WARROOM_WP_PER_MONSTER, body_size);
    if (built) {
        built = candidate->put_int(static_cast<int>(monster_index)) == 1 &&
                candidate->put_short(
                    static_cast<int>(target_unique_id)) == 1 &&
                candidate->put_int(static_cast<int>(monster_hp)) == 1 &&
                candidate->put_short(
                    static_cast<int>(war_point_delta)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }

    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: target registered handler 0x00B2DB40 first reads one
// u8 count, then loops exactly count times over u8 seat plus i32 absolute WP.
bool BuildWarRoomPenaltyWpNotification(
    PacketBuf& packet,
    const WarRoomPenaltyPointEntry* entries,
    size_t entry_count) {
    if (!ValidatePenaltyEntries(entries, entry_count)) {
        return false;
    }

    const size_t body_size = static_cast<size_t>(kPenaltyCountBytes) +
                             entry_count *
                                 static_cast<size_t>(kPenaltyEntryBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built = BeginNotification(
        *candidate, ENUM_NOTIPACKET_WARROOM_PENALTY_WP, body_size);
    if (built) {
        built = candidate->put_byte(static_cast<int>(entry_count)) == 1;
    }
    for (size_t index = 0; built && index < entry_count; ++index) {
        built = candidate->put_byte(
                    static_cast<int>(entries[index].room_seat)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].absolute_war_point)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }

    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: target registered handler 0x00B30CD0 consumes exactly
// one u8 host seat after its client-side WarRoom state/owner guards pass.
bool BuildChangeHostWarRoomNotification(PacketBuf& packet,
                                        uint8_t new_host_seat) {
    if (new_host_seat >= kWarRoomSeatCount) {
        return false;
    }

    const size_t body_size = static_cast<size_t>(kChangeHostBodyBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built = BeginNotification(
        *candidate, ENUM_NOTIPACKET_CHANGE_HOST_WARROOM, body_size);
    if (built) {
        built = candidate->put_byte(static_cast<int>(new_host_seat)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }

    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace arena
}  // namespace pvp
