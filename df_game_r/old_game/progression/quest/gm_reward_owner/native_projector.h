#ifndef CN12_GM_REWARD_NATIVE_PROJECTOR_H_
#define CN12_GM_REWARD_NATIVE_PROJECTOR_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"
#include "old_game/progression/quest/gm_quest_reward_quote.h"

class CUser;

namespace gm_reward_owner {
struct ItemEntitlement { uint32_t item_id; uint64_t count; };

struct OrdinaryQuote {
    gm_quest_reward::BasicQuote basic;
    uint64_t gold;
    int raw_selection;
    std::vector<ItemEntitlement> items;
    OrdinaryQuote();
};

// Game thread only; normal conditional reward list + CN profession matching
// + native visible->raw conversion. A required choice is never auto-picked.
// Nonzero EXP is a quote, not a receipt: attach the v2 EXP projector/domains.
// Non-ordinary rewards remain explicit Unsupported until their owners exist.
Result QuoteOrdinary(CUser* user, uint16_t quest_id, uint32_t trigger_multiplier,
                     bool choice_explicit, int visible_selection,
                     bool none_allowed_by_authoritative_rule, OrdinaryQuote&);

// Uses the exact 43-column new_charac_quest serializer layout and the actual
// 30000-byte STClearedQuest array. Expected contains persisted encoded bytes,
// not a default-filled live image. No material, play-slot acceptance, global
// GM flag or ordinary event tail is mutated by this projector.
Result ProjectCharacterQuest(const std::vector<Cell>& expected, uint32_t quest,
                             bool repeatable, bool urgent, DomainIntent&);

bool CaptureSession(CUser* user, uint64_t authenticated_uid,
                    uint64_t trusted_character_epoch, Identity&);
bool MatchesLiveSession(CUser* user, uint64_t authenticated_uid,
                        uint64_t trusted_character_epoch, const Identity&);
}  // namespace gm_reward_owner
#endif
