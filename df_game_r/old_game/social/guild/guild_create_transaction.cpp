#include "old_game/social/guild/guild_create_transaction.h"

#include <cstring>
#include <map>

#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/guild/guild_create_wire.h"
#include "old_game/social/guild/guild_monitor_state_dispatchers_a.h"

namespace {

const int kGuildSetKeySignal = 97;
const int kGuildCreateNoticeSignal = 98;
const int kGuildCreateReplySignal = 237;
const uint32_t kReconcileObservationAgeSeconds = 300u;

struct GuildCreateOwnerKey {
    GuildCreateOwnerKey() : account_id(0), charac_no(0) {}

    bool operator<(const GuildCreateOwnerKey& other) const {
        return account_id < other.account_id ||
               (account_id == other.account_id &&
                charac_no < other.charac_no);
    }

    uint32_t account_id;
    uint32_t charac_no;
};

struct GuildCreateTransactionRecord {
    GuildCreateTransactionRecord()
        : route_uid(-1),
          server_group(0),
          charged_money(0),
          refund_remaining(0),
          previous_create_right(0),
          guild_key(0),
          result_code(0),
          state(oldsrv::guild_create_transaction::
                    GUILD_CREATE_TRANSACTION_PREPARED),
          started_at(0),
          generation(0),
          result_observed(false),
          key_observed(false),
          command_result_delivered(false),
          key_synchronized(false),
          confirmation_observed(false),
          confirmation_notification_delivered(false),
          confirmation_history_delivered(false),
          confirmation_delivered(false),
          money_update_pending(false),
          refund_claimed(false),
          create_right_restored(false),
          remote_reply_possible(false) {
        std::memset(guild_name, 0, sizeof(guild_name));
    }

    int route_uid;
    int server_group;
    int charged_money;
    int refund_remaining;
    int previous_create_right;
    uint32_t guild_key;
    int result_code;
    oldsrv::guild_create_transaction::GuildCreateTransactionState state;
    uint32_t started_at;
    uint64_t generation;
    bool result_observed;
    bool key_observed;
    bool command_result_delivered;
    bool key_synchronized;
    bool confirmation_observed;
    bool confirmation_notification_delivered;
    bool confirmation_history_delivered;
    bool confirmation_delivered;
    bool money_update_pending;
    bool refund_claimed;
    bool create_right_restored;
    bool remote_reply_possible;
    char guild_name[23];
};

struct GuildCreateRetiredRecord {
    GuildCreateOwnerKey owner;
    GuildCreateTransactionRecord transaction;
};

Mutex& GuildCreateJournalMutex() {
    static Mutex mutex;
    return mutex;
}

Mutex& GuildCreateEffectMutex() {
    // Server outcomes and refund effects use a separate execution lock.  The
    // journal lock is still released around CUser/CInventory calls, while a
    // non-zero authoritative key cannot interleave halfway through a refund.
    static Mutex mutex;
    return mutex;
}

Mutex& GuildCreatePublicationMutex() {
    static Mutex mutex;
    return mutex;
}

std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>&
GuildCreateTransactions() {
    static std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>
        transactions;
    return transactions;
}

std::map<int, GuildCreateOwnerKey>& GuildCreateRoutes() {
    static std::map<int, GuildCreateOwnerKey> routes;
    return routes;
}

std::map<int, GuildCreateRetiredRecord>& GuildCreateRetiredTransactions() {
    // A remotely attempted request has no protocol nonce.  Keep one bounded
    // tombstone per routed UID so a late 0x043F/0x040C cannot be attached to a
    // later transaction after that UID is recycled.  The UID space bounds this
    // map; it is intentionally not aged out without a provider status query.
    static std::map<int, GuildCreateRetiredRecord> retired;
    return retired;
}

uint64_t& NextGuildCreateGeneration() {
    static uint64_t generation = 0;
    return generation;
}

bool MakeOwner(CUser* user, GuildCreateOwnerKey& owner) {
    if (!user) {
        return false;
    }
    owner.account_id = static_cast<uint32_t>(user->get_acc_id());
    owner.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    return owner.charac_no != 0;
}

int BoundedStringLength(const char* text, size_t capacity) {
    if (!text || capacity == 0u) {
        return -1;
    }
    const void* const terminator = std::memchr(text, 0, capacity);
    if (!terminator) {
        return -1;
    }
    return static_cast<int>(static_cast<const char*>(terminator) - text);
}

bool IsRequestedName(const GuildCreateTransactionRecord& transaction,
                     const char* guild_name,
                     size_t capacity) {
    const int length = BoundedStringLength(guild_name, capacity);
    if (length <= 0 || length >= static_cast<int>(sizeof(transaction.guild_name))) {
        return false;
    }
    return std::strncmp(transaction.guild_name,
                        guild_name,
                        sizeof(transaction.guild_name)) == 0;
}

bool SameOwner(const GuildCreateOwnerKey& left,
               const GuildCreateOwnerKey& right) {
    return !(left < right) && !(right < left);
}

void ReleaseRouteLocked(const GuildCreateOwnerKey& owner, int route_uid) {
    std::map<int, GuildCreateOwnerKey>& routes = GuildCreateRoutes();
    const std::map<int, GuildCreateOwnerKey>::iterator route =
        routes.find(route_uid);
    if (route != routes.end() && SameOwner(route->second, owner)) {
        routes.erase(route);
    }
    GuildCreateRetiredTransactions().erase(route_uid);
}

void RetireTransactionLocked(
    const GuildCreateOwnerKey& owner,
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found) {
    const int route_uid = found->second.route_uid;
    if (found->second.remote_reply_possible) {
        GuildCreateRetiredRecord retired;
        retired.owner = owner;
        retired.transaction = found->second;
        GuildCreateRetiredTransactions()[route_uid] = retired;
    } else {
        // CancelPrepared and a transport rejection proven before append are
        // the only cases where the UID can be released without a nonce.
        ReleaseRouteLocked(owner, route_uid);
    }
    GuildCreateTransactions().erase(found);
}

void CompleteIfSettledLocked(
    const GuildCreateOwnerKey& owner,
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found) {
    GuildCreateTransactionRecord& transaction = found->second;
    const bool refund_settled =
        transaction.state == oldsrv::guild_create_transaction::
                                 GUILD_CREATE_TRANSACTION_REFUND_COMPLETE &&
        transaction.command_result_delivered &&
        !transaction.money_update_pending;
    const bool success_settled =
        transaction.state == oldsrv::guild_create_transaction::
                                  GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED &&
        transaction.result_observed && transaction.command_result_delivered &&
        transaction.key_observed && transaction.key_synchronized;
    if (refund_settled || success_settled) {
        // NOTI71/history are separately journaled effects.  They may complete
        // after the debit/result lane is retired (for example 0x040B arriving
        // before 0x040C or a 0x040C received while selecting a character).
        RetireTransactionLocked(owner, found);
    }
}

std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
FindOwnedTransactionLocked(CUser* user, GuildCreateOwnerKey& owner) {
    if (!MakeOwner(user, owner)) {
        return GuildCreateTransactions().end();
    }
    return GuildCreateTransactions().find(owner);
}

bool IsDebitPending(const GuildCreateTransactionRecord& transaction) {
    return transaction.state != oldsrv::guild_create_transaction::
                                    GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED &&
           transaction.state != oldsrv::guild_create_transaction::
                                    GUILD_CREATE_TRANSACTION_REFUND_COMPLETE;
}

void CopyTransactionView(
    const GuildCreateOwnerKey& owner,
    const GuildCreateTransactionRecord& transaction,
    oldsrv::guild_create_transaction::GuildCreateTransactionView* view) {
    view->route_uid = transaction.route_uid;
    view->server_group = transaction.server_group;
    view->account_id = owner.account_id;
    view->charac_no = owner.charac_no;
    view->charged_money = transaction.charged_money;
    view->refund_remaining = transaction.refund_remaining;
    view->previous_create_right = transaction.previous_create_right;
    view->guild_key = transaction.guild_key;
    view->result_code = transaction.result_code;
    view->state = transaction.state;
    view->result_observed = transaction.result_observed;
    view->key_observed = transaction.key_observed;
    view->command_result_delivered = transaction.command_result_delivered;
    view->key_synchronized = transaction.key_synchronized;
    view->confirmation_observed = transaction.confirmation_observed;
    view->confirmation_notification_delivered =
        transaction.confirmation_notification_delivered;
    view->confirmation_history_delivered =
        transaction.confirmation_history_delivered;
    view->confirmation_delivered = transaction.confirmation_delivered;
    view->money_update_pending = transaction.money_update_pending;
    view->remote_reply_possible = transaction.remote_reply_possible;
    std::memcpy(view->guild_name,
                transaction.guild_name,
                sizeof(view->guild_name));
}

void RecordAuthoritativeKey(GuildCreateTransactionRecord& transaction,
                            uint32_t guild_key,
                            const char* guild_name,
                            size_t guild_name_capacity) {
    if (guild_key == 0) {
        return;
    }
    if (transaction.state == oldsrv::guild_create_transaction::
                                 GUILD_CREATE_TRANSACTION_CONFLICT) {
        return;
    }
    if (transaction.key_observed && transaction.guild_key != guild_key) {
        transaction.state = oldsrv::guild_create_transaction::
                                GUILD_CREATE_TRANSACTION_CONFLICT;
        return;
    }
    if (transaction.state == oldsrv::guild_create_transaction::
                                 GUILD_CREATE_TRANSACTION_REFUND_PENDING ||
        transaction.state == oldsrv::guild_create_transaction::
                                 GUILD_CREATE_TRANSACTION_REFUND_COMPLETE) {
        transaction.state = oldsrv::guild_create_transaction::
                                GUILD_CREATE_TRANSACTION_CONFLICT;
        return;
    }
    transaction.guild_key = guild_key;
    transaction.key_observed = true;
    transaction.refund_remaining = 0;
    transaction.state =
        transaction.result_observed
            ? oldsrv::guild_create_transaction::
                  GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED
            : oldsrv::guild_create_transaction::
                  GUILD_CREATE_TRANSACTION_AWAITING_RESULT;
    if (guild_name &&
        IsRequestedName(transaction, guild_name, guild_name_capacity)) {
        const int length = BoundedStringLength(guild_name, guild_name_capacity);
        std::memset(transaction.guild_name, 0, sizeof(transaction.guild_name));
        std::memcpy(transaction.guild_name,
                    guild_name,
                    static_cast<size_t>(length));
    }
}

oldsrv::guild_create_transaction::GuildCreateObservation
ObserveRetiredReplyLocked(int inter_signal,
                          int route_uid,
                          const char* payload,
                          int payload_size) {
    std::map<int, GuildCreateRetiredRecord>::iterator retired =
        GuildCreateRetiredTransactions().find(route_uid);
    if (retired == GuildCreateRetiredTransactions().end()) {
        // The route is quarantined but no effect record remains.  0x043F and
        // 0x040C are create-only frames; 0x040B is also blocked because there
        // is no owner/effect evidence left with which to distinguish it from
        // an old key transition.
        return oldsrv::guild_create_transaction::
            GUILD_CREATE_OBSERVATION_STALE_ROUTE;
    }

    GuildCreateRetiredRecord& record = retired->second;
    GuildCreateTransactionRecord& transaction = record.transaction;
    if (inter_signal == kGuildCreateReplySignal &&
        payload_size == static_cast<int>(sizeof(Packet_Guild_Create_Reply))) {
        const Packet_Guild_Create_Reply& reply =
            *reinterpret_cast<const Packet_Guild_Create_Reply*>(payload);
        if (reply.header.type != 0x043Fu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != record.owner.charac_no ||
            reply.result_code < 0 || reply.result_code > 0xff ||
            (reply.result_code == 0 &&
             !IsRequestedName(transaction,
                              reply.guild_name,
                              sizeof(reply.guild_name)))) {
            return oldsrv::guild_create_transaction::
                GUILD_CREATE_OBSERVATION_STALE_ROUTE;
        }
        if (!transaction.result_observed ||
            transaction.result_code != reply.result_code) {
            transaction.state = oldsrv::guild_create_transaction::
                GUILD_CREATE_TRANSACTION_CONFLICT;
        }
        return oldsrv::guild_create_transaction::
            GUILD_CREATE_OBSERVATION_STALE_ROUTE;
    }

    if (inter_signal == kGuildSetKeySignal &&
        payload_size == static_cast<int>(sizeof(Packet_Monitor_Set_Guild_Key))) {
        const Packet_Monitor_Set_Guild_Key& reply =
            *reinterpret_cast<const Packet_Monitor_Set_Guild_Key*>(payload);
        if (reply.header.type != 0x040Bu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != record.owner.charac_no) {
            return oldsrv::guild_create_transaction::
                GUILD_CREATE_OBSERVATION_NO_MATCH;
        }
        // A remotely attempted route remains quarantined because the protocol
        // has no nonce.  Once its create transaction is retired, even an exact
        // 0x040B duplicate must not project an old key into a later lifecycle.
        if (reply.guild_key != 0 && transaction.result_observed &&
            transaction.result_code != 0) {
            // The negative result was already refunded/retired, yet the same
            // route now supplies an authoritative key.  Preserve this as a
            // contradiction (no second refund and no key projection).
            transaction.guild_key = reply.guild_key;
            transaction.key_observed = true;
            transaction.state = oldsrv::guild_create_transaction::
                GUILD_CREATE_TRANSACTION_CONFLICT;
        }
        return oldsrv::guild_create_transaction::
            GUILD_CREATE_OBSERVATION_STALE_ROUTE;
    }

    if (inter_signal == kGuildCreateNoticeSignal &&
        payload_size == static_cast<int>(
                            sizeof(Packet_Monitor_Notice_Guild_Create_ToUser))) {
        const Packet_Monitor_Notice_Guild_Create_ToUser& reply =
            *reinterpret_cast<
                const Packet_Monitor_Notice_Guild_Create_ToUser*>(payload);
        if (reply.header.type != 0x040Cu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != record.owner.charac_no ||
            reply.guild_key == 0 ||
            !IsRequestedName(transaction,
                             reply.guild_name,
                             sizeof(reply.guild_name))) {
            return oldsrv::guild_create_transaction::
                GUILD_CREATE_OBSERVATION_STALE_ROUTE;
        }
        if (transaction.confirmation_delivered) {
            return oldsrv::guild_create_transaction::
                GUILD_CREATE_OBSERVATION_STALE_ROUTE;
        }
        if (transaction.state == oldsrv::guild_create_transaction::
                                     GUILD_CREATE_TRANSACTION_REFUND_COMPLETE ||
            transaction.state == oldsrv::guild_create_transaction::
                                     GUILD_CREATE_TRANSACTION_REFUND_PENDING ||
            (transaction.result_observed && transaction.result_code != 0)) {
            transaction.state = oldsrv::guild_create_transaction::
                GUILD_CREATE_TRANSACTION_CONFLICT;
            return oldsrv::guild_create_transaction::
                GUILD_CREATE_OBSERVATION_STALE_ROUTE;
        }
        transaction.confirmation_observed = true;
        RecordAuthoritativeKey(transaction,
                               reply.guild_key,
                               reply.guild_name,
                               sizeof(reply.guild_name));
        return transaction.state == oldsrv::guild_create_transaction::
                                        GUILD_CREATE_TRANSACTION_CONFLICT
                   ? oldsrv::guild_create_transaction::
                         GUILD_CREATE_OBSERVATION_STALE_ROUTE
                   : oldsrv::guild_create_transaction::
                         GUILD_CREATE_OBSERVATION_MATCHED;
    }

    return oldsrv::guild_create_transaction::
        GUILD_CREATE_OBSERVATION_STALE_ROUTE;
}

}  // namespace

namespace oldsrv {
namespace guild_create_transaction {

GuildCreateTransactionView::GuildCreateTransactionView()
    : route_uid(-1),
      server_group(0),
      account_id(0),
      charac_no(0),
      charged_money(0),
      refund_remaining(0),
      previous_create_right(0),
      guild_key(0),
      result_code(0),
      state(GUILD_CREATE_TRANSACTION_PREPARED),
      result_observed(false),
      key_observed(false),
      command_result_delivered(false),
      key_synchronized(false),
      confirmation_observed(false),
      confirmation_notification_delivered(false),
      confirmation_history_delivered(false),
      confirmation_delivered(false),
      money_update_pending(false),
      remote_reply_possible(false) {
    std::memset(guild_name, 0, sizeof(guild_name));
}

GuildCreatePublicationGuard::GuildCreatePublicationGuard() {
    GuildCreatePublicationMutex().lock();
}

GuildCreatePublicationGuard::~GuildCreatePublicationGuard() {
    GuildCreatePublicationMutex().unlock();
}

bool HasPendingDebit(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    const std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
        found = FindOwnedTransactionLocked(user, owner);
    return found != GuildCreateTransactions().end() &&
           IsDebitPending(found->second);
}

bool Prepare(CUser* user,
             int charged_money,
             int previous_create_right,
             const char* guild_name,
             size_t guild_name_length) {
    if (!user || charged_money < 0 || !guild_name || guild_name_length == 0u ||
        guild_name_length >= 23u || guild_name[guild_name_length] != '\0') {
        return false;
    }

    GuildCreateOwnerKey owner;
    if (!MakeOwner(user, owner)) {
        return false;
    }
    const int route_uid = user->GetUID();
    if (route_uid < 0) {
        return false;
    }

    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>& transactions =
        GuildCreateTransactions();
    if (transactions.find(owner) != transactions.end() ||
        GuildCreateRoutes().find(route_uid) != GuildCreateRoutes().end()) {
        return false;
    }

    GuildCreateTransactionRecord transaction;
    transaction.route_uid = route_uid;
    transaction.server_group = static_cast<int>(user->GetServerGroup());
    transaction.charged_money = charged_money;
    transaction.refund_remaining = charged_money;
    transaction.previous_create_right = previous_create_right;
    transaction.started_at = static_cast<uint32_t>(
        GlobalData::s_systemTime_.getCurSec());
    transaction.generation = ++NextGuildCreateGeneration();
    std::memcpy(transaction.guild_name, guild_name, guild_name_length);
    transactions.insert(std::make_pair(owner, transaction));
    GuildCreateRoutes().insert(std::make_pair(route_uid, owner));
    return true;
}

bool CancelPrepared(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end() ||
        found->second.state != GUILD_CREATE_TRANSACTION_PREPARED) {
        return false;
    }
    RetireTransactionLocked(owner, found);
    return true;
}

bool MarkDebited(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end() ||
        found->second.state != GUILD_CREATE_TRANSACTION_PREPARED) {
        return false;
    }
    found->second.state = GUILD_CREATE_TRANSACTION_DEBITED;
    return true;
}

bool MarkDebitCommitUncertain(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end() ||
        found->second.state != GUILD_CREATE_TRANSACTION_PREPARED) {
        return false;
    }
    // The caller observed a successful inventory debit but could not commit
    // DEBITED.  Do not mint a refund from PREPARED and do not send remotely;
    // preserve the owner journal for explicit reconcile.
    found->second.state = GUILD_CREATE_TRANSACTION_RECONCILE_REQUIRED;
    return true;
}

bool MarkRequestAttempted(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end() ||
        found->second.state != GUILD_CREATE_TRANSACTION_DEBITED) {
        return false;
    }
    found->second.remote_reply_possible = true;
    found->second.started_at = static_cast<uint32_t>(
        GlobalData::s_systemTime_.getCurSec());
    found->second.state = GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED;
    return true;
}

bool MarkRequestAcceptedOrUncertain(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end()) {
        return false;
    }
    if (found->second.state == GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED) {
        found->second.state = GUILD_CREATE_TRANSACTION_AWAITING_RESULT;
    }
    // A very fast authoritative reply may already have advanced the record.
    return true;
}

bool MarkDefiniteSendRejected(CUser* user) {
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end() ||
        (found->second.state != GUILD_CREATE_TRANSACTION_DEBITED &&
         found->second.state != GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED)) {
        return false;
    }
    found->second.result_observed = true;
    found->second.result_code = 1;
    found->second.remote_reply_possible = false;
    found->second.state = GUILD_CREATE_TRANSACTION_REFUND_PENDING;
    return true;
}

GuildCreateObservation ObserveServerReply(int inter_signal,
                                          int route_uid,
                                          const char* payload,
                                          int payload_size) {
    if (!payload || payload_size <= 0) {
        return GUILD_CREATE_OBSERVATION_NO_MATCH;
    }

    MutexGuard effect_execution(&GuildCreateEffectMutex());
    MutexGuard lock(&GuildCreateJournalMutex());
    const std::map<int, GuildCreateOwnerKey>::const_iterator route =
        GuildCreateRoutes().find(route_uid);
    if (route == GuildCreateRoutes().end()) {
        return GUILD_CREATE_OBSERVATION_NO_MATCH;
    }
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(route->second);
    if (found == GuildCreateTransactions().end() ||
        found->second.route_uid != route_uid) {
        return ObserveRetiredReplyLocked(
            inter_signal, route_uid, payload, payload_size);
    }
    GuildCreateTransactionRecord& transaction = found->second;
    if (!transaction.remote_reply_possible ||
        transaction.state == GUILD_CREATE_TRANSACTION_PREPARED ||
        transaction.state == GUILD_CREATE_TRANSACTION_DEBITED) {
        // The route is deliberately published before the debit.  Replies are
        // not eligible evidence until MarkRequestAttempted establishes that a
        // remote request can exist, otherwise an old UID frame can mutate the
        // prepare/debit window.
        return inter_signal == kGuildSetKeySignal
                   ? GUILD_CREATE_OBSERVATION_NO_MATCH
                   : GUILD_CREATE_OBSERVATION_STALE_ROUTE;
    }

    if (inter_signal == kGuildCreateReplySignal &&
        payload_size == static_cast<int>(sizeof(Packet_Guild_Create_Reply))) {
        const Packet_Guild_Create_Reply& reply =
            *reinterpret_cast<const Packet_Guild_Create_Reply*>(payload);
        if (reply.header.type != 0x043Fu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != route->second.charac_no ||
            reply.result_code < 0 || reply.result_code > 0xff) {
            return GUILD_CREATE_OBSERVATION_NO_MATCH;
        }
        if (reply.result_code == 0 &&
            !IsRequestedName(transaction,
                             reply.guild_name,
                             sizeof(reply.guild_name))) {
            return GUILD_CREATE_OBSERVATION_NO_MATCH;
        }
        if (transaction.result_observed) {
            if (transaction.result_code != reply.result_code) {
                transaction.state = GUILD_CREATE_TRANSACTION_CONFLICT;
                return GUILD_CREATE_OBSERVATION_STALE_ROUTE;
            }
            return !transaction.command_result_delivered
                       ? GUILD_CREATE_OBSERVATION_MATCHED
                       : GUILD_CREATE_OBSERVATION_STALE_ROUTE;
        }
        transaction.result_observed = true;
        transaction.result_code = reply.result_code;
        if (reply.result_code == 0) {
            transaction.state = transaction.key_observed
                                    ? GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED
                                    : GUILD_CREATE_TRANSACTION_AWAITING_KEY;
        } else if (transaction.key_observed) {
            transaction.state = GUILD_CREATE_TRANSACTION_CONFLICT;
        } else {
            transaction.state = GUILD_CREATE_TRANSACTION_REFUND_PENDING;
        }
        return GUILD_CREATE_OBSERVATION_MATCHED;
    }

    if (inter_signal == kGuildSetKeySignal &&
        payload_size == static_cast<int>(sizeof(Packet_Monitor_Set_Guild_Key))) {
        const Packet_Monitor_Set_Guild_Key& reply =
            *reinterpret_cast<const Packet_Monitor_Set_Guild_Key*>(payload);
        if (reply.header.type != 0x040Bu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != route->second.charac_no) {
            return GUILD_CREATE_OBSERVATION_NO_MATCH;
        }
        if (reply.guild_key != 0) {
            RecordAuthoritativeKey(transaction, reply.guild_key, 0, 0u);
        }
        return GUILD_CREATE_OBSERVATION_MATCHED;
    }

    if (inter_signal == kGuildCreateNoticeSignal &&
        payload_size == static_cast<int>(
                            sizeof(Packet_Monitor_Notice_Guild_Create_ToUser))) {
        const Packet_Monitor_Notice_Guild_Create_ToUser& reply =
            *reinterpret_cast<
                const Packet_Monitor_Notice_Guild_Create_ToUser*>(payload);
        if (reply.header.type != 0x040Cu ||
            reply.header.size != sizeof(reply) ||
            reply.target_user_uid != route_uid ||
            reply.target_charac_no != route->second.charac_no ||
            reply.guild_key == 0 ||
            !IsRequestedName(transaction,
                             reply.guild_name,
                             sizeof(reply.guild_name))) {
            return GUILD_CREATE_OBSERVATION_NO_MATCH;
        }
        transaction.confirmation_observed = true;
        RecordAuthoritativeKey(transaction,
                               reply.guild_key,
                               reply.guild_name,
                               sizeof(reply.guild_name));
        return transaction.state == GUILD_CREATE_TRANSACTION_CONFLICT
                   ? GUILD_CREATE_OBSERVATION_STALE_ROUTE
                   : GUILD_CREATE_OBSERVATION_MATCHED;
    }

    return GUILD_CREATE_OBSERVATION_NO_MATCH;
}

bool IsReplyRouteOwnedByUser(CUser* user,
                             int route_uid,
                             uint32_t target_charac_no) {
    if (!user || route_uid < 0 || target_charac_no == 0) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    const std::map<int, GuildCreateOwnerKey>::const_iterator route =
        GuildCreateRoutes().find(route_uid);
    return route != GuildCreateRoutes().end() &&
           route->second.account_id ==
               static_cast<uint32_t>(user->get_acc_id()) &&
           route->second.charac_no == target_charac_no;
}

bool IsReplyRouteTracked(int route_uid) {
    if (route_uid < 0) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    return GuildCreateRoutes().find(route_uid) != GuildCreateRoutes().end();
}

bool DrainUndeliverableReply(int inter_signal,
                             int route_uid,
                             const char* payload,
                             int payload_size) {
    GuildCreatePublicationGuard publication;
    return ObserveServerReply(inter_signal, route_uid, payload, payload_size) !=
           GUILD_CREATE_OBSERVATION_NO_MATCH;
}

bool DrainMissingUserReply(int inter_signal,
                           int route_uid,
                           const char* payload,
                           int payload_size) {
    return DrainUndeliverableReply(
        inter_signal, route_uid, payload, payload_size);
}

bool Reconcile(CUser* user) {
    // Serialize typed server evidence against the complete external refund
    // effect without holding the journal mutex across CInventory/CUser calls.
    MutexGuard effect_execution(&GuildCreateEffectMutex());
    GuildCreateOwnerKey owner;
    uint64_t generation = 0;
    uint32_t authoritative_guild_key = 0;
    int refund_requested = 0;
    int previous_create_right = 0;
    bool restore_create_right = false;
    bool retry_money_update = false;
    {
        MutexGuard lock(&GuildCreateJournalMutex());
        std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
            found = FindOwnedTransactionLocked(user, owner);
        if (found == GuildCreateTransactions().end() ||
            found->second.refund_claimed) {
            return false;
        }
        const uint32_t cached_guild_key =
            static_cast<uint32_t>(user->get_charac_guildkey());
        if (cached_guild_key != 0 && found->second.remote_reply_possible &&
            (found->second.state == GUILD_CREATE_TRANSACTION_REFUND_PENDING ||
             found->second.state == GUILD_CREATE_TRANSACTION_REFUND_COMPLETE)) {
            // A non-zero key loaded for the same account/character is stronger
            // evidence than a contradictory failure result.  Do not claim or
            // continue a refund; retain the conflict for provider reconcile.
            found->second.guild_key = cached_guild_key;
            found->second.key_observed = true;
            found->second.state = GUILD_CREATE_TRANSACTION_CONFLICT;
            return false;
        }
        if (cached_guild_key != 0 &&
            (found->second.state ==
                 GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED ||
             found->second.state == GUILD_CREATE_TRANSACTION_AWAITING_RESULT ||
             found->second.state == GUILD_CREATE_TRANSACTION_AWAITING_KEY ||
             found->second.state ==
                 GUILD_CREATE_TRANSACTION_RECONCILE_REQUIRED)) {
            // The request was submitted while the character had key zero.
            // A later non-zero key loaded for the same account/character is
            // therefore authoritative success evidence even when all three
            // live result routes were lost.  It settles the debit but does not
            // fabricate a missing 0x040C confirmation/history event.
            RecordAuthoritativeKey(found->second, cached_guild_key, 0, 0u);
            found->second.key_synchronized = true;
        }
        if (found->second.state ==
                GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED &&
            found->second.key_observed) {
            authoritative_guild_key = found->second.guild_key;
        } else if (found->second.state !=
                       GUILD_CREATE_TRANSACTION_REFUND_PENDING &&
                   !(found->second.state ==
                         GUILD_CREATE_TRANSACTION_REFUND_COMPLETE &&
                     found->second.money_update_pending)) {
            return false;
        }
        if (authoritative_guild_key != 0) {
            generation = found->second.generation;
        } else {
            found->second.refund_claimed = true;
            generation = found->second.generation;
            refund_requested = found->second.refund_remaining;
            previous_create_right = found->second.previous_create_right;
            restore_create_right = !found->second.create_right_restored;
            retry_money_update = found->second.money_update_pending;
        }
    }

    if (authoritative_guild_key != 0) {
        if (static_cast<uint32_t>(user->get_charac_guildkey()) !=
            authoritative_guild_key) {
            return false;
        }
        return MarkGuildKeySynchronized(user, authoritative_guild_key);
    }

    CInventory* const inventory = user ? user->getCurCharacInvenW() : 0;
    if (!inventory) {
        MutexGuard lock(&GuildCreateJournalMutex());
        std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
            found = GuildCreateTransactions().find(owner);
        if (found != GuildCreateTransactions().end() &&
            found->second.generation == generation) {
            found->second.refund_claimed = false;
        }
        return false;
    }

    int actual_refund = 0;
    if (refund_requested > 0) {
        actual_refund = inventory->gain_money(
            refund_requested,
            static_cast<eMoneyAddReason>(25),
            true,
            0);
        if (actual_refund < 0) {
            actual_refund = 0;
        } else if (actual_refund > refund_requested) {
            actual_refund = refund_requested;
        }
    }
    if (restore_create_right) {
        user->set_guild_create_right(
            static_cast<unsigned char>(previous_create_right));
    }
    const bool publish_money_update = retry_money_update || actual_refund > 0;
    const bool money_update_succeeded =
        !publish_money_update ||
        user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                 static_cast<ENUM_ITEMSPACE>(0),
                                 0) == 1;
    user->UpdateData();

    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(owner);
    if (found == GuildCreateTransactions().end() ||
        found->second.generation != generation) {
        return false;
    }
    GuildCreateTransactionRecord& transaction = found->second;
    transaction.refund_claimed = false;
    transaction.create_right_restored =
        transaction.create_right_restored || restore_create_right;
    transaction.money_update_pending =
        publish_money_update && !money_update_succeeded;
    transaction.refund_remaining -= actual_refund;
    if (transaction.refund_remaining < 0) {
        transaction.refund_remaining = 0;
    }
    if (transaction.state == GUILD_CREATE_TRANSACTION_CONFLICT) {
        // A contradictory non-zero key raced an already claimed refund.  The
        // external gain cannot be undone safely here; retain the conflict for
        // explicit reconciliation and never erase it as a normal refund.
        return false;
    }
    if (transaction.refund_remaining == 0 &&
        transaction.create_right_restored) {
        transaction.state = GUILD_CREATE_TRANSACTION_REFUND_COMPLETE;
        CompleteIfSettledLocked(owner, found);
    }
    return actual_refund > 0 ||
           (!publish_money_update && refund_requested == 0) ||
           (publish_money_update && money_update_succeeded);
}

namespace {

bool GetRetiredConfirmationView(
    CUser* user,
    GuildCreateTransactionView* view) {
    GuildCreateOwnerKey owner;
    if (!view || !MakeOwner(user, owner)) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    uint64_t newest_generation = 0;
    const GuildCreateTransactionRecord* matched = 0;
    const std::map<int, GuildCreateRetiredRecord>& retired =
        GuildCreateRetiredTransactions();
    for (std::map<int, GuildCreateRetiredRecord>::const_iterator current =
             retired.begin();
         current != retired.end();
         ++current) {
        const GuildCreateTransactionRecord& transaction =
            current->second.transaction;
        if (SameOwner(current->second.owner, owner) &&
            transaction.state == GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED &&
            transaction.key_observed && transaction.guild_key != 0 &&
            transaction.confirmation_observed &&
            !transaction.confirmation_delivered &&
            (!matched || transaction.generation >= newest_generation)) {
            matched = &transaction;
            newest_generation = transaction.generation;
        }
    }
    if (!matched) {
        return false;
    }
    CopyTransactionView(owner, *matched, view);
    return true;
}

bool ReconcileConfirmationProjection(CUser* user,
                                     const GuildCreateTransactionView& view,
                                     bool retired_effect) {
    if (view.state == GUILD_CREATE_TRANSACTION_CONFLICT ||
        view.state == GUILD_CREATE_TRANSACTION_REFUND_PENDING ||
        view.state == GUILD_CREATE_TRANSACTION_REFUND_COMPLETE ||
        !view.key_observed || view.guild_key == 0 ||
        !view.confirmation_observed || view.confirmation_delivered ||
        view.guild_name[0] == '\0') {
        return false;
    }
    if (retired_effect && user->get_state() == 2) {
        // A retired route cannot prove that its old key is still current for a
        // newly loaded character list.  Keep the effect journal pending until
        // character selection exposes the current authoritative key.
        return false;
    }
    if (retired_effect && user->get_state() > 2 &&
        static_cast<uint32_t>(user->get_charac_guildkey()) != view.guild_key) {
        // Core success was already synchronized before this effect journal was
        // retired.  A later zero/different key is a newer lifecycle; without a
        // provider status query the old 0x040C must not resurrect it.
        MarkGuildCreateProjectionConflict(
            user, view.guild_key, view.charac_no);
        return false;
    }
    const GuildKeySync::Result result =
        GuildKeySync::SynchronizeAuthoritativeNonZero(
            user,
            view.charac_no,
            view.guild_key,
            GuildKeySync::kConfirmation,
            view.guild_name);
    if (result == GuildKeySync::kConflict) {
        MarkGuildCreateProjectionConflict(
            user, view.guild_key, view.charac_no);
        return false;
    }
    if (result == GuildKeySync::kRejected) {
        return false;
    }
    if (result == GuildKeySync::kSynchronized) {
        MarkGuildCreateConfirmationDelivered(user, view.guild_key);
    }
    // kDeferred still projects the key into the login character row.  The
    // notification/history effects remain pending until a selected character
    // exists and ReconcileDeferredResult is called again.
    MarkGuildKeySynchronized(user, view.guild_key, view.charac_no);
    return true;
}

}  // namespace

bool ReconcileDeferredResult(CUser* user) {
    GuildCreatePublicationGuard publication;
    GuildCreateTransactionView view;
    const bool has_active_transaction = GetTransactionView(user, &view);
    if (!has_active_transaction) {
        return GetRetiredConfirmationView(user, &view) &&
               ReconcileConfirmationProjection(user, view, true);
    }

    PacketGuard command_result;
    const bool publish_command_result =
        view.state != GUILD_CREATE_TRANSACTION_CONFLICT &&
        view.result_observed && !view.command_result_delivered;
    if (publish_command_result &&
        (!oldsrv::guild_create_wire::PutCommandStatus(
             command_result,
             ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT,
             view.result_code == 0,
             static_cast<unsigned char>(view.result_code)) ||
         !oldsrv::guild_create_wire::Finalize(command_result))) {
        // Preserve the journal unchanged when the response envelope cannot be
        // built.  No refund/history/notification may precede this preflight.
        return false;
    }

    const bool success_projection_reconciled =
        ReconcileConfirmationProjection(user, view, false);

    const bool reconciled = Reconcile(user);
    if (publish_command_result && user->Send(command_result) == 1) {
        MarkCommandResultDelivered(user, view.charac_no);
        return true;
    }
    return reconciled || success_projection_reconciled;
}

bool MarkCommandResultDelivered(CUser* user,
                                uint32_t target_charac_no) {
    if (!user) {
        return false;
    }
    GuildCreateOwnerKey owner;
    owner.account_id = static_cast<uint32_t>(user->get_acc_id());
    owner.charac_no = target_charac_no != 0
                          ? target_charac_no
                          : static_cast<uint32_t>(user->getCurCharacNo());
    if (owner.charac_no == 0) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(owner);
    if (found == GuildCreateTransactions().end()) {
        return false;
    }
    found->second.command_result_delivered = true;
    CompleteIfSettledLocked(owner, found);
    return true;
}

bool MarkGuildKeySynchronized(CUser* user,
                              uint32_t guild_key,
                              uint32_t target_charac_no) {
    if (!user || guild_key == 0) {
        return false;
    }
    GuildCreateOwnerKey owner;
    owner.account_id = static_cast<uint32_t>(user->get_acc_id());
    owner.charac_no = target_charac_no != 0
                          ? target_charac_no
                          : static_cast<uint32_t>(user->getCurCharacNo());
    if (owner.charac_no == 0) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(owner);
    if (found == GuildCreateTransactions().end() ||
        !found->second.key_observed || found->second.guild_key != guild_key ||
        found->second.state == GUILD_CREATE_TRANSACTION_CONFLICT) {
        return false;
    }
    found->second.key_synchronized = true;
    CompleteIfSettledLocked(owner, found);
    return true;
}

bool MarkGuildCreateProjectionConflict(CUser* user,
                                       uint32_t guild_key,
                                       uint32_t target_charac_no) {
    if (!user || guild_key == 0) {
        return false;
    }
    GuildCreateOwnerKey owner;
    owner.account_id = static_cast<uint32_t>(user->get_acc_id());
    owner.charac_no = target_charac_no != 0
                          ? target_charac_no
                          : static_cast<uint32_t>(user->getCurCharacNo());
    if (owner.charac_no == 0) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(owner);
    if (found != GuildCreateTransactions().end() &&
        found->second.key_observed && found->second.guild_key == guild_key) {
        found->second.state = GUILD_CREATE_TRANSACTION_CONFLICT;
        return true;
    }

    uint64_t newest_generation = 0;
    GuildCreateTransactionRecord* matched = 0;
    std::map<int, GuildCreateRetiredRecord>& retired =
        GuildCreateRetiredTransactions();
    for (std::map<int, GuildCreateRetiredRecord>::iterator current =
             retired.begin();
         current != retired.end();
         ++current) {
        GuildCreateTransactionRecord& transaction = current->second.transaction;
        if (SameOwner(current->second.owner, owner) &&
            transaction.key_observed && transaction.guild_key == guild_key &&
            (!matched || transaction.generation >= newest_generation)) {
            matched = &transaction;
            newest_generation = transaction.generation;
        }
    }
    if (!matched) {
        return false;
    }
    matched->state = GUILD_CREATE_TRANSACTION_CONFLICT;
    return true;
}

bool GetGuildCreateConfirmationEffects(
    CUser* user,
    uint32_t guild_key,
    bool* notification_delivered,
    bool* history_delivered) {
    if (!notification_delivered || !history_delivered || guild_key == 0) {
        return false;
    }
    GuildCreateOwnerKey owner;
    if (!MakeOwner(user, owner)) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    const std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
        active = GuildCreateTransactions().find(owner);
    if (active != GuildCreateTransactions().end() &&
        active->second.key_observed && active->second.guild_key == guild_key) {
        *notification_delivered =
            active->second.confirmation_notification_delivered;
        *history_delivered = active->second.confirmation_history_delivered;
        return true;
    }

    uint64_t newest_generation = 0;
    const GuildCreateTransactionRecord* matched = 0;
    const std::map<int, GuildCreateRetiredRecord>& retired =
        GuildCreateRetiredTransactions();
    for (std::map<int, GuildCreateRetiredRecord>::const_iterator current =
             retired.begin();
         current != retired.end();
         ++current) {
        if (SameOwner(current->second.owner, owner) &&
            current->second.transaction.key_observed &&
            current->second.transaction.guild_key == guild_key &&
            (!matched ||
             current->second.transaction.generation >= newest_generation)) {
            matched = &current->second.transaction;
            newest_generation = current->second.transaction.generation;
        }
    }
    if (!matched) {
        return false;
    }
    *notification_delivered =
        matched->confirmation_notification_delivered;
    *history_delivered = matched->confirmation_history_delivered;
    return true;
}

namespace {

bool MarkGuildCreateEffectDeliveredLocked(const GuildCreateOwnerKey& owner,
                                          uint32_t guild_key,
                                          bool notification_effect) {
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator active =
        GuildCreateTransactions().find(owner);
    if (active != GuildCreateTransactions().end() &&
        active->second.key_observed && active->second.guild_key == guild_key &&
        active->second.state != GUILD_CREATE_TRANSACTION_CONFLICT) {
        if (notification_effect) {
            active->second.confirmation_notification_delivered = true;
        } else {
            active->second.confirmation_history_delivered = true;
        }
        active->second.confirmation_delivered =
            active->second.confirmation_notification_delivered &&
            active->second.confirmation_history_delivered;
        return true;
    }

    uint64_t newest_generation = 0;
    GuildCreateTransactionRecord* matched = 0;
    std::map<int, GuildCreateRetiredRecord>& retired =
        GuildCreateRetiredTransactions();
    for (std::map<int, GuildCreateRetiredRecord>::iterator current =
             retired.begin();
         current != retired.end();
         ++current) {
        GuildCreateTransactionRecord& transaction = current->second.transaction;
        if (SameOwner(current->second.owner, owner) &&
            transaction.key_observed && transaction.guild_key == guild_key &&
            transaction.state != GUILD_CREATE_TRANSACTION_CONFLICT &&
            (!matched || transaction.generation >= newest_generation)) {
            matched = &transaction;
            newest_generation = transaction.generation;
        }
    }
    if (!matched) {
        return false;
    }
    if (notification_effect) {
        matched->confirmation_notification_delivered = true;
    } else {
        matched->confirmation_history_delivered = true;
    }
    matched->confirmation_delivered =
        matched->confirmation_notification_delivered &&
        matched->confirmation_history_delivered;
    return true;
}

}  // namespace

bool MarkGuildCreateNotificationDelivered(CUser* user,
                                           uint32_t guild_key) {
    GuildCreateOwnerKey owner;
    if (guild_key == 0 || !MakeOwner(user, owner)) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    return MarkGuildCreateEffectDeliveredLocked(owner, guild_key, true);
}

bool MarkGuildCreateHistoryDelivered(CUser* user,
                                      uint32_t guild_key) {
    GuildCreateOwnerKey owner;
    if (guild_key == 0 || !MakeOwner(user, owner)) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    return MarkGuildCreateEffectDeliveredLocked(owner, guild_key, false);
}

bool MarkGuildCreateConfirmationDelivered(CUser* user,
                                          uint32_t guild_key) {
    if (guild_key == 0) {
        return false;
    }
    GuildCreateOwnerKey owner;
    if (!MakeOwner(user, owner)) {
        return false;
    }
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator found =
        GuildCreateTransactions().find(owner);
    if (found != GuildCreateTransactions().end() &&
        found->second.key_observed && found->second.guild_key == guild_key &&
        found->second.state != GUILD_CREATE_TRANSACTION_CONFLICT) {
        found->second.confirmation_delivered =
            found->second.confirmation_notification_delivered &&
            found->second.confirmation_history_delivered;
        return found->second.confirmation_delivered;
    }
    uint64_t newest_generation = 0;
    GuildCreateTransactionRecord* matched = 0;
    std::map<int, GuildCreateRetiredRecord>& retired =
        GuildCreateRetiredTransactions();
    for (std::map<int, GuildCreateRetiredRecord>::iterator current =
             retired.begin();
         current != retired.end();
         ++current) {
        GuildCreateTransactionRecord& transaction = current->second.transaction;
        if (SameOwner(current->second.owner, owner) &&
            transaction.key_observed && transaction.guild_key == guild_key &&
            transaction.state != GUILD_CREATE_TRANSACTION_CONFLICT &&
            (!matched || transaction.generation >= newest_generation)) {
            matched = &transaction;
            newest_generation = transaction.generation;
        }
    }
    if (!matched) {
        return false;
    }
    matched->confirmation_delivered =
        matched->confirmation_notification_delivered &&
        matched->confirmation_history_delivered;
    return matched->confirmation_delivered;
}

bool GetTransactionView(CUser* user, GuildCreateTransactionView* view) {
    if (!view) {
        return false;
    }
    GuildCreateOwnerKey owner;
    MutexGuard lock(&GuildCreateJournalMutex());
    const std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
        found = FindOwnedTransactionLocked(user, owner);
    if (found == GuildCreateTransactions().end()) {
        return false;
    }
    CopyTransactionView(owner, found->second, view);
    return true;
}

void Tick() {
    const uint32_t now = static_cast<uint32_t>(
        GlobalData::s_systemTime_.getCurSec());
    MutexGuard lock(&GuildCreateJournalMutex());
    std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>& transactions =
        GuildCreateTransactions();
    for (std::map<GuildCreateOwnerKey, GuildCreateTransactionRecord>::iterator
             current = transactions.begin();
         current != transactions.end();
         ++current) {
        GuildCreateTransactionRecord& transaction = current->second;
        if ((transaction.state == GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED ||
             transaction.state == GUILD_CREATE_TRANSACTION_AWAITING_RESULT ||
             transaction.state == GUILD_CREATE_TRANSACTION_AWAITING_KEY) &&
            now >= transaction.started_at &&
            now - transaction.started_at >=
                kReconcileObservationAgeSeconds) {
            transaction.state = GUILD_CREATE_TRANSACTION_RECONCILE_REQUIRED;
        }
    }
}

}  // namespace guild_create_transaction
}  // namespace oldsrv
