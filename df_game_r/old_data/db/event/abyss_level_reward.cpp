#include "old_data/db/event/abyss_level_reward.h"
#include "old_data/db/character/db_save_charac.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_game/activity/schedule/abyss_level_reward_policy.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "core/config/env/environment.h"
#include "infra/log/format/log_manager.h"
#include "infra/security/policy/checksum.h"

#include <climits>
#include <cstdio>
#include <cstring>

namespace abyss_level_reward {
namespace {

struct State {
    uint32_t account;
    unsigned int highest;
    unsigned int scheduled;
    unsigned int confirmed;
    unsigned int mailed;
    State() : account(0), highest(0), scheduled(0), confirmed(0), mailed(0) {}
};

bool ValidIdentity(uint32_t account, uint32_t character, int group) {
    return account != 0u && character != 0u && character <= INT_MAX &&
           group >= 0 && group <= 255;
}

bool ValidState(const State& state, uint32_t account) {
    return state.account == account && account != 0u &&
        state.highest >= 1u && state.highest <= 200u &&
        ((state.scheduled | state.confirmed | state.mailed) & ~31u) == 0u &&
        (state.confirmed & ~state.scheduled) == 0u &&
        (state.confirmed & ~abyss_level_reward_policy::ThroughLevel(state.highest)) == 0u &&
        (state.mailed & ~state.confirmed) == 0u;
}

void Error(const char* phase, uint32_t character, int group) {
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[ABYSS_LEVEL_REWARD][ERROR] phase=%s charac=%u group=%d pending_is_not_delivered=1",
        phase, character, group);
}

bool ResolveGroup(int user_idx, int& group) {
    DBMgr* const mgr = GlobalData::s_db_mgr;
    if (!mgr) return false;
    if (!mgr->isActiveGlobalDB() && !G_CEnvironment()) return false;
    group = mgr->isActiveGlobalDB() ? mgr->GetServerType(user_idx) : G_CEnvironment()->get_server_group();
    // In global mode zero also means that the queued session lost its binding.
    return group >= 0 && group <= 255 && (!mgr->isActiveGlobalDB() || group != 0);
}

MySQL* Database(int handle, int group) {
    DBMgr* const mgr = GlobalData::s_db_mgr;
    if (!mgr || group < 0 || group > 255) return 0;
    const ENUM_DB_HANDLE_IDX index = static_cast<ENUM_DB_HANDLE_IDX>(handle);
    const ENUM_SERVER_GROUP server = static_cast<ENUM_SERVER_GROUP>(group);
    // Never use the legacy global-mode fallback to DB_HANDLE_LOG.
    return mgr->isActiveGlobalDB() ? mgr->GetDBHandleServerGroup(index, server)
                                  : mgr->GetDBHandleExact(index, server);
}

bool ReadCharacter(MySQL* db, uint32_t account, uint32_t character, int& level) {
    unsigned int stored_account = 0;
    int deleted = 1;
    return db && db->set_query(
        "SELECT m_id,lev,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND charac_no=%u LIMIT 2", character) &&
        db->exec(true) && db->get_n_rows() == 1 && db->fetch() &&
        db->get_uint(0, stored_account) && stored_account == account &&
        db->get_int(1, level) && level >= 1 && level <= 200 &&
        db->get_int(2, deleted) && deleted == 0;
}

bool ReadState(MySQL* db, uint32_t account, uint32_t character, int group,
               State& state, bool& found, bool locked = false) {
    found = false;
    if (!db || !db->set_query(
        "SELECT account_id,highest_level,scheduled_mask,confirmed_mask,mailed_mask "
        "FROM abyss_level_reward_state_cn12 WHERE server_group=%d AND charac_no=%u %s",
        group, character, locked ? "FOR UPDATE" : "") || !db->exec(true)) return false;
    const int rows = db->get_n_rows();
    if (rows == 0) return true;
    if (rows != 1 || !db->fetch() || !db->get_uint(0, state.account) ||
        !db->get_uint(1, state.highest) || !db->get_uint(2, state.scheduled) ||
        !db->get_uint(3, state.confirmed) || !db->get_uint(4, state.mailed) ||
        !ValidState(state, account)) return false;
    found = true;
    return true;
}

bool ConnectionId(MySQL* db, unsigned int& id) {
    return db && db->set_query("SELECT CONNECTION_ID()") && db->exec(true) &&
        db->get_n_rows() == 1 && db->fetch() && db->get_uint(0, id) && id != 0u;
}

class StateTransaction {
public:
    explicit StateTransaction(MySQL* db) : db_(db), id_(0), active_(false) {}
    bool begin() {
        if (!ConnectionId(db_, id_) || !db_->set_query("START TRANSACTION") ||
            !db_->exec(true)) return false;
        active_ = true;
        return sameConnection();
    }
    bool commit() {
        if (!active_ || !sameConnection() || !db_->set_query("COMMIT") ||
            !db_->exec(true)) return false;
        active_ = false;
        return sameConnection();
    }
    ~StateTransaction() {
        if (active_ && db_->set_query("ROLLBACK")) (void)db_->exec(true);
    }
private:
    bool sameConnection() {
        unsigned int current = 0;
        return ConnectionId(db_, current) && current == id_;
    }
    MySQL* db_;
    unsigned int id_;
    bool active_;
};

// CP936, stable across retries and character renames. No current time, UID,
// player name, random GUID or event session is included in the Request digest.
const char kSender[] = "\xc9\xfd\xbc\xb6\xbd\xb1\xc0\xf8";
const char kBody[] =
    "\xb9\xa7\xcf\xb2\xca\xd7\xb4\xce\xb4\xef\xb5\xbd%d\xbc\xb6\xa3\xac"
    "\xd4\xf9\xcb\xcd" "500" "\xd5\xc5\xc9\xee\xd4\xa8\xc5\xc9\xb6\xd4\xcc\xf4\xd5\xbd\xca\xe9\xa1\xa3"
    "\xc3\xbf\xb8\xf6\xbd\xc7\xc9\xab\xc3\xbf\xb8\xf6\xbd\xb1\xc0\xf8\xb5\xc8\xbc\xb6\xbd\xf6\xcf\xde\xd2\xbb\xb4\xce\xa1\xa3";

bool BuildCanonicalMail(uint32_t character, int group, int level,
                       SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
    if (!character || character > INT_MAX || group < 0 || group > 255 ||
        level < kFirstLevel || level > kLastLevel) return false;
    std::memset(&request, 0, sizeof(request));
    std::memcpy(request.sender_charac_name, kSender, sizeof(kSender));
    request.receiver_charac_no = static_cast<int32_t>(character);
    request.item_id = kItemId;
    request.add_info = kItemCount;
    request.occ_time = 15;
    request.server_group = group;
    const int length = std::snprintf(request.letter_text, sizeof(request.letter_text), kBody, level);
    if (length < 0 || length >= static_cast<int>(sizeof(request.letter_text))) return false;
    request.letter_text_length = static_cast<uint16_t>(length);
    return true;
}

bool ContextLevel(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, int& level) {
    level = static_cast<int>(context.delivery_token[12]) |
            (static_cast<int>(context.delivery_token[13]) << 8);
    if (context.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC ||
        context.version != MAILBOX_PERSISTENCE_CONTEXT_VERSION ||
        context.consumer != MAILBOX_PERSISTENCE_CONSUMER_ABYSS_LEVEL_REWARD ||
        context.reward_item_id != kItemId || context.receiver_charac_no > INT_MAX) return false;
    return abyss_level_reward_policy::ValidateTokenBytes(context.delivery_token,
        context.server_group, context.receiver_charac_no, level);
}

bool QueueMail(uint32_t character, int group, int level) {
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;
    if (!BuildCanonicalMail(character, group, level, request)) return false;
    SIG_MAILBOX_PERSISTENCE_CONTEXT context = {};
    context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
    context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    context.consumer = MAILBOX_PERSISTENCE_CONSUMER_ABYSS_LEVEL_REWARD;
    context.receiver_charac_no = character;
    context.reward_item_id = kItemId;
    context.server_group = group;
    if (!abyss_level_reward_policy::BuildTokenBytes(context.delivery_token, group, character, level)) return false;
    InvenItemMailRecord item = {};
    item.item_id = kItemId;
    item.add_info = kItemCount;
    return WongWork::CMailBoxHelper::ReqDBSendNewSystemMailTrackedRecord(
        request.sender_charac_name, item, 0, character, request.letter_text,
        request.letter_text_length, 15, static_cast<ENUM_SERVER_GROUP>(group),
        false, false, context) == 0;
}

bool ConfirmAndQueue(uint32_t account, uint32_t character, int group) {
    // Intent lives beside character data (DB2), not in the mailbox database.
    // A mailbox outage therefore cannot prevent a normal level save.
    MySQL* const state_db = Database(2, group);
    State initial;
    bool found = false;
    if (!ReadState(state_db, account, character, group, initial, found)) return false;
    // No row means this installation has not observed an eligible transition.
    // In particular, selecting an existing Lv85 character never creates five mails.
    if (!found) return true;
    int persisted_level = 0;
    if (!ReadCharacter(Database(2, group), account, character, persisted_level)) return false;
    {
        StateTransaction transaction(state_db);
        if (!transaction.begin()) return false;
        State state;
        if (!ReadState(state_db, account, character, group, state, found, true) || !found) return false;
        const unsigned int confirmed = state.scheduled & abyss_level_reward_policy::ThroughLevel(persisted_level);
        if (!state_db->set_query(
            "UPDATE abyss_level_reward_state_cn12 SET highest_level=GREATEST(highest_level,%u),"
            "confirmed_mask=confirmed_mask|%u WHERE server_group=%d AND charac_no=%u AND account_id=%u",
            static_cast<unsigned int>(persisted_level), confirmed, group, character, account) ||
            !state_db->exec(true) || !transaction.commit()) return false;
    }
    State ready;
    if (!ReadState(state_db, account, character, group, ready, found) || !found) return false;
    const unsigned int pending = ready.confirmed & ~ready.mailed;
    bool accepted = true;
    for (int level = kFirstLevel; level <= kLastLevel; ++level) {
        const unsigned int bit = 1u << (level - kFirstLevel);
        if ((pending & bit) != 0u && !QueueMail(character, group, level)) accepted = false;
    }
    return accepted;
}

}  // namespace

bool PrepareSave(int user_idx, const SIG_SAVE_CHARAC& payload, SaveIntent& intent) {
    intent = SaveIntent();
    if (!payload.save_charac_info) return true;
    int group = 0;
    if (!ResolveGroup(user_idx, group) || !ValidIdentity(payload.account_id, payload.charac_no, group) ||
        payload.character_level < 1 || payload.character_level > 200) return false;
    int old_level = 0;
    if (!ReadCharacter(Database(2, group), payload.account_id, payload.charac_no, old_level)) return false;
    intent.account_id = payload.account_id;
    intent.charac_no = payload.charac_no;
    intent.server_group = group;
    intent.previous_level = old_level;
    intent.target_level = payload.character_level;
    // Levels below the first reward do not need mail storage. Same-level
    // writes only run recovery after the normal save; they cannot schedule.
    if (old_level == payload.character_level ||
        (old_level < kFirstLevel && payload.character_level < kFirstLevel)) return true;
    MySQL* const db = Database(2, group);
    StateTransaction transaction(db);
    if (!transaction.begin()) { Error("prepare_connection", payload.charac_no, group); return false; }
    if (!db->set_query(
        "INSERT INTO abyss_level_reward_state_cn12(server_group,charac_no,account_id,highest_level) "
        "VALUES(%d,%u,%u,%u) ON DUPLICATE KEY UPDATE charac_no=VALUES(charac_no)",
        group, payload.charac_no, payload.account_id, static_cast<unsigned int>(old_level)) || !db->exec(true)) return false;
    State state;
    bool found = false;
    if (!ReadState(db, payload.account_id, payload.charac_no, group, state, found, true) || !found) return false;
    const unsigned int crossed = abyss_level_reward_policy::CrossingMask(old_level, payload.character_level, state.highest);
    if (!db->set_query(
        "UPDATE abyss_level_reward_state_cn12 SET highest_level=GREATEST(highest_level,%u),"
        "scheduled_mask=scheduled_mask|%u WHERE server_group=%d AND charac_no=%u AND account_id=%u",
        static_cast<unsigned int>(old_level), crossed, group, payload.charac_no, payload.account_id) ||
        !db->exec(true) || !transaction.commit()) return false;
    // Prove that the intent survived the commit before updating MyISAM lev.
    State persisted;
    if (!ReadState(db, payload.account_id, payload.charac_no, group, persisted, found) || !found ||
        (persisted.scheduled & crossed) != crossed) return false;
    intent.prepared = true;
    return true;
}

void ConfirmSave(const SaveIntent& intent) {
    if (!ValidIdentity(intent.account_id, intent.charac_no, intent.server_group)) return;
    if (!intent.prepared && intent.previous_level < kFirstLevel && intent.target_level < kFirstLevel) return;
    // Do not report the already-saved character level as failed when a later
    // mail operation fails. The durable scheduled bits remain recoverable.
    if (!ConfirmAndQueue(intent.account_id, intent.charac_no, intent.server_group))
        Error("confirm_or_queue", intent.charac_no, intent.server_group);
}

void RecoverFromDatabase(int user_idx, uint32_t account_id, uint32_t charac_no) {
    int group = 0;
    if (!ResolveGroup(user_idx, group) || !ValidIdentity(account_id, charac_no, group)) return;
    if (!ConfirmAndQueue(account_id, charac_no, group)) Error("recover", charac_no, group);
}

MailAuthorization AuthorizeMail(MySQL* mail_db,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
    int level = 0;
    SIG_MAILBOX_SEND_NEW_MAIL::Request expected;
    if (!ContextLevel(context, level) ||
        !BuildCanonicalMail(context.receiver_charac_no, context.server_group, level, expected) ||
        std::memcmp(&request, &expected, sizeof(expected)) != 0 || !mail_db) return kMailRejected;
    // Read the account from this feature's durable, immutable owner row. It
    // is not a network-supplied account or a currently selected CUser.
    MySQL* const state_db = Database(2, context.server_group);
    unsigned int account = 0;
    if (!state_db || !state_db->set_query(
        "SELECT account_id FROM abyss_level_reward_state_cn12 WHERE server_group=%d AND charac_no=%u",
        context.server_group, context.receiver_charac_no) || !state_db->exec(true) ||
        state_db->get_n_rows() != 1 || !state_db->fetch() || !state_db->get_uint(0, account) || account == 0u) return kMailRejected;
    int current_level = 0;
    if (!ReadCharacter(state_db, account, context.receiver_charac_no, current_level)) return kMailRejected;
    State state;
    bool found = false;
    if (!ReadState(state_db, account, context.receiver_charac_no, context.server_group, state, found) || !found) return kMailRejected;
    const unsigned int bit = 1u << (level - kFirstLevel);
    if ((state.mailed & bit) != 0u) return kMailAlreadyDelivered;
    return (state.confirmed & bit) != 0u ? kMailReady : kMailRejected;
}

MailPersistResult MarkMailPersisted(MySQL* mail_db, const SIG_MAILBOX_PERSISTENCE_CONTEXT& context) {
    int level = 0;
    if (!mail_db || !ContextLevel(context, level)) return kPersistFailed;
    MySQL* const state_db = Database(2, context.server_group);
    if (!state_db) return kPersistFailed;
    const unsigned int bit = 1u << (level - kFirstLevel);
    if (!state_db->set_query(
        "UPDATE abyss_level_reward_state_cn12 SET mailed_mask=mailed_mask|%u "
        "WHERE server_group=%d AND charac_no=%u AND (confirmed_mask & %u)=%u AND (mailed_mask & %u)=0",
        bit, context.server_group, context.receiver_charac_no, bit, bit, bit) || !state_db->exec(true)) return kPersistFailed;
    const unsigned long long changed = state_db->getAffectedRowCount();
    if (changed > 1u) return kPersistFailed;
    unsigned int mailed = 0;
    const bool verified = state_db->set_query(
        "SELECT mailed_mask FROM abyss_level_reward_state_cn12 WHERE server_group=%d AND charac_no=%u",
        context.server_group, context.receiver_charac_no) && state_db->exec(true) &&
        state_db->get_n_rows() == 1 && state_db->fetch() && state_db->get_uint(0, mailed) && (mailed & bit) != 0u;
    if (!verified) return kPersistFailed;
    return changed == 1u ? kPersistFirstDelivery : kPersistAlreadyDelivered;
}

void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, bool success) {
    int level = 0;
    if (!ContextLevel(context, level)) return;
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[ABYSS_LEVEL_REWARD][MAIL_RESULT] charac=%u group=%d level=%d item=%u count=%u persisted=%d",
        context.receiver_charac_no, context.server_group, level,
        static_cast<unsigned int>(kItemId), static_cast<unsigned int>(kItemCount), success ? 1 : 0);
}

bool BuildVisibleMailCondition(int user_idx, uint32_t charac_no,
                               bool letter_table, std::string& condition) {
    condition.clear();
    int group = 0;
    if (!ResolveGroup(user_idx, group) || !charac_no || charac_no > INT_MAX)
        return false;
    const std::string table = letter_table ? "letter" : "postal";
    const std::string token_column = table + ".native_delivery_token_0828";
    const std::string hash_column = table + ".native_delivery_payload_sha256_0828";
    std::string tokens, payloads;
    const char hex[] = "0123456789abcdef";
    for (int level = kFirstLevel; level <= kLastLevel; ++level) {
        uint8_t token[16], digest[32];
        SIG_MAILBOX_SEND_NEW_MAIL::Request request;
        CNChecksumSha256 checksum;
        if (!abyss_level_reward_policy::BuildTokenBytes(token, group, charac_no, level) ||
            !BuildCanonicalMail(charac_no, group, level, request) ||
            checksum.MakeChecksumFromMemory(
                reinterpret_cast<const unsigned char*>(&request), sizeof(request),
                digest, sizeof(digest)) != CHECKSUM_RESULT_OK) return false;
        std::string token_sql("X'"), digest_sql("X'");
        for (unsigned int i = 0; i < sizeof(token); ++i) {
            token_sql += hex[token[i] >> 4]; token_sql += hex[token[i] & 15];
        }
        for (unsigned int i = 0; i < sizeof(digest); ++i) {
            digest_sql += hex[digest[i] >> 4]; digest_sql += hex[digest[i] & 15];
        }
        token_sql += "'"; digest_sql += "'";
        if (!tokens.empty()) { tokens += ","; payloads += " OR "; }
        tokens += token_sql;
        payloads += "(" + token_column + "=" + token_sql + " AND " +
                    hash_column + "=" + digest_sql + ")";
    }
    char receiver[32];
    std::snprintf(receiver, sizeof(receiver), "%u", charac_no);
    condition = "(" + token_column + " IS NULL OR " + token_column +
        " NOT IN (" + tokens + ") OR ((" + payloads + ") AND EXISTS ("
        "SELECT 1 FROM decide_levelup_mail_delivery_0828 ar WHERE "
        "ar.receiver_charac_no=" + receiver + " AND ar.delivery_token=" +
        token_column + " AND ar.reward_item_id=3331 AND ar.payload_sha256=" +
        hash_column + ")";
    if (!letter_table)
        condition += " AND postal.item_id=3331 AND postal.add_info=500 AND postal.gold=0";
    condition += "))";
    return true;
}

}  // namespace abyss_level_reward
