#include "old_data/db/character/gm_reward_owner/reward_owner_dispatch.h"

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/db_legacy_feature_fence.h"

#include <cstring>
#include <chrono>
#include <map>
#include <string>

namespace gm_reward_db {
namespace {

Integration integration;
bool configured = false;

struct Staged {
    Identity identity;
    uint32_t size;
    Digest hash;
    Bytes bytes;
    std::vector<bool> received;
    uint64_t last_activity;
};

// Owned solely by FEATURE_DB_Q. Entries are volatile transport buffers; they
// never constitute acceptance. A restart discards them and ingress retries.
std::map<std::string, Staged> stages;

Digest CopyDigest(const uint8_t bytes[32]) {
    Digest out; std::memcpy(out.bytes, bytes, 32u); return out;
}


bool Nonzero(const uint8_t* bytes, size_t size) {
    for (size_t i = 0; i < size; ++i) if (bytes[i]) return true;
    return false;
}


bool Zero(const uint8_t* bytes, size_t size) { return !Nonzero(bytes, size); }


Result Stage(MySQLRewardStore& store, const Message& message) {
    const std::string key(reinterpret_cast<const char*>(message.entitlement_key), 32u);
    const Identity id = DecodeIdentity(message.identity);
    const uint64_t now = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    for (std::map<std::string, Staged>::iterator stale = stages.begin(); stale != stages.end();) {
        if (now - stale->second.last_activity > 120000u) stages.erase(stale++);
        else ++stale;
    }
    std::map<std::string, Staged>::iterator it = stages.find(key);
    if (it != stages.end() && message.chunk_offset == 0u && SameOwner(id, it->second.identity) && !SameSession(id, it->second.identity)) {
        stages.erase(it); it = stages.end();
    }
    if (it == stages.end()) {
        if (stages.size() >= 8u || message.chunk_offset != 0u) return kRetry;
        Staged value; value.identity = id; value.size = message.payload_size;
        value.hash = CopyDigest(message.payload_hash); value.bytes.resize(value.size);
        value.last_activity = now;
        value.received.resize((value.size + kChunkBytes - 1u) / kChunkBytes, false);
        it = stages.insert(std::make_pair(key, value)).first;
    }
    Staged& staged = it->second;
    if (!SameSession(id, staged.identity) || staged.size != message.payload_size ||
        staged.hash != CopyDigest(message.payload_hash)) return kConflict;
    staged.last_activity = now;
    const uint32_t slot = message.chunk_offset / kChunkBytes;
    if (staged.received[slot] && std::memcmp(&staged.bytes[message.chunk_offset], message.chunk, message.chunk_size)) return kConflict;
    std::memcpy(&staged.bytes[message.chunk_offset], message.chunk, message.chunk_size);
    staged.received[slot] = true;
    for (size_t i = 0; i < staged.received.size(); ++i) if (!staged.received[i]) return kStaging;
    Digest actual; Intent intent;
    if (!Hash(staged.bytes, actual) || actual != staged.hash || !Decode(staged.bytes, intent) ||
        !SameSession(intent.accepted_identity, id) || intent.entitlement_key != CopyDigest(message.entitlement_key)) {
        stages.erase(it); return kInvalid;
    }
    const Result validation = Validate(intent);
    if (validation != kReady) { stages.erase(it); return validation; }
    const Result result = store.Prepare(intent, staged.bytes, actual);
    // On an uncertain commit, retries begin at offset zero with the same
    // immutable bytes. The database decides exact replay vs conflict.
    stages.erase(it);
    return result;
}


bool Send(const Message& message, MsgQueueMgr::QUEUE_IDX queue, bool fenced) {
    if (!GlobalData::msgq_mgr() || !GlobalData::s_stream_pool) return false;
    CStreamGuard guard(GlobalData::s_stream_pool->Acquire("gm_reward_owner", 0), true);
    if (!guard.Get()) return false;
    guard << static_cast<int>(kSignal); guard << message.identity.routing_user;
    if (guard.put_binary(const_cast<Message*>(&message), sizeof(message)) != 1) return false;
    return fenced ? legacy_feature_fence::QueueAfterLegacy(
        static_cast<legacy_feature_fence::FenceKind>(kFenceKind), guard) : GlobalData::msgq_mgr()->put(queue, guard) == 1;
}

}  // namespace

Identity DecodeIdentity(const IdentityWire& wire) {
    Identity id; id.authenticated_uid = wire.authenticated_uid; id.member_id = wire.member_id;
    id.character_no = wire.character_no; id.server_group = wire.server_group; id.routing_user = wire.routing_user;
    id.session_increment = wire.session_increment; id.character_unique = wire.character_unique; id.character_epoch = wire.character_epoch;
    return id;
}


IdentityWire EncodeIdentity(const Identity& id) {
    IdentityWire wire; wire.authenticated_uid = id.authenticated_uid; wire.member_id = id.member_id;
    wire.character_no = id.character_no; wire.server_group = id.server_group; wire.routing_user = id.routing_user;
    wire.session_increment = id.session_increment; wire.character_unique = id.character_unique; wire.character_epoch = id.character_epoch;
    return wire;
}


bool ValidMessage(const Message& message, int routed_user, bool reply) {
    if (message.magic != kMessageMagic || message.version != kMessageVersion ||
        message.operation < kStagePreparedIntent || message.operation > kReleaseLegacyAfterProjection || message.reserved ||
        message.identity.routing_user != routed_user || !ValidIdentity(DecodeIdentity(message.identity))) return false;
    const bool zero_query = message.operation == kQueryPending &&
        (!reply || (message.result != kReady + 1u && message.result != kCompleted + 1u));
    if (zero_query) {
        if (!Zero(message.entitlement_key, 32u) || !Zero(message.payload_hash, 32u)) return false;
    } else if (!Nonzero(message.entitlement_key, 32u) || !Nonzero(message.payload_hash, 32u)) return false;
    if (reply) {
        const bool terminal = message.result == kCompleted + 1u || message.result == kReleased + 1u;
        return message.result >= kReady + 1u && message.result <= kReleased + 1u &&
            (terminal ? message.completed_revision != 0u : message.completed_revision == 0u) &&
            message.chunk_size == 0u && Zero(message.chunk, kChunkBytes);
    }
    if (message.result || message.completed_revision) return false;
    if (message.operation == kStagePreparedIntent) {
        if (!message.payload_size || message.payload_size > kMaximumPlanBytes || message.chunk_offset >= message.payload_size ||
            message.chunk_offset % kChunkBytes) return false;
        const uint32_t remaining = message.payload_size - message.chunk_offset;
        const uint32_t expected = remaining < kChunkBytes ? remaining : kChunkBytes;
        return message.chunk_size == expected && Zero(message.chunk + expected, kChunkBytes - expected);
    }
    return message.payload_size == 0u && message.chunk_offset == 0u && message.chunk_size == 0u && Zero(message.chunk, kChunkBytes);
}


bool ValidateFenceEnvelope(const uint8_t* bytes, uint32_t size) {
    if (!bytes || size != sizeof(Message) + 8u) return false;
    int signal = 0, user = 0; Message message;
    std::memcpy(&signal, bytes, 4u); std::memcpy(&user, bytes + 4u, 4u);
    std::memcpy(&message, bytes + 8u, sizeof(message));
    return signal == kSignal && (message.operation == kMarkLegacyDrained ||
        message.operation == kReleaseLegacyAfterProjection) && ValidMessage(message, user, false);
}


bool Configure(const Integration& input) {
    if (configured || !input.access || !input.all_legacy_save_gates_installed ||
        !input.load_and_cache_recovery_gate_installed || !input.myisam_durable_write_policy_verified) return false;
    integration = input; configured = true; return true;
}


bool Queue(const Message& message) {
    return message.operation != kMarkLegacyDrained && message.operation != kReleaseLegacyAfterProjection &&
        ValidMessage(message, message.identity.routing_user, false) && Send(message, MsgQueueMgr::FEATURE_DB_Q, false);
}


bool QueueLegacyFence(const Message& message) {
    return (message.operation == kMarkLegacyDrained || message.operation == kReleaseLegacyAfterProjection) &&
        ValidMessage(message, message.identity.routing_user, false) &&
        Send(message, MsgQueueMgr::FEATURE_DB_Q, true);
}


DB_GmRewardOwner::DB_GmRewardOwner() : DBDispatcher() {}


DB_GmRewardOwner::~DB_GmRewardOwner() {}


bool DB_GmRewardOwner::dispatch(int signal, int user_idx, Stream* stream) {
    Message request;
    if (signal != kSignal || !stream || stream->length() != sizeof(Message) ||
        stream->get_binary(&request, sizeof(request)) != 1 || stream->length() != 0 || !ValidMessage(request, user_idx, false)) return false;
    const Identity id = DecodeIdentity(request.identity); MySQLRewardStore store(id.server_group, integration);
    Result result = kUnsupported; Receipt receipt; Message reply = request;
    if (configured) {
        if (request.operation == kStagePreparedIntent) result = Stage(store, request);
        else if (request.operation == kMarkLegacyDrained || request.operation == kReleaseLegacyAfterProjection) {
            FenceProof proof; proof.current_identity = id; proof.entitlement_key = CopyDigest(request.entitlement_key);
            proof.payload_hash = CopyDigest(request.payload_hash);
            result = request.operation == kMarkLegacyDrained ? store.MarkLegacyDrained(proof) : store.ReleaseAfterProjection(proof);
        } else if (request.operation == kQueryPending) {
            std::vector<Digest> keys;
            result = store.PendingForOwner(id, keys);
            if (result == kReady && keys.empty()) result = kNoPending;
            else if (result == kReady) {
                Intent intent; Digest hash;
                result = store.Load(id, keys[0], intent, hash);
                if (result == kReady || result == kCompleted) {
                    std::memcpy(reply.entitlement_key, keys[0].bytes, 32u); std::memcpy(reply.payload_hash, hash.bytes, 32u);
                    // Discovery is not reward confirmation: even a terminal
                    // fenced journal must run exact recovery before publish.
                    result = kReady;
                }
            }
        } else {
            Intent intent; Digest hash;
            result = store.Load(id, CopyDigest(request.entitlement_key), intent, hash);
            if ((result == kReady || result == kCompleted) && hash != CopyDigest(request.payload_hash)) result = kConflict;
            else if (result == kReady || result == kCompleted) result = Recover(store, id, intent.entitlement_key, receipt);
        }
    }
    if (result == kCompleted || result == kReleased) {
        Intent terminal; Digest hash;
        const Result loaded = store.Load(id, CopyDigest(reply.entitlement_key), terminal, hash);
        if (loaded != kCompleted) result = loaded == kReady ? kConflict : loaded;
        else if (hash != CopyDigest(reply.payload_hash)) result = kConflict;
        else {
            receipt.key = terminal.entitlement_key; receipt.payload_hash = hash;
            receipt.owner_revision = terminal.expected_owner_revision + 1u;
        }
    }
    if (request.operation == kQueryPending && result != kReady && result != kCompleted) {
        std::memset(reply.entitlement_key, 0, sizeof(reply.entitlement_key));
        std::memset(reply.payload_hash, 0, sizeof(reply.payload_hash));
    }
    reply.result = static_cast<uint8_t>(result + 1u);
    reply.chunk_size = 0u; std::memset(reply.chunk, 0, sizeof(reply.chunk));
    reply.completed_revision = result == kCompleted || result == kReleased ? receipt.owner_revision : 0u;
    // A result sent to a reused UID remains harmless: Inter must compare the
    // complete IdentityWire and exact pending key/hash/operation before publish.
    return ValidMessage(reply, user_idx, true) && Send(reply, MsgQueueMgr::DISPATCH_Q, false);
}

}  // namespace gm_reward_db
