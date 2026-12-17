#include "old_data/db/character/knight_shield/db_knight_shield_deck.h"

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"

#include <climits>
#include <cstring>


namespace knight_shield_deck_db {
namespace {

static_assert(kDbSignal >= 0 && kDbSignal < 852,
              "Knight shield DB signal must fit both restored tables");

bool IsValidServerGroup(int server_group) {
    return (server_group >= 0 && server_group < 0x12) ||
           server_group == 99 || server_group == 100;
}

bool HasZeroReserved(const Message& message) {
    return message.reserved[0] == 0u && message.reserved[1] == 0u;
}

knight_shield::Deck GetDeck(const Message& message) {
    knight_shield::Deck deck;
    for (int slot = 0; slot < knight_shield::kDeckSlotCount; ++slot) {
        deck.item_ids[slot] = message.item_ids[slot];
    }
    return deck;
}

bool IsZeroDeck(const Message& message) {
    for (int slot = 0; slot < knight_shield::kDeckSlotCount; ++slot) {
        if (message.item_ids[slot] != 0) {
            return false;
        }
    }
    return true;
}

// The FeatureDB worker owns SQL integrity only. PVF managers and CUser
// inventory state belong to the game thread and are deliberately not read
// here; that boundary is checked before Queue() and again on the Inter reply.
bool IsStructurallyValidDeck(const Message& message) {
    const knight_shield::Deck deck = GetDeck(message);
    return knight_shield::IsWellFormedDeck(deck) &&
           knight_shield::IsKnightGrowType(message.deck_grow_type);
}

bool IsValidRequest(const Message& message, int user_idx) {
    if (message.magic != kMessageMagic ||
        message.version != kMessageVersion ||
        message.result != static_cast<uint8_t>(kResultRequest) ||
        message.user_idx != user_idx || user_idx == -1 ||
        message.account_id == 0u || message.charac_no == 0u ||
        !IsValidServerGroup(message.server_group) ||
        message.login_tick == 0u || message.correlation == 0u ||
        message.row_present != 0u || !HasZeroReserved(message)) {
        return false;
    }
    if (message.operation == kOperationLoad) {
        return knight_shield::IsKnightGrowType(message.deck_grow_type) &&
               message.revision == 0u && IsZeroDeck(message);
    }
    if (message.operation != kOperationSave) {
        return false;
    }
    return message.revision != UINT_MAX &&
           IsStructurallyValidDeck(message);
}

bool ExecuteLiteral(MySQL* database, const char* sql) {
    return database && database->set_query("%s", sql) &&
           database->exec(true);
}

class Transaction {
public:
    explicit Transaction(MySQL* database)
        : database_(database), active_(false) {}

    ~Transaction() { Rollback(); }

    bool Begin() {
        if (!ExecuteLiteral(database_, "start transaction")) {
            return false;
        }
        active_ = true;
        return true;
    }

    bool Commit() {
        if (!active_ || !ExecuteLiteral(database_, "commit")) {
            return false;
        }
        active_ = false;
        return true;
    }

    void Rollback() {
        if (active_) {
            ExecuteLiteral(database_, "rollback");
            active_ = false;
        }
    }

private:
    MySQL* database_;
    bool active_;

    Transaction(const Transaction&);
    Transaction& operator=(const Transaction&);
};

bool SendResult(int user_idx, const Message& response) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) {
        return false;
    }
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) {
        return false;
    }
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kDbSignal);
    *guard << user_idx;
    Message* const output = reinterpret_cast<Message*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Message))));
    if (!output) {
        return false;
    }
    *output = response;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool LoadDeck(MySQL* database, Message* response) {
    if (!database || !response ||
        !database->set_query(
            "seLect d.deck_grow_type,d.revision,d.slot_0,d.slot_1,"
            "d.slot_2,d.slot_3,d.slot_4 from knight_shield_deck d "
            "join charac_info c on c.charac_no=d.charac_no "
            "where d.server_group=%u and d.charac_no=%u and c.m_id=%u "
            "and c.delete_flag=0 "
            "and c.job=%u and c.grow_type=%u "
            "and d.deck_grow_type=c.grow_type limit 2",
            static_cast<unsigned int>(response->server_group),
            static_cast<unsigned int>(response->charac_no),
            static_cast<unsigned int>(response->account_id),
            static_cast<unsigned int>(knight_shield::kKnightJob),
            static_cast<unsigned int>(response->deck_grow_type)) ||
        !database->exec(true)) {
        return false;
    }
    const int row_count = database->get_n_rows();
    if (row_count == 0) {
        // A row for an obsolete grow type is not an empty current deck.  It
        // is rejected explicitly so a later revision-zero INSERT cannot
        // collide with hidden state under the (server_group,charac_no) key.
        if (!database->set_query(
                "seLect 1 from knight_shield_deck d "
                "join charac_info c on c.charac_no=d.charac_no "
                "where d.server_group=%u and d.charac_no=%u and c.m_id=%u "
                "and c.delete_flag=0 and c.job=%u and c.grow_type=%u "
                "and d.deck_grow_type<>c.grow_type limit 1",
                static_cast<unsigned int>(response->server_group),
                static_cast<unsigned int>(response->charac_no),
                static_cast<unsigned int>(response->account_id),
                static_cast<unsigned int>(knight_shield::kKnightJob),
                static_cast<unsigned int>(response->deck_grow_type)) ||
            !database->exec(true) || database->get_n_rows() != 0) {
            return false;
        }
        response->revision = 0u;
        response->row_present = 0u;
        std::memset(response->item_ids, 0, sizeof(response->item_ids));
        return true;
    }
    if (row_count != 1 || !database->fetch()) {
        return false;
    }

    unsigned char stored_grow_type = 0u;
    unsigned int stored_revision = 0u;
    if (!database->get_ubyte(0, stored_grow_type) ||
        !database->get_uint(1, stored_revision) || stored_revision == 0u) {
        return false;
    }
    response->deck_grow_type = stored_grow_type;
    response->revision = static_cast<uint32_t>(stored_revision);
    response->row_present = 1u;
    for (int slot = 0; slot < knight_shield::kDeckSlotCount; ++slot) {
        unsigned int item_id = 0u;
        if (!database->get_uint(slot + 2, item_id) || item_id > INT_MAX) {
            return false;
        }
        response->item_ids[slot] = static_cast<int32_t>(item_id);
    }
    return true;
}

bool VerifyPersistedDeck(MySQL* database, const Message& expected) {
    if (!database ||
        !database->set_query(
            "seLect d.deck_grow_type,d.revision,d.slot_0,d.slot_1,"
            "d.slot_2,d.slot_3,d.slot_4 from knight_shield_deck d "
            "join charac_info c on c.charac_no=d.charac_no "
            "where d.server_group=%u and d.charac_no=%u and c.m_id=%u "
            "and c.delete_flag=0 "
            "and c.job=%u and c.grow_type=%u "
            "and d.deck_grow_type=c.grow_type",
            static_cast<unsigned int>(expected.server_group),
            static_cast<unsigned int>(expected.charac_no),
            static_cast<unsigned int>(expected.account_id),
            static_cast<unsigned int>(knight_shield::kKnightJob),
            static_cast<unsigned int>(expected.deck_grow_type)) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch()) {
        return false;
    }
    unsigned char grow_type = 0u;
    unsigned int revision = 0u;
    if (!database->get_ubyte(0, grow_type) ||
        !database->get_uint(1, revision) ||
        grow_type != expected.deck_grow_type ||
        revision != expected.revision) {
        return false;
    }
    for (int slot = 0; slot < knight_shield::kDeckSlotCount; ++slot) {
        unsigned int item_id = 0u;
        if (!database->get_uint(slot + 2, item_id) ||
            item_id != static_cast<uint32_t>(expected.item_ids[slot])) {
            return false;
        }
    }
    return true;
}

bool PersistDeck(MySQL* database, Message* response) {
    if (!database || !response || !IsStructurallyValidDeck(*response) ||
        response->revision == UINT_MAX) {
        return false;
    }
    const uint32_t expected_revision = response->revision;
    const uint32_t committed_revision = expected_revision + 1u;
    Transaction transaction(database);
    if (!transaction.Begin()) {
        return false;
    }

    bool wrote = false;
    if (expected_revision == 0u) {
        wrote = database->set_query(
                    "inSert into knight_shield_deck("
                    "server_group,charac_no,deck_grow_type,revision,slot_0,slot_1,"
                    "slot_2,slot_3,slot_4,created_at,updated_at) "
                    "seLect %u,c.charac_no,%u,1,%u,%u,%u,%u,%u,now(),now() "
                    "from charac_info c where c.charac_no=%u and c.m_id=%u "
                    "and c.delete_flag=0 and c.job=%u and c.grow_type=%u",
                    static_cast<unsigned int>(response->server_group),
                    static_cast<unsigned int>(response->deck_grow_type),
                    static_cast<unsigned int>(response->item_ids[0]),
                    static_cast<unsigned int>(response->item_ids[1]),
                    static_cast<unsigned int>(response->item_ids[2]),
                    static_cast<unsigned int>(response->item_ids[3]),
                    static_cast<unsigned int>(response->item_ids[4]),
                    static_cast<unsigned int>(response->charac_no),
                    static_cast<unsigned int>(response->account_id),
                    static_cast<unsigned int>(knight_shield::kKnightJob),
                    static_cast<unsigned int>(response->deck_grow_type)) &&
                database->exec(true) &&
                database->getAffectedRowCount() == 1u;
    } else {
        wrote = database->set_query(
                    "upDate knight_shield_deck d join charac_info c "
                    "on c.charac_no=d.charac_no set "
                    "d.deck_grow_type=%u,d.revision=d.revision+1,"
                    "d.slot_0=%u,d.slot_1=%u,d.slot_2=%u,d.slot_3=%u,"
                    "d.slot_4=%u,d.updated_at=now() "
                    "where d.server_group=%u and d.charac_no=%u "
                    "and d.revision=%u and c.m_id=%u "
                    "and c.delete_flag=0 and c.job=%u and c.grow_type=%u",
                    static_cast<unsigned int>(response->deck_grow_type),
                    static_cast<unsigned int>(response->item_ids[0]),
                    static_cast<unsigned int>(response->item_ids[1]),
                    static_cast<unsigned int>(response->item_ids[2]),
                    static_cast<unsigned int>(response->item_ids[3]),
                    static_cast<unsigned int>(response->item_ids[4]),
                    static_cast<unsigned int>(response->server_group),
                    static_cast<unsigned int>(response->charac_no),
                    static_cast<unsigned int>(expected_revision),
                    static_cast<unsigned int>(response->account_id),
                    static_cast<unsigned int>(knight_shield::kKnightJob),
                    static_cast<unsigned int>(response->deck_grow_type)) &&
                database->exec(true) &&
                database->getAffectedRowCount() == 1u;
    }
    if (!wrote) {
        return false;
    }

    response->revision = committed_revision;
    response->row_present = 1u;
    if (!VerifyPersistedDeck(database, *response) ||
        !transaction.Commit()) {
        response->revision = expected_revision;
        response->row_present = 0u;
        return false;
    }
    return true;
}

}  // namespace

DB_KnightShieldDeck::DB_KnightShieldDeck() : DBDispatcher() {}

DB_KnightShieldDeck::~DB_KnightShieldDeck() {}

bool DB_KnightShieldDeck::Queue(int user_idx, const Message& request) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!IsValidRequest(request, user_idx) || !pool || !queues) {
        return false;
    }
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) {
        return false;
    }
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kDbSignal);
    *guard << user_idx;
    Message* const queued = reinterpret_cast<Message*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Message))));
    if (!queued) {
        return false;
    }
    *queued = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool DB_KnightShieldDeck::dispatch(int signal,
                                   int user_idx,
                                   Stream* stream) {
    if (signal != kDbSignal || !stream ||
        !DBDispatcher::dispatch(signal, user_idx, stream) ||
        stream->length() != static_cast<int>(sizeof(Message))) {
        return false;
    }
    const Message* const request =
        reinterpret_cast<const Message*>(stream->get_buffer());
    if (!request || !IsValidRequest(*request, user_idx)) {
        return false;
    }

    Message response = *request;
    response.result = static_cast<uint8_t>(kResultFailed);
    MySQL* const database = GlobalData::s_db_mgr
                                ? GlobalData::s_db_mgr->GetDBHandleExact(
                                      DB_HANDLE_FEATURE_DB2,
                                      static_cast<ENUM_SERVER_GROUP>(
                                          response.server_group))
                                : 0;
    bool success = false;
    if (response.operation == kOperationLoad) {
        success = LoadDeck(database, &response);
    } else {
        success = PersistDeck(database, &response);
    }
    if (success) {
        response.result = static_cast<uint8_t>(kResultOk);
    } else {
        response.row_present = 0u;
    }
    return SendResult(user_idx, response);
}

}  // namespace knight_shield_deck_db
