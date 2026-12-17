#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_data/db/character/gm_web_job/job_discovery.h"

#include <atomic>
#include <cstring>
#include <limits>
#include <utility>

namespace gm_web_job {
namespace {

std::atomic<uint64_t> sequence(1u);

uint64_t NextSequence() {
  uint64_t value = sequence.load(std::memory_order_relaxed);
  while (value && value != std::numeric_limits<uint64_t>::max()) {
    if (sequence.compare_exchange_weak(value, value + 1u, std::memory_order_relaxed)) return value;
  }
  return 0;
}


Digest CopyDigest(const uint8_t* bytes) {
  Digest value;
  std::memcpy(value.bytes, bytes, 32);
  return value;
}


bool Nonzero(const Digest& value) {
  for (size_t index = 0; index < 32u; ++index)
    if (value.bytes[index]) return true;
  return false;
}


bool SameWire(const gm_reward_db::IdentityWire& left, const gm_reward_db::IdentityWire& right) {
  return std::memcmp(&left, &right, sizeof(left)) == 0;
}

}  // namespace

Capabilities::Capabilities() : registry_781_and_786_installed(false), authenticated_uid_resolver_installed(false),
    live_busy_and_mutation_gates_installed(false), every_legacy_save_gate_installed(false),
    selection_epoch_and_detach_hooks_installed(false), login_cache_publication_barrier_installed(false),
    initial_snapshot_after_legacy_drain_installed(false), complete_ordinary_step_builder_installed(false),
    exact_live_and_cache_rebase_installed(false), final_drain_and_durable_storage_proofs_installed(false),
    reward_database_configured(false), actual_dispatch_owner_thread_bind_installed(false) {}


bool Capabilities::Ready() const {
  return registry_781_and_786_installed && authenticated_uid_resolver_installed &&
      live_busy_and_mutation_gates_installed && every_legacy_save_gate_installed &&
      selection_epoch_and_detach_hooks_installed && login_cache_publication_barrier_installed &&
      initial_snapshot_after_legacy_drain_installed && complete_ordinary_step_builder_installed &&
      exact_live_and_cache_rebase_installed && final_drain_and_durable_storage_proofs_installed &&
      reward_database_configured && actual_dispatch_owner_thread_bind_installed;
}


Hooks::~Hooks() {}


Transport::~Transport() {}


Owner::State::State() : owner_pointer(0), read_size(0), phase(kQuerying), completed_revision(0), retry_after(0), detached(false),
    recovery(true), load_ready(false), projecting(false), owner_state_loaded(false), owner_revision(0), discovery_pending(false) {
  std::memset(&read, 0, sizeof(read));
  std::memset(&reward, 0, sizeof(reward));
}


Owner::Owner(Hooks& hooks, Transport& transport, const Capabilities& capabilities) :
    hooks_(hooks), transport_(transport), capabilities_(capabilities) {}


bool Owner::Enabled() const {
  return capabilities_.Ready();
}


bool Owner::BindOwnerThread() {
  if (!Enabled()) return false;
  if (owner_thread_ == std::thread::id()) owner_thread_ = std::this_thread::get_id();
  return IsOwnerThread();
}


bool Owner::IsOwnerThread() const {
  return owner_thread_ != std::thread::id() && owner_thread_ == std::this_thread::get_id();
}


bool Owner::Matches(CUser* user, const State& state) const {
  Identity identity;
  uint64_t authenticated_uid = 0;
  return user && user == state.owner_pointer && !state.detached && hooks_.ResolveAuthenticatedUid(user, authenticated_uid) &&
      hooks_.Capture(user, authenticated_uid,
      state.identity.character_epoch, identity) && gm_reward_owner::SameSession(identity, state.identity);
}


bool Owner::OtherOwner(const Identity& identity, CUser* user) const {
  for (States::const_iterator item = states_.begin(); item != states_.end(); ++item) {
    const State& state = item->second;
    if (item->first != user && !state.detached && state.phase != kIdle &&
        state.identity.server_group == identity.server_group && state.identity.member_id == identity.member_id)
      return true;
  }
  return false;
}


bool Owner::BeginRecovery(CUser* user) {
  if (!Enabled() || !IsOwnerThread() || !user) return false;
  States::iterator existing = states_.find(user);
  if (existing != states_.end() && (!existing->second.detached || existing->second.projecting)) return false;
  uint64_t uid = 0;
  State state;
  state.owner_pointer = user;
  const uint64_t epoch = NextSequence();
  if (!epoch || !hooks_.ResolveAuthenticatedUid(user, uid) ||
      !hooks_.Capture(user, uid, epoch, state.identity) || !gm_reward_owner::ValidIdentity(state.identity) ||
      OtherOwner(state.identity, user) || !hooks_.Freeze(user, state.identity, true)) return false;
  states_.erase(user);
  states_.insert(std::make_pair(user, state));
  // false queueing is retained and retried; no load publication is permitted.
  (void)SendReward(states_[user], gm_reward_db::kQueryPending);
  return true;
}


bool Owner::BeginJob(CUser* user, const Digest& job, const Digest& request_hash) {
  if (!IsOwnerThread()) return false;
  States::iterator item = states_.find(user);
  if (!Enabled() || !hooks_.IngressOpen() || item == states_.end() || item->second.phase != kIdle || !item->second.load_ready ||
      !Matches(user, item->second) || !Nonzero(job) || !Nonzero(request_hash) ||
      !hooks_.MayStart(user) || OtherOwner(item->second.identity, user) ||
      !hooks_.Freeze(user, item->second.identity, false)) return false;
  State& state = item->second;
  state.recovery = false;
  state.phase = kReadingJob;
  state.completed_revision = 0;
  state.owner_state_loaded = false;
  state.discovery_pending = false;
  (void)SendRead(state, gm_web_job_db::kReadJob, job, Digest(), request_hash);
  return true;
}


bool Owner::SendRead(State& state,
                     uint8_t operation,
                     const Digest& job,
                     const Digest& key,
                     const Digest& hash,
                     uint16_t domain,
                     const Bytes* selectors) {
  const uint64_t nonce = NextSequence();
  if (!nonce)
    return false;
  std::memset(&state.read, 0, sizeof(state.read));
  state.read.magic = gm_web_job_db::kMagic;
  state.read.version = gm_web_job_db::kVersion;
  state.read.operation = operation;
  state.read.identity = gm_reward_db::EncodeIdentity(state.identity);
  state.read.nonce = nonce;
  state.read.domain = domain;
  std::memcpy(state.read.job_key, job.bytes, 32);
  std::memcpy(state.read.entitlement_key, key.bytes, 32);
  std::memcpy(state.read.payload_hash, hash.bytes, 32);
  if (selectors) {
    if (selectors->size() > sizeof(state.read.chunk))
      return false;
    state.read.chunk_size = static_cast<uint16_t>(selectors->size());
    if (!selectors->empty())
      std::memcpy(state.read.chunk, &(*selectors)[0], selectors->size());
  }
  state.read_size = 0;
  state.read_hash = Digest();
  state.bytes.clear();
  state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
  if ((operation == gm_web_job_db::kReadJob || operation == gm_web_job_db::kReadDomain ||
       operation == gm_web_job_db::kReadOwnerState ||
       operation == gm_web_job_db::kReadEntitlementState) &&
      !hooks_.RegisterSnapshotRead(state.owner_pointer, state.read))
    return false;
  return transport_.Read(state.read);
}


bool Owner::QueueDomainRead(CUser* user, uint16_t domain) {
  if (!IsOwnerThread()) return false;
  States::iterator item = states_.find(user);
  if (item == states_.end() || item->second.phase != kBuilding || !Matches(user, item->second) ||
      domain < gm_reward_owner::kWallet || domain > gm_reward_owner::kAccountQuestState ||
      !hooks_.SnapshotReadAllowed(item->second.identity, item->second.request.job_key)) return false;
  State& state = item->second;
  state.phase = kReadingDomain;
  return SendRead(state, gm_web_job_db::kReadDomain, state.request.job_key, Digest(), Digest(), domain);
}


bool Owner::QueueOwnerStateRead(CUser* user) {
  if (!IsOwnerThread() || !hooks_.IngressOpen()) return false;
  States::iterator item = states_.find(user);
  if (item == states_.end() || (item->second.phase != kBuilding && item->second.phase != kBlockedOwnerState) ||
      !Matches(user, item->second) || !hooks_.SnapshotReadAllowed(item->second.identity, item->second.request.job_key)) return false;
  Digest request_hash;
  if (!RequestHash(item->second.request, request_hash)) return false;
  State& state = item->second;
  state.phase = kReadingOwnerState;
  // For op4 entitlement_key means canonical REQUEST hash, not reward key.
  // payload_hash is zero on first block and binds owner facts thereafter.
  return SendRead(state, gm_web_job_db::kReadOwnerState, state.request.job_key, request_hash, Digest());
}


bool Owner::QueueEntitlementStateRead(CUser* user, uint16_t node, const std::string& period, uint8_t node_kind, uint8_t scope) {
  if (!IsOwnerThread() || !hooks_.IngressOpen() || (node_kind != 1u && node_kind != 2u) ||
      (scope != 1u && scope != 2u) || (scope == 2u && node_kind != 1u) ||
      !node || node >= 30000u || period.size() > 128u) return false;
  States::iterator item = states_.find(user);
  if (item == states_.end() || item->second.phase != kBuilding || !Matches(user, item->second) ||
      !hooks_.SnapshotReadAllowed(item->second.identity, item->second.request.job_key)) return false;
  State& state = item->second;
  Digest request_hash, key;
  if (!RequestHash(state.request, request_hash) ||
      !gm_reward_owner::EntitlementKey(state.identity, scope, node_kind, node, period, key)) return false;
  Bytes selectors(request_hash.bytes, request_hash.bytes + 32);
  selectors.push_back(scope); selectors.push_back(node_kind);
  selectors.push_back(static_cast<uint8_t>(period.size())); selectors.push_back(0);
  selectors.insert(selectors.end(), period.begin(), period.end());
  state.phase = kReadingEntitlement;
  return SendRead(state, gm_web_job_db::kReadEntitlementState, state.request.job_key, key, Digest(), node, &selectors);
}


bool Owner::SendReward(State& state, uint8_t operation) {
  std::memset(&state.reward, 0, sizeof(state.reward));
  state.reward.magic = gm_reward_db::kMessageMagic;
  state.reward.version = gm_reward_db::kMessageVersion;
  state.reward.operation = operation;
  state.reward.identity = gm_reward_db::EncodeIdentity(state.identity);
  if (operation != gm_reward_db::kQueryPending) {
    std::memcpy(state.reward.entitlement_key, state.intent.entitlement_key.bytes, 32);
    std::memcpy(state.reward.payload_hash, state.hash.bytes, 32);
  }
  state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
  return transport_.Reward(state.reward, operation == gm_reward_db::kMarkLegacyDrained ||
      operation == gm_reward_db::kReleaseLegacyAfterProjection);
}


bool Owner::StageNext(State& state) {
  const uint32_t offset = state.reward.chunk_offset;
  if (state.bytes.empty() || state.bytes.size() > gm_reward_db::kMaximumPlanBytes || offset >= state.bytes.size()) return false;
  std::memset(state.reward.chunk, 0, sizeof(state.reward.chunk));
  state.reward.payload_size = static_cast<uint32_t>(state.bytes.size());
  const uint32_t remaining = state.reward.payload_size - offset;
  state.reward.chunk_size = static_cast<uint16_t>(remaining < gm_reward_db::kChunkBytes ? remaining : gm_reward_db::kChunkBytes);
  std::memcpy(state.reward.chunk, &state.bytes[offset], state.reward.chunk_size);
  state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
  return transport_.Reward(state.reward, false);
}


bool Owner::Build(CUser* user, State& state) {
  if (state.phase != kBuilding || !Matches(user, state)) return false;
  // During shutdown continue the already-started step/recovery. Never create
  // the next batch step or extend quiescence with another Prepare.
  if (!hooks_.IngressOpen()) return Release(user, state, false);
  if (!state.owner_state_loaded) return QueueOwnerStateRead(user);
  Intent intent;
  state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
  const Result result = hooks_.BuildAuditedStep(user, state.identity, state.request, intent);
  if (state.phase != kBuilding) return result == gm_reward_owner::kRetry;
  if (result == gm_reward_owner::kRetry || result == gm_reward_owner::kFencePending) return false;
  if (result == gm_reward_owner::kNoPending) return hooks_.PublishFinished(user, state.identity, state.request) && Release(user, state, false);
  if (result != gm_reward_owner::kReady) return hooks_.PublishRejected(user, state.identity,
      state.request.job_key, result) && Release(user, state, false);
  if (!gm_reward_owner::SameSession(intent.accepted_identity, state.identity) ||
      intent.job_key != state.request.job_key || intent.pvf_hash != state.request.pvf_hash ||
      intent.rule_hash != state.request.rule_hash || intent.expected_owner_revision != state.owner_revision ||
      (intent.scope != 1u && intent.scope != 2u) || (intent.scope == 2u && intent.node_kind != 1u) ||
      (intent.node_kind != 1u && intent.node_kind != 2u) ||
      gm_reward_owner::Validate(intent) != gm_reward_owner::kReady ||
      !gm_reward_owner::Encode(intent, state.bytes) || !gm_reward_owner::Hash(state.bytes, state.hash))
    return hooks_.PublishRejected(user, state.identity, state.request.job_key, gm_reward_owner::kUnsupported) &&
        Release(user, state, false);
  state.intent = intent;
  if (!hooks_.AcceptFrozenIntent(user, state.identity, state.intent, state.hash))
    return hooks_.PublishRejected(user, state.identity, state.request.job_key, gm_reward_owner::kUnsupported) && Release(user, state, false);
  state.completed_revision = 0;
  state.phase = kStagingIntent;
  // Construct without sending an empty stage frame.
  std::memset(&state.reward, 0, sizeof(state.reward));
  state.reward.magic = gm_reward_db::kMessageMagic;
  state.reward.version = gm_reward_db::kMessageVersion;
  state.reward.operation = gm_reward_db::kStagePreparedIntent;
  state.reward.identity = gm_reward_db::EncodeIdentity(state.identity);
  std::memcpy(state.reward.entitlement_key, intent.entitlement_key.bytes, 32);
  std::memcpy(state.reward.payload_hash, state.hash.bytes, 32);
  return StageNext(state);
}


bool Owner::OnReadReply(CUser* user, const gm_web_job_db::Message& reply) {
  if (!IsOwnerThread())
    return false;
  States::iterator item = states_.find(user);
  if (item == states_.end())
    return false;
  State& state = item->second;
  const gm_web_job_db::Message& request = state.read;
  if (state.phase == kIdle && state.discovery_pending) {
    if (!Matches(user, state) ||
        !gm_web_job_db::ValidMessage(reply, state.identity.routing_user, true) ||
        reply.operation != gm_web_job_db::kDiscoverJob || request.operation != reply.operation ||
        !SameWire(reply.identity, request.identity) || reply.nonce != request.nonce ||
        reply.domain != 0u || reply.chunk_offset != 0u ||
        std::memcmp(reply.entitlement_key, request.entitlement_key, 32))
      return false;
    if (reply.result != gm_reward_owner::kReady + 1u) {
      state.discovery_pending = false;
      if (reply.result == gm_reward_owner::kInvalid + 1u)
        state.discovery_after = Digest();
      return true;
    }
    if (reply.payload_size != 91u || reply.chunk_size != 91u)
      return false;
    Bytes bytes(reply.chunk, reply.chunk + reply.chunk_size);
    Digest hash;
    gm_web_job_db::DiscoveryFacts facts;
    if (!gm_reward_owner::Hash(bytes, hash) || hash != CopyDigest(reply.payload_hash) ||
        !gm_web_job_db::DecodeDiscovery(bytes, facts) ||
        !gm_reward_owner::SameOwner(facts.owner, state.identity) ||
        facts.job_key != CopyDigest(reply.job_key))
      return false;
    state.discovery_pending = false;
    if (facts.found && hooks_.IngressOpen() && hooks_.MayStart(user) &&
        BeginJob(user, facts.job_key, facts.request_hash))
      state.discovery_after = facts.job_key;
    return true;
  }
  const bool reading = state.phase == kReadingJob || state.phase == kReadingIntent ||
                       state.phase == kReadingDomain || state.phase == kReadingOwnerState ||
                       state.phase == kReadingEntitlement;
  const bool recovered_job = state.phase == kReadingIntent && !Nonzero(CopyDigest(request.job_key));
  if (!reading || !Matches(user, state) ||
      !gm_web_job_db::ValidMessage(reply, state.identity.routing_user, true) ||
      !SameWire(reply.identity, request.identity) || reply.operation != request.operation ||
      reply.nonce != request.nonce || reply.chunk_offset != request.chunk_offset ||
      reply.domain != request.domain ||
      std::memcmp(reply.entitlement_key, request.entitlement_key, 32) ||
      (!recovered_job && std::memcmp(reply.job_key, request.job_key, 32)))
    return false;
  if (reply.result != gm_reward_owner::kReady + 1u) {
    const Result result = static_cast<Result>(reply.result - 1u);
    if (state.phase != kReadingJob ||
        CopyDigest(reply.payload_hash) != CopyDigest(request.payload_hash) ||
        (result != gm_reward_owner::kInvalid && result != gm_reward_owner::kUnsupported &&
         result != gm_reward_owner::kIdentityMismatch && result != gm_reward_owner::kConflict))
      return false;
    // This reader performs SELECT only and no stage has been sent. Known
    // rejection is safe to release; unknown/retry/recovery remains frozen.
    const Digest rejected_selector = CopyDigest(request.job_key);
    // Only Conflict is produced AFTER the worker proves complete canonical
    // bytes/hash/ownership and then finds a stale PVF/rule. Missing, foreign
    // and malformed rows do not authorize an audit against that selector.
    if (result == gm_reward_owner::kConflict &&
        !hooks_.PublishRejected(user, state.identity, rejected_selector, result))
      return false;
    if (!Release(user, state, false))
      return false;
    return true;
  }
  const Digest hash = CopyDigest(reply.payload_hash);
  if (!state.read_size) {
    if (request.operation != gm_web_job_db::kReadDomain &&
        request.operation != gm_web_job_db::kReadOwnerState &&
        request.operation != gm_web_job_db::kReadEntitlementState &&
        hash != CopyDigest(request.payload_hash))
      return false;
    state.read_size = reply.payload_size;
    state.read_hash = hash;
    if (recovered_job)
      std::memcpy(state.read.job_key, reply.job_key, 32);
  } else if (state.read_size != reply.payload_size || state.read_hash != hash)
    return false;
  if (state.bytes.size() != reply.chunk_offset ||
      reply.chunk_size > state.read_size - state.bytes.size())
    return false;
  state.bytes.insert(state.bytes.end(), reply.chunk, reply.chunk + reply.chunk_size);
  if (state.bytes.size() != state.read_size) {
    state.read.chunk_offset = static_cast<uint32_t>(state.bytes.size());
    if (request.operation == gm_web_job_db::kReadDomain ||
        request.operation == gm_web_job_db::kReadOwnerState ||
        request.operation == gm_web_job_db::kReadEntitlementState)
      std::memcpy(state.read.payload_hash, state.read_hash.bytes, 32);
    state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
    (void)transport_.Read(state.read);
    return true;
  }
  Digest actual;
  if (!gm_reward_owner::Hash(state.bytes, actual) || actual != state.read_hash)
    return false;
  if (state.phase == kReadingJob) {
    Request job;
    if (!DecodeRequest(state.bytes, job) || job.job_key != CopyDigest(request.job_key) ||
        !SameRequestedOwner(job, state.identity))
      return false;
    state.request = job;
    state.phase = kBuilding;
    (void)Build(user, state);
    return true;
  }
  if (state.phase == kReadingDomain) {
    std::vector<gm_reward_owner::Cell> cells;
    if (!gm_web_job_db::DecodeCells(state.bytes, cells) ||
        !hooks_.SnapshotReadAllowed(state.identity, state.request.job_key) ||
        !hooks_.AcceptSnapshotDomain(user, state.identity, reply.domain, cells))
      return false;
    state.phase = kBuilding;
    return true;
  }
  if (state.phase == kReadingOwnerState) {
    gm_web_job_db::OwnerStateFacts facts;
    if (!gm_web_job_db::DecodeOwnerState(state.bytes, facts) ||
        !gm_reward_owner::SameOwner(facts.owner, state.identity))
      return false;
    if (!facts.CanPrepare()) {
      state.phase = kBlockedOwnerState;
      (void)hooks_.PublishRejected(
          user, state.identity, state.request.job_key, gm_reward_owner::kConflict);
      // Do not import another character's pending intent or release its fence.
      return true;
    }
    if (!hooks_.SnapshotReadAllowed(state.identity, state.request.job_key) ||
        !hooks_.AcceptOwnerState(user, state.identity, facts))
      return false;
    state.owner_revision = facts.character.revision;
    state.owner_state_loaded = true;
    state.phase = kBuilding;
    (void)Build(user, state);
    return true;
  }
  if (state.phase == kReadingEntitlement) {
    gm_web_job_db::EntitlementFacts facts;
    const std::string period(reinterpret_cast<const char*>(request.chunk + 36u),
                             request.chunk_size - 36u);
    if (!gm_web_job_db::DecodeEntitlementState(state.bytes, facts) ||
        !gm_reward_owner::SameOwner(facts.owner, state.identity) ||
        facts.node_id != request.domain || facts.node_kind != request.chunk[33] ||
        facts.scope != request.chunk[32] || facts.period != period ||
        facts.entitlement_key != CopyDigest(request.entitlement_key))
      return false;
    if (facts.state == gm_web_job_db::kEntitlementPrepared ||
        facts.state == gm_web_job_db::kEntitlementCompletedFenced) {
      state.phase = kBlockedOwnerState;
      (void)hooks_.PublishRejected(
          user, state.identity, state.request.job_key, gm_reward_owner::kFencePending);
      return true;
    }
    if (!hooks_.AcceptEntitlementState(user, state.identity, facts))
      return false;
    state.phase = kBuilding;
    return true;
  }
  Intent accepted;
  if (!gm_reward_owner::Decode(state.bytes, accepted) ||
      gm_reward_owner::Validate(accepted) != gm_reward_owner::kReady ||
      !gm_reward_owner::SameOwner(accepted.accepted_identity, state.identity) ||
      accepted.entitlement_key != CopyDigest(reply.entitlement_key) ||
      accepted.job_key != CopyDigest(reply.job_key))
    return false;
  state.intent = accepted;
  state.hash = actual;
  state.phase = kBindingFrozen;
  (void)BindFrozen(user, state);
  return true;
}


bool Owner::BindFrozen(CUser* user, State& state) {
  if (state.phase != kBindingFrozen || !Matches(user, state) ||
      !hooks_.AcceptFrozenIntent(user, state.identity, state.intent, state.hash)) return false;
  state.phase = kInitialDrain;
  return SendReward(state, gm_reward_db::kMarkLegacyDrained);
}


bool Owner::OnRewardReply(CUser* user, const gm_reward_db::Message& reply) {
  if (!IsOwnerThread()) return false;
  States::iterator item = states_.find(user);
  if (item == states_.end()) return false;
  State& state = item->second;
  const gm_reward_db::Message& request = state.reward;
  if (!Matches(user, state) || !gm_reward_db::ValidMessage(reply, state.identity.routing_user, true) ||
      !SameWire(reply.identity, request.identity) || reply.operation != request.operation ||
      reply.payload_size != request.payload_size || reply.chunk_offset != request.chunk_offset ||
      (state.phase != kQuerying && (std::memcmp(reply.entitlement_key, request.entitlement_key, 32) ||
                                  std::memcmp(reply.payload_hash, request.payload_hash, 32)))) return false;
  const Result result = static_cast<Result>(reply.result - 1u);
  if (state.phase == kQuerying && reply.operation == gm_reward_db::kQueryPending) {
    if (result == gm_reward_owner::kNoPending) return Release(user, state, true);
    if (result != gm_reward_owner::kReady) return false;
    state.phase = kReadingIntent;
    (void)SendRead(state, gm_web_job_db::kReadAcceptedIntent, Digest(),
        CopyDigest(reply.entitlement_key), CopyDigest(reply.payload_hash));
    return true;
  }
  if (state.phase == kStagingIntent && reply.operation == gm_reward_db::kStagePreparedIntent) {
    if (result == gm_reward_owner::kRetry || result == gm_reward_owner::kFencePending) {
      // Stage buffers may have been discarded after an uncertain Prepare or
      // worker timeout. Restart the SAME immutable bytes at offset zero.
      state.reward.chunk_offset = 0;
      (void)StageNext(state);
      return true;
    }
    const bool last = request.chunk_offset + request.chunk_size == request.payload_size;
    if (result == gm_reward_owner::kStaging && !last) {
      state.reward.chunk_offset += state.reward.chunk_size;
      (void)StageNext(state);
      return true;
    }
    if (!last || (result != gm_reward_owner::kReady && result != gm_reward_owner::kCompleted)) return false;
    if (result == gm_reward_owner::kCompleted && reply.completed_revision != state.intent.expected_owner_revision + 1u) return false;
    state.phase = kInitialDrain;
    (void)SendReward(state, gm_reward_db::kMarkLegacyDrained);
    return true;
  }
  if (state.phase == kInitialDrain && reply.operation == gm_reward_db::kMarkLegacyDrained) {
    if (result != gm_reward_owner::kReady) return false;
    state.phase = kRolling;
    (void)hooks_.ScheduleDurableOutbox(state.identity, state.intent.entitlement_key, state.hash);
    (void)SendReward(state, gm_reward_db::kRollForward);
    return true;
  }
  if (state.phase == kRolling && reply.operation == gm_reward_db::kRollForward) {
    if (result != gm_reward_owner::kCompleted || reply.completed_revision != state.intent.expected_owner_revision + 1u) return false;
    state.completed_revision = reply.completed_revision;
    state.phase = kRebasing;
    (void)Rebase(user, state);
    return true;
  }
  if (state.phase == kFinalDrain && reply.operation == gm_reward_db::kReleaseLegacyAfterProjection) {
    if (result != gm_reward_owner::kReleased || !state.completed_revision || reply.completed_revision != state.completed_revision) return false;
    state.phase = kPublishing;
    (void)Publish(user, state);
    return true;
  }
  return false;
}


bool Owner::Rebase(CUser* user, State& state) {
  if (!IsOwnerThread() || state.phase != kRebasing || state.projecting ||
      !state.completed_revision || !Matches(user, state)) return false;
  struct ProjectionPermit {
    bool& active;
    explicit ProjectionPermit(bool& value) : active(value) { active = true; }


    ~ProjectionPermit() { active = false; }


  };
  {
    ProjectionPermit permit(state.projecting);
    if (!hooks_.RebaseLiveAndCache(user, state.identity, state.intent, state.hash, state.completed_revision)) return false;
  }
  if (!Matches(user, state)) return false;
  state.phase = kFinalDrain;
  return SendReward(state, gm_reward_db::kReleaseLegacyAfterProjection);
}


bool Owner::Publish(CUser* user, State& state) {
  if (state.phase != kPublishing || !Matches(user, state) || !state.completed_revision ||
      !hooks_.PublishCompleted(user, state.identity, state.intent, state.hash, state.completed_revision, state.recovery)) return false;
  if (state.recovery) {
    state.phase = kQuerying;
    state.bytes.clear();
    return SendReward(state, gm_reward_db::kQueryPending);
  }
  state.phase = kBuilding;
  state.owner_state_loaded = false;
  state.bytes.clear();
  // Each batch step obtains fresh native eligibility/quote/saved baseline.
  return Build(user, state);
}


bool Owner::Release(CUser* user, State& state, bool load) {
  if (!Matches(user, state) || !hooks_.ReleaseFreeze(user, state.identity, load)) return false;
  state.phase = kIdle;
  state.load_ready = true;
  Bytes().swap(state.bytes);
  Request fresh_request;
  Intent fresh_intent;
  std::swap(state.request, fresh_request);
  std::swap(state.intent, fresh_intent);
  state.hash = Digest();
  state.read_size = 0;
  state.completed_revision = 0;
  state.owner_state_loaded = false;
  state.discovery_pending = false;
  return true;
}


void Owner::Tick() {
  if (!IsOwnerThread())
    return;
  for (States::iterator item = states_.begin(); item != states_.end(); ++item) {
    State& state = item->second;
    if (!Matches(item->first, state) || state.retry_after > hooks_.MonotonicMilliseconds())
      continue;
    state.retry_after = hooks_.MonotonicMilliseconds() + 1000u;
    if (state.phase == kIdle) {
      if (!hooks_.IngressOpen() || !hooks_.MayStart(item->first) ||
          OtherOwner(state.identity, item->first))
        continue;
      if (!state.discovery_pending) {
        state.discovery_pending = true;
        (void)SendRead(
            state, gm_web_job_db::kDiscoverJob, Digest(), state.discovery_after, Digest());
      } else
        (void)transport_.Read(state.read);
      continue;
    }
    if (state.phase == kBlockedOwnerState)
      continue;
    if (!hooks_.IngressOpen() && !state.recovery &&
        (state.phase == kReadingJob || state.phase == kReadingDomain ||
         state.phase == kReadingOwnerState || state.phase == kReadingEntitlement))
      continue;
    if (state.phase == kReadingJob || state.phase == kReadingIntent ||
        state.phase == kReadingDomain || state.phase == kReadingOwnerState ||
        state.phase == kReadingEntitlement) {
      if ((state.phase == kReadingJob || state.phase == kReadingDomain ||
           state.phase == kReadingOwnerState || state.phase == kReadingEntitlement) &&
          state.read.chunk_offset == 0u && !hooks_.RegisterSnapshotRead(item->first, state.read))
        continue;
      (void)transport_.Read(state.read);
    } else if (state.phase == kBuilding)
      (void)Build(item->first, state);
    else if (state.phase == kBindingFrozen)
      (void)BindFrozen(item->first, state);
    else if (state.phase == kRebasing)
      (void)Rebase(item->first, state);
    else if (state.phase == kPublishing)
      (void)Publish(item->first, state);
    else if (state.phase != kIdle) {
      if (state.phase == kRolling)
        (void)hooks_.ScheduleDurableOutbox(
            state.identity, state.intent.entitlement_key, state.hash);
      (void)transport_.Reward(state.reward,
                              state.phase == kInitialDrain || state.phase == kFinalDrain);
    }
  }
}


void Owner::Detach(CUser* user) {
  if (!IsOwnerThread()) return;
  States::iterator item = states_.find(user);
  if (item == states_.end() || item->second.detached) return;
  item->second.detached = true;
  item->second.load_ready = false;
  hooks_.Detached(user, item->second.identity);
  // An accepted journal is not cancelled, released or reassigned here.
}


bool Owner::HasPendingUser(int routing_user) const {
  // An external caller must marshal onto DispatchThread, never inspect a
  // concurrently changing sidecar. Conservatively busy when enabled.
  if (!IsOwnerThread()) return Enabled();
  for (States::const_iterator item = states_.begin(); item != states_.end(); ++item)
    if (item->second.identity.routing_user == routing_user && item->second.phase != kIdle) return true;
  return false;
}


bool Owner::CanMutate(CUser* user) const {
  if (!IsOwnerThread()) return false;
  States::const_iterator item = states_.find(user);
  return item != states_.end() && Matches(user, item->second) &&
      ((item->second.phase == kIdle && item->second.load_ready) ||
       (item->second.phase == kRebasing && item->second.projecting && item->second.completed_revision != 0u));
}


bool Owner::CanSaveSnapshot(CUser* user) const {
  if (!IsOwnerThread()) return false;
  States::const_iterator item = states_.find(user);
  // A projection permit never authorizes an old writer/snapshot producer.
  return item != states_.end() && item->second.phase == kIdle && item->second.load_ready && Matches(user, item->second);
}


bool Owner::CanPublishCharacterLoad(CUser* user) const {
  return CanSaveSnapshot(user);
}


uint64_t Owner::Epoch(CUser* user) const {
  if (!IsOwnerThread()) return 0;
  States::const_iterator item = states_.find(user);
  return item == states_.end() || item->second.detached ? 0u : item->second.identity.character_epoch;
}


bool Owner::HasInitialDrainReceipt(CUser* user,
                                   const Identity& identity,
                                   const Digest& key,
                                   const Digest& hash) const {
  if (!IsOwnerThread())
    return false;
  States::const_iterator item = states_.find(user);
  if (item == states_.end())
    return false;
  const State& state = item->second;
  if ((state.phase != kRolling && state.phase != kRebasing && state.phase != kFinalDrain &&
       state.phase != kPublishing) ||
      !Matches(user, state) || !gm_reward_owner::SameSession(identity, state.identity) ||
      state.intent.entitlement_key != key || state.hash != hash)
    return false;
  Bytes bytes;
  Digest actual;
  return gm_reward_owner::Validate(state.intent) == gm_reward_owner::kReady &&
         gm_reward_owner::Encode(state.intent, bytes) && gm_reward_owner::Hash(bytes, actual) &&
         actual == hash;
}


bool Owner::HasCompletedReceipt(CUser* user,
                                const Identity& identity,
                                const Digest& key,
                                const Digest& hash,
                                uint64_t revision) const {
  if (!IsOwnerThread() || !revision)
    return false;
  States::const_iterator item = states_.find(user);
  if (item == states_.end())
    return false;
  const State& state = item->second;
  return (state.phase == kRebasing || state.phase == kFinalDrain || state.phase == kPublishing) &&
         Matches(user, state) && gm_reward_owner::SameSession(identity, state.identity) &&
         state.intent.entitlement_key == key && state.hash == hash &&
         state.completed_revision == revision &&
         state.completed_revision == state.intent.expected_owner_revision + 1u;
}


bool Owner::HasReleasedReceipt(CUser* user,
                               const Identity& identity,
                               const Digest& key,
                               const Digest& hash,
                               uint64_t revision) const {
  if (!HasCompletedReceipt(user, identity, key, hash, revision))
    return false;
  States::const_iterator item = states_.find(user);
  return item != states_.end() && item->second.phase == kPublishing;
}


}  // namespace gm_web_job
