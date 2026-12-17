#include "old_game/economy/mail/gm_native_mail.h"
#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"
#include "old_data/db/core/mysql.h"
#include <atomic>
#include <cstring>

namespace gm_native_mail {
namespace {
std::atomic<const ProducerAuthority*> producer(0);
std::atomic<const ResultSink*> results(0);
std::atomic<bool> verified(false);
std::atomic<unsigned> registration(0u);


bool Zero(const void* pointer, size_t length) {
  const uint8_t* bytes = static_cast<const uint8_t*>(pointer);
  for (size_t index = 0; index < length; ++index)
    if (bytes[index])
      return false;
  return true;
}


size_t Length(const char* value, size_t limit) {
  size_t length = 0;
  while (length < limit && value[length])
    ++length;
  return length;
}


} // namespace


ProducerAuthority::~ProducerAuthority() {
}


ResultSink::~ResultSink() {
}


bool ConfigureVerified(const ProducerAuthority* owner,
                       const ResultSink* sink,
                       bool local_flush_verified) {
  if (!CN12_GM_MAIL_BARRIER_DEPLOYED || !owner || !sink || !local_flush_verified)
    return false;
  unsigned empty = 0u;
  if (!registration.compare_exchange_strong(empty, 1u))
    return false;
  producer.store(owner);
  results.store(sink);
  verified.store(true);
  registration.store(2u);
  return true;
}


bool Enabled() {
  return CN12_GM_MAIL_BARRIER_DEPLOYED && verified.load() && producer.load() && results.load();
}


bool IsConsumer(unsigned consumer) {
  return consumer == MAILBOX_PERSISTENCE_CONSUMER_GM_REWARD;
}


bool Canonical(const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
  const size_t sender = Length(request.sender_charac_name, sizeof(request.sender_charac_name));
  const size_t text = Length(request.letter_text, sizeof(request.letter_text));
  if (sender >= sizeof(request.sender_charac_name) || text > 170u ||
      text != request.letter_text_length ||
      !Zero(request.sender_charac_name + sender + 1u,
            sizeof(request.sender_charac_name) - sender - 1u) ||
      !Zero(request.letter_text + text + 1u, sizeof(request.letter_text) - text - 1u) ||
      request.sender_charac_no != 0 || request.receiver_charac_no <= 0 || request.gold < 0 ||
      (!request.item_id && !request.gold) || request.server_group < 0 ||
      request.server_group >= 18 || request.old_letter_id != 0 || request.db_work != 0 ||
      request.occ_time < 0 || request.seal_flag > 1u || request.unlimit_flag > 1u ||
      request.avatar_flag || request.creature_flag)
    return false;
  // Gold-only records have the exact empty item projection; opaque item
  // bytes may not masquerade as currency. Each overflow chunk is signed-i32.
  return request.item_id ||
         (request.seal_flag == 0u && request.add_info == 0u && request.upgrade == 0u &&
          request.endurance == 0u && request.extend_info == 0u &&
          Zero(request.item_guid, sizeof(request.item_guid)) && request.amplify_option == 0u &&
          request.amplify_value == 0u &&
          Zero(request.random_option, sizeof(request.random_option)) &&
          request.separate_upgrade == 0u && request.chronicle_value == 0u);
}


bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
             const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
  return IsConsumer(context.consumer) && context.magic == MAILBOX_PERSISTENCE_CONTEXT_MAGIC &&
         context.version == MAILBOX_PERSISTENCE_CONTEXT_VERSION &&
         MailboxPersistenceCorrelationValid(context) &&
         context.receiver_charac_no == static_cast<uint32_t>(request.receiver_charac_no) &&
         context.reward_item_id == request.item_id &&
         context.server_group == request.server_group && Canonical(request);
}


bool AuthorizeProducer(CUser* user,
                       const gm_reward_owner::Intent& intent,
                       const gm_reward_owner::Digest& hash,
                       uint32_t ordinal,
                       const gm_reward_owner::Identity& current_identity) {
  const ProducerAuthority* owner = producer.load();
  if (!Enabled() || !user || !owner || ordinal >= intent.mails.size() ||
      !gm_reward_owner::ValidIdentity(current_identity) ||
      !gm_reward_owner::SameOwner(current_identity, intent.accepted_identity) ||
      gm_reward_owner::Validate(intent) != gm_reward_owner::kReady)
    return false;
  gm_reward_owner::Bytes bytes;
  gm_reward_owner::Digest encoded;
  return gm_reward_owner::Encode(intent, bytes) && gm_reward_owner::Hash(bytes, encoded) &&
         encoded == hash && owner->Authorize(user, intent, hash, ordinal, current_identity);
}


void OnResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, int result) {
  const ResultSink* sink = results.load();
  if (!sink || !IsConsumer(context.consumer))
    return;
  sink->Wake(context, result == gm_reward_db::kGmMailReplayResult);
}


bool Visible(MySQL* database, bool letter, std::string& condition) {
  condition.clear();
  if (!database ||
      !database->set_query(
          "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name='cn12_gm_mail_barrier'") ||
      !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch())
    return false;
  unsigned count = 0;
  if (!database->get_uint(0, count) || count > 1u)
    return false;
  if (!count) {
    if (CN12_GM_MAIL_BARRIER_DEPLOYED || Enabled())
      return false;
    condition = "1=1";
    return true;
  }
  return gm_reward_db::BuildVisibleMailCondition(database, letter, condition);
}


} // namespace gm_native_mail
