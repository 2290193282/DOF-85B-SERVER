#ifndef CN12_GM_ACHIEVEMENT_CONSUMER_H_
#define CN12_GM_ACHIEVEMENT_CONSUMER_H_

#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_data/db/mail/mailbox_payload.h"

class MySQL;

namespace gm_achievement_db {
using namespace gm_reward_owner;

class Gate {
public:
    virtual ~Gate();
    virtual bool Authorize(const Identity&, const Digest& job, const Digest& plan, bool recovery) const = 0;
    virtual bool PreflightNativeMail(const Identity&, const Bytes& exact_request) const;
    // A durable GUID reservation is not authority to grant a reward. The
    // trusted accepted job's native prototype/eligibility quote must bind it.
    virtual bool AuthorizeGuid(const Identity&, const Digest& business_key,
                               const Digest& item_rule, const Bytes& native_guid) const;
};

// Feature DB worker only. The caller passes GetDBHandle(2, actualGroup), never
// GetDBHandleExact or the DB_Q connection. No global default-group lookup.
bool SchemaReady(MySQL* actual_db2);
Result ReadDomain(MySQL* actual_db2, const Identity&, uint16_t domain, std::vector<Cell>&);
Result Preflight(MySQL* actual_db2, const Intent&, const Gate&);
// Register immutable reward assets after the immutable step+two fences exist,
// BEFORE either player domain is written. Conflicting permanent keys fail.
Result RegisterBusinessMails(MySQL* actual_db2, const Intent&, const Digest&, const Gate&);
Result ApplyDomain(MySQL* actual_db2, const Intent&, const Digest&, uint32_t ordinal, const Gate&);
bool PostimagesConfirmed(MySQL* actual_db2, const Intent&, const Digest&);

// Exact native allocator output, never a hash-derived substitute GUID. This
// function only reserves immutable identity, never writes player/item rows.
bool ItemRuleHash(const AchievementItemRule&, Digest&);
Result ReserveGuid(MySQL* actual_db2, const Identity&, const Digest& business_key,
                   const AchievementItemRule&, const Bytes& native_guid, const Gate&,
                   AchievementGuidReservation&);
bool GuidReceipt(MySQL* actual_db2, const Identity&, const AchievementGuidReservation&);

// Additional dedicated consumer11 authorization branch. Existing ordinary
// journal mails keep their existing path and token derivation byte-exact.
bool AuthorizeNativeMail(MySQL* actual_db2, const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                          const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool BuildMail(const Identity&, const EffectIntent&, SIG_MAILBOX_SEND_NEW_MAIL_TRACKED&);
// Confirms the EXISTING physical consumer11 barrier, not a queued ACK.
Result ConfirmMail(MySQL* actual_db2, MySQL* actual_db3, const Identity&, const EffectIntent&);
// AccessGate::ConfirmEffect bridge. Loads the complete immutable grade7 step,
// rechecks membership/owner/job/plan/fences and exact postimages before ACK.
Result ConfirmEffect(MySQL* actual_db2, MySQL* actual_db3, const Identity& current,
                       const EffectIntent&, const Gate&);

}  // namespace gm_achievement_db
#endif
