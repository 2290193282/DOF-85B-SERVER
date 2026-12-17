#include "old_data/db/character/gm_web_job/private_raw_load.h"

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/character/gm_web_job/job_reader.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "old_data/db/core/db_mgr.h"

#include <cstring>

namespace gm_web_job_raw {
namespace {

Configuration configuration;
bool configured = false;

bool Nonzero(const uint8_t* bytes, unsigned size) {
  for (unsigned index = 0; index < size; ++index)
    if (bytes[index])
      return true;
  return false;
}


gm_reward_owner::Digest Digest(const uint8_t* bytes) {
  gm_reward_owner::Digest value;
  std::memcpy(value.bytes, bytes, 32);
  return value;
}


bool SectionDomain(uint8_t section, uint16_t domain) {
  using namespace gm_reward_owner;
  switch (section) {
  case 1:
    return domain == kCharacterInfo || domain == kCharacterStat;
  case 2:
    return domain == kWallet;
  case 3:
    return domain == kCharacterQuest;
  case 4:
    return domain == kQuestShop || domain == kOrdinarySkill || domain == kFairPvpSkill ||
           domain == kTitleBook || domain == kAchievement;
  case 5:
    return domain == kAccountQuestState;
  default:
    return false;
  }
}


bool Send(const Message& message, bool legacy_fence) {
  BigStreamPool* pool = GlobalData::big_stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return false;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream)
    return false;
  CStreamGuard guard(stream, true);
  if (!stream->enable_in(sizeof(Message) + 8u))
    return false;
  *guard << static_cast<int>(kSignal);
  *guard << message.identity.routing_user;
  void* body = guard.GetInBufferUntyped(sizeof(message));
  if (!body)
    return false;
  std::memcpy(body, &message, sizeof(message));
  if (legacy_fence)
    return legacy_feature_fence::QueueAfterLegacy(
        static_cast<legacy_feature_fence::FenceKind>(kFenceKind), guard);
  return queues->put(message.result ? MsgQueueMgr::DISPATCH_Q : MsgQueueMgr::FEATURE_DB_Q, guard) ==
         1;
}


gm_reward_owner::Result Read(const Message& request, gm_reward_owner::Bytes& bytes) {
  using namespace gm_reward_owner;
  if (!configured || !configuration.gate || !DBMgr::IsFeatureDBThreadContext())
    return kUnsupported;
  const Identity identity = gm_reward_db::DecodeIdentity(request.identity);
  DBMgr* manager = GlobalData::s_db_mgr;
  if (!manager)
    return kUnsupported;
  MySQL* database =
      manager->GetDBHandle(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(identity.server_group));
  if (!database || !gm_web_job_db::VerifyAuthority(database, identity))
    return kIdentityMismatch;
  if (request.operation == kReadRecoveryOwnerPair) {
    if (!configuration.gate->AuthorizeOwnerPairRead(request, database))
      return kIdentityMismatch;
    gm_web_job_db::OwnerStateFacts facts;
    const Result loaded = gm_web_job_db::ReadOwnerState(database, identity, facts);
    gm_reward_owner::Digest hash;
    if (loaded != kReady)
      return loaded;
    if (!gm_web_job_db::EncodeOwnerState(facts, bytes) || !Hash(bytes, hash))
      return kInvalid;
    if (request.chunk_offset &&
        (hash != Digest(request.snapshot_hash) || bytes.size() != request.payload_size))
      return kConflict;
    return configuration.gate->BindSnapshotHash(request, hash, static_cast<uint32_t>(bytes.size()))
               ? kReady
               : kIdentityMismatch;
  }
  Intent accepted;
  if (!configuration.gate->AuthorizeRead(request, database, accepted))
    return kIdentityMismatch;
  Bytes canonical;
  gm_reward_owner::Digest hash;
  if (!SameOwner(identity, accepted.accepted_identity) ||
      accepted.entitlement_key != Digest(request.entitlement_key) || Validate(accepted) != kReady ||
      !Encode(accepted, canonical) || !Hash(canonical, hash) ||
      hash != Digest(request.accepted_hash))
    return kIdentityMismatch;
  if (request.domain == kAccountQuestState && accepted.scope != 2u)
    return kUnsupported;
  const DomainIntent* affected = 0;
  for (size_t index = 0; index < accepted.domains.size(); ++index)
    if (accepted.domains[index].domain == request.domain)
      affected = &accepted.domains[index];
  if (!affected && !configuration.gate->AllowUnaffectedBaseline(request, accepted))
    return kUnsupported;
  gm_reward_db::MySQLRewardStore store(identity.server_group, configuration.reward);
  std::vector<Cell> cells;
  const Result loaded = store.ReadDomain(identity, request.domain, cells);
  if (loaded != kReady)
    return loaded;
  if (affected && cells != affected->expected && cells != affected->desired)
    return kConflict;
  if (!gm_web_job_db::EncodeCells(cells, bytes) || bytes.empty() || bytes.size() > kMaximumBytes ||
      !Hash(bytes, hash))
    return kInvalid;
  if (request.chunk_offset &&
      (hash != Digest(request.snapshot_hash) || bytes.size() != request.payload_size))
    return kConflict;
  // Bind the first SELECT's complete canonical hash/size. Every continuation
  // must still be authorized against that immutable nonce/token/session.
  return configuration.gate->BindSnapshotHash(request, hash, static_cast<uint32_t>(bytes.size()))
             ? kReady
             : kIdentityMismatch;
}


} // namespace

ReadGate::~ReadGate() {
}


bool ReadGate::AuthorizeOwnerPairRead(const Message&, MySQL*) const {
  return false;
}


bool ReadGate::AllowUnaffectedBaseline(const Message&, const gm_reward_owner::Intent&) const {
  return false;
}


Configuration::Configuration()
    : gate(0), feature_registry_784_verified(false),
      private_main_publication_barrier_verified(false) {
}


bool Configure(const Configuration& input) {
  if (configured || !input.gate || !input.feature_registry_784_verified ||
      !input.private_main_publication_barrier_verified || !input.reward.access)
    return false;
  configuration = input;
  configured = true;
  return true;
}


bool ValidMessage(const Message& message, int user, bool reply) {
  using namespace gm_reward_owner;
  if (message.magic != kMagic || message.version != kVersion ||
      (message.operation != kReadDomain && message.operation != kReadRecoveryOwnerPair) ||
      !message.permit_token || !message.nonce || message.reserved ||
      message.identity.routing_user != user ||
      !ValidIdentity(gm_reward_db::DecodeIdentity(message.identity)) ||
      (message.operation == kReadRecoveryOwnerPair
           ? message.section != 0 || message.domain != 0 || Nonzero(message.entitlement_key, 32) ||
                 Nonzero(message.accepted_hash, 32)
           : !SectionDomain(message.section, message.domain) ||
                 !Nonzero(message.entitlement_key, 32) || !Nonzero(message.accepted_hash, 32)) ||
      message.chunk_offset % kChunkBytes || message.chunk_offset >= kMaximumBytes)
    return false;
  if (!reply) {
    if (message.result || message.chunk_size || Nonzero(message.chunk, kChunkBytes))
      return false;
    return message.chunk_offset == 0u
               ? message.payload_size == 0u && !Nonzero(message.snapshot_hash, 32)
               : message.payload_size > message.chunk_offset &&
                     message.payload_size <= kMaximumBytes && Nonzero(message.snapshot_hash, 32);
  }
  if (message.result < kReady + 1u || message.result > kReleased + 1u)
    return false;
  if (message.result != kReady + 1u)
    return message.chunk_size == 0u && !Nonzero(message.chunk, kChunkBytes);
  if (!message.payload_size || message.payload_size > kMaximumBytes ||
      message.chunk_offset >= message.payload_size || !Nonzero(message.snapshot_hash, 32))
    return false;
  const uint32_t remaining = message.payload_size - message.chunk_offset;
  const uint32_t count = remaining < kChunkBytes ? remaining : kChunkBytes;
  return message.chunk_size == count && !Nonzero(message.chunk + count, kChunkBytes - count);
}


bool Queue(const Message& message) {
  return configured && ValidMessage(message, message.identity.routing_user, false) &&
         Send(message, message.chunk_offset == 0u);
}


bool ValidateRawFenceEnvelope(const uint8_t* bytes, uint32_t size) {
  if (!bytes || size != sizeof(Message) + 8u)
    return false;
  int signal = 0, user = 0;
  Message message;
  std::memcpy(&signal, bytes, 4);
  std::memcpy(&user, bytes + 4, 4);
  std::memcpy(&message, bytes + 8, sizeof(message));
  return signal == kSignal && message.chunk_offset == 0u && ValidMessage(message, user, false);
}


bool RecordRawFenceDrained(const uint8_t* bytes, uint32_t size) {
  if (!configured || !configuration.gate || !ValidateRawFenceEnvelope(bytes, size) ||
      DBMgr::IsFeatureDBThreadContext())
    return false;
  Message message;
  std::memcpy(&message, bytes + 8, sizeof(message));
  return configuration.gate->RecordLegacyDrained(message);
}


Database::Database() : DBDispatcher() {
}


Database::~Database() {
}


bool Database::dispatch(int signal, int user, Stream* stream) {
  Message request;
  if (!DBMgr::IsFeatureDBThreadContext() || signal != kSignal || !stream ||
      stream->length() != sizeof(request) || stream->get_binary(&request, sizeof(request)) != 1 ||
      stream->length() != 0 || !ValidMessage(request, user, false))
    return false;
  Message reply = request;
  gm_reward_owner::Bytes bytes;
  gm_reward_owner::Result result = Read(request, bytes);
  if (result == gm_reward_owner::kReady) {
    gm_reward_owner::Digest hash;
    if (request.chunk_offset >= bytes.size() || !gm_reward_owner::Hash(bytes, hash))
      result = gm_reward_owner::kInvalid;
    else {
      reply.payload_size = static_cast<uint32_t>(bytes.size());
      std::memcpy(reply.snapshot_hash, hash.bytes, 32);
      const uint32_t remaining = reply.payload_size - request.chunk_offset;
      reply.chunk_size = static_cast<uint16_t>(remaining < kChunkBytes ? remaining : kChunkBytes);
      std::memcpy(reply.chunk, &bytes[request.chunk_offset], reply.chunk_size);
    }
  }
  if (result != gm_reward_owner::kReady) {
    reply.chunk_size = 0;
    std::memset(reply.chunk, 0, sizeof(reply.chunk));
  }
  reply.result = static_cast<uint8_t>(result + 1u);
  return ValidMessage(reply, user, true) && Send(reply, false);
}


} // namespace gm_web_job_raw
