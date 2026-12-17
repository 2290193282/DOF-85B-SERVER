// DB128 private helpers: exact native projection, no feature10 journal reuse.
class GmMailLock {
public:
  MySQL* database;
  unsigned connection;
  std::string name;
  bool acquired;


  GmMailLock(MySQL* db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context)
      : database(db), connection(0u), name("cn12gm_mail_"), acquired(false) {
    static const char digits[] = "0123456789abcdef";
    char owner[40];
    std::snprintf(owner, sizeof(owner), "%d_%u_", context.server_group, context.receiver_charac_no);
    name += owner;
    for (unsigned index = 0u; index < 16u; ++index) {
      name += digits[context.delivery_token[index] >> 4];
      name += digits[context.delivery_token[index] & 15u];
    }
  }


  bool Owns() {
    if (!database ||
        !database->set_query("SELECT CONNECTION_ID(),IS_USED_LOCK('%s'),@@autocommit",
                             name.c_str()) ||
        !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch())
      return false;
    unsigned current = 0u, lock = 0u, autocommit = 0u;
    return database->get_uint(0, current) && database->get_uint(1, lock) &&
           database->get_uint(2, autocommit) && current == connection && lock == connection &&
           autocommit == 1u;
  }


  bool Acquire() {
    if (!database || !database->set_query("SELECT CONNECTION_ID(),@@autocommit") ||
        !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch())
      return false;
    unsigned autocommit = 0u;
    if (!database->get_uint(0, connection) || !connection || !database->get_uint(1, autocommit) ||
        autocommit != 1u || !database->set_query("SELECT GET_LOCK('%s',0)", name.c_str()) ||
        !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch())
      return false;
    unsigned locked = 0u;
    acquired = database->get_uint(0, locked) && locked == 1u;
    return acquired && Owns();
  }


  std::string Predicate() const {
    char query[180];
    std::snprintf(query,
                  sizeof(query),
                  "CONNECTION_ID()=%u AND IS_USED_LOCK('%s')=%u",
                  connection,
                  name.c_str(),
                  connection);
    return query;
  }


  ~GmMailLock() {
    if (acquired && Owns() && database->set_query("SELECT RELEASE_LOCK('%s')", name.c_str()))
      (void)database->exec_redacted();
  }


};

class GmBoundDurability : public gm_reward_db::NativeMailDurabilityGate {
  SIG_MAILBOX_PERSISTENCE_CONTEXT context_;
  gm_reward_owner::Digest hash_;
  bool durable_;

public:


  GmBoundDurability(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                    const gm_reward_owner::Digest& hash,
                    bool durable)
      : context_(context), hash_(hash), durable_(durable) {
  }


  virtual bool Confirmed(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                         const gm_reward_owner::Digest& hash) const {
    return durable_ && std::memcmp(&context_, &context, sizeof(context)) == 0 && hash_ == hash;
  }


};


bool GmExpiration(const SIG_MAILBOX_SEND_NEW_MAIL::Request& request, int& output) {
  time_t timer = GlobalData::system_time()
                     ? static_cast<time_t>(GlobalData::system_time()->getCurSec())
                     : time(0);
  struct tm local;
  if (!localtime_r(&timer, &local))
    return false;
  ++local.tm_hour;
  local.tm_min = local.tm_sec = 0;
  const time_t next_hour = mktime(&local);
  if (next_hour < 0)
    return false;
  int64_t expiry = static_cast<int64_t>(next_hour);
  if (request.occ_time <= 14)
    expiry -= int64_t(86400) * request.occ_time;
  else if (request.occ_time > 15)
    expiry += int64_t(86400) * request.occ_time - 1296000;
  if (expiry < 0 || expiry > std::numeric_limits<int32_t>::max())
    return false;
  output = static_cast<int>(expiry);
  return true;
}


std::string GmPendingPredicate(MySQL* database,
                               GmMailLock& lock,
                               const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                               const gm_reward_owner::Digest& hash) {
  char* token = database->blob_to_str(2, const_cast<uint8_t*>(context.delivery_token), 16);
  char* digest = database->blob_to_str(3, const_cast<uint8_t*>(hash.bytes), 32);
  if (!token || !digest)
    return std::string();
  char query[700];
  std::snprintf(
      query,
      sizeof(query),
      "%s AND EXISTS(SELECT 1 FROM cn12_gm_mail_barrier WHERE receiver_charac_no=%u AND delivery_token='%s' AND consumer=11 AND server_group=%d AND payload_hash='%s' AND completed=0)",
      lock.Predicate().c_str(),
      context.receiver_charac_no,
      token,
      context.server_group,
      digest);
  return query;
}


bool GmEnsureLetter(MySQL* database,
                    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request,
                    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                    const gm_reward_owner::Digest& hash,
                    GmMailLock& lock,
                    int expire,
                    int& letter_id) {
  bool found = false;
  if (!FindExactDecideLetter(
          database, request, context.delivery_token, hash.bytes, found, letter_id))
    return false;
  if (found)
    return true;
  char text[513] = {}, sender[62] = {};
  database->escape_string(text, request.letter_text);
  database->escape_string(sender, request.sender_charac_name);
  const std::string predicate = GmPendingPredicate(database, lock, context, hash);
  char* token = database->blob_to_str(0, const_cast<uint8_t*>(context.delivery_token), 16);
  char* digest = database->blob_to_str(1, const_cast<uint8_t*>(hash.bytes), 32);
  if (predicate.empty() || !token || !digest || !lock.Owns() ||
      !database->set_query(
          "INSERT INTO letter(charac_no,send_charac_no,send_charac_name,letter_text,reg_date,stat,native_delivery_token_0828,native_delivery_payload_sha256_0828) SELECT %d,%d,'%s','%s',FROM_UNIXTIME(%d),1,'%s','%s' FROM DUAL WHERE %s",
          request.receiver_charac_no,
          request.sender_charac_no,
          sender,
          text,
          expire,
          token,
          digest,
          predicate.c_str()))
    return false;
  (void)database->exec_redacted();
  found = false;
  return lock.Owns() &&
         FindExactDecideLetter(
             database, request, context.delivery_token, hash.bytes, found, letter_id) &&
         found;
}


bool GmInsertPostal(MySQL* database,
                    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request,
                    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                    const gm_reward_owner::Digest& hash,
                    GmMailLock& lock) {
  int expiry = 0, letter = 0;
  if (!GmExpiration(request, expiry) ||
      !GmEnsureLetter(database, request, context, hash, lock, expiry, letter))
    return false;
  char sender[62] = {};
  database->escape_string(sender, request.sender_charac_name);
  const std::string predicate = GmPendingPredicate(database, lock, context, hash);
  char* guid =
      database->blob_to_str(0, const_cast<uint8_t*>(request.item_guid), sizeof(request.item_guid));
  char* random = database->blob_to_str(
      1, const_cast<uint8_t*>(request.random_option), sizeof(request.random_option));
  char* token = database->blob_to_str(2, const_cast<uint8_t*>(context.delivery_token), 16);
  char* digest = database->blob_to_str(3, const_cast<uint8_t*>(hash.bytes), 32);
  if (predicate.empty() || !guid || !random || !token || !digest || !lock.Owns() ||
      !database->set_query(
          "INSERT INTO postal(occ_time,send_charac_no,receive_charac_no,seal_flag,item_id,add_info,endurance,upgrade,amplify_option,amplify_value,gold,send_charac_name,creature_flag,avata_flag,letter_id,extend_info,item_guid,random_option,chronicle_value,seperate_upgrade,unlimit_flag,native_delivery_token_0828,native_delivery_payload_sha256_0828) SELECT FROM_UNIXTIME(%d),%d,%d,%u,%u,%u,%u,%u,%u,%u,%d,'%s',%u,%u,%d,%u,'%s','%s',%u,%u,%u,'%s','%s' FROM DUAL WHERE %s",
          expiry,
          request.sender_charac_no,
          request.receiver_charac_no,
          unsigned(request.seal_flag),
          request.item_id,
          request.add_info,
          unsigned(request.endurance),
          unsigned(request.upgrade),
          unsigned(request.amplify_option),
          unsigned(request.amplify_value),
          request.gold,
          sender,
          unsigned(request.creature_flag),
          unsigned(request.avatar_flag),
          letter,
          request.extend_info,
          guid,
          random,
          request.chronicle_value,
          unsigned(request.separate_upgrade),
          unsigned(request.unlimit_flag),
          token,
          digest,
          predicate.c_str()))
    return false;
  (void)database->exec_redacted();
  return lock.Owns();
}


bool HandleGmNativeMail(MySQL* db2,
                        MySQL* db3,
                        SIG_MAILBOX_SEND_NEW_MAIL* payload,
                        const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
                        ENUM_SERVER_GROUP group) {
  bool persisted = false;
  if (gm_native_mail::Enabled() && gm_native_mail::Context(context, payload->request)) {
    GmMailLock lock(db3, context);
    if (lock.Acquire()) {
      const gm_reward_db::MailAuthorization authorization =
          gm_reward_db::AuthorizeNativeMail(db2, db3, context, payload->request);
      if (authorization == gm_reward_db::kMailDelivered) {
        persisted = true; // Permanent receipt survives collection/cleanup.
      } else if (authorization == gm_reward_db::kMailReady && lock.Owns()) {
        gm_reward_owner::Bytes bytes(sizeof(payload->request));
        std::memcpy(&bytes[0], &payload->request, bytes.size());
        gm_reward_owner::Digest hash;
        if (gm_reward_owner::Hash(bytes, hash) &&
            gm_reward_db::ReserveNativeMail(db3, context, hash) && lock.Owns()) {
          bool found = false;
          if (FindExactDecidePostal(
                  db3, payload->request, context.delivery_token, hash.bytes, found)) {
            if (!found) {
              (void)GmInsertPostal(db3, payload->request, context, hash, lock);
              found = false;
              if (!FindExactDecidePostal(
                      db3, payload->request, context.delivery_token, hash.bytes, found))
                found = false;
            }
            if (found && lock.Owns()) {
              const bool synced =
                  gm_legacy_durability::FlushAndSync(
                      db3, gm_legacy_durability::kPostal | gm_legacy_durability::kLetter) &&
                  lock.Owns();
              found = false;
              if (synced &&
                  FindExactDecidePostal(
                      db3, payload->request, context.delivery_token, hash.bytes, found) &&
                  found) {
                GmBoundDurability proof(context, hash, true);
                persisted =
                    gm_reward_db::CompleteNativeMail(db3, context, hash, proof) && lock.Owns();
              }
            }
          }
        }
      }
    }
  }
  // Always replay-style success: owner confirmation/reload, never duplicate unread increments.
  const bool queued = SendResultInternal(persisted ? gm_reward_db::kGmMailReplayResult : -1,
                                         payload->request.receiver_charac_no,
                                         group,
                                         &context);
  return persisted && queued;
}
