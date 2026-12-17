#include "old_game/progression/quest/gm_web_job/native_mail_bridge.h"

#include <cstring>

namespace gm_web_job {
using namespace gm_reward_owner;


NativeMailBridge::NativeMailBridge(Owner& owner, NativeHooks& hooks)
    : owner_(owner), hooks_(hooks), wake_sequence_(0u) {
}


bool NativeMailBridge::Authorize(CUser* user,
                                 const Intent& intent,
                                 const Digest& hash,
                                 uint32_t ordinal,
                                 const Identity& current) const {
  if (!owner_.Enabled() || !owner_.IsOwnerThread() || !user || ordinal >= intent.mails.size() ||
      !ValidIdentity(current) || !SameOwner(current, intent.accepted_identity) ||
      !owner_.HasInitialDrainReceipt(user, current, intent.entitlement_key, hash))
    return false;
  Identity observed;
  uint64_t uid = 0u;
  if (!hooks_.ResolveAuthenticatedUid(user, uid) || uid != current.authenticated_uid ||
      !hooks_.Capture(user, uid, current.character_epoch, observed) ||
      !SameSession(observed, current))
    return false;
  NativeHooks::ImmutablePublication publication;
  Bytes supplied, accepted;
  Digest supplied_hash, accepted_hash;
  if (!hooks_.SnapshotPublication(current, intent.entitlement_key, hash, publication) ||
      !publication.frozen || !SameSession(publication.current, current) ||
      publication.hash != hash || !Encode(intent, supplied) ||
      !Encode(publication.accepted, accepted) || supplied != accepted ||
      !Hash(supplied, supplied_hash) || supplied_hash != hash || !Hash(accepted, accepted_hash) ||
      accepted_hash != hash)
    return false;
  const MailIntent& mail = intent.mails[ordinal];
  if (mail.request.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request))
    return false;
  SIG_MAILBOX_SEND_NEW_MAIL::Request request;
  std::memcpy(&request, &mail.request[0], sizeof(request));
  Digest actual;
  return gm_native_mail::Canonical(request) &&
         request.receiver_charac_no == static_cast<int32_t>(current.character_no) &&
         request.server_group == current.server_group && Hash(mail.request, actual) &&
         actual == mail.payload_hash;
}


void NativeMailBridge::Wake(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, bool success) const {
  (void)success;
  if (!gm_native_mail::IsConsumer(context.consumer) ||
      context.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC ||
      context.version != MAILBOX_PERSISTENCE_CONTEXT_VERSION ||
      !MailboxPersistenceCorrelationValid(context) || !context.receiver_charac_no ||
      context.server_group < 0 || context.server_group >= 18)
    return;
  // Thread-safe transport observation only. Owner::Tick always polls the
  // permanent native barrier; this signal never completes a step or edits
  // an unread counter, wallet, character, cache or session.
  wake_sequence_.fetch_add(1u, std::memory_order_relaxed);
}


uint64_t NativeMailBridge::WakeSequence() const {
  return wake_sequence_.load(std::memory_order_relaxed);
}


} // namespace gm_web_job
