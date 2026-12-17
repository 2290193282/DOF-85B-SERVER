#include "old_game/progression/quest/gm_reward_owner/gm_exp_gage_consumer.h"

#ifndef GM_EXP_GAGE_CONSUMER_TEST
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_types.h"
#else
class MySQL;
extern MySQL* GmExpGageConsumerTestDatabase(int);
#endif
#include "old_data/db/core/mysql.h"
#include "db_max_level_exp_gage.h"

#include <climits>
#include <cstdio>
#include <cstring>

namespace gm_exp_gage_consumer {
namespace {

std::string Number(uint64_t value) {
    char bytes[32]; std::snprintf(bytes, sizeof(bytes), "%llu", static_cast<unsigned long long>(value)); return bytes;
}


std::string Hex(const uint8_t* bytes, size_t size) {
    std::string value = "X'"; const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) { value += digits[bytes[i] >> 4u]; value += digits[bytes[i] & 15u]; }
    return value + "'";
}


bool Sql(MySQL* db, const std::string& query, int columns) {
    return db && query.size() < 24000u && db->set_query("%s", query.c_str()) && db->exec_redacted() &&
        db->is_valid_col(columns - 1) && !db->is_valid_col(columns);
}


bool ReadNumber(MySQL* db, int column, uint64_t& value) {
    unsigned long long output = 0u;
    if (!db || !db->is_valid_data(column) || !db->get_ulonglong(column, output)) return false;
    value = output; return true;
}


bool ReadHash(MySQL* db, int column, Digest& value) {
    return db && db->get_binary_length(column) == 32 && db->get_binary(column, value.bytes, 32);
}


bool SameEffect(const EffectIntent& a, const EffectIntent& b) {
    return a.kind == b.kind && a.business_key == b.business_key && a.payload_hash == b.payload_hash && a.payload == b.payload &&
        a.owner_projection_hash == b.owner_projection_hash && a.owner_projection == b.owner_projection;
}


bool ContainsEffect(const Intent& intent, const EffectIntent& effect) {
    for (size_t i = 0; i < intent.effects.size(); ++i) if (SameEffect(intent.effects[i], effect)) return true;
    return false;
}


MySQL* Database(int group) {
#ifdef GM_EXP_GAGE_CONSUMER_TEST
    return GmExpGageConsumerTestDatabase(group);
#else
    if (!GlobalData::s_db_mgr || group < 0 || group >= 18) return 0;
    // This native2 lookup is formally remapped to the FeatureDB worker's
    // connection. Never borrow the legacy worker with GetDBHandleExact.
    return GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(2), static_cast<ENUM_SERVER_GROUP>(group));
#endif
}


bool Request(const Identity& identity, const EffectIntent& effect, max_level_exp_gage_db::Message& message,
             GmExpGageCompanion& companion, ExpEffectPayload& payload) {
    if (!ValidIdentity(identity) || !DecodeExpEffect(effect, payload) || !DecodeGageCompanion(effect, companion) ||
        effect.kind != kExpGageCredit || payload.authenticated_uid != identity.authenticated_uid ||
        payload.member_id != identity.member_id || payload.character_no != identity.character_no ||
        payload.server_group != identity.server_group || payload.after_level != 85u ||
        !payload.cap_experience || payload.cap_experience > INT_MAX) return false;
    std::memset(&message, 0, sizeof(message)); message.magic = max_level_exp_gage_db::kMagic;
    message.version = max_level_exp_gage_db::kVersion; message.operation = max_level_exp_gage_db::kGain;
    message.code = max_level_exp_gage_db::kOk; message.user_idx = identity.routing_user;
    message.server_group = identity.server_group; message.unique_id = identity.character_unique;
    message.account_id = identity.member_id; message.character_id = identity.character_no;
    message.session_token = identity.character_epoch;
    std::memcpy(&message.request_token, effect.business_key.bytes + 16u, 8u);
    if (!message.request_token) message.request_token = 1u;
    std::memcpy(message.source_token, companion.source_token, 16u); message.delta = companion.raw_delta;
    return max_level_exp_gage_db::HeaderValid(message);
}


Result LoadJournal(MySQL* db, const Identity& authority, const EffectIntent& effect, Intent& intent, Digest& hash, unsigned& status) {
    const std::string owner = "s.authenticated_uid=" + Number(authority.authenticated_uid) + " AND s.m_id=" + Number(authority.member_id) +
        " AND s.charac_no=" + Number(authority.character_no) + " AND s.server_group=" + Number(authority.server_group);
    if (!Sql(db, "SELECT s.entitlement_key,s.payload_hash,s.payload_size,s.status,s.legacy_drained FROM cn12_gm_reward_effect e "
            "JOIN cn12_gm_reward_step s ON s.entitlement_key=e.entitlement_key WHERE " + owner +
            " AND e.effect_kind=1 AND e.business_key=" + Hex(effect.business_key.bytes, 32u) +
            " AND e.payload_hash=" + Hex(effect.payload_hash.bytes, 32u) + " AND e.owner_projection_hash=" +
            Hex(effect.owner_projection_hash.bytes, 32u) + " LIMIT 2", 5) || db->get_n_rows() != 1 || !db->fetch()) return kRetry;
    Digest key; uint64_t size = 0u, raw_status = 0u, drained = 0u;
    if (!ReadHash(db, 0, key) || !ReadHash(db, 1, hash) || !ReadNumber(db, 2, size) || !size || size > 1048576u ||
        !ReadNumber(db, 3, raw_status) || raw_status > 1u || !ReadNumber(db, 4, drained) || drained != 1u) return kConflict;
    status = raw_status;
    if (!Sql(db, "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" + Hex(key.bytes, 32u) + " ORDER BY ordinal", 2) ||
        db->get_n_rows() != static_cast<int>((size + 8191u) / 8192u)) return kRetry;
    Bytes bytes;
    for (uint64_t ordinal = 0u; bytes.size() < size; ++ordinal) {
        uint64_t actual = 0u;
        if (!db->fetch() || !ReadNumber(db, 0, actual) || actual != ordinal) return kConflict;
        const int length = db->get_binary_length(1);
        const size_t expected = size - bytes.size() > 8192u ? 8192u : size - bytes.size();
        if (length != static_cast<int>(expected)) return kConflict;
        Bytes chunk(expected); if (!db->get_binary(1, &chunk[0], length)) return kRetry;
        bytes.insert(bytes.end(), chunk.begin(), chunk.end());
    }
    Digest actual_hash;
    if (!Hash(bytes, actual_hash) || actual_hash != hash || !Decode(bytes, intent) || Validate(intent) != kReady ||
        intent.entitlement_key != key || !SameOwner(authority, intent.accepted_identity) ||
        !ValidExpEffectOwner(intent, effect) || !ContainsEffect(intent, effect)) return kConflict;
    if (!Sql(db, "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE entitlement_key=" + Hex(key.bytes, 32u) +
            " AND payload_hash=" + Hex(hash.bytes, 32u) + " AND receipt_kind=1 AND ordinal<" + Number(intent.domains.size()), 1) ||
        db->get_n_rows() != 1 || !db->fetch()) return kRetry;
    uint64_t receipts = 0u;
    if (!ReadNumber(db, 0, receipts) || receipts != intent.domains.size()) return kFencePending;
    return kReady;
}


Result MapCode(unsigned code) {
    if (code == max_level_exp_gage_db::kOk) return kReady;
    if (code == max_level_exp_gage_db::kConflict) return kConflict;
    if (code == max_level_exp_gage_db::kUnavailable) return kIdentityMismatch;
    return kRetry;
}

}  // namespace

Result Preflight(const Intent& intent, const EffectIntent& effect) {
    if (Validate(intent) != kReady || !ContainsEffect(intent, effect) || !ValidExpEffectOwner(intent, effect)) return kInvalid;
    max_level_exp_gage_db::Message request; GmExpGageCompanion companion; ExpEffectPayload payload;
    if (!Request(intent.accepted_identity, effect, request, companion, payload)) return kInvalid;
    MySQL* db = Database(intent.accepted_identity.server_group);
    if (!db) return kRetry;
    return MapCode(max_level_exp_gage_db::PreflightPinnedGain(db, request, companion, payload.before_level));
}


Result Confirmed(const Identity& authority, const EffectIntent& effect) {
    if (!ValidIdentity(authority)) return kIdentityMismatch;
    max_level_exp_gage_db::Message request; GmExpGageCompanion companion; ExpEffectPayload payload;
    if (!Request(authority, effect, request, companion, payload)) return kInvalid;
    MySQL* db = Database(authority.server_group); if (!db) return kRetry;
    Intent intent; Digest journal_hash; unsigned status = 0u;
    const Result loaded = LoadJournal(db, authority, effect, intent, journal_hash, status);
    if (loaded != kReady) return loaded;
    if (max_level_exp_gage_db::ExactPinnedGainReceipt(db, request, companion)) return kReady;
    if (status == 1u) return kConflict;
    if (!Sql(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" + Number(authority.server_group) +
            " AND pending_key=" + Hex(intent.entitlement_key.bytes, 32u) +
            " AND ((owner_kind=1 AND owner_id=" + Number(authority.member_id) + ") OR (owner_kind=2 AND owner_id=" +
            Number(authority.character_no) + "))", 1) || db->get_n_rows() != 1 || !db->fetch()) return kRetry;
    uint64_t fences = 0u; if (!ReadNumber(db, 0, fences) || fences != 2u) return kFencePending;
    if (!max_level_exp_gage_db::ProcessPinnedGain(db, request, companion)) return kRetry;
    const Result result = MapCode(request.code);
    if (result != kReady) return result;
    return max_level_exp_gage_db::ExactPinnedGainReceipt(db, request, companion) ? kReady : kRetry;
}

}  // namespace gm_exp_gage_consumer
