#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_CARD_SELECTION_GOLD_SKILL_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_CARD_SELECTION_GOLD_SKILL_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace card_selection_gold_skill_protocol {

enum {
    kOrdinaryCardTypeCount = 2,
    kGoldSkillReservedByteCount = 13,
    kGoldSkillResultByteCount = 4,
};

struct CardSelectionRequest {
    CardSelectionRequest();

    uint8_t card_type;
    uint8_t card_index;
};

struct GoldSkillRequest {
    GoldSkillRequest();

    uint8_t selected_slot;
};

// The retained authoritative CMD71 owner accepts requests only in dungeon
// result state 5 and while the character is not moving between spaces.
bool IsCardSelectionSessionState(int user_state, int move_space);

// CMD71's ordinary request is exactly {card_type:u8, card_index:u8}.  The
// separately observed one-byte producer is intentionally rejected here: its
// owner/state transition is still unresolved.  Failure rolls the cursor back
// and leaves the destination unchanged.
bool ReadCardSelectionRequest(PacketBuf& packet,
                              CardSelectionRequest* request);

// CMD743 is exactly thirteen reserved zero bytes followed by one selected
// slot byte.  The target evidence proves no narrower slot domain.  Failure is
// cursor/output atomic.
bool ReadGoldSkillRequest(PacketBuf& packet, GoldSkillRequest* request);

// CMD743 success is the common command success byte followed by an opaque,
// fixed four-byte result.  The writer preserves those bytes without assigning
// unsupported business semantics.  There is deliberately no transaction or
// failure-code policy in this transport provider.
bool BuildGoldSkillSuccessResponse(
    PacketBuf& destination,
    const uint8_t result[kGoldSkillResultByteCount]);

// Common command failure envelope used while the authoritative gold-skill
// gameplay transaction remains unavailable: {success:u8=0,error_code:u8}.
bool BuildGoldSkillFailureResponse(PacketBuf& destination,
                                   uint8_t error_code);

// The authoritative CMD743 business and persistence owner is not recovered.
// Callers may use this explicit capability gate instead of accidentally
// treating a valid wire request as authorization to mutate game state.
bool IsGoldSkillTransactionAvailable();

}  // namespace card_selection_gold_skill_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_CARD_SELECTION_GOLD_SKILL_PROTOCOL_H_
