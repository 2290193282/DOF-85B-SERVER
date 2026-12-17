#ifndef EVENT11_CANDIDATE_GROWTYPE_EVENT367_H
#define EVENT11_CANDIDATE_GROWTYPE_EVENT367_H

#include <stddef.h>
#include <stdint.h>

// Candidate integration unit. No database, item mutation or packet send occurs
// here. The owner must reserve the account claim and durably commit its grant.
namespace event11_growtype367 {

enum { kCommand = 679, kNotification = 617, kEvent = 367 };
enum ClaimScope { kUnknownScope = 0, kAccountScope = 1, kCharacterScope = 2 };
enum ClaimState { kUnclaimed, kReserved, kCommitted };
enum Decision {
    kEligible, kBadConfiguration, kOutsideSchedule, kSessionNotReady,
    kWrongJob, kLevelTooLow, kChannelRestricted, kStateNotLoaded,
    kStateIdentityMismatch, kClaimInFlight, kAlreadyClaimed
};

struct Rule {
    int job;
    int minimum_level;
    uint32_t reward_item_id;
};
struct Campaign {
    uint64_t id;
    int64_t begins_at;
    int64_t ends_at_exclusive;
    bool enabled;
    Rule rule;
    ClaimScope scope; // Unknown MUST deny until campaign semantics are reviewed.
};
struct Session {
    uint32_t account_id;
    uint32_t character_id;
    int job;
    int level;
    bool inventory_ready;
    bool special_channel;
    bool integrated_channel;
};
struct Snapshot {
    uint64_t campaign_id;
    uint32_t account_id;
    uint64_t version;
    bool loaded;
    ClaimState state;
    ClaimScope scope;
    uint32_t claim_character_id; // zero for account scope, exact character otherwise
};
struct ClaimIntent {
    uint64_t campaign_id;
    uint32_t account_id;
    uint32_t character_id;
    uint64_t expected_version;
    uint32_t reward_item_id;
    uint32_t reward_count;
    ClaimScope scope;
    uint32_t claim_character_id;
    uint64_t reservation_token; // zero before an acknowledged DB reservation
    uint64_t reserved_version;
};
struct ReserveProof {
    uint64_t campaign_id;
    uint32_t account_id;
    uint32_t character_id;
    ClaimScope scope;
    uint32_t claim_character_id;
    uint64_t expected_version;
    uint64_t reserved_version;
    uint64_t reservation_token;
    bool reservation_commit_ack;
};
struct CommitProof {
    uint64_t campaign_id;
    uint32_t account_id;
    uint32_t character_id;
    uint64_t claim_token;
    uint32_t reward_item_id;
    uint32_t reward_count;
    bool item_persistence_ack;
    bool claimed_state_commit_ack;
    ClaimScope scope;
    uint32_t claim_character_id;
    uint64_t reserved_version;
    uint64_t committed_version;
};

// A successful policy decision is a reservation intent, never authorization
// to publish success. Caller performs atomic reserve/revalidate/grant/commit.
Decision MakeClaimIntent(const Campaign& campaign, int64_t now,
                         const Session& session, const Snapshot& state,
                         ClaimIntent* result);
bool BindReservation(const ClaimIntent& intent, const ReserveProof& proof,
                     ClaimIntent* reserved_intent);
bool VerifyCommitProof(const ClaimIntent& intent, const CommitProof& proof);

struct Body {
    uint8_t packet_class;
    uint16_t packet_id;
    uint8_t bytes[2];
    uint8_t size;
};
struct SuccessBundle {
    Body claimed_notification;
    Body command_response;
};
bool BuildFailureBody(uint8_t client_handled_error, Body* output);
bool BuildClaimedBody(bool claimed, Body* output);
bool BuildCommittedSuccess(const ClaimIntent& intent, const CommitProof& proof,
                           SuccessBundle* output);

// The target producer at 0x00995280 begins CMD679 and immediately finalizes.
// There is no request field. PacketBuf's framework-tail checker owns any
// encryption padding; do not call get_byte/get_int to invent a request.
template <class Packet>
bool ReadEmptyRequest(Packet& packet) {
    return packet.getLastError() == 0 && packet.is_business_read_complete();
}

// Works with the native PacketBuf interface; the fixture uses a failure-
// injecting packet implementation. Destination is untouched until finalize.
template <class Packet>
bool BuildPacket(const Body& body, Packet& destination) {
    const bool notification = body.packet_class == 0 && body.packet_id == kNotification &&
                              body.size == 1 && body.bytes[0] <= 1;
    const bool response = body.packet_class == 1 && body.packet_id == kCommand &&
                          ((body.size == 1 && body.bytes[0] == 1) ||
                           (body.size == 2 && body.bytes[0] == 0 &&
                            (body.bytes[1] == 1 || body.bytes[1] == 14 ||
                             body.bytes[1] == 18 || body.bytes[1] == 19 ||
                             body.bytes[1] == 23)));
    if (!notification && !response) return false;
    Packet scratch;
    if (!scratch.clear() || scratch.put_header(body.packet_class, body.packet_id) != 1)
        return false;
    for (uint8_t i = 0; i < body.size; ++i)
        if (scratch.put_byte(body.bytes[i]) != 1) return false;
    if (scratch.getLastError() != 0 || !scratch.finalize(true) ||
        !scratch.is_finallized() || scratch.getLastError() != 0) return false;
    destination.copy(scratch);
    return destination.is_finallized() && destination.getLastError() == 0;
}

} // namespace event11_growtype367
#endif
