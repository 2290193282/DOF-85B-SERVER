#ifndef CN12_GM_MYSQL_REWARD_STORE_H_
#define CN12_GM_MYSQL_REWARD_STORE_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"
#include "old_data/db/mail/mailbox_payload.h"

class MySQL;
namespace gm_achievement_db { class Gate; }
namespace gm_account_quest_db { class Gate; }

namespace gm_reward_db {
using namespace gm_reward_owner;

// Must be supplied by trusted game-thread/portal ingress integration. The
// accounts.UID -> m_id proof and live Town/trade/pending checks are not encoded
// as user-settable flags in an Intent. Default construction cannot execute.
class AccessGate {
public:
    virtual ~AccessGate();
    virtual bool Authorize(const Identity&, const Digest& job,
                           const Digest& plan, bool recovery) const = 0;
    virtual bool ProjectionRebased(const Identity&, const Digest& entitlement,
                                  const Digest& payload) const;
    virtual bool LegacyStorageDurable(const Identity&, const Digest& entitlement,
                                      const Digest& payload) const;
    // Read-only proof check; never FLUSH/COMMIT or perform storage operations.
    virtual bool LegacyStorageProofValid(const Identity&, const Digest& entitlement,
                                         const Digest& payload) const;
    virtual Result ConfirmEffect(const Identity&, const EffectIntent&) const;
    virtual Result PreflightEffect(const Intent&, const EffectIntent&) const;
};

struct Integration {
    bool all_legacy_save_gates_installed;
    bool load_and_cache_recovery_gate_installed;
    bool dedicated_mail_consumer_installed;
    bool myisam_durable_write_policy_verified;
    // Includes both new MyISAM save/load/rebase/final-fsync gates AND the
    // dedicated consumer11 business-effect authorization/producer branch.
    // Never infer this from the ordinary/EXP capabilities above.
    bool achievement_owner_installed;
    const gm_achievement_db::Gate* achievement_gate;
    bool account_quest_owner_installed;
    const gm_account_quest_db::Gate* account_quest_gate;
    const AccessGate* access;
    Integration();
};

struct FenceProof {
    Identity current_identity;
    Digest entitlement_key;
    Digest payload_hash;
};

class MySQLRewardStore : public gm_reward_owner::Store {
public:
    // FeatureDB thread only. GetDBHandle(native2/3, actual group) remaps to
    // its own connections; this implementation never uses GetDBHandleExact.
    MySQLRewardStore(int server_group, const Integration& integration);
    virtual Result Prepare(const Intent&, const Bytes&, const Digest&);
    virtual Result Load(const Identity&, const Digest&, Intent&, Digest&);
    virtual Result CheckFence(const Intent&, const Digest&);
    virtual Result ApplyDomain(const Intent&, const Digest&, uint32_t ordinal);
    virtual Result ConfirmMail(const Intent&, const Digest&, uint32_t ordinal);
    virtual Result ConfirmEffect(const Intent&, const Digest&, uint32_t ordinal);
    virtual Result Complete(const Intent&, const Digest&, Receipt&);

    bool SchemaReady();
    Result ReadDomain(const Identity&, uint16_t domain, std::vector<Cell>&);
    // Call only after the audited DB_Q -> FeatureDB fence continuation. This
    // is ordering evidence, not a durable reward acknowledgement.
    Result MarkLegacyDrained(const FenceProof&);
    // Terminal rewards keep their durable save fence until the game owner
    // rebases live state and a FINAL legacy drain has passed. Release never
    // writes a reward; it is idempotent and requires exact durable receipts.
    Result ReleaseAfterProjection(const FenceProof&);
    Result PendingForOwner(const Identity&, std::vector<Digest>& keys);

private:
    int group_;
    Integration integration_;
    MySQL* Db2() const;
    MySQL* Db3() const;
    bool Configured(bool mails) const;
    bool ConfiguredAchievement(const Intent&) const;
    bool ConfiguredAccountQuest(const Intent&) const;
    bool OwnsCharacter(const Identity&);
};

// Legacy DB_Q hooks receive its exact actual-group connections as arguments.
// Check before every legacy save touching quest, money, QP or quest pieces,
// and before character deletion/cache publication. Fail closed on SQL errors.
bool LegacySaveAllowed(MySQL* exact_db2, int server_group,
                       uint32_t member_id, uint32_t character_no);

enum { kGmMailConsumer = 11, kGmMailReplayResult = -24011 };
enum MailAuthorization { kMailDenied = 0, kMailReady = 1, kMailDelivered = 2 };

class NativeMailDurabilityGate {
public:
    virtual ~NativeMailDurabilityGate();
    virtual bool Confirmed(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                           const Digest& payload_hash) const = 0;
};

// The native mail owner must keep its existing item/expiry/prototype legality
// checks, exact postal+letter projector and UNIQUE token indexes. These hooks
// bind that producer to this journal instead of borrowing consumer10 scope.
MailAuthorization AuthorizeNativeMail(MySQL* exact_db2, MySQL* exact_db3,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
    const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool ReserveNativeMail(MySQL* exact_db3, const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                       const Digest& hash);
bool CompleteNativeMail(MySQL* exact_db3, const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                        const Digest& hash, const NativeMailDurabilityGate&);
bool BuildVisibleMailCondition(MySQL* exact_db3, bool letter, std::string&);

}  // namespace gm_reward_db
#endif
