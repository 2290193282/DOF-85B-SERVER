#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"
#include "old_data/db/core/mysql.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

#include <cstdio>
#include <cstring>

namespace gm_achievement_db {
namespace {

std::string Number(uint64_t n) {
    char b[32]; std::snprintf(b, sizeof(b), "%llu", static_cast<unsigned long long>(n)); return b;
}


std::string Hex(const void* raw, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(raw); const char digits[] = "0123456789abcdef";
    std::string out; out.reserve(2u * n);
    for (size_t i = 0u; i < n; ++i) { out += digits[p[i] >> 4u]; out += digits[p[i] & 15u]; }
    return out;
}


std::string Literal(const Digest& d) { return "UNHEX('" + Hex(d.bytes, 32u) + "')"; }


bool Sql(MySQL* db, const std::string& s) {
    return db && s.size() < 24576u && db->set_query("%s", s.c_str()) && db->exec_redacted();
}


bool Columns(MySQL* db, int n) { return db && db->is_valid_col(n - 1) && !db->is_valid_col(n); }


bool Scalar(MySQL* db, const std::string& s, uint64_t& out) {
    unsigned long long n = 0u;
    if (!Sql(db, s) || !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch() || !db->get_ulonglong(0, n)) return false;
    out = n; return true;
}


bool Binary(MySQL* db, int col, Bytes& out, size_t maximum) {
    const int size = db ? db->get_binary_length(col) : -1;
    if (size < 0 || static_cast<size_t>(size) > maximum || !db->is_valid_data(col)) return false;
    out.resize(size); return !size || db->get_binary(col, &out[0], size);
}


bool DigestColumn(MySQL* db, int col, Digest& out) {
    return db && db->get_binary_length(col) == 32 && db->get_binary(col, out.bytes, 32);
}


bool Connection(MySQL* db, uint64_t expected) {
    uint64_t actual = 0u; return Scalar(db, "SELECT CONNECTION_ID()", actual) && actual == expected;
}


class Transaction {
public:
    explicit Transaction(MySQL* db) : db_(db), connection_(0u), open_(false) {}


    bool Begin() {
        unsigned long long id = 0u, ac = 0u;
        if (!Sql(db_, "SELECT CONNECTION_ID(),@@autocommit") || !Columns(db_, 2) || db_->get_n_rows() != 1 || !db_->fetch() ||
            !db_->get_ulonglong(0, id) || !db_->get_ulonglong(1, ac) || !id || ac != 1u) return false;
        connection_ = id; open_ = Sql(db_, "START TRANSACTION"); return open_ && Stable();
    }


    std::string Predicate() const { return "CONNECTION_ID()=" + Number(connection_); }


    bool Stable() { return open_ && Connection(db_, connection_); }


    bool Dml(const std::string& sql) {
        return sql.find(Predicate()) != std::string::npos && Stable() && Sql(db_, sql) && Stable();
    }


    bool Bind(const std::string& name, const Bytes& value) {
        if (!Dml("SET " + name + "=IF(" + Predicate() + ",UNHEX(''),NULL)")) return false;
        for (size_t offset = 0u; offset < value.size(); offset += 4096u) {
            const size_t n = value.size() - offset < 4096u ? value.size() - offset : 4096u;
            if (!Dml("SET " + name + "=IF(" + Predicate() + ",CONCAT(" + name + ",UNHEX('" + Hex(&value[offset], n) + "')),NULL)")) return false;
        }
        return true;
    }


    bool Commit() {
        if (!Stable()) return false;
        const bool result = Sql(db_, "COMMIT"); open_ = false; return result && Connection(db_, connection_);
    }


    ~Transaction() { if (open_ && (!Connection(db_, connection_) || !Sql(db_, "ROLLBACK"))) db_->reset_connection_redacted(); }


private:
    MySQL* db_; uint64_t connection_; bool open_;
};


std::string OwnerPredicate(const Identity& id) {
    return "authenticated_uid=" + Number(id.authenticated_uid) + " AND m_id=" + Number(id.member_id) +
        " AND charac_no=" + Number(id.character_no) + " AND server_group=" + Number(id.server_group);
}


bool Owns(MySQL* db, const Identity& id) {
    uint64_t n = 0u;
    return ValidIdentity(id) && Scalar(db, "SELECT COUNT(*) FROM charac_info WHERE charac_no=" + Number(id.character_no) +
        " AND m_id=" + Number(id.member_id) + " AND delete_flag=0 AND cn12_creation_ready=1", n) && n == 1u;
}


bool TwoFences(MySQL* db, const Intent& intent) {
    const Identity& id = intent.accepted_identity; uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" + Number(id.server_group) +
        " AND ((owner_kind=1 AND owner_id=" + Number(id.member_id) + ") OR (owner_kind=2 AND owner_id=" +
        Number(id.character_no) + ")) AND pending_key=" + Literal(intent.entitlement_key), n) && n == 2u;
}


bool LoadStep(MySQL* db, const Digest& key, Intent& out, Digest& hash, bool& released, bool lock) {
    unsigned long long size = 0u, status = 0u, drained = 0u, raw_released = 0u;
    if (!Sql(db, "SELECT payload_hash,payload_size,status,legacy_drained,released FROM cn12_gm_reward_step WHERE entitlement_key=" +
        Literal(key) + (lock ? " FOR UPDATE" : "")) || !Columns(db, 5) || db->get_n_rows() != 1 || !db->fetch() ||
        !DigestColumn(db, 0, hash) || !db->get_ulonglong(1, size) || !size || size > 1048576u ||
        !db->get_ulonglong(2, status) || status > 1u || !db->get_ulonglong(3, drained) || drained != 1u ||
        !db->get_ulonglong(4, raw_released) || raw_released > 1u || (raw_released && status != 1u)) return false;
    if (!Sql(db, "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" + Literal(key) + " ORDER BY ordinal") || !Columns(db, 2)) return false;
    const unsigned count = static_cast<unsigned>((size + 8191u) / 8192u);
    if (db->get_n_rows() != static_cast<int>(count)) return false;
    Bytes bytes; bytes.reserve(size);
    for (unsigned i = 0u; i < count; ++i) {
        unsigned long long ordinal = 0u; Bytes chunk;
        if (!db->fetch() || !db->get_ulonglong(0, ordinal) || ordinal != i || !Binary(db, 1, chunk, 8192u) ||
            chunk.size() != (size - bytes.size() < 8192u ? size - bytes.size() : 8192u)) return false;
        bytes.insert(bytes.end(), chunk.begin(), chunk.end());
    }
    Digest actual; Intent intent;
    if (!Hash(bytes, actual) || actual != hash || !Decode(bytes, intent) || intent.entitlement_key != key || !ValidateAchievementIntent(intent)) return false;
    uint64_t n = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE entitlement_key=" + Literal(key) + " AND " +
        OwnerPredicate(intent.accepted_identity) + " AND character_unique=" + Number(intent.accepted_identity.character_unique) +
        " AND payload_hash=" + Literal(hash) + " AND payload_size=" + Number(bytes.size()) + " AND domain_count=" +
        Number(intent.domains.size()) + " AND mail_count=" + Number(intent.mails.size()), n) || n != 1u) return false;
    released = raw_released == 1u; out = intent; return true;
}


bool BoundStep(MySQL* db, const Intent& intent, const Digest& hash, bool& released, bool lock) {
    Intent stored; Digest actual; Bytes left, right;
    return LoadStep(db, intent.entitlement_key, stored, actual, released, lock) && actual == hash &&
        Encode(intent, left) && Encode(stored, right) && left == right && Owns(db, intent.accepted_identity) &&
        (released || TwoFences(db, intent));
}


bool Receipt(MySQL* db, const Intent& intent, const Digest& hash, unsigned kind, unsigned ordinal) {
    uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE entitlement_key=" + Literal(intent.entitlement_key) +
        " AND payload_hash=" + Literal(hash) + " AND receipt_kind=" + Number(kind) + " AND ordinal=" + Number(ordinal), n) && n == 1u;
}


bool ColumnShape(MySQL* db, const char* table, const char* column, const char* type, unsigned length = 0u) {
    uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" +
        std::string(table) + "' AND column_name='" + column + "' AND data_type='" + type +
        (length ? "' AND character_maximum_length=" + Number(length) : "'") + " AND is_nullable='NO'", n) && n == 1u;
}


bool Unique(MySQL* db, const char* table, const char* columns) {
    uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='" +
        std::string(table) + "' AND NON_UNIQUE=0 GROUP BY INDEX_NAME HAVING GROUP_CONCAT(COLUMN_NAME ORDER BY SEQ_IN_INDEX)='" +
        columns + "' AND SUM(SUB_PART IS NOT NULL)=0) gm_achievement_unique", n) && n == 1u;
}


bool CompletionSchemaReady(MySQL* db) {
    uint64_t n = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name='charac_achievement' AND ENGINE='MyISAM'", n) && n == 1u &&
        Scalar(db, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='charac_achievement' AND column_name='charac_no' "
        "AND data_type='int' AND column_type LIKE '%unsigned%' AND is_nullable='NO'", n) && n == 1u &&
        ColumnShape(db, "charac_achievement", "achievement", "blob") && ColumnShape(db, "charac_achievement", "last_update_time", "datetime") &&
        Unique(db, "charac_achievement", "charac_no") &&
        Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN "
        "('cn12_gm_reward_step','cn12_gm_reward_chunk','cn12_gm_reward_owner','cn12_gm_reward_receipt') AND ENGINE='InnoDB'", n) && n == 4u;
}


bool BusinessMailRow(MySQL* db, const Intent& intent, const EffectIntent& effect) {
    uint32_t node = 0u; int category = 0, start = 0, end = 0; Bytes request; uint8_t token[16];
    if (!DecodeAchievementMail(intent.accepted_identity, effect, node, category, start, end, request, token)) return false;
    if (!Sql(db, "SELECT entitlement_key,delivery_token,payload_hash,request_payload FROM cn12_gm_reward_business_mail WHERE business_key=" +
        Literal(effect.business_key) + " AND " + OwnerPredicate(intent.accepted_identity) + " AND effect_kind=" + Number(effect.kind)) ||
        !Columns(db, 4) || db->get_n_rows() != 1 || !db->fetch()) return false;
    Digest step, payload; Bytes actual_token, actual_request;
    return DigestColumn(db, 0, step) && step == intent.entitlement_key && Binary(db, 1, actual_token, 16u) && actual_token.size() == 16u &&
        !std::memcmp(&actual_token[0], token, 16u) && DigestColumn(db, 2, payload) && payload == effect.owner_projection_hash &&
        Binary(db, 3, actual_request, 364u) && actual_request == request;
}


bool AssetsRegistered(MySQL* db, const Intent& intent) {
    for (size_t i = 1u; i < intent.effects.size(); ++i) if (!BusinessMailRow(db, intent, intent.effects[i])) return false;
    return true;
}


bool CompareWrite(MySQL* db, const Identity& id, const DomainIntent& row, Transaction& transaction) {
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!DescribeAchievementDomain(row.domain, table, handle, columns) || handle != 2u) return false;
    std::string expected, desired, names, values;
    for (size_t c = 0u; c < columns.size(); ++c) {
        const std::string after = "@gm_achievement_after_" + Number(c), before = "@gm_achievement_before_" + Number(c);
        if (!transaction.Bind(after, row.desired[c + 1u].binary) ||
            (row.expected[0].number && !transaction.Bind(before, row.expected[c + 1u].binary))) return false;
        if (c) { expected += " AND "; desired += ","; names += ","; values += ","; }
        expected += "CAST(" + columns[c] + " AS BINARY)=" + before;
        desired += columns[c] + "=" + after; names += columns[c]; values += after;
    }
    const std::string owner = "charac_no=" + Number(id.character_no);
    const std::string sql = row.expected[0].number ? "UPDATE " + std::string(table) + " SET " + desired + " WHERE " +
        owner + " AND " + expected + " AND " + transaction.Predicate() :
        "INSERT INTO " + std::string(table) + "(charac_no," + names + ") SELECT " + Number(id.character_no) + "," + values +
        " FROM DUAL WHERE " + transaction.Predicate() + " AND NOT EXISTS(SELECT 1 FROM " + table + " WHERE " + owner + ")";
    return transaction.Dml(sql);
}


bool GuidProof(const Identity& id, const Digest& key, const Digest& item, const Bytes& guid, Digest& proof) {
    if (guid.size() != 10u) return false;
    Bytes bytes; const char tag[] = "CN12-GM-NATIVE-GUID-RESERVATION-V1";
    bytes.insert(bytes.end(), tag, tag + sizeof(tag) - 1u);
    const uint64_t fields[] = {id.authenticated_uid, id.member_id, id.character_no, static_cast<uint32_t>(id.server_group)};
    const unsigned lengths[] = {8u, 4u, 4u, 4u};
    for (unsigned f = 0u; f < 4u; ++f) for (unsigned n = 0u; n < lengths[f]; ++n) bytes.push_back(static_cast<uint8_t>(fields[f] >> (8u * n)));
    bytes.insert(bytes.end(), key.bytes, key.bytes + 32u); bytes.insert(bytes.end(), item.bytes, item.bytes + 32u);
    bytes.insert(bytes.end(), guid.begin(), guid.end()); return Hash(bytes, proof);
}


}  // namespace

Gate::~Gate() {}


bool Gate::PreflightNativeMail(const Identity&, const Bytes&) const { return false; }


bool Gate::AuthorizeGuid(const Identity&, const Digest&, const Digest&, const Bytes&) const { return false; }


bool SchemaReady(MySQL* db) {
    uint64_t n = 0u;
    const char* titles[] = {"general_section", "specific_section", "despair", "event"};
    for (unsigned i = 0u; i < 4u; ++i) if (!ColumnShape(db, "charac_titlebook", titles[i], "blob")) return false;
    return Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN "
        "('charac_titlebook','charac_achievement') AND ENGINE='MyISAM'", n) && n == 2u &&
        Scalar(db, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name IN "
        "('charac_titlebook','charac_achievement') AND column_name='charac_no' AND data_type='int' AND column_type LIKE '%unsigned%' "
        "AND is_nullable='NO'", n) && n == 2u &&
        ColumnShape(db, "charac_achievement", "achievement", "blob") && ColumnShape(db, "charac_achievement", "last_update_time", "datetime") &&
        Unique(db, "charac_titlebook", "charac_no") && Unique(db, "charac_achievement", "charac_no") &&
        Unique(db, "cn12_gm_reward_business_mail", "business_key") && Unique(db, "cn12_gm_reward_business_mail", "charac_no,delivery_token") &&
        Unique(db, "cn12_gm_reward_item_identity", "business_key") && Unique(db, "cn12_gm_reward_item_identity", "native_guid") &&
        ColumnShape(db, "cn12_gm_reward_business_mail", "business_key", "binary", 32u) &&
        ColumnShape(db, "cn12_gm_reward_business_mail", "delivery_token", "binary", 16u) &&
        ColumnShape(db, "cn12_gm_reward_business_mail", "payload_hash", "binary", 32u) &&
        ColumnShape(db, "cn12_gm_reward_business_mail", "request_payload", "blob") &&
        ColumnShape(db, "cn12_gm_reward_item_identity", "native_guid", "binary", 10u) &&
        ColumnShape(db, "cn12_gm_reward_item_identity", "proof_hash", "binary", 32u) &&
        Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN "
        "('cn12_gm_reward_step','cn12_gm_reward_chunk','cn12_gm_reward_owner','cn12_gm_reward_receipt','cn12_gm_reward_effect',"
        "'cn12_gm_reward_business_mail','cn12_gm_reward_item_identity') AND ENGINE='InnoDB'", n) && n == 7u;
}


Result ReadDomain(MySQL* db, const Identity& id, uint16_t domain, std::vector<Cell>& out) {
    if (!Owns(db, id)) return kIdentityMismatch;
    if (domain == kAchievementDomain && !CompletionSchemaReady(db)) return kUnsupported;
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!DescribeAchievementDomain(domain, table, handle, columns) || handle != 2u) return kUnsupported;
    std::string select;
    for (size_t i = 0u; i < columns.size(); ++i) { if (i) select += ","; select += "CAST(" + columns[i] + " AS BINARY)"; }
    if (!Sql(db, "SELECT " + select + " FROM " + table + " WHERE charac_no=" + Number(id.character_no) + " LIMIT 2") ||
        !Columns(db, columns.size()) || db->get_n_rows() > 1) return kRetry;
    std::vector<Cell> row; const bool exists = db->get_n_rows() == 1;
    row.push_back(Cell::Unsigned(exists ? 1u : 0u));
    if (!exists) for (size_t i = 0u; i < columns.size(); ++i) row.push_back(Cell::Null());
    else {
        if (!db->fetch()) return kRetry;
        for (size_t i = 0u; i < columns.size(); ++i) {
            Bytes bytes; if (!Binary(db, i, bytes, domain == kAchievementDomain && i == 1u ? 19u : 14652u)) return kInvalid;
            row.push_back(Cell::Binary(bytes));
        }
    }
    if (ValidateAchievementSnapshotRow(domain, row) != kReady) return kInvalid;
    out = row; return kReady;
}


bool ItemRuleHash(const AchievementItemRule& item, Digest& out) {
    const uint64_t fields[] = {item.item_id, static_cast<uint32_t>(item.add_info), item.stackable, item.avatar, item.creature, item.growth, item.package,
        static_cast<uint32_t>(item.native_type), static_cast<uint32_t>(item.attach_type), static_cast<uint32_t>(item.period_after_unsealing),
        static_cast<uint32_t>(item.usable_days), static_cast<uint32_t>(item.expiration_time), static_cast<uint32_t>(item.maximum_endurance),
        static_cast<uint32_t>(item.trade_limit_count)};
    Bytes bytes; const char tag[] = "CN12-GM-ACHIEVEMENT-ITEM-RULE-V1"; bytes.insert(bytes.end(), tag, tag + sizeof(tag) - 1u);
    for (unsigned i = 0u; i < sizeof(fields) / sizeof(fields[0]); ++i)
        for (unsigned n = 0u; n < (i >= 2u && i <= 6u ? 1u : 4u); ++n) bytes.push_back(static_cast<uint8_t>(fields[i] >> (8u * n)));
    return Hash(bytes, out);
}


Result ReserveGuid(MySQL* db, const Identity& id, const Digest& key, const AchievementItemRule& item,
                   const Bytes& guid, const Gate& gate, AchievementGuidReservation& out) {
    Digest item_hash, proof;
    if (!AchievementItemNeedsGuid(item) || !ItemRuleHash(item, item_hash) || !GuidProof(id, key, item_hash, guid, proof) ||
        !Owns(db, id) || !SchemaReady(db) || !gate.AuthorizeGuid(id, key, item_hash, guid)) return kUnsupported;
    // No UPDATE or replacement: a retry must recover precisely the same native
    // GUID and metadata; changing either is an irreversible conflict.
    (void)Sql(db, "INSERT IGNORE INTO cn12_gm_reward_item_identity(business_key,authenticated_uid,m_id,charac_no,server_group,"
        "item_rule_hash,native_guid,proof_hash) VALUES(" + Literal(key) + "," + Number(id.authenticated_uid) + "," + Number(id.member_id) +
        "," + Number(id.character_no) + "," + Number(id.server_group) + "," + Literal(item_hash) + ",UNHEX('" + Hex(&guid[0], guid.size()) + "')," + Literal(proof) + ")");
    AchievementGuidReservation reservation; reservation.business_key = key; reservation.guid = guid; reservation.durable_proof = proof;
    if (!GuidReceipt(db, id, reservation)) return kConflict;
    out = reservation; return kReady;
}


bool GuidReceipt(MySQL* db, const Identity& id, const AchievementGuidReservation& reservation) {
    if (reservation.guid.size() != 10u || !Sql(db, "SELECT item_rule_hash,native_guid,proof_hash FROM cn12_gm_reward_item_identity WHERE business_key=" +
        Literal(reservation.business_key) + " AND " + OwnerPredicate(id)) || !Columns(db, 3) || db->get_n_rows() != 1 || !db->fetch()) return false;
    Digest item, proof, expected; Bytes guid;
    return DigestColumn(db, 0, item) && Binary(db, 1, guid, 10u) && guid == reservation.guid && DigestColumn(db, 2, proof) &&
        GuidProof(id, reservation.business_key, item, guid, expected) && expected == proof && proof == reservation.durable_proof;
}


Result Preflight(MySQL* db, const Intent& intent, const Gate& gate) {
    if (!ValidateAchievementIntent(intent) || !Owns(db, intent.accepted_identity) ||
        !gate.Authorize(intent.accepted_identity, intent.job_key, intent.plan_hash, true)) return kIdentityMismatch;
    if (intent.encoding_version == 3u)
        return ValidateCompletionOnlyIntent(intent) && CompletionSchemaReady(db) ? kReady : kUnsupported;
    if (!SchemaReady(db)) return kUnsupported;
    AchievementRule rule; std::vector<AchievementGuidReservation> guids;
    if (!DecodeAchievementManifest(intent.effects[0], rule, guids)) return kInvalid;
    for (size_t i = 0u; i < guids.size(); ++i) {
        const AchievementPostalRule* postal = 0; Digest expected_key;
        if (rule.personal.present && AchievementBusinessKey(intent.accepted_identity, kAchievementPersonalMail, rule.achievement_id,
            -1, -1, -1, expected_key) && guids[i].business_key == expected_key) postal = &rule.personal;
        if (rule.chapter.present && AchievementBusinessKey(intent.accepted_identity, kAchievementChapterMail, rule.achievement_id,
            rule.section_category, rule.section_start, rule.section_end, expected_key) && guids[i].business_key == expected_key) postal = &rule.chapter;
        Digest item_hash; uint64_t n = 0u;
        if (!postal || !AchievementItemNeedsGuid(postal->item) || !ItemRuleHash(postal->item, item_hash) ||
            !GuidReceipt(db, intent.accepted_identity, guids[i]) || !Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_item_identity WHERE business_key=" +
            Literal(guids[i].business_key) + " AND item_rule_hash=" + Literal(item_hash), n) || n != 1u) return kUnsupported;
    }
    for (size_t i = 1u; i < intent.effects.size(); ++i)
        if (!gate.PreflightNativeMail(intent.accepted_identity, intent.effects[i].owner_projection)) return kUnsupported;
    return kReady;
}


Result RegisterBusinessMails(MySQL* db, const Intent& intent, const Digest& hash, const Gate& gate) {
    Result result = Preflight(db, intent, gate); if (result != kReady) return result;
    if (intent.encoding_version == 3u) return kInvalid;
    Transaction transaction(db); bool released = false;
    if (!transaction.Begin() || !BoundStep(db, intent, hash, released, true)) return kFencePending;
    if (released) return AssetsRegistered(db, intent) ? kReady : kConflict;
    for (size_t i = 1u; i < intent.effects.size(); ++i) {
        const EffectIntent& effect = intent.effects[i]; uint32_t node = 0u; int category = 0, start = 0, end = 0;
        Bytes request; uint8_t token[16];
        if (!DecodeAchievementMail(intent.accepted_identity, effect, node, category, start, end, request, token)) return kInvalid;
        const Identity& id = intent.accepted_identity;
        if (!transaction.Dml("INSERT IGNORE INTO cn12_gm_reward_business_mail(business_key,entitlement_key,effect_kind,authenticated_uid,m_id,charac_no,"
            "server_group,delivery_token,payload_hash,request_payload) SELECT " + Literal(effect.business_key) + "," + Literal(intent.entitlement_key) +
            "," + Number(effect.kind) + "," + Number(id.authenticated_uid) + "," + Number(id.member_id) + "," + Number(id.character_no) + "," +
            Number(id.server_group) + ",UNHEX('" + Hex(token, 16u) + "')," + Literal(effect.owner_projection_hash) + ",UNHEX('" +
            Hex(&request[0], request.size()) + "') FROM DUAL WHERE " + transaction.Predicate())) return kRetry;
        if (!BusinessMailRow(db, intent, effect)) return kConflict;
    }
    if (!transaction.Commit()) return kRetry;
    return AssetsRegistered(db, intent) ? kReady : kRetry;
}


Result ApplyDomain(MySQL* db, const Intent& intent, const Digest& hash, uint32_t ordinal, const Gate& gate) {
    if (ordinal >= intent.domains.size()) return kInvalid;
    const Result preflight = Preflight(db, intent, gate); if (preflight != kReady) return preflight;
    Transaction transaction(db); bool released = false;
    if (!transaction.Begin() || !BoundStep(db, intent, hash, released, true)) return kFencePending;
    if (released) return Receipt(db, intent, hash, 1u, ordinal) ? kReady : kConflict;
    if (intent.encoding_version != 3u && !AssetsRegistered(db, intent)) return kFencePending;
    const DomainIntent& domain = intent.domains[ordinal]; std::vector<Cell> actual;
    Result result = ReadDomain(db, intent.accepted_identity, domain.domain, actual); if (result != kReady) return result;
    if (actual != domain.desired) {
        if (actual != domain.expected) return kConflict;
        if (!CompareWrite(db, intent.accepted_identity, domain, transaction)) return kRetry;
    }
    // MyISAM mutation is absolute and remains replayable even if this receipt
    // transaction rolls back. Only exact SQL reread creates the receipt. Root
    // Complete still requires the physical FLUSH/fsync proof before terminal.
    if (ReadDomain(db, intent.accepted_identity, domain.domain, actual) != kReady || actual != domain.desired ||
        !transaction.Dml("INSERT IGNORE INTO cn12_gm_reward_receipt(entitlement_key,payload_hash,receipt_kind,ordinal,confirmed_at) SELECT " +
        Literal(intent.entitlement_key) + "," + Literal(hash) + ",1," + Number(ordinal) + ",NOW() FROM DUAL WHERE " + transaction.Predicate()) ||
        !Receipt(db, intent, hash, 1u, ordinal) || !transaction.Commit()) return kRetry;
    return kReady;
}


bool PostimagesConfirmed(MySQL* db, const Intent& intent, const Digest& hash) {
    bool released = false;
    if (!BoundStep(db, intent, hash, released, false)) return false;
    for (unsigned i = 0u; i < intent.domains.size(); ++i) {
        if (!Receipt(db, intent, hash, 1u, i)) return false;
        if (!released) {
            std::vector<Cell> actual;
            if (ReadDomain(db, intent.accepted_identity, intent.domains[i].domain, actual) != kReady || actual != intent.domains[i].desired) return false;
        }
    }
    return true;
}


bool BuildMail(const Identity& id, const EffectIntent& effect, SIG_MAILBOX_SEND_NEW_MAIL_TRACKED& out) {
    uint32_t node = 0u; int category = 0, start = 0, end = 0; Bytes request; uint8_t token[16];
    if (!DecodeAchievementMail(id, effect, node, category, start, end, request, token)) return false;
    std::memset(&out, 0, sizeof(out)); std::memcpy(&out.mail.request, &request[0], request.size());
    out.context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC; out.context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    out.context.consumer = MAILBOX_PERSISTENCE_CONSUMER_GM_REWARD; std::memcpy(out.context.delivery_token, token, 16u);
    out.context.receiver_charac_no = id.character_no; out.context.server_group = id.server_group; out.context.reward_item_id = out.mail.request.item_id;
    return true;
}


bool AuthorizeNativeMail(MySQL* db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
    if (context.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC || context.version != MAILBOX_PERSISTENCE_CONTEXT_VERSION ||
        context.consumer != MAILBOX_PERSISTENCE_CONSUMER_GM_REWARD || !MailboxPersistenceCorrelationValid(context) ||
        request.receiver_charac_no <= 0 || static_cast<uint32_t>(request.receiver_charac_no) != context.receiver_charac_no ||
        request.server_group != context.server_group || request.item_id != context.reward_item_id || !SchemaReady(db)) return false;
    Digest key;
    if (!Sql(db, "SELECT entitlement_key FROM cn12_gm_reward_business_mail WHERE charac_no=" + Number(context.receiver_charac_no) +
        " AND server_group=" + Number(context.server_group) + " AND delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) + "')") ||
        !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch() || !DigestColumn(db, 0, key)) return false;
    Intent intent; Digest hash; bool released = false;
    if (!LoadStep(db, key, intent, hash, released, false) || (!released && !TwoFences(db, intent)) ||
        !PostimagesConfirmed(db, intent, hash)) return false;
    for (size_t i = 1u; i < intent.effects.size(); ++i) {
        SIG_MAILBOX_SEND_NEW_MAIL_TRACKED expected;
        if (BuildMail(intent.accepted_identity, intent.effects[i], expected) &&
            !std::memcmp(&expected.context, &context, sizeof(context)) && !std::memcmp(&expected.mail.request, &request, sizeof(request)))
            return BusinessMailRow(db, intent, intent.effects[i]);
    }
    return false;
}


Result ConfirmMail(MySQL* db2, MySQL* db3, const Identity& id, const EffectIntent& effect) {
    SIG_MAILBOX_SEND_NEW_MAIL_TRACKED expected;
    if (!BuildMail(id, effect, expected)) return kInvalid;
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context = expected.context; uint64_t n = 0u;
    if (!Scalar(db3, "SELECT COUNT(*) FROM cn12_gm_mail_barrier WHERE receiver_charac_no=" + Number(context.receiver_charac_no) +
        " AND delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) + "') AND server_group=" + Number(id.server_group) +
        " AND consumer=11 AND payload_hash=" + Literal(effect.owner_projection_hash) + " AND completed=1", n)) return kRetry;
    if (n != 1u) return kRetry;
    // Even a collected mail remains confirmed by its permanent barrier; do
    // not reinsert postal/letter rows or reconstruct from current PVF.
    if (!Scalar(db2, "SELECT COUNT(*) FROM cn12_gm_reward_business_mail WHERE business_key=" + Literal(effect.business_key) +
        " AND " + OwnerPredicate(id) + " AND delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) + "') AND payload_hash=" +
        Literal(effect.owner_projection_hash), n) || n != 1u) return kConflict;
    return kReady;
}


Result ConfirmEffect(MySQL* db2, MySQL* db3, const Identity& current, const EffectIntent& effect, const Gate& gate) {
    if (!ValidIdentity(current)) return kIdentityMismatch;
    uint32_t node = 0u;
    if (effect.kind == kAchievementManifest) {
        AchievementRule rule; std::vector<AchievementGuidReservation> guids;
        if (!DecodeAchievementManifest(effect, rule, guids)) return kInvalid;
        node = rule.achievement_id;
    } else {
        int category = 0, start = 0, end = 0; Bytes request; uint8_t token[16];
        if (!DecodeAchievementMail(current, effect, node, category, start, end, request, token)) return kInvalid;
    }
    Digest key;
    if (!EntitlementKey(current, 1u, 2u, node, "", key)) return kInvalid;
    Intent intent; Digest hash; bool released = false;
    if (!LoadStep(db2, key, intent, hash, released, false) || !SameOwner(current, intent.accepted_identity) ||
        !Owns(db2, current) || !gate.Authorize(current, intent.job_key, intent.plan_hash, true)) return kIdentityMismatch;
    bool member = false;
    for (size_t i = 0u; i < intent.effects.size(); ++i) {
        const EffectIntent& frozen = intent.effects[i];
        if (frozen.kind == effect.kind && frozen.business_key == effect.business_key && frozen.payload_hash == effect.payload_hash &&
            frozen.payload == effect.payload && frozen.owner_projection_hash == effect.owner_projection_hash && frozen.owner_projection == effect.owner_projection) member = true;
    }
    if (!member || !PostimagesConfirmed(db2, intent, hash)) return kConflict;
    if (effect.kind == kAchievementManifest) return kReady;
    return BusinessMailRow(db2, intent, effect) ? ConfirmMail(db2, db3, current, effect) : kConflict;
}


}  // namespace gm_achievement_db
