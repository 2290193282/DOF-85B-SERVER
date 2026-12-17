#include "old_data/db/character/gm_reward_owner/account_quest_consumer.h"
#include "old_data/db/core/mysql.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

#include <cstdio>
#include <cstring>

namespace gm_account_quest_db {
namespace {

std::string Number(uint64_t n) { char b[32]; std::snprintf(b, sizeof(b), "%llu", static_cast<unsigned long long>(n)); return b; }


std::string Hex(const void* raw, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(raw); const char digits[] = "0123456789abcdef"; std::string s;
    for (size_t i = 0u; i < n; ++i) { s += digits[p[i] >> 4u]; s += digits[p[i] & 15u]; } return s;
}


std::string Literal(const Digest& hash) { return "UNHEX('" + Hex(hash.bytes, 32u) + "')"; }


std::string BinaryLiteral(const Bytes& bytes) { return "UNHEX('" + (bytes.empty() ? std::string() : Hex(&bytes[0], bytes.size())) + "')"; }


bool Sql(MySQL* db, const std::string& query) { return db && query.size() < 24576u && db->set_query("%s", query.c_str()) && db->exec_redacted(); }


bool Columns(MySQL* db, int n) { return db && db->is_valid_col(n - 1) && !db->is_valid_col(n); }


bool Scalar(MySQL* db, const std::string& query, uint64_t& out) {
    unsigned long long value = 0u;
    if (!Sql(db, query) || !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch() || !db->get_ulonglong(0, value)) return false;
    out = value; return true;
}


bool Binary(MySQL* db, int col, Bytes& bytes, unsigned maximum) {
    const int size = db ? db->get_binary_length(col) : -1;
    if (size < 0 || static_cast<unsigned>(size) > maximum || !db->is_valid_data(col)) return false;
    bytes.resize(size); return !size || db->get_binary(col, &bytes[0], size);
}


bool ReadDigest(MySQL* db, int col, Digest& value) { return db && db->get_binary_length(col) == 32 && db->get_binary(col, value.bytes, 32); }


std::string Account(const Identity& id) { return "server_group=" + Number(id.server_group) + " AND m_id=" + Number(id.member_id); }


bool Owns(MySQL* db, const Identity& id) {
    uint64_t count = 0u;
    return ValidIdentity(id) && Scalar(db, "SELECT COUNT(*) FROM charac_info WHERE charac_no=" + Number(id.character_no) +
        " AND m_id=" + Number(id.member_id) + " AND delete_flag=0 AND cn12_creation_ready=1", count) && count == 1u;
}


bool Connection(MySQL* db, uint64_t expected) { uint64_t current = 0u; return Scalar(db, "SELECT CONNECTION_ID()", current) && current == expected; }


class Transaction {
public:
    explicit Transaction(MySQL* db) : db_(db), connection_(0u), active_(false) {}


    bool Begin() {
        unsigned long long connection = 0u, ac = 0u;
        if (!Sql(db_, "SELECT CONNECTION_ID(),@@autocommit") || !Columns(db_, 2) || db_->get_n_rows() != 1 || !db_->fetch() ||
            !db_->get_ulonglong(0, connection) || !connection || !db_->get_ulonglong(1, ac) || ac != 1u) return false;
        connection_ = connection; active_ = Sql(db_, "START TRANSACTION"); return active_ && Stable();
    }


    bool Stable() { return active_ && Connection(db_, connection_); }


    std::string Predicate() const { return "CONNECTION_ID()=" + Number(connection_); }


    bool Dml(const std::string& query) { return query.find(Predicate()) != std::string::npos && Stable() && Sql(db_, query) && Stable(); }


    bool Commit() { if (!Stable()) return false; const bool result = Sql(db_, "COMMIT"); active_ = false; return result && Connection(db_, connection_); }


    ~Transaction() { if (active_ && (!Connection(db_, connection_) || !Sql(db_, "ROLLBACK"))) db_->reset_connection_redacted(); }


private:
    MySQL* db_; uint64_t connection_; bool active_;
};


bool Peer(MySQL* db, const Identity& id, const Gate& gate) {
    if (!Sql(db, "SELECT DATABASE()") || !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch()) return false;
    char schema[65] = {};
    return db->get_str(0, schema, sizeof(schema)) && gate.DatabaseBound(schema, id.server_group);
}


bool Column(MySQL* db, const char* table, const char* column, const char* type, bool is_unsigned, bool nullable = false, unsigned width = 0u) {
    uint64_t n = 0u;
    const std::string query = "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" + std::string(table) +
        "' AND column_name='" + column + "' AND data_type='" + type + "' AND is_nullable='" + (nullable ? "YES" : "NO") + "'" +
        (is_unsigned ? " AND column_type LIKE '%unsigned%'" : "") + (width ? " AND character_maximum_length=" + Number(width) : "");
    return Scalar(db, query, n) && n == 1u;
}


bool Unique(MySQL* db, const char* table, const char* columns) {
    uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='" +
        std::string(table) + "' AND NON_UNIQUE=0 GROUP BY INDEX_NAME HAVING GROUP_CONCAT(COLUMN_NAME ORDER BY SEQ_IN_INDEX)='" +
        columns + "' AND SUM(SUB_PART IS NOT NULL)=0) gm_account_unique", n) && n == 1u;
}


bool ReadImage(MySQL* db, const Identity& id, AccountQuestImage& out, bool lock) {
    AccountQuestImage image;
    if (!Sql(db, "SELECT revision,CAST(created_at AS BINARY),CAST(updated_at AS BINARY) FROM account_quest_owner WHERE " + Account(id) +
        (lock ? " FOR UPDATE" : "")) || !Columns(db, 3) || db->get_n_rows() > 1) return false;
    image.owner_present = db->get_n_rows() == 1;
    if (image.owner_present) {
        unsigned long long revision = 0u;
        if (!db->fetch() || !db->get_ulonglong(0, revision) || !Binary(db, 1, image.owner_created, 19u) || !Binary(db, 2, image.owner_updated, 19u)) return false;
        image.owner_revision = revision;
    }
    if (!Sql(db, "SELECT quest_index,state,trigger_value,revision,last_charac_no,CAST(created_at AS BINARY),CAST(updated_at AS BINARY),"
        "CAST(cleared_at AS BINARY) FROM account_quest_state WHERE " + Account(id) + " ORDER BY quest_index LIMIT 513" + (lock ? " FOR UPDATE" : "")) ||
        !Columns(db, 8) || db->get_n_rows() > 512) return false;
    while (db->fetch()) {
        unsigned long long values[5] = {};
        for (unsigned i = 0u; i < 5u; ++i) if (!db->get_ulonglong(i, values[i])) return false;
        if (values[0] > 0xffffffffu || values[1] > 255u || values[2] > 0xffffffffu || values[4] > 0xffffffffu) return false;
        AccountQuestStateImage state; state.quest = values[0]; state.state = values[1]; state.trigger = values[2];
        state.revision = values[3]; state.last_character = values[4];
        if (!Binary(db, 5, state.created, 19u) || !Binary(db, 6, state.updated, 19u)) return false;
        state.cleared_present = db->is_valid_data(7);
        if (state.cleared_present && !Binary(db, 7, state.cleared, 19u)) return false;
        image.states.push_back(state);
    }
    if (!ValidAccountQuestImage(image)) return false; out = image; return true;
}


bool TwoFences(MySQL* db, const Intent& intent) {
    const Identity& id = intent.accepted_identity; uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" + Number(id.server_group) +
        " AND ((owner_kind=1 AND owner_id=" + Number(id.member_id) + ") OR (owner_kind=2 AND owner_id=" + Number(id.character_no) +
        ")) AND pending_key=" + Literal(intent.entitlement_key), n) && n == 2u;
}


bool LoadStep(MySQL* db, const Digest& key, Intent& out, Digest& hash, bool& released, bool& completed, bool lock) {
    unsigned long long size = 0u, status = 0u, drain = 0u, release = 0u;
    if (!Sql(db, "SELECT payload_hash,payload_size,status,legacy_drained,released FROM cn12_gm_reward_step WHERE entitlement_key=" +
        Literal(key) + (lock ? " FOR UPDATE" : "")) || !Columns(db, 5) || db->get_n_rows() != 1 || !db->fetch() ||
        !ReadDigest(db, 0, hash) || !db->get_ulonglong(1, size) || !size || size > 1048576u || !db->get_ulonglong(2, status) || status > 1u ||
        !db->get_ulonglong(3, drain) || drain > 1u || !db->get_ulonglong(4, release) || release > status) return false;
    if (!Sql(db, "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" + Literal(key) + " ORDER BY ordinal") || !Columns(db, 2) ||
        db->get_n_rows() != static_cast<int>((size + 8191u) / 8192u)) return false;
    Bytes bytes;
    for (uint32_t i = 0u; i < (size + 8191u) / 8192u; ++i) {
        unsigned long long ordinal = 0u; Bytes chunk;
        if (!db->fetch() || !db->get_ulonglong(0, ordinal) || ordinal != i || !Binary(db, 1, chunk, 8192u) ||
            chunk.size() != (size - bytes.size() < 8192u ? size - bytes.size() : 8192u)) return false;
        bytes.insert(bytes.end(), chunk.begin(), chunk.end());
    }
    Digest actual; Intent intent;
    if (!Hash(bytes, actual) || actual != hash || !Decode(bytes, intent) || intent.entitlement_key != key || !ValidateAccountQuestIntent(intent)) return false;
    const Identity& id = intent.accepted_identity; uint64_t n = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE entitlement_key=" + Literal(key) + " AND payload_hash=" + Literal(hash) +
        " AND payload_size=" + Number(bytes.size()) + " AND authenticated_uid=" + Number(id.authenticated_uid) + " AND m_id=" + Number(id.member_id) +
        " AND charac_no=" + Number(id.character_no) + " AND server_group=" + Number(id.server_group) + " AND character_unique=" + Number(id.character_unique) +
        " AND expected_revision=" + Number(intent.expected_owner_revision) + " AND domain_count=" + Number(intent.domains.size()) + " AND mail_count=" +
        Number(intent.mails.size()), n) || n != 1u) return false;
    out = intent; released = release == 1u; completed = status == 1u; return true;
}


bool BoundStep(MySQL* db, const Intent& intent, const Digest& hash, bool& released, bool lock) {
    Intent stored; Digest actual; bool completed = false; Bytes a, b; uint64_t drained = 0u;
    return LoadStep(db, intent.entitlement_key, stored, actual, released, completed, lock) && actual == hash &&
        Encode(intent, a) && Encode(stored, b) && a == b && Scalar(db,
        "SELECT legacy_drained FROM cn12_gm_reward_step WHERE entitlement_key=" + Literal(intent.entitlement_key) +
        " AND payload_hash=" + Literal(hash), drained) && drained == 1u && (released || TwoFences(db, intent));
}


bool ImageHash(const Identity& id, const std::vector<Cell>& cells, Digest& hash) {
    Bytes bytes; const char tag[] = "CN12-GM-ACCOUNT-DOMAIN-IMAGE-V1"; const uint8_t* raw = reinterpret_cast<const uint8_t*>(tag);
    bytes.insert(bytes.end(), raw, raw + sizeof(tag) - 1u);
    const uint64_t fields[] = {id.authenticated_uid, id.member_id, static_cast<uint32_t>(id.server_group)};
    const unsigned lengths[] = {8u, 4u, 4u};
    for (unsigned i = 0u; i < 3u; ++i) for (unsigned n = 0u; n < lengths[i]; ++n) bytes.push_back(static_cast<uint8_t>(fields[i] >> (8u * n)));
    for (size_t i = 0u; i < cells.size(); ++i) {
        bytes.push_back(cells[i].kind);
        for (unsigned n = 0u; n < 8u; ++n) bytes.push_back(static_cast<uint8_t>(cells[i].number >> (8u * n)));
        for (unsigned n = 0u; n < 4u; ++n) bytes.push_back(static_cast<uint8_t>(cells[i].binary.size() >> (8u * n)));
        bytes.insert(bytes.end(), cells[i].binary.begin(), cells[i].binary.end());
    }
    return Hash(bytes, hash);
}


bool NativeReceipt(MySQL* db, const Intent& intent, const Digest& hash) {
    AccountQuestImage before, after; Digest image; uint64_t n = 0u;
    return DecodeAccountQuestImage(intent.domains[0].expected, before) && DecodeAccountQuestImage(intent.domains[0].desired, after) &&
        ImageHash(intent.accepted_identity, intent.domains[0].desired, image) && Scalar(db,
        "SELECT COUNT(*) FROM cn12_gm_account_domain_receipt WHERE entitlement_key=" + Literal(intent.entitlement_key) + " AND payload_hash=" +
        Literal(hash) + " AND authenticated_uid=" + Number(intent.accepted_identity.authenticated_uid) + " AND m_id=" + Number(intent.accepted_identity.member_id) +
        " AND server_group=" + Number(intent.accepted_identity.server_group) + " AND reward_receiver=" + Number(intent.accepted_identity.character_no) +
        " AND quest_index=" + Number(intent.node_id) + " AND native_before_revision=" + Number(before.owner_revision) + " AND native_after_revision=" +
        Number(after.owner_revision) + " AND account_image_hash=" + Literal(image), n) && n == 1u;
}


std::string StatePredicate(const AccountQuestStateImage& state) {
    return "state=" + Number(state.state) + " AND trigger_value=" + Number(state.trigger) + " AND revision=" + Number(state.revision) +
        " AND last_charac_no=" + Number(state.last_character) + " AND CAST(created_at AS BINARY)=" + BinaryLiteral(state.created) +
        " AND CAST(updated_at AS BINARY)=" + BinaryLiteral(state.updated) + " AND " + (state.cleared_present ?
        "CAST(cleared_at AS BINARY)=" + BinaryLiteral(state.cleared) : "cleared_at IS NULL");
}


}  // namespace

Gate::~Gate() {}


bool Gate::DatabaseBound(const std::string&, int) const { return false; }


bool Gate::NativeMutationAndCacheGatesInstalled() const { return false; }


bool Gate::CharacterRewardOwnersReady(const Intent&) const { return false; }


AccountEntitlementStatus::AccountEntitlementStatus() : result(kNoPending), original_reward_receiver(0u), entitlement_key(), payload_hash() {}


bool SchemaReady(MySQL* db) {
    uint64_t n = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN "
        "('account_quest_owner','account_quest_state','account_quest_operation_outbox','cn12_gm_account_domain_receipt') AND ENGINE='InnoDB'", n) || n != 4u ||
        !Unique(db, "account_quest_owner", "server_group,m_id") || !Unique(db, "account_quest_state", "server_group,m_id,quest_index") ||
        !Unique(db, "account_quest_operation_outbox", "server_group,operation_token") || !Unique(db, "cn12_gm_account_domain_receipt", "entitlement_key")) return false;
    const char* native[] = {"account_quest_owner", "account_quest_state", "account_quest_operation_outbox"};
    for (unsigned i = 0u; i < 3u; ++i) if (!Column(db, native[i], "server_group", "tinyint", true) || !Column(db, native[i], "m_id", "int", true)) return false;
    return Column(db, native[0], "revision", "bigint", true) && Column(db, native[0], "created_at", "datetime", false) && Column(db, native[0], "updated_at", "datetime", false) &&
        Column(db, native[1], "quest_index", "int", true) && Column(db, native[1], "state", "tinyint", true) && Column(db, native[1], "trigger_value", "int", true) &&
        Column(db, native[1], "revision", "bigint", true) && Column(db, native[1], "last_charac_no", "int", true) && Column(db, native[1], "created_at", "datetime", false) &&
        Column(db, native[1], "updated_at", "datetime", false) && Column(db, native[1], "cleared_at", "datetime", false, true) &&
        Column(db, native[2], "request_blob", "binary", false, false, 232u) && Column(db, native[2], "result_blob", "binary", false, false, 68u) &&
        Column(db, native[2], "reward_fingerprint", "binary", false, false, 32u) && Column(db, native[2], "session_increment_id", "smallint", true) &&
        Column(db, "cn12_gm_account_domain_receipt", "payload_hash", "binary", false, false, 32u) &&
        Column(db, "cn12_gm_account_domain_receipt", "account_image_hash", "binary", false, false, 32u);
}


Result ReadDomain(MySQL* db, const Identity& id, const Gate& gate, std::vector<Cell>& out) {
    if (!Owns(db, id)) return kIdentityMismatch;
    if (!Peer(db, id, gate) || !SchemaReady(db)) return kUnsupported;
    Transaction transaction(db); if (!transaction.Begin()) return kRetry;
    AccountQuestImage image;
    std::vector<Cell> cells;
    if (!ReadImage(db, id, image, true) || !EncodeAccountQuestImage(image, cells)) return kInvalid;
    if (!transaction.Commit()) return kRetry;
    out = cells; return kReady;
}


Result Preflight(MySQL* db, const Intent& intent, const Gate& gate) {
    if (!ValidateAccountQuestIntent(intent) || !Owns(db, intent.accepted_identity) ||
        !gate.Authorize(intent.accepted_identity, intent.job_key, intent.plan_hash, true)) return kIdentityMismatch;
    if (!Peer(db, intent.accepted_identity, gate) || !SchemaReady(db) || !gate.NativeMutationAndCacheGatesInstalled() ||
        (intent.encoding_version == 3u ? !ValidateCompletionOnlyIntent(intent) : !gate.CharacterRewardOwnersReady(intent))) return kUnsupported;
    return kReady;
}


Result ApplyDomain(MySQL* db, const Intent& intent, const Digest& hash, uint32_t ordinal, const Gate& gate) {
    if (ordinal != 0u || intent.domains.empty() || intent.domains[0].domain != kAccountQuestDomain) return kInvalid;
    const Result preflight = Preflight(db, intent, gate); if (preflight != kReady) return preflight;
    Transaction transaction(db); bool released = false;
    if (!transaction.Begin() || !BoundStep(db, intent, hash, released, true)) return kFencePending;
    if (released) return NativeReceipt(db, intent, hash) ? kReady : kConflict;
    AccountQuestImage actual, expected, desired;
    std::vector<Cell> cells;
    if (!ReadImage(db, intent.accepted_identity, actual, true) || !EncodeAccountQuestImage(actual, cells) ||
        !DecodeAccountQuestImage(intent.domains[0].expected, expected) || !DecodeAccountQuestImage(intent.domains[0].desired, desired)) return kInvalid;
    const Identity& id = intent.accepted_identity;
    if (cells != intent.domains[0].desired) {
        if (cells != intent.domains[0].expected) return kConflict;
        const std::string predicate = Account(id);
        if (!expected.owner_present) {
            if (!transaction.Dml("INSERT INTO account_quest_owner(server_group,m_id,revision,created_at,updated_at) SELECT " + Number(id.server_group) +
                "," + Number(id.member_id) + "," + Number(desired.owner_revision) + "," + BinaryLiteral(desired.owner_created) + "," +
                BinaryLiteral(desired.owner_updated) + " FROM DUAL WHERE " + transaction.Predicate() +
                " AND NOT EXISTS(SELECT 1 FROM account_quest_owner WHERE " + predicate + ")")) return kRetry;
        } else if (!transaction.Dml("UPDATE account_quest_owner SET revision=" + Number(desired.owner_revision) + ",updated_at=" + BinaryLiteral(desired.owner_updated) +
            " WHERE " + predicate + " AND revision=" + Number(expected.owner_revision) + " AND CAST(created_at AS BINARY)=" + BinaryLiteral(expected.owner_created) +
            " AND CAST(updated_at AS BINARY)=" + BinaryLiteral(expected.owner_updated) + " AND " + transaction.Predicate())) return kRetry;
        const AccountQuestStateImage* before = 0; const AccountQuestStateImage* after = 0;
        for (size_t i = 0u; i < expected.states.size(); ++i) if (expected.states[i].quest == intent.node_id) before = &expected.states[i];
        for (size_t i = 0u; i < desired.states.size(); ++i) if (desired.states[i].quest == intent.node_id) after = &desired.states[i];
        if (!after) return kInvalid;
        if (before) {
            if (!transaction.Dml("UPDATE account_quest_state SET state=2,trigger_value=0,revision=" + Number(after->revision) + ",last_charac_no=" +
                Number(after->last_character) + ",updated_at=" + BinaryLiteral(after->updated) + ",cleared_at=" + BinaryLiteral(after->cleared) + " WHERE " +
                predicate + " AND quest_index=" + Number(intent.node_id) + " AND " + StatePredicate(*before) + " AND " + transaction.Predicate())) return kRetry;
        } else if (!transaction.Dml("INSERT INTO account_quest_state(server_group,m_id,quest_index,state,trigger_value,revision,last_charac_no,created_at,updated_at,cleared_at) SELECT " +
            Number(id.server_group) + "," + Number(id.member_id) + "," + Number(intent.node_id) + ",2,0," + Number(after->revision) + "," +
            Number(after->last_character) + "," + BinaryLiteral(after->created) + "," + BinaryLiteral(after->updated) + "," + BinaryLiteral(after->cleared) +
            " FROM DUAL WHERE " + transaction.Predicate() + " AND NOT EXISTS(SELECT 1 FROM account_quest_state WHERE " + predicate +
            " AND quest_index=" + Number(intent.node_id) + ")")) return kRetry;
    }
    if (!ReadImage(db, id, actual, true) || !EncodeAccountQuestImage(actual, cells) || cells != intent.domains[0].desired) return kConflict;
    Digest image_hash;
    if (!ImageHash(id, cells, image_hash) || !transaction.Dml("INSERT IGNORE INTO cn12_gm_account_domain_receipt(entitlement_key,payload_hash,authenticated_uid,m_id,server_group,"
        "reward_receiver,quest_index,native_before_revision,native_after_revision,account_image_hash,confirmed_at) SELECT " + Literal(intent.entitlement_key) + "," +
        Literal(hash) + "," + Number(id.authenticated_uid) + "," + Number(id.member_id) + "," + Number(id.server_group) + "," + Number(id.character_no) + "," +
        Number(intent.node_id) + "," + Number(expected.owner_revision) + "," + Number(desired.owner_revision) + "," + Literal(image_hash) + ",NOW() FROM DUAL WHERE " +
        transaction.Predicate()) || !NativeReceipt(db, intent, hash) || !transaction.Dml("INSERT IGNORE INTO cn12_gm_reward_receipt(entitlement_key,payload_hash,receipt_kind,ordinal,confirmed_at) SELECT " +
        Literal(intent.entitlement_key) + "," + Literal(hash) + ",1,0,NOW() FROM DUAL WHERE " + transaction.Predicate()) || !transaction.Commit()) return kRetry;
    return NativeReceipt(db, intent, hash) ? kReady : kRetry;
}


bool ExactPostimage(MySQL* db, const Intent& intent, const Digest& hash) {
    bool released = false;
    if (!BoundStep(db, intent, hash, released, false) || !NativeReceipt(db, intent, hash)) return false;
    if (released) return true;
    AccountQuestImage image; std::vector<Cell> cells;
    return ReadImage(db, intent.accepted_identity, image, false) && EncodeAccountQuestImage(image, cells) && cells == intent.domains[0].desired;
}


Result ConfirmManifest(MySQL* db, const Identity& current, const EffectIntent& effect, const Gate& gate) {
    AccountQuestRule rule;
    if (!DecodeAccountQuestManifest(effect, rule)) return kInvalid;
    Digest key; if (!EntitlementKey(current, 2u, 1u, rule.quest, "", key)) return kInvalid;
    Intent intent; Digest hash; bool released = false, completed = false;
    if (!LoadStep(db, key, intent, hash, released, completed, false) || !SameAccountOwner(current, intent.accepted_identity) || !Owns(db, current) ||
        !gate.Authorize(current, intent.job_key, intent.plan_hash, true) || !Peer(db, current, gate) || !SchemaReady(db)) return kIdentityMismatch;
    if (intent.encoding_version != 2u || intent.effects.empty()) return kInvalid;
    const EffectIntent& expected = intent.effects[0];
    if (expected.kind != effect.kind || expected.business_key != effect.business_key || expected.payload_hash != effect.payload_hash || expected.payload != effect.payload ||
        expected.owner_projection_hash != effect.owner_projection_hash || expected.owner_projection != effect.owner_projection) return kConflict;
    return ExactPostimage(db, intent, hash) ? kReady : kConflict;
}


Result PriorEntitlement(MySQL* db, const Identity& current, uint32_t quest, const Gate& gate, AccountEntitlementStatus& out) {
    out = AccountEntitlementStatus();
    if (!Owns(db, current)) return kIdentityMismatch;
    if (!Peer(db, current, gate) || !SchemaReady(db)) return kUnsupported;
    Digest key; if (!EntitlementKey(current, 2u, 1u, quest, "", key)) return kInvalid;
    uint64_t count = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE entitlement_key=" + Literal(key), count)) return kRetry;
    if (!count) return kNoPending;
    Intent intent; Digest hash; bool released = false, completed = false;
    if (!LoadStep(db, key, intent, hash, released, completed, false) || !SameAccountOwner(current, intent.accepted_identity) ||
        !gate.Authorize(current, intent.job_key, intent.plan_hash, true)) return kIdentityMismatch;
    out.entitlement_key = key; out.payload_hash = hash; out.original_reward_receiver = intent.accepted_identity.character_no;
    if (!completed) { out.result = kFencePending; return kFencePending; }
    if (!NativeReceipt(db, intent, hash)) return kConflict;
    for (unsigned kind = 1u; kind <= 3u; ++kind) {
        const size_t expected = kind == 1u ? intent.domains.size() : kind == 2u ? intent.mails.size() : intent.effects.size();
        if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE entitlement_key=" + Literal(key) + " AND payload_hash=" + Literal(hash) +
            " AND receipt_kind=" + Number(kind), count) || count != expected) return kConflict;
    }
    out.result = kCompleted; return kCompleted; // no recipient-domain replay on another character
}


bool LegacyAccountMutationAllowed(MySQL* db, int group, uint32_t member) {
    if (group < 0 || group >= 18 || !member) return false;
    uint64_t count = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" + Number(group) + " AND owner_kind=1 AND owner_id=" +
        Number(member) + " AND pending_key IS NOT NULL", count) && !count;
}


}  // namespace gm_account_quest_db
