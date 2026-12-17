#ifndef DF_GAME_R_OLD_GAME_SOCIAL_PARTY_PEER_PARTY_PROTOCOL_H
#define DF_GAME_R_OLD_GAME_SOCIAL_PARTY_PEER_PARTY_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

class CParty;
class CUser;
class PacketGuard;

namespace peer_party_protocol {

enum {
    kPartyRuntimeSlotCount = 4,
    kPartyInfoWireSlotCount = 8
};

struct PartyInfoMemberRecord {
    uint16_t unique_id;
    uint8_t reserved_status;
    uint8_t sex;
};

struct PartyInfoRecord {
    uint16_t party_index;
    uint8_t info_type;

    uint8_t title_index;
    const char* title;
    uint8_t return_user_party;
    uint8_t member_limit;
    uint16_t dungeon_index;
    uint8_t dungeon_difficulty;
    uint8_t event_character_party;

    PartyInfoMemberRecord members[kPartyInfoWireSlotCount];
    // NOTI9 tail byte consumed by sub_12C8B90 as the leader's seat, not
    // the legacy quick-party boolean.  Layout intentionally unchanged.
    uint8_t manager_seat;

    // info_type 5 owns one standalone byte.  Types 0/1/2 own the
    // has-member-extra-records byte; the restored official server currently
    // has no authoritative producer for the variable extension, so the
    // normal builders emit zero and end the record at that boundary.
    uint8_t type5_state;
    uint8_t has_member_extra_records;
};

void InitializePartyInfoRecord(PartyInfoRecord* record,
                               uint16_t party_index,
                               uint8_t info_type);

// Appends one NOTI9 record after the outer entry-count field.  Returns false
// without writing when the discriminator or required record data is invalid.
bool AppendPartyInfoRecord(PacketGuard& packet,
                           const PartyInfoRecord& record);

// Builds the target-CN record directly from the restored official CParty
// object.  Ordinary CParty owns four live seats; NOTI9 always carries eight
// wire slots, so the remaining slots are emitted as empty records.
bool AppendPartyInfoRecord(PacketGuard& packet,
                           CParty* party,
                           uint8_t info_type);

struct PeerResponseMemberRecord {
    uint16_t unique_id;
    uint8_t accepted;
};

struct PeerRequestNotification {
    uint16_t requester_unique_id;
    uint8_t request_type;
    uint32_t input_value;

    uint16_t type0_or_10_value0;
    uint16_t type0_or_10_value1;
    uint16_t type0_or_10_value2;
    uint32_t type1_create_time;
    uint16_t type4_value;
    uint8_t type4_option;
};

struct PeerResponseNotification {
    uint16_t peer_unique_id;
    uint8_t response_type;
    uint32_t input_value;

    uint8_t type1_reliability;
    uint32_t type1_create_time;
    PeerResponseMemberRecord type4_members[kPartyInfoWireSlotCount];
};

void InitializePeerRequestNotification(PeerRequestNotification* notification);
void InitializePeerResponseNotification(PeerResponseNotification* notification);

// Build complete target NOTI7/NOTI8 frames.  Every conditional branch is
// fixed by the target client consumer; validation/write failure leaves the
// destination unchanged.
bool BuildPeerRequestNotification(
    PacketGuard& destination,
    const PeerRequestNotification& notification);
bool BuildPeerResponseNotification(
    PacketGuard& destination,
    const PeerResponseNotification& notification);

// NOTI8 response_type 4 always consumes exactly eight {u16,u8} records.
void AppendPeerResponseType4Members(
    PacketGuard& packet,
    const PeerResponseMemberRecord
        members[kPartyInfoWireSlotCount]);

// Appends one NOTI11 endpoint record after the outer u8 count.
void AppendUserUdpEndpoint(PacketGuard& packet, CUser* user);

// Builds and finalizes the exact two-byte NOTI10 body.
int BuildWalkoutNotification(PacketGuard& packet,
                             uint8_t member_slot,
                             uint8_t walkout_reason);

}  // namespace peer_party_protocol

#endif  // DF_GAME_R_OLD_GAME_SOCIAL_PARTY_PEER_PARTY_PROTOCOL_H
