#ifndef CN12_GM_NATIVE_MAIL_H_
#define CN12_GM_NATIVE_MAIL_H_

#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"
#include <string>

class CUser;
class MySQL;

// Set only after every actual DB3 has its permanent GM barrier migration.
// Never unset this across restarts or runtime feature disablement.
#ifndef CN12_GM_MAIL_BARRIER_DEPLOYED
#define CN12_GM_MAIL_BARRIER_DEPLOYED 0
#endif

namespace gm_native_mail {

class ProducerAuthority {
public:
  virtual ~ProducerAuthority();
  // Trusted game owner only: verifies current live UID/inc/unique/epoch,
  // exact immutable accepted request, initial drain ACK and vector index.
  // This only authorizes enqueueing. The native DB consumer independently
  // verifies durable domain receipts/held fences before physical delivery.
  virtual bool Authorize(CUser*, const gm_reward_owner::Intent&,
                         const gm_reward_owner::Digest&, uint32_t ordinal,
                         const gm_reward_owner::Identity& current_identity) const = 0;
};

class ResultSink {
public:
  virtual ~ResultSink();
  // This is only a wake-up for owner recovery/ConfirmMail and unread reload.
  // No live CUser, wallet mutation, notification counter or durable receipt.
  virtual void Wake(const SIG_MAILBOX_PERSISTENCE_CONTEXT&, bool success) const = 0;
};

// Startup-only; requires the independently verified local fsync policy.
// Default is disabled. Runtime disabling cannot disable permanent visibility.
bool ConfigureVerified(const ProducerAuthority*, const ResultSink*, bool local_flush_verified);
bool Enabled();
bool IsConsumer(unsigned consumer);
bool Canonical(const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
             const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool AuthorizeProducer(CUser*, const gm_reward_owner::Intent&,
                       const gm_reward_owner::Digest&, uint32_t ordinal,
                       const gm_reward_owner::Identity& current_identity);
int SubmitSealed(CUser*, const gm_reward_owner::Intent&,
                 const gm_reward_owner::Digest&, uint32_t ordinal,
                 const gm_reward_owner::Identity& current_identity);
void OnResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&, int result);
bool Visible(MySQL* exact_db3, bool letter, std::string&);

}  // namespace gm_native_mail
#endif
