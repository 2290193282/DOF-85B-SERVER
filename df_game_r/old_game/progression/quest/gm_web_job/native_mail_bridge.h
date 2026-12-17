#ifndef CN12_GM_WEB_NATIVE_MAIL_BRIDGE_H_
#define CN12_GM_WEB_NATIVE_MAIL_BRIDGE_H_

#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/progression/quest/gm_web_job/native_hooks.h"

#include <atomic>

namespace gm_web_job {

// Main authorizes only an exact sealed queue request after the actual initial
// legacy drain ACK. DB_Q independently verifies domain receipts and fences
// before issuing the physical mail. No enqueue/ACK is a reward receipt.
class NativeMailBridge : public gm_native_mail::ProducerAuthority,
                         public gm_native_mail::ResultSink {
public:
  NativeMailBridge(Owner&, NativeHooks&);
  virtual bool Authorize(CUser*, const gm_reward_owner::Intent&,
                         const gm_reward_owner::Digest&, uint32_t ordinal,
                         const gm_reward_owner::Identity& current) const;
  virtual void Wake(const SIG_MAILBOX_PERSISTENCE_CONTEXT&, bool success) const;
  uint64_t WakeSequence() const;

private:
  Owner& owner_;
  NativeHooks& hooks_;
  mutable std::atomic<uint64_t> wake_sequence_;
};

} // namespace gm_web_job
#endif
