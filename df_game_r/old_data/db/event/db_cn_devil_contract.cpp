#include "old_data/db/event/db_cn_devil_contract.h"
#include "old_data/db/core/mysql.h"
#include "old_data/PVF/localization/cn_devil_contract_catalog.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#ifndef CN_DEVIL_CONTRACT_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "infra/log/format/trace.h"
#endif
#include <algorithm>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace cn_devil_contract_db {
namespace {
namespace catalog = cn_devil_contract_catalog;
const uint64_t kDaySeconds = 86400u;
const uint32_t kMaxTime = 0x7fffffffu;
#ifndef CN_DEVIL_CONTRACT_TEST_BILLING_SCHEMA
const char* const kBillingTable = "taiwan_billing.log_purchase_history";
#else
const char* const kBillingTable = CN_DEVIL_CONTRACT_TEST_BILLING_SCHEMA ".log_purchase_history";
#endif

template<class T> std::string Num(T n) {
    std::ostringstream out; out.imbue(std::locale::classic()); out << n; return out.str();
}
bool Sql(MySQL* db, const std::string& sql) {
    return db && sql.size() < 24000u && db->set_query("%s", sql.c_str()) &&
           db->exec_redacted();
}
bool U32(MySQL* db, int col, uint32_t* out) {
    unsigned int n = 0u;
    if (!db->get_uint(col,n)) return false;
    *out = n; return true;
}
bool U64(MySQL* db, int col, uint64_t* out) {
    unsigned long long n = 0u;
    if (!db->get_ulonglong(col,n)) return false;
    *out = n; return true;
}
bool ConnectionId(MySQL* db, uint32_t* id) {
    uint32_t autocommit = 0u;
    return Sql(db,"SELECT CONNECTION_ID(),@@autocommit") &&
           db->get_n_rows()==1 && db->fetch() && U32(db,0,id) && *id &&
           U32(db,1,&autocommit) && autocommit==1u;
}
struct Connection {
    explicit Connection(MySQL* value) : db(value), id(0u) {}
    bool pin() { return ConnectionId(db,&id); }
    bool same() { uint32_t now=0; return id && ConnectionId(db,&now) && id==now; }
    std::string guard() const { return "CONNECTION_ID()="+Num(id); }
    MySQL* db;
    uint32_t id;
};
class Transaction {
public:
    explicit Transaction(Connection& c) : c_(c), active_(false) {}
    bool begin() {
        if (!c_.same()) return false;
        active_=true; // A failed START acknowledgement also needs cleanup.
        return Sql(c_.db,"START TRANSACTION") && c_.same();
    }
    bool commit() {
        if (!active_ || !c_.same() || !Sql(c_.db,"COMMIT")) return false;
        active_=false;
        // Lost COMMIT acknowledgement is not permission to replay blindly.
        return c_.same();
    }
    ~Transaction() {
        if (active_ && !Sql(c_.db,"ROLLBACK"))
            (void)c_.db->reset_connection_redacted();
    }
private:
    Connection& c_;
    bool active_;
};
std::string OwnerWhere(const Message& m) {
    return "m_id="+Num(m.account_id)+" AND server_group="+Num(m.server_group);
}
bool Order(const char (&order)[21]) {
    size_t n=0u;
    for (; n<21u && order[n]; ++n) if(order[n]<'0'||order[n]>'9') return false;
    if (!n || n==21u) return false;
    for (++n; n<21u; ++n) if(order[n]) return false;
    return true;
}
bool Zero(const void* p,size_t n) {
    const unsigned char* b=static_cast<const unsigned char*>(p);
    for(size_t i=0;i<n;++i) if(b[i]) return false;
    return true;
}
bool ValidRequest(const Message& m,int user_idx) {
    const bool purchase_op=m.operation==kOperationPreparePurchase ||
        m.operation==kOperationFinalizePurchase;
    if(user_idx<0 || m.user_idx!=user_idx || !m.account_id || !m.charac_no ||
       m.server_group<0 || m.server_group>=18 || !m.generation || !m.request_token ||
       m.operation<kOperationOpen || m.operation>kOperationRefundUse ||
       m.result!=kResultRequest ||
       (m.service_type>=kServiceCount &&
        !(purchase_op && m.service_type==kPackServiceType)) ||
       m.server_now || !Zero(m.service_start,sizeof(m.service_start)) ||
       !Zero(m.service_end,sizeof(m.service_end)) ||
       !Zero(m.used_count,sizeof(m.used_count)) ||
       !Zero(m.reserved,sizeof(m.reserved))) return false;
    if(m.operation==kOperationOpen) {
        if(m.session_id || m.action_id) return false;
    } else if(!m.session_id) return false;
    if(m.operation==kOperationPreparePurchase ||
       m.operation==kOperationFinalizePurchase) {
        return !m.action_id && m.billing_txn && m.goods_no && m.item_id &&
               m.duration_days && m.price && Order(m.order_id);
    }
    if(m.billing_txn || m.goods_no || m.item_id || m.duration_days || m.price ||
       !Zero(m.order_id,sizeof(m.order_id))) return false;
    if(m.operation==kOperationConsume || m.operation==kOperationRefundUse) {
        if(!m.action_id || m.service_type==7u || m.service_type==8u) return false;
        if((m.service_type==0u || m.service_type==3u || m.service_type==4u) &&
           !m.action_context) return false;
        return true;
    }
    return !m.action_id;
}
bool Schema(MySQL* db,uint32_t* reset_hour) {
    if(!Sql(db,"SELECT COUNT(*) FROM information_schema.tables WHERE "
            "table_schema=DATABASE() AND table_name IN "
            "('cn12_devil_config','cn12_devil_owner','cn12_devil_state',"
            "'cn12_devil_lease','cn12_devil_receipt','cn12_devil_counter',"
            "'cn12_devil_use_receipt') AND engine='InnoDB' AND table_type='BASE TABLE'") ||
       db->get_n_rows()!=1 || !db->fetch()) return false;
    uint32_t count=0u,version=0u,scope=0u;
    if(!U32(db,0,&count)||count!=7u ||
       !Sql(db,"SELECT schema_version,day_reset_hour,counter_scope FROM "
            "cn12_devil_config WHERE config_id=1") || db->get_n_rows()!=1 ||
       !db->fetch() || !U32(db,0,&version)||version!=1u ||
       !U32(db,1,reset_hour)||*reset_hour>23u || !U32(db,2,&scope)||scope!=1u)
        return false;
    // An unknown/nonunique receipt key would invalidate replay guarantees.
    if(!Sql(db,"SELECT table_name,index_name,non_unique,GROUP_CONCAT(column_name "
            "ORDER BY seq_in_index SEPARATOR ',') FROM information_schema.statistics "
            "WHERE table_schema=DATABASE() AND table_name IN "
            "('cn12_devil_config','cn12_devil_owner','cn12_devil_state',"
            "'cn12_devil_lease','cn12_devil_receipt','cn12_devil_counter',"
            "'cn12_devil_use_receipt') GROUP BY table_name,index_name,non_unique "
            "ORDER BY table_name,index_name")) return false;
    bool primary[7]={},order_unique=false;
    for(int row=0;row<db->get_n_rows();++row) {
        char table[64]={},name[64]={},columns[256]={};uint32_t nonunique=1u;
        if(!db->fetch() || !db->get_str(0,table,sizeof(table)) ||
           !db->get_str(1,name,sizeof(name)) || !U32(db,2,&nonunique) ||
           !db->get_str(3,columns,sizeof(columns))) return false;
        const char* tables[]={"cn12_devil_config","cn12_devil_owner","cn12_devil_state",
            "cn12_devil_lease","cn12_devil_receipt","cn12_devil_counter","cn12_devil_use_receipt"};
        const char* keys[]={"config_id","m_id,server_group","m_id,server_group,service_type",
            "session_id","billing_txn","m_id,server_group,charac_no,service_type,day_key",
            "session_id,action_id"};
        for(int i=0;i<7;++i) if(!std::strcmp(table,tables[i]) &&
            !std::strcmp(name,"PRIMARY") && !nonunique && !std::strcmp(columns,keys[i]))
            primary[i]=true;
        if(!std::strcmp(table,"cn12_devil_receipt") && !nonunique &&
           !std::strcmp(columns,"order_id")) order_unique=true;
    }
    for(int i=0;i<7;++i)if(!primary[i])return false;
    return order_unique;
}
bool LockOwner(Connection& c,const Message& m,uint32_t hour,
               uint32_t* now,uint32_t* day) {
    if(!Sql(c.db,"SELECT m_id,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+
        Num(m.charac_no)+" AND "+c.guard()) || c.db->get_n_rows()!=1 ||
       !c.db->fetch()) return false;
    uint32_t owner=0u,deleted=1u;
    if(!U32(c.db,0,&owner)||owner!=m.account_id||!U32(c.db,1,&deleted)||deleted)
        return false;
    if(!Sql(c.db,"INSERT INTO cn12_devil_owner(m_id,server_group) SELECT "+
        Num(m.account_id)+","+Num(m.server_group)+" FROM DUAL WHERE "+c.guard()+
        " ON DUPLICATE KEY UPDATE m_id=m_id") ||
       !Sql(c.db,"SELECT m_id,UNIX_TIMESTAMP(),CAST(DATE_FORMAT("
        "DATE_SUB(NOW(),INTERVAL "+Num(hour)+" HOUR),'%Y%m%d') AS UNSIGNED) "
        "FROM cn12_devil_owner WHERE "+OwnerWhere(m)+" AND "+c.guard()+" FOR UPDATE") ||
       c.db->get_n_rows()!=1 || !c.db->fetch() || !U32(c.db,1,now) ||
       !U32(c.db,2,day) || !*now || *now>kMaxTime || !*day) return false;
    for(uint32_t service=0u;service<kServiceCount;++service) {
        if(!Sql(c.db,"INSERT INTO cn12_devil_state(m_id,server_group,service_type)"
            " SELECT "+Num(m.account_id)+","+Num(m.server_group)+","+Num(service)+
            " FROM DUAL WHERE "+c.guard()+" ON DUPLICATE KEY UPDATE m_id=m_id"))return false;
    }
    return true;
}
struct State {
    State() : start(0u),end(0u),revision(0u) {}
    uint32_t start,end;
    uint64_t revision;
};
bool ReadStates(Connection& c,const Message& m,State (&states)[9]) {
    if(!Sql(c.db,"SELECT service_type,service_start,service_end,revision FROM "
        "cn12_devil_state WHERE "+OwnerWhere(m)+" AND "+c.guard()+
        " ORDER BY service_type FOR UPDATE") || c.db->get_n_rows()!=9) return false;
    for(uint32_t i=0u;i<9u;++i) {
        uint32_t service=99u;
        if(!c.db->fetch()||!U32(c.db,0,&service)||service!=i ||
           !U32(c.db,1,&states[i].start)||!U32(c.db,2,&states[i].end) ||
           !U64(c.db,3,&states[i].revision) ||
           ((states[i].start==0u)!=(states[i].end==0u)) ||
           (states[i].start && states[i].start>=states[i].end) ||
           states[i].end>kMaxTime) return false;
    }
    return true;
}
bool Lease(Connection& c,const Message& m,uint32_t now,uint64_t* lease,
           uint64_t* last_action) {
    if(m.operation==kOperationOpen) {
        if(!Sql(c.db,"UPDATE cn12_devil_lease SET active=0 WHERE "+OwnerWhere(m)+
            " AND charac_no="+Num(m.charac_no)+" AND active=1 AND "+c.guard()) ||
           !Sql(c.db,"INSERT INTO cn12_devil_lease(m_id,server_group,charac_no,"
            "generation,created_at) SELECT "+Num(m.account_id)+","+Num(m.server_group)+
            ","+Num(m.charac_no)+","+Num(m.generation)+","+Num(now)+" FROM DUAL WHERE "+c.guard()) ||
           c.db->getAffectedRowCount()!=1u ||
           !Sql(c.db,"SELECT LAST_INSERT_ID() FROM DUAL WHERE "+c.guard()) ||
           c.db->get_n_rows()!=1 || !c.db->fetch() || !U64(c.db,0,lease)||!*lease)
            return false;
        *last_action=0u;return true;
    }
    if(!Sql(c.db,"SELECT m_id,server_group,charac_no,generation,active,last_action_id "
        "FROM cn12_devil_lease WHERE session_id="+Num(m.session_id)+" AND "+
        c.guard()+" FOR UPDATE") || c.db->get_n_rows()!=1||!c.db->fetch())return false;
    uint32_t account=0u,group=99u,character=0u,generation=0u,active=0u;
    if(!U32(c.db,0,&account)||account!=m.account_id||!U32(c.db,1,&group)||
       group!=static_cast<uint32_t>(m.server_group)||!U32(c.db,2,&character)||
       character!=m.charac_no||!U32(c.db,3,&generation)||generation!=m.generation||
       !U32(c.db,4,&active)||(!active&&m.operation!=kOperationRefundUse)||
       !U64(c.db,5,last_action))return false;
    *lease=m.session_id;return true;
}
struct Receipt {
    Receipt() : txn(0),account(0),group(0),character(0),service(0),goods(0),
        item(0),days(0),price(0),purchased(0),phase(0),start(0),end(0) {
        std::memset(order,0,sizeof(order));
    }
    uint64_t txn;
    uint32_t account,group,character,service,goods,item,days,price,purchased,phase,start,end;
    char order[21];
};
bool FetchReceipt(MySQL* db,Receipt* r) {
    return db->fetch() && U64(db,0,&r->txn) && U32(db,1,&r->account) &&
        U32(db,2,&r->group)&&U32(db,3,&r->character)&&U32(db,4,&r->service)&&
        U32(db,5,&r->goods)&&U32(db,6,&r->item)&&U32(db,7,&r->days)&&
        U32(db,8,&r->price)&&U32(db,9,&r->purchased)&&U32(db,10,&r->phase)&&
        U32(db,11,&r->start)&&U32(db,12,&r->end)&&db->get_str(13,r->order,sizeof(r->order))&&
        r->txn&&r->account&&r->group<18u&&r->character&&
        ((r->service<9u&&(r->days==7u||r->days==30u))||
         (r->service==static_cast<uint32_t>(kPackServiceType)&&
          r->days==static_cast<uint32_t>(kPackDurationDays)))&&
        r->goods&&r->item&&r->price&&
        r->purchased&&r->purchased<=kMaxTime&&r->phase>=1u&&r->phase<=3u&&Order(r->order);
}
const char* const kReceiptColumns="billing_txn,m_id,server_group,purchase_charac_no,"
    "service_type,goods_no,item_id,duration_days,price,purchased_at,phase,"
    "granted_start,granted_end,order_id";
bool ReadReceipt(Connection& c,const Message& m,Receipt* r,bool* found) {
    if(!Sql(c.db,std::string("SELECT ")+kReceiptColumns+" FROM cn12_devil_receipt "
        "WHERE (billing_txn="+Num(m.billing_txn)+" OR order_id='"+std::string(m.order_id)+
        "') AND "+c.guard()+" FOR UPDATE"))return false;
    *found=c.db->get_n_rows()!=0;
    return !*found || (c.db->get_n_rows()==1&&FetchReceipt(c.db,r));
}
bool Matches(const Receipt& r,const Message& m,bool original_character) {
    return r.txn==m.billing_txn && !std::strcmp(r.order,m.order_id) &&
        r.account==m.account_id && r.group==static_cast<uint32_t>(m.server_group) &&
        (!original_character || r.character==m.charac_no) && r.service==m.service_type &&
        r.goods==m.goods_no&&r.item==m.item_id&&r.days==m.duration_days&&r.price==m.price;
}
bool Billing(Connection& c,const Receipt& r,uint32_t* state,uint32_t* purchased) {
    if(!Sql(c.db,"SELECT tran_state,account_id,item_id,cera,UNIX_TIMESTAMP(occ_date) FROM "+
        std::string(kBillingTable)+" WHERE tran_id="+Num(r.txn)+" AND "+c.guard()) ||
       c.db->get_n_rows()!=1||!c.db->fetch())return false;
    char account[32]={},goods[32]={};uint32_t price=0;
    if(!U32(c.db,0,state)||*state<1u||*state>4u||
       !c.db->get_str(1,account,sizeof(account))||
       !c.db->get_str(2,goods,sizeof(goods))||std::string(goods)!=Num(r.goods)||
       !U32(c.db,3,&price)||price!=r.price||!U32(c.db,4,purchased)||
       !*purchased||*purchased>kMaxTime)return false;
    if(std::string(account)==Num(r.account))return true;
    // The billing account column stores the login user_id, which is not the
    // game m_id (e.g. user 18000003 owns m_id 18000009). Resolve it through
    // member_info before deciding the receipt owner matches.
    uint32_t mapped=0u;
    return Sql(c.db,"SELECT m_id FROM d_taiwan.member_info WHERE user_id='"+
        std::string(account)+"' AND "+c.guard()) &&
        c.db->get_n_rows()==1&&c.db->fetch()&&U32(c.db,0,&mapped)&&
        mapped==r.account;
}
void ReceiptMetadata(const Receipt& r,Message* out) {
    out->billing_txn=r.txn;out->goods_no=r.goods;out->item_id=r.item;
    out->duration_days=r.days;out->price=r.price;out->service_type=static_cast<uint8_t>(r.service);
    std::memcpy(out->order_id,r.order,sizeof(out->order_id));
}
bool Finalize(Connection& c,const Message& owner,Receipt* r,State (&states)[9],
              uint32_t now,uint8_t* result) {
    if(r->phase==2u) {*result=kResultSuccess;return true;}
    if(r->phase==3u) {*result=kResultCancelled;return true;}
    uint32_t bill=0u,purchased=0u;
    if(!Billing(c,*r,&bill,&purchased) || purchased!=r->purchased)return false;
    if(bill==1u) {*result=kResultPaymentPending;return true;}
    if(bill==3u||bill==4u) {
        if(!Sql(c.db,"UPDATE cn12_devil_receipt SET phase=3,finalized_at="+Num(now)+
            " WHERE billing_txn="+Num(r->txn)+" AND phase=1 AND "+c.guard()) ||
           c.db->getAffectedRowCount()!=1u)return false;
        r->phase=3u;*result=kResultCancelled;return true;
    }
    if(r->service==static_cast<uint32_t>(kPackServiceType)) {
        uint32_t min_start=0u,max_end=0u;
        for(uint32_t service=0u;service<8u;++service) {
            State& pack_state=states[service];
            const uint64_t pack_base=std::max(
                static_cast<uint64_t>(pack_state.end),
                static_cast<uint64_t>(purchased));
            const uint64_t pack_end=pack_base+
                static_cast<uint64_t>(r->days)*kDaySeconds;
            if(pack_end>kMaxTime||
               pack_state.revision==std::numeric_limits<uint64_t>::max())
                return false;
            const uint32_t pack_start=
                pack_state.end>purchased?pack_state.start:purchased;
            if(!pack_start||pack_start>=pack_end)return false;
            if(!Sql(c.db,"UPDATE cn12_devil_state SET service_start="+
                Num(pack_start)+",service_end="+Num(pack_end)+
                ",revision=revision+1 WHERE "+OwnerWhere(owner)+
                " AND service_type="+Num(service)+
                " AND revision="+Num(pack_state.revision)+
                " AND "+c.guard()) || c.db->getAffectedRowCount()!=1u)
                return false;
            pack_state.start=pack_start;
            pack_state.end=static_cast<uint32_t>(pack_end);
            ++pack_state.revision;
            if(!min_start||pack_start<min_start)min_start=pack_start;
            if(pack_end>max_end)max_end=static_cast<uint32_t>(pack_end);
        }
        if(!Sql(c.db,"UPDATE cn12_devil_receipt SET phase=2,granted_start="+
            Num(min_start)+",granted_end="+Num(max_end)+",finalized_at="+
            Num(now)+" WHERE billing_txn="+Num(r->txn)+" AND phase=1 AND "+
            c.guard()) || c.db->getAffectedRowCount()!=1u)return false;
        r->phase=2u;r->start=min_start;r->end=max_end;
        *result=kResultSuccess;return true;
    }
    State& state=states[r->service];
    const uint64_t base=std::max(static_cast<uint64_t>(state.end),
                                  static_cast<uint64_t>(purchased));
    const uint64_t end=base+static_cast<uint64_t>(r->days)*kDaySeconds;
    if(end>kMaxTime||state.revision==std::numeric_limits<uint64_t>::max())return false;
    const uint32_t start=state.end>purchased?state.start:purchased;
    if(!start||start>=end)return false;
    if(!Sql(c.db,"UPDATE cn12_devil_state SET service_start="+Num(start)+
        ",service_end="+Num(end)+",revision=revision+1 WHERE "+OwnerWhere(owner)+
        " AND service_type="+Num(r->service)+" AND revision="+Num(state.revision)+
        " AND "+c.guard()) || c.db->getAffectedRowCount()!=1u ||
       !Sql(c.db,"UPDATE cn12_devil_receipt SET phase=2,granted_start="+Num(start)+
        ",granted_end="+Num(end)+",finalized_at="+Num(now)+" WHERE billing_txn="+Num(r->txn)+
        " AND phase=1 AND "+c.guard()) || c.db->getAffectedRowCount()!=1u)return false;
    state.start=start;state.end=static_cast<uint32_t>(end);++state.revision;
    r->phase=2u;r->start=start;r->end=state.end;*result=kResultSuccess;return true;
}
bool Recover(Connection& c,const Message& m,State (&states)[9],uint32_t now,Message* out) {
    if(!Sql(c.db,std::string("SELECT ")+kReceiptColumns+" FROM cn12_devil_receipt WHERE "+
        OwnerWhere(m)+" AND phase=1 AND "+c.guard()+" ORDER BY billing_txn LIMIT 512 FOR UPDATE"))
        return false;
    std::vector<Receipt> pending;
    const int rows=c.db->get_n_rows();
    if(rows>=512)return false;
    for(int i=0;i<rows;++i) {Receipt r;if(!FetchReceipt(c.db,&r))return false;pending.push_back(r);}
    bool need_confirm=false;
    for(size_t i=0;i<pending.size();++i) {
        uint8_t result=kResultDatabaseFailure;
        if(!Finalize(c,m,&pending[i],states,now,&result))return false;
        if(result==kResultPaymentPending && !need_confirm) {
            ReceiptMetadata(pending[i],out);
            out->result=kResultNeedConfirm;need_confirm=true;
        }
    }
    return true;
}
bool Prepare(Connection& c,const Message& m,State (&states)[9],uint32_t now,Message* out) {
    uint32_t service=99u,days=0u;
    const bool is_pack=m.service_type==kPackServiceType;
    if(is_pack) {
        if(!catalog::ResolveServicePackPurchase(m.goods_no,m.item_id,9,1u,&days) ||
           days!=m.duration_days||!G_CDataManager()) {
            out->result=kResultRejected;return true;
        }
    } else if(!catalog::ResolveServicePurchase(m.goods_no,m.item_id,9,1u,&service,&days) ||
       service!=m.service_type||days!=m.duration_days||!G_CDataManager()) {
        out->result=kResultRejected;return true;
    }
    const CCeraShopGoods* goods=G_CDataManager()->FindGoods(static_cast<int>(m.goods_no));
    if(!goods||goods->GetCeraPrice()<0||static_cast<uint32_t>(goods->GetCeraPrice())!=m.price) {
        out->result=kResultRejected;return true;
    }
    Receipt receipt;bool found=false;
    if(!ReadReceipt(c,m,&receipt,&found))return false;
    if(found) {
        if(!Matches(receipt,m,true)){out->result=kResultRejected;return true;}
        if(receipt.phase==2u){out->result=kResultSuccess;return true;}
        if(receipt.phase==3u){out->result=kResultCancelled;return true;}
    } else {
        receipt.txn=m.billing_txn;receipt.account=m.account_id;
        receipt.group=static_cast<uint32_t>(m.server_group);receipt.character=m.charac_no;
        receipt.service=m.service_type;receipt.goods=m.goods_no;receipt.item=m.item_id;
        receipt.days=m.duration_days;receipt.price=m.price;receipt.phase=1u;
        std::memcpy(receipt.order,m.order_id,sizeof(receipt.order));
    }
    uint32_t bill=0u,purchased=0u;
    if(!Billing(c,receipt,&bill,&purchased))return false;
    if(bill==3u||bill==4u){out->result=kResultCancelled;return true;}
    if(found && receipt.purchased!=purchased)return false;
    if(!found) {
        if(is_pack) {
            for(uint32_t pack_service=0u;pack_service<8u;++pack_service) {
                catalog::ServiceRules pack_rules;
                if(!catalog::GetServiceRules(pack_service,&pack_rules))return false;
                uint64_t pack_pending=0u;
                if(!Sql(c.db,"SELECT COALESCE(SUM(duration_days),0) FROM cn12_devil_receipt WHERE "+
                    OwnerWhere(m)+" AND (service_type="+Num(pack_service)+
                    " OR service_type="+Num(static_cast<unsigned>(kPackServiceType))+
                    ") AND phase=1 AND "+c.guard()) ||
                   c.db->get_n_rows()!=1||!c.db->fetch()||
                   !U64(c.db,0,&pack_pending))return false;
                const uint64_t pack_base=std::max(static_cast<uint64_t>(now),
                    static_cast<uint64_t>(states[pack_service].end));
                const uint64_t pack_maximum=static_cast<uint64_t>(now)+
                    pack_rules.max_remaining_days*kDaySeconds;
                if(pack_pending>pack_rules.max_remaining_days ||
                   pack_base+(pack_pending+days)*kDaySeconds>pack_maximum ||
                   pack_base+(pack_pending+days)*kDaySeconds>kMaxTime ||
                   purchased>now) {
                    out->result=kResultRejected;return true;
                }
            }
        } else {
        catalog::ServiceRules rules;
        if(!catalog::GetServiceRules(service,&rules))return false;
        uint64_t pending_days=0u;
        if(!Sql(c.db,"SELECT COALESCE(SUM(duration_days),0) FROM cn12_devil_receipt WHERE "+
            OwnerWhere(m)+" AND service_type="+Num(service)+" AND phase=1 AND "+c.guard()) ||
           c.db->get_n_rows()!=1||!c.db->fetch()||!U64(c.db,0,&pending_days))return false;
        const uint64_t base=std::max(static_cast<uint64_t>(now),
                                     static_cast<uint64_t>(states[service].end));
        const uint64_t maximum=static_cast<uint64_t>(now)+rules.max_remaining_days*kDaySeconds;
        if(pending_days>rules.max_remaining_days ||
           base+(pending_days+days)*kDaySeconds>maximum ||
           base+(pending_days+days)*kDaySeconds>kMaxTime || purchased>now) {
            out->result=kResultRejected;return true;
        }
        }
        if(!Sql(c.db,"INSERT INTO cn12_devil_receipt(billing_txn,order_id,m_id,server_group,"
            "purchase_charac_no,service_type,goods_no,item_id,duration_days,price,purchased_at,"
            "prepared_at) SELECT "+Num(receipt.txn)+",'"+std::string(receipt.order)+"',"+
            Num(receipt.account)+","+Num(receipt.group)+","+Num(receipt.character)+","+
            Num(static_cast<unsigned>(m.service_type))+","+Num(receipt.goods)+","+Num(receipt.item)+","+Num(days)+","+
            Num(receipt.price)+","+Num(purchased)+","+Num(now)+" FROM DUAL WHERE "+c.guard()) ||
           c.db->getAffectedRowCount()!=1u)return false;
    }
    out->result=bill==1u?kResultNeedConfirm:kResultPaymentPending;
    return true;
}
struct Counter {
    Counter() : total(0u),tranche(0u),revision(0u) {}
    uint32_t total,tranche;
    uint64_t revision;
};
std::string CounterWhere(const Message& m,uint32_t service,uint32_t day) {
    return OwnerWhere(m)+" AND charac_no="+Num(m.charac_no)+" AND service_type="+
        Num(service)+" AND day_key="+Num(day);
}
bool ReadCounter(Connection& c,const Message& m,uint32_t service,uint32_t day,
                 Counter* count) {
    if(!Sql(c.db,"SELECT total_used,tranche_used,tranche_revision FROM cn12_devil_counter "
        "WHERE "+CounterWhere(m,service,day)+" AND "+c.guard()+" FOR UPDATE"))return false;
    if(!c.db->get_n_rows())return true;
    return c.db->get_n_rows()==1&&c.db->fetch()&&U32(c.db,0,&count->total)&&
        U32(c.db,1,&count->tranche)&&U64(c.db,2,&count->revision)&&count->total<=255u&&
        count->tranche<=255u;
}
bool ContextUsed(Connection& c,const Message& m,uint64_t lease,uint32_t service,bool* used) {
    *used=false;
    if(!m.action_context)return true;
    if(!Sql(c.db,"SELECT COUNT(*) FROM cn12_devil_use_receipt WHERE session_id="+Num(lease)+
        " AND service_type="+Num(service)+" AND action_context="+Num(m.action_context)+
        " AND phase=2 AND "+c.guard()) || c.db->get_n_rows()!=1 || !c.db->fetch())return false;
    uint32_t count=0u;if(!U32(c.db,0,&count))return false;
    *used=count!=0u;return true;
}
struct UseReceipt {
    UseReceipt() : found(false),service(0u),day(0u),phase(0u),context(0u),revision(0u) {}
    bool found;
    uint32_t service,day,phase;
    uint64_t context,revision;
};
bool ReadUse(Connection& c,const Message& m,UseReceipt* r) {
    if(!Sql(c.db,"SELECT service_type,action_context,day_key,state_revision,phase "
        "FROM cn12_devil_use_receipt WHERE session_id="+Num(m.session_id)+
        " AND action_id="+Num(m.action_id)+" AND "+c.guard()+" FOR UPDATE"))return false;
    if(!c.db->get_n_rows())return true;
    if(c.db->get_n_rows()!=1||!c.db->fetch()||!U32(c.db,0,&r->service)||
       !U64(c.db,1,&r->context)||!U32(c.db,2,&r->day)||!U64(c.db,3,&r->revision)||
       !U32(c.db,4,&r->phase)||(r->phase!=2u&&r->phase!=3u))return false;
    r->found=true;return true;
}
bool Consume(Connection& c,const Message& m,State (&states)[9],uint32_t now,
             uint32_t day,uint64_t last_action,Message* out) {
    UseReceipt prior;if(!ReadUse(c,m,&prior)){
        cMyTrace trace("DB_CnDevilContract::Consume",0,0);
        trace("fail step=read_use uid=%d svc=%u errno=%d",m.user_idx,
              static_cast<unsigned>(m.service_type),c.db->getDBError());
        return false;
    }
    if(prior.found) {
        out->result=(prior.service==m.service_type&&prior.context==m.action_context&&
                     prior.phase==2u)?kResultSuccess:kResultRejected;
        return true;
    }
    if(m.action_id<=last_action||states[m.service_type].end<=now) {
        out->result=kResultRejected;return true;
    }
    if(m.service_type==0u||m.service_type==3u||m.service_type==4u) {
        bool used=false;if(!ContextUsed(c,m,m.session_id,m.service_type,&used)){
            cMyTrace trace("DB_CnDevilContract::Consume",0,0);
            trace("fail step=context_used uid=%d svc=%u",m.user_idx,
                  static_cast<unsigned>(m.service_type));
            return false;
        }
        if(used){out->result=kResultRejected;return true;}
    }
    catalog::ServiceRules rules;
    if(!catalog::GetServiceRules(m.service_type,&rules)){
        cMyTrace trace("DB_CnDevilContract::Consume",0,0);
        trace("fail step=rules uid=%d svc=%u",m.user_idx,
              static_cast<unsigned>(m.service_type));
        return false;
    }
    Counter count;
    if(m.service_type!=4u) {
        if(!ReadCounter(c,m,m.service_type,day,&count)){
            cMyTrace trace("DB_CnDevilContract::Consume",0,0);
            trace("fail step=read_counter uid=%d svc=%u day=%u errno=%d",m.user_idx,
                  static_cast<unsigned>(m.service_type),day,c.db->getDBError());
            return false;
        }
        const uint32_t limit=m.service_type==2u?1u:rules.use_limit;
        if(m.service_type==1u) {
            if(count.revision!=states[1].revision) count.tranche=0u;
            if(count.total>=rules.absolute_daily_limit||count.tranche>=limit) {
                out->result=kResultRejected;return true;
            }
        } else if(count.total>=limit) {out->result=kResultRejected;return true;}
        if(!Sql(c.db,"INSERT INTO cn12_devil_counter(m_id,server_group,charac_no,service_type,"
            "day_key,total_used,tranche_used,tranche_revision) SELECT "+Num(m.account_id)+","+
            Num(m.server_group)+","+Num(m.charac_no)+","+Num(static_cast<unsigned>(m.service_type))+","+Num(day)+","+
            Num(count.total+1u)+","+Num(m.service_type==1u?count.tranche+1u:0u)+","+
            Num(states[m.service_type].revision)+" FROM DUAL WHERE "+c.guard()+
            " ON DUPLICATE KEY UPDATE total_used=VALUES(total_used),"
            "tranche_used=VALUES(tranche_used),tranche_revision=VALUES(tranche_revision)")){
            cMyTrace trace("DB_CnDevilContract::Consume",0,0);
            trace("fail step=counter_insert uid=%d svc=%u errno=%d",m.user_idx,
                  static_cast<unsigned>(m.service_type),c.db->getDBError());
            return false;
        }
    }
    if(!Sql(c.db,"INSERT INTO cn12_devil_use_receipt(session_id,action_id,m_id,server_group,"
        "charac_no,service_type,action_context,day_key,state_revision,phase,created_at) SELECT "+
        Num(m.session_id)+","+Num(m.action_id)+","+Num(m.account_id)+","+Num(m.server_group)+","+
        Num(m.charac_no)+","+Num(static_cast<unsigned>(m.service_type))+","+Num(m.action_context)+","+Num(day)+","+
        Num(states[m.service_type].revision)+",2,"+Num(now)+" FROM DUAL WHERE "+c.guard()) ||
       c.db->getAffectedRowCount()!=1u ||
       !Sql(c.db,"UPDATE cn12_devil_lease SET last_action_id="+Num(m.action_id)+
        " WHERE session_id="+Num(m.session_id)+" AND last_action_id="+Num(last_action)+
        " AND active=1 AND "+c.guard()) || c.db->getAffectedRowCount()!=1u){
        cMyTrace trace("DB_CnDevilContract::Consume",0,0);
        trace("fail step=use_write uid=%d svc=%u lease=%llu action=%llu last=%llu errno=%d",
              m.user_idx,static_cast<unsigned>(m.service_type),
              static_cast<unsigned long long>(m.session_id),
              static_cast<unsigned long long>(m.action_id),
              static_cast<unsigned long long>(last_action),c.db->getDBError());
        return false;
    }
    out->result=kResultSuccess;return true;
}
bool Refund(Connection& c,const Message& m,uint32_t now,Message* out) {
    UseReceipt receipt;if(!ReadUse(c,m,&receipt))return false;
    if(!receipt.found||receipt.service!=m.service_type||receipt.context!=m.action_context) {
        out->result=kResultRejected;return true;
    }
    if(receipt.phase==3u){out->result=kResultSuccess;return true;}
    if(m.service_type!=4u) {
        Counter count;if(!ReadCounter(c,m,m.service_type,receipt.day,&count))return false;
        if(!count.total)return false;
        const bool refund_tranche=m.service_type==1u && count.revision==receipt.revision;
        if(refund_tranche&&!count.tranche)return false;
        if(!Sql(c.db,"UPDATE cn12_devil_counter SET total_used=total_used-1"+
            std::string(refund_tranche?",tranche_used=tranche_used-1":"")+
            " WHERE "+CounterWhere(m,m.service_type,receipt.day)+" AND total_used>0 AND "+
            c.guard()) || c.db->getAffectedRowCount()!=1u)return false;
    }
    if(!Sql(c.db,"UPDATE cn12_devil_use_receipt SET phase=3,refunded_at="+Num(now)+
        " WHERE session_id="+Num(m.session_id)+" AND action_id="+Num(m.action_id)+
        " AND phase=2 AND "+c.guard()) || c.db->getAffectedRowCount()!=1u)return false;
    out->result=kResultSuccess;return true;
}
bool Snapshot(Connection& c,const Message& m,const State (&states)[9],
              uint32_t now,uint32_t day,uint64_t lease,Message* out) {
    out->server_now=now;
    for(uint32_t service=0u;service<9u;++service) {
        if(states[service].end<=now)continue;
        out->service_start[service]=states[service].start;
        out->service_end[service]=states[service].end;
        if(service==2u||service==7u||service==8u)continue;
        if(service==4u) {
            bool used=false;if(!ContextUsed(c,m,lease,service,&used))return false;
            out->used_count[service]=used?1u:0u;continue;
        }
        Counter count;if(!ReadCounter(c,m,service,day,&count))return false;
        uint32_t used=count.total;
        if(service==1u) {
            catalog::ServiceRules rules;if(!catalog::GetServiceRules(1u,&rules))return false;
            if(count.total>rules.absolute_daily_limit)return false;
            const uint32_t remaining=rules.absolute_daily_limit-count.total;
            const uint32_t floor=remaining>=rules.use_limit?0u:rules.use_limit-remaining;
            used=std::max(count.revision==states[1].revision?count.tranche:0u,floor);
        }
        if(used>255u)return false;
        out->used_count[service]=static_cast<uint8_t>(used);
    }
    return true;
}

// Worker-only core. No caller in the game thread may execute database SQL.
bool HandleRequest(MySQL* database,const Message& request,Message* response) {
    if(!database||!response||!ValidRequest(request,request.user_idx)||!catalog::IsReady())
        return false;
    *response=request;response->result=kResultSuccess;
    Connection connection(database);uint32_t hour=0u;
    if(!connection.pin()||!Schema(database,&hour)||!connection.same()){
        cMyTrace trace("DB_CnDevilContract::HandleRequest",0,0);
        trace("fail step=schema op=%u uid=%d",static_cast<unsigned>(request.operation),
              request.user_idx);
        return false;
    }
    Transaction transaction(connection);
    uint32_t now=0u,day=0u;uint64_t lease=0u,last_action=0u;
    State states[9];
    if(!transaction.begin()||!LockOwner(connection,request,hour,&now,&day)||
       !ReadStates(connection,request,states)||
       !Lease(connection,request,now,&lease,&last_action)){
        cMyTrace trace("DB_CnDevilContract::HandleRequest",0,0);
        trace("fail step=lock op=%u uid=%d svc=%u lease=%llu",
              static_cast<unsigned>(request.operation),request.user_idx,
              static_cast<unsigned>(request.service_type),
              static_cast<unsigned long long>(request.session_id));
        return false;
    }
    response->session_id=lease;
    bool ok=false;
    switch(request.operation) {
    case kOperationOpen:
    case kOperationRefresh:
        ok=Recover(connection,request,states,now,response);break;
    case kOperationPreparePurchase:
        ok=Prepare(connection,request,states,now,response);break;
    case kOperationFinalizePurchase: {
        Receipt receipt;bool found=false;
        if(!ReadReceipt(connection,request,&receipt,&found))return false;
        if(!found||!Matches(receipt,request,false)) {
            response->result=kResultRejected;ok=true;
        } else ok=Finalize(connection,request,&receipt,states,now,&response->result);
        break;
    }
    case kOperationConsume:
        ok=Consume(connection,request,states,now,day,last_action,response);break;
    case kOperationRefundUse:
        ok=Refund(connection,request,now,response);break;
    default: response->result=kResultRejected;ok=true;break;
    }
    const bool snapshot_ok = Snapshot(connection,request,states,now,day,lease,response);
    if(ok && !snapshot_ok) {
        cMyTrace trace("DB_CnDevilContract::HandleRequest",0,0);
        trace("fail step=snapshot op=%u uid=%d svc=%u day=%u",
              static_cast<unsigned>(request.operation),request.user_idx,
              static_cast<unsigned>(request.service_type),day);
    }
    return ok && snapshot_ok && transaction.commit();
}
}  // namespace

#ifndef CN_DEVIL_CONTRACT_DB_CORE_TEST
static_assert(DB_HANDLE_FEATURE_DB2==18,"DevilContract feature handle changed");
namespace {
bool SendResult(int user_idx,const Message& response) {
    StreamPool* const pool=GlobalData::stream_pool();
    MsgQueueMgr* const queues=GlobalData::msgq_mgr();
    if(!pool||!queues)return false;
    Stream* const stream=pool->Acquire(__FILE__,__LINE__);
    if(!stream)return false;
    CStreamGuard guard(stream,true);
    *guard<<static_cast<int>(kDbSignal);*guard<<user_idx;
    Message* output=reinterpret_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));
    if(!output)return false;
    *output=response;
    return queues->put(MsgQueueMgr::DISPATCH_Q,guard)==1;
}
}
DB_CnDevilContract::DB_CnDevilContract() : DBDispatcher() {}
DB_CnDevilContract::~DB_CnDevilContract() {}
bool DB_CnDevilContract::Queue(int user_idx,const Message& request) {
    StreamPool* const pool=GlobalData::stream_pool();
    MsgQueueMgr* const queues=GlobalData::msgq_mgr();
    if(!ValidRequest(request,user_idx)||!pool||!queues)return false;
    Stream* const stream=pool->Acquire(__FILE__,__LINE__);
    if(!stream)return false;
    CStreamGuard guard(stream,true);
    *guard<<static_cast<int>(kDbSignal);*guard<<user_idx;
    Message* queued=reinterpret_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));
    if(!queued)return false;
    *queued=request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q,guard)==1;
}
bool DB_CnDevilContract::dispatch(int signal,int user_idx,Stream* stream) {
    if(signal!=kDbSignal||!stream||!DBDispatcher::dispatch(signal,user_idx,stream)||
       stream->length()!=static_cast<int>(sizeof(Message)))return false;
    const Message* request=reinterpret_cast<const Message*>(stream->get_buffer());
    if(!request||!ValidRequest(*request,user_idx))return false;
    Message response=*request;
    MySQL* db=GlobalData::s_db_mgr?GlobalData::s_db_mgr->GetDBHandleExact(
        DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(request->server_group)):0;
    if(!HandleRequest(db,*request,&response)) {
        response=*request;response.result=kResultDatabaseFailure;
        response.server_now=0u;
        std::memset(response.service_start,0,sizeof(response.service_start));
        std::memset(response.service_end,0,sizeof(response.service_end));
        std::memset(response.used_count,0,sizeof(response.used_count));
        cMyTrace trace("DB_CnDevilContract::dispatch",0,0);
        trace("handle_failed op=%u uid=%d svc=%u txn=%llu db=%p",
              static_cast<unsigned>(request->operation),request->user_idx,
              static_cast<unsigned>(request->service_type),
              static_cast<unsigned long long>(request->billing_txn),
              static_cast<void*>(db));
    }
    return SendResult(user_idx,response);
}
#endif
}  // namespace cn_devil_contract_db
