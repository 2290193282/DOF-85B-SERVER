#ifndef CN12_GM_ACCOUNT_QUEST_PROJECTOR_H_
#define CN12_GM_ACCOUNT_QUEST_PROJECTOR_H_

#include "old_game/progression/quest/gm_reward_owner/native_projector.h"

namespace gm_reward_owner {

enum { kAccountQuestDomain = 10, kAccountQuestManifest = 230 };

struct AccountQuestStateImage {
    uint32_t quest;
    uint8_t state;              // native1 active /2 cleared; absent means no row
    uint32_t trigger;
    uint64_t revision;
    uint32_t last_character;
    Bytes created;
    Bytes updated;
    bool cleared_present;
    Bytes cleared;
    AccountQuestStateImage();
};

struct AccountQuestImage {
    bool owner_present;
    uint64_t owner_revision;
    Bytes owner_created;
    Bytes owner_updated;
    std::vector<AccountQuestStateImage> states; // entire sorted account, max512
    AccountQuestImage();
};

struct AccountQuestRule {
    uint32_t quest;
    uint32_t multiplier;
    Bytes completion_time;
    std::vector<uint32_t> collisions; // exact native sorted set, max32
    OrdinaryQuote rewards;           // normal type0 only, explicitly chosen
    std::vector<uint32_t> equipment_items; // frozen native nonstackable type22 ids
    AccountQuestRule();
};

// Game-thread normal BasicQuote + profession matching/visible->raw choices.
// Conditional reward-list selection uses BOTH authoritative account states
// and the fenced character clear array; never stale UserQuest account bits.
Result QuoteAccountQuest(CUser*, const Identity&, const AccountQuestImage&,
                         const Bytes& authoritative_character_clear30000,
                         uint16_t quest, uint32_t multiplier,
                         bool explicit_choice, int visible_selection,
                         bool authoritative_none_allowed, AccountQuestRule&);
bool SameAccountOwner(const Identity&, const Identity&);
bool ValidAccountQuestImage(const AccountQuestImage&);
bool EncodeAccountQuestImage(const AccountQuestImage&, std::vector<Cell>&);
bool DecodeAccountQuestImage(const std::vector<Cell>&, AccountQuestImage&);
Result ProjectAccountQuest(const Identity& recipient, const AccountQuestImage&,
                           const AccountQuestRule&, DomainIntent&, EffectIntent& manifest);
bool DecodeAccountQuestManifest(const EffectIntent&, AccountQuestRule&);
Result AttachAccountQuest(Intent&, const AccountQuestRule&, const DomainIntent&,
                           const EffectIntent& manifest);
bool ValidateAccountQuestIntent(const Intent&);
bool SealAccountQuest(Intent&, Digest&);
Result ValidateAccountQuestDomain(const DomainIntent&);

struct AccountQuestCacheRecord { uint32_t quest; uint8_t state; uint32_t trigger; uint64_t revision; };
struct AccountQuestCacheProjection {
    Identity current_identity;
    Digest entitlement_key;
    Digest step_hash;
    Digest snapshot_hash;
    uint64_t account_revision;
    std::vector<AccountQuestCacheRecord> records;
};

class AccountQuestCacheAuthority {
public:
    virtual ~AccountQuestCacheAuthority();
    // Checks trusted current selection epoch, full session and the exact
    // durable/native snapshot attestation. No browser-supplied truth flag.
    virtual bool Authorize(CUser*, const AccountQuestCacheProjection&) const = 0;
};

// Pure exact DTO for a later nonvirtual AccountQuestOwner rebase hook. It
// grants no reward, queues no old Load/ACK and changes no character DB bit.
bool BuildAccountQuestCacheProjection(const Identity& current, const AccountQuestImage&,
                                      const Digest& entitlement, const Digest& step_hash,
                                      AccountQuestCacheProjection&);

}  // namespace gm_reward_owner
#endif
