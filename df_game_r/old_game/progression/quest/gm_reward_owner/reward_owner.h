#ifndef CN12_GM_REWARD_OWNER_H_
#define CN12_GM_REWARD_OWNER_H_

#include <stdint.h>
#include <string>
#include <vector>

namespace gm_reward_owner {

typedef std::vector<uint8_t> Bytes;

struct Digest {
    uint8_t bytes[32];
    Digest();
    bool operator==(const Digest& other) const;
    bool operator!=(const Digest& other) const;
};

struct Identity {
    uint64_t authenticated_uid;  // accounts.UID, never the routing CUser UID
    uint32_t member_id;
    uint32_t character_no;
    int32_t server_group;
    int32_t routing_user;
    uint32_t session_increment;
    uint32_t character_unique;   // CUser unique routing id; session bound, reusable
    uint64_t character_epoch;    // trusted selection owner, never browser supplied
    Identity();
};

enum Domain {
    kWallet = 1,
    kQuestShop = 2,
    kCharacterQuest = 3,
    kCharacterInfo = 4,
    kCharacterStat = 5,
    kOrdinarySkill = 6,
    kFairPvpSkill = 7,
    kTitleBook = 8,
    kAchievement = 9,
    kAccountQuestState = 10,
};

enum Effect {
    kQuestCompletion = 1u,
    kWalletGold = 2u,
    kQuestPointsAndPieces = 4u,
    kMailedItemsAndGold = 8u,
    kExperienceAndLevel = 16u,
    kSkillAndGrowth = 32u,
    kTitleAndAchievement = 64u,
    kCreature = 128u,
    kOtherNormalTail = 256u,
    kAccountQuest = 512u,
};

enum CellKind { kUnsigned = 1, kBinary = 2, kSigned = 3, kNull = 4 };

struct Cell {
    uint8_t kind;
    uint64_t number;
    Bytes binary;
    Cell();
    static Cell Unsigned(uint64_t value);
    static Cell Binary(const Bytes& value);
    static Cell Signed(int64_t value);
    static Cell Null();
    bool operator==(const Cell& other) const;
};

struct DomainIntent {
    uint16_t domain;
    std::vector<Cell> expected;
    std::vector<Cell> desired;
};

struct MailIntent {
    uint32_t business_ordinal;  // individual/chapter/item/overflow have distinct ordinals
    uint8_t delivery_token[16];
    Digest payload_hash;
    Bytes request;             // exact SIG_MAILBOX_SEND_NEW_MAIL::Request (0x16c)
    MailIntent();
};

struct EffectIntent {
    uint16_t kind;
    Digest business_key;
    Digest payload_hash;
    Bytes payload;
    Digest owner_projection_hash;
    Bytes owner_projection;
    EffectIntent();
};

struct Intent {
    uint16_t encoding_version; // v1/v2 history byte-exact; completion-only uses v3
    Identity accepted_identity;
    Digest entitlement_key;    // group/scope/owner/kind/node/period, independent of job
    Digest job_key;
    Digest plan_hash;
    Digest pvf_hash;
    Digest rule_hash;
    uint32_t node_id;
    uint8_t node_kind;         // 1 quest; 2 independent grade7 achievement
    uint8_t scope;             // 1 character; 2 account with fixed reward recipient
    std::string period;        // explicit authoritative period, empty for once
    uint64_t expected_owner_revision;
    uint32_t required_effects;
    uint32_t covered_effects;
    bool normal_tail_audited;
    bool explicit_choices_validated;
    std::vector<DomainIntent> domains;
    std::vector<MailIntent> mails;
    std::vector<EffectIntent> effects;
    Bytes completion_rule;     // v3 only: immutable state-only projection metadata
    Intent();
};

enum Result {
    kReady = 0,
    kCompleted = 1,
    kRetry = 2,
    kConflict = 3,
    kIdentityMismatch = 4,
    kInvalid = 5,
    kUnsupported = 6,
    kFencePending = 7,
    kHistoricalUnconfirmed = 8,
    kStaging = 9,              // volatile chunk transport only, not journal acceptance
    kNoPending = 10,
    kReleased = 11,
};

struct Receipt {
    Digest key;
    Digest payload_hash;
    uint64_t owner_revision;
    Receipt();
};

// Store operations are invoked only on their owning DB worker. Prepare must
// commit an immutable journal AND durable account/character fences before any
// MyISAM mutation. Accepted/queued SQL and ordinary async saves are not receipts.
class Store {
public:
    virtual ~Store();
    virtual Result Prepare(const Intent&, const Bytes&, const Digest&) = 0;
    virtual Result Load(const Identity&, const Digest&, Intent&, Digest&) = 0;
    virtual Result CheckFence(const Intent&, const Digest&) = 0;
    virtual Result ApplyDomain(const Intent&, const Digest&, uint32_t ordinal) = 0;
    virtual Result ConfirmMail(const Intent&, const Digest&, uint32_t ordinal) = 0;
    virtual Result ConfirmEffect(const Intent&, const Digest&, uint32_t ordinal);
    virtual Result Complete(const Intent&, const Digest&, Receipt&) = 0;
};

bool ValidIdentity(const Identity& identity);
bool SameOwner(const Identity& left, const Identity& right);
bool SameSession(const Identity& left, const Identity& right);
bool Hash(const Bytes& bytes, Digest& output);
bool EntitlementKey(const Identity&, uint8_t scope, uint8_t node_kind,
                    uint32_t node_id, const std::string& period, Digest&);
bool Encode(const Intent& intent, Bytes& output);
bool Decode(const Bytes& bytes, Intent& output);
Result Validate(const Intent& intent);
bool Seal(Intent& intent, Digest& payload_hash);
Result Execute(Store& store, const Intent& intent, Receipt& receipt);
Result Recover(Store& store, const Identity& current_owner,
               const Digest& key, Receipt& receipt);

// Checked calculations used by the real game-thread projector. No cap loss.
bool SplitGold(uint64_t current, uint64_t limit, uint64_t reward,
               uint32_t& desired_wallet, uint64_t& overflow_mail);
bool AddQuestCurrency(uint32_t current, uint64_t reward, uint32_t& desired);
bool AddQuestPieces(uint32_t current, uint64_t reward, uint32_t& desired);

}  // namespace gm_reward_owner
#endif
