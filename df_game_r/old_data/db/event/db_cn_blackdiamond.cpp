#include "old_data/db/event/db_cn_blackdiamond.h"
#include "old_data/db/core/mysql.h"
#include "old_game/economy/mall/cn_blackdiamond_policy.h"
#include <cstring>
#include <string>
#include <sstream>
#include <locale>
#ifndef CN_BLACKDIAMOND_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/trace.h"
#endif

namespace cn_blackdiamond_db {
namespace {
#ifndef CN_BLACKDIAMOND_LOGIN_SCHEMA
#define CN_BLACKDIAMOND_LOGIN_SCHEMA "taiwan_login"
#endif
#ifndef CN_BLACKDIAMOND_BILLING_SCHEMA
#define CN_BLACKDIAMOND_BILLING_SCHEMA "taiwan_billing"
#endif
#ifndef CN_BLACKDIAMOND_ACCOUNT_SCHEMA
#define CN_BLACKDIAMOND_ACCOUNT_SCHEMA "d_taiwan"
#endif
const char* const kAccounts=CN_BLACKDIAMOND_LOGIN_SCHEMA ".cn12_blackdiamond_account";
const char* const kReceipts=CN_BLACKDIAMOND_LOGIN_SCHEMA ".cn12_blackdiamond_receipt";
template<class T> std::string N(T v){std::ostringstream s;s.imbue(std::locale::classic());s<<v;return s.str();}
bool Sql(MySQL* db,const std::string& q){return db&&q.size()<12000&&db->set_query("%s",q.c_str())&&db->exec_redacted();}
bool U32(MySQL* db,int col,uint32_t* n){unsigned v=0;if(!db->get_uint(col,v))return false;*n=v;return true;}
bool U64(MySQL* db,int col,uint64_t* n){unsigned long long v=0;if(!db->get_ulonglong(col,v))return false;*n=v;return true;}
bool Zero(const void* p,size_t n){const uint8_t*b=static_cast<const uint8_t*>(p);for(size_t i=0;i<n;++i)if(b[i])return false;return true;}
bool Order(const char (&s)[21]){size_t n=0;for(;n<21&&s[n];++n)if(s[n]<'0'||s[n]>'9')return false;if(!n||n==21)return false;for(++n;n<21;++n)if(s[n])return false;return true;}
std::string Hex(const char* p){static const char d[]="0123456789ABCDEF";std::string s="0x";for(;*p;++p){unsigned c=static_cast<unsigned char>(*p);s+=d[c>>4];s+=d[c&15];}return s.size()>2?s:"''";}
bool Valid(const Message& m){
    if(m.magic!=kMagic||m.version!=kVersion||m.user_idx<0||!m.account_id||!m.charac_no||
       m.server_group<0||m.server_group>=18||!m.generation||!m.token||m.operation<kOpen||m.operation>kFinalize||
       m.result!=kRequest||m.now||m.start||m.end||!Zero(m.reserved,2)||!Zero(m.padding,3))return false;
    if(m.operation==kOpen)return !m.billing_txn&&!m.goods&&!m.days&&!m.price&&Zero(m.order_id,21);
    cn_blackdiamond::Plan p;
    return m.billing_txn&&Order(m.order_id)&&cn_blackdiamond::ResolvePlan(m.goods,&p)&&p.days==m.days&&p.cera==m.price;
}
struct Connection {
    MySQL* db;uint32_t id;bool active;
    explicit Connection(MySQL*d):db(d),id(0),active(false){}
    bool same(){uint32_t v=0,a=0;return Sql(db,"SELECT CONNECTION_ID(),@@autocommit")&&db->get_n_rows()==1&&db->fetch()&&U32(db,0,&v)&&U32(db,1,&a)&&a==1&&v==id;}
    bool begin(){uint32_t a=0;if(!Sql(db,"SELECT CONNECTION_ID(),@@autocommit")||db->get_n_rows()!=1||!db->fetch()||!U32(db,0,&id)||!id||!U32(db,1,&a)||a!=1)return false;active=true;return Sql(db,"START TRANSACTION")&&same();}
    std::string guard()const{return "CONNECTION_ID()="+N(id);}
    bool commit(){if(!active||!same()||!Sql(db,"COMMIT"))return false;active=false;return same();}
    ~Connection(){if(active&&!Sql(db,"ROLLBACK"))(void)db->reset_connection_redacted();}
};
struct Account {uint32_t start,end;uint64_t revision;};
struct Receipt {uint64_t txn;char order[21];uint32_t account,group,character,goods,days,price,purchased,phase,start,end;};
bool Schema(MySQL* db){
    if(!Sql(db,"SELECT COUNT(*) FROM information_schema.tables WHERE engine='InnoDB' AND ((table_schema='" CN_BLACKDIAMOND_LOGIN_SCHEMA "' AND table_name IN('cn12_blackdiamond_account','cn12_blackdiamond_receipt')) OR (table_schema='" CN_BLACKDIAMOND_BILLING_SCHEMA "' AND table_name='log_purchase_history'))")||db->get_n_rows()!=1||!db->fetch())return false;
    uint32_t n=0;return U32(db,0,&n)&&n==3;
}
bool LoadAccount(Connection& c,const Message&m,Account* a){
    if(!Sql(c.db,"SELECT m_id,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.charac_no)+" AND "+c.guard())||c.db->get_n_rows()!=1||!c.db->fetch())return false;
    uint32_t owner=0,deleted=0;if(!U32(c.db,0,&owner)||owner!=m.account_id||!U32(c.db,1,&deleted)||deleted)return false;
    // Acquire the account's exclusive row lock directly. INSERT IGNORE on
    // an existing row takes a shared lock; two confirmations can then
    // deadlock while both upgrade that shared lock with SELECT FOR UPDATE.
    if(!Sql(c.db,"INSERT INTO "+std::string(kAccounts)+"(m_id) SELECT "+N(m.account_id)+" FROM DUAL WHERE "+c.guard()+" ON DUPLICATE KEY UPDATE m_id=VALUES(m_id)")||!c.same())return false;
    if(!Sql(c.db,"SELECT service_start,service_end,revision FROM "+std::string(kAccounts)+" WHERE m_id="+N(m.account_id)+" AND "+c.guard()+" FOR UPDATE")||c.db->get_n_rows()!=1||!c.db->fetch()||!U32(c.db,0,&a->start)||!U32(c.db,1,&a->end)||!U64(c.db,2,&a->revision))return false;
    return (!a->start&&!a->end)||(a->start&&a->start<a->end&&a->end<=0x7fffffffu);
}
bool SaveAccount(Connection& c,const Message&m,const Account&a,uint32_t now){
    return Sql(c.db,"UPDATE "+std::string(kAccounts)+" SET service_start="+N(a.start)+",service_end="+N(a.end)+",revision="+N(a.revision)+",updated_at="+N(now)+" WHERE m_id="+N(m.account_id)+" AND "+c.guard())&&c.same();
}
bool ImportLegacy(Connection& c,const Message&m,Account*a,uint32_t now){
    // Read existing administrative/native membership, but never mutate the
    // MyISAM legacy table or turn a purchased membership into a PC-room login.
    if(!Sql(c.db,"SELECT UNIX_TIMESTAMP(service_start),UNIX_TIMESTAMP(service_end) FROM " CN_BLACKDIAMOND_LOGIN_SCHEMA ".member_premium WHERE m_id="+N(m.account_id)+" AND pre_type=56 AND server_id IN(0,"+N(m.server_group)+") AND service_start<=FROM_UNIXTIME("+N(now)+") AND service_end>FROM_UNIXTIME("+N(now)+") AND "+c.guard()+" ORDER BY service_end DESC LIMIT 1"))return false;
    if(c.db->get_n_rows()==0)return true;
    uint32_t start=0,end=0;if(!c.db->fetch()||!U32(c.db,0,&start)||!U32(c.db,1,&end)||!start||start>=end||end>0x7fffffffu)return false;
    if(end>a->end){a->start=start;a->end=end;++a->revision;return SaveAccount(c,m,*a,now);}
    return true;
}
bool ReadReceipt(Connection& c,const std::string& where,Receipt*r,bool*exists){
    if(!Sql(c.db,"SELECT billing_txn,order_id,m_id,server_group,purchase_charac_no,goods_no,duration_days,price,purchased_at,phase,granted_start,granted_end FROM "+std::string(kReceipts)+" WHERE "+where+" AND "+c.guard()+" LIMIT 1 FOR UPDATE"))return false;
    *exists=c.db->get_n_rows()!=0;if(!*exists)return true;
    std::memset(r,0,sizeof(*r));
    return c.db->fetch()&&U64(c.db,0,&r->txn)&&c.db->get_str(1,r->order,21)&&Order(r->order)&&
      U32(c.db,2,&r->account)&&U32(c.db,3,&r->group)&&U32(c.db,4,&r->character)&&
      U32(c.db,5,&r->goods)&&U32(c.db,6,&r->days)&&U32(c.db,7,&r->price)&&
      U32(c.db,8,&r->purchased)&&U32(c.db,9,&r->phase)&&U32(c.db,10,&r->start)&&U32(c.db,11,&r->end)&&r->phase>=1&&r->phase<=3;
}
bool Billing(Connection&c,const Receipt&r,uint32_t*state,uint32_t*purchased){
    if(!Sql(c.db,"SELECT tran_state,account_id,item_id,cera,UNIX_TIMESTAMP(occ_date) FROM " CN_BLACKDIAMOND_BILLING_SCHEMA ".log_purchase_history WHERE tran_id="+N(r.txn)+" AND "+c.guard()+" FOR UPDATE")||c.db->get_n_rows()!=1||!c.db->fetch())return false;
    char account[32]={};uint32_t goods=0,price=0;
    if(!U32(c.db,0,state)||*state<1||*state>4||!c.db->get_str(1,account,sizeof(account))||!U32(c.db,2,&goods)||goods!=r.goods||!U32(c.db,3,&price)||price!=r.price||!U32(c.db,4,purchased)||!*purchased||*purchased>0x7fffffffu)return false;
    uint32_t owner=0;
    if(!Sql(c.db,"SELECT m_id FROM " CN_BLACKDIAMOND_ACCOUNT_SCHEMA ".member_info WHERE user_id="+Hex(account)+" AND "+c.guard()))return false;
    if(c.db->get_n_rows()==1)return c.db->fetch()&&U32(c.db,0,&owner)&&owner==r.account;
    // Numeric login IDs can belong to a DIFFERENT m_id. Only support the
    // legacy numeric-member billing spelling if no login identity claims it.
    if(c.db->get_n_rows()!=0||std::string(account)!=N(r.account))return false;
    return Sql(c.db,"SELECT m_id FROM " CN_BLACKDIAMOND_ACCOUNT_SCHEMA ".member_info WHERE m_id="+N(r.account)+" AND "+c.guard())&&c.db->get_n_rows()==1&&c.db->fetch()&&U32(c.db,0,&owner)&&owner==r.account;
}
bool Matches(const Receipt&r,const Message&m){
    return r.txn==m.billing_txn&&r.account==m.account_id&&r.goods==m.goods&&r.days==m.days&&r.price==m.price&&std::strcmp(r.order,m.order_id)==0;
}
void Metadata(const Receipt&r,Message*out){out->billing_txn=r.txn;out->goods=r.goods;out->days=r.days;out->price=r.price;std::memcpy(out->order_id,r.order,21);}
bool Finish(Connection&c,const Message&m,Receipt*r,Account*a,uint32_t now,uint8_t*status){
    if(r->account!=m.account_id)return false;
    cn_blackdiamond::Plan p;if(!cn_blackdiamond::ResolvePlan(r->goods,&p)||p.days!=r->days||p.cera!=r->price)return false;
    if(r->phase==2){*status=kOk;return true;}if(r->phase==3){*status=kCancelled;return true;}
    uint32_t state=0,purchased=0;if(!Billing(c,*r,&state,&purchased)||purchased!=r->purchased)return false;
    if(state==1){*status=kNeedConfirm;return true;}
    if(state==3||state==4){
        if(!Sql(c.db,"UPDATE "+std::string(kReceipts)+" SET phase=3,pending_account=NULL,finalized_at="+N(now)+" WHERE billing_txn="+N(r->txn)+" AND m_id="+N(m.account_id)+" AND phase=1 AND "+c.guard())||!c.same())return false;
        *status=kCancelled;return true;
    }
    Account next=*a;
    if(!cn_blackdiamond::Extend(now,a->start,a->end,p.days,&next.start,&next.end))return false;
    ++next.revision;
    if(!SaveAccount(c,m,next,now)||!Sql(c.db,"UPDATE "+std::string(kReceipts)+" SET phase=2,pending_account=NULL,granted_start="+N(next.start)+",granted_end="+N(next.end)+",finalized_at="+N(now)+" WHERE billing_txn="+N(r->txn)+" AND m_id="+N(m.account_id)+" AND phase=1 AND "+c.guard())||!c.same())return false;
    *a=next;*status=kOk;return true;
}
}

bool HandleRequest(MySQL*db,const Message&m,Message*out){
    if(!out||!Valid(m)||!Schema(db))return false;
    Connection c(db);if(!c.begin())return false;
    Account a={};uint32_t now=0;
    if(!LoadAccount(c,m,&a)||!Sql(db,"SELECT UNIX_TIMESTAMP()")||db->get_n_rows()!=1||!db->fetch()||!U32(db,0,&now)||!now||now>0x7fffffffu||!ImportLegacy(c,m,&a,now))return false;
    Message result=m;result.result=kOk;
    Receipt r={};bool exists=false;
    if(m.operation==kOpen){
        if(!ReadReceipt(c,"pending_account="+N(m.account_id),&r,&exists))return false;
        if(exists){Metadata(r,&result);if(!Finish(c,m,&r,&a,now,&result.result))return false;}
    }else{
        if(!ReadReceipt(c,"billing_txn="+N(m.billing_txn),&r,&exists))return false;
        if(exists){
            if(!Matches(r,m))return false;
            if(!Finish(c,m,&r,&a,now,&result.result))return false;
        }else if(m.operation!=kPrepare){result.result=kRejected;}
        else{
            Receipt pending={};bool busy=false;
            if(!ReadReceipt(c,"pending_account="+N(m.account_id),&pending,&busy))return false;
            uint32_t proposed_start=0,proposed_end=0;
            if(busy){result.result=kBusy;}
            else if(!cn_blackdiamond::Extend(now+180u,a.start,a.end,m.days,&proposed_start,&proposed_end)){
                // Validate the legacy signed time range BEFORE requesting
                // the debit, including the native reservation lifetime.
                result.result=kRejected;
            }
            else{
                r.txn=m.billing_txn;r.account=m.account_id;r.group=m.server_group;r.character=m.charac_no;r.goods=m.goods;r.days=m.days;r.price=m.price;r.phase=1;std::memcpy(r.order,m.order_id,21);
                uint32_t state=0;if(!Billing(c,r,&state,&r.purchased))return false;
                if(state!=1&&state!=2){result.result=kCancelled;}
                else{
                    if(!Sql(db,"INSERT INTO "+std::string(kReceipts)+"(billing_txn,order_id,m_id,server_group,purchase_charac_no,goods_no,duration_days,price,purchased_at,prepared_at,phase,pending_account) SELECT "+N(r.txn)+",'"+r.order+"',"+N(r.account)+","+N(r.group)+","+N(r.character)+","+N(r.goods)+","+N(r.days)+","+N(r.price)+","+N(r.purchased)+","+N(now)+",1,"+N(r.account)+" FROM DUAL WHERE "+c.guard())||!c.same())return false;
                    if(!Finish(c,m,&r,&a,now,&result.result))return false;
                }
            }
        }
    }
    result.now=now;result.start=a.start;result.end=a.end;
    if(!c.commit())return false;*out=result;return true;
}

#ifndef CN_BLACKDIAMOND_DB_CORE_TEST
Database::Database():DBDispatcher(){} Database::~Database(){}
bool Database::Queue(const Message&m){
    StreamPool*pool=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();
    if(!Valid(m)||!pool||!q)return false;
    Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);
    *g<<int(kDbSignal);*g<<m.user_idx;
    return g->put_binary(const_cast<Message*>(&m),sizeof(m))==1&&q->put(MsgQueueMgr::FEATURE_DB_Q,g)==1;
}
bool Database::dispatch(int signal,int uid,Stream*s){
    if(signal!=kDbSignal||!s||!DBDispatcher::dispatch(signal,uid,s)||s->length()!=sizeof(Message))return false;
    const Message m=*reinterpret_cast<const Message*>(s->get_buffer());if(!Valid(m)||m.user_idx!=uid)return false;
    Message result=m;
    MySQL*db=GlobalData::s_db_mgr?GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(m.server_group)):0;
    if(!HandleRequest(db,m,&result)){result=m;result.result=kDatabaseFailure;cMyTrace t("BlackDiamondDB",0,0);t("failed op=%u uid=%d txn=%llu",unsigned(m.operation),uid,static_cast<unsigned long long>(m.billing_txn));}
    StreamPool*pool=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!pool||!q)return false;
    Stream*out=pool->Acquire(__FILE__,__LINE__);if(!out)return false;CStreamGuard g(out,true);
    *g<<int(kDbSignal);*g<<uid;
    return g->put_binary(&result,sizeof(result))==1&&q->put(MsgQueueMgr::DISPATCH_Q,g)==1;
}
#endif
}
