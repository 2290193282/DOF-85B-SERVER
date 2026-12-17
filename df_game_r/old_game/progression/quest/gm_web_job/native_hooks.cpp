#include "old_game/progression/quest/gm_web_job/native_hooks.h"
#include "old_game/progression/quest/gm_web_job/native_state_projection.h"
#include "old_game/progression/quest/gm_web_job/native_session_authority.h"
#include "old_game/progression/quest/gm_web_job/native_audit.h"
#include "old_game/progression/quest/gm_web_job/native_account_step.h"
#include "old_game/progression/quest/gm_web_job/native_completion_step.h"
#include "old_game/progression/quest/gm_reward_owner/native_projector.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/gm_reward_owner/gm_exp_gage_consumer.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/activity/schedule/cn12_event11/db_max_level_exp_gage.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_reward_selection_policy.h"
#include "old_data/PVF/n_quest/datamanager/skill_quest_runtime.h"
#include "old_game/progression/quest/quest_delivery_runtime.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "common/manager/global_data.h"
#include "common/types/compressed_blob.h"
#include "old_game/world/region/game_world.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <limits>
#include <sstream>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;


bool Nonzero(const Digest& value) {
  for (size_t i = 0; i < 32u; ++i)
    if (value.bytes[i])
      return true;
  return false;
}


Digest DigestOf(const uint8_t* data) {
  Digest value;
  std::memcpy(value.bytes, data, 32u);
  return value;
}


std::string Hex(const void* data, size_t count) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  const char digits[] = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < count; ++i) {
    out += digits[bytes[i] >> 4];
    out += digits[bytes[i] & 15];
  }
  return out;
}


std::string NodeKey(uint16_t node, const std::string& period) {
  return std::to_string(node) + ":" + period;
}


bool SameRead(const gm_web_job_db::Message& a, const gm_web_job_db::Message& b) {
  return a.magic == b.magic && a.version == b.version && a.operation == b.operation &&
         a.domain == b.domain && a.nonce == b.nonce &&
         !std::memcmp(&a.identity, &b.identity, sizeof(a.identity)) &&
         !std::memcmp(a.job_key, b.job_key, 32u) &&
         !std::memcmp(a.entitlement_key, b.entitlement_key, 32u) && a.chunk_size == b.chunk_size &&
         !std::memcmp(a.chunk, b.chunk, a.chunk_size);
}


bool SnapshotOperation(unsigned operation) {
  return operation == gm_web_job_db::kReadDomain || operation == gm_web_job_db::kReadOwnerState ||
         operation == gm_web_job_db::kReadEntitlementState;
}


bool ClearBytes(const std::vector<Cell>& cells, Bytes& raw) {
  if (cells.size() != 43u || cells[0].kind != kBinary || cells[0].binary.size() < 4u ||
      cells[0].binary.size() > 65535u)
    return false;
  raw.resize(30000u);
  unsigned count = raw.size();
  if (uncompress_zip(reinterpret_cast<char*>(&raw[0]),
                     count,
                     reinterpret_cast<const char*>(&cells[0].binary[0]),
                     cells[0].binary.size()) != 1 ||
      count != raw.size())
    return false;
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] > 1u)
      return false;
  return true;
}


bool Cleared(const Bytes& raw, int node) {
  return node > 0 && node < 30000 && raw[node] == 1u;
}


bool Ahead(const Quest& quest, const Bytes& clear) {
  if (quest.conditions.empty())
    return true;
  for (size_t i = 0; i < quest.conditions.size(); ++i) {
    bool all = true;
    for (size_t j = 0; j < quest.conditions[i].size(); ++j)
      if (!Cleared(clear, quest.conditions[i][j]))
        all = false;
    if (all)
      return true;
  }
  return false;
}


bool Anti(const Quest& quest, const Bytes& clear) {
  for (size_t i = 0; i < quest.condition_values.size(); ++i)
    if (quest.condition_values[i] <= 0 || quest.condition_values[i] >= 30000 ||
        Cleared(clear, quest.condition_values[i]))
      return false;
  return true;
}


const Choice* FindChoice(const Request& request, uint16_t node, uint8_t kind, uint16_t group = 0) {
  const Choice* found = 0;
  for (size_t i = 0; i < request.choices.size(); ++i)
    if (request.choices[i].node_id == node && request.choices[i].kind == kind &&
        request.choices[i].group == group) {
      if (found)
        return 0;
      found = &request.choices[i];
    }
  return found;
}


Result AddPrerequisites(uint16_t node,
                        const Request& request,
                        const Bytes& clear,
                        std::set<uint16_t>& nodes,
                        std::set<uint16_t>& active) {
  if (Cleared(clear, node))
    return kReady;
  Quest* quest = G_CDataManager()->find_quest(node);
  if (!quest || !active.insert(node).second)
    return kInvalid;
  nodes.insert(node);
  if (!quest->conditions.empty() && !Ahead(*quest, clear)) {
    size_t branch = 0;
    const Choice* selected = FindChoice(request, node, kPrerequisiteBranch);
    if (selected) {
      if (selected->selection < 0 ||
          static_cast<size_t>(selected->selection) >= quest->conditions.size())
        return kInvalid;
      branch = selected->selection;
    } else if (quest->conditions.size() != 1u)
      return kInvalid; // OR is not the union of all alternatives.
    for (size_t i = 0; i < quest->conditions[branch].size(); ++i) {
      const int prerequisite = quest->conditions[branch][i];
      if (prerequisite <= 0 || prerequisite >= 30000)
        return kInvalid;
      const Result added = AddPrerequisites(prerequisite, request, clear, nodes, active);
      if (added != kReady)
        return added;
    }
  }
  active.erase(node);
  return kReady;
}


Result Candidates(const Request& request, const Bytes& clear, std::vector<uint16_t>& out) {
  if (!G_CDataManager() || !G_CDataManager()->get_arad_jumping_quest_list())
    return kUnsupported;
  const __gnu_cxx::hash_map<int, Quest*>* table =
      G_CDataManager()->get_arad_jumping_quest_list()->getQuestList();
  if (!table || table->size() > 29999u)
    return kInvalid;
  std::set<uint16_t> nodes;
  if (request.mode == kAllApplicable) {
    for (__gnu_cxx::hash_map<int, Quest*>::const_iterator it = table->begin(); it != table->end();
         ++it)
      if (it->first > 0 && it->first < 30000 && it->second)
        nodes.insert(it->first);
  } else
    nodes.insert(request.selected.begin(), request.selected.end());
  if (request.closure == kSuccessors || request.closure == kBoth) {
    bool changed = true;
    while (changed) {
      changed = false;
      for (__gnu_cxx::hash_map<int, Quest*>::const_iterator it = table->begin(); it != table->end();
           ++it) {
        const Quest* quest = it->second;
        if (!quest || it->first <= 0 || it->first >= 30000 || nodes.count(it->first))
          continue;
        bool linked = false;
        for (size_t i = 0; i < quest->conditions.size(); ++i)
          for (size_t j = 0; j < quest->conditions[i].size(); ++j)
            if (nodes.count(quest->conditions[i][j]))
              linked = true;
        if (linked) {
          nodes.insert(it->first);
          changed = true;
        }
      }
    }
  }
  if (request.closure == kPrerequisites || request.closure == kBoth) {
    const std::set<uint16_t> targets(nodes);
    std::set<uint16_t> active;
    for (std::set<uint16_t>::const_iterator it = targets.begin(); it != targets.end(); ++it) {
      const Result result = AddPrerequisites(*it, request, clear, nodes, active);
      if (result != kReady)
        return result;
    }
  }
  out.assign(nodes.begin(), nodes.end());
  return kReady;
}


bool OrdinaryMetadata(const Quest& quest) {
  // Explicit special-domain split, not silent normal completion of them.
  return !quest.account_quest && quest.quest_grade != 7 && quest.reward_type == 0 &&
         quest.additional_accept_conditions.empty() &&
         quest.account_collision_quest_indices.empty() && quest.exception_quest_types.empty() &&
         quest.mail_enclose.empty();
}


Result VisibleChoice(
    CUser* user, const Quest& quest, const Request& request, bool& explicit_choice, int& visible) {
  explicit_choice = false;
  visible = -1;
  const Choice* choice = FindChoice(request, quest.quest_index, kRewardSelection);
  size_t allowed = 0;
  for (size_t i = 0; i < quest.light_reward_items.size(); ++i) {
    const RewardItemInfo& item = quest.light_reward_items[i];
    if (!quest_reward_selection::MatchesCharacter(
            item.item_type, item.period, user->get_charac_job(), user->getCurCharFirstGrowType()))
      continue;
    if (choice && choice->selection == static_cast<int>(i))
      visible = allowed;
    ++allowed;
  }
  if (!allowed)
    return choice && choice->selection != -1 ? kInvalid : kReady;
  if (!choice)
    return kInvalid;
  explicit_choice = true;
  if (choice->selection == -1)
    return kReady; // Native type0 Convert/CanDeliver allow an explicit none.
  return visible >= 0 ? kReady : kInvalid;
}


bool AppendMail(const Identity& owner,
                uint32_t ordinal,
                const SIG_MAILBOX_SEND_NEW_MAIL::Request& request,
                Intent& intent) {
  if (!gm_native_mail::Canonical(request) || intent.mails.size() >= 512u)
    return false;
  MailIntent mail;
  mail.business_ordinal = ordinal;
  mail.request.resize(sizeof(request));
  std::memcpy(&mail.request[0], &request, sizeof(request));
  intent.mails.push_back(mail);
  return request.receiver_charac_no == static_cast<int32_t>(owner.character_no) &&
         request.server_group == owner.server_group;
}


SIG_MAILBOX_SEND_NEW_MAIL::Request EmptyMail(const Identity& owner) {
  SIG_MAILBOX_SEND_NEW_MAIL::Request request = {};
  std::strcpy(request.sender_charac_name, "GM");
  request.receiver_charac_no = owner.character_no;
  request.server_group = owner.server_group;
  request.occ_time = 15;
  return request;
}


Result StackMails(NativeRuntime& runtime,
                  CUser* user,
                  const Identity& owner,
                  const std::vector<ItemEntitlement>& items,
                  Intent& intent,
                  uint32_t& ordinal) {
  CSystemTime* clock = GlobalData::system_time();
  if (!clock || clock->getCurSec() <= 0)
    return kUnsupported;
  for (size_t i = 0; i < items.size(); ++i) {
    CItem* prototype = G_CDataManager()->find_item(items[i].item_id);
    if (!prototype || prototype->isCerashopPackageItem() || !prototype->vtable_ ||
        prototype->vtable_->is_avatar_item(prototype) ||
        prototype->vtable_->is_creature_item(prototype))
      return kUnsupported;
    if (!prototype->is_stackable()) {
      std::vector<Bytes> requests;
      const Result quoted = runtime.QuoteEquipmentMail(
          user, owner, intent, i, items[i].item_id, items[i].count, requests);
      if (quoted != kReady)
        return quoted;
      for (size_t mail_index = 0; mail_index < requests.size(); ++mail_index) {
        if (requests[mail_index].size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request))
          return kInvalid;
        SIG_MAILBOX_SEND_NEW_MAIL::Request request;
        std::memcpy(&request, &requests[mail_index][0], sizeof(request));
        if (!AppendMail(owner, ordinal++, request, intent))
          return kUnsupported;
      }
      continue;
    }
    const CStackableItem* stack = static_cast<const CStackableItem*>(prototype);
    const int limit = stack->getStackableLimit();
    if (limit <= 0 || !items[i].count)
      return kInvalid;
    uint64_t remaining = items[i].count;
    const int64_t expiry = prototype->getUsablePeriod()
                               ? static_cast<int64_t>(clock->getCurSec()) +
                                     int64_t(86400) * prototype->getUsablePeriod()
                               : prototype->getExpirationDate();
    if (expiry < 0 || expiry > INT_MAX)
      return kInvalid;
    while (remaining) {
      SIG_MAILBOX_SEND_NEW_MAIL::Request mail = EmptyMail(owner);
      mail.item_id = items[i].item_id;
      mail.add_info = remaining < static_cast<uint64_t>(limit) ? remaining : limit;
      if (expiry)
        mail.endurance = static_cast<uint16_t>((expiry - 1151683200LL) / 86400);
      if (prototype->GetAttachType() == 7)
        mail.upgrade = static_cast<uint8_t>(stack->getTradeLimitCount() << 5u);
      if (!AppendMail(owner, ordinal++, mail, intent))
        return kUnsupported;
      remaining -= mail.add_info;
    }
  }
  return kReady;
}


} // namespace


NativeConfiguration::NativeConfiguration()
    : ordinary_enabled(false), closed_delivery_topology_audited(false),
      native_periodic_policy_audited(false), exp_effect_consumers_audited(false),
      account_enabled(false) {
}


NativeRuntime::~NativeRuntime() {
}


bool MergeNativeAccountEligibility(const Bytes& canonical,
                                   const gm_reward_owner::AccountQuestImage& account,
                                   Bytes& output) {
  if (canonical.size() != 30000u || !gm_reward_owner::ValidAccountQuestImage(account) ||
      !G_CDataManager())
    return false;
  Bytes eligibility = canonical;
  for (size_t index = 0; index < canonical.size(); ++index)
    if (canonical[index] > 1u)
      return false;
  for (size_t index = 0; index < account.states.size(); ++index) {
    const gm_reward_owner::AccountQuestStateImage& record = account.states[index];
    Quest* quest = G_CDataManager()->find_quest(record.quest);
    if (!quest || !quest->account_quest || record.quest >= eligibility.size())
      return false;
    if (record.state == 2u)
      eligibility[record.quest] = 1u;
  }
  output.swap(eligibility);
  return true;
}


bool NativeSnapshotGate::Register(const gm_web_job_db::Message& message) {
  if (!SnapshotOperation(message.operation) || message.chunk_offset ||
      !gm_web_job_db::ValidMessage(message, message.identity.routing_user, false))
    return false;
  std::lock_guard<std::mutex> lock(mutex_);
  std::map<uint64_t, Permit>::iterator existing = permits_.find(message.nonce);
  if (existing != permits_.end())
    return SameRead(existing->second.first, message);
  const Identity identity = gm_reward_db::DecodeIdentity(message.identity);
  // Owner has one outstanding read per selected actor. Once the game owner
  // registers its next validated read, stale old snapshot nonces must die;
  // long all-quest jobs cannot accumulate one permit per completed node.
  for (std::map<uint64_t, Permit>::iterator it = permits_.begin(); it != permits_.end();) {
    if (gm_reward_owner::SameSession(gm_reward_db::DecodeIdentity(it->second.first.identity),
                                     identity))
      permits_.erase(it++);
    else
      ++it;
  }
  if (permits_.size() >= 8192u)
    return false;
  Permit permit;
  permit.first = message;
  permit.drained = false;
  permit.size = 0;
  permits_.insert(std::make_pair(message.nonce, permit));
  return true;
}


void NativeSnapshotGate::Detach(const Identity& identity) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (std::map<uint64_t, Permit>::iterator it = permits_.begin(); it != permits_.end();) {
    if (gm_reward_owner::SameSession(gm_reward_db::DecodeIdentity(it->second.first.identity),
                                     identity))
      permits_.erase(it++);
    else
      ++it;
  }
}


bool NativeSnapshotGate::HasRegistration(const Identity& identity, const Digest& job) const {
  std::lock_guard<std::mutex> lock(mutex_);
  for (std::map<uint64_t, Permit>::const_iterator it = permits_.begin(); it != permits_.end(); ++it)
    if (gm_reward_owner::SameSession(gm_reward_db::DecodeIdentity(it->second.first.identity),
                                     identity) &&
        DigestOf(it->second.first.job_key) == job)
      return true;
  return false;
}


bool NativeSnapshotGate::AuthorizeSnapshotRead(const gm_web_job_db::Message& message) const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::map<uint64_t, Permit>::const_iterator it = permits_.find(message.nonce);
  if (it == permits_.end() || !it->second.drained || !SameRead(it->second.first, message))
    return false;
  if (!message.chunk_offset)
    return DigestOf(message.payload_hash) == Digest();
  return it->second.size && message.chunk_offset < it->second.size &&
         DigestOf(message.payload_hash) == it->second.hash;
}


bool NativeSnapshotGate::RecordLegacyDrained(const gm_web_job_db::Message& message) {
  std::lock_guard<std::mutex> lock(mutex_);
  std::map<uint64_t, Permit>::iterator it = permits_.find(message.nonce);
  if (it == permits_.end() || message.chunk_offset || !SameRead(it->second.first, message))
    return false;
  it->second.drained = true;
  return true;
}


bool NativeSnapshotGate::BindSnapshotHash(const gm_web_job_db::Message& message,
                                          const Digest& hash,
                                          uint32_t size) {
  if (!Nonzero(hash) || !size || size > gm_reward_db::kMaximumPlanBytes)
    return false;
  std::lock_guard<std::mutex> lock(mutex_);
  std::map<uint64_t, Permit>::iterator it = permits_.find(message.nonce);
  if (it == permits_.end() || !it->second.drained || !SameRead(it->second.first, message))
    return false;
  if (it->second.size)
    return hash == it->second.hash && size == it->second.size;
  if (message.chunk_offset)
    return false;
  it->second.hash = hash;
  it->second.size = size;
  return true;
}


NativeHooks::State::State() : frozen(false), owner_loaded(false), projected_revision(0) {
}


NativeHooks::NativeHooks(NativeRuntime& runtime, const NativeConfiguration& configuration)
    : runtime_(runtime), configuration_(configuration) {
}


NativeSnapshotGate& NativeHooks::SnapshotGate() {
  return snapshot_gate_;
}


bool NativeHooks::SnapshotPublication(const Identity& identity,
                                      const Digest& key,
                                      const Digest& hash,
                                      ImmutablePublication& out) const {
  std::lock_guard<std::mutex> lock(publications_mutex_);
  for (std::map<int, Publication>::const_iterator it = publications_.begin();
       it != publications_.end();
       ++it) {
    const Publication& value = it->second;
    if (!value.frozen || !gm_reward_owner::SameOwner(identity, value.current))
      continue;
    if (Nonzero(key) && (value.accepted.entitlement_key != key || value.hash != hash))
      continue;
    out.current = value.current;
    out.job = value.job;
    out.request_hash = value.request_hash;
    out.accepted = value.accepted;
    out.hash = value.hash;
    out.frozen = value.frozen;
    out.projected = value.projected;
    out.revision = value.revision;
    return true;
  }
  return false;
}


uint64_t NativeHooks::MonotonicMilliseconds() const {
  return runtime_.MonotonicMilliseconds();
}


bool NativeHooks::IngressOpen() const {
  return configuration_.ordinary_enabled && runtime_.IngressOpen();
}


bool NativeHooks::ResolveAuthenticatedUid(CUser* user, uint64_t& uid) const {
  return ResolveNativeAuthenticatedUid(user, uid);
}


bool NativeHooks::Capture(CUser* user, uint64_t uid, uint64_t epoch, Identity& identity) const {
  return gm_reward_owner::CaptureSession(user, uid, epoch, identity);
}


bool NativeHooks::MayStart(CUser* user) const {
  return IngressOpen() && user && user->get_state() == 3 && !user->CheckInTrade() &&
         !user->isLocked4DataLoad() && !carry_gold::HasPendingUser(user->GetUID()) &&
         carry_gold::CanMutateWallet(user) && !runtime_.OtherNativeOwnerBusy(user);
}


NativeHooks::State* NativeHooks::Matched(CUser* user, const Identity& identity) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  return it != states_.end() && it->second.frozen &&
                 gm_reward_owner::SameSession(it->second.identity, identity) &&
                 gm_reward_owner::MatchesLiveSession(
                     user, identity.authenticated_uid, identity.character_epoch, identity)
             ? &it->second
             : 0;
}


const NativeHooks::State* NativeHooks::Matched(CUser* user, const Identity& identity) const {
  return const_cast<NativeHooks*>(this)->Matched(user, identity);
}


bool NativeHooks::PublishImmutable(const State& state) {
  Publication publication;
  publication.current = state.identity;
  publication.job = state.job;
  publication.accepted = state.intent;
  publication.hash = state.hash;
  publication.request_hash = state.request_hash;
  publication.frozen = state.frozen;
  publication.projected = state.projected_revision != 0;
  publication.revision = state.projected_revision;
  std::lock_guard<std::mutex> lock(publications_mutex_);
  publications_[state.identity.routing_user] = publication;
  return true;
}


bool NativeHooks::Freeze(CUser* user, const Identity& identity, bool recovery) {
  if (!configuration_.ordinary_enabled ||
      !gm_reward_owner::MatchesLiveSession(
          user, identity.authenticated_uid, identity.character_epoch, identity) ||
      !runtime_.FreezeBeforeSnapshot(user, identity, recovery))
    return false;
  if (!InvalidateNativeCharacterCache(user, identity)) {
    // Owner has not inserted its State yet. Undo only this exact runtime
    // freeze instead of leaving an untracked locked player after rejection.
    (void)runtime_.ReleaseFrozen(user, identity, false);
    return false;
  }
  snapshot_gate_.Detach(identity);
  State state;
  state.identity = identity;
  state.frozen = true;
  states_[user] = state;
  return PublishImmutable(state);
}


bool NativeHooks::SnapshotReadAllowed(const Identity& identity, const Digest& job) const {
  if (!Nonzero(job))
    return false;
  std::lock_guard<std::mutex> lock(publications_mutex_);
  std::map<int, Publication>::const_iterator it = publications_.find(identity.routing_user);
  return it != publications_.end() && it->second.frozen &&
         gm_reward_owner::SameSession(it->second.current, identity) &&
         (!Nonzero(it->second.job) || it->second.job == job);
}


bool NativeHooks::RegisterSnapshotRead(CUser* user, const gm_web_job_db::Message& message) {
  Identity identity = gm_reward_db::DecodeIdentity(message.identity);
  State* state = Matched(user, identity);
  if (message.operation == gm_web_job_db::kReadJob) {
    const Digest job = DigestOf(message.job_key), request = DigestOf(message.payload_hash);
    if (!state || !gm_web_job_db::ValidMessage(message, identity.routing_user, false) ||
        !Nonzero(job) || !Nonzero(request) || (Nonzero(state->job) && state->job != job) ||
        (Nonzero(state->request_hash) && state->request_hash != request))
      return false;
    state->job = job;
    state->request_hash = request;
    return PublishImmutable(*state);
  }
  if (!state || !SnapshotReadAllowed(identity, DigestOf(message.job_key)) ||
      !snapshot_gate_.Register(message))
    return false;
  state->job = DigestOf(message.job_key);
  if (message.operation == gm_web_job_db::kReadOwnerState)
    state->request_hash = DigestOf(message.entitlement_key);
  return PublishImmutable(*state);
}


bool NativeHooks::AcceptOwnerState(CUser* user,
                                   const Identity& identity,
                                   const gm_web_job_db::OwnerStateFacts& facts) {
  State* state = Matched(user, identity);
  if (!state || !facts.CanPrepare() || !gm_reward_owner::SameOwner(facts.owner, identity))
    return false;
  state->owner = facts;
  state->owner_loaded = true;
  state->domains.clear();
  state->entitlements.clear();
  return true;
}


bool NativeHooks::AcceptEntitlementState(CUser* user,
                                         const Identity& identity,
                                         const gm_web_job_db::EntitlementFacts& facts) {
  State* state = Matched(user, identity);
  Digest key;
  if (!state || !gm_reward_owner::SameOwner(facts.owner, identity) ||
      (facts.node_kind != 1u && facts.node_kind != 2u) ||
      (facts.scope != 1u && facts.scope != 2u) || (facts.scope == 2u && facts.node_kind != 1u) ||
      !gm_reward_owner::EntitlementKey(
          identity, facts.scope, facts.node_kind, facts.node_id, facts.period, key) ||
      key != facts.entitlement_key)
    return false;
  state->entitlements[NodeKey(facts.node_id, facts.period)] = facts;
  return true;
}


bool NativeHooks::AcceptSnapshotDomain(CUser* user,
                                       const Identity& identity,
                                       uint16_t domain,
                                       const std::vector<gm_reward_owner::Cell>& cells) {
  State* state = Matched(user, identity);
  std::vector<Cell> live;
  if (!state || !state->owner_loaded ||
      ReadNativeDomain(user, domain, cells, live) != gm_reward_owner::kReady || live != cells)
    return false;
  state->domains[domain] = cells;
  return true;
}


Result NativeHooks::BuildAuditedStep(CUser* user,
                                     const Identity& identity,
                                     const Request& request,
                                     Intent& output) {
  using namespace gm_reward_owner;
  State* state = Matched(user, identity);
  Digest request_hash;
  if (!state || !state->owner_loaded || !ValidRequest(request) ||
      !SameRequestedOwner(request, identity) || request.job_key != state->job ||
      request.pvf_hash != configuration_.pvf_hash ||
      (request.rule_hash != configuration_.rule_hash && !IsCompletionOnlyRuleHash(request.rule_hash)) ||
      !RequestHash(request, request_hash) ||
      request_hash != state->request_hash)
    return kIdentityMismatch;
  Owner* owner = Instance();
  if (!owner || !owner->IsOwnerThread())
    return kUnsupported;
  const bool completion_only = IsCompletionOnlyRuleHash(request.rule_hash);
  if (completion_only && !state->domains.count(kCharacterQuest))
    return owner->QueueDomainRead(user, kCharacterQuest) ? kRetry : kFencePending;
  const uint16_t base[] = {kWallet, kQuestShop, kCharacterQuest};
  if (!completion_only)
    for (unsigned i = 0; i < 3u; ++i)
      if (!state->domains.count(base[i]))
        return owner->QueueDomainRead(user, base[i]) ? kRetry : kFencePending;
  Bytes clear;
  if (!ClearBytes(state->domains[kCharacterQuest], clear))
    return kInvalid;
  const Bytes canonical_clear = clear;
  if (configuration_.account_enabled) {
    if (!state->domains.count(kAccountQuestState))
      return owner->QueueDomainRead(user, kAccountQuestState) ? kRetry : kFencePending;
    AccountQuestImage account;
    if (!DecodeAccountQuestImage(state->domains[kAccountQuestState], account))
      return kInvalid;
    if (!MergeNativeAccountEligibility(canonical_clear, account, clear))
      return kInvalid;
  }
  std::vector<uint16_t> candidates;
  const Result discovered = Candidates(request, clear, candidates);
  if (discovered != kReady)
    return discovered;
  stSelectQuestParam parameter(user);
  bool blocked = false;
  for (size_t i = 0; i < candidates.size(); ++i) {
    const uint16_t node = candidates[i];
    if (state->finished.count(node))
      continue;
    Quest* quest = G_CDataManager()->find_quest(node);
    if (!quest)
      return kInvalid;
    if (quest->exposeQuest() != 1 || !quest->check_possible(parameter) ||
        !quest->check_power_side(parameter.power_side) || !Anti(*quest, clear))
      continue;
    if (!Ahead(*quest, clear)) {
      blocked = true;
      continue;
    }
    if (completion_only) {
      if (quest->account_quest && !configuration_.account_enabled)
        return kUnsupported;
      if (quest->isRepeatableQuest() && !request.include_periodic)
        continue;
      if (quest->isRepeatableQuest() && !configuration_.native_periodic_policy_audited)
        return kUnsupported;
      const uint16_t domain = quest->quest_grade == 7 ? kAchievement
                              : quest->account_quest ? kAccountQuestState : kCharacterQuest;
      if (!state->domains.count(domain))
        return owner->QueueDomainRead(user, domain) ? kRetry : kFencePending;
      if (!state->completion_rules.count(node)) {
        CompletionRule rule;
        const Result captured = CaptureCompletionRule(user, identity, node, rule);
        if (captured != kReady)
          return captured;
        state->completion_rules[node] = rule;
      }
      const CompletionRule& rule = state->completion_rules[node];
      const std::string period = CompletionOnlyPeriod(request.job_key, rule.repeatable);
      const std::string node_key = NodeKey(node, period);
      if (!state->entitlements.count(node_key))
        return owner->QueueEntitlementStateRead(user, node, period, rule.node_kind, rule.scope)
                   ? kRetry : kFencePending;
      const gm_web_job_db::EntitlementFacts& facts = state->entitlements[node_key];
      if (facts.node_kind != rule.node_kind || facts.scope != rule.scope)
        return kInvalid;
      if (facts.state == gm_web_job_db::kEntitlementReleased && facts.RewardConfirmed()) {
        state->finished.insert(node);
        continue;
      }
      if (facts.state != gm_web_job_db::kEntitlementAbsent)
        return kFencePending;
      Intent intent;
      Digest hash;
      const Result built = BuildNativeCompletionStep(identity, request,
          state->owner.character.revision, rule, state->domains[domain], intent, hash);
      if (built == kHistoricalUnconfirmed) {
        if (!runtime_.PublishAudit(user, identity, request.job_key, node, built, false))
          return kRetry;
        state->finished.insert(node);
        continue;
      }
      if (built != kReady)
        return built;
      const Result effects = runtime_.PreflightEffects(user, intent);
      if (effects != kReady)
        return effects;
      if (ValidateNativeProjection(user, intent) != kReady ||
          !AcceptFrozenIntent(user, identity, intent, hash))
        return kUnsupported;
      output = intent;
      return kReady;
    }
    if (quest->quest_grade == 7) {
      const uint16_t domains[] = {kTitleBook, kAchievement};
      for (unsigned domain = 0; domain < 2u; ++domain)
        if (!state->domains.count(domains[domain]))
          return owner->QueueDomainRead(user, domains[domain]) ? kRetry : kFencePending;
      const std::string node_key = NodeKey(node, "");
      if (!state->entitlements.count(node_key))
        return owner->QueueEntitlementStateRead(user, node, "", 2u) ? kRetry : kFencePending;
      const gm_web_job_db::EntitlementFacts& fact = state->entitlements[node_key];
      if (fact.node_kind != 2u)
        return kInvalid;
      if (fact.state == gm_web_job_db::kEntitlementReleased && fact.RewardConfirmed()) {
        state->finished.insert(node);
        continue;
      }
      if (fact.state != gm_web_job_db::kEntitlementAbsent)
        return kFencePending;
      AchievementSnapshot snapshot;
      snapshot.title = state->domains[kTitleBook];
      snapshot.achievement = state->domains[kAchievement];
      if (HasLegacyAchievementCompletion(snapshot.achievement, node)) {
        if (!runtime_.PublishAudit(
                user, identity, request.job_key, node, kHistoricalUnconfirmed, false))
          return kRetry;
        state->finished.insert(node);
        continue;
      }
      if (!state->achievement_rules.count(node)) {
        AchievementRule captured_rule;
        const Result captured = CaptureAchievementRule(user, identity, node, captured_rule);
        if (captured != kReady)
          return captured;
        state->achievement_rules[node] = captured_rule;
      }
      const AchievementRule& rule = state->achievement_rules[node];
      AchievementProjection projection;
      std::vector<AchievementGuidReservation> guids;
      const Result identities =
          runtime_.ReserveAchievementIdentities(user, identity, request, rule, guids);
      if (identities != kReady)
        return identities;
      const Result projected = ProjectAchievement(identity, snapshot, rule, guids, projection);
      if (projected == kHistoricalUnconfirmed) {
        if (!runtime_.PublishAudit(
                user, identity, request.job_key, node, kHistoricalUnconfirmed, false))
          return kRetry;
        state->finished.insert(node);
        continue;
      }
      if (projected != kReady)
        return projected; // Missing actual GUID reservations remain an explicit beforePrepare
                          // blocker.
      Intent intent;
      intent.accepted_identity = identity;
      intent.job_key = request.job_key;
      intent.plan_hash = request_hash;
      intent.pvf_hash = request.pvf_hash;
      intent.rule_hash = request.rule_hash;
      intent.node_id = node;
      intent.node_kind = 2u;
      intent.scope = 1u;
      intent.expected_owner_revision = state->owner.character.revision;
      if (!EntitlementKey(identity, 1u, 2u, node, "", intent.entitlement_key))
        return kInvalid;
      const Result attached = AttachAchievement(intent, rule, guids, projection);
      if (attached != kReady)
        return attached;
      const Result effects = runtime_.PreflightEffects(user, intent);
      if (effects != kReady)
        return effects;
      Digest hash;
      if (!Seal(intent, hash) || ValidateNativeProjection(user, intent) != kReady ||
          !AcceptFrozenIntent(user, identity, intent, hash))
        return kUnsupported;
      output = intent;
      return kReady;
    }
    if (quest->account_quest) {
      if (!configuration_.account_enabled)
        return kUnsupported;
      if (quest->reward_type != 0 || quest->isRepeatableQuest())
        return kUnsupported;
      if (!state->domains.count(kAccountQuestState))
        return owner->QueueDomainRead(user, kAccountQuestState) ? kRetry : kFencePending;
      AccountQuestImage account;
      if (!DecodeAccountQuestImage(state->domains[kAccountQuestState], account))
        return kInvalid;
      const std::string account_key = NodeKey(node, "");
      if (!state->entitlements.count(account_key))
        return owner->QueueEntitlementStateRead(user, node, "", 1u, 2u) ? kRetry : kFencePending;
      const gm_web_job_db::EntitlementFacts& facts = state->entitlements[account_key];
      if (facts.scope != 2u || facts.node_kind != 1u)
        return kInvalid;
      if (facts.state == gm_web_job_db::kEntitlementReleased && facts.RewardConfirmed()) {
        state->finished.insert(node);
        continue;
      }
      if (facts.state != gm_web_job_db::kEntitlementAbsent)
        return kFencePending;
      for (size_t record = 0; record < account.states.size(); ++record) {
        if (account.states[record].quest == node && account.states[record].state == 2u) {
          if (!runtime_.PublishAudit(
                  user, identity, request.job_key, node, kHistoricalUnconfirmed, false))
            return kRetry;
          state->finished.insert(node);
          break;
        }
      }
      if (state->finished.count(node))
        continue;
      if (!state->account_rules.count(node)) {
        bool explicit_choice = false;
        int visible = -1;
        const Result choice = VisibleChoice(user, *quest, request, explicit_choice, visible);
        if (choice != kReady)
          return choice;
        AccountQuestRule rule;
        const Result quoted = QuoteAccountQuest(user,
                                                identity,
                                                account,
                                                canonical_clear,
                                                node,
                                                1u,
                                                explicit_choice,
                                                visible,
                                                true,
                                                rule);
        if (quoted != kReady)
          return quoted;
        state->account_rules[node] = rule;
      }
      const AccountQuestRule& rule = state->account_rules[node];
      const int legacy_limit =
          G_CDataManager()->GetMoneyLimitPerLevel(user->get_charac_level(), user->get_acc_name());
      const int limit = carry_gold::LimitForUser(user, legacy_limit);
      if (limit <= 0)
        return kFencePending;
      NativeAccountDraft draft;
      const Result drafted = DraftNativeAccountStep(identity,
                                                    request,
                                                    state->owner.character.revision,
                                                    account,
                                                    rule,
                                                    state->domains[kWallet],
                                                    state->domains[kQuestShop],
                                                    limit,
                                                    draft);
      if (drafted != kReady)
        return drafted;
      if (rule.rewards.basic.experience) {
        if (!configuration_.exp_effect_consumers_audited)
          return kUnsupported;
        const uint16_t exp_domains[] = {kCharacterInfo,
                                        kCharacterStat,
                                        G_GameWorld()->IsPvPSkilTreeChannel() ? kFairPvpSkill
                                                                              : kOrdinarySkill};
        for (unsigned index = 0; index < 3u; ++index)
          if (!state->domains.count(exp_domains[index]))
            return owner->QueueDomainRead(user, exp_domains[index]) ? kRetry : kFencePending;
        ExpSnapshot snapshot;
        snapshot.info = state->domains[kCharacterInfo];
        snapshot.stat = state->domains[kCharacterStat];
        snapshot.skill_domain = exp_domains[2];
        snapshot.skill = state->domains[exp_domains[2]];
        ExpRules exp_rules;
        const Result captured =
            CaptureExpRules(user, snapshot, rule.rewards.basic.experience, exp_rules);
        if (captured != kReady)
          return captured;
        ExpProjection projection;
        const Result projected =
            ProjectExperience(snapshot, exp_rules, rule.rewards.basic.experience, projection);
        if (projected != kReady || !AttachExperience(draft.intent, projection))
          return projected == kReady ? kInvalid : projected;
        for (size_t effect = 0; effect < draft.intent.effects.size(); ++effect)
          if (draft.intent.effects[effect].kind == kExpGageCredit) {
            const max_level_exp_gage::Rule& gage = max_level_exp_gage::Config();
            if (!gage.valid || !BindGageCompanion(draft.intent.effects[effect],
                                                  gage.rate,
                                                  gage.maximum,
                                                  gage.item,
                                                  gage.count,
                                                  max_level_exp_gage::kCampaign,
                                                  gage.sender,
                                                  gage.message))
              return kUnsupported;
          }
      }
      Intent item_quote = draft.intent;
      uint32_t ordinal = 1u;
      const Result mailed =
          StackMails(runtime_, user, identity, rule.rewards.items, item_quote, ordinal);
      if (mailed != kReady)
        return mailed;
      Intent intent;
      Digest hash;
      const Result sealed = SealNativeAccountStep(draft, item_quote.mails, intent, hash);
      if (sealed != kReady)
        return sealed;
      const Result effects = runtime_.PreflightEffects(user, intent);
      if (effects != kReady)
        return effects;
      if (ValidateNativeProjection(user, intent) != kReady ||
          !AcceptFrozenIntent(user, identity, intent, hash))
        return kUnsupported;
      output = intent;
      return kReady;
    }
    if (!OrdinaryMetadata(*quest) || !configuration_.closed_delivery_topology_audited)
      return kUnsupported;
    std::string period;
    if (quest->isRepeatableQuest()) {
      if (!request.include_periodic)
        continue;
      if (!configuration_.native_periodic_policy_audited)
        return kUnsupported;
      // Native repeatables have no once-bit. GM permits one normal unit per
      // canonical request; duplicate HTTP/queue retries retain this key.
      period = "gm-request:" + Hex(request.job_key.bytes, 32u);
    }
    const std::string node_key = NodeKey(node, period);
    if (!state->entitlements.count(node_key))
      return owner->QueueEntitlementStateRead(user, node, period) ? kRetry : kFencePending;
    const gm_web_job_db::EntitlementFacts& fact = state->entitlements[node_key];
    if (fact.state == gm_web_job_db::kEntitlementReleased && fact.RewardConfirmed()) {
      state->finished.insert(node);
      continue;
    }
    if (fact.state != gm_web_job_db::kEntitlementAbsent)
      return kFencePending;
    if (!quest->isRepeatableQuest() && Cleared(clear, node)) {
      if (!runtime_.PublishAudit(
              user, identity, request.job_key, node, kHistoricalUnconfirmed, false))
        return kRetry;
      state->finished.insert(node);
      continue; // Not a new grant and not inferred claimed.
    }
    bool explicit_choice = false;
    int visible = -1;
    const Result choice = VisibleChoice(user, *quest, request, explicit_choice, visible);
    if (choice != kReady)
      return choice;
    OrdinaryQuote quote;
    const Result quoted = QuoteOrdinary(user, node, 1u, explicit_choice, visible, true, quote);
    if (quoted != kReady)
      return quoted;
    Intent intent;
    intent.accepted_identity = identity;
    intent.job_key = request.job_key;
    intent.plan_hash = request_hash;
    intent.pvf_hash = request.pvf_hash;
    intent.rule_hash = request.rule_hash;
    intent.node_id = node;
    intent.node_kind = 1;
    intent.scope = 1;
    intent.period = period;
    intent.expected_owner_revision = state->owner.character.revision;
    intent.normal_tail_audited = true;
    intent.explicit_choices_validated = true;
    if (!EntitlementKey(identity, 1, 1, node, period, intent.entitlement_key))
      return kInvalid;
    DomainIntent quest_domain;
    const Result projected = ProjectCharacterQuest(state->domains[kCharacterQuest],
                                                   node,
                                                   quest->isRepeatableQuest(),
                                                   quest->quest_grade == 8,
                                                   quest_domain);
    if (projected != kReady)
      return projected;
    intent.domains.push_back(quest_domain);
    const int legacy_cap =
        G_CDataManager()->GetMoneyLimitPerLevel(user->get_charac_level(), user->get_acc_name());
    const int cap = carry_gold::LimitForUser(user, legacy_cap);
    uint32_t wallet = 0;
    uint64_t overflow = 0;
    if (cap <= 0 || !carry_gold::CanMutateWallet(user) ||
        !SplitGold(state->domains[kWallet][0].number, cap, quote.gold, wallet, overflow))
      return kFencePending;
    DomainIntent wallet_domain;
    wallet_domain.domain = kWallet;
    wallet_domain.expected = state->domains[kWallet];
    wallet_domain.desired.push_back(Cell::Unsigned(wallet));
    intent.domains.push_back(wallet_domain);
    uint32_t qp = 0, pieces = 0;
    if (!AddQuestCurrency(state->domains[kQuestShop][0].number, quote.basic.quest_points, qp) ||
        !AddQuestPieces(state->domains[kQuestShop][1].number, quote.basic.quest_pieces, pieces))
      return kInvalid;
    DomainIntent shop;
    shop.domain = kQuestShop;
    shop.expected = state->domains[kQuestShop];
    shop.desired = {Cell::Unsigned(qp), Cell::Unsigned(pieces)};
    intent.domains.push_back(shop);
    intent.required_effects = kQuestCompletion | kWalletGold | kQuestPointsAndPieces;
    intent.covered_effects = intent.required_effects;
    uint32_t ordinal = 1;
    const Result mailed = StackMails(runtime_, user, identity, quote.items, intent, ordinal);
    if (mailed != kReady)
      return mailed;
    while (overflow) {
      SIG_MAILBOX_SEND_NEW_MAIL::Request mail = EmptyMail(identity);
      mail.gold = overflow > INT_MAX ? INT_MAX : overflow;
      if (!AppendMail(identity, ordinal++, mail, intent))
        return kUnsupported;
      overflow -= mail.gold;
    }
    if (!intent.mails.empty()) {
      intent.required_effects |= kMailedItemsAndGold;
      intent.covered_effects |= kMailedItemsAndGold;
    }
    if (quote.basic.experience) {
      if (!configuration_.exp_effect_consumers_audited)
        return kUnsupported;
      const uint16_t exp_domains[] = {kCharacterInfo,
                                      kCharacterStat,
                                      G_GameWorld()->IsPvPSkilTreeChannel() ? kFairPvpSkill
                                                                            : kOrdinarySkill};
      for (unsigned j = 0; j < 3; ++j)
        if (!state->domains.count(exp_domains[j]))
          return owner->QueueDomainRead(user, exp_domains[j]) ? kRetry : kFencePending;
      ExpSnapshot snapshot;
      snapshot.info = state->domains[kCharacterInfo];
      snapshot.stat = state->domains[kCharacterStat];
      snapshot.skill_domain = exp_domains[2];
      snapshot.skill = state->domains[snapshot.skill_domain];
      ExpRules rules;
      const Result captured = CaptureExpRules(user, snapshot, quote.basic.experience, rules);
      if (captured != kReady)
        return captured;
      ExpProjection exp;
      const Result computed = ProjectExperience(snapshot, rules, quote.basic.experience, exp);
      if (computed != kReady || !AttachExperience(intent, exp))
        return computed == kReady ? kInvalid : computed;
      for (size_t effect = 0; effect < intent.effects.size(); ++effect) {
        if (intent.effects[effect].kind != kExpGageCredit)
          continue;
        const max_level_exp_gage::Rule& gage = max_level_exp_gage::Config();
        if (!gage.valid || !BindGageCompanion(intent.effects[effect],
                                              gage.rate,
                                              gage.maximum,
                                              gage.item,
                                              gage.count,
                                              max_level_exp_gage::kCampaign,
                                              gage.sender,
                                              gage.message))
          return kUnsupported;
      }
    }
    const Result preflight =
        intent.effects.empty() ? kReady : runtime_.PreflightEffects(user, intent);
    if (preflight != kReady)
      return preflight;
    Digest hash;
    if (!Seal(intent, hash) || ValidateNativeProjection(user, intent) != kReady ||
        !AcceptFrozenIntent(user, identity, intent, hash))
      return kUnsupported;
    output = intent;
    return kReady;
  }
  return blocked && request.mode == kSelected ? kInvalid : kNoPending;
}


bool NativeHooks::AcceptFrozenIntent(CUser* user,
                                     const Identity& current,
                                     const Intent& intent,
                                     const Digest& hash) {
  State* state = Matched(user, current);
  Bytes bytes;
  Digest actual;
  if (!state || !gm_reward_owner::SameOwner(current, intent.accepted_identity) ||
      gm_reward_owner::Validate(intent) != gm_reward_owner::kReady ||
      !gm_reward_owner::Encode(intent, bytes) || !gm_reward_owner::Hash(bytes, actual) ||
      actual != hash)
    return false;
  if (Nonzero(state->hash) &&
      (state->hash != hash || state->intent.entitlement_key != intent.entitlement_key))
    return false;
  if (Nonzero(state->request_hash) && state->request_hash != intent.plan_hash)
    return false;
  state->intent = intent;
  state->hash = hash;
  state->job = intent.job_key;
  state->request_hash = intent.plan_hash;
  return PublishImmutable(*state) && runtime_.FrozenIntentAccepted(user, current, intent, hash);
}


bool NativeHooks::ScheduleDurableOutbox(const Identity& current,
                                        const Digest& key,
                                        const Digest& hash) {
  for (std::map<CUser*, State>::iterator it = states_.begin(); it != states_.end(); ++it) {
    State& state = it->second;
    if (!state.frozen || !gm_reward_owner::SameSession(current, state.identity) ||
        state.intent.entitlement_key != key || state.hash != hash || !Matched(it->first, current))
      continue;
    bool queued = true;
    for (uint32_t ordinal = 0; ordinal < state.intent.mails.size(); ++ordinal)
      if (gm_native_mail::SubmitSealed(it->first, state.intent, hash, ordinal, current) != 0)
        queued = false;
    return (state.intent.effects.empty() ||
            runtime_.ScheduleEffects(current, state.intent, hash)) &&
           queued; // Enqueue is not a reward receipt.
  }
  return false;
}


bool NativeHooks::RebaseLiveAndCache(CUser* user,
                                     const Identity& current,
                                     const Intent& intent,
                                     const Digest& hash,
                                     uint64_t revision) {
  State* state = Matched(user, current);
  if (!state || !Instance() || !Instance()->CanMutate(user) || !revision ||
      revision != intent.expected_owner_revision + 1u ||
      !runtime_.CompletedStorageProof(current, intent.entitlement_key, hash, revision) ||
      !AcceptFrozenIntent(user, current, intent, hash) ||
      (intent.scope == 2u &&
       runtime_.PreflightAccountCache(user, current, intent, hash, revision) !=
           gm_reward_owner::kReady) ||
      ValidateNativeProjection(user, intent) != gm_reward_owner::kReady ||
      !InvalidateNativeCharacterCache(user, current) ||
      ApplyNativeProjection(user, intent) != gm_reward_owner::kReady ||
      (intent.scope == 2u && runtime_.ApplyAccountCache(user, current, intent, hash, revision) !=
                                 gm_reward_owner::kReady) ||
      ValidateNativeProjection(user, intent) != gm_reward_owner::kReady || !Matched(user, current))
    return false;
  state->projected_revision = revision;
  return PublishImmutable(*state);
}


bool NativeHooks::PublishCompleted(CUser* user,
                                   const Identity& current,
                                   const Intent& intent,
                                   const Digest& hash,
                                   uint64_t revision,
                                   bool recovery) {
  State* state = Matched(user, current);
  if (!state || state->projected_revision != revision || state->hash != hash ||
      state->intent.entitlement_key != intent.entitlement_key ||
      !runtime_.CompletedStorageProof(current, intent.entitlement_key, hash, revision))
    return false;
  if (!runtime_.PublishAudit(
          user, current, intent.job_key, intent.node_id, gm_reward_owner::kCompleted, false))
    return false;
  // The audited address1 subscriber is OneADayItemShopEvent: only IDs
  // 5479..5481 produce its event109 diagnostic log, no player reward. It
  // reads quest/item IDs (not current EXP/gold), so immutable mail chunks
  // suffice even after a recovered step. Queue/log return is NOT a receipt.
  if (intent.encoding_version != 3u && configuration_.closed_delivery_topology_audited && intent.node_id >= 5479u &&
      intent.node_id <= 5481u && GlobalData::s_event_manager) {
    std::vector<std::pair<int, int>> items;
    for (size_t i = 0; i < intent.mails.size(); ++i) {
      SIG_MAILBOX_SEND_NEW_MAIL::Request mail;
      std::memcpy(&mail, &intent.mails[i].request[0], sizeof(mail));
      if (!mail.item_id)
        continue;
      if (!items.empty() && items.back().first == static_cast<int>(mail.item_id) &&
          items.back().second <= INT_MAX - static_cast<int>(mail.add_info))
        items.back().second += mail.add_info;
      else
        items.push_back(std::make_pair(mail.item_id, mail.add_info));
    }
    QuestClearDeliveryMsg message;
    message.setBaseData(1, current.member_id, current.character_no, user->GetServerGroupToPvP());
    message.quest_index = intent.node_id;
    message.reward_exp = 0;
    message.reward_gold = 0;
    message.reward_quest_point = 0;
    message.items = &items;
    (void)GlobalData::s_event_manager->eventDeliveryNotify(1, message);
  }
  state->finished.insert(intent.node_id);
  state->owner_loaded = false;
  state->domains.clear();
  state->entitlements.clear();
  state->intent = Intent();
  state->hash = Digest();
  state->projected_revision = 0;
  (void)recovery;
  return PublishImmutable(*state);
}


bool NativeHooks::PublishRejected(CUser* user,
                                  const Identity& current,
                                  const Digest& job,
                                  Result result) {
  return Matched(user, current) && runtime_.PublishAudit(user, current, job, 0, result, false);
}


bool NativeHooks::PublishFinished(CUser* user, const Identity& current, const Request& request) {
  return Matched(user, current) && request.job_key == states_[user].job &&
         runtime_.PublishAudit(
             user, current, request.job_key, 0, gm_reward_owner::kNoPending, true);
}


bool NativeHooks::ReleaseFreeze(CUser* user, const Identity& current, bool load) {
  State* state = Matched(user, current);
  if (!state || !runtime_.ReleaseFrozen(user, current, load))
    return false;
  snapshot_gate_.Detach(current);
  state->frozen = false;
  state->domains.clear();
  return PublishImmutable(*state);
}


void NativeHooks::Detached(CUser* user, const Identity& identity) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !gm_reward_owner::SameSession(it->second.identity, identity))
    return;
  snapshot_gate_.Detach(identity);
  it->second.frozen = false;
  (void)PublishImmutable(it->second);
  runtime_.Detached(identity);
}


bool NativeHooks::Authorize(const Identity& identity,
                            const Digest& job,
                            const Digest& plan,
                            bool recovery) const {
  std::lock_guard<std::mutex> lock(publications_mutex_);
  std::map<int, Publication>::const_iterator it = publications_.find(identity.routing_user);
  if (it == publications_.end() || !it->second.frozen ||
      !gm_reward_owner::SameSession(it->second.current, identity))
    return false;
  // Recovery Load is SELECT-only, still checks canonical journal+SQL owner;
  // bootstrap must not require the as-yet unread accepted intent in live RAM.
  if (recovery)
    return true;
  return it->second.accepted.job_key == job && it->second.accepted.plan_hash == plan &&
         gm_reward_owner::SameSession(identity, it->second.accepted.accepted_identity);
}


bool NativeHooks::ProjectionRebased(const Identity& identity,
                                    const Digest& key,
                                    const Digest& hash) const {
  std::lock_guard<std::mutex> lock(publications_mutex_);
  for (std::map<int, Publication>::const_iterator it = publications_.begin();
       it != publications_.end();
       ++it)
    if (it->second.frozen && it->second.projected &&
        gm_reward_owner::SameOwner(identity, it->second.current) &&
        it->second.accepted.entitlement_key == key && it->second.hash == hash)
      return true;
  return false;
}


bool NativeHooks::LegacyStorageDurable(const Identity& identity,
                                       const Digest& key,
                                       const Digest& hash) const {
  bool bound = false;
  {
    std::lock_guard<std::mutex> lock(publications_mutex_);
    for (std::map<int, Publication>::const_iterator it = publications_.begin();
         it != publications_.end();
         ++it)
      if (it->second.frozen && gm_reward_owner::SameOwner(identity, it->second.current) &&
          it->second.accepted.entitlement_key == key && it->second.hash == hash)
        bound = true;
  }
  return bound && runtime_.LegacyStorageDurable(identity, key, hash);
}


bool NativeHooks::LegacyStorageProofValid(const Identity& identity,
                                          const Digest& key,
                                          const Digest& hash) const {
  bool bound = false;
  {
    std::lock_guard<std::mutex> lock(publications_mutex_);
    for (std::map<int, Publication>::const_iterator it = publications_.begin();
         it != publications_.end();
         ++it)
      if (it->second.frozen && gm_reward_owner::SameOwner(identity, it->second.current) &&
          it->second.accepted.entitlement_key == key && it->second.hash == hash)
        bound = true;
  }
  return bound && runtime_.LegacyStorageProofValid(identity, key, hash);
}


Result NativeHooks::ConfirmEffect(const Identity& identity,
                                  const gm_reward_owner::EffectIntent& effect) const {
  bool bound = false;
  {
    std::lock_guard<std::mutex> lock(publications_mutex_);
    for (std::map<int, Publication>::const_iterator it = publications_.begin();
         it != publications_.end();
         ++it) {
      if (!it->second.frozen || !gm_reward_owner::SameOwner(identity, it->second.current))
        continue;
      for (size_t i = 0; i < it->second.accepted.effects.size(); ++i) {
        const gm_reward_owner::EffectIntent& known = it->second.accepted.effects[i];
        if (known.kind == effect.kind && known.business_key == effect.business_key &&
            known.payload_hash == effect.payload_hash && known.payload == effect.payload &&
            known.owner_projection_hash == effect.owner_projection_hash &&
            known.owner_projection == effect.owner_projection)
          bound = true;
      }
    }
  }
  return bound ? runtime_.ConfirmImmutableEffect(identity, effect)
               : gm_reward_owner::kIdentityMismatch;
}


Result NativeHooks::PreflightEffect(const Intent& intent,
                                    const gm_reward_owner::EffectIntent& effect) const {
  bool bound = false;
  {
    std::lock_guard<std::mutex> lock(publications_mutex_);
    for (std::map<int, Publication>::const_iterator it = publications_.begin();
         it != publications_.end();
         ++it) {
      const Publication& publication = it->second;
      if (!publication.frozen ||
          !gm_reward_owner::SameOwner(intent.accepted_identity, publication.current) ||
          publication.accepted.entitlement_key != intent.entitlement_key)
        continue;
      for (size_t i = 0; i < publication.accepted.effects.size(); ++i) {
        const gm_reward_owner::EffectIntent& accepted = publication.accepted.effects[i];
        if (accepted.kind == effect.kind && accepted.business_key == effect.business_key &&
            accepted.payload_hash == effect.payload_hash &&
            accepted.owner_projection_hash == effect.owner_projection_hash &&
            accepted.payload == effect.payload &&
            accepted.owner_projection == effect.owner_projection)
          bound = true;
      }
    }
  }
  return bound && effect.kind == gm_reward_owner::kExpGageCredit
             ? gm_exp_gage_consumer::Preflight(intent, effect)
             : gm_reward_owner::kUnsupported;
}


} // namespace gm_web_job
