#include "old_data/db/avatar_aura/dream_avatar_bind_db.h"
#include "common/config.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_game/economy/inventory/inventory.h"
#ifdef _WIN32
#include "third_party/windows_mysql.h"
#else
#include "third_party/mysql55_abi/mysql.h"
#endif

#include <climits>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <zlib.h>

extern int compress_zip(char*, unsigned int&, const char*, unsigned int);

namespace dream_avatar_bind_db {

// Layout-neutral friend owner of this feature's native session. It never
// calls the legacy wrapper's automatic retry/reopen path. The only MySQL.h
// change is the friend declaration; no member, vtable or old provider changes.
struct NativeAccess {
    struct PinState {
        MYSQL* handle;
        unsigned long connection;
        std::thread::id owner;
        my_bool reconnect;
        unsigned depth;
        bool broken;
    };

    static_assert(sizeof(void*) == 4u, "dream native SQL owner is i386 only");
    static_assert(sizeof(MySQL) == 270476u, "legacy MySQL extent must not change");
    static_assert(offsetof(MySQL, mysql_handle_) == 4u, "legacy native handle layout");
    static_assert(offsetof(MySQL, result_) == 8u, "legacy result layout");
    static_assert(offsetof(MySQL, row_) == 12u, "legacy row layout");
    static_assert(offsetof(MySQL, lengths_) == 16u, "legacy lengths layout");
    static_assert(offsetof(MySQL, query_) == 28u, "legacy query layout");
    static_assert(offsetof(MySQL, query_length_) == 270376u, "legacy query length layout");


    static std::map<MySQL*, PinState>& Pins() {
        static std::map<MySQL*, PinState> pins;
        return pins;
    }


    static std::mutex& Gate() {
        static std::mutex gate;
        return gate;
    }


    static bool Connected(MYSQL* handle, bool require_ready = true) {
        const unsigned long version = mysql_get_client_version();
#ifdef _WIN32
        // Native Windows uses the pinned Connector/C SDK and its MSVC ABI.
        // Match that exact header/DLL version rather than the Linux 5.5
        // family; all connection, thread and transaction checks stay active.
        const bool supported_version = version == LIBMYSQL_VERSION_ID;
#else
        const bool supported_version = version >= 50500u && version < 50600u;
#endif
        return supported_version && handle &&
               handle->net.vio && handle->server_version &&
               handle->protocol_version == PROTOCOL_VERSION &&
               (!require_ready || handle->status == MYSQL_STATUS_READY) && mysql_thread_id(handle) != 0u;
    }


    static bool Matches(MySQL* db, const PinState& pin, bool require_ready = true) {
        MYSQL* handle = db ? static_cast<MYSQL*>(db->mysql_handle_) : 0;
        return !pin.broken && handle == pin.handle && pin.owner == std::this_thread::get_id() &&
               Connected(handle, require_ready) && mysql_thread_id(handle) == pin.connection && !handle->reconnect;
    }


    static bool Pin(MySQL* db) {
        std::lock_guard<std::mutex> guard(Gate());
        if (!db) return false;
        MYSQL* handle = static_cast<MYSQL*>(db->mysql_handle_);
        std::map<MySQL*, PinState>::iterator found = Pins().find(db);
        if (found != Pins().end()) {
            if (!Matches(db, found->second) || found->second.depth == UINT_MAX) return false;
            ++found->second.depth;
            return true;
        }
        // Never join or implicitly commit a transaction owned by another
        // native DB caller, including an autocommit=0 session with no rows yet.
        if (!Connected(handle) || (handle->server_status & SERVER_STATUS_IN_TRANS) ||
            !(handle->server_status & SERVER_STATUS_AUTOCOMMIT)) return false;
        const my_bool previous = handle->reconnect;
        const my_bool disabled = 0;
        if (mysql_options(handle, MYSQL_OPT_RECONNECT, &disabled) != 0 || handle->reconnect)
            return false;
        PinState state = {handle, mysql_thread_id(handle), std::this_thread::get_id(), previous, 1u, false};
        try {
            Pins().insert(std::make_pair(db, state));
        } catch (...) {
            (void)mysql_options(handle, MYSQL_OPT_RECONNECT, &previous);
            return false;
        }
        return true;
    }


    static bool Intact(MySQL* db) {
        std::lock_guard<std::mutex> guard(Gate());
        const std::map<MySQL*, PinState>::const_iterator found = Pins().find(db);
        return found != Pins().end() && Matches(db, found->second);
    }


    static bool QueryIdentityIntact(MySQL* db) {
        std::lock_guard<std::mutex> guard(Gate());
        const std::map<MySQL*, PinState>::const_iterator found = Pins().find(db);
        return found != Pins().end() && Matches(db, found->second, false);
    }


    static bool Rebuild(MySQL* db, const PinState& state) {
        MYSQL* old = static_cast<MYSQL*>(db->mysql_handle_);
        if (!old || old != state.handle) return false;
        // Capture only this already-bound route before close. Credentials
        // never enter query text, command lines or diagnostics. Reconnect is
        // connection repair only: query_length_ is cleared and no statement
        // from the failed operation is retried.
        const std::string host = old->host ? old->host : "";
        const std::string user = old->user ? old->user : "";
        const std::string password = old->passwd ? old->passwd : "";
        const std::string database = old->db ? old->db : "";
        const std::string socket = old->unix_socket ? old->unix_socket : "";
        const char* charset_name = mysql_character_set_name(old);
        const std::string charset = charset_name ? charset_name : "";
        const unsigned port = old->port;
        if (db->result_) mysql_free_result(static_cast<MYSQL_RES*>(db->result_));
        db->result_ = 0;
        db->row_ = 0;
        db->lengths_ = 0;
        db->rows_ = 0;
        db->fields_ = 0;
        db->query_length_ = 0;
        db->query_[0] = 0;
        db->db_error_ = 2006;
        mysql_close(old);
        MYSQL* replacement = mysql_init(0);
        db->mysql_handle_ = replacement;
        if (!replacement) return false;
        const unsigned timeout = 5u;
        const my_bool disabled = 0;
        if (mysql_options(replacement, MYSQL_OPT_CONNECT_TIMEOUT, &timeout) ||
            mysql_options(replacement, MYSQL_OPT_READ_TIMEOUT, &timeout) ||
            mysql_options(replacement, MYSQL_OPT_WRITE_TIMEOUT, &timeout) ||
            mysql_options(replacement, MYSQL_OPT_RECONNECT, &disabled) ||
            !mysql_real_connect(replacement, host.empty() ? 0 : host.c_str(),
                user.c_str(), password.c_str(), database.empty() ? 0 : database.c_str(),
                port, socket.empty() ? 0 : socket.c_str(), 0) ||
            (!charset.empty() && mysql_set_character_set(replacement, charset.c_str())) ||
            mysql_options(replacement, MYSQL_OPT_RECONNECT, &state.reconnect)) return false;
        return Connected(replacement) && replacement->reconnect == state.reconnect;
    }


    static bool InTransaction(MySQL* db, bool& active) {
        active = false;
        if (!Intact(db)) return false;
        MYSQL* handle = static_cast<MYSQL*>(db->mysql_handle_);
        active = (handle->server_status & SERVER_STATUS_IN_TRANS) != 0u;
        return true;
    }


    static bool Unpin(MySQL* db) {
        std::lock_guard<std::mutex> guard(Gate());
        std::map<MySQL*, PinState>::iterator found = Pins().find(db);
        if (found == Pins().end() || found->second.owner != std::this_thread::get_id()) return false;
        const bool intact = Matches(db, found->second);
        if (found->second.depth > 1u) {
            --found->second.depth;
            return intact;
        }
        const PinState state = found->second;
        Pins().erase(found);
        if (static_cast<MYSQL*>(db->mysql_handle_) != state.handle) return false;
        if (!intact) {
            (void)Rebuild(db, state);
            return false;
        }
        const bool restored = mysql_options(state.handle, MYSQL_OPT_RECONNECT, &state.reconnect) == 0 &&
                              state.handle->reconnect == state.reconnect;
        return intact && restored;
    }


    static bool Exec(MySQL* db) {
        if (!Intact(db) || db->query_length_ <= 0 || db->query_length_ > 24575 ||
            db->query_[db->query_length_] != 0 ||
            std::memchr(db->query_, 0, static_cast<size_t>(db->query_length_))) return false;
        MYSQL* handle = static_cast<MYSQL*>(db->mysql_handle_);
        if (db->result_) mysql_free_result(static_cast<MYSQL_RES*>(db->result_));
        db->result_ = 0;
        db->row_ = 0;
        db->lengths_ = 0;
        db->rows_ = 0;
        db->fields_ = 0;
        const int error = mysql_real_query(handle, db->query_, db->query_length_);
        db->db_error_ = static_cast<int>(mysql_errno(handle));
        // mysql_real_query leaves SELECT in MYSQL_STATUS_GET_RESULT until
        // store_result consumes it. Enforce identity here, READY only below.
        if (error || !QueryIdentityIntact(db)) return false;
        MYSQL_RES* result = mysql_store_result(handle);
        if (!result) return mysql_field_count(handle) == 0u && mysql_errno(handle) == 0u && Intact(db);
        const my_ulonglong count = mysql_num_rows(result);
        if (count > UINT_MAX) {
            mysql_free_result(result);
            return false;
        }
        db->result_ = result;
        db->rows_ = static_cast<unsigned int>(count);
        db->fields_ = mysql_num_fields(result);
        return Intact(db);
    }


    static void Quarantine(MySQL* db) {
        if (!db) return;
        std::lock_guard<std::mutex> guard(Gate());
        const std::map<MySQL*, PinState>::iterator found = Pins().find(db);
        if (found != Pins().end() && found->second.owner == std::this_thread::get_id())
            found->second.broken = true;
        // Intact now rejects any further feature SQL. The last Unpin repairs
        // this native connection once, after all nested feature owners leave.
    }
};

namespace {

const char kTable[] = "dream_avatar_bind_outbox";
const unsigned kPartBytes = 8000u;
const unsigned kRequestParts = 6u;
const unsigned kPrimaryBytes = oldsrv::config::kMainInventoryPrimaryItemCount *
                               oldsrv::config::kInventoryItemRecordSize;
const unsigned kExpandedBytes = kInventoryBytes - kPrimaryBytes;

static_assert(sizeof(ApplyRequest) <= kPartBytes * kRequestParts,
              "durable intent must fit its bounded six-part schema");
static_assert(sizeof(Inven_Item) == oldsrv::config::kInventoryItemRecordSize,
              "main-bag CAS must retain the full native item record");

struct Stored {
    Stored() : exists(false), state(0u), created_ui_id(0u), reg_date(0) {}
    bool exists;
    unsigned state;
    uint32_t created_ui_id;
    int32_t reg_date;
    ApplyRequest request;
};

struct AvatarRow {
    uint32_t ui_id;
    uint32_t item_id;
    unsigned slot;
    unsigned stat;
    unsigned lock;
    int expire;
    int option;
    int reg_date;
    unsigned hidden;
    unsigned endurance;
    int colors[2];
    char agency[kAgencyBytes];
    char target_agency[kAgencyBytes];
    stAvatarEmblemInfo_t emblem;
};


bool ValidHeader(const Header& h, unsigned operation) {
    return h.magic == kMagic && h.version == kVersion &&
           h.operation == operation && h.reserved == 0u &&
           h.operation_token != 0u && h.server_group >= 0 &&
           h.server_group < 18 && h.owner_user_idx >= 0 &&
           h.account_id != 0u && h.charac_no != 0u &&
           h.session_generation != 0u;
}


std::string Hex(const void* bytes, size_t count) {
    const unsigned char* input = static_cast<const unsigned char*>(bytes);
    const char digits[] = "0123456789abcdef";
    std::string result(count * 2u, '0');
    for (size_t i = 0; i < count; ++i) {
        result[2u * i] = digits[input[i] >> 4u];
        result[2u * i + 1u] = digits[input[i] & 15u];
    }
    return result;
}


bool Digest(const void* bytes, size_t count, uint8_t output[32]) {
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(static_cast<const unsigned char*>(bytes),
        static_cast<int>(count), output, 32) == CHECKSUM_RESULT_OK;
}


bool Sql(MySQL* db, const char* query) {
    return db && NativeAccess::Intact(db) &&
           db->set_query("%s", query) && NativeAccess::Exec(db) &&
           NativeAccess::Intact(db);
}


class Session {
public:
    explicit Session(MySQL* db) : db_(db), pinned_(false), transaction_(false) {
        pinned_ = db_ && NativeAccess::Pin(db_);
    }


    ~Session() {
        bool ok = true;
        if (transaction_) ok = Sql(db_, "ROLLBACK");
        if (pinned_) ok = NativeAccess::Unpin(db_) && ok;
        if (!ok && db_) (void)NativeAccess::Quarantine(db_);
    }


    bool Ready() const { return pinned_ && NativeAccess::Intact(db_); }


    bool Begin() {
        bool active = false;
        if (!Ready() || transaction_ || !NativeAccess::InTransaction(db_, active) ||
            active || !Sql(db_, "START TRANSACTION")) return false;
        transaction_ = true;
        return true;
    }


    bool Commit() {
        if (!transaction_ || !Sql(db_, "COMMIT")) return false;
        transaction_ = false;
        return true;
    }


    bool Rollback() {
        if (!transaction_) return true;
        if (!Sql(db_, "ROLLBACK")) return false;
        transaction_ = false;
        return true;
    }

private:
    MySQL* db_;
    bool pinned_;
    bool transaction_;
};


class CharacterLease {
public:
    CharacterLease(MySQL* db, int group, uint32_t character, bool already_owned = false)
        : db_(db), owned_(false), borrowed_(already_owned) {
        std::snprintf(name_, sizeof(name_), "cn12_dream_avatar:%02d:%u", group, character);
        if (borrowed_) return;
        if (db_ && NativeAccess::Intact(db_) &&
            db_->set_query("SELECT GET_LOCK('%s',0)", name_) && NativeAccess::Exec(db_) &&
            db_->get_n_rows() == 1 && db_->fetch()) {
            unsigned acquired = 0u;
            owned_ = db_->get_uint(0, acquired) && acquired == 1u &&
                     NativeAccess::Intact(db_);
        }
    }


    ~CharacterLease() {
        if (!owned_) return;
        unsigned released = 0u;
        if (!NativeAccess::Intact(db_) ||
            !db_->set_query("SELECT RELEASE_LOCK('%s')", name_) || !NativeAccess::Exec(db_) ||
            db_->get_n_rows() != 1 || !db_->fetch() || !db_->get_uint(0, released) ||
            released != 1u) (void)NativeAccess::Quarantine(db_);
    }


    bool Ready() const { return (owned_ || borrowed_) && NativeAccess::Intact(db_); }

private:
    MySQL* db_;
    char name_[64];
    bool owned_;
    bool borrowed_;
};


// Missing additive schema disables the feature without breaking old logins.
// Any present but non-InnoDB journal is unsafe, including for recovery.
int Schema(MySQL* db) {
    if (!Sql(db, "SELECT ENGINE FROM information_schema.tables WHERE "
                 "table_schema=DATABASE() AND table_name='dream_avatar_bind_outbox'"))
        return -1;
    if (db->get_n_rows() == 0) return 0;
    char engine[16] = {};
    if (db->get_n_rows() != 1 || !db->fetch() ||
        !db->get_str(0, engine, sizeof(engine)) || std::strcmp(engine, "InnoDB"))
        return -1;
    return 1;
}


bool Owner(MySQL* identity, const Header& h) {
    Session identity_session(identity);
    if (!identity_session.Ready()) return false;
    if (!identity || !identity->set_query(
        "SELECT m_id FROM charac_info WHERE charac_no=%u LIMIT 2", h.charac_no) ||
        !NativeAccess::Exec(identity) || identity->get_n_rows() != 1 || !identity->fetch())
        return false;
    unsigned account = 0u;
    return identity->get_uint(0, account) && account == h.account_id;
}


bool ReadStored(MySQL* db, int group, uint64_t token, Stored& stored) {
    stored.exists = false;
    if (!db->set_query("SELECT state,created_ui_id,created_reg_date,request_sha,"
        "request_0,request_1,request_2,request_3,request_4,request_5 FROM %s "
        "WHERE server_group=%d AND operation_token=%llu LIMIT 2 FOR UPDATE",
        kTable, group, static_cast<unsigned long long>(token)) ||
        !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    if (!db->get_n_rows()) return true;
    uint8_t expected_digest[32] = {};
    if (db->get_n_rows() != 1 || !db->fetch() ||
        !db->get_uint(0, stored.state) || stored.state > 2u ||
        !db->get_uint(1, stored.created_ui_id) ||
        !db->get_int(2, stored.reg_date) ||
        (stored.state >= 1u && (!stored.created_ui_id || stored.reg_date <= 0)) ||
        db->get_binary_length(3) != 32 ||
        !db->get_binary(3, expected_digest, 32)) return false;
    size_t offset = 0u;
    for (unsigned part = 0; part < kRequestParts; ++part) {
        const size_t remaining = sizeof(stored.request) - offset;
        const unsigned expected = remaining > kPartBytes ? kPartBytes :
                                  static_cast<unsigned>(remaining);
        if (db->get_binary_length(4 + part) != static_cast<int>(expected) ||
            (expected && !db->get_binary(4 + part,
                reinterpret_cast<char*>(&stored.request) + offset, expected)))
            return false;
        offset += expected;
    }
    uint8_t actual_digest[32] = {};
    if (offset != sizeof(stored.request) || !ValidateRequest(stored.request) ||
        stored.request.header.server_group != group || stored.request.header.operation_token != token ||
        !Digest(&stored.request, sizeof(stored.request), actual_digest) ||
        std::memcmp(actual_digest, expected_digest, 32) != 0) return false;
    stored.exists = true;
    return true;
}


bool InsertIntent(MySQL* db, const ApplyRequest& r) {
    uint8_t digest[32] = {};
    if (!Digest(&r, sizeof(r), digest)) return false;
    const std::string hash = Hex(digest, sizeof(digest));
    if (!db->set_query("INSERT INTO %s(server_group,operation_token,m_id,charac_no,"
        "request_sha,state,created_ui_id,created_reg_date,request_0,request_1,"
        "request_2,request_3,request_4,request_5,created_at,updated_at) "
        "VALUES(%d,%llu,%u,%u,X'%s',0,0,0,'','','','','','',NOW(),NOW())",
        kTable, r.header.server_group,
        static_cast<unsigned long long>(r.header.operation_token),
        r.header.account_id, r.header.charac_no, hash.c_str()) ||
        !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    const char* bytes = reinterpret_cast<const char*>(&r);
    for (unsigned part = 0; part < kRequestParts; ++part) {
        const size_t offset = static_cast<size_t>(part) * kPartBytes;
        const size_t remaining = offset < sizeof(r) ? sizeof(r) - offset : 0u;
        const size_t length = remaining > kPartBytes ? kPartBytes : remaining;
        const std::string value = Hex(bytes + (offset < sizeof(r) ? offset : sizeof(r)), length);
        if (!db->set_query("UPDATE %s SET request_%u=X'%s' WHERE server_group=%d "
            "AND operation_token=%llu AND state=0", kTable, part, value.c_str(),
            r.header.server_group, static_cast<unsigned long long>(r.header.operation_token)) ||
            !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    }
    return true;
}


bool ReadBlob(MySQL* db, int column, unsigned expected, std::vector<uint8_t>& raw) {
    const int size = db->get_binary_length(column);
    if (size < 4 || static_cast<unsigned>(size) > compressBound(expected) + 4u)
        return false;
    std::vector<uint8_t> encoded(static_cast<size_t>(size));
    if (!db->get_binary(column, &encoded[0], size)) return false;
    uint32_t declared = 0u;
    std::memcpy(&declared, &encoded[0], 4);
    if ((declared & 0x3fffffffu) != expected) return false;
    raw.assign(expected, 0u);
    uLongf decoded = expected;
    return uncompress(&raw[0], &decoded, &encoded[4], size - 4) == Z_OK &&
           decoded == expected;
}


bool ReadBag(MySQL* db, uint32_t character, std::vector<uint8_t>& raw,
             unsigned& expansion) {
    if (!db->set_query("SELECT i.inventory,e.jewel,i.avatar_inventory_expansion_slot_count "
        "FROM inventory i JOIN charac_inven_expand e ON e.charac_no=i.charac_no "
        "WHERE i.charac_no=%u LIMIT 2", character) || !NativeAccess::Exec(db) ||
        !NativeAccess::Intact(db) || db->get_n_rows() != 1 || !db->fetch()) return false;
    std::vector<uint8_t> primary, expanded;
    if (!ReadBlob(db, 0, kPrimaryBytes, primary) ||
        !ReadBlob(db, 1, kExpandedBytes, expanded) ||
        !db->get_uint(2, expansion)) return false;
    raw = primary;
    raw.insert(raw.end(), expanded.begin(), expanded.end());
    return raw.size() == kInventoryBytes;
}


bool WriteBagPart(MySQL* db, const char* table, const char* column,
                  uint32_t character, const uint8_t* raw, unsigned size) {
    std::vector<char> encoded(static_cast<size_t>(compressBound(size)) + 4u);
    unsigned length = static_cast<unsigned>(encoded.size());
    if (compress_zip(&encoded[0], length, reinterpret_cast<const char*>(raw), size) != 1 ||
        length < 4u || length > encoded.size()) return false;
    encoded.resize(length);
    for (size_t offset = 0; offset < encoded.size(); offset += kPartBytes) {
        const size_t remaining = encoded.size() - offset;
        const std::string part = Hex(&encoded[offset],
            remaining > kPartBytes ? kPartBytes : remaining);
        const bool formatted = offset == 0u
            ? db->set_query("UPDATE %s SET %s=X'%s' WHERE charac_no=%u",
                table, column, part.c_str(), character)
            : db->set_query("UPDATE %s SET %s=CONCAT(%s,X'%s') WHERE charac_no=%u",
                table, column, column, part.c_str(), character);
        if (!formatted || !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    }
    return true;
}


bool ReadAvatar(MySQL* db, const char* predicate, AvatarRow& row, bool& found) {
    std::memset(&row, 0, sizeof(row));
    found = false;
    if (!db->set_query("SELECT ui_id,it_id,slot,stat,item_lock_key,"
        "IF(expire_date IN ('9999-12-31 23:59:59','0000-00-00 00:00:00'),0,"
        "UNIX_TIMESTAMP(expire_date)),ability_no,COALESCE(UNIX_TIMESTAMP(reg_date),0),"
        "ipg_agency_no,to_ipg_agency_no,jewel_socket,hidden_option,emblem_endurance,"
        "COALESCE(color1,0),COALESCE(color2,0) FROM user_items WHERE %s LIMIT 2",
        predicate) || !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    if (!db->get_n_rows()) return true;
    if (db->get_n_rows() != 1 || !db->fetch() ||
        !db->get_uint(0, row.ui_id) || row.ui_id == 0u || row.ui_id > 0x7fffffffu ||
        !db->get_uint(1, row.item_id) || !db->get_uint(2, row.slot) ||
        !db->get_uint(3, row.stat) || !db->get_uint(4, row.lock) ||
        !db->get_int(5, row.expire) || !db->get_int(6, row.option) ||
        !db->get_int(7, row.reg_date) ||
        !db->get_str(8, row.agency, sizeof(row.agency)) ||
        !db->get_str(9, row.target_agency, sizeof(row.target_agency)) ||
        !db->get_uint(11, row.hidden) || !db->get_uint(12, row.endurance) ||
        !db->get_int(13, row.colors[0]) || !db->get_int(14, row.colors[1])) return false;
    const int emblem_bytes = db->get_binary_length(10);
    if (emblem_bytes < 0 || emblem_bytes > static_cast<int>(sizeof(row.emblem)) ||
        (emblem_bytes && !db->get_binary(10, &row.emblem, emblem_bytes))) return false;
    found = true;
    return true;
}


bool MaterialMatches(const AvatarRow& row, const Material& material,
                     const CreatedAvatar& created, bool consumed) {
    return row.ui_id == material.ui_id && row.item_id == material.item_id &&
           row.slot == material.slot && row.lock == material.item_lock_key &&
           row.expire == material.expire_date &&
           std::memcmp(row.agency, material.ipg_agency_no, kAgencyBytes) == 0 &&
           row.stat == (consumed ? 1u : material.stat) &&
           (!consumed || std::memcmp(row.target_agency,
                                    created.ipg_agency_no, kAgencyBytes) == 0);
}


bool CreatedMatches(const AvatarRow& row, const CreatedAvatar& created) {
    return row.item_id == created.item_id && row.slot == created.slot &&
           row.stat == 0u && row.lock == 0u && row.expire == created.expire_date &&
           static_cast<uint8_t>(row.option) == created.option &&
           row.hidden == created.hidden_option && row.endurance == created.emblem_endurance &&
           row.colors[0] == static_cast<int16_t>(created.expansion.avatar_expansion[0]) &&
           row.colors[1] == static_cast<int16_t>(created.expansion.avatar_expansion[1]) &&
           std::memcmp(row.emblem.sockets, created.emblem.sockets, sizeof(row.emblem)) == 0 &&
           std::memcmp(row.agency, created.ipg_agency_no, kAgencyBytes) == 0;
}


bool ReadMaterial(MySQL* db, const ApplyRequest& r, unsigned index,
                  AvatarRow& row) {
    char predicate[160] = {};
    std::snprintf(predicate, sizeof(predicate), "ui_id=%u AND charac_no=%u",
                  r.materials[index].ui_id, r.header.charac_no);
    bool found = false;
    return ReadAvatar(db, predicate, row, found) && found;
}


bool ReadCreated(MySQL* db, const ApplyRequest& r, AvatarRow& row, bool& found) {
    const std::string agency = Hex(r.created.ipg_agency_no,
                                  std::strlen(r.created.ipg_agency_no));
    char predicate[256] = {};
    std::snprintf(predicate, sizeof(predicate), "charac_no=%u AND ipg_agency_no=X'%s'",
                  r.header.charac_no, agency.c_str());
    return ReadAvatar(db, predicate, row, found);
}


bool VerifyMaterials(MySQL* db, const ApplyRequest& r, bool consumed) {
    for (unsigned i = 0; i < kMaterialCount; ++i) {
        AvatarRow row;
        if (!ReadMaterial(db, r, i, row) || !MaterialMatches(row, r.materials[i], r.created, consumed))
            return false;
    }
    return true;
}


bool VerifySlots(MySQL* db, const ApplyRequest& r, bool consumed) {
    for (unsigned i = 0; i < kMaterialCount; ++i) {
        if (!db->set_query("SELECT COUNT(*) FROM user_items WHERE charac_no=%u "
            "AND slot=%u AND stat=0", r.header.charac_no,
            static_cast<unsigned>(r.materials[i].slot)) || !NativeAccess::Exec(db) ||
            !NativeAccess::Intact(db) || db->get_n_rows() != 1 || !db->fetch()) return false;
        unsigned count = 0u;
        const unsigned expected = !consumed || r.materials[i].slot == r.created.slot ? 1u : 0u;
        if (!db->get_uint(0, count) || count != expected) return false;
    }
    return true;
}


bool ApplyDomain(MySQL* db, const ApplyRequest& r, uint32_t& created_ui_id,
                 int32_t& created_reg_date) {
    const std::string agency = Hex(r.created.ipg_agency_no, std::strlen(r.created.ipg_agency_no));
    for (unsigned i = 0; i < kMaterialCount; ++i) {
        AvatarRow row;
        if (!ReadMaterial(db, r, i, row)) return false;
        if (MaterialMatches(row, r.materials[i], r.created, true)) continue;
        if (!MaterialMatches(row, r.materials[i], r.created, false) ||
            !db->set_query("UPDATE user_items SET stat=1,to_ipg_agency_no=X'%s',m_time=NOW() "
                "WHERE ui_id=%u AND charac_no=%u AND it_id=%u AND slot=%u "
                "AND stat=0 AND item_lock_key=0", agency.c_str(), row.ui_id,
                r.header.charac_no, row.item_id, row.slot) || !NativeAccess::Exec(db) ||
            !NativeAccess::Intact(db) || db->getAffectedRowCount() != 1u) return false;
    }
    AvatarRow output;
    bool exists = false;
    if (!ReadCreated(db, r, output, exists)) return false;
    if (!exists) {
        // The token-derived agency is the deterministic insertion identity.
        // A failed/ambiguous INSERT is never immediately retried: recovery
        // first reads this identity and rejects duplicate/mismatched rows.
        const std::string sockets = Hex(&r.created.emblem, sizeof(r.created.emblem));
        if (!db->set_query("INSERT INTO user_items(charac_no,slot,it_id,expire_date,"
            "obtain_from,reg_date,ability_no,ipg_agency_no,stat,jewel_socket,"
            "item_lock_key,hidden_option,emblem_endurance,color1,color2) "
            "VALUES(%u,%u,%u,'9999-12-31 23:59:59',0,NOW(),%d,X'%s',0,X'%s',0,%u,%u,%d,%d)",
            r.header.charac_no, static_cast<unsigned>(r.created.slot), r.created.item_id,
            static_cast<int>(static_cast<int8_t>(r.created.option)), agency.c_str(), sockets.c_str(),
            static_cast<unsigned>(r.created.hidden_option), static_cast<unsigned>(r.created.emblem_endurance),
            static_cast<int>(static_cast<int16_t>(r.created.expansion.avatar_expansion[0])),
            static_cast<int>(static_cast<int16_t>(r.created.expansion.avatar_expansion[1]))) ||
            !NativeAccess::Exec(db) || !NativeAccess::Intact(db) ||
            !ReadCreated(db, r, output, exists)) return false;
    }
    if (!exists || !CreatedMatches(output, r.created) || output.reg_date <= 0)
        return false;
    // Recovery repairs a torn compressed MyISAM blob from the complete
    // durable post-image. It must not require that torn blob to decode first.
    if (!WriteBagPart(db, "inventory", "inventory", r.header.charac_no,
                      r.desired_inventory, kPrimaryBytes) ||
        !WriteBagPart(db, "charac_inven_expand", "jewel", r.header.charac_no,
                      r.desired_inventory + kPrimaryBytes, kExpandedBytes)) return false;
    std::vector<uint8_t> bag;
    unsigned expansion = 0u;
    if (!ReadBag(db, r.header.charac_no, bag, expansion) ||
        expansion != r.avatar_expansion_slot_count ||
        std::memcmp(&bag[0], r.desired_inventory, kInventoryBytes) != 0 ||
        !VerifyMaterials(db, r, true) || !VerifySlots(db, r, true)) return false;
    created_ui_id = output.ui_id;
    created_reg_date = output.reg_date;
    return true;
}


bool MarkApplied(MySQL* db, const ApplyRequest& r, uint32_t uid, int32_t date) {
    if (!db->set_query("UPDATE %s SET state=1,created_ui_id=%u,created_reg_date=%d,"
        "updated_at=NOW(),applied_at=NOW() WHERE server_group=%d AND operation_token=%llu "
        "AND state IN (0,1)", kTable, uid, date, r.header.server_group,
        static_cast<unsigned long long>(r.header.operation_token)) ||
        !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
    if (db->getAffectedRowCount() == 1u) return true;
    if (db->getAffectedRowCount() != 0u) return false;
    Stored stored;
    return ReadStored(db, r.header.server_group, r.header.operation_token, stored) &&
           stored.exists && stored.state == 1u && stored.created_ui_id == uid &&
           stored.reg_date == date && std::memcmp(&stored.request, &r, sizeof(r)) == 0;
}


bool AlreadyApplied(MySQL* db, const Stored& stored) {
    AvatarRow output;
    bool found = false;
    std::vector<uint8_t> bag;
    unsigned expansion = 0u;
    return stored.created_ui_id && stored.reg_date > 0 &&
           ReadCreated(db, stored.request, output, found) && found &&
           output.ui_id == stored.created_ui_id && output.reg_date == stored.reg_date &&
           CreatedMatches(output, stored.request.created) &&
           VerifyMaterials(db, stored.request, true) && VerifySlots(db, stored.request, true) &&
           ReadBag(db, stored.request.header.charac_no, bag, expansion) &&
           expansion == stored.request.avatar_expansion_slot_count &&
           std::memcmp(&bag[0], stored.request.desired_inventory, kInventoryBytes) == 0;
}


ResultCode Apply(MySQL* identity, MySQL* db, const ApplyRequest& r,
                 uint32_t& created_uid, int32_t& created_date, bool already_locked = false) {
    Session session(db);
    if (!session.Ready()) return kRecoveryPending;
    const int schema = Schema(db);
    if (schema == 0) return kUnsupportedSchema;
    if (schema != 1) return kRecoveryPending;
    CharacterLease lease(db, r.header.server_group, r.header.charac_no, already_locked);
    if (!lease.Ready()) return kRecoveryPending;
    if (!Owner(identity, r.header)) return kStateConflict;
    if (!session.Begin()) return kRecoveryPending;
    Stored stored;
    if (!ReadStored(db, r.header.server_group, r.header.operation_token, stored))
        return kRecoveryPending;
    if (stored.exists) {
        if (std::memcmp(&stored.request, &r, sizeof(r)) != 0) return kRecoveryPending;
        if (stored.state == 2u || (stored.state == 1u && AlreadyApplied(db, stored))) {
            // A terminal token is never a second grant. State 2 may have
            // legitimately evolved through later gameplay; return its fixed
            // receipt without replaying a historical bag post-image.
            if (!session.Commit()) return kRecoveryPending;
            created_uid = stored.created_ui_id;
            created_date = stored.reg_date;
            return kSuccess;
        }
        // A state-1 receipt can outlive unflushed MyISAM table bytes across a
        // crash. The unfinalized fence still owns this image: repair it from
        // its durable request, never admit gameplay or return a retry error.
        if (!session.Commit()) return kRecoveryPending;
    } else {
        if (!db->set_query("SELECT operation_token FROM %s WHERE server_group=%d "
            "AND charac_no=%u AND state<2 LIMIT 1 FOR UPDATE", kTable,
            r.header.server_group, r.header.charac_no) || !NativeAccess::Exec(db)) return kRecoveryPending;
        if (db->get_n_rows() != 0) return kRecoveryPending;
        std::vector<uint8_t> bag;
        unsigned expansion = 0u;
        AvatarRow output;
        bool output_exists = false;
        if (!ReadBag(db, r.header.charac_no, bag, expansion)) return kDatabaseFailure;
        if (expansion != r.avatar_expansion_slot_count ||
            std::memcmp(&bag[0], r.expected_inventory, kInventoryBytes) != 0 ||
            !VerifyMaterials(db, r, false) || !VerifySlots(db, r, false) ||
            !ReadCreated(db, r, output, output_exists) ||
            output_exists) return kStateConflict;
        if (!InsertIntent(db, r)) return kRecoveryPending;
        // From this point a failed commit may already be durable. Nothing
        // below may emit an ordinary command error or retry INSERT blindly.
        if (!session.Commit()) return kRecoveryPending;
    }
    if (!ApplyDomain(db, r, created_uid, created_date) || !session.Begin() ||
        !MarkApplied(db, r, created_uid, created_date) || !session.Commit())
        return kRecoveryPending;
    return kSuccess;
}


bool Finalize(MySQL* db, const Header& header, bool already_locked = false) {
    Session session(db);
    if (!session.Ready() || Schema(db) != 1) return false;
    CharacterLease lease(db, header.server_group, header.charac_no, already_locked);
    if (!lease.Ready() || !session.Begin()) return false;
    Stored stored;
    if (!ReadStored(db, header.server_group, header.operation_token, stored) ||
        !stored.exists || stored.state == 0u) return false;
    Header expected = stored.request.header;
    expected.operation = kFinalize;
    if (std::memcmp(&expected, &header, sizeof(header)) != 0) return false;
    if (stored.state == 1u && (!AlreadyApplied(db, stored) ||
        !db->set_query("UPDATE %s SET state=2,updated_at=NOW(),acknowledged_at=NOW() "
            "WHERE server_group=%d AND operation_token=%llu AND state=1", kTable,
            header.server_group, static_cast<unsigned long long>(header.operation_token)) ||
        !NativeAccess::Exec(db) || !NativeAccess::Intact(db) ||
        db->getAffectedRowCount() != 1u)) return false;
    return session.Commit();
}


bool QueueBytes(const void* bytes, int length, int user) {
    BigStreamPool* pool = GlobalData::big_stream_pool();
    MsgQueueMgr* queues = GlobalData::msgq_mgr();
    if (!pool || !queues || !bytes || length <= 0) return false;
    Stream* stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kDbSignal);
    *guard << user;
    void* output = guard.GetInBufferUntyped(length);
    if (!output) return false;
    std::memcpy(output, bytes, static_cast<size_t>(length));
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1;
}


bool Reply(const Result& result) {
    StreamPool* pool = GlobalData::stream_pool();
    MsgQueueMgr* queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    void* output = guard.GetInBufferUntyped(sizeof(result));
    if (!output) return false;
    std::memcpy(output, &result, sizeof(result));
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

}  // namespace


bool MakeAgencyNo(const Header& header, char output[kAgencyBytes]) {
    if (!output || header.server_group < 0 || header.server_group >= 18 ||
        !header.operation_token) return false;
    std::memset(output, 0, kAgencyBytes);
    return std::snprintf(output, kAgencyBytes, "DB%02X%016llX",
        static_cast<unsigned>(header.server_group),
        static_cast<unsigned long long>(header.operation_token)) == 20;
}


bool ValidateRequest(const ApplyRequest& r) {
    if (!ValidHeader(r.header, kApply) || r.recipe_slot >= oldsrv::config::kMainInventoryItemCount ||
        !r.recipe_item_id || r.recipe_item_id > 0x7fffffffu ||
        r.avatar_expansion_slot_count > oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
        r.avatar_expansion_slot_count % oldsrv::config::kAvatarInventoryExpansionSlotStep ||
        !r.created.item_id || r.created.item_id > 0x7fffffffu ||
        r.created.option > 255u || r.created.expire_date != 0) return false;
    char agency[kAgencyBytes] = {};
    if (!MakeAgencyNo(r.header, agency) ||
        std::memcmp(agency, r.created.ipg_agency_no, kAgencyBytes)) return false;
    bool reuses_slot = false;
    const unsigned max_slot = oldsrv::config::kAvatarInventorySlotBase +
        oldsrv::config::kAvatarInventoryBaseSlotCount + r.avatar_expansion_slot_count;
    for (unsigned i = 0; i < kMaterialCount; ++i) {
        const Material& m = r.materials[i];
        if (!m.ui_id || m.ui_id > 0x7fffffffu || !m.item_id || m.item_id > 0x7fffffffu ||
            m.slot < oldsrv::config::kAvatarInventorySlotBase || m.slot >= max_slot ||
            m.stat || m.item_lock_key || m.expire_date ||
            !std::memchr(m.ipg_agency_no, 0, kAgencyBytes)) return false;
        if (m.slot == r.created.slot) reuses_slot = true;
        for (unsigned j = 0; j < i; ++j)
            if (m.ui_id == r.materials[j].ui_id || m.slot == r.materials[j].slot)
                return false;
    }
    if (!reuses_slot) return false;
    for (unsigned slot = 0; slot < oldsrv::config::kMainInventoryItemCount; ++slot) {
        const unsigned offset = slot * oldsrv::config::kInventoryItemRecordSize;
        if (slot != r.recipe_slot) {
            if (std::memcmp(r.expected_inventory + offset, r.desired_inventory + offset,
                            oldsrv::config::kInventoryItemRecordSize)) return false;
            continue;
        }
        Inven_Item before;
        std::memcpy(&before, r.expected_inventory + offset, sizeof(before));
        if (before.item_id_ != static_cast<int32_t>(r.recipe_item_id) ||
            before.item_category_ == 1u || before.item_category_ == 8u || before.add_info_ < 1)
            return false;
        Inven_Item desired;
        std::memcpy(&desired, &before, sizeof(desired));
        if (before.add_info_ == 1) desired.reset();
        else desired.add_info_ -= 1;
        if (std::memcmp(&desired, r.desired_inventory + offset, sizeof(desired))) return false;
    }
    return true;
}


bool QueueApply(const ApplyRequest& request) {
    return ValidateRequest(request) && QueueBytes(&request, sizeof(request), request.header.owner_user_idx);
}


bool QueueFinalize(const Header& applied_header) {
    Header header = applied_header;
    header.operation = kFinalize;
    return ValidHeader(header, kFinalize) && QueueBytes(&header, sizeof(header), header.owner_user_idx);
}


Database::Database() {}


Database::~Database() {}


bool Database::dispatch(int signal, int user_idx, Stream* stream) {
    if (signal != kDbSignal || user_idx < 0 || !stream) return false;
    Result result;
    std::memset(&result, 0, sizeof(result));
    if (stream->length() == static_cast<int>(sizeof(ApplyRequest))) {
        ApplyRequest request;
        if (stream->get_binary(&request, sizeof(request)) != 1 || stream->length() != 0 ||
            !ValidateRequest(request) || request.header.owner_user_idx != user_idx) return false;
        result.header = request.header;
        // Without a usable route/session we cannot prove that this token has
        // no durable owner from an earlier lost acknowledgement.
        result.result = kRecoveryPending;
        MySQL* identity = GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandleExact(
            DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(request.header.server_group)) : 0;
        MySQL* db = GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandleExact(
            DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(request.header.server_group)) : 0;
        if (identity && db) result.result = static_cast<uint8_t>(
            Apply(identity, db, request, result.created_ui_id, result.created_reg_date));
    } else if (stream->length() == static_cast<int>(sizeof(Header))) {
        Header header;
        if (stream->get_binary(&header, sizeof(header)) != 1 || stream->length() != 0 ||
            !ValidHeader(header, kFinalize) || header.owner_user_idx != user_idx) return false;
        result.header = header;
        MySQL* db = GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandleExact(
            DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(header.server_group)) : 0;
        result.result = db && Finalize(db, header) ? kSuccess : kRecoveryPending;
    } else return false;
    return Reply(result);
}


bool RecoverPendingForCharacter(int group, uint32_t character) {
    if (group < 0 || group >= 18 || !character || !GlobalData::s_db_mgr) return false;
    MySQL* db = GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(group));
    MySQL* identity = GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group));
    Session session(db);
    if (!session.Ready()) return false;
    const int schema = Schema(db);
    if (schema == 0) return true;
    if (schema != 1) return false;
    CharacterLease lease(db, group, character);
    if (!lease.Ready()) return false;
    for (unsigned replay = 0; replay < 64u; ++replay) {
        if (!db->set_query("SELECT operation_token FROM %s WHERE server_group=%d AND "
            "charac_no=%u AND state<2 ORDER BY operation_token LIMIT 1", kTable, group, character) ||
            !NativeAccess::Exec(db) || !NativeAccess::Intact(db)) return false;
        if (!db->get_n_rows()) return true;
        unsigned long long token = 0u;
        if (db->get_n_rows() != 1 || !db->fetch() || !db->get_ulonglong(0, token) || !token)
            return false;
        Stored stored;
        if (!session.Begin() || !ReadStored(db, group, token, stored) || !stored.exists ||
            stored.request.header.charac_no != character || !session.Commit()) return false;
        uint32_t uid = 0u;
        int32_t date = 0;
        if (Apply(identity, db, stored.request, uid, date, true) != kSuccess) return false;
        Header final_header = stored.request.header;
        final_header.operation = kFinalize;
        if (!Finalize(db, final_header, true)) return false;
    }
    return false;
}

}  // namespace dream_avatar_bind_db
