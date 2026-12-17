#include "event11_remaining_mail.h"
#ifndef EVENT11_REMAINING_MAIL_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "infra/security/policy/checksum.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#endif
#include <cstring>
#include <climits>
#include <locale>
#include <sstream>

namespace event11_remaining_mail {
namespace {
const char *T = "taiwan_login.cn12_event11_remaining_outbox";
Listener listeners[3] = {0, 0, 0};

template <class V> std::string N(V v) {
  std::ostringstream s;
  s.imbue(std::locale::classic());
  s << v;
  return s.str();
}


std::string Hex(const void *v, size_t n) {
  const uint8_t *p = static_cast<const uint8_t *>(v);
  const char *h = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (size_t i = 0; i < n; ++i) {
    out += h[p[i] >> 4];
    out += h[p[i] & 15];
  }
  return out;
}


bool Sql(MySQL *d, const std::string &q) {
  return d && q.size() < 24000 && d->set_query("%s", q.c_str()) &&
         d->exec_redacted();
}


bool Query(MySQL *d, const std::string &q, int cols) {
  return Sql(d, q) && d->is_valid_col(cols - 1) && !d->is_valid_col(cols);
}


bool Digest(const void *v, size_t n, uint8_t *out) {
  CNChecksumSha256 h;
  return n <= INT_MAX &&
         h.MakeChecksumFromMemory(static_cast<const unsigned char *>(v),
                                  static_cast<int>(n), out,
                                  32) == CHECKSUM_RESULT_OK;
}


bool Same(MySQL *d, uint32_t id) {
  unsigned actual = 0;
  return id && Query(d, "SELECT CONNECTION_ID()", 1) && d->get_n_rows() == 1 &&
         d->fetch() && d->get_uint(0, actual) && actual == id;
}


bool Scope(const Envelope &e) {
  const bool feature_scope =
      e.feature == 603
          ? e.campaign == 202609300603ULL && e.request.item_id == 10015134u &&
                e.request.add_info == 1u
          : (e.feature == 363 || e.feature == 380) &&
                e.campaign ==
                    (e.feature == 363 ? 202609270363ULL : 202609270380ULL);
  return feature_scope && e.account && e.request.receiver_charac_no > 0 &&
         e.request.server_group >= 0 && e.request.server_group < 18 &&
         e.request.item_id > 0;
}


int ListenerSlot(uint32_t feature) {
  switch (feature) {
  case 363:
    return 0;
  case 380:
    return 1;
  case 603:
    return 2;
  default:
    return -1;
  }
}


std::string Key(const uint8_t token[16]) {
  return "delivery_token=UNHEX('" + Hex(token, 16) + "')";
}


bool Read(MySQL *d, const uint8_t token[16], Envelope &out, bool &authorized,
          bool &delivered) {
  unsigned a = 0, b = 0;
  Envelope e = {};
  if (!Query(d,
             "SELECT envelope,authorized,delivered FROM " + std::string(T) +
                 " WHERE " + Key(token) + " LIMIT 2",
             3) ||
      d->get_n_rows() != 1 || !d->fetch() ||
      d->get_binary_length(0) != sizeof(e) ||
      !d->get_binary(0, &e, sizeof(e)) || !d->get_uint(1, a) || a > 1 ||
      !d->get_uint(2, b) || b > 1 || (!a && b) || !Valid(e) ||
      std::memcmp(token, e.token, 16))
    return false;
  out = e;
  authorized = a != 0;
  delivered = b != 0;
  return true;
}


bool Owner(MySQL *d, const Envelope &e) {
  unsigned account = 0;
  return Query(
             d,
             "SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no=" +
                 N(e.request.receiver_charac_no) +
                 " AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2",
             1) &&
         d->get_n_rows() == 1 && d->fetch() && d->get_uint(0, account) &&
         account == e.account;
}


bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT &c, const Envelope &e) {
  return c.magic == MAILBOX_PERSISTENCE_CONTEXT_MAGIC &&
         c.version == MAILBOX_PERSISTENCE_CONTEXT_VERSION &&
         c.consumer == kConsumer && c.server_group == e.request.server_group &&
         c.receiver_charac_no ==
             static_cast<uint32_t>(e.request.receiver_charac_no) &&
         c.reward_item_id == static_cast<uint32_t>(e.request.item_id) &&
         !std::memcmp(c.delivery_token, e.token, 16);
}


#ifndef EVENT11_REMAINING_MAIL_TEST
MySQL *State(MySQL *mail, int group) {
  if (!GlobalData::s_db_mgr || group < 0 || group >= 18)
    return 0;
  const ENUM_SERVER_GROUP g = static_cast<ENUM_SERVER_GROUP>(group);
  return mail == GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_3, g)
             ? GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_2, g)
             : 0;
}
#endif
}


bool Seal(Envelope &e) {
  if (!Scope(e))
    return false;
  uint8_t seed[64] = {}, token[32];
  std::memcpy(seed, "CN12EVENTMAILV2", 14);
  std::memcpy(seed + 16, &e.feature, 4);
  std::memcpy(seed + 20, &e.campaign, 8);
  std::memcpy(seed + 28, &e.account, 4);
  std::memcpy(seed + 32, &e.request.server_group, 4);
  std::memcpy(seed + 36, &e.request.receiver_charac_no, 4);
  std::memcpy(seed + 40, &e.logical0, 8);
  std::memcpy(seed + 48, &e.logical1, 8);
  if (!Digest(seed, sizeof(seed), token) ||
      !Digest(&e.request, sizeof(e.request), e.payload_sha))
    return false;
  std::memcpy(e.token, token, 16);
  return true;
}


bool Valid(const Envelope &e) {
  if (!Scope(e))
    return false;
  Envelope copy = e;
  return Seal(copy) && !std::memcmp(copy.token, e.token, 16) &&
         !std::memcmp(copy.payload_sha, e.payload_sha, 32);
}


bool SchemaReady(MySQL *d) {
  char engine[16] = {};
  return Query(
             d,
             "SELECT ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='cn12_event11_remaining_outbox'",
             1) &&
         d->get_n_rows() == 1 && d->fetch() &&
         d->get_str(0, engine, sizeof(engine)) &&
         !std::strcmp(engine, "InnoDB");
}


bool Reserve(MySQL *d, const Envelope &e, uint32_t connection,
             bool authorized) {
  if (!Valid(e) || !Same(d, connection) || !Owner(d, e) || !Same(d, connection))
    return false;
  const std::string q =
      "INSERT IGNORE INTO " + std::string(T) +
      "(delivery_token,feature,campaign_id,account_id,server_group,receiver_charac_no,logical0,logical1,envelope,payload_sha,authorized) SELECT UNHEX('" +
      Hex(e.token, 16) + "')," + N(e.feature) + "," + N(e.campaign) + "," +
      N(e.account) + "," + N(e.request.server_group) + "," +
      N(e.request.receiver_charac_no) + "," + N(e.logical0) + "," +
      N(e.logical1) + ",UNHEX('" + Hex(&e, sizeof(e)) + "'),UNHEX('" +
      Hex(e.payload_sha, 32) + "')," + N(authorized ? 1 : 0) +
      " FROM DUAL WHERE CONNECTION_ID()=" + N(connection);
  if (!Sql(d, q) || !Same(d, connection))
    return false;
  Envelope stored;
  bool a = false, b = false;
  return Read(d, e.token, stored, a, b) && a == authorized &&
         !std::memcmp(&stored, &e, sizeof(e)) && Same(d, connection);
}


bool ReleaseAfterInventory(MySQL *d, const Envelope &e, uint32_t connection) {
  if (!Valid(e) || !Same(d, connection))
    return false;
  Envelope stored;
  bool authorized = false, delivered = false;
  if (!Read(d, e.token, stored, authorized, delivered) ||
      std::memcmp(&stored, &e, sizeof(e)) || !Same(d, connection))
    return false;
  if (authorized)
    return true;
  if (!Sql(d, "UPDATE " + std::string(T) + " SET authorized=1 WHERE " +
                  Key(e.token) +
                  " AND authorized=0 AND delivered=0 AND CONNECTION_ID()=" +
                  N(connection)) ||
      d->getAffectedRowCount() != 1 || !Same(d, connection))
    return false;
  return Read(d, e.token, stored, authorized, delivered) && authorized &&
         !std::memcmp(&stored, &e, sizeof(e)) && Same(d, connection);
}


bool Pending(MySQL *d, uint32_t feature, uint64_t campaign, uint32_t account,
             int group, std::vector<Envelope> &out) {
  if (!account || group < 0 || group >= 18 || ListenerSlot(feature) < 0 ||
      (feature == 603 && campaign != 202609300603ULL) ||
      !Query(d,
             "SELECT o.envelope FROM " + std::string(T) +
                 " o WHERE o.feature=" + N(feature) + " AND o.campaign_id=" +
                 N(campaign) + " AND o.account_id=" + N(account) +
                 " AND o.server_group=" + N(group) +
                 " AND o.authorized=1 AND o.delivered=0 AND EXISTS(SELECT 1 "
                 "FROM charac_info ci WHERE ci.charac_no=o.receiver_charac_no "
                 "AND ci.m_id=o.account_id AND ci.delete_flag=0 AND "
                 "ci.cn12_creation_ready=1) ORDER BY "
                 "o.created_at,o.delivery_token LIMIT 2",
             1))
    return false;
  const int count = d->get_n_rows();
  if (count < 0 || count > 2)
    return false;
  std::vector<Envelope> v;
  for (int i = 0; i < count; ++i) {
    Envelope e;
    if (!d->fetch() || d->get_binary_length(0) != sizeof(e) ||
        !d->get_binary(0, &e, sizeof(e)) || !Valid(e) || e.feature != feature ||
        e.campaign != campaign || e.account != account ||
        e.request.server_group != group)
      return false;
    v.push_back(e);
  }
  out.swap(v);
  return true;
}


bool Delivered(MySQL *d, const Envelope &e, bool &delivered) {
  Envelope stored;
  bool authorized = false;
  delivered = false;
  return Valid(e) && Read(d, e.token, stored, authorized, delivered) &&
         authorized && !std::memcmp(&stored, &e, sizeof(e));
}


Authorization AuthorizeCore(MySQL *d, const SIG_MAILBOX_PERSISTENCE_CONTEXT &c,
                            const SIG_MAILBOX_SEND_NEW_MAIL::Request &request) {
  Envelope e;
  bool authorized = false, delivered = false;
  if (!d || !SchemaReady(d) ||
      !Read(d, c.delivery_token, e, authorized, delivered) || !authorized ||
      !Context(c, e) || std::memcmp(&request, &e.request, sizeof(request)) ||
      !Owner(d, e))
    return Denied;
  return delivered ? AlreadyDelivered : Ready;
}


bool MarkCore(MySQL *d, const SIG_MAILBOX_PERSISTENCE_CONTEXT &c,
              const SIG_MAILBOX_SEND_NEW_MAIL::Request &request) {
  const Authorization a = AuthorizeCore(d, c, request);
  if (a == Denied)
    return false;
  if (a == AlreadyDelivered)
    return true;
  if (!Sql(d, "UPDATE " + std::string(T) + " SET delivered=1 WHERE " +
                  Key(c.delivery_token) + " AND authorized=1 AND delivered=0"))
    return false;
  return AuthorizeCore(d, c, request) == AlreadyDelivered;
}


#ifndef EVENT11_REMAINING_MAIL_TEST
bool Submit(const Envelope &e) {
  if (!Valid(e))
    return false;
  StreamPool *p = GlobalData::stream_pool();
  MsgQueueMgr *q = GlobalData::msgq_mgr();
  if (!p || !q)
    return false;
  Stream *s = p->Acquire(__FILE__, __LINE__);
  if (!s)
    return false;
  CStreamGuard g(s, true);
  *g << 128;
  *g << -1;
  SIG_MAILBOX_SEND_NEW_MAIL_TRACKED *out =
      reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED *>(
          g.GetInBufferUntyped(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED)));
  if (!out)
    return false;
  std::memset(out, 0, sizeof(*out));
  out->mail.request = e.request;
  auto &c = out->context;
  c.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
  c.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
  c.consumer = kConsumer;
  c.receiver_charac_no = e.request.receiver_charac_no;
  c.reward_item_id = e.request.item_id;
  c.server_group = e.request.server_group;
  std::memcpy(c.delivery_token, e.token, 16);
  return q->put(MsgQueueMgr::DB_Q, g) == 1;
}


Authorization AuthorizeMail(MySQL *mail,
                            const SIG_MAILBOX_PERSISTENCE_CONTEXT &c,
                            const SIG_MAILBOX_SEND_NEW_MAIL::Request &request) {
  return AuthorizeCore(State(mail, c.server_group), c, request);
}


bool MarkMailPersisted(MySQL *mail, const SIG_MAILBOX_PERSISTENCE_CONTEXT &c,
                       const SIG_MAILBOX_SEND_NEW_MAIL::Request &request) {
  return MarkCore(State(mail, c.server_group), c, request);
}


#endif


bool SetListener(uint32_t feature, Listener cb) {
  const int slot = ListenerSlot(feature);
  if (!cb || slot < 0 ||
      (feature == 603 && listeners[slot] && listeners[slot] != cb))
    return false;
  listeners[slot] = cb;
  return true;
}


void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT &c,
                         bool persisted) {
  if (c.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC ||
      c.version != MAILBOX_PERSISTENCE_CONTEXT_VERSION ||
      c.consumer != kConsumer || !MailboxPersistenceCorrelationValid(c) ||
      !c.receiver_charac_no || c.receiver_charac_no > INT_MAX ||
      !c.reward_item_id || c.server_group < 0 || c.server_group >= 18)
    return;
  for (unsigned i = 0; i < 3; ++i)
    if (listeners[i])
      listeners[i](c, persisted);
}
}
