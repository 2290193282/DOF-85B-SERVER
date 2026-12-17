#include "db_max_level_exp_gage.h"
#include "old_data/db/core/mysql.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"

#ifndef MAX_LEVEL_EXP_GAGE_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#else
extern MySQL* MaxLevelExpGageTestMailDatabase(int);
#endif

#include <climits>
#include <cstring>
#include <locale>
#include <sstream>

namespace max_level_exp_gage_db {
namespace {

const char* const kState = "taiwan_login.cn12_max_level_exp_gage_state";
const char* const kGainTable = "taiwan_login.cn12_max_level_exp_gage_gain";

struct State {
  uint32_t account, progress, pending;
  uint64_t revision, sequence;
  event11_remaining_mail::Envelope envelope;

  State() : account(0), progress(0), pending(0), revision(0), sequence(0), envelope() {}
};


template <class T> std::string Number(T value) {
  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << value;
  return output.str();
}


std::string Hex(const void* data, size_t size) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  static const char alphabet[] = "0123456789abcdef";
  std::string output;
  output.reserve(size * 2 + 3);
  output = "X'";
  for (size_t index = 0; index < size; ++index) {
    output += alphabet[bytes[index] >> 4];
    output += alphabet[bytes[index] & 15];
  }
  output += "'";
  return output;
}


bool Nonzero(const void* data, size_t size) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  for (size_t index = 0; index < size; ++index) {
    if (bytes[index])
      return true;
  }
  return false;
}


bool Sql(MySQL* database, const std::string& query) {
  return database && query.size() < 24000 && database->set_query("%s", query.c_str()) &&
         database->exec_redacted();
}


bool Query(MySQL* database, const std::string& query, int fields) {
  return Sql(database, query) && database->is_valid_col(fields - 1) &&
         !database->is_valid_col(fields);
}


bool Unsigned(MySQL* database, int column, uint64_t maximum, uint64_t& output) {
  if (!database->is_valid_data(column))
    return false;
  char text[24] = {};
  const int length = database->get_binary_length(column);
  if (length <= 0 || length >= static_cast<int>(sizeof(text)) ||
      !database->get_str(column, text, sizeof(text)) ||
      std::strlen(text) != static_cast<size_t>(length))
    return false;
  uint64_t value = 0;
  for (int index = 0; index < length; ++index) {
    const unsigned digit = static_cast<unsigned char>(text[index]) - '0';
    if (digit > 9 || digit > maximum || value > (maximum - digit) / 10)
      return false;
    value = value * 10 + digit;
  }
  output = value;
  return true;
}


bool Scalar(MySQL* database, const std::string& query, uint64_t& value) {
  return Query(database, query, 1) && database->get_n_rows() == 1 && database->fetch() &&
         Unsigned(database, 0, UINT64_MAX, value);
}


class Transaction {
public:
  explicit Transaction(MySQL* database) : database_(database), connection_(0), active_(false) {}

  ~Transaction() {
    if (active_ && !Sql(database_, "ROLLBACK"))
      database_->reset_connection_redacted();
  }

  bool Begin() {
    if (!Session(connection_))
      return false;
    active_ = true;
    return Sql(database_, "START TRANSACTION") && Same();
  }

  bool Same() {
    uint32_t current = 0;
    return connection_ && Session(current) && current == connection_;
  }

  bool Commit() {
    if (!active_ || !Same() || !Sql(database_, "COMMIT"))
      return false;
    active_ = false;
    return Same();
  }

  uint32_t connection() const { return connection_; }

  std::string Guard() const { return "CONNECTION_ID()=" + Number(connection_); }

private:
  bool Session(uint32_t& connection) {
    uint64_t id = 0, autocommit = 0;
    if (!Query(database_, "SELECT CONNECTION_ID(),@@autocommit", 2) ||
        database_->get_n_rows() != 1 || !database_->fetch() ||
        !Unsigned(database_, 0, UINT32_MAX, id) || !id ||
        !Unsigned(database_, 1, 1, autocommit) || autocommit != 1)
      return false;
    connection = static_cast<uint32_t>(id);
    return true;
  }

  MySQL* database_;
  uint32_t connection_;
  bool active_;
};


std::string CharacterKey(const Message& message) {
  return "server_group=" + Number(message.server_group) +
         " AND charac_no=" + Number(message.character_id);
}


bool RuleReady() {
  const max_level_exp_gage::Rule& rule = max_level_exp_gage::Config();
  return rule.valid && rule.maximum && rule.maximum <= INT_MAX && rule.rate &&
         rule.item == 10015134 && rule.count == 1 && !rule.sender.empty() &&
         rule.sender.size() < sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request().sender_charac_name) &&
         !rule.message.empty() &&
         rule.message.size() < sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request().letter_text) &&
         rule.sender.find('\0') == std::string::npos && rule.message.find('\0') == std::string::npos;
}


bool PinnedRuleValid(const Message& request, const gm_reward_owner::GmExpGageCompanion& companion) {
  if (!HeaderValid(request) || request.operation != kGain || request.code != kOk ||
      !request.delta || request.delta > INT_MAX || request.delta != companion.raw_delta ||
      std::memcmp(request.source_token, companion.source_token, 16u) || !Nonzero(request.source_token, 16u) ||
      Nonzero(&request.envelope, sizeof(request.envelope)) || companion.magic != 0x31434747u ||
      companion.version != 1u || companion.policy != 1u || !companion.rate || !companion.maximum ||
      companion.maximum > INT_MAX || companion.item != 10015134u || companion.count != 1u ||
      companion.campaign != max_level_exp_gage::kCampaign || !companion.sender_length ||
      companion.sender_length > 29u || !companion.message_length || companion.message_length >= 256u)
    return false;
  // Reconstruct only the canonical companion encoding, not the active PVF.
  gm_reward_owner::EffectIntent effect;
  effect.kind = gm_reward_owner::kExpGageCredit;
  gm_reward_owner::ExpEffectPayload payload = {};
  payload.magic = 0x31505845u; payload.kind = effect.kind; payload.cap_experience = request.delta;
  effect.payload.resize(sizeof(payload)); std::memcpy(&effect.payload[0], &payload, sizeof(payload));
  std::memcpy(effect.business_key.bytes, companion.source_token, 16u);
  if (!gm_reward_owner::Hash(effect.payload, effect.payload_hash) ||
      !gm_reward_owner::BindGageCompanion(effect, companion.rate, companion.maximum, companion.item,
        companion.count, companion.campaign, std::string(companion.sender, companion.sender_length),
        std::string(companion.message, companion.message_length))) return false;
  return effect.owner_projection.size() == sizeof(companion) &&
      std::memcmp(&effect.owner_projection[0], &companion, sizeof(companion)) == 0;
}


bool PersistedPendingEnvelopeValid(const Message& message, const State& state) {
  const event11_remaining_mail::Envelope& envelope = state.envelope;
  const SIG_MAILBOX_SEND_NEW_MAIL::Request& request = envelope.request;
  if (!state.sequence || envelope.feature != max_level_exp_gage::kFeature ||
      envelope.campaign != max_level_exp_gage::kCampaign || envelope.account != message.account_id ||
      envelope.logical0 != state.sequence || envelope.logical1 ||
      request.receiver_charac_no != static_cast<int32_t>(message.character_id) ||
      request.server_group != message.server_group || request.item_id != 10015134u || request.add_info != 1u ||
      request.sender_charac_no || request.gold || request.old_letter_id || request.db_work ||
      request.avatar_flag || request.creature_flag || request.unlimit_flag ||
      request.occ_time <= 0 || request.occ_time > 365 || !request.letter_text_length || request.letter_text_length >= 256u ||
      !request.sender_charac_name[0] || !std::memchr(request.sender_charac_name, 0, sizeof(request.sender_charac_name))) return false;
  return event11_remaining_mail::Valid(envelope);
}


int Schema(MySQL* database) {
  uint64_t count = 0;
  if (!Scalar(database,
              "SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' "
              "AND TABLE_NAME IN ('cn12_max_level_exp_gage_state','cn12_max_level_exp_gage_gain') "
              "AND ENGINE='InnoDB'", count))
    return -1;
  if (count != 2)
    return 0;
  if (!event11_remaining_mail::SchemaReady(database))
    return 0;
  if (!Query(database,
             "SELECT account_id,progress,revision,claim_sequence,pending,pending_envelope FROM " +
                 std::string(kState) + " LIMIT 0", 6) || database->get_n_rows() != 0 ||
      !Query(database,
             "SELECT account_id,source_token,raw_delta,accepted_delta,rule_rate,rule_maximum FROM " +
                 std::string(kGainTable) + " LIMIT 0", 6) || database->get_n_rows() != 0)
    return -1;
  if (!Scalar(database,
              "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics "
              "WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='cn12_max_level_exp_gage_state' "
              "AND NON_UNIQUE=0 GROUP BY INDEX_NAME HAVING GROUP_CONCAT(COLUMN_NAME ORDER BY "
              "SEQ_IN_INDEX)='server_group,charac_no') required_state_key", count))
    return -1;
  if (count != 1)
    return 0;
  if (!Scalar(database,
              "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics "
              "WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='cn12_max_level_exp_gage_gain' "
              "AND NON_UNIQUE=0 GROUP BY INDEX_NAME HAVING GROUP_CONCAT(COLUMN_NAME ORDER BY "
              "SEQ_IN_INDEX)='server_group,charac_no,source_token') required_source_key", count))
    return -1;
  return count == 1 ? 1 : 0;
}


int OwnedCharacter(MySQL* database, const Message& message, uint32_t& level) {
  if (!Query(database,
             "SELECT m_id,lev FROM charac_info WHERE charac_no=" + Number(message.character_id) +
                 " AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2 LOCK IN SHARE MODE", 2))
    return -1;
  if (database->get_n_rows() == 0)
    return 0;
  uint64_t account = 0, stored_level = 0;
  if (database->get_n_rows() != 1 || !database->fetch() ||
      !Unsigned(database, 0, UINT32_MAX, account) ||
      !Unsigned(database, 1, 200, stored_level))
    return -1;
  if (account != message.account_id)
    return 0;
  level = static_cast<uint32_t>(stored_level);
  return 1;
}


bool ReadState(MySQL* database, const Message& message, State& state) {
  if (!Query(database,
             "SELECT account_id,progress,revision,claim_sequence,pending,pending_envelope FROM " +
                 std::string(kState) + " WHERE " + CharacterKey(message) + " FOR UPDATE", 6) ||
      database->get_n_rows() != 1 || !database->fetch())
    return false;
  uint64_t account = 0, progress = 0, pending = 0;
  if (!Unsigned(database, 0, UINT32_MAX, account) || account != message.account_id ||
      !Unsigned(database, 1, max_level_exp_gage::Config().maximum, progress) ||
      !Unsigned(database, 2, UINT64_MAX, state.revision) ||
      !Unsigned(database, 3, UINT64_MAX, state.sequence) || !Unsigned(database, 4, 1, pending))
    return false;
  state.account = static_cast<uint32_t>(account);
  state.progress = static_cast<uint32_t>(progress);
  state.pending = static_cast<uint32_t>(pending);
  const int length = database->get_binary_length(5);
  if (!state.pending)
    return length == 0;
  if (!state.sequence || length != sizeof(state.envelope) ||
      !database->get_binary(5, &state.envelope, sizeof(state.envelope)))
    return false;
  Message owner = message;
  owner.claim_sequence = state.sequence - 1;
  return EnvelopeValid(owner, state.envelope);
}


bool EnsureState(MySQL* database, const Message& message, Transaction& transaction, State& state) {
  return Sql(database,
             "INSERT INTO " + std::string(kState) +
                 "(server_group,charac_no,account_id,progress,revision,claim_sequence,pending,"
                 "pending_envelope) SELECT " + Number(message.server_group) + "," +
                 Number(message.character_id) + "," + Number(message.account_id) +
                 ",0,0,0,0,X'' FROM DUAL WHERE " + transaction.Guard() +
                 " ON DUPLICATE KEY UPDATE charac_no=charac_no") &&
         transaction.Same() && ReadState(database, message, state) && transaction.Same();
}


bool ReadPinnedState(MySQL* database, const Message& message, State& state, bool& exists, bool lock) {
  exists = false;
  if (!Query(database, "SELECT account_id,progress,revision,claim_sequence,pending,pending_envelope FROM " +
      std::string(kState) + " WHERE " + CharacterKey(message) + (lock ? " FOR UPDATE" : " LIMIT 2"), 6)) return false;
  if (!database->get_n_rows()) return true;
  uint64_t account = 0u, progress = 0u, pending = 0u;
  if (database->get_n_rows() != 1 || !database->fetch() ||
      !Unsigned(database, 0, UINT32_MAX, account) || account != message.account_id ||
      !Unsigned(database, 1, UINT32_MAX, progress) || !Unsigned(database, 2, UINT64_MAX, state.revision) ||
      !Unsigned(database, 3, UINT64_MAX, state.sequence) || !Unsigned(database, 4, 1u, pending)) return false;
  state.account = account; state.progress = progress; state.pending = pending; exists = true;
  const int length = database->get_binary_length(5);
  if (!state.pending) return length == 0;
  if (length != sizeof(state.envelope) || !database->get_binary(5, &state.envelope, sizeof(state.envelope))) return false;
  return PersistedPendingEnvelopeValid(message, state);
}


bool EnsurePinnedState(MySQL* database, const Message& request, Transaction& transaction, State& state) {
  bool exists = false;
  return Sql(database, "INSERT INTO " + std::string(kState) +
      "(server_group,charac_no,account_id,progress,revision,claim_sequence,pending,pending_envelope) SELECT " +
      Number(request.server_group) + "," + Number(request.character_id) + "," + Number(request.account_id) +
      ",0,0,0,0,X'' FROM DUAL WHERE " + transaction.Guard() + " ON DUPLICATE KEY UPDATE charac_no=charac_no") &&
      transaction.Same() && ReadPinnedState(database, request, state, exists, true) && exists && transaction.Same();
}


MySQL* MailDatabase(int group) {
#ifdef MAX_LEVEL_EXP_GAGE_DB_CORE_TEST
  return MaxLevelExpGageTestMailDatabase(group);
#else
  if (!GlobalData::s_db_mgr || group < 0 || group >= 18)
    return 0;
  return GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB3,
                                              static_cast<ENUM_SERVER_GROUP>(group));
#endif
}


bool ExactCompletedBarrier(MySQL* database, const Message& message,
                           const event11_remaining_mail::Envelope& envelope, bool& completed) {
  completed = false;
  MySQL* mail = MailDatabase(message.server_group);
  if (!mail || mail == database ||
      !Query(mail,
             "SELECT consumer,server_group,payload_sha256,completed,schema_version FROM "
             "cn12_event11_mail_barrier WHERE receiver_charac_no=" +
                 Number(message.character_id) + " AND delivery_token=" + Hex(envelope.token, 16) +
                 " LIMIT 2", 5))
    return false;
  if (mail->get_n_rows() == 0)
    return true;
  uint64_t consumer = 0, group = 0, done = 0, version = 0;
  uint8_t digest[32] = {};
  if (mail->get_n_rows() != 1 || !mail->fetch() || !Unsigned(mail, 0, 65535, consumer) ||
      consumer != event11_remaining_mail::kConsumer || !Unsigned(mail, 1, 17, group) ||
      group != static_cast<uint32_t>(message.server_group) ||
      mail->get_binary_length(2) != sizeof(digest) ||
      !mail->get_binary(2, digest, sizeof(digest)) ||
      std::memcmp(digest, envelope.payload_sha, sizeof(digest)) ||
      !Unsigned(mail, 3, 1, done) || !Unsigned(mail, 4, 1, version) || version != 1)
    return false;
  completed = done != 0;
  return true;
}


bool HistoricalReceipt(MySQL* database, const Message& request, const State& state,
                       Code& code) {
  const event11_remaining_mail::Envelope& envelope = request.envelope;
  Message owner = request;
  if (!envelope.logical0 || envelope.logical0 > state.sequence) {
    code = kUnavailable;
    return true;
  }
  owner.claim_sequence = envelope.logical0 - 1;
  if (!EnvelopeValid(owner, envelope)) {
    code = kConflict;
    return true;
  }
  if (!Query(database,
             "SELECT envelope,authorized,delivered,payload_sha FROM "
             "taiwan_login.cn12_event11_remaining_outbox WHERE delivery_token=" +
                 Hex(envelope.token, 16) + " LIMIT 2", 4))
    return false;
  if (database->get_n_rows() == 0) {
    code = kUnavailable;
    return true;
  }
  event11_remaining_mail::Envelope stored;
  uint64_t authorized = 0, delivered = 0;
  uint8_t digest[32] = {};
  if (database->get_n_rows() != 1 || !database->fetch() ||
      database->get_binary_length(0) != sizeof(stored) ||
      !database->get_binary(0, &stored, sizeof(stored)) ||
      std::memcmp(&stored, &envelope, sizeof(stored)) ||
      !Unsigned(database, 1, 1, authorized) || !Unsigned(database, 2, 1, delivered) ||
      database->get_binary_length(3) != sizeof(digest) ||
      !database->get_binary(3, digest, sizeof(digest)) ||
      std::memcmp(digest, envelope.payload_sha, sizeof(digest)))
    return false;
  if (!authorized || !delivered) {
    code = kPending;
    return true;
  }
  bool completed = false;
  if (!ExactCompletedBarrier(database, request, envelope, completed))
    return false;
  code = completed ? kOk : kPending;
  return true;
}


bool RecoverReceipt(MySQL* database, const Message& message, Transaction& transaction, State& state) {
  if (!state.pending)
    return true;
  bool delivered = false, completed = false;
  if (!event11_remaining_mail::Delivered(database, state.envelope, delivered) ||
      !transaction.Same())
    return false;
  if (!delivered)
    return true;
  if (!ExactCompletedBarrier(database, message, state.envelope, completed) || !transaction.Same())
    return false;
  if (!completed)
    return true;
  if (state.revision == UINT64_MAX ||
      !Sql(database,
           "UPDATE " + std::string(kState) +
               " SET pending=0,pending_envelope=X'',revision=revision+1 WHERE " +
               CharacterKey(message) + " AND account_id=" + Number(message.account_id) +
               " AND pending=1 AND revision=" + Number(state.revision) +
               " AND claim_sequence=" + Number(state.sequence) + " AND " + transaction.Guard()) ||
      database->getAffectedRowCount() != 1 || !transaction.Same())
    return false;
  state.pending = 0;
  ++state.revision;
  std::memset(&state.envelope, 0, sizeof(state.envelope));
  return true;
}


void Fill(Message& message, const State& state, Code code) {
  message.progress = state.progress;
  message.pending = state.pending;
  message.revision = state.revision;
  message.claim_sequence = state.sequence;
  message.envelope = state.envelope;
  message.code = code;
}


bool GainWithRule(MySQL* database, const Message& request, Transaction& transaction,
                  State& state, Code& code, uint32_t rate, uint32_t maximum, bool pinned) {
  const std::string source_key = CharacterKey(request) +
                                 " AND source_token=" + Hex(request.source_token, 16);
  if (!Query(database,
             "SELECT account_id,raw_delta,accepted_delta,rule_rate,rule_maximum FROM " + std::string(kGainTable) +
                 " WHERE " + source_key + " FOR UPDATE", 5))
    return false;
  const int rows = database->get_n_rows();
  if (rows == 1) {
    uint64_t account = 0, raw = 0, accepted = 0, old_rate = 0, old_maximum = 0;
    if (!database->fetch() || !Unsigned(database, 0, UINT32_MAX, account) ||
        !Unsigned(database, 1, INT_MAX, raw) || !Unsigned(database, 2, UINT32_MAX, accepted) ||
        !Unsigned(database, 3, UINT32_MAX, old_rate) || !Unsigned(database, 4, UINT32_MAX, old_maximum))
      return false;
    code = account == request.account_id && raw == request.delta &&
        (!pinned || (old_rate == rate && old_maximum == maximum && accepted <= maximum &&
            accepted <= uint64_t(raw) * rate / 100u)) ? kOk : kConflict;
    return transaction.Same();
  }
  if (rows != 0 || state.revision == UINT64_MAX)
    return false;
  const uint64_t gained = uint64_t(request.delta) * rate / 100;
  const uint64_t room = maximum > state.progress ? uint64_t(maximum) - state.progress : 0u;
  const uint32_t accepted = static_cast<uint32_t>(gained < room ? gained : room);
  // Zero-credit sources are still final: replaying them after a later claim
  // must not turn a previously discarded overflow into new experience.
  if (!Sql(database,
           "INSERT INTO " + std::string(kGainTable) +
               "(server_group,charac_no,account_id,source_token,raw_delta,accepted_delta,"
               "rule_rate,rule_maximum) SELECT " + Number(request.server_group) + "," +
               Number(request.character_id) + "," + Number(request.account_id) + "," +
               Hex(request.source_token, 16) + "," + Number(request.delta) + "," + Number(accepted) +
               "," + Number(rate) + "," + Number(maximum) +
               " FROM DUAL WHERE " + transaction.Guard()) ||
      database->getAffectedRowCount() != 1 || !transaction.Same() ||
      !Sql(database,
           "UPDATE " + std::string(kState) + " SET progress=" + Number(state.progress + accepted) +
               ",revision=revision+1 WHERE " + CharacterKey(request) +
               " AND account_id=" + Number(request.account_id) +
               " AND revision=" + Number(state.revision) + " AND " + transaction.Guard()) ||
      database->getAffectedRowCount() != 1 || !transaction.Same())
    return false;
  state.progress += accepted;
  ++state.revision;
  code = kOk;
  return true;
}


bool Gain(MySQL* database, const Message& request, Transaction& transaction, State& state, Code& code) {
  const max_level_exp_gage::Rule& rule = max_level_exp_gage::Config();
  return GainWithRule(database, request, transaction, state, code, rule.rate, rule.maximum, false);
}


bool Claim(MySQL* database, const Message& request, Transaction& transaction,
           State& state, uint32_t level, Code& code) {
  if (state.pending) {
    code = kPending;
    return true;
  }
  if (level != max_level_exp_gage::kMaximumLevel) {
    code = kUnavailable;
    return true;
  }
  if (state.progress < max_level_exp_gage::Config().maximum) {
    code = kNotEnough;
    return true;
  }
  Message owner = request;
  owner.claim_sequence = state.sequence;
  if (state.revision == UINT64_MAX || state.sequence == UINT64_MAX ||
      request.revision != state.revision || request.claim_sequence != state.sequence ||
      !EnvelopeValid(owner, request.envelope)) {
    code = kConflict;
    return true;
  }
  if (!event11_remaining_mail::Reserve(database, request.envelope,
                                      transaction.connection(), true) || !transaction.Same() ||
      !Sql(database,
           "UPDATE " + std::string(kState) +
               " SET progress=0,pending=1,pending_envelope=" + Hex(&request.envelope, sizeof(request.envelope)) +
               ",revision=revision+1,claim_sequence=claim_sequence+1 WHERE " + CharacterKey(request) +
               " AND account_id=" + Number(request.account_id) +
               " AND pending=0 AND revision=" + Number(state.revision) +
               " AND claim_sequence=" + Number(state.sequence) + " AND " + transaction.Guard()) ||
      database->getAffectedRowCount() != 1 || !transaction.Same())
    return false;
  state.progress = 0;
  state.pending = 1;
  ++state.revision;
  ++state.sequence;
  state.envelope = request.envelope;
  code = kOk;
  return true;
}


#ifndef MAX_LEVEL_EXP_GAGE_DB_CORE_TEST
bool Send(const Message& message, MsgQueueMgr::QUEUE_IDX queue) {
  StreamPool* pool = GlobalData::stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return false;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream)
    return false;
  CStreamGuard guard(stream, true);
  *guard << kSignal;
  *guard << (queue == MsgQueueMgr::DISPATCH_Q ? -1 : message.user_idx);
  Message* output = reinterpret_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));
  if (!output)
    return false;
  *output = message;
  return queues->put(queue, guard) == 1;
}
#endif

} // namespace


bool HeaderValid(const Message& message) {
  return message.magic == kMagic && message.version == kVersion &&
         message.operation >= kLoad && message.operation <= kReceipt && message.user_idx >= 0 &&
         message.server_group >= 0 && message.server_group < 18 && message.unique_id &&
         message.account_id && message.account_id <= INT_MAX && message.character_id &&
         message.character_id <= INT_MAX && message.session_token && message.request_token;
}


bool EnvelopeValid(const Message& message, const event11_remaining_mail::Envelope& envelope) {
  const max_level_exp_gage::Rule& rule = max_level_exp_gage::Config();
  const SIG_MAILBOX_SEND_NEW_MAIL::Request& request = envelope.request;
  if (!RuleReady() || !HeaderValid(message) || message.claim_sequence == UINT64_MAX ||
      envelope.feature != max_level_exp_gage::kFeature ||
      envelope.campaign != max_level_exp_gage::kCampaign || envelope.account != message.account_id ||
      envelope.logical0 != message.claim_sequence + 1 || envelope.logical1 ||
      request.receiver_charac_no != static_cast<int32_t>(message.character_id) ||
      request.server_group != message.server_group || request.item_id != rule.item ||
      request.add_info != rule.count || request.sender_charac_no || request.gold ||
      request.old_letter_id || request.db_work || request.avatar_flag || request.creature_flag ||
      request.unlimit_flag || request.occ_time <= 0 || request.occ_time > 365 ||
      request.letter_text_length != rule.message.size() ||
      std::memcmp(request.sender_charac_name, rule.sender.c_str(), rule.sender.size()) ||
      std::memcmp(request.letter_text, rule.message.c_str(), rule.message.size()))
    return false;
  for (size_t index = rule.sender.size(); index < sizeof(request.sender_charac_name); ++index) {
    if (request.sender_charac_name[index])
      return false;
  }
  for (size_t index = rule.message.size(); index < sizeof(request.letter_text); ++index) {
    if (request.letter_text[index])
      return false;
  }
  return event11_remaining_mail::Valid(envelope);
}


bool ProcessCore(MySQL* database, Message& message) {
  const Message request = message;
  message.code = kDatabaseError;
  if (!database)
    return false;
  if (!HeaderValid(request) || request.code != kOk || !RuleReady()) {
    message.code = kUnavailable;
    return true;
  }
  if ((request.operation == kGain && (!request.delta || request.delta > INT_MAX ||
                                    !Nonzero(request.source_token, sizeof(request.source_token)))) ||
      (request.operation != kGain && (request.delta ||
                                     Nonzero(request.source_token, sizeof(request.source_token))))) {
    message.code = kConflict;
    return true;
  }
  const int schema = Schema(database);
  if (schema < 0)
    return false;
  if (!schema) {
    message.code = kSchemaUnavailable;
    return true;
  }
  Transaction transaction(database);
  if (!transaction.Begin())
    return false;
  uint32_t level = 0;
  const int owned = OwnedCharacter(database, request, level);
  if (owned < 0)
    return false;
  if (!owned) {
    message.code = kUnavailable;
    return true;
  }
  State state;
  if (!transaction.Same() || !EnsureState(database, request, transaction, state))
    return false;
  Code code = kOk;
  if (request.operation == kReceipt && state.pending &&
      Nonzero(&request.envelope, sizeof(request.envelope)) &&
      std::memcmp(&request.envelope, &state.envelope, sizeof(state.envelope))) {
    if (!transaction.Commit())
      return false;
    Fill(message, state, kConflict);
    return true;
  }
  if ((request.operation == kLoad || request.operation == kReceipt) &&
      !RecoverReceipt(database, request, transaction, state))
    return false;
  if (request.operation == kGain && !Gain(database, request, transaction, state, code))
    return false;
  if (request.operation == kClaim && !Claim(database, request, transaction, state, level, code))
    return false;
  if (request.operation == kReceipt && state.pending)
    code = kPending;
  if (request.operation == kReceipt && !state.pending &&
      Nonzero(&request.envelope, sizeof(request.envelope)) &&
      (!HistoricalReceipt(database, request, state, code) || !transaction.Same()))
    return false;
  if (!transaction.Commit())
    return false;
  Fill(message, state, code);
  return true;
}


Code PreflightPinnedGain(MySQL* database, const Message& request,
                         const gm_reward_owner::GmExpGageCompanion& companion, uint32_t expected_level) {
  if (!database) return kDatabaseError;
  if (!PinnedRuleValid(request, companion) || !expected_level || expected_level > 85u) return kConflict;
  const int schema = Schema(database);
  if (schema < 0) return kDatabaseError;
  if (!schema) return kSchemaUnavailable;
  uint32_t level = 0u; const int owned = OwnedCharacter(database, request, level);
  if (owned < 0) return kDatabaseError;
  if (!owned || level != expected_level) return kUnavailable;
  State state; bool exists = false;
  return ReadPinnedState(database, request, state, exists, false) ? kOk : kConflict;
}


bool ExactPinnedGainReceipt(MySQL* database, const Message& request,
                            const gm_reward_owner::GmExpGageCompanion& companion) {
  if (!PinnedRuleValid(request, companion) || !Query(database,
      "SELECT account_id,raw_delta,accepted_delta,rule_rate,rule_maximum FROM " + std::string(kGainTable) +
      " WHERE " + CharacterKey(request) + " AND source_token=" + Hex(request.source_token, 16u) + " LIMIT 2", 5) ||
      database->get_n_rows() != 1 || !database->fetch()) return false;
  uint64_t account = 0u, raw = 0u, accepted = 0u, rate = 0u, maximum = 0u;
  return Unsigned(database, 0, UINT32_MAX, account) && account == request.account_id &&
      Unsigned(database, 1, INT_MAX, raw) && raw == companion.raw_delta &&
      Unsigned(database, 2, UINT32_MAX, accepted) && accepted <= companion.maximum &&
      accepted <= uint64_t(raw) * companion.rate / 100u &&
      Unsigned(database, 3, UINT32_MAX, rate) && rate == companion.rate &&
      Unsigned(database, 4, UINT32_MAX, maximum) && maximum == companion.maximum;
}


bool ProcessPinnedGain(MySQL* database, Message& message,
                       const gm_reward_owner::GmExpGageCompanion& companion) {
  const Message request = message; message.code = kDatabaseError;
  if (!database) return false;
  if (!PinnedRuleValid(request, companion)) { message.code = kConflict; return true; }
  const int schema = Schema(database);
  if (schema < 0) return false;
  if (!schema) { message.code = kSchemaUnavailable; return true; }
  Transaction transaction(database);
  if (!transaction.Begin()) return false;
  uint32_t level = 0u; const int owned = OwnedCharacter(database, request, level);
  if (owned < 0) return false;
  if (!owned || level != 85u) { message.code = kUnavailable; return true; }
  State state; Code code = kOk;
  if (!transaction.Same() || !EnsurePinnedState(database, request, transaction, state) ||
      !GainWithRule(database, request, transaction, state, code, companion.rate, companion.maximum, true) ||
      !transaction.Commit()) return false;
  Fill(message, state, code);
  if (code != kOk) return true;
  // Return only a revalidated durable source row, not SQL/queue acceptance.
  if (!ExactPinnedGainReceipt(database, request, companion)) { message.code = kDatabaseError; return false; }
  return true;
}


#ifndef MAX_LEVEL_EXP_GAGE_DB_CORE_TEST
bool Queue(const Message& message) {
  return HeaderValid(message) && message.code == kOk && Send(message, MsgQueueMgr::FEATURE_DB_Q);
}


bool Database::dispatch(int signal, int user_idx, Stream* stream) {
  if (signal != kSignal || !stream || stream->length() != sizeof(Message))
    return false;
  Message message;
  std::memcpy(&message, stream->get_buffer(), sizeof(message));
  if (user_idx != message.user_idx || !HeaderValid(message))
    return false;
  // An already accepted gain/claim remains owned after the network session
  // ends. SQL ownership, not DBDispatcher's live-CUser gate, authorizes it.
  MySQL* database = GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandleExact(
      DB_HANDLE_FEATURE_DB2, static_cast<ENUM_SERVER_GROUP>(message.server_group)) : 0;
  if (!ProcessCore(database, message))
    message.code = kDatabaseError;
  return Send(message, MsgQueueMgr::DISPATCH_Q);
}


int Reply::dispatch_sig(CUser* user, char* payload, int size) {
  if (payload && size == sizeof(Message)) {
    Message message;
    std::memcpy(&message, payload, sizeof(message));
    if (HeaderValid(message))
      max_level_exp_gage::OnDatabaseResult(user, message);
  }
  return 0;
}
#endif

} // namespace max_level_exp_gage_db
