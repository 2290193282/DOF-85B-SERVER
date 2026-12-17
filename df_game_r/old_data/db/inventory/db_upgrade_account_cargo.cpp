#include "old_data/db/inventory/db_upgrade_account_cargo.h"
#include "old_data/db/inventory/account_cargo_payload.h"
#include "old_data/Login/account_cargo/account_cargo_upgrade_policy.h"
#include "common/config.h"
#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include <stdint.h>
#include <string.h>
#include <vector>

extern int uncompress_zip(char* dest, unsigned int& dest_len,
                          const char* source, unsigned int source_len);

namespace {
bool Exec(MySQL* db,const char* sql) { db->set_query("%s",sql);return db->exec(true)==true; }
void Rollback(MySQL* db) { (void)Exec(db,"ROLLBACK"); }

bool ValidCost(const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state) {
    if(state.cost_item_count>0) {
        return state.cost_item_id>0 && state.cost_item_before>=state.cost_item_count &&
               state.cost_item_slot>=0 &&
               state.cost_item_slot<=oldsrv::config::kMainInventoryLastSlot &&
               state.cost_gold==0 && state.money_before>=0;
    }
    return state.cost_item_count==0 && state.cost_item_id==-1 &&
           state.cost_item_before==0 && state.cost_item_slot==-1 &&
           state.cost_gold>0 && state.money_before>=state.cost_gold;
}

bool IsSafeSqlIdentifier(const char* text) {
    if(!text || !text[0])return false;
    for(const unsigned char* cursor=
            reinterpret_cast<const unsigned char*>(text);*cursor;++cursor) {
        if(!((*cursor>='a'&&*cursor<='z') ||
             (*cursor>='A'&&*cursor<='Z') ||
             (*cursor>='0'&&*cursor<='9') || *cursor=='_'))return false;
    }
    return true;
}

bool ResolveSameEndpointInventorySchema(MySQL* db,char schema[64]) {
    if(!db || !schema)return false;
    memset(schema,0,64u);
    // DB_HANDLE_2 owns account_cargo/charac_info while DB_HANDLE_3 owns the
    // inventory blobs. Resolve the selected DB2 row through the live routing
    // table and accept its DB3 peer only when both routes use the identical
    // physical endpoint and credential. No credential value leaves MySQL.
    db->set_query(
        "seLect d3.db_name from d_taiwan.db_connect d2 join "
        "d_taiwan.db_connect d3 on d3.db_server_group=d2.db_server_group "
        "and d3.db_type=3 where d2.db_type=2 and d2.db_name=DATABASE() "
        "and d2.db_ip=d3.db_ip and d2.db_port=d3.db_port "
        "and d2.db_userid=d3.db_userid and d2.db_passwd=d3.db_passwd limit 2");
    return db->exec(true)==true && db->get_n_rows()==1 && db->fetch()==true &&
           db->get_str(0,schema,64)==true && IsSafeSqlIdentifier(schema);
}

bool PersistedCostMatchesPostImage(
    MySQL* db,const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state) {
    if(!db || !ValidCost(state))return false;
    char inventory_schema[64];
    if(!ResolveSameEndpointInventorySchema(db,inventory_schema))return false;
    db->set_query("seLect i.money,i.inventory,e.jewel from `%s`.inventory i join "
                  "`%s`.charac_inven_expand e on e.charac_no=i.charac_no join "
                  "charac_info c on c.charac_no=i.charac_no and c.m_id=%u "
                  "where i.charac_no=%u limit 2 for update",
                  inventory_schema,inventory_schema,
                  state.account_id,state.charac_no);
    if(db->exec(true)!=true || db->get_n_rows()!=1u || db->fetch()!=true)
        return false;
    unsigned int money=0;
    if(db->get_uint(0,money)!=true)return false;
    if(state.cost_gold>0)
        return money==static_cast<unsigned int>(
            state.money_before-state.cost_gold);

    const bool primary=state.cost_item_slot<
        oldsrv::config::kMainInventoryPrimaryItemCount;
    const int column=primary?1:2;
    const unsigned int item_count=primary
        ? oldsrv::config::kMainInventoryPrimaryItemCount
        : oldsrv::config::kMainInventoryExpandedItemCount;
    const int encoded_length=db->get_binary_length(column);
    if(encoded_length<=0 || encoded_length>20000)return false;
    std::vector<char> encoded(static_cast<size_t>(encoded_length),0);
    if(db->get_binary(column,&encoded[0],encoded_length)!=true)return false;
    std::vector<Inven_Item> items(item_count);
    unsigned int raw_length=item_count*sizeof(Inven_Item);
    if(uncompress_zip(reinterpret_cast<char*>(&items[0]),raw_length,
                      &encoded[0],encoded_length)!=1 ||
       raw_length!=item_count*sizeof(Inven_Item))return false;
    const unsigned int local_slot=primary
        ? static_cast<unsigned int>(state.cost_item_slot)
        : static_cast<unsigned int>(state.cost_item_slot-
              oldsrv::config::kMainInventoryPrimaryItemCount);
    if(local_slot>=items.size())return false;
    const Inven_Item& item=items[local_slot];
    if(state.cost_item_before==state.cost_item_count)
        return item.item_id_==0;
    return item.item_id_==state.cost_item_id &&
           item.get_add_info()==state.cost_item_before-state.cost_item_count;
}

void PutRequest(Stream* stream,uint8_t mode,bool silent,
                const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state) {
    *stream << state.account_id << mode << static_cast<uint8_t>(silent?1:0)
            << state.expected_capacity << state.target_capacity
            << state.cost_item_id << state.cost_item_count
            << state.cost_item_before << state.cost_item_slot
            << state.cost_gold << state.money_before << state.charac_no;
}
}

DB_UpgradeAccountCargo::DB_UpgradeAccountCargo() {}
DB_UpgradeAccountCargo::~DB_UpgradeAccountCargo() {}

bool DB_UpgradeAccountCargo::dispatch(int signal,int user_idx,Stream* stream) {
    Stream* out=GlobalData::stream_pool()->Acquire("DBThread.cpp",35835);
    CStreamGuard guard(out,true); *guard<<signal<<user_idx;
    SIG_UPGRADE_ACCOUNT_CARGO_RESULT* result=
        guard.GetInBuffer<SIG_UPGRADE_ACCOUNT_CARGO_RESULT>();
    if(!result)return false;
    memset(result,0,sizeof(*result));
    uint8_t mode=0,silent=0;
    if(stream->get_binary(&result->account_id,4)!=1 ||
       stream->get_binary(&mode,1)!=1 || stream->get_binary(&silent,1)!=1 ||
       stream->get_binary(&result->expected_capacity,4)!=1 ||
       stream->get_binary(&result->target_capacity,4)!=1 ||
       stream->get_binary(&result->cost_item_id,4)!=1 ||
       stream->get_binary(&result->cost_item_count,4)!=1 ||
       stream->get_binary(&result->cost_item_before,4)!=1 ||
       stream->get_binary(&result->cost_item_slot,4)!=1 ||
       stream->get_binary(&result->cost_gold,4)!=1 ||
       stream->get_binary(&result->money_before,4)!=1 ||
       stream->get_binary(&result->charac_no,4)!=1 || stream->length()!=0 ||
       mode>3u || silent>1u || !result->account_id || !result->charac_no ||
       !ValidCost(*result) ||
       !account_cargo_upgrade::IsAdjacentCapacity(
           result->expected_capacity,result->target_capacity)) return false;
    result->mode=mode;result->silent=silent;
    result->phase=mode==1u?1u:0u;
    MySQL* db=GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(2),static_cast<ENUM_SERVER_GROUP>(0));
    bool ok=false;
    if(mode==0u) {
        if(Exec(db,"START TRANSACTION")) {
            db->set_query("upDate account_cargo set capacity=%d where m_id=%u and capacity=%d",
                          result->target_capacity,result->account_id,
                          result->expected_capacity);
            if(db->exec(true)==true && db->getAffectedRowCount()==1u) {
                db->set_query("inSert into account_cargo_upgrade_receipt"
                    "(m_id,charac_no,expected_capacity,target_capacity,cost_item_id,"
                    "cost_item_count,cost_item_before,cost_item_slot,cost_gold,money_before,phase)"
                    " values(%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,0)",
                    result->account_id,result->charac_no,result->expected_capacity,
                    result->target_capacity,result->cost_item_id,result->cost_item_count,
                    result->cost_item_before,result->cost_item_slot,
                    result->cost_gold,result->money_before);
                ok=db->exec(true)==true && Exec(db,"COMMIT");
            }
            if(!ok)Rollback(db);
        }
    } else if(mode==1u) {
        db->set_query("upDate account_cargo_upgrade_receipt set phase=1 where m_id=%u "
            "and phase=0 and charac_no=%u and expected_capacity=%d and target_capacity=%d "
            "and cost_item_id=%d and cost_item_count=%d and cost_item_before=%d "
            "and cost_item_slot=%d and cost_gold=%d and money_before=%d",
            result->account_id,result->charac_no,result->expected_capacity,
            result->target_capacity,result->cost_item_id,result->cost_item_count,
            result->cost_item_before,result->cost_item_slot,
            result->cost_gold,result->money_before);
        ok=db->exec(true)==true && db->getAffectedRowCount()==1u;
        if(!ok) {
            db->set_query("seLect COUNT(*) from account_cargo_upgrade_receipt where m_id=%u "
                "and phase=1 and charac_no=%u and expected_capacity=%d and target_capacity=%d "
                "and cost_item_id=%d and cost_item_count=%d and cost_item_before=%d "
                "and cost_item_slot=%d and cost_gold=%d and money_before=%d",
                result->account_id,result->charac_no,result->expected_capacity,
                result->target_capacity,result->cost_item_id,result->cost_item_count,
                result->cost_item_before,result->cost_item_slot,
                result->cost_gold,result->money_before);
            unsigned int count=0;
            ok=db->exec(true)==true && db->get_n_rows() && db->fetch()==true &&
               db->get_uint(0,count)==true && count==1u;
        }
    } else if(mode==2u) {
        if(Exec(db,"START TRANSACTION")) {
            bool capacity_ok=PersistedCostMatchesPostImage(db,*result);
            if(capacity_ok) {
                db->set_query("upDate account_cargo set capacity=%d where m_id=%u and capacity=%d",
                              result->target_capacity,result->account_id,
                              result->expected_capacity);
                capacity_ok=db->exec(true)==true;
            }
            if(capacity_ok && db->getAffectedRowCount()==0u) {
                db->set_query("seLect capacity from account_cargo where m_id=%u",
                              result->account_id);
                unsigned int capacity=0;
                capacity_ok=db->exec(true)==true && db->get_n_rows() &&
                    db->fetch()==true && db->get_uint(0,capacity)==true &&
                    capacity==static_cast<unsigned int>(result->target_capacity);
            }
            db->set_query("deLete from account_cargo_upgrade_receipt where m_id=%u and phase=1 "
                "and charac_no=%u and expected_capacity=%d and target_capacity=%d "
                "and cost_item_id=%d and cost_item_count=%d and cost_item_before=%d "
                "and cost_item_slot=%d and cost_gold=%d and money_before=%d",
                result->account_id,result->charac_no,result->expected_capacity,
                result->target_capacity,result->cost_item_id,result->cost_item_count,
                result->cost_item_before,result->cost_item_slot,
                result->cost_gold,result->money_before);
            ok=capacity_ok && db->exec(true)==true &&
               db->getAffectedRowCount()==1u && Exec(db,"COMMIT");
            if(!ok)Rollback(db);
        }
    } else {
        if(Exec(db,"START TRANSACTION")) {
            db->set_query("upDate account_cargo set capacity=%d where m_id=%u and capacity=%d",
                          result->expected_capacity,result->account_id,
                          result->target_capacity);
            bool capacity_ok=db->exec(true)==true &&
                             db->getAffectedRowCount()==1u;
            if(!capacity_ok) {
                db->set_query("seLect capacity from account_cargo where m_id=%u",
                              result->account_id);
                unsigned int capacity=0;
                capacity_ok=db->exec(true)==true && db->get_n_rows() &&
                    db->fetch()==true && db->get_uint(0,capacity)==true &&
                    capacity==static_cast<unsigned int>(result->expected_capacity);
            }
            db->set_query("deLete from account_cargo_upgrade_receipt where m_id=%u "
                "and charac_no=%u and expected_capacity=%d and target_capacity=%d "
                "and cost_item_id=%d and cost_item_count=%d and cost_item_before=%d "
                "and cost_item_slot=%d and cost_gold=%d and money_before=%d and phase=0",
                result->account_id,result->charac_no,result->expected_capacity,
                result->target_capacity,result->cost_item_id,result->cost_item_count,
                result->cost_item_before,result->cost_item_slot,
                result->cost_gold,result->money_before);
            bool receipt_ok=capacity_ok && db->exec(true)==true;
            if(receipt_ok) {
                db->set_query("seLect COUNT(*) from account_cargo_upgrade_receipt where m_id=%u",
                              result->account_id);
                unsigned int count=0;
                receipt_ok=db->exec(true)==true && db->get_n_rows() &&
                    db->fetch()==true && db->get_uint(0,count)==true && count==0u;
            }
            ok=receipt_ok && Exec(db,"COMMIT");
            if(!ok)Rollback(db);
        }
    }
    result->result=ok?0:static_cast<uint8_t>(mode==0u?21:22);
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DISPATCH_Q,guard);
    return true;
}

bool DB_UpgradeAccountCargo::makeRequest(
    int user_idx,unsigned int account_id,int expected_capacity,
    int target_capacity,int cost_item_id,int cost_item_count,
    int cost_item_before,int cost_item_slot,int cost_gold,
    int money_before,unsigned int charac_no,bool silent) {
    SIG_UPGRADE_ACCOUNT_CARGO_RESULT state={};
    state.account_id=account_id;state.charac_no=charac_no;
    state.expected_capacity=expected_capacity;state.target_capacity=target_capacity;
    state.cost_item_id=cost_item_id;state.cost_item_count=cost_item_count;
    state.cost_item_before=cost_item_before;state.cost_item_slot=cost_item_slot;
    state.cost_gold=cost_gold;state.money_before=money_before;
    Stream* stream=GlobalData::stream_pool()->Acquire("DBThread.cpp",35869);
    if(!stream)return false;
    CStreamGuard guard(stream,true);*guard<<495<<user_idx;
    PutRequest(stream,0,silent,state);
    return GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q,guard)==1;
}

void DB_UpgradeAccountCargo::makeTransitionRequest(
    int user_idx,const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state,
    unsigned char mode,bool silent) {
    Stream* stream=GlobalData::stream_pool()->Acquire("DBThread.cpp",35870);
    CStreamGuard guard(stream,true);*guard<<495<<user_idx;
    PutRequest(stream,static_cast<uint8_t>(mode),silent,state);
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q,guard);
}
