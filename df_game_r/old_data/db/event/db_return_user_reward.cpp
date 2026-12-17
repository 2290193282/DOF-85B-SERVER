#include "old_data/db/event/db_return_user_reward.h"

#include <string.h>

#include "common/config.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"

namespace return_user_reward_db {
namespace {

const char kClaimTable[] = "return_user_reward_claim";
const char kMailDeliveryTable[] = "return_user_reward_mail_delivery";
const char kMailTitle[] = "Return User Reward";
const unsigned long long kMailNamespace = 0xD350000000000000ULL;
const unsigned long long kMailPayloadMask = 0x000FFFFFFFFFFFFFULL;

struct ReturnUserRow {
    ReturnUserRow() : expire_time(0u), first_login(0u) {}
    uint32_t expire_time;
    uint32_t first_login;
};

struct StoredClaim {
    StoredClaim()
        : claim_id(0u), account_id(0u), return_expire_time(0u),
          server_group(0u), charac_no(0u), reward_item_id(0u),
          reward_item_count(0u), claim_state(0u), delivery_key(0u) {}

    unsigned long long claim_id;
    uint32_t account_id;
    uint32_t return_expire_time;
    uint32_t server_group;
    uint32_t charac_no;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t claim_state;
    unsigned long long delivery_key;
};

struct StoredMailDelivery {
    StoredMailDelivery()
        : delivery_key(0u), claim_id(0u), account_id(0u),
          return_expire_time(0u), server_group(0u), charac_no(0u),
          reward_item_id(0u), reward_item_count(0u), posted(0u),
          postal_id(0u) {}

    unsigned long long delivery_key;
    unsigned long long claim_id;
    uint32_t account_id;
    uint32_t return_expire_time;
    uint32_t server_group;
    uint32_t charac_no;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t posted;
    uint32_t postal_id;
};

struct StoredPostal {
    StoredPostal()
        : postal_id(0u), delivery_key(0u), receiver(0u), item_id(0u),
          item_count(0u) {}

    uint32_t postal_id;
    unsigned long long delivery_key;
    uint32_t receiver;
    uint32_t item_id;
    uint32_t item_count;
};

bool IsValidServerGroup(int server_group) {
    return server_group >= 0 &&
           server_group < kMaximumServerGroupCount;
}

MySQL* GetPartitionDatabase(int handle_index, int server_group) {
    DBMgr* const manager = GlobalData::s_db_mgr;
    if (!manager || !IsValidServerGroup(server_group)) return 0;
    const ENUM_DB_HANDLE_IDX handle =
        static_cast<ENUM_DB_HANDLE_IDX>(handle_index);
    const ENUM_SERVER_GROUP group =
        static_cast<ENUM_SERVER_GROUP>(server_group);
    return manager->isActiveGlobalDB()
               ? manager->GetDBHandleServerGroup(handle, group)
               : manager->GetDBHandle(handle, group);
}

MySQL* GetAccountDatabase() {
    DBMgr* const manager = GlobalData::s_db_mgr;
    return manager
               ? manager->GetDBHandle(
                     static_cast<ENUM_DB_HANDLE_IDX>(9),
                     static_cast<ENUM_SERVER_GROUP>(0))
               : 0;
}

bool Begin(MySQL* database) {
    return database && database->set_query("start transaction") &&
           database->exec(true);
}

void Rollback(MySQL* database) {
    if (database && database->set_query("rollback")) {
        (void)database->exec(true);
    }
}

bool Commit(MySQL* database) {
    return database && database->set_query("commit") &&
           database->exec(true);
}

bool CharacterBelongsToAccount(MySQL* database,
                               uint32_t account_id,
                               uint32_t charac_no_value) {
    unsigned int charac_no = 0u;
    return database &&
           database->set_query(
               "seLect charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2",
               static_cast<unsigned int>(charac_no_value),
               static_cast<unsigned int>(account_id)) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch() && database->get_uint(0, charac_no) &&
           charac_no == charac_no_value;
}

bool LockCharacterOwnerForDelivery(MySQL* database,
                                   uint32_t account_id,
                                   uint32_t charac_no_value) {
    unsigned int charac_no = 0u;
    return Begin(database) &&
           database->set_query(
               "seLect charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2 for update",
               static_cast<unsigned int>(charac_no_value),
               static_cast<unsigned int>(account_id)) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch() && database->get_uint(0, charac_no) &&
           charac_no == charac_no_value;
}

bool SelectReturnUserForUpdate(MySQL* database,
                               uint32_t account_id,
                               ReturnUserRow& row,
                               unsigned int& database_time,
                               bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect unix_timestamp(expire_time),first_login,"
            "unix_timestamp() from return_user where m_id=%u limit 2 "
            "for update",
            static_cast<unsigned int>(account_id)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, row.expire_time) ||
        !database->get_uint(1, row.first_login) ||
        !database->get_uint(2, database_time) || row.first_login > 1u) {
        return false;
    }
    found = true;
    return true;
}

bool EnsureReturnUserForUpdate(MySQL* database,
                               uint32_t account_id,
                               uint32_t expected_return_expire_time,
                               ReturnUserRow& row,
                               uint8_t& failure) {
    failure = kResultDatabaseFailure;
    unsigned int database_time = 0u;
    bool found = false;
    if (!SelectReturnUserForUpdate(database, account_id,
                                   row, database_time, found)) {
        return false;
    }

    if (found && row.expire_time ==
                     expected_return_expire_time &&
        row.expire_time > database_time) {
        return true;
    }

    // A newly qualified account may not have a row yet because the legacy
    // server used to create it only while auto-granting.  The selected live
    // session now supplies the authoritative computed expiry; expired rows
    // may be renewed, but an active mismatching period is never overwritten.
    if (expected_return_expire_time <= database_time) {
        failure = kResultNotEligible;
        return false;
    }
    if (found && row.expire_time > database_time) {
        failure = kResultPolicyMismatch;
        return false;
    }

    bool changed = false;
    if (!found) {
        changed = database->set_query(
                      "inSert into return_user(m_id,expire_time,first_login) "
                      "values(%u,from_unixtime(%u),0)",
                      static_cast<unsigned int>(account_id),
                      static_cast<unsigned int>(
                          expected_return_expire_time)) &&
                  database->exec(true) &&
                  database->getAffectedRowCount() == 1u;
    } else {
        changed = database->set_query(
                      "upDate return_user set expire_time=from_unixtime(%u),"
                      "first_login=0 where m_id=%u and expire_time<=now()",
                      static_cast<unsigned int>(
                          expected_return_expire_time),
                      static_cast<unsigned int>(
                          account_id)) &&
                  database->exec(true) &&
                  database->getAffectedRowCount() == 1u;
    }
    if (!changed ||
        !SelectReturnUserForUpdate(database, account_id,
                                   row, database_time, found) || !found ||
        row.expire_time != expected_return_expire_time ||
        row.expire_time <= database_time || row.first_login != 0u) {
        return false;
    }
    return true;
}

bool SelectClaimForUpdate(MySQL* database,
                          const Request& request,
                          StoredClaim& claim,
                          bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect claim_id,m_id,return_expire_epoch,server_group,"
            "charac_no,reward_item_id,reward_item_count,claim_state,"
            "ifnull(delivery_key,0) from %s where m_id=%u and "
            "return_expire_epoch=%u limit 2 for update",
            kClaimTable,
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(
                request.expected_return_expire_time)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, claim.claim_id) ||
        !database->get_uint(1, claim.account_id) ||
        !database->get_uint(2, claim.return_expire_time) ||
        !database->get_uint(3, claim.server_group) ||
        !database->get_uint(4, claim.charac_no) ||
        !database->get_uint(5, claim.reward_item_id) ||
        !database->get_uint(6, claim.reward_item_count) ||
        !database->get_uint(7, claim.claim_state) ||
        !database->get_ulonglong(8, claim.delivery_key)) {
        return false;
    }
    found = true;
    return true;
}

bool IsValidStoredClaim(const StoredClaim& claim,
                        const Request& request,
                        bool allow_missing_delivery_key) {
    const unsigned long long expected_delivery_key =
        kMailNamespace | claim.claim_id;
    return claim.claim_id != 0u && claim.claim_id <= kMailPayloadMask &&
           claim.account_id == request.header.account_id &&
           claim.return_expire_time ==
               request.expected_return_expire_time &&
           claim.server_group <
               static_cast<uint32_t>(kMaximumServerGroupCount) &&
           claim.charac_no != 0u && claim.reward_item_id != 0u &&
           claim.reward_item_count != 0u &&
           claim.reward_item_count <= static_cast<uint32_t>(
               oldsrv::config::kReturnUserRewardItemCountMaximum) &&
           claim.claim_state <= 1u &&
           (claim.delivery_key == expected_delivery_key ||
            (allow_missing_delivery_key && claim.delivery_key == 0u));
}

bool ReserveClaim(MySQL* database,
                  const Request& request,
                  StoredClaim& claim) {
    if (!database->set_query(
            "inSert into %s(m_id,return_expire_epoch,server_group,"
            "charac_no,request_token,reward_item_id,reward_item_count,"
            "claim_state,delivery_key,created_at,updated_at) values("
            "%u,%u,%u,%u,%llu,%u,%u,0,null,now(),now()) on duplicate "
            "key update claim_id=last_insert_id(claim_id)",
            kClaimTable,
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(
                request.expected_return_expire_time),
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.charac_no),
            static_cast<unsigned long long>(
                request.header.operation_token),
            static_cast<unsigned int>(request.reward_item_id),
            static_cast<unsigned int>(request.reward_item_count)) ||
        !database->exec(true)) {
        return false;
    }
    bool found = false;
    if (!SelectClaimForUpdate(database, request, claim, found) ||
        !found || !IsValidStoredClaim(claim, request, true)) {
        return false;
    }
    if (claim.delivery_key == 0u) {
        if (claim.claim_id > kMailPayloadMask) return false;
        claim.delivery_key = kMailNamespace | claim.claim_id;
        if (!database->set_query(
                "upDate %s set delivery_key=%llu,updated_at=now() where "
                "claim_id=%llu and delivery_key is null",
                kClaimTable, claim.delivery_key, claim.claim_id) ||
            !database->exec(true) ||
            database->getAffectedRowCount() != 1u) {
            return false;
        }
    }
    return IsValidStoredClaim(claim, request, false);
}

bool IsExactMailDelivery(const StoredMailDelivery& delivery,
                         unsigned long long delivery_key,
                         const StoredClaim& claim) {
    return delivery.delivery_key == delivery_key &&
           delivery.claim_id == claim.claim_id &&
           delivery.account_id == claim.account_id &&
           delivery.return_expire_time == claim.return_expire_time &&
           delivery.server_group == claim.server_group &&
           delivery.charac_no == claim.charac_no &&
           delivery.reward_item_id == claim.reward_item_id &&
           delivery.reward_item_count == claim.reward_item_count &&
           delivery.posted <= 1u &&
           ((delivery.posted == 0u && delivery.postal_id == 0u) ||
            (delivery.posted == 1u && delivery.postal_id != 0u));
}

bool LockMailDelivery(MySQL* database,
                      unsigned long long delivery_key,
                      StoredMailDelivery& delivery,
                      bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect delivery_key,claim_id,m_id,return_expire_epoch,"
            "server_group,charac_no,reward_item_id,reward_item_count,posted,"
            "ifnull(postal_id,0) from %s where delivery_key=%llu limit 2 "
            "for update",
            kMailDeliveryTable, delivery_key) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, delivery.delivery_key) ||
        !database->get_ulonglong(1, delivery.claim_id) ||
        !database->get_uint(2, delivery.account_id) ||
        !database->get_uint(3, delivery.return_expire_time) ||
        !database->get_uint(4, delivery.server_group) ||
        !database->get_uint(5, delivery.charac_no) ||
        !database->get_uint(6, delivery.reward_item_id) ||
        !database->get_uint(7, delivery.reward_item_count) ||
        !database->get_uint(8, delivery.posted) ||
        !database->get_uint(9, delivery.postal_id)) {
        return false;
    }
    found = true;
    return true;
}

bool ReserveMailDelivery(MySQL* database,
                         unsigned long long delivery_key,
                         const StoredClaim& claim,
                         StoredMailDelivery& delivery) {
    if (!database ||
        !database->set_query(
            "inSert ignore into %s(delivery_key,claim_id,m_id,"
            "return_expire_epoch,server_group,charac_no,reward_item_id,"
            "reward_item_count,posted,postal_id,created_at,updated_at,"
            "posted_at) values(%llu,%llu,%u,%u,%u,%u,%u,%u,0,null,"
            "now(),now(),null)",
            kMailDeliveryTable, delivery_key, claim.claim_id,
            static_cast<unsigned int>(claim.account_id),
            static_cast<unsigned int>(claim.return_expire_time),
            static_cast<unsigned int>(claim.server_group),
            static_cast<unsigned int>(claim.charac_no),
            static_cast<unsigned int>(claim.reward_item_id),
            static_cast<unsigned int>(claim.reward_item_count))) {
        return false;
    }
    // The locked row is the durable authority.  This also resolves an
    // uncertain INSERT result without trusting affected-row semantics.
    (void)database->exec(true);
    bool found = false;
    return LockMailDelivery(database, delivery_key, delivery, found) &&
           found && IsExactMailDelivery(delivery, delivery_key, claim);
}

bool FindMail(MySQL* database,
              unsigned long long delivery_key,
              StoredPostal& postal,
              bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect postal_id,auction_id,receive_charac_no,item_id,add_info "
            "from postal where auction_id=%llu limit 2 for update",
            delivery_key) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, postal.postal_id) ||
        !database->get_ulonglong(1, postal.delivery_key) ||
        !database->get_uint(2, postal.receiver) ||
        !database->get_uint(3, postal.item_id) ||
        !database->get_uint(4, postal.item_count) || postal.postal_id == 0u) {
        return false;
    }
    found = true;
    return true;
}

bool IsExactMail(const StoredPostal& postal,
                 unsigned long long delivery_key,
                 const StoredClaim& claim) {
    return postal.delivery_key == delivery_key &&
           postal.receiver == claim.charac_no &&
           postal.item_id == claim.reward_item_id &&
           postal.item_count == claim.reward_item_count;
}

bool ReadLastInsertId(MySQL* database, uint32_t& postal_id) {
    unsigned long long value = 0u;
    if (!database || !database->set_query("seLect last_insert_id()") ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch() || !database->get_ulonglong(0, value) ||
        value == 0u || value > 0xffffffffULL) {
        return false;
    }
    postal_id = static_cast<uint32_t>(value);
    return true;
}

bool InsertMail(MySQL* database,
                unsigned long long delivery_key,
                const StoredClaim& claim,
                uint32_t& postal_id) {
    postal_id = 0u;
    uint8_t item_guid[10] = {};
    uint8_t random_option[14] = {};
    char escaped_title[sizeof(kMailTitle) * 2u + 1u] = {};
    if (!database ||
        database->escape_string(escaped_title, kMailTitle) < 0) {
        return false;
    }
    char* const guid = database->blob_to_str(
        0, item_guid, static_cast<int>(sizeof(item_guid)));
    char* const random = database->blob_to_str(
        1, random_option, static_cast<int>(sizeof(random_option)));
    if (!guid || !random ||
        !database->set_query(
               "inSert into postal(occ_time,send_charac_no,"
               "receive_charac_no,seal_flag,item_id,add_info,endurance,"
               "upgrade,amplify_option,amplify_value,gold,send_charac_name,"
               "creature_flag,avata_flag,letter_id,extend_info,item_guid,"
               "auction_id,random_option,chronicle_value,seperate_upgrade,"
               "unlimit_flag,type) values(now(),0,%u,0,%u,%u,0,0,0,0,0,"
               "'%s',0,0,0,0,'%s',%llu,'%s',0,0,0,0)",
               static_cast<unsigned int>(claim.charac_no),
               static_cast<unsigned int>(claim.reward_item_id),
               static_cast<unsigned int>(claim.reward_item_count),
               escaped_title, guid, delivery_key, random) ||
        !database->exec(true) ||
        database->getAffectedRowCount() != 1u) {
        return false;
    }
    return ReadLastInsertId(database, postal_id);
}

bool CloseMailDelivery(MySQL* database,
                       unsigned long long delivery_key,
                       const StoredClaim& claim) {
    StoredMailDelivery delivery;
    if (!ReserveMailDelivery(database, delivery_key, claim, delivery)) {
        return false;
    }

    StoredPostal postal;
    bool found = false;
    if (!FindMail(database, delivery_key, postal, found)) return false;
    if (delivery.posted != 0u) {
        return found && postal.postal_id == delivery.postal_id &&
               IsExactMail(postal, delivery_key, claim);
    }

    uint32_t postal_id = 0u;
    if (found) {
        if (!IsExactMail(postal, delivery_key, claim)) return false;
        postal_id = postal.postal_id;
    } else {
        if (!InsertMail(database, delivery_key, claim, postal_id) ||
            !FindMail(database, delivery_key, postal, found) || !found ||
            postal.postal_id != postal_id ||
            !IsExactMail(postal, delivery_key, claim)) {
            return false;
        }
    }

    if (!database->set_query(
            "upDate %s set posted=1,postal_id=%u,posted_at=now(),"
            "updated_at=now() where delivery_key=%llu and posted=0 and "
            "postal_id is null",
            kMailDeliveryTable, static_cast<unsigned int>(postal_id),
            delivery_key) ||
        !database->exec(true) ||
        database->getAffectedRowCount() != 1u) {
        return false;
    }

    StoredMailDelivery closed;
    bool closed_found = false;
    return LockMailDelivery(database, delivery_key, closed, closed_found) &&
           closed_found && IsExactMailDelivery(closed, delivery_key, claim) &&
           closed.posted == 1u && closed.postal_id == postal_id;
}

bool EnsureMail(MySQL* database,
                unsigned long long delivery_key,
                const StoredClaim& claim) {
    if (!Begin(database)) return false;
    if (CloseMailDelivery(database, delivery_key, claim) &&
        Commit(database)) {
        return true;
    }
    Rollback(database);
    return false;
}

bool ReserveReward(MySQL* account_database,
                   const Request& request,
                   StoredClaim& claim,
                   uint8_t& failure) {
    failure = kResultDatabaseFailure;
    if (!Begin(account_database)) return false;
    ReturnUserRow return_user;
    if (!EnsureReturnUserForUpdate(
            account_database, request.header.account_id,
            request.expected_return_expire_time, return_user, failure)) {
        Rollback(account_database);
        return false;
    }

    bool found = false;
    if (!SelectClaimForUpdate(account_database, request, claim, found)) {
        Rollback(account_database);
        return false;
    }
    if (found && !IsValidStoredClaim(claim, request, false)) {
        Rollback(account_database);
        return false;
    }
    if (return_user.first_login != 0u) {
        if (!found ||
            claim.claim_state != 1u || claim.delivery_key == 0u) {
            failure = kResultAlreadyReceived;
            Rollback(account_database);
            return false;
        }
    } else {
        if (found && claim.claim_state != 0u) {
            Rollback(account_database);
            return false;
        }
        if (!found && !ReserveClaim(account_database, request, claim)) {
            Rollback(account_database);
            return false;
        }
    }
    MySQL* const character_database = GetPartitionDatabase(
        2, static_cast<int>(claim.server_group));
    if (!character_database || character_database == account_database ||
        !CharacterBelongsToAccount(character_database,
                                   claim.account_id,
                                   claim.charac_no)) {
        failure = kResultIdentityMismatch;
        Rollback(account_database);
        return false;
    }
    if (!Commit(account_database)) {
        Rollback(account_database);
        return false;
    }
    return true;
}

bool DeliverReward(MySQL* account_database,
                   const Request& request,
                   StoredClaim& claim,
                   bool& already_delivered) {
    already_delivered = false;
    if (!Begin(account_database)) return false;

    ReturnUserRow return_user;
    unsigned int database_time = 0u;
    bool return_user_found = false;
    bool claim_found = false;
    StoredClaim locked;
    if (!SelectReturnUserForUpdate(account_database,
                                   request.header.account_id,
                                   return_user, database_time,
                                   return_user_found) ||
        !return_user_found ||
        return_user.expire_time !=
            request.expected_return_expire_time ||
        return_user.expire_time <= database_time ||
        !SelectClaimForUpdate(account_database, request, locked,
                              claim_found) ||
        !claim_found || !IsValidStoredClaim(locked, request, false) ||
        locked.delivery_key == 0u) {
        Rollback(account_database);
        return false;
    }
    claim = locked;

    MySQL* const character_database = GetPartitionDatabase(
        2, static_cast<int>(locked.server_group));
    MySQL* const mail_database = GetPartitionDatabase(
        3, static_cast<int>(locked.server_group));
    // Fixed lock order: account return_user/claim, character owner row, then
    // the mail ledger/postal transaction.  Holding the charac_info row lock
    // until both durable reward states close prevents delete/reassign from
    // racing the final owner check after postal commit.
    if (!character_database || !mail_database ||
        character_database == account_database ||
        mail_database == account_database ||
        mail_database == character_database ||
        !LockCharacterOwnerForDelivery(character_database,
                                       locked.account_id,
                                       locked.charac_no)) {
        Rollback(character_database);
        Rollback(account_database);
        return false;
    }

    if (locked.claim_state == 1u) {
        if (return_user.first_login != 1u) {
            Rollback(character_database);
            Rollback(account_database);
            return false;
        }
        already_delivered = true;
        if (!Commit(account_database)) {
            Rollback(account_database);
            Rollback(character_database);
            return false;
        }
        if (!Commit(character_database)) {
            Rollback(character_database);
            // The owner row is read-only and both business stores are
            // already committed. A lost COMMIT ACK only affects lock release;
            // it must not turn a durable delivery into a failed CMD640.
        }
        return true;
    }
    if (return_user.first_login != 0u ||
        !EnsureMail(mail_database, locked.delivery_key, locked) ||
        !account_database->set_query(
            "upDate %s set claim_state=1,delivered_at=now(),"
            "updated_at=now() where claim_id=%llu and claim_state=0 and "
            "delivery_key=%llu",
            kClaimTable, locked.claim_id, locked.delivery_key) ||
        !account_database->exec(true) ||
        account_database->getAffectedRowCount() != 1u ||
        !account_database->set_query(
            "upDate return_user set first_login=1 where m_id=%u and "
            "unix_timestamp(expire_time)=%u and first_login=0",
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(
                request.expected_return_expire_time)) ||
        !account_database->exec(true) ||
        account_database->getAffectedRowCount() != 1u ||
        !Commit(account_database)) {
        Rollback(account_database);
        Rollback(character_database);
        return false;
    }
    if (!Commit(character_database)) {
        Rollback(character_database);
        // Best-effort release of the read-only owner lock. Mail and account
        // state are authoritative at this point, so response success remains
        // reconstructible even if the character connection lost its ACK.
    }
    return true;
}

void ProcessEligibilityPrepare(MySQL* account_database,
                               const EligibilityRequest& request,
                               EligibilityResult& result) {
    if (!account_database || !Begin(account_database)) return;
    ReturnUserRow row;
    uint8_t failure = kResultDatabaseFailure;
    if (!EnsureReturnUserForUpdate(
            account_database, request.header.account_id,
            request.proposed_return_expire_time, row, failure)) {
        Rollback(account_database);
        result.result = failure;
        return;
    }
    if (!Commit(account_database)) {
        Rollback(account_database);
        return;
    }
    result.result = kResultSuccess;
    result.reward_state = static_cast<uint8_t>(
        row.first_login == 0u ? kRewardStateEligible
                              : kRewardStateReceived);
    result.return_expire_time = row.expire_time;
}

void ProcessReward(MySQL* account_database,
                   const Request& request,
                   Result& result) {
    StoredClaim claim;
    uint8_t failure = kResultDatabaseFailure;
    if (!account_database ||
        !ReserveReward(account_database, request, claim, failure)) {
        result.result = failure;
        result.reward_state = static_cast<uint8_t>(
            failure == kResultAlreadyReceived
                ? kRewardStateReceived
                : kRewardStateNotTarget);
        return;
    }
    bool already_delivered = false;
    if (!DeliverReward(account_database, request, claim,
                       already_delivered)) {
        return;
    }
    result.result = kResultSuccess;
    result.reward_state =
        static_cast<uint8_t>(kRewardStateReceived);
    result.duplicate_replay = already_delivered ? 1u : 0u;
    result.already_delivered = already_delivered ? 1u : 0u;
    result.delivery_key = claim.delivery_key;
    result.return_expire_time = claim.return_expire_time;
    result.reward_item_id = claim.reward_item_id;
    result.reward_item_count = claim.reward_item_count;
}

bool QueueResponse(int user_idx, const Result& response) {
    if (!IsValidResultEnvelope(response)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    Result* const destination = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!destination) return false;
    *destination = response;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueEligibilityResponse(int user_idx,
                              const EligibilityResult& response) {
    if (!IsValidEligibilityResult(response)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    EligibilityResult* const destination =
        reinterpret_cast<EligibilityResult*>(
            guard.GetInBufferUntyped(
                static_cast<int>(sizeof(EligibilityResult))));
    if (!destination) return false;
    *destination = response;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

}  // namespace

DBReturnUserReward::DBReturnUserReward()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBReturnUserReward::~DBReturnUserReward() {}

bool DBReturnUserReward::QueueRequest(int user_idx,
                                      const Request& request) {
    if (!IsValidRequest(request, user_idx)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    Request* const destination = reinterpret_cast<Request*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Request))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool DBReturnUserReward::QueueEligibilityRequest(
    int user_idx, const EligibilityRequest& request) {
    if (!IsValidEligibilityRequest(request, user_idx)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    EligibilityRequest* const destination =
        reinterpret_cast<EligibilityRequest*>(
            guard.GetInBufferUntyped(
                static_cast<int>(sizeof(EligibilityRequest))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

int DBReturnUserReward::dispatch(int signal,
                                 int user_idx,
                                 Stream* stream) {
    (void)signal;
    if (!stream) {
        return 0;
    }
    if (stream->length() ==
        static_cast<int>(sizeof(EligibilityRequest))) {
        EligibilityRequest request;
        if (stream->get_binary(
                &request, static_cast<int>(sizeof(request))) != 1 ||
            !IsValidEligibilityRequest(request, user_idx)) {
            return 0;
        }
        EligibilityResult result;
        InitializeEligibilityResult(request, &result);
        ProcessEligibilityPrepare(GetAccountDatabase(), request, result);
        (void)QueueEligibilityResponse(user_idx, result);
        return 1;
    }
    if (stream->length() != static_cast<int>(sizeof(Request))) return 0;
    Request request;
    if (stream->get_binary(&request,
                           static_cast<int>(sizeof(request))) != 1 ||
        !IsValidRequest(request, user_idx)) {
        return 0;
    }
    Result result;
    InitializeResult(request, &result);
    MySQL* const account_database = GetAccountDatabase();
    ProcessReward(account_database, request, result);
    (void)QueueResponse(user_idx, result);
    return 1;
}

}  // namespace return_user_reward_db
