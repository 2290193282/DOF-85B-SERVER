#ifdef MAX_LEVEL_EXP_GAGE_RUNTIME_TEST
#include "gage_runtime_fixture_types.h"
#else
#include "db_max_level_exp_gage.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_timeout_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/log/format/clog.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/checksum.h"
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstring>
#include <map>
#include <vector>

namespace max_level_exp_gage {
namespace {
namespace db = max_level_exp_gage_db;

#ifdef MAX_LEVEL_EXP_GAGE_RUNTIME_TEST
typedef GageFixtureClock Clock;
#else
typedef std::chrono::steady_clock Clock;
#endif

Rule rule;
bool initialized = false;
bool ready = false;
bool schema_unavailable[18] = {};

class Entropy {
public:


  Entropy() : fd_(-1) {
  }


  ~Entropy() {
#ifndef MAX_LEVEL_EXP_GAGE_RUNTIME_TEST
    if (fd_ >= 0)
      ::close(fd_);
#endif
  }


  bool Open() {
#ifdef MAX_LEVEL_EXP_GAGE_RUNTIME_TEST
    fd_ = 1;
#else
    if (fd_ < 0)
      fd_ = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
#endif
    return fd_ >= 0;
  }


  bool Read(void* output, size_t size) {
    if (fd_ < 0 || !output || !size)
      return false;
#ifdef MAX_LEVEL_EXP_GAGE_RUNTIME_TEST
    return GageFixtureRandom(output, size);
#else
    size_t offset = 0;
    while (offset < size) {
      const ssize_t count = ::read(fd_, static_cast<uint8_t*>(output) + offset, size - offset);
      if (count < 0 && errno == EINTR)
        continue;
      if (count <= 0)
        return false;
      offset += static_cast<size_t>(count);
    }
    return true;
#endif
  }


private:
  int fd_;
} entropy;

struct Session {
  CUser* owner;
  int uid, group;
  uint32_t unique, account, character;
  uint64_t token, serial, revision, claim_sequence;
  uint32_t confirmed, buffered;
  bool loaded, failed, active, accepted, mail_pending, claim_requested, refresh;
  bool has_receipt_retry, has_trailing_gain;
  db::Message request, receipt_retry, trailing_gain;
  event11_remaining_mail::Envelope envelope;
  Clock::time_point last_send, last_flush, last_mail;


  Session()
      : owner(0), uid(-1), group(-1), unique(0), account(0), character(0), token(0), serial(0),
        revision(0), claim_sequence(0), confirmed(0), buffered(0), loaded(false), failed(false),
        active(false), accepted(false), mail_pending(false), claim_requested(false), refresh(false),
        has_receipt_retry(false), has_trailing_gain(false), request(), receipt_retry(),
        trailing_gain(), envelope(), last_send(Clock::now()), last_flush(last_send),
        last_mail(last_send - std::chrono::seconds(2)) {
  }


};

std::map<int, Session> sessions;
std::map<uint64_t, Session> detached;


bool Any(const uint8_t* bytes, size_t count) {
  for (size_t index = 0; index < count; ++index) {
    if (bytes[index])
      return true;
  }
  return false;
}


bool NewSessionToken(uint64_t& output) {
  for (unsigned attempt = 0; attempt < 8; ++attempt) {
    uint64_t value = 0;
    if (!entropy.Read(&value, sizeof(value)))
      return false;
    bool used = detached.count(value) != 0;
    for (const auto& entry : sessions)
      used = used || entry.second.token == value;
    if (value && !used) {
      output = value;
      return true;
    }
  }
  return false;
}


bool GainSource(db::Message& message) {
  // A fresh random session plus its non-repeating request sequence provides
  // the entropy/uniqueness domain; no process-lifetime token set is retained.
  uint8_t input[64] = {};
  static const char domain[] = "CN12_MAXLEVEL_GAIN_V1";
  std::memcpy(input, domain, sizeof(domain) - 1);
  std::memcpy(input + 24, &message.session_token, 8);
  std::memcpy(input + 32, &message.request_token, 8);
  std::memcpy(input + 40, &message.unique_id, 4);
  std::memcpy(input + 44, &message.account_id, 4);
  std::memcpy(input + 48, &message.character_id, 4);
  std::memcpy(input + 52, &message.server_group, 4);
  std::memcpy(input + 56, &message.user_idx, 4);
  uint8_t digest[32] = {};
  CNChecksumSha256 checksum;
  if (checksum.MakeChecksumFromMemory(input, sizeof(input), digest, sizeof(digest)) !=
          CHECKSUM_RESULT_OK ||
      !Any(digest, 16))
    return false;
  std::memcpy(message.source_token, digest, 16);
  return true;
}


bool GameIdentity(const CUser* user) {
  // The recovered get_state ABI is non-const although it only reads state.
  const int state = user ? const_cast<CUser*>(user)->get_state() : 0;
  return user && user->GetUID() >= 0 && user->get_unique_id() != 0 && user->get_acc_id() > 0 &&
         user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 && user->GetServerGroup() < 18 &&
         state >= 3 && state <= 12;
}


bool Identity(const CUser* user, const Session& session) {
  return GameIdentity(user) && user == session.owner && user->GetUID() == session.uid &&
         static_cast<uint32_t>(user->get_unique_id()) == session.unique &&
         static_cast<uint32_t>(user->get_acc_id()) == session.account &&
         static_cast<uint32_t>(user->getCurCharacNo()) == session.character &&
         user->GetServerGroup() == session.group && session.token != 0;
}


CUser* LiveUser(const Session& session, CUser* supplied = 0) {
  if (Identity(supplied, session))
    return supplied;
  CGameManager* manager = G_CGameManager();
  CUser* user = manager ? manager->getUser(session.uid, 0) : 0;
  return Identity(user, session) ? user : 0;
}


bool SameRole(const Session& left, const Session& right) {
  return left.account == right.account && left.character == right.character &&
         left.group == right.group;
}


void MarkRoleForReload(const Session& completed) {
  for (auto& entry : sessions) {
    if (entry.second.token != completed.token && SameRole(entry.second, completed))
      entry.second.refresh = true;
  }
}


bool Tag(const char* expected) {
  int number = 0;
  float real = 0;
  std::string text;
  return ScanAll(&number, &real, &text) == DNF_TOK_TYPE && text == expected;
}


bool Number(uint32_t& value) {
  int number = 0;
  float real = 0;
  std::string text;
  const DNFLEX_TOKEN type = ScanAll(&number, &real, &text);
  if ((type != DNF_TOK_DECIMAL && type != DNF_TOK_HEXADECIMAL) || number <= 0)
    return false;
  value = static_cast<uint32_t>(number);
  return true;
}


bool String(std::string& value) {
  int number = 0;
  float real = 0;
  return ScanAll(&number, &real, &value) == DNF_TOK_STRING && !value.empty();
}


bool ResolvePostal(const std::string& key, size_t limit, const char* fallback, std::string& value) {
  bool found = false;
  const char* text = g_scriptStringManager_.findString(4, key.c_str(), &found);
  if (found && text && *text && std::strlen(text) < limit) {
    value = text;
    return true;
  }
  STScriptFileList* files = g_scriptStringManager_.getStringFileList();
  if (files && files->size() <= 256) {
    for (const auto& file : *files) {
      found = false;
      text = g_scriptStringManager_.findString(file.first, key.c_str(), &found);
      if (found && text && *text && std::strlen(text) < limit) {
        value = text;
        return true;
      }
    }
  }
  // Some Taiwan string tables do not contain these CN-only message keys.
  // Preserve a bounded meaningful postal label, never the unresolved key.
  value = fallback;
  return !value.empty() && value.size() < limit;
}


bool LoadRule() {
  if (!loadRDARScriptFile("Etc/", "ExpandExpGage.etc"))
    return false;
  Rule candidate;
  std::string sender_key, message_key;
  bool valid = Tag("[max gage exp]") && Number(candidate.maximum) && Tag("[exp gain rate]") &&
               Number(candidate.rate) && Tag("[reward item index]") && Number(candidate.item) &&
               Tag("[reward item count]") && Number(candidate.count) && Tag("[postal sender]") &&
               String(sender_key) && Tag("[postal message]") && String(message_key);
  int number = 0;
  float real = 0;
  std::string text;
  valid = valid && ScanAll(&number, &real, &text) == DNF_TOK_EOF;
  unloadRDARScriptFile();
  if (!valid || candidate.maximum != 11691495 || candidate.rate != 100 ||
      candidate.item != 10015134 || candidate.count != 1 ||
      sender_key != "msg_max_level_exp_title" || message_key != "msg_max_level_exp_message")
    return false;
  CItem* item = G_CDataManager() ? G_CDataManager()->find_item(candidate.item) : 0;
  if (!item || !item->vtable_ || !item->is_stackable() || item->GetAttachType() != 5 ||
      item->getUsablePeriod() != 2 || item->getExpirationDate() != 0 ||
      static_cast<CStackableItem*>(item)->getStackableLimit() != 1)
    return false;
  if (!ResolvePostal(sender_key, 30, "EXP capsule", candidate.sender) ||
      !ResolvePostal(message_key, 256, "Your full max-level EXP gage reward.", candidate.message))
    return false;
  candidate.valid = true;
  rule = candidate;
  return true;
}


uint32_t Visible(const Session& session) {
  uint64_t value = session.confirmed + static_cast<uint64_t>(session.buffered);
  if (session.active && session.request.operation == db::kGain)
    value += session.request.delta;
  return static_cast<uint32_t>(std::min<uint64_t>(value, rule.maximum));
}


void ClampBuffer(Session& session) {
  const uint32_t capacity = rule.maximum - std::min(session.confirmed, rule.maximum);
  session.buffered = std::min(session.buffered, capacity);
}


void Refresh(CUser* user) {
  if (GameIdentity(user) && user->get_charac_level() == kMaximumLevel)
    user->SendNotiPacket(static_cast<CUser::eSendTarget>(1), static_cast<ENUM_NOTIPACKET>(37), 0);
}


bool Failure(CUser* user, uint8_t error) {
  if (!user)
    return false;
  PacketGuard packet;
  if (packet.put_header(1, kFeature) != 1 || packet.put_byte(0) != 1 ||
      packet.put_byte(error) != 1 || !packet.finalize(true))
    return false;
  return user->Send(packet) == 1;
}


bool Claimed(CUser* user) {
  if (!user)
    return false;
  PacketGuard packet;
  if (packet.put_header(1, kFeature) != 1 || packet.put_byte(1) != 1 || packet.put_byte(1) != 1 ||
      !packet.finalize(true))
    return false;
  return user->Send(packet) == 1;
}


bool Message(Session& session, db::Operation operation, db::Message& message) {
  if (!session.token || session.serial == UINT64_MAX)
    return false;
  db::Message candidate = {};
  candidate.magic = db::kMagic;
  candidate.version = db::kVersion;
  candidate.operation = operation;
  candidate.user_idx = session.uid;
  candidate.server_group = session.group;
  candidate.unique_id = session.unique;
  candidate.account_id = session.account;
  candidate.character_id = session.character;
  candidate.session_token = session.token;
  candidate.request_token = ++session.serial;
  candidate.revision = session.revision;
  candidate.claim_sequence = session.claim_sequence;
  if (operation == db::kGain && !GainSource(candidate))
    return false;
  message = candidate;
  return true;
}


void Begin(Session& session, const db::Message& message) {
  session.request = message;
  session.active = true;
  session.accepted = db::Queue(session.request);
  session.last_send = Clock::now();
}


bool Reply(const Session& session, const db::Message& reply) {
  const db::Message& sent = session.request;
  return session.active && reply.magic == db::kMagic && reply.version == db::kVersion &&
         reply.user_idx == session.uid && reply.server_group == session.group &&
         reply.unique_id == session.unique && reply.account_id == session.account &&
         reply.character_id == session.character && reply.session_token == session.token &&
         reply.request_token == sent.request_token && reply.operation == sent.operation &&
         reply.delta == sent.delta && !std::memcmp(reply.source_token, sent.source_token, 16);
}


bool PendingEnvelope(const Session& session, const db::Message& message) {
  const auto& envelope = message.envelope;
  return message.pending == 1 && message.claim_sequence != 0 && envelope.feature == kFeature &&
         envelope.campaign == kCampaign && envelope.account == session.account &&
         envelope.logical0 == message.claim_sequence && envelope.logical1 == 0 &&
         envelope.request.server_group == session.group &&
         envelope.request.receiver_charac_no == static_cast<int>(session.character) &&
         envelope.request.item_id == rule.item && envelope.request.add_info == rule.count &&
         event11_remaining_mail::Valid(envelope);
}


bool BuildEnvelope(const Session& session, event11_remaining_mail::Envelope& output) {
  if (session.claim_sequence == UINT64_MAX || !G_CDataManager())
    return false;
  CItem* prototype = G_CDataManager()->find_item(rule.item);
  if (!prototype || !prototype->vtable_ || !prototype->is_stackable() ||
      prototype->GetAttachType() != 5 || prototype->getUsablePeriod() != 2)
    return false;
  Inven_Item item;
  item.item_id_ = rule.item;
  prototype->vtable_->make_item(prototype, item);
  item.set_add_info(rule.count);
  if (item.IsCreatureItemType() || _checkTimeoutItem(item))
    return false;
  InvenItemMailRecord record = {};
  item.ExportMailRecord(record);
  int32_t expiration = 0;
  if (record.avatar_flag || record.creature_flag || record.item_id != rule.item ||
      record.add_info != rule.count || !record.endurance ||
      !DecodeItemPeriodDateTime32(record.endurance, &expiration) ||
      expiration <= GlobalData::s_systemTime_.getCurSec())
    return false;
  event11_remaining_mail::Envelope envelope = {};
  envelope.feature = kFeature;
  envelope.campaign = kCampaign;
  envelope.account = session.account;
  envelope.logical0 = session.claim_sequence + 1;
  envelope.logical1 = 0;
  auto& mail = envelope.request;
  std::memcpy(mail.sender_charac_name, rule.sender.c_str(), rule.sender.size());
  std::memcpy(mail.letter_text, rule.message.c_str(), rule.message.size());
  mail.letter_text_length = static_cast<uint16_t>(rule.message.size());
  mail.receiver_charac_no = session.character;
  mail.server_group = session.group;
  mail.occ_time = 15; // Postal retention; the native item period above is independently two days.
  mail.item_id = record.item_id;
  mail.add_info = record.add_info;
  mail.seal_flag = record.seal_flag;
  mail.upgrade = record.item_attr;
  mail.endurance = record.endurance;
  mail.extend_info = record.extend_info;
  std::memcpy(mail.item_guid, record.item_guid, sizeof(mail.item_guid));
  mail.amplify_option = record.amplify_option;
  mail.amplify_value = record.amplify_value;
  mail.chronicle_value = record.chronicle_value;
  std::memcpy(mail.random_option, record.random_option, sizeof(mail.random_option));
  mail.separate_upgrade = record.separate_upgrade;
  if (!event11_remaining_mail::Seal(envelope))
    return false;
  output = envelope;
  return true;
}


bool StartLoad(Session& session) {
  db::Message message;
  if (!Message(session, db::kLoad, message))
    return false;
  session.refresh = false;
  Begin(session, message);
  return true;
}


bool StartGain(Session& session) {
  if (!session.buffered)
    return false;
  db::Message message;
  if (!Message(session, db::kGain, message))
    return false;
  message.delta = session.buffered;
  session.buffered = 0;
  session.last_flush = Clock::now();
  Begin(session, message);
  return true;
}


bool StartClaim(Session& session) {
  db::Message message;
  if (!Message(session, db::kClaim, message) || !BuildEnvelope(session, message.envelope))
    return false;
  Begin(session, message);
  return true;
}


bool StartReceipt(Session& session) {
  if (session.has_receipt_retry) {
    Begin(session, session.receipt_retry);
    return true;
  }
  db::Message message;
  if (!Message(session, db::kReceipt, message))
    return false;
  message.envelope = session.envelope;
  Begin(session, message);
  return true;
}


void Drive(Session& session, CUser* user, bool immediate = false) {
  if (session.failed || session.group < 0 || session.group >= 18 ||
      schema_unavailable[session.group])
    return;
  const auto now = Clock::now();
  if (session.active) {
    if (now - session.last_send >= std::chrono::seconds(2)) {
      session.accepted = db::Queue(session.request) || session.accepted;
      session.last_send = now;
    }
    return;
  }
  if (session.has_trailing_gain) {
    const db::Message frozen = session.trailing_gain;
    session.has_trailing_gain = false;
    Begin(session, frozen);
    return;
  }
  if (!session.loaded || session.refresh) {
    (void)StartLoad(session);
    return;
  }
  ClampBuffer(session);
  if (session.buffered && (immediate || session.claim_requested ||
                           now - session.last_flush >= std::chrono::seconds(1))) {
    (void)StartGain(session);
    return;
  }
  if (session.claim_requested && !session.mail_pending) {
    if (!user || user->get_state() != 3 || user->get_charac_level() != kMaximumLevel ||
        session.confirmed != rule.maximum || !StartClaim(session)) {
      (void)Failure(user, 19);
      session.claim_requested = false;
    }
    return;
  }
  if (session.mail_pending && now - session.last_mail >= std::chrono::seconds(2)) {
    (void)event11_remaining_mail::Submit(session.envelope);
    session.last_mail = now;
    (void)StartReceipt(session);
  }
}


bool RetainDetached(const Session& session) {
  return session.buffered || session.has_trailing_gain || session.mail_pending ||
         (session.active && session.request.operation != db::kLoad);
}


void Detach(Session& session) {
  if (!RetainDetached(session))
    return;
  Session copy = session;
  copy.owner = 0;
  copy.claim_requested = false;
  // Freeze the last positive delta now, including its source/sequence, and
  // send it only after the one existing in-flight request has returned.
  if (copy.buffered && Message(copy, db::kGain, copy.trailing_gain)) {
    copy.trailing_gain.delta = copy.buffered;
    copy.buffered = 0;
    copy.has_trailing_gain = true;
  }
  detached[copy.token] = copy;
  Drive(detached[copy.token], 0, true);
}


bool ApplyState(Session& session, const db::Message& message) {
  if (message.progress > rule.maximum || message.pending > 1 ||
      (message.pending && !PendingEnvelope(session, message)))
    return false;
  session.confirmed = message.progress;
  session.revision = message.revision;
  session.claim_sequence = message.claim_sequence;
  session.mail_pending = message.pending != 0;
  session.envelope = message.envelope;
  session.loaded = true;
  if (!session.mail_pending) {
    session.envelope = event11_remaining_mail::Envelope();
    session.has_receipt_retry = false;
  }
  ClampBuffer(session);
  return true;
}


void HandleReply(Session& session, CUser* user, const db::Message& message) {
  const db::Message sent = session.request;
  if (message.code == db::kDatabaseError) {
    session.last_send = Clock::now();
    return; // Commit may be uncertain: retry the same exact source and payload.
  }
  if (message.code == db::kSchemaUnavailable) {
    schema_unavailable[session.group] = true;
    session.failed = true;
    if (session.claim_requested)
      (void)Failure(user, 19);
    session.claim_requested = false;
    return;
  }
  session.active = false;
  session.accepted = false;
  if (message.code != db::kOk && message.code != db::kPending) {
    if (session.claim_requested)
      (void)Failure(user, message.code == db::kNotEnough ? 22 : 19);
    session.claim_requested = false;
    session.loaded = false;
    session.refresh = true;
    if (sent.operation == db::kGain) {
      // A source/content conflict must never rotate to a fresh Gain token.
      // Keep the exact unresolved source instead of risking a second credit.
      session.request = sent;
      session.active = true;
      session.failed = true;
    } else if (message.code == db::kUnavailable) {
      session.failed = true;
    }
    return;
  }
  const bool had_mail = session.mail_pending;
  if (sent.operation == db::kReceipt && message.code == db::kPending && !message.pending) {
    // A historical receipt can be unresolved even when the current row has
    // no pending envelope. That is not delivery proof for this exact request.
    if (message.progress > rule.maximum) {
      session.failed = true;
      return;
    }
    session.confirmed = message.progress;
    session.revision = message.revision;
    session.claim_sequence = message.claim_sequence;
    session.mail_pending = true;
    session.envelope = sent.envelope;
    session.receipt_retry = sent;
    session.has_receipt_retry = true;
    session.last_mail = Clock::now();
    ClampBuffer(session);
    Refresh(user);
    return;
  }
  if (!ApplyState(session, message)) {
    session.failed = true;
    if (session.claim_requested)
      (void)Failure(user, 19);
    session.claim_requested = false;
    return;
  }
  if (sent.operation == db::kReceipt && message.pending) {
    session.receipt_retry = sent;
    session.has_receipt_retry = true;
    session.last_mail = Clock::now();
  }
  // Only a Load/Receipt re-reading the permanent delivery barrier can finish
  // an older pending claim. Reserve and the signal128 boolean are not receipts.
  if (had_mail && !message.pending && message.code == db::kOk &&
      (sent.operation == db::kReceipt || sent.operation == db::kLoad)) {
    if (session.claim_requested)
      (void)Claimed(user);
    session.claim_requested = false;
  }
  Refresh(user);
  if (!user)
    MarkRoleForReload(session);
  Drive(session, user);
}


} // namespace


const Rule& Config() {
  return rule;
}


bool Initialize(bool mail_ready) {
  if (initialized)
    return ready;
  initialized = true;
  ready = mail_ready && entropy.Open() && LoadRule() &&
          event11_remaining_mail::SetListener(kFeature, &OnMailResult);
  return ready;
}


void OnCharacterReady(CUser* user) {
  if (!ready || !GameIdentity(user) || user->get_charac_level() != kMaximumLevel ||
      schema_unavailable[user->GetServerGroup()])
    return;
  auto old = sessions.find(user->GetUID());
  if (old != sessions.end()) {
    if (Identity(user, old->second))
      return;
    Detach(old->second);
    sessions.erase(old);
  }
  Session session;
  session.owner = user;
  session.uid = user->GetUID();
  session.unique = static_cast<uint32_t>(user->get_unique_id());
  session.account = user->get_acc_id();
  session.character = user->getCurCharacNo();
  session.group = user->GetServerGroup();
  if (!NewSessionToken(session.token))
    return;
  sessions[session.uid] = session;
  (void)StartLoad(sessions[session.uid]);
}


void OnDisconnect(CUser* user) {
  if (!user)
    return;
  auto entry = sessions.find(user->GetUID());
  if (entry == sessions.end() || entry->second.owner != user ||
      entry->second.unique != static_cast<uint32_t>(user->get_unique_id()))
    return;
  Detach(entry->second);
  sessions.erase(entry);
}


void OnGain(CUser* user, int gained_exp) {
  if (!ready || gained_exp <= 0 || !GameIdentity(user) || user->get_charac_level() != kMaximumLevel)
    return;
  OnCharacterReady(user);
  auto entry = sessions.find(user->GetUID());
  if (entry == sessions.end() || !Identity(user, entry->second) || entry->second.failed)
    return;
  Session& session = entry->second;
  // Message.delta is raw earned EXP. The database alone applies the rule
  // percentage; this authored rule is exactly 100%, including optimistic UI.
  const uint64_t delta = static_cast<uint64_t>(gained_exp);
  const uint32_t space = rule.maximum - Visible(session);
  session.buffered += static_cast<uint32_t>(std::min<uint64_t>(delta, space));
  Drive(session, user);
}


uint32_t Progress(const CUser* user) {
  if (!ready || !GameIdentity(user) || user->get_charac_level() != kMaximumLevel)
    return 0;
  const auto entry = sessions.find(user->GetUID());
  if (entry == sessions.end() || !Identity(user, entry->second) || !entry->second.loaded ||
      entry->second.failed || schema_unavailable[entry->second.group])
    return 0;
  return Visible(entry->second);
}


int OnRequest(CUser* user, PacketBuf& packet) {
  if (!user || packet.getLastError() != 0 || !packet.is_business_read_complete())
    return 0;
  if (!ready || !GameIdentity(user) || user->get_state() != 3 ||
      user->get_charac_level() != kMaximumLevel) {
    (void)Failure(user, 19);
    return 0;
  }
  OnCharacterReady(user);
  auto entry = sessions.find(user->GetUID());
  if (entry == sessions.end() || !Identity(user, entry->second) || !entry->second.loaded ||
      entry->second.failed || entry->second.active || schema_unavailable[entry->second.group]) {
    (void)Failure(user, 19);
    return 0;
  }
  Session& session = entry->second;
  if (Visible(session) != rule.maximum) {
    (void)Failure(user, 22);
    return 0;
  }
  session.claim_requested = true;
  Drive(session, user, true); // Buffered XP is committed before reserving any reward.
  return 0;
}


void OnDatabaseResult(CUser* user, const db::Message& message) {
  auto entry = sessions.find(message.user_idx);
  if (entry != sessions.end() && Reply(entry->second, message)) {
    HandleReply(entry->second, LiveUser(entry->second, user), message);
    return;
  }
  auto orphan = detached.find(message.session_token);
  if (orphan == detached.end() || !Reply(orphan->second, message))
    return;
  HandleReply(orphan->second, 0, message);
  if (!RetainDetached(orphan->second))
    detached.erase(orphan);
}


void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, bool) {
  if (context.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC ||
      context.version != MAILBOX_PERSISTENCE_CONTEXT_VERSION ||
      context.consumer != event11_remaining_mail::kConsumer || context.reward_item_id != rule.item)
    return;
  auto matching = [&](Session& session) {
    if (session.mail_pending && context.server_group == session.group &&
        context.receiver_charac_no == session.character &&
        !std::memcmp(context.delivery_token, session.envelope.token, 16))
      session.last_mail = Clock::now() - std::chrono::seconds(2);
  };
  for (auto& entry : sessions)
    matching(entry.second);
  for (auto& entry : detached)
    matching(entry.second);
}


void Tick() {
  if (!ready)
    return;
  for (auto entry = sessions.begin(); entry != sessions.end();) {
    CUser* user = LiveUser(entry->second);
    if (!user) {
      Detach(entry->second);
      sessions.erase(entry++);
      continue;
    }
    Drive(entry->second, user);
    ++entry;
  }
  for (auto entry = detached.begin(); entry != detached.end();) {
    Drive(entry->second, 0, true);
    if (!RetainDetached(entry->second))
      detached.erase(entry++);
    else
      ++entry;
  }
}


} // namespace max_level_exp_gage
