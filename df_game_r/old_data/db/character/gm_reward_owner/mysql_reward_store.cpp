#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"
#include "old_data/db/character/gm_reward_owner/account_quest_consumer.h"

#include <cstdio>
#include <cstring>
#include <limits>

namespace gm_reward_db {
namespace {

const size_t kChunk = 8192u;

std::string Number(uint64_t value) {
    char bytes[32]; std::snprintf(bytes, sizeof(bytes), "%llu", static_cast<unsigned long long>(value));
    return bytes;
}


std::string Hex(const void* data, size_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data); const char digits[] = "0123456789abcdef";
    std::string out; out.reserve(size * 2u);
    for (size_t i = 0; i < size; ++i) { out += digits[p[i] >> 4]; out += digits[p[i] & 15u]; }
    return out;
}


std::string Literal(const Digest& hash) { return "UNHEX('" + Hex(hash.bytes, 32u) + "')"; }


bool Sql(MySQL* db, const std::string& query) {
    return db && query.size() < 24576u && db->set_query("%s", query.c_str()) && db->exec_redacted();
}


bool Columns(MySQL* db, int count) {
    return db && count > 0 && db->is_valid_col(count - 1) && !db->is_valid_col(count);
}


bool Scalar(MySQL* db, const std::string& query, uint64_t& value) {
    unsigned long long raw = 0u;
    if (!Sql(db, query) || !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch() || !db->get_ulonglong(0, raw)) return false;
    value = raw; return true;
}


bool Session(MySQL* db, uint64_t& connection) {
    unsigned long long id = 0u, autocommit = 0u;
    if (!Sql(db, "SELECT CONNECTION_ID(),@@autocommit") || !Columns(db, 2) ||
        db->get_n_rows() != 1 || !db->fetch() || !db->get_ulonglong(0, id) ||
        !db->get_ulonglong(1, autocommit) || !id || autocommit != 1u) return false;
    connection = id; return true;
}


bool Connection(MySQL* db, uint64_t expected) {
    uint64_t value = 0u;
    return Scalar(db, "SELECT CONNECTION_ID()", value) && value == expected;
}


class Transaction {
public:
    explicit Transaction(MySQL* db) : db_(db), connection_(0u), open_(false) {}


    bool Begin() { open_ = Session(db_, connection_) && Sql(db_, "START TRANSACTION"); return open_ && Stable(); }


    bool Stable() { return open_ && Connection(db_, connection_); }


    std::string Predicate() const { return "CONNECTION_ID()=" + Number(connection_); }


    bool Dml(const std::string& query, uint64_t* affected = 0) {
        // MySQL::exec_redacted can retry after reconnect. Every transaction
        // DML therefore carries the ORIGINAL connection id inside its SQL.
        // A retry on another autocommit session changes zero rows, and the
        // immediate Stable check stops all subsequent statements.
        if (affected) *affected = 0u;
        if (query.find(Predicate()) == std::string::npos || !Stable() || !Sql(db_, query)) return false;
        const uint64_t changed = db_->getAffectedRowCount();
        if (affected) *affected = changed;
        return Stable();
    }


    bool Commit() {
        if (!Stable()) return false;
        const bool accepted = Sql(db_, "COMMIT"); open_ = false;
        return accepted && Connection(db_, connection_);
    }


    ~Transaction() {
        if (open_ && (!Connection(db_, connection_) || !Sql(db_, "ROLLBACK"))) db_->reset_connection_redacted();
    }


private:
    MySQL* db_; uint64_t connection_; bool open_;
};


std::string Key(const Digest& key) { return "entitlement_key=" + Literal(key); }


std::string OwnerKey(int group, unsigned kind, uint32_t id) {
    return "server_group=" + Number(group) + " AND owner_kind=" + Number(kind) + " AND owner_id=" + Number(id);
}


bool ReadBinary(MySQL* db, int column, Bytes& bytes, size_t maximum) {
    const int size = db ? db->get_binary_length(column) : -1;
    if (size < 0 || static_cast<size_t>(size) > maximum || !db->is_valid_data(column)) return false;
    bytes.resize(size);
    return size == 0 || db->get_binary(column, &bytes[0], size);
}


bool ReadDigest(MySQL* db, int column, Digest& hash) {
    return db && db->get_binary_length(column) == 32 && db->get_binary(column, hash.bytes, 32);
}


bool Header(MySQL* db, const Identity& owner, const Digest& key, Digest& hash,
            uint64_t& size, uint64_t& status, uint64_t& drained) {
    if (!Sql(db, "SELECT authenticated_uid,m_id,charac_no,server_group,character_unique,payload_hash,payload_size,status,legacy_drained "
            "FROM cn12_gm_reward_step WHERE " + Key(key) + " LIMIT 2") || !Columns(db, 9) ||
        db->get_n_rows() != 1 || !db->fetch()) return false;
    const uint64_t expected[4] = {owner.authenticated_uid, owner.member_id, owner.character_no,
        static_cast<uint64_t>(owner.server_group)};
    for (int i = 0; i < 4; ++i) {
        unsigned long long actual = 0u;
        if (!db->get_ulonglong(i, actual) || actual != expected[i]) return false;
    }
    unsigned long long raw_size = 0u, raw_status = 0u, raw_drained = 0u;
    if (!ReadDigest(db, 5, hash) || !db->get_ulonglong(6, raw_size) || !raw_size || raw_size > 1048576u ||
        !db->get_ulonglong(7, raw_status) || raw_status > 1u || !db->get_ulonglong(8, raw_drained) || raw_drained > 1u) return false;
    size = raw_size; status = raw_status; drained = raw_drained;
    return true;
}


bool PendingOwners(MySQL* db, const Intent& intent) {
    const Identity& id = intent.accepted_identity; uint64_t count = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE ((" + OwnerKey(id.server_group, 1u, id.member_id) +
        ") OR (" + OwnerKey(id.server_group, 2u, id.character_no) + ")) AND pending_key=" +
        Literal(intent.entitlement_key), count) && count == 2u;
}


bool ReceiptExists(MySQL* db, const Intent& intent, const Digest& hash, unsigned kind, uint32_t ordinal) {
    uint64_t count = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE " + Key(intent.entitlement_key) +
        " AND payload_hash=" + Literal(hash) + " AND receipt_kind=" + Number(kind) + " AND ordinal=" + Number(ordinal), count) && count == 1u;
}


bool RecordReceipt(MySQL* db, const Intent& intent, const Digest& hash, unsigned kind, uint32_t ordinal) {
    (void)Sql(db, "INSERT IGNORE INTO cn12_gm_reward_receipt(entitlement_key,payload_hash,receipt_kind,ordinal,confirmed_at) VALUES(" +
        Literal(intent.entitlement_key) + "," + Literal(hash) + "," + Number(kind) + "," + Number(ordinal) + ",NOW())");
    return ReceiptExists(db, intent, hash, kind, ordinal);
}


bool ReleaseReceipt(MySQL* db, const Intent& intent, const Digest& hash, bool& released) {
    released = false; uint64_t value = 0u;
    if (!Scalar(db, "SELECT released FROM cn12_gm_reward_step WHERE " + Key(intent.entitlement_key) +
            " AND payload_hash=" + Literal(hash) + " AND status=1", value) || value > 1u) return false;
    released = value == 1u; return true;
}


bool Descriptor(uint16_t domain, const char*& table, unsigned& handle, std::vector<std::string>& columns) {
    columns.clear(); handle = 2u;
    if (domain == kTitleBook || domain == kAchievement)
        return DescribeAchievementDomain(domain, table, handle, columns);
    switch (domain) {
        case kWallet: table = "inventory"; handle = 3u; columns.push_back("money"); return true;
        case kQuestShop: table = "charac_quest_shop"; columns.push_back("qp"); columns.push_back("quest_piece"); return true;
        case kCharacterQuest:
            table = "new_charac_quest"; columns.push_back("clear_quest");
            for (unsigned i = 1u; i <= 20u; ++i) { columns.push_back("play_" + Number(i)); columns.push_back("play_" + Number(i) + "_trigger"); }
            columns.push_back("urgentQuestIndex"); columns.push_back("quest_notify"); return true;
        default: return DescribeExpDomain(domain, table, handle, columns);
    }
}


bool UniqueKey(MySQL* db, const char* table, const char* columns) {
    uint64_t count = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='" +
        std::string(table) + "' AND non_unique=0 GROUP BY index_name HAVING GROUP_CONCAT(column_name ORDER BY seq_in_index)='" +
        columns + "' AND SUM(sub_part IS NOT NULL)=0) gm_unique_keys", count) && count == 1u;
}


bool ColumnShape(MySQL* db, const char* table, const char* column, const char* type,
                 bool is_unsigned, unsigned binary_size = 0u) {
    uint64_t count = 0u;
    std::string query = "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" +
        std::string(table) + "' AND column_name='" + column + "' AND data_type='" + type + "'";
    if (is_unsigned) query += " AND column_type LIKE '%unsigned%'";
    if (binary_size) query += " AND character_maximum_length=" + Number(binary_size);
    return Scalar(db, query, count) && count == 1u;
}


bool JournalShape(MySQL* db, bool completion_only = false) {
    struct Spec { const char* table; const char* column; const char* type; bool is_unsigned; unsigned bytes; };
    const Spec specs[] = {
        {"cn12_gm_reward_step", "entitlement_key", "binary", false, 32u},
        {"cn12_gm_reward_step", "payload_hash", "binary", false, 32u},
        {"cn12_gm_reward_step", "payload_size", "int", true, 0u},
        {"cn12_gm_reward_step", "authenticated_uid", "bigint", true, 0u},
        {"cn12_gm_reward_step", "m_id", "int", true, 0u},
        {"cn12_gm_reward_step", "charac_no", "int", true, 0u},
        {"cn12_gm_reward_step", "character_unique", "int", true, 0u},
        {"cn12_gm_reward_step", "status", "tinyint", true, 0u},
        {"cn12_gm_reward_step", "legacy_drained", "tinyint", true, 0u},
        {"cn12_gm_reward_step", "released", "tinyint", true, 0u},
        {"cn12_gm_reward_step", "expected_revision", "bigint", true, 0u},
        {"cn12_gm_reward_chunk", "entitlement_key", "binary", false, 32u},
        {"cn12_gm_reward_chunk", "ordinal", "int", true, 0u},
        {"cn12_gm_reward_chunk", "payload", "blob", false, 0u},
        {"cn12_gm_reward_owner", "revision", "bigint", true, 0u},
        {"cn12_gm_reward_owner", "pending_key", "binary", false, 32u},
        {"cn12_gm_reward_receipt", "entitlement_key", "binary", false, 32u},
        {"cn12_gm_reward_receipt", "payload_hash", "binary", false, 32u},
        {"cn12_gm_reward_mail", "entitlement_key", "binary", false, 32u},
        {"cn12_gm_reward_mail", "delivery_token", "binary", false, 16u},
        {"cn12_gm_reward_mail", "payload_hash", "binary", false, 32u},
        {"cn12_gm_reward_mail", "request_payload", "blob", false, 0u},
    };
    for (size_t i = 0; i < sizeof(specs) / sizeof(specs[0]); ++i) {
        const Spec& spec = specs[i];
        if (completion_only && !std::strcmp(spec.table, "cn12_gm_reward_mail")) continue;
        if (!ColumnShape(db, spec.table, spec.column, spec.type, spec.is_unsigned, spec.bytes)) return false;
    }
    return true;
}


bool CompletionJournalSchemaReady(MySQL* db) {
    uint64_t count = 0u;
    return Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND "
        "table_name IN ('cn12_gm_reward_step','cn12_gm_reward_chunk','cn12_gm_reward_owner','cn12_gm_reward_receipt') "
        "AND engine='InnoDB'", count) && count == 4u && JournalShape(db, true) &&
        UniqueKey(db, "cn12_gm_reward_step", "entitlement_key") &&
        UniqueKey(db, "cn12_gm_reward_chunk", "entitlement_key,ordinal") &&
        UniqueKey(db, "cn12_gm_reward_owner", "server_group,owner_kind,owner_id") &&
        UniqueKey(db, "cn12_gm_reward_receipt", "entitlement_key,receipt_kind,ordinal") &&
        Sql(db, "SELECT entitlement_key,payload_hash,payload_size,authenticated_uid,m_id,charac_no,server_group,character_unique,"
        "status,legacy_drained,domain_count,mail_count,expected_revision,released FROM cn12_gm_reward_step LIMIT 0") && Columns(db, 14);
}


bool FitsNativeColumn(MySQL* db, const char* table, const std::string& column, uint64_t value, bool minus_one) {
    if (!Sql(db, "SELECT DATA_TYPE,COLUMN_TYPE FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" +
            std::string(table) + "' AND column_name='" + column + "' LIMIT 2") || !Columns(db, 2) || db->get_n_rows() != 1 || !db->fetch()) return false;
    char type[32] = {}, full[80] = {};
    if (!db->get_str(0, type, sizeof(type)) || !db->get_str(1, full, sizeof(full))) return false;
    const bool is_unsigned = std::strstr(full, "unsigned") != 0;
    const unsigned bits = !std::strcmp(type, "tinyint") ? 8u : !std::strcmp(type, "smallint") ? 16u :
        !std::strcmp(type, "mediumint") ? 24u : !std::strcmp(type, "int") ? 32u : !std::strcmp(type, "bigint") ? 64u : 0u;
    if (!bits) return false;
    if (minus_one) return !is_unsigned;
    const uint64_t maximum = bits == 64u && is_unsigned ? std::numeric_limits<uint64_t>::max() :
        (static_cast<uint64_t>(1u) << (is_unsigned ? bits : bits - 1u)) - 1u;
    return value <= maximum;
}


bool FitsSignedNativeColumn(MySQL* db, const char* table, const std::string& column, int64_t value) {
    if (value >= 0) return FitsNativeColumn(db, table, column, static_cast<uint64_t>(value), false);
    if (!Sql(db, "SELECT DATA_TYPE,COLUMN_TYPE FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" +
            std::string(table) + "' AND column_name='" + column + "' LIMIT 2") || !Columns(db, 2) || db->get_n_rows() != 1 || !db->fetch()) return false;
    char type[32] = {}, full[80] = {};
    if (!db->get_str(0, type, sizeof(type)) || !db->get_str(1, full, sizeof(full)) || std::strstr(full, "unsigned")) return false;
    const unsigned bits = !std::strcmp(type, "tinyint") ? 8u : !std::strcmp(type, "smallint") ? 16u :
        !std::strcmp(type, "mediumint") ? 24u : !std::strcmp(type, "int") ? 32u : !std::strcmp(type, "bigint") ? 64u : 0u;
    return bits && (bits == 64u || value >= -(static_cast<int64_t>(1u) << (bits - 1u)));
}


bool ReadRow(MySQL* db, const Identity& owner, uint16_t domain, std::vector<Cell>& row) {
    if (domain == kTitleBook || domain == kAchievement)
        return gm_achievement_db::ReadDomain(db, owner, domain, row) == kReady;
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!Descriptor(domain, table, handle, columns)) return false;
    std::string list;
    for (size_t i = 0; i < columns.size(); ++i) {
        if (i) list += ',';
        list += domain >= kCharacterInfo && ExpCellKind(domain, i) == kBinary ? "CAST(" + columns[i] + " AS BINARY)" : columns[i];
    }
    if (!Sql(db, "SELECT " + list + " FROM " + table + " WHERE charac_no=" + Number(owner.character_no) + " LIMIT 2") ||
        !Columns(db, columns.size()) || db->get_n_rows() != 1 || !db->fetch()) return false;
    row.clear();
    for (size_t i = 0; i < columns.size(); ++i) {
        const bool binary = domain == kCharacterQuest && (i == 0u || i == 42u) ||
            domain >= kCharacterInfo && ExpCellKind(domain, i) == kBinary;
        if ((domain == kOrdinarySkill || domain == kFairPvpSkill) && i == 7u && !db->is_valid_data(i)) {
            row.push_back(Cell::Null()); continue;
        }
        if (binary) {
            Bytes bytes; if (!ReadBinary(db, i, bytes, 65536u)) return false;
            row.push_back(Cell::Binary(bytes));
        } else if (domain >= kCharacterInfo && ExpCellKind(domain, i) == kSigned) {
            long long value = 0;
            if (!db->get_longlong(i, value)) return false;
            row.push_back(Cell::Signed(value));
        } else {
            // urgentQuestIndex uses -1 in the normal ABI. Read signed before
            // converting to the canonical uint32 representation.
            if (domain == kCharacterQuest && i == 41u) {
                int value = 0; if (!db->get_int(i, value)) return false;
                row.push_back(Cell::Unsigned(static_cast<uint32_t>(value)));
            } else {
                unsigned long long value = 0u; if (!db->get_ulonglong(i, value) || value > 0xffffffffu) return false;
                row.push_back(Cell::Unsigned(value));
            }
        }
    }
    return true;
}


bool SetBinaryVariable(MySQL* db, uint64_t connection, const std::string& name, const Bytes& bytes) {
    if (!Sql(db, "SET " + name + "=X''")) return false;
    for (size_t offset = 0; offset < bytes.size(); offset += kChunk) {
        const size_t size = bytes.size() - offset < kChunk ? bytes.size() - offset : kChunk;
        if (!Connection(db, connection) || !Sql(db, "SET " + name + "=CONCAT(" + name + ",UNHEX('" +
                Hex(&bytes[offset], size) + "'))")) return false;
    }
    Bytes exact;
    return Connection(db, connection) && Sql(db, "SELECT " + name) && Columns(db, 1) &&
        db->get_n_rows() == 1 && db->fetch() && ReadBinary(db, 0, exact, 65536u) && exact == bytes;
}


bool CompareAndWrite(MySQL* db, const Identity& id, const DomainIntent& row) {
    uint64_t connection = 0u;
    if (!Session(db, connection)) return false;
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!Descriptor(row.domain, table, handle, columns)) return false;
    std::string set, where;
    for (size_t i = 0; i < columns.size(); ++i) {
        std::string before, after;
        const bool changed = !(row.expected[i] == row.desired[i]);
        if (row.expected[i].kind == kNull) {
            if (row.desired[i].kind != kNull) return false;
            before = "NULL"; after = "NULL";
        } else if (row.expected[i].kind == kBinary) {
            before = "@gm_reward_before_" + Number(i); after = "@gm_reward_after_" + Number(i);
            if (!SetBinaryVariable(db, connection, before, row.expected[i].binary) ||
                (changed && !SetBinaryVariable(db, connection, after, row.desired[i].binary))) return false;
        } else if (row.expected[i].kind == kSigned) {
            const int64_t previous = static_cast<int64_t>(row.expected[i].number), desired = static_cast<int64_t>(row.desired[i].number);
            if (!FitsSignedNativeColumn(db, table, columns[i], desired)) return false;
            char old_value[32], new_value[32];
            std::snprintf(old_value, sizeof(old_value), "%lld", static_cast<long long>(previous));
            std::snprintf(new_value, sizeof(new_value), "%lld", static_cast<long long>(desired));
            before = old_value; after = new_value;
        } else {
            const bool signed_field = row.domain == kCharacterQuest && i == 41u;
            if (!FitsNativeColumn(db, table, columns[i], row.desired[i].number,
                    signed_field && row.desired[i].number == 0xffffffffu)) return false;
            before = signed_field && row.expected[i].number == 0xffffffffu ? "-1" : Number(row.expected[i].number);
            after = signed_field && row.desired[i].number == 0xffffffffu ? "-1" : Number(row.desired[i].number);
        }
        if (changed) { if (!set.empty()) set += ','; set += columns[i] + "=" + after; }
        if (i) where += " AND ";
        const std::string match = row.expected[i].kind == kBinary ? "CAST(" + columns[i] + " AS BINARY)" : columns[i];
        where += match + " <=> " + before;
    }
    if (set.empty() || !Connection(db, connection)) return false;
    // The legacy table is mutated once, after the immutable journal. There
    // are no partially written blob chunks in that table. A lost SQL reply
    // is resolved exclusively by exact readback, never affected-row count.
    (void)Sql(db, "UPDATE " + std::string(table) + " SET " + set + " WHERE charac_no=" +
        Number(id.character_no) + " AND " + where + " AND CONNECTION_ID()=" + Number(connection));
    std::vector<Cell> actual;
    return Connection(db, connection) && ReadRow(db, id, row.domain, actual) && actual == row.desired;
}


std::string MailKey(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context) {
    return "receiver_charac_no=" + Number(context.receiver_charac_no) +
        " AND delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) + "')";
}


bool MailContext(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context) {
    bool nonzero = false;
    for (unsigned i = 0; i < 16u; ++i) nonzero = nonzero || context.delivery_token[i] != 0u;
    return context.magic == MAILBOX_PERSISTENCE_CONTEXT_MAGIC && context.version == MAILBOX_PERSISTENCE_CONTEXT_VERSION &&
        context.consumer == kGmMailConsumer && nonzero && context.receiver_charac_no && context.server_group >= 0 && context.server_group < 18;
}


bool MailBarrier(MySQL* db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, const Digest& hash, bool& completed) {
    completed = false;
    if (!MailContext(context) || !Sql(db, "SELECT server_group,consumer,payload_hash,completed FROM cn12_gm_mail_barrier WHERE " +
            MailKey(context) + " LIMIT 2") || !Columns(db, 4) || db->get_n_rows() != 1 || !db->fetch()) return false;
    unsigned group = 0u, consumer = 0u, done = 0u; Digest actual;
    if (!db->get_uint(0, group) || group != static_cast<unsigned>(context.server_group) ||
        !db->get_uint(1, consumer) || consumer != kGmMailConsumer || !ReadDigest(db, 2, actual) || actual != hash ||
        !db->get_uint(3, done) || done > 1u) return false;
    completed = done == 1u; return true;
}


SIG_MAILBOX_PERSISTENCE_CONTEXT MailContextFor(const Intent& intent, const MailIntent& mail) {
    SIG_MAILBOX_PERSISTENCE_CONTEXT context = {};
    context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC; context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    context.consumer = kGmMailConsumer; std::memcpy(context.delivery_token, mail.delivery_token, 16u);
    context.receiver_charac_no = intent.accepted_identity.character_no; context.server_group = intent.accepted_identity.server_group;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;
    std::memcpy(&request, &mail.request[0], sizeof(request)); context.reward_item_id = request.item_id;
    return context;
}


}  // namespace

AccessGate::~AccessGate() {}


bool AccessGate::ProjectionRebased(const Identity&, const Digest&, const Digest&) const { return false; }


bool AccessGate::LegacyStorageDurable(const Identity&, const Digest&, const Digest&) const { return false; }


bool AccessGate::LegacyStorageProofValid(const Identity&, const Digest&, const Digest&) const { return false; }


Result AccessGate::ConfirmEffect(const Identity&, const EffectIntent&) const { return kUnsupported; }


Result AccessGate::PreflightEffect(const Intent&, const EffectIntent&) const { return kUnsupported; }


NativeMailDurabilityGate::~NativeMailDurabilityGate() {}


Integration::Integration() : all_legacy_save_gates_installed(false), load_and_cache_recovery_gate_installed(false),
    dedicated_mail_consumer_installed(false), myisam_durable_write_policy_verified(false),
    achievement_owner_installed(false), achievement_gate(0), account_quest_owner_installed(false), account_quest_gate(0), access(0) {}


MySQLRewardStore::MySQLRewardStore(int group, const Integration& integration) : group_(group), integration_(integration) {}


MySQL* MySQLRewardStore::Db2() const {
    return GlobalData::s_db_mgr && group_ >= 0 && group_ < 18 ? GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(2), static_cast<ENUM_SERVER_GROUP>(group_)) : 0;
}


MySQL* MySQLRewardStore::Db3() const {
    return GlobalData::s_db_mgr && group_ >= 0 && group_ < 18 ? GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(3), static_cast<ENUM_SERVER_GROUP>(group_)) : 0;
}


bool MySQLRewardStore::Configured(bool mails) const {
    return integration_.access && integration_.all_legacy_save_gates_installed &&
        integration_.load_and_cache_recovery_gate_installed && integration_.myisam_durable_write_policy_verified &&
        (!mails || integration_.dedicated_mail_consumer_installed);
}


bool MySQLRewardStore::ConfiguredAchievement(const Intent& intent) const {
    return intent.node_kind != 2u || (integration_.achievement_owner_installed && integration_.achievement_gate &&
        Configured(intent.effects.size() > 1u) &&
        (intent.encoding_version == 3u || gm_achievement_db::SchemaReady(Db2())));
}


bool MySQLRewardStore::ConfiguredAccountQuest(const Intent& intent) const {
    return intent.scope != 2u || (integration_.account_quest_owner_installed && integration_.account_quest_gate &&
        Configured(!intent.mails.empty()) && gm_account_quest_db::SchemaReady(Db2()));
}


bool MySQLRewardStore::OwnsCharacter(const Identity& id) {
    uint64_t count = 0u;
    return ValidIdentity(id) && id.server_group == group_ && Scalar(Db2(),
        "SELECT COUNT(*) FROM charac_info WHERE charac_no=" + Number(id.character_no) + " AND m_id=" +
        Number(id.member_id) + " AND delete_flag=0 AND cn12_creation_ready=1", count) && count == 1u;
}


bool MySQLRewardStore::SchemaReady() {
    uint64_t count = 0u;
    return Scalar(Db2(), "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND "
        "table_name IN ('cn12_gm_reward_step','cn12_gm_reward_chunk','cn12_gm_reward_owner','cn12_gm_reward_receipt','cn12_gm_reward_mail','cn12_gm_reward_effect') "
        "AND engine='InnoDB'", count) && count == 6u &&
        JournalShape(Db2()) &&
        UniqueKey(Db2(), "cn12_gm_reward_step", "entitlement_key") &&
        UniqueKey(Db2(), "cn12_gm_reward_chunk", "entitlement_key,ordinal") &&
        UniqueKey(Db2(), "cn12_gm_reward_owner", "server_group,owner_kind,owner_id") &&
        UniqueKey(Db2(), "cn12_gm_reward_receipt", "entitlement_key,receipt_kind,ordinal") &&
        UniqueKey(Db2(), "cn12_gm_reward_mail", "entitlement_key,ordinal") &&
        UniqueKey(Db2(), "cn12_gm_reward_mail", "receiver_charac_no,delivery_token") &&
        UniqueKey(Db2(), "cn12_gm_reward_effect", "entitlement_key,ordinal") &&
        ColumnShape(Db2(), "cn12_gm_reward_effect", "business_key", "binary", false, 32u) &&
        ColumnShape(Db2(), "cn12_gm_reward_effect", "payload_hash", "binary", false, 32u) &&
        ColumnShape(Db2(), "cn12_gm_reward_effect", "effect_payload", "blob", false) &&
        ColumnShape(Db2(), "cn12_gm_reward_effect", "owner_projection_hash", "binary", false, 32u) &&
        ColumnShape(Db2(), "cn12_gm_reward_effect", "owner_projection", "blob", false) &&
        Scalar(Db3(), "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND "
        "table_name='cn12_gm_mail_barrier' AND engine='InnoDB'", count) && count == 1u &&
        UniqueKey(Db3(), "cn12_gm_mail_barrier", "receiver_charac_no,delivery_token") &&
        ColumnShape(Db3(), "cn12_gm_mail_barrier", "delivery_token", "binary", false, 16u) &&
        ColumnShape(Db3(), "cn12_gm_mail_barrier", "payload_hash", "binary", false, 32u) &&
        ColumnShape(Db3(), "cn12_gm_mail_barrier", "completed", "tinyint", true) &&
        Sql(Db2(), "SELECT entitlement_key,payload_hash,payload_size,authenticated_uid,m_id,charac_no,server_group,character_unique,"
        "status,legacy_drained,domain_count,mail_count,expected_revision,released FROM cn12_gm_reward_step LIMIT 0") && Columns(Db2(), 14) &&
        Sql(Db3(), "SELECT receiver_charac_no,delivery_token,server_group,consumer,payload_hash,completed FROM cn12_gm_mail_barrier LIMIT 0") && Columns(Db3(), 6);
}


Result MySQLRewardStore::Prepare(const Intent& intent, const Bytes& bytes, const Digest& hash) {
    if (!Configured(!intent.mails.empty()) ||
        !(intent.encoding_version == 3u ? CompletionJournalSchemaReady(Db2()) : SchemaReady()) ||
        !ConfiguredAchievement(intent) || !ConfiguredAccountQuest(intent)) return kUnsupported;
    if (Validate(intent) != kReady || !OwnsCharacter(intent.accepted_identity)) return kIdentityMismatch;
    Bytes encoded; Digest actual;
    if (!Encode(intent, encoded) || encoded != bytes || !Hash(bytes, actual) || actual != hash) return kInvalid;
    uint64_t terminal_replay = 0u;
    if (!Scalar(Db2(), "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE " + Key(intent.entitlement_key) +
            " AND payload_hash=" + Literal(hash) + " AND status=1", terminal_replay)) return kRetry;
    if (terminal_replay == 1u) {
        Intent stored; Digest stored_hash; Bytes stored_bytes;
        const Result loaded = Load(intent.accepted_identity, intent.entitlement_key, stored, stored_hash);
        return loaded == kCompleted && stored_hash == hash && Encode(stored, stored_bytes) && stored_bytes == bytes ? kCompleted : kConflict;
    }
    if (!integration_.access->Authorize(intent.accepted_identity, intent.job_key, intent.plan_hash, false)) return kIdentityMismatch;
    if (intent.node_kind == 2u) {
        const Result achievement_ready = gm_achievement_db::Preflight(Db2(), intent, *integration_.achievement_gate);
        if (achievement_ready != kReady) return achievement_ready;
    }
    if (intent.scope == 2u) {
        const Result account_ready = gm_account_quest_db::Preflight(Db2(), intent, *integration_.account_quest_gate);
        if (account_ready != kReady) return account_ready;
    }
    for (size_t i = 0; i < intent.effects.size(); ++i) {
        Digest companion_hash;
        if (intent.effects[i].owner_projection.empty() || !Hash(intent.effects[i].owner_projection, companion_hash) ||
            companion_hash != intent.effects[i].owner_projection_hash) return kUnsupported;
        // The account manifest was fully validated by its explicit provider;
        // every EXP/other business effect still requires its ACTUAL old owner.
        const bool dedicated_manifest = intent.scope == 2u && intent.effects[i].kind == kAccountQuestManifest;
        const Result effect_ready = intent.node_kind == 2u || dedicated_manifest ? kReady : integration_.access->PreflightEffect(intent, intent.effects[i]);
        if (effect_ready != kReady) return effect_ready;
    }
    MySQL* db = Db2(); Transaction transaction(db);
    if (!transaction.Begin()) return kRetry;
    const Identity& id = intent.accepted_identity;
    for (unsigned kind = 1u; kind <= 2u; ++kind) {
        const uint32_t owner = kind == 1u ? id.member_id : id.character_no;
        if (!transaction.Dml("INSERT IGNORE INTO cn12_gm_reward_owner(server_group,owner_kind,owner_id,revision) SELECT " +
                Number(group_) + "," + Number(kind) + "," + Number(owner) + ",0 FROM DUAL WHERE " + transaction.Predicate()) ||
            !Sql(db, "SELECT revision,pending_key FROM cn12_gm_reward_owner WHERE " + OwnerKey(group_, kind, owner) + " FOR UPDATE") ||
            !Columns(db, 2) || db->get_n_rows() != 1 || !db->fetch()) return kRetry;
        unsigned long long revision = 0u;
        if (!db->get_ulonglong(0, revision)) return kRetry;
        if (db->is_valid_data(1)) {
            Digest pending;
            if (!ReadDigest(db, 1, pending) || pending != intent.entitlement_key) return kConflict;
        } else if (kind == 2u && revision != intent.expected_owner_revision) {
            // A terminal exact replay is handled below; a different fresh
            // plan cannot use a stale character owner revision.
            uint64_t replay = 0u;
            if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE " + Key(intent.entitlement_key) +
                " AND payload_hash=" + Literal(hash) + " AND status=1", replay) || replay != 1u) return kConflict;
        }
    }
    // A legacy delete/load transaction may have completed while Prepare
    // waited for these very owner locks. Recheck authoritative ownership and
    // trusted accepted actor AFTER the locks, not only before BEGIN.
    if (!OwnsCharacter(id) || !integration_.access->Authorize(id, intent.job_key, intent.plan_hash, false)) return kIdentityMismatch;
    uint64_t existing = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_step WHERE " + Key(intent.entitlement_key), existing)) return kRetry;
    if (existing) {
        Digest stored; uint64_t size = 0u, status = 0u, drained = 0u;
        if (!Header(db, id, intent.entitlement_key, stored, size, status, drained) || stored != hash || size != bytes.size()) return kConflict;
        if (!transaction.Commit()) return kRetry;
        Intent loaded; Digest loaded_hash;
        const Result result = Load(id, intent.entitlement_key, loaded, loaded_hash);
        Bytes loaded_bytes;
        return (result == kReady || result == kCompleted) && Encode(loaded, loaded_bytes) && loaded_bytes == bytes ? result : kConflict;
    }
    if (!transaction.Dml("INSERT INTO cn12_gm_reward_step(entitlement_key,payload_hash,payload_size,authenticated_uid,m_id,charac_no,server_group,"
            "character_unique,status,legacy_drained,domain_count,mail_count,expected_revision,created_at) SELECT " +
            Literal(intent.entitlement_key) + "," + Literal(hash) + "," + Number(bytes.size()) + "," + Number(id.authenticated_uid) + "," +
            Number(id.member_id) + "," + Number(id.character_no) + "," + Number(group_) + "," + Number(id.character_unique) +
            ",0,0," + Number(intent.domains.size()) + "," + Number(intent.mails.size()) + "," + Number(intent.expected_owner_revision) +
            ",NOW() FROM DUAL WHERE " + transaction.Predicate())) return kRetry;
    for (size_t offset = 0u; offset < bytes.size(); offset += kChunk) {
        const size_t size = bytes.size() - offset < kChunk ? bytes.size() - offset : kChunk;
        if (!transaction.Dml("INSERT INTO cn12_gm_reward_chunk(entitlement_key,ordinal,payload) SELECT " +
                Literal(intent.entitlement_key) + "," + Number(offset / kChunk) + ",UNHEX('" + Hex(&bytes[offset], size) +
                "') FROM DUAL WHERE " + transaction.Predicate())) return kRetry;
    }
    for (size_t i = 0; i < intent.mails.size(); ++i) {
        const MailIntent& mail = intent.mails[i];
        if (!transaction.Dml("INSERT INTO cn12_gm_reward_mail(entitlement_key,ordinal,receiver_charac_no,delivery_token,payload_hash,request_payload) SELECT " +
                Literal(intent.entitlement_key) + "," + Number(i) + "," + Number(id.character_no) + ",UNHEX('" + Hex(mail.delivery_token, 16u) +
                "')," + Literal(mail.payload_hash) + ",UNHEX('" + Hex(&mail.request[0], mail.request.size()) +
                "') FROM DUAL WHERE " + transaction.Predicate())) return kRetry;
    }
    for (size_t i = 0; i < intent.effects.size(); ++i) {
        const EffectIntent& effect = intent.effects[i];
        if (!transaction.Dml("INSERT INTO cn12_gm_reward_effect(entitlement_key,ordinal,effect_kind,business_key,payload_hash,effect_payload,owner_projection_hash,owner_projection) SELECT " +
                Literal(intent.entitlement_key) + "," + Number(i) + "," + Number(effect.kind) + "," + Literal(effect.business_key) + "," +
                Literal(effect.payload_hash) + ",UNHEX('" + Hex(&effect.payload[0], effect.payload.size()) + "')," + Literal(effect.owner_projection_hash) +
                ",UNHEX('" + Hex(&effect.owner_projection[0], effect.owner_projection.size()) + "') FROM DUAL WHERE " +
                transaction.Predicate())) return kRetry;
    }
    for (unsigned kind = 1u; kind <= 2u; ++kind) {
        const uint32_t owner = kind == 1u ? id.member_id : id.character_no;
        if (!transaction.Dml("UPDATE cn12_gm_reward_owner SET pending_key=" + Literal(intent.entitlement_key) + " WHERE " +
                OwnerKey(group_, kind, owner) + " AND pending_key IS NULL AND " + transaction.Predicate())) return kRetry;
    }
    if (!PendingOwners(db, intent) || !transaction.Commit()) return kRetry;
    // Commit confirmation reads exact persisted chunks, not only the hash.
    Intent loaded; Digest loaded_hash; Bytes loaded_bytes;
    const Result result = Load(id, intent.entitlement_key, loaded, loaded_hash);
    return result == kReady && loaded_hash == hash && Encode(loaded, loaded_bytes) && loaded_bytes == bytes ? kReady : kRetry;
}


Result MySQLRewardStore::Load(const Identity& id, const Digest& key, Intent& intent, Digest& hash) {
    if (!Configured(false) || !CompletionJournalSchemaReady(Db2()) || !OwnsCharacter(id)) return kIdentityMismatch;
    uint64_t size = 0u, status = 0u, drained = 0u;
    if (!Header(Db2(), id, key, hash, size, status, drained)) return kRetry;
    if (!Sql(Db2(), "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE " + Key(key) + " ORDER BY ordinal") || !Columns(Db2(), 2)) return kRetry;
    const int expected_chunks = static_cast<int>((size + kChunk - 1u) / kChunk);
    if (Db2()->get_n_rows() != expected_chunks) return kInvalid;
    Bytes bytes;
    for (int i = 0; i < expected_chunks; ++i) {
        unsigned ordinal = 0u; Bytes chunk;
        if (!Db2()->fetch() || !Db2()->get_uint(0, ordinal) || ordinal != static_cast<unsigned>(i) ||
            !ReadBinary(Db2(), 1, chunk, kChunk) || chunk.empty() || (i + 1 < expected_chunks && chunk.size() != kChunk)) return kInvalid;
        bytes.insert(bytes.end(), chunk.begin(), chunk.end());
    }
    Digest actual;
    if (bytes.size() != size || !Hash(bytes, actual) || actual != hash || !Decode(bytes, intent) || Validate(intent) != kReady ||
        intent.entitlement_key != key || !SameOwner(id, intent.accepted_identity) ||
        !integration_.access->Authorize(id, intent.job_key, intent.plan_hash, true)) return kIdentityMismatch;
    if (!ConfiguredAchievement(intent) || !ConfiguredAccountQuest(intent)) return kUnsupported;
    if (intent.encoding_version != 3u && !SchemaReady()) return kUnsupported;
    return status == 1u ? kCompleted : kReady;
}


Result MySQLRewardStore::CheckFence(const Intent& intent, const Digest& hash) {
    if (!Configured(!intent.mails.empty()) || !ConfiguredAchievement(intent) || !ConfiguredAccountQuest(intent)) return kUnsupported;
    Digest stored; uint64_t size = 0u, status = 0u, drained = 0u;
    if (!Header(Db2(), intent.accepted_identity, intent.entitlement_key, stored, size, status, drained) || stored != hash) return kConflict;
    if (status == 1u) {
        bool released = false;
        if (!ReleaseReceipt(Db2(), intent, hash, released)) return kRetry;
        if (released) return kReady;
    }
    return drained == 1u && PendingOwners(Db2(), intent) ? kReady : kFencePending;
}


Result MySQLRewardStore::MarkLegacyDrained(const FenceProof& proof) {
    Intent intent; Digest hash;
    Result result = Load(proof.current_identity, proof.entitlement_key, intent, hash);
    if (result != kReady && result != kCompleted) return result;
    if (hash != proof.payload_hash) return kConflict;
    if (result == kCompleted) {
        bool released = false;
        if (!ReleaseReceipt(Db2(), intent, hash, released)) return kRetry;
        if (released) return kCompleted;
    }
    if (!PendingOwners(Db2(), intent)) return kConflict;
    (void)Sql(Db2(), "UPDATE cn12_gm_reward_step SET legacy_drained=1 WHERE " + Key(proof.entitlement_key) +
        " AND payload_hash=" + Literal(hash) + " AND status=0");
    return CheckFence(intent, hash);
}


Result MySQLRewardStore::ReadDomain(const Identity& id, uint16_t domain, std::vector<Cell>& row) {
    if (!OwnsCharacter(id)) return kIdentityMismatch;
    if (domain == kAccountQuestState) {
        if (!Configured(false) || !integration_.account_quest_owner_installed || !integration_.account_quest_gate) return kUnsupported;
        return gm_account_quest_db::ReadDomain(Db2(), id, *integration_.account_quest_gate, row);
    }
    if (domain == kTitleBook || domain == kAchievement) {
        if (!Configured(false) || !integration_.achievement_owner_installed || !integration_.achievement_gate ||
            (domain == kTitleBook && !gm_achievement_db::SchemaReady(Db2()))) return kUnsupported;
        return gm_achievement_db::ReadDomain(Db2(), id, domain, row);
    }
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!Descriptor(domain, table, handle, columns)) return kUnsupported;
    return ReadRow(handle == 2u ? Db2() : Db3(), id, domain, row) ? kReady : kRetry;
}


Result MySQLRewardStore::ApplyDomain(const Intent& intent, const Digest& hash, uint32_t ordinal) {
    if (ordinal >= intent.domains.size()) return kInvalid;
    const Result fence = CheckFence(intent, hash);
    if (fence != kReady) return fence;
    if (intent.node_kind == 2u) {
        // op2 is already drained. Register every immutable business mail
        // before either player MyISAM domain, including restart/reply loss.
        if (intent.encoding_version != 3u) {
            const Result assets = gm_achievement_db::RegisterBusinessMails(Db2(), intent, hash, *integration_.achievement_gate);
            if (assets != kReady) return assets;
        }
        return gm_achievement_db::ApplyDomain(Db2(), intent, hash, ordinal, *integration_.achievement_gate);
    }
    if (intent.scope == 2u && intent.domains[ordinal].domain == kAccountQuestState)
        return gm_account_quest_db::ApplyDomain(Db2(), intent, hash, ordinal, *integration_.account_quest_gate);
    Digest stored_hash; uint64_t stored_size = 0u, status = 0u, drained = 0u;
    if (!Header(Db2(), intent.accepted_identity, intent.entitlement_key, stored_hash, stored_size, status, drained) || stored_hash != hash) return kConflict;
    if (status == 1u) {
        bool released = false;
        if (!ReleaseReceipt(Db2(), intent, hash, released)) return kRetry;
        if (released) return ReceiptExists(Db2(), intent, hash, 1u, ordinal) ? kReady : kInvalid;
        // Still-fenced terminal steps can repair a baseline MyISAM image
        // after process/storage recovery. Released steps may have progressed
        // normally and must never restore an old reward postimage.
    }
    const DomainIntent& row = intent.domains[ordinal];
    const char* table = 0; unsigned handle = 0u; std::vector<std::string> columns;
    if (!Descriptor(row.domain, table, handle, columns)) return kUnsupported;
    MySQL* db = handle == 2u ? Db2() : Db3(); std::vector<Cell> actual;
    if (!ReadRow(db, intent.accepted_identity, row.domain, actual)) return kRetry;
    if (actual != row.desired) {
        if (actual != row.expected) return kConflict;
        if (!CompareAndWrite(db, intent.accepted_identity, row)) return kRetry;
    }
    return RecordReceipt(Db2(), intent, hash, 1u, ordinal) ? kReady : kRetry;
}


Result MySQLRewardStore::ConfirmMail(const Intent& intent, const Digest& hash, uint32_t ordinal) {
    if (ordinal >= intent.mails.size()) return kInvalid;
    const MailIntent& mail = intent.mails[ordinal]; bool completed = false;
    if (!MailBarrier(Db3(), MailContextFor(intent, mail), mail.payload_hash, completed) || !completed) return kRetry;
    return RecordReceipt(Db2(), intent, hash, 2u, ordinal) ? kReady : kRetry;
}


Result MySQLRewardStore::ConfirmEffect(const Intent& intent, const Digest& hash, uint32_t ordinal) {
    if (ordinal >= intent.effects.size() || !integration_.access) return kInvalid;
    const Result fence = CheckFence(intent, hash);
    if (fence != kReady) return fence;
    if (ReceiptExists(Db2(), intent, hash, 3u, ordinal)) return kReady;
    const Result result = intent.node_kind == 2u ? gm_achievement_db::ConfirmEffect(Db2(), Db3(), intent.accepted_identity,
        intent.effects[ordinal], *integration_.achievement_gate) : intent.scope == 2u && intent.effects[ordinal].kind == kAccountQuestManifest ?
        gm_account_quest_db::ConfirmManifest(Db2(), intent.accepted_identity, intent.effects[ordinal], *integration_.account_quest_gate) :
        integration_.access->ConfirmEffect(intent.accepted_identity, intent.effects[ordinal]);
    if (result != kReady && result != kCompleted) return result;
    return RecordReceipt(Db2(), intent, hash, 3u, ordinal) ? kReady : kRetry;
}


Result MySQLRewardStore::Complete(const Intent& intent, const Digest& hash, Receipt& receipt) {
    if (!Configured(!intent.mails.empty()) || !ConfiguredAchievement(intent) || !ConfiguredAccountQuest(intent)) return kUnsupported;
    MySQL* db = Db2(); Digest before_hash; uint64_t before_size = 0u, before_status = 0u, before_drained = 0u;
    if (!Header(db, intent.accepted_identity, intent.entitlement_key, before_hash, before_size, before_status, before_drained) || before_hash != hash) return kConflict;
    bool before_released = false;
    if (before_status && !ReleaseReceipt(db, intent, hash, before_released)) return kRetry;
    // FLUSH TABLES implicitly commits on MySQL5.5. Obtain and seal native
    // storage proof BEFORE opening the journal finalization transaction.
    if (!before_released && !integration_.access->LegacyStorageDurable(intent.accepted_identity, intent.entitlement_key, hash)) return kFencePending;
    Transaction transaction(db);
    if (!transaction.Begin()) return kRetry;
    Digest stored; uint64_t size = 0u, status = 0u, drained = 0u;
    if (!Sql(db, "SELECT entitlement_key FROM cn12_gm_reward_step WHERE " + Key(intent.entitlement_key) + " FOR UPDATE") ||
        !Header(db, intent.accepted_identity, intent.entitlement_key, stored, size, status, drained) || stored != hash) return kConflict;
    for (uint32_t i = 0; i < intent.domains.size(); ++i) if (!ReceiptExists(db, intent, hash, 1u, i)) return kRetry;
    for (uint32_t i = 0; i < intent.mails.size(); ++i) if (!ReceiptExists(db, intent, hash, 2u, i)) return kRetry;
    for (uint32_t i = 0; i < intent.effects.size(); ++i) if (!ReceiptExists(db, intent, hash, 3u, i)) return kRetry;
    const Identity& id = intent.accepted_identity;
    bool released = false;
    if (status && !ReleaseReceipt(db, intent, hash, released)) return kRetry;
    if (!released) {
        if (!drained || !PendingOwners(db, intent)) return kConflict;
        for (size_t i = 0; i < intent.domains.size(); ++i) {
            const DomainIntent& row = intent.domains[i]; const char* table = 0; unsigned handle = 0u;
            if (row.domain == kAccountQuestState) {
                if (!gm_account_quest_db::ExactPostimage(Db2(), intent, hash)) return kConflict;
                continue;
            }
            if (intent.encoding_version == 3u && row.domain == kAchievement) {
                if (!gm_achievement_db::PostimagesConfirmed(Db2(), intent, hash)) return kConflict;
                continue;
            }
            std::vector<std::string> columns; std::vector<Cell> exact;
            if (!Descriptor(row.domain, table, handle, columns) || !ReadRow(handle == 2u ? Db2() : Db3(), id, row.domain, exact)) return kRetry;
            if (exact != row.desired) return kConflict;
        }
        for (size_t i = 0; i < intent.mails.size(); ++i) {
            bool mail_completed = false;
            if (!MailBarrier(Db3(), MailContextFor(intent, intent.mails[i]), intent.mails[i].payload_hash, mail_completed) || !mail_completed) return kRetry;
        }
        if (!integration_.access->LegacyStorageProofValid(intent.accepted_identity, intent.entitlement_key, hash)) return kFencePending;
    }
    if (!status) {
        for (unsigned kind = 1u; kind <= 2u; ++kind) {
            const uint32_t owner = kind == 1u ? id.member_id : id.character_no;
            uint64_t changed = 0u;
            if (!transaction.Dml("UPDATE cn12_gm_reward_owner SET revision=revision+1 WHERE " +
                    OwnerKey(group_, kind, owner) + " AND pending_key=" + Literal(intent.entitlement_key) +
                    " AND revision<18446744073709551615 AND " + transaction.Predicate(), &changed) || changed != 1u) return kConflict;
        }
        uint64_t changed = 0u;
        if (!transaction.Dml("UPDATE cn12_gm_reward_step SET status=1,completed_at=NOW() WHERE " + Key(intent.entitlement_key) +
                " AND payload_hash=" + Literal(hash) + " AND status=0 AND " + transaction.Predicate(), &changed) || changed != 1u) return kRetry;
    }
    if (!transaction.Commit()) return kRetry;
    if (!Header(db, id, intent.entitlement_key, stored, size, status, drained) || stored != hash || status != 1u) return kRetry;
    receipt.key = intent.entitlement_key; receipt.payload_hash = hash;
    // Receipt revision belongs to this step, not a later completed step.
    receipt.owner_revision = intent.expected_owner_revision + 1u;
    return kCompleted;
}


Result MySQLRewardStore::PendingForOwner(const Identity& id, std::vector<Digest>& keys) {
    keys.clear(); if (!OwnsCharacter(id) || !Configured(false)) return kIdentityMismatch;
    if (!Sql(Db2(), "SELECT s.entitlement_key FROM cn12_gm_reward_step s JOIN cn12_gm_reward_owner o ON o.pending_key=s.entitlement_key "
            "WHERE s.authenticated_uid=" + Number(id.authenticated_uid) + " AND s.m_id=" + Number(id.member_id) +
            " AND s.charac_no=" + Number(id.character_no) + " AND s.server_group=" + Number(group_) +
            " AND o.server_group=" + Number(group_) + " AND o.owner_kind=2 AND o.owner_id=" + Number(id.character_no) +
            " ORDER BY s.created_at,s.entitlement_key LIMIT 2") || !Columns(Db2(), 1)) return kRetry;
    if (Db2()->get_n_rows() > 1) return kConflict;
    while (Db2()->fetch()) { Digest key; if (!ReadDigest(Db2(), 0, key)) return kInvalid; keys.push_back(key); }
    return kReady;
}


Result MySQLRewardStore::ReleaseAfterProjection(const FenceProof& proof) {
    Intent intent; Digest hash;
    const Result loaded = Load(proof.current_identity, proof.entitlement_key, intent, hash);
    if (loaded != kCompleted) return loaded == kReady ? kFencePending : loaded;
    if (hash != proof.payload_hash) return kConflict;
    bool already_released = false;
    if (!ReleaseReceipt(Db2(), intent, hash, already_released)) return kRetry;
    if (already_released) {
        uint64_t pending = 0u;
        return Scalar(Db2(), "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE pending_key=" + Literal(proof.entitlement_key), pending) &&
            pending == 0u ? kReleased : kConflict;
    }
    if (!integration_.access->ProjectionRebased(proof.current_identity, proof.entitlement_key, proof.payload_hash)) return kFencePending;
    if (!integration_.access->LegacyStorageDurable(proof.current_identity, proof.entitlement_key, proof.payload_hash)) return kFencePending;
    MySQL* db = Db2(); Transaction transaction(db);
    if (!transaction.Begin()) return kRetry;
    const Identity& id = intent.accepted_identity;
    unsigned pending_count = 0u; bool foreign_pending = false;
    for (unsigned kind = 1u; kind <= 2u; ++kind) {
        const uint32_t owner = kind == 1u ? id.member_id : id.character_no;
        if (!Sql(db, "SELECT pending_key FROM cn12_gm_reward_owner WHERE " + OwnerKey(group_, kind, owner) + " FOR UPDATE") ||
            !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch()) return kRetry;
        if (db->is_valid_data(0)) {
            Digest pending; if (!ReadDigest(db, 0, pending)) return kConflict;
            if (pending == proof.entitlement_key) ++pending_count;
            else foreign_pending = true;
        }
    }
    // Another process may have committed this release while we waited for
    // the owner locks, and a later job may already own them. Its fence must
    // remain untouched; the permanent release receipt decides our replay.
    if (!ReleaseReceipt(db, intent, hash, already_released)) return kRetry;
    if (already_released) {
        if (pending_count) return kConflict;
        return transaction.Commit() ? kReleased : kRetry;
    }
    if (foreign_pending || pending_count != 2u) return kConflict;
    for (size_t i = 0; i < intent.domains.size(); ++i) {
        const DomainIntent& row = intent.domains[i]; const char* table = 0; unsigned handle = 0u;
        if (row.domain == kAccountQuestState) {
            if (!gm_account_quest_db::ExactPostimage(Db2(), intent, hash)) return kConflict;
            continue;
        }
        if (intent.encoding_version == 3u && row.domain == kAchievement) {
            if (!gm_achievement_db::PostimagesConfirmed(Db2(), intent, hash)) return kConflict;
            continue;
        }
        std::vector<std::string> columns; std::vector<Cell> exact;
        if (!Descriptor(row.domain, table, handle, columns) || !ReadRow(handle == 2u ? Db2() : Db3(), id, row.domain, exact)) return kRetry;
        if (exact != row.desired) return kConflict;
    }
    for (unsigned kind = 1u; kind <= 2u; ++kind) {
        const uint32_t owner = kind == 1u ? id.member_id : id.character_no; uint64_t changed = 0u;
        if (!transaction.Dml("UPDATE cn12_gm_reward_owner SET pending_key=NULL WHERE " + OwnerKey(group_, kind, owner) +
                " AND pending_key=" + Literal(proof.entitlement_key) + " AND " + transaction.Predicate(), &changed) || changed != 1u) return kConflict;
    }
    uint64_t changed = 0u;
    if (!transaction.Dml("UPDATE cn12_gm_reward_step SET released=1,released_at=NOW() WHERE " + Key(proof.entitlement_key) +
            " AND payload_hash=" + Literal(hash) + " AND status=1 AND released=0 AND " + transaction.Predicate(), &changed) || changed != 1u) return kRetry;
    if (!transaction.Commit()) return kRetry;
    uint64_t count = 0u;
    return ReleaseReceipt(db, intent, hash, already_released) && already_released &&
        Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE ((" + OwnerKey(group_, 1u, id.member_id) +
        ") OR (" + OwnerKey(group_, 2u, id.character_no) + ")) AND pending_key=" + Literal(proof.entitlement_key), count) && count == 0u ? kReleased : kRetry;
}


bool LegacySaveAllowed(MySQL* db, int group, uint32_t member, uint32_t character) {
    uint64_t count = 0u;
    if (group < 0 || group >= 18 || !member || !character) return false;
    return Scalar(db, "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE ((" + OwnerKey(group, 1u, member) +
        ") OR (" + OwnerKey(group, 2u, character) + ")) AND pending_key IS NOT NULL", count) && count == 0u;
}


MailAuthorization AuthorizeNativeMail(MySQL* db2, MySQL* db3,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
    if (!MailContext(context) || request.receiver_charac_no <= 0 || context.receiver_charac_no != static_cast<uint32_t>(request.receiver_charac_no) ||
        request.server_group != context.server_group || request.item_id != context.reward_item_id || request.gold < 0 ||
        (!request.item_id && !request.gold)) return kMailDenied;
    Bytes bytes(sizeof(request)); std::memcpy(&bytes[0], &request, sizeof(request)); Digest hash;
    if (!Hash(bytes, hash) || !Sql(db2, "SELECT s.status,s.legacy_drained,s.domain_count,m.request_payload,m.payload_hash,s.entitlement_key,s.payload_hash "
            "FROM cn12_gm_reward_mail m JOIN cn12_gm_reward_step s ON s.entitlement_key=m.entitlement_key WHERE m.receiver_charac_no=" +
            Number(context.receiver_charac_no) + " AND m.delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) +
            "') AND s.server_group=" + Number(context.server_group) + " LIMIT 2") || !Columns(db2, 7) || db2->get_n_rows() > 1) return kMailDenied;
    if (db2->get_n_rows() == 0) {
        // A dedicated, complete effect-ledger branch. It does not borrow an
        // ordinary token or widen the ordinary authorization predicate.
        if (!gm_achievement_db::AuthorizeNativeMail(db2, context, request)) return kMailDenied;
        bool completed = false;
        if (MailBarrier(db3, context, hash, completed) && completed) return kMailDelivered;
        uint64_t pending = 0u;
        return Scalar(db2, "SELECT COUNT(*) FROM cn12_gm_reward_business_mail m JOIN cn12_gm_reward_step s ON s.entitlement_key=m.entitlement_key "
            "WHERE m.charac_no=" + Number(context.receiver_charac_no) + " AND m.server_group=" + Number(context.server_group) +
            " AND m.delivery_token=UNHEX('" + Hex(context.delivery_token, 16u) + "') AND m.payload_hash=" + Literal(hash) +
            " AND s.status=0 AND s.released=0", pending) && pending == 1u ? kMailReady : kMailDenied;
    }
    if (!db2->fetch()) return kMailDenied;
    unsigned status = 0u, drained = 0u, domains = 0u; Bytes stored_bytes; Digest stored, key, step_hash;
    if (!db2->get_uint(0, status) || status > 1u || !db2->get_uint(1, drained) || drained != 1u ||
        !db2->get_uint(2, domains) || domains > 7u || !ReadBinary(db2, 3, stored_bytes, 364u) || stored_bytes != bytes ||
        !ReadDigest(db2, 4, stored) || stored != hash || !ReadDigest(db2, 5, key) || !ReadDigest(db2, 6, step_hash)) return kMailDenied;
    uint64_t confirmed = 0u;
    if (!Scalar(db2, "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE " + Key(key) + " AND payload_hash=" + Literal(step_hash) +
        " AND receipt_kind=1", confirmed) || confirmed != domains) return kMailDenied;
    bool completed = false;
    if (MailBarrier(db3, context, hash, completed) && completed) return kMailDelivered;
    return status == 0u ? kMailReady : kMailDenied;
}


bool ReserveNativeMail(MySQL* db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, const Digest& hash) {
    if (!MailContext(context)) return false;
    uint64_t connection = 0u; if (!Session(db, connection)) return false;
    (void)Sql(db, "INSERT IGNORE INTO cn12_gm_mail_barrier(receiver_charac_no,delivery_token,server_group,consumer,payload_hash,completed,created_at) "
        "SELECT " + Number(context.receiver_charac_no) + ",UNHEX('" + Hex(context.delivery_token, 16u) + "')," + Number(context.server_group) +
        ",11," + Literal(hash) + ",0,NOW() FROM DUAL WHERE CONNECTION_ID()=" + Number(connection));
    bool completed = false;
    return Connection(db, connection) && MailBarrier(db, context, hash, completed);
}


bool CompleteNativeMail(MySQL* db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, const Digest& hash,
                        const NativeMailDurabilityGate& durability) {
    bool completed = false;
    if (!MailBarrier(db, context, hash, completed)) return false;
    if (completed) return true;
    if (!durability.Confirmed(context, hash)) return false;
    // This hook is deliberately AFTER the native owner's exact postal and
    // letter field-by-field readback. No generic enqueue or reply may call it.
    uint64_t connection = 0u; if (!Session(db, connection)) return false;
    (void)Sql(db, "UPDATE cn12_gm_mail_barrier SET completed=1,completed_at=NOW() WHERE " + MailKey(context) +
        " AND server_group=" + Number(context.server_group) + " AND consumer=11 AND payload_hash=" + Literal(hash) +
        " AND completed=0 AND CONNECTION_ID()=" + Number(connection));
    return Connection(db, connection) && MailBarrier(db, context, hash, completed) && completed;
}


bool BuildVisibleMailCondition(MySQL* db, bool letter, std::string& condition) {
    condition.clear(); uint64_t count = 0u;
    if (!Scalar(db, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND "
        "table_name='cn12_gm_mail_barrier' AND engine='InnoDB'", count) || count != 1u) return false;
    const std::string table = letter ? "letter" : "postal";
    const std::string receiver = table + (letter ? ".charac_no" : ".receive_charac_no");
    const std::string match = "b.receiver_charac_no=" + receiver + " AND b.delivery_token=" + table + ".native_delivery_token_0828";
    condition = "(NOT EXISTS(SELECT 1 FROM cn12_gm_mail_barrier b WHERE " + match +
        ") OR EXISTS(SELECT 1 FROM cn12_gm_mail_barrier b WHERE " + match +
        " AND b.consumer=11 AND b.payload_hash=" + table + ".native_delivery_payload_sha256_0828 AND b.completed=1))";
    return true;
}


}  // namespace gm_reward_db
