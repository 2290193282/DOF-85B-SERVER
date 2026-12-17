#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"


#include <atomic>
#include <chrono>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace gm_legacy_save_ack {
namespace {

struct Actor {
  gm_reward_owner::Identity identity;
  const CUserCharacInfo* base;
  const void* quest;
  uint64_t generation[kKindCount];
  bool blocked;

  Actor() : base(0), quest(0), blocked(false) {
    for (unsigned index = 0; index < kKindCount; ++index)
      generation[index] = 1;
  }
};

struct Record {
  CUser* owner;
  Stream* stream;
  Ticket ticket;
  int signal;
  uint32_t size;
  bool taken;
  bool completed;
  uint64_t retry;

  Record() : owner(0), stream(0), signal(0), size(0), taken(false), completed(false), retry(0) {
  }
};

std::mutex mutex;
LiveGate* gate = 0;
bool enabled = false;
std::thread::id owner_thread;
std::atomic<uint64_t> sequence(1);
std::map<CUser*, Actor> actors;
std::map<const CUserCharacInfo*, CUser*> bases;
std::map<const void*, CUser*> quests;
std::map<const void*, std::pair<CUser*, uint32_t>> expanded;
std::map<Stream*, uint64_t> streams;
std::map<uint64_t, Record> records;

bool OwnerThread() {
  return owner_thread != std::thread::id() && owner_thread == std::this_thread::get_id();
}

uint64_t Now() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count());
}

bool Nonzero(const uint8_t* bytes, unsigned size) {
  for (unsigned index = 0; index < size; ++index)
    if (bytes[index])
      return true;
  return false;
}

uint32_t SignalKinds(int signal) {
  switch (signal) {
  case 34:
    return kCharInfo | kCharStat | kCharEtc | kCharManage | kCubePremium;
  case 35:
    return kInventory | kCargo;
  case 36:
    return kSkills;
  case 41:
    return kCharacterQuest;
  case 633:
    return kQuestShop;
  case 645:
    return kTitleBook;
  case 646:
    return kAchievement;
  default:
    return 0;
  }
}

bool PayloadHash(const void* bytes, uint32_t size, gm_reward_owner::Digest& hash) {
  if (!bytes || !size || size > 65536u)
    return false;
  const uint8_t* first = static_cast<const uint8_t*>(bytes);
  return gm_reward_owner::Hash(gm_reward_owner::Bytes(first, first + size), hash);
}

bool Send(const Message& message) {
  return QueueAck(message);
}

bool Pending(CUser* user, uint32_t mask = kAllKinds) {
  for (std::map<uint64_t, Record>::const_iterator item = records.begin(); item != records.end();
       ++item)
    if (item->second.owner == user && (item->second.ticket.ack.kind_mask & mask))
      return true;
  return false;
}

void EraseRecord(std::map<uint64_t, Record>::iterator item) {
  const std::map<Stream*, uint64_t>::iterator stream = streams.find(item->second.stream);
  if (stream != streams.end() && stream->second == item->first)
    streams.erase(stream);
  records.erase(item);
}


} // namespace

Ticket::Ticket() : trade_billion_delta(0) {
  std::memset(&ack, 0, sizeof(ack));
  std::memset(generations, 0, sizeof(generations));
}

LiveGate::~LiveGate() {
}

bool Configure(LiveGate* input, bool producers, bool database, bool inter, bool generations) {
  if (enabled || !input || !producers || !database || !inter || !generations)
    return false;
  gate = input;
  enabled = true;
  return true;
}

bool Enabled() {
  return enabled;
}

bool BindOwnerThread() {
  if (!Enabled())
    return false;
  if (owner_thread == std::thread::id())
    owner_thread = std::this_thread::get_id();
  return OwnerThread();
}

bool RegisterLiveOwner(CUser* user,
                       const gm_reward_owner::Identity& identity,
                       const CUserCharacInfo* base,
                       const void* quest) {
  if (!Enabled())
    return true;
  gm_reward_owner::Identity current;
  if (!OwnerThread() || !user || !base || !quest || !gm_reward_owner::ValidIdentity(identity) ||
      !gate->Current(user, current) || !gm_reward_owner::SameSession(current, identity))
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  if (actors.count(user) || bases.count(base) || quests.count(quest))
    return false;
  Actor actor;
  actor.identity = identity;
  actor.base = base;
  actor.quest = quest;
  actors[user] = actor;
  bases[base] = user;
  quests[quest] = user;
  return true;
}

void ResetLiveSidecar(CUser* user) {
  if (!Enabled() || !OwnerThread())
    return;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::iterator actor = actors.find(user);
  if (actor == actors.end())
    return;
  bases.erase(actor->second.base);
  quests.erase(actor->second.quest);
  actors.erase(actor);
  for (std::map<const void*, std::pair<CUser*, uint32_t>>::iterator item = expanded.begin();
       item != expanded.end();)
    if (item->second.first == user)
      expanded.erase(item++);
    else
      ++item;
  for (std::map<uint64_t, Record>::iterator item = records.begin(); item != records.end();)
    if (item->second.owner == user) {
      const std::map<uint64_t, Record>::iterator old = item++;
      EraseRecord(old);
    } else
      ++item;
}

void MarkDirty(const CUserCharacInfo* base, uint32_t mask) {
  if (!Enabled() || !OwnerThread() || !base || !mask || (mask & ~kAllKinds))
    return;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<const CUserCharacInfo*, CUser*>::const_iterator found = bases.find(base);
  if (found == bases.end())
    return; // standalone base and pure shadow remain untouched
  Actor& actor = actors[found->second];
  for (unsigned index = 0; index < kKindCount; ++index)
    if (mask & (1u << index)) {
      if (actor.generation[index] == std::numeric_limits<uint64_t>::max())
        actor.blocked = true;
      else
        ++actor.generation[index];
    }
}

void MarkQuestDirty(const void* quest) {
  if (!Enabled() || !OwnerThread() || !quest)
    return;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<const void*, CUser*>::const_iterator found = quests.find(quest);
  if (found == quests.end())
    return;
  Actor& actor = actors[found->second];
  if (actor.generation[8] == std::numeric_limits<uint64_t>::max())
    actor.blocked = true;
  else
    ++actor.generation[8];
}

bool RegisterExpandedOwner(CUser* user,
                           const gm_reward_owner::Identity& identity,
                           const void* object,
                           uint32_t mask) {
  if (!Enabled())
    return true;
  gm_reward_owner::Identity current;
  if (!OwnerThread() || !object ||
      (mask != kQuestShop && mask != kTitleBook && mask != kAchievement) ||
      !gate->Current(user, current) || !gm_reward_owner::SameSession(current, identity))
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::const_iterator actor = actors.find(user);
  if (actor == actors.end() || !gm_reward_owner::SameSession(actor->second.identity, identity) ||
      expanded.count(object))
    return false;
  expanded[object] = std::make_pair(user, mask);
  return true;
}

uint32_t ExpandedKind(const void* object) {
  if (!Enabled() || !OwnerThread() || !object)
    return 0;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<const void*, std::pair<CUser*, uint32_t>>::const_iterator item =
      expanded.find(object);
  return item == expanded.end() ? 0u : item->second.second;
}

void MarkExpandedDirty(const void* object) {
  if (!Enabled() || !OwnerThread() || !object)
    return;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<const void*, std::pair<CUser*, uint32_t>>::const_iterator found =
      expanded.find(object);
  if (found == expanded.end())
    return;
  const std::map<CUser*, Actor>::iterator actor = actors.find(found->second.first);
  if (actor == actors.end())
    return;
  for (unsigned index = 0; index < kKindCount; ++index)
    if (found->second.second & (1u << index)) {
      if (actor->second.generation[index] == std::numeric_limits<uint64_t>::max())
        actor->second.blocked = true;
      else
        ++actor->second.generation[index];
    }
}

bool Prepare(CUser* user,
             Stream* stream,
             int signal,
             uint32_t mask,
             const void* payload,
             uint32_t size,
             int32_t trade_delta) {
  if (!Enabled())
    return true;
  gm_reward_owner::Identity identity;
  gm_reward_owner::Digest hash;
  if (!OwnerThread() || !stream || !mask || (mask & ~SignalKinds(signal)) || trade_delta < 0 ||
      !gate->Current(user, identity) || !PayloadHash(payload, size, hash))
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::iterator actor = actors.find(user);
  if (actor == actors.end() || actor->second.blocked || Pending(user, mask) ||
      streams.count(stream) || !gm_reward_owner::SameSession(identity, actor->second.identity) ||
      records.size() >= 4096u)
    return false;
  const uint64_t nonce = sequence.load();
  if (!nonce || nonce == std::numeric_limits<uint64_t>::max())
    return false;
  sequence.store(nonce + 1u);
  Record record;
  record.owner = user;
  record.stream = stream;
  record.signal = signal;
  record.size = size;
  record.ticket.ack.magic = kMagic;
  record.ticket.ack.version = kVersion;
  record.ticket.ack.identity = gm_reward_db::EncodeIdentity(identity);
  record.ticket.ack.nonce = nonce;
  record.ticket.ack.kind_mask = mask;
  record.ticket.trade_billion_delta = trade_delta;
  std::memcpy(record.ticket.ack.payload_hash, hash.bytes, 32);
  std::memcpy(
      record.ticket.generations, actor->second.generation, sizeof(record.ticket.generations));
  records[nonce] = record;
  streams[stream] = nonce;
  return true;
}

void QueueFailed(Stream* stream) {
  if (!Enabled() || !OwnerThread())
    return;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<Stream*, uint64_t>::iterator found = streams.find(stream);
  if (found == streams.end())
    return;
  const std::map<uint64_t, Record>::iterator record = records.find(found->second);
  if (record != records.end() && !record->second.taken)
    EraseRecord(record);
}

bool TakeDatabaseTicket(
    Stream* stream, int signal, int user, const void* payload, uint32_t size, Ticket& output) {
  output = Ticket();
  if (!Enabled())
    return true;
  gm_reward_owner::Digest hash;
  if (!PayloadHash(payload, size, hash))
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<Stream*, uint64_t>::iterator found = streams.find(stream);
  if (found == streams.end())
    return false;
  const std::map<uint64_t, Record>::iterator item = records.find(found->second);
  if (item == records.end())
    return false;
  Record& record = item->second;
  if (record.taken || record.completed || record.signal != signal || record.size != size ||
      record.ticket.ack.identity.routing_user != user ||
      std::memcmp(hash.bytes, record.ticket.ack.payload_hash, 32))
    return false;
  record.taken = true;
  output = record.ticket;
  streams.erase(found);
  return true;
}

bool CompleteDatabaseTicket(const Ticket& ticket, Outcome outcome) {
  if (!Enabled())
    return true;
  if (outcome < kSucceeded || outcome > kUncertain || !ticket.ack.nonce)
    return false;
  Message message;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const std::map<uint64_t, Record>::iterator item = records.find(ticket.ack.nonce);
    if (item == records.end() || !item->second.taken || item->second.completed ||
        std::memcmp(&item->second.ticket.ack, &ticket.ack, sizeof(ticket.ack)) ||
        std::memcmp(
            item->second.ticket.generations, ticket.generations, sizeof(ticket.generations)) ||
        item->second.ticket.trade_billion_delta != ticket.trade_billion_delta)
      return false;
    item->second.completed = true;
    item->second.ticket.ack.outcome = outcome;
    item->second.retry = Now() + 1000u;
    message = item->second.ticket.ack;
  }
  (void)Send(message); // retained in shared sidecar until exact main receiver consumes
  return true;
}

DatabaseReceipt::DatabaseReceipt(
    Stream* stream, int signal, int user, const void* payload, uint32_t size)
    : allowed_(TakeDatabaseTicket(stream, signal, user, payload, size, ticket_)), started_(false),
      finished_(false) {
}

DatabaseReceipt::~DatabaseReceipt() {
  if (Enabled() && allowed_ && !finished_)
    (void)CompleteDatabaseTicket(ticket_, started_ ? kUncertain : kNotWritten);
}

bool DatabaseReceipt::Allowed() const {
  return allowed_;
}

void DatabaseReceipt::BeforeWrite() {
  started_ = true;
}

bool DatabaseReceipt::Finish(bool successful) {
  if (!allowed_ || finished_)
    return false;
  finished_ = true;
  if (!Enabled())
    return successful;
  const bool recorded = CompleteDatabaseTicket(ticket_,
                                               successful ? kSucceeded
                                               : started_ ? kUncertain
                                                          : kNotWritten);
  return successful && recorded;
}

bool OnReply(CUser* user, const Message& message) {
  if (!Enabled() || !OwnerThread() || !user || message.magic != kMagic ||
      message.version != kVersion || message.reserved || !message.nonce || !message.kind_mask ||
      (message.kind_mask & ~kAllKinds) || message.outcome < kSucceeded ||
      message.outcome > kUncertain || !Nonzero(message.payload_hash, 32))
    return false;
  gm_reward_owner::Identity current;
  if (!gate->Current(user, current) ||
      !gm_reward_owner::SameSession(current, gm_reward_db::DecodeIdentity(message.identity)))
    return false;
  uint32_t matching = 0;
  Ticket ticket;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const std::map<CUser*, Actor>::iterator actor = actors.find(user);
    const std::map<uint64_t, Record>::iterator item = records.find(message.nonce);
    if (actor == actors.end() || item == records.end() || item->second.owner != user ||
        !item->second.completed ||
        std::memcmp(&item->second.ticket.ack, &message, sizeof(message)) ||
        !gm_reward_owner::SameSession(actor->second.identity, current))
      return false;
    ticket = item->second.ticket;
    for (unsigned index = 0; index < kKindCount; ++index)
      if ((message.kind_mask & (1u << index)) &&
          actor->second.generation[index] == ticket.generations[index])
        matching |= 1u << index;
    if (message.outcome != kSucceeded)
      actor->second.blocked = true;
    EraseRecord(item);
  }
  if (message.outcome == kSucceeded)
    gate->Confirmed(user, matching, ticket);
  else
    gate->Deferred(user, message.kind_mask, message.outcome == kUncertain);
  return true;
}

bool CanSaveSnapshot(CUser* user) {
  if (!Enabled())
    return true;
  if (!OwnerThread())
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::const_iterator actor = actors.find(user);
  return actor != actors.end() && !actor->second.blocked && !Pending(user);
}

bool CanMutate(CUser* user) {
  if (!Enabled())
    return true;
  if (!OwnerThread())
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::const_iterator actor = actors.find(user);
  return actor != actors.end() && !actor->second.blocked;
}

bool ResumeAfterReload(CUser* user, const gm_reward_owner::Identity& identity) {
  if (!Enabled())
    return true;
  gm_reward_owner::Identity current;
  if (!OwnerThread() || !gate->Current(user, current) ||
      !gm_reward_owner::SameSession(current, identity))
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::iterator actor = actors.find(user);
  if (actor == actors.end() || Pending(user) ||
      !gm_reward_owner::SameSession(actor->second.identity, identity))
    return false;
  for (unsigned index = 0; index < kKindCount; ++index)
    if (actor->second.generation[index] == std::numeric_limits<uint64_t>::max())
      return false;
  for (unsigned index = 0; index < kKindCount; ++index)
    ++actor->second.generation[index];
  actor->second.blocked = false;
  return true;
}


bool BlocksGmIngress(CUser* user) {
  if (!Enabled()) return false;
  if (!OwnerThread()) return true;
  std::lock_guard<std::mutex> lock(mutex);
  const std::map<CUser*, Actor>::const_iterator actor = actors.find(user);
  return Pending(user) || (actor != actors.end() && actor->second.blocked);
}

void Tick() {
  if (!Enabled() || !OwnerThread())
    return;
  std::vector<Message> retry;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const uint64_t now = Now();
    for (std::map<uint64_t, Record>::iterator item = records.begin();
         item != records.end() && retry.size() < 32u;
         ++item)
      if (item->second.completed && item->second.retry <= now) {
        retry.push_back(item->second.ticket.ack);
        item->second.retry = now + 1000u;
      }
  }
  for (size_t index = 0; index < retry.size(); ++index)
    (void)Send(retry[index]);
}

int Inter::dispatch_sig(CUser* user, char* bytes, int size) {
  if (!bytes || size != sizeof(Message))
    return 0;
  Message message;
  std::memcpy(&message, bytes, sizeof(message));
  (void)OnReply(user, message);
  return 0;
}


} // namespace gm_legacy_save_ack
