#include "db_ninja116_weapon.h"
#include "common/config.h"
#include "event11_schedule_runtime.h"
#ifndef WEAPON116_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "old_data/db/inventory/db_inventory_mutation_barrier.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#endif
#include <cstring>
#include <ctime>
#include <limits>
#include <sstream>
#include <string>

namespace ninja116_weapon_db {
namespace {
#ifndef WEAPON116_DB_CORE_TEST
static_assert(MsgQueueMgr::FEATURE_DB_Q==6,"native worker queue");
static_assert(DB_HANDLE_FEATURE_DB2==18 && DB_HANDLE_FEATURE_DB3==17,"native exact DB handles");
#endif
const char* kTable="taiwan_login.cn12_event116_weapon_claim";
std::string N(uint64_t n){std::ostringstream s;s<<n;return s.str();}
bool Sql(MySQL* d,const std::string& q){return d&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
MySQL* Db2(int group){
#ifdef WEAPON116_DB_CORE_TEST
    return Weapon116TestDb(group);
#else
    return GlobalData::s_db_mgr&&group>=0&&group<18?
    GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(group)):0;
#endif
}
void Rollback(MySQL*d){if(d&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
struct Transaction {
    MySQL*d;unsigned id;bool active;
    explicit Transaction(MySQL*db):d(db),id(0),active(false){}
    bool ReadId(unsigned&out){unsigned ac=0;return Sql(d,"SELECT CONNECTION_ID(),@@autocommit")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,out)&&out&&d->get_uint(1,ac)&&ac==1;}
    bool Same(){unsigned now=0;return id&&ReadId(now)&&id==now;}
    bool Begin(){if(!ReadId(id))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
    std::string Guard()const{return "CONNECTION_ID()="+N(id);}
    bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
    ~Transaction(){if(active)Rollback(d);}
};
bool U64(MySQL*d,int col,uint64_t&out){unsigned long long v=0;if(!d->get_ulonglong(col,v))return false;out=v;return true;}
bool HeaderValid(const Message&m){return m.magic==kMagic&&m.version==kVersion&&m.campaign_id==kCampaign&&
    m.user_idx>=0&&m.unique_id&&m.account_id&&m.character_id&&m.session_token&&m.server_group>=0&&m.server_group<18;}
std::string Key(const Message&m){return "campaign_id="+N(m.campaign_id)+" AND server_group="+N(m.server_group)+" AND character_id="+N(m.character_id);}
bool Schedule(MySQL*d){
    (void)d;return cn12_event11::runtime::IsScheduled(116,std::time(0));
}
int SchemaReady(MySQL*d){char engine[16]={};
    if(!Sql(d,"SELECT ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='cn12_event116_weapon_claim' LIMIT 2")||!d->is_valid_col(0)||d->is_valid_col(1))return -1;
    if(d->get_n_rows()==0)return 0;if(d->get_n_rows()!=1||!d->fetch()||!d->get_str(0,engine,sizeof(engine)))return -1;return !std::strcmp(engine,"InnoDB")?1:0;}
bool Character(const Message&m,bool eligible){
    MySQL*d=Db2(m.server_group);unsigned account=0,job=0,level=0,grow=0;
    return Sql(d,"SELECT m_id,job,lev,grow_type FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+
        " AND delete_flag=0"+(eligible?std::string(" AND create_time>='2014-11-24 21:30:00'"):std::string())+" LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,account)&&
        d->get_uint(1,job)&&d->get_uint(2,level)&&d->get_uint(3,grow)&&account==m.account_id&&
        (!eligible||(job==6&&(grow&15u)==3&&level>=1&&ninja116_weapon_runtime::NormalOnlyServer()));
}
bool Persisted(const Plan&p,bool after){return inventory_mutation_barrier::HasExactPersistedInventoryImageAndEventCoin(
    p.origin_group,p.origin_character,after?p.after_sha:p.before_sha,p.event_coin);}
bool Read(MySQL*d,Message&m,bool lock){
    if(!Sql(d,"SELECT state_version,reservation_token,phase,plan,account_id,application_started FROM "+std::string(kTable)+" WHERE "+Key(m)+(lock?" FOR UPDATE":""))||!d->is_valid_col(5)||d->is_valid_col(6))return false;
    m.phase=kUnclaimed;m.state_version=0;m.reservation_token=0;m.application_started=0;std::memset(&m.plan,0,sizeof(m.plan));
    if(d->get_n_rows()==0)return !lock;
    unsigned phase=0,account=0;
    if(d->get_n_rows()!=1||!d->fetch()||!U64(d,0,m.state_version)||!U64(d,1,m.reservation_token)||!d->get_uint(2,phase)||phase>2||!d->get_uint(4,account)||account!=m.account_id||!d->get_uint(5,m.application_started)||m.application_started>1)return false;
    m.phase=phase;
    if(phase==kUnclaimed)return m.state_version<UINT64_MAX&&!m.reservation_token&&!m.application_started;
    if(!m.reservation_token||d->get_binary_length(3)!=sizeof(Plan)||!d->get_binary(3,&m.plan,sizeof(Plan))||!ValidPlan(m.plan)||m.plan.origin_group!=m.server_group||m.plan.origin_character!=m.character_id)return false;
    if((phase==kPrepared&&m.state_version!=m.reservation_token)||
       (phase==kCommitted&&(!m.application_started||m.reservation_token==UINT64_MAX||m.state_version!=m.reservation_token+1)))return false;
    m.expected_version=m.reservation_token-1;
    return true;
}
bool Finalize(MySQL*d,Message&m){
    const Message requested=m;
    Transaction tx(d);if(!tx.Begin())return false;
    if(!Read(d,m,true)||!tx.Same())return false;
    if(m.phase==kUnclaimed||!m.application_started||!requested.application_started||m.reservation_token!=requested.reservation_token||
       m.reservation_token!=requested.state_version||m.expected_version!=requested.expected_version||
       std::memcmp(&m.plan,&requested.plan,sizeof(Plan))){m.code=kConflict;return true;}
    if(m.phase==kCommitted){if(!tx.Commit())return false;m.code=kOk;return true;}
    if(!Persisted(m.plan,true)){m.code=kPending;return true;}
    if(m.state_version==UINT64_MAX||!Sql(d,"UPDATE "+std::string(kTable)+" SET phase=2,state_version=state_version+1 WHERE "+
        Key(m)+" AND phase=1 AND state_version="+N(m.state_version)+" AND reservation_token="+N(m.reservation_token)+" AND "+tx.Guard())||
        d->getAffectedRowCount()!=1||!tx.Commit())return false;
    ++m.state_version;m.phase=kCommitted;m.code=kOk;return true;
}
bool Load(MySQL*d,Message&m){
    if(!Character(m,false)||!Read(d,m,false))return false;
    if(m.phase==kPrepared){
        if(Persisted(m.plan,true)){if(!m.application_started){m.code=kConflict;return true;}return Finalize(d,m);}
        if(!Persisted(m.plan,false)){m.code=kConflict;return true;}
    }
    m.code=kOk;return true;
}
bool Prepare(MySQL*d,Message&m){
    const Message requested=m;
    if(!ValidPlan(requested.plan)||requested.plan.origin_character!=requested.character_id||
       requested.plan.origin_group!=requested.server_group||!ChannelAllowed(requested.channel_type)||!Schedule(d)||!Character(requested,true)||ExpiresAt(requested.plan)<=std::time(0)){
        m.code=kUnavailable;return true;
    }
    Transaction tx(d);if(!tx.Begin())return false;
    if(!Sql(d,"INSERT IGNORE INTO "+std::string(kTable)+"(campaign_id,server_group,character_id,account_id) SELECT "+N(m.campaign_id)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+
       " FROM DUAL WHERE "+tx.Guard())||!tx.Same()||!Read(d,m,true)||!tx.Same())return false;
    if(m.phase!=kUnclaimed){
        if(!tx.Commit())return false;
        m.code=m.phase==kCommitted?kUnavailable:kPending;return true;
    }
    if(m.state_version!=requested.expected_version||m.state_version>UINT64_MAX-2||!Persisted(requested.plan,false)){
        m.code=kConflict;return true;
    }
    char*blob=d->blob_to_str(0,const_cast<Plan*>(&requested.plan),sizeof(Plan));
    const uint64_t reserved=m.state_version+1;
    if(!blob||!Sql(d,"UPDATE "+std::string(kTable)+" SET phase=1,state_version="+N(reserved)+
        ",reservation_token="+N(reserved)+",plan='"+std::string(blob)+"' WHERE "+Key(m)+
        " AND phase=0 AND state_version="+N(m.state_version)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit()){
        return false;
    }
    m.plan=requested.plan;m.expected_version=requested.expected_version;m.state_version=reserved;
    m.reservation_token=reserved;m.phase=kPrepared;m.code=kOk;return true;
}
#ifndef WEAPON116_DB_CORE_TEST
bool Send(const Message&m,int queue){
    StreamPool*pool=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();
    if(!pool||!q)return false;Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;
    CStreamGuard g(s,true);*g<<static_cast<int>(kSignal);*g<<m.user_idx;
    Message*out=reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;
    if(queue==-1)return legacy_feature_fence::QueueAfterLegacy(static_cast<legacy_feature_fence::FenceKind>(kFenceKind),g);
    return q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),g)==1;
}
#endif
}
bool HashPlan(Plan&p){CNChecksumSha256 h;return h.MakeChecksumFromMemory(reinterpret_cast<const unsigned char*>(&p),
    offsetof(Plan,plan_sha),p.plan_sha,32)==CHECKSUM_RESULT_OK;}
bool ValidPlan(const Plan&p){
    if(p.origin_group<0||p.origin_group>=18||!p.origin_character||p.reserved||p.slot>=oldsrv::config::kMainInventoryPrimaryItemCount)return false;
    int32_t before_id=0,after_id=0,before_count=0,after_count=0;
    std::memcpy(&before_id,p.before_item+2,4);std::memcpy(&after_id,p.after_item+2,4);
    std::memcpy(&before_count,p.before_item+7,4);std::memcpy(&after_count,p.after_item+7,4);
    // Actual v4 packed stacklimit1 and usableperiod1: never merge another box.
    if(before_id!=0||before_count!=0||after_id!=kReward||after_count!=1||ExpiresAt(p)<=1151683200LL||ExpiresAt(p)>INT32_MAX)return false;
    if(!std::memcmp(p.before_sha,p.after_sha,32))return false;
    Plan copy=p;return HashPlan(copy)&&!std::memcmp(copy.plan_sha,p.plan_sha,32);
}
bool CancelExpired(MySQL*d,Message&m){
    const Message wanted=m;
    if(wanted.phase!=kPrepared||!ValidPlan(wanted.plan)||wanted.plan.origin_group!=wanted.server_group||wanted.plan.origin_character!=wanted.character_id||
       !wanted.reservation_token||wanted.state_version!=wanted.reservation_token||wanted.expected_version+1!=wanted.reservation_token||
       ExpiresAt(wanted.plan)>std::time(0)||!Character(wanted,false)){m.code=kUnavailable;return true;}
    Transaction tx(d);if(!tx.Begin()||!Read(d,m,true)||!tx.Same())return false;
    // Replay of THIS cancellation is inert. A later reservation has a larger
    // monotonic token and must never be erased by an old cancellation frame.
    if(m.phase==kUnclaimed&&wanted.reservation_token<UINT64_MAX&&m.state_version==wanted.reservation_token+1){if(!tx.Commit())return false;m.code=kOk;return true;}
    if(m.phase!=kPrepared||m.application_started||wanted.application_started||m.reservation_token!=wanted.reservation_token||m.state_version!=wanted.state_version||std::memcmp(&m.plan,&wanted.plan,sizeof(Plan))){m.code=kConflict;return true;}
    // A positive exact preimage (whole bag + eventcoin), not merely lack of an
    // ACK, proves non-delivery. The queue12 fence precedes this read. Caller
    // owns the game inventory lock and must not enqueue a stale preimage save.
    if(Persisted(m.plan,true)||!Persisted(m.plan,false)||m.state_version==UINT64_MAX){m.code=kConflict;return true;}
    if(!Sql(d,"UPDATE "+std::string(kTable)+" SET phase=0,state_version=state_version+1,reservation_token=0,plan=NULL WHERE "+Key(m)+
        " AND account_id="+N(m.account_id)+" AND phase=1 AND application_started=0 AND state_version="+N(m.state_version)+" AND reservation_token="+N(m.reservation_token)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
    ++m.state_version;m.reservation_token=0;m.phase=kUnclaimed;std::memset(&m.plan,0,sizeof(m.plan));m.code=kOk;return true;
}
bool BeginApply(MySQL*d,Message&m){
    const Message wanted=m;if(wanted.phase!=kPrepared||!ValidPlan(wanted.plan)||wanted.plan.origin_group!=wanted.server_group||wanted.plan.origin_character!=wanted.character_id||
       !wanted.reservation_token||wanted.state_version!=wanted.reservation_token||wanted.expected_version+1!=wanted.reservation_token||ExpiresAt(wanted.plan)<=std::time(0)||!Character(wanted,true)) {m.code=kUnavailable;return true;}
    Transaction tx(d);if(!tx.Begin()||!Read(d,m,true)||!tx.Same())return false;
    if(m.phase!=kPrepared||m.reservation_token!=wanted.reservation_token||m.state_version!=wanted.state_version||std::memcmp(&m.plan,&wanted.plan,sizeof(Plan))){m.code=kConflict;return true;}
    if(m.application_started){if(!tx.Commit())return false;m.code=kOk;return true;}
    if(Persisted(m.plan,true)||!Persisted(m.plan,false)){m.code=kConflict;return true;}
    if(!Sql(d,"UPDATE "+std::string(kTable)+" SET application_started=1 WHERE "+Key(m)+" AND account_id="+N(m.account_id)+" AND phase=1 AND application_started=0 AND state_version="+N(m.state_version)+" AND reservation_token="+N(m.reservation_token)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
    m.application_started=1;m.code=kOk;return true;
}
int64_t ExpiresAt(const Plan&p){uint16_t day=0;std::memcpy(&day,p.after_item+11,2);return 1151683200LL+static_cast<int64_t>(day)*86400LL;}
bool ChannelAllowed(int type){if(type<0||type>24)return false;switch(type){case 4:case 5:case 6:case 7:case 8:case 9:case 10:case 13:case 14:case 20:case 22:case 23:case 24:return false;default:return true;}}
#ifndef WEAPON116_DB_CORE_TEST
bool Queue(const Message&m){return HeaderValid(m)&&m.operation==kLoad&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueuePrepareAfterInventory(const Message&m){return HeaderValid(m)&&m.operation==kPrepare&&m.phase==kUnclaimed&&
    !m.reservation_token&&ChannelAllowed(m.channel_type)&&ValidPlan(m.plan)&&Send(m,-1);}
bool QueueFinalizeAfterInventory(const Message&m){return HeaderValid(m)&&m.operation==kFinalize&&m.phase==kPrepared&&m.application_started==1&&
    m.state_version==m.reservation_token&&m.expected_version+1==m.reservation_token&&ValidPlan(m.plan)&&Send(m,-1);}
bool QueueCancelExpiredAfterLegacy(const Message&m){return HeaderValid(m)&&m.operation==kCancelExpired&&m.phase==kPrepared&&!m.application_started&&m.reservation_token&&
    m.state_version==m.reservation_token&&m.expected_version<UINT64_MAX&&m.expected_version+1==m.reservation_token&&ValidPlan(m.plan)&&
    m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&ExpiresAt(m.plan)<=std::time(0)&&Send(m,-1);}
bool QueueBeginApplyAfterLegacy(const Message&m){return HeaderValid(m)&&m.operation==kBeginApply&&m.phase==kPrepared&&!m.application_started&&m.reservation_token&&m.state_version==m.reservation_token&&m.expected_version<UINT64_MAX&&m.expected_version+1==m.reservation_token&&ValidPlan(m.plan)&&m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&Send(m,-1);}
bool ValidateFenceEnvelope(const uint8_t*bytes,size_t size){
    if(!bytes||size!=sizeof(Message)+8)return false;int signal=0,uid=0;Message m;
    std::memcpy(&signal,bytes,4);std::memcpy(&uid,bytes+4,4);std::memcpy(&m,bytes+8,sizeof(m));
    if(signal!=kSignal||uid!=m.user_idx||!HeaderValid(m)||m.code!=kOk||!ValidPlan(m.plan))return false;
    if(m.operation==kPrepare)return m.phase==kUnclaimed&&!m.reservation_token&&!m.application_started&&ChannelAllowed(m.channel_type)&&
        m.plan.origin_character==m.character_id&&m.plan.origin_group==m.server_group;
    return (m.operation==kFinalize||m.operation==kCancelExpired||m.operation==kBeginApply)&&m.phase==kPrepared&&
        m.reservation_token&&m.state_version==m.reservation_token&&m.expected_version<UINT64_MAX&&
        m.expected_version+1==m.reservation_token&&ValidPlan(m.plan)&&m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&
        ((m.operation==kFinalize&&m.application_started==1)||(m.operation==kCancelExpired&&!m.application_started&&ExpiresAt(m.plan)<=std::time(0))||(m.operation==kBeginApply&&!m.application_started));
}
bool Database::dispatch(int signal,int uid,Stream*stream){
    if(signal!=kSignal||!stream||!DBDispatcher::dispatch(signal,uid,stream)||stream->length()!=sizeof(Message))return false;
    Message m;std::memcpy(&m,stream->get_buffer(),sizeof(m));if(uid!=m.user_idx||!HeaderValid(m))return false;
    m.code=kDatabaseError;MySQL*d=Db2(m.server_group);bool done=false;
    const int schema=d?SchemaReady(d):-1;
    if(schema==0){m.code=kSchemaUnavailable;done=true;}
    else if(schema==1){if(m.operation==kLoad)done=Load(d,m);else if(m.operation==kPrepare)done=Prepare(d,m);else if(m.operation==kFinalize)done=Finalize(d,m);else if(m.operation==kCancelExpired)done=CancelExpired(d,m);else if(m.operation==kBeginApply)done=BeginApply(d,m);}
    if(!done)m.code=kDatabaseError;
    return Send(m,MsgQueueMgr::DISPATCH_Q);
}
int Reply::dispatch_sig(CUser*u,char*data,int size){
    if(u&&data&&size==sizeof(Message)){Message m;std::memcpy(&m,data,sizeof(m));ninja116_weapon_runtime::OnDatabaseResult(u,m);}
    return 0; // Native Inter boundary: return1 disconnects the client.
}
#endif
}
