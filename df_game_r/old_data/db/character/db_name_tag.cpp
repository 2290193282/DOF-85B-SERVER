#include "old_data/db/character/db_name_tag.h"
#include "old_game/appearance/fashion/name_tag_policy.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/log/format/trace.h"
#include <cstring>

namespace name_tag_db {
namespace {
const char kStateTable[] = "charac_name_tag_cn";
const char kReceiptTable[] = "charac_name_tag_purchase_cn";

bool HasTransactionalSchema(MySQL* db) {
    unsigned int count=0;
    return db->set_query("SELECT COUNT(*) FROM information_schema.tables "
               "WHERE table_schema=DATABASE() AND table_name IN ('%s','%s') "
               "AND engine='InnoDB'",kStateTable,kReceiptTable) && db->exec(true) &&
           db->get_n_rows()==1 && db->fetch() && db->get_uint(0,count) && count==2u;
}

bool ReadState(MySQL* db, Message& message, bool lock) {
    if (!db->set_query("SELECT m_id,item_id,expire_time FROM %s WHERE charac_no=%u%s",
            kStateTable, message.charac_no, lock ? " FOR UPDATE" : "") ||
        !db->exec(true)) return false;
    const int rows = db->get_n_rows();
    if (!rows && !lock) { message.item_id = 0; message.expires_at = 0; return true; }
    unsigned int account = 0, item = 0, expiry = 0;
    if (rows != 1 || !db->fetch() || !db->get_uint(0, account) ||
        !db->get_uint(1, item) || !db->get_uint(2, expiry) ||
        account != message.account_id || expiry > INT_MAX) return false;
    message.item_id = item; message.expires_at = expiry;
    return true;
}

bool Purchase(MySQL* db, Message& message) {
    const uint32_t requested_item = message.item_id;
    const size_t order_len = strnlen(message.order_id, sizeof(message.order_id));
    if (!requested_item || !message.days || message.days > 3650u ||
        !order_len || order_len >= sizeof(message.order_id)) return false;
    char order_hex[49] = {};
    const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < order_len; ++i) {
        const unsigned char c = static_cast<unsigned char>(message.order_id[i]);
        order_hex[i*2] = digits[c >> 4]; order_hex[i*2+1] = digits[c & 15];
    }
    if (!db->set_query("START TRANSACTION") || !db->exec(true)) return false;
    bool committed = false;
    do {
        if (!db->set_query("INSERT INTO %s(charac_no,m_id,item_id,expire_time) "
                "VALUES(%u,%u,0,0) ON DUPLICATE KEY UPDATE charac_no=VALUES(charac_no)",
                kStateTable,message.charac_no,message.account_id) || !db->exec(true) ||
            !ReadState(db,message,true)) break;
        if (!db->set_query("SELECT m_id,charac_no,item_id,period_days FROM %s "
                "WHERE order_id=UNHEX('%s') FOR UPDATE",kReceiptTable,order_hex) ||
            !db->exec(true)) break;
        const int receipts = db->get_n_rows();
        if (receipts == 1) {
            unsigned int account=0,character=0,item=0,days=0;
            if (!db->fetch() || !db->get_uint(0,account) ||
                !db->get_uint(1,character) || !db->get_uint(2,item) ||
                !db->get_uint(3,days) || account!=message.account_id ||
                character!=message.charac_no || item!=requested_item ||
                days!=message.days) break;
            message.result=kReplay;
        } else if (receipts == 0) {
            if (!db->set_query("SELECT UNIX_TIMESTAMP()") || !db->exec(true) ||
                db->get_n_rows()!=1 || !db->fetch()) break;
            unsigned int now=0;
            if (!db->get_uint(0,now)) break;
            name_tag_policy::State old, next;
            old.item_id=message.item_id; old.expires_at=message.expires_at;
            if (!name_tag_policy::Project(old,requested_item,message.days,now,next)) break;
            if (!db->set_query("UPDATE %s SET item_id=%u,expire_time=%u WHERE charac_no=%u AND m_id=%u",
                    kStateTable,next.item_id,next.expires_at,message.charac_no,message.account_id) ||
                !db->exec(true) ||
                !db->set_query("INSERT INTO %s(order_id,m_id,charac_no,item_id,period_days,expire_time) "
                    "VALUES(UNHEX('%s'),%u,%u,%u,%u,%u)",kReceiptTable,order_hex,
                    message.account_id,message.charac_no,requested_item,message.days,next.expires_at) ||
                !db->exec(true)) break;
            message.item_id=next.item_id; message.expires_at=next.expires_at;
            message.result=kOk;
        } else break;
        committed=db->set_query("COMMIT") && db->exec(true);
    } while (false);
    if (!committed) { db->set_query("ROLLBACK"); db->exec(true); message.result=kFailed; }
    return committed;
}
}  // namespace

DB_NameTag::DB_NameTag() : DBDispatcher() {}
DB_NameTag::~DB_NameTag() {}

bool DB_NameTag::Queue(int user_idx, const Message& request) {
    StreamPool* pool=GlobalData::stream_pool();
    MsgQueueMgr* queues=GlobalData::msgq_mgr();
    if (!pool || !queues || user_idx==-1 || !request.account_id ||
        !request.charac_no || !request.token) return false;
    Stream* stream=pool->Acquire(__FILE__,__LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream,true);
    *guard << static_cast<int>(kDbSignal); *guard << user_idx;
    Message* out=static_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));
    if (!out) return false;
    *out=request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q,guard)==1;
}

bool DB_NameTag::dispatch(int signal,int user_idx,Stream* stream) {
    if (signal!=kDbSignal || !stream ||
        stream->length()!=static_cast<int>(sizeof(Message)) ||
        !DBMgr::IsFeatureDBThreadContext()) return false;
    Message response=*reinterpret_cast<const Message*>(stream->get_buffer());
    response.result=kFailed;
    if (!response.account_id || !response.charac_no || !response.token ||
        (response.operation!=kLoad && response.operation!=kPurchase)) return false;
    StreamPool* pool=GlobalData::stream_pool();
    MsgQueueMgr* queues=GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* reply=pool->Acquire(__FILE__,__LINE__);
    if (!reply) return false;
    CStreamGuard guard(reply,true);
    *guard << static_cast<int>(kDbSignal); *guard << user_idx;
    Message* out=static_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));
    if (!out) return false;
    MySQL* db=GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_3,static_cast<ENUM_SERVER_GROUP>(response.server_group)) : 0;
    const bool schema_ready=db && HasTransactionalSchema(db);
    if (schema_ready) {
        if (response.operation==kLoad) {
            if (ReadState(db,response,false)) response.result=kOk;
        } else Purchase(db,response);
    }
    if (response.result==kFailed) {
        cMyTrace trace("NameTag::DB",0,0);
        trace("operation failed op=%u charac=%u group=%d db=%d schema=%d",
              response.operation,response.charac_no,response.server_group,
              db?1:0,schema_ready?1:0);
    }
    *out=response;
    return queues->put(MsgQueueMgr::DISPATCH_Q,guard)==1;
}
}  // namespace name_tag_db
