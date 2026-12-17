#include "db_event433.h"
#include "common/config.h"
#ifndef EVENT433_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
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
#include <sstream>
#include <string>
namespace event433_db {
namespace {
const char*C="taiwan_login.cn12_event433_claim";
const char*S="taiwan_login.cn12_event433_character";
const char*R="taiwan_login.cn12_event433_clear";
std::string N(uint64_t n){std::ostringstream s;s<<n;return s.str();}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Query(MySQL*d,const std::string&q,int cols){return Sql(d,q)&&d->is_valid_col(cols-1)&&!d->is_valid_col(cols);}
bool Number(MySQL*d,int col,uint64_t max,uint64_t&out){unsigned long long n=0;if(!d->is_valid_data(col)||!d->get_ulonglong(col,n)||n>max)return false;out=n;return true;}
MySQL* Db2(int group){
#ifdef EVENT433_DB_CORE_TEST
 return Event433TestDb(group);
#else
 return GlobalData::s_db_mgr&&group>=0&&group<18?GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(group)):0;
#endif
}
struct Transaction {
 MySQL*d;unsigned id;bool active;
 explicit Transaction(MySQL*x):d(x),id(0),active(false){}
 bool Id(unsigned&out){unsigned ac=0;return Query(d,"SELECT CONNECTION_ID(),@@autocommit",2)&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,out)&&out&&d->get_uint(1,ac)&&ac==1;}
 bool Same(){unsigned now=0;return id&&Id(now)&&id==now;}
 bool Begin(){if(!Id(id))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
 std::string Guard()const{return "CONNECTION_ID()="+N(id);}
 bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
 ~Transaction(){if(active&&(!Same()||!Sql(d,"ROLLBACK")))d->reset_connection_redacted();}
};
std::string CharacterKey(const Message&m){return "campaign_id="+N(kCampaign)+" AND server_group="+N(m.server_group)+" AND character_id="+N(m.character_id)+" AND account_id="+N(m.account_id);}
std::string Key(const Message&m){return CharacterKey(m)+" AND selector="+N(m.selector);}
bool Header(const Message&m){return m.magic==kMagic&&m.version==kVersion&&m.campaign_id==kCampaign&&m.user_idx>=0&&m.unique_id&&m.account_id&&m.character_id&&m.session_token&&m.server_group>=0&&m.server_group<18&&m.selector<event433::kGoals;}
int Schema(MySQL*d){
 if(!Query(d,"SELECT TABLE_NAME,ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event433_claim','cn12_event433_character','cn12_event433_clear')",2))return -1;
 if(d->get_n_rows()!=3)return 0;
 for(unsigned i=0;i<3;++i){char engine[16]={};if(!d->fetch()||!d->get_str(1,engine,sizeof(engine)))return -1;if(std::strcmp(engine,"InnoDB"))return 0;}return 1;
}
bool Character(MySQL*d,const Message&m,uint32_t*level){
 uint64_t account=0,job=0,lev=0;const event433::Rule&r=event433_runtime::Config();
 if(!r.valid||!Query(d,"SELECT m_id,job,lev FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+" AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2",3)||d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,account)||!Number(d,1,255,job)||!Number(d,2,255,lev)||account!=m.account_id||job!=r.job||lev<r.minimum)return false;
 if(level)*level=static_cast<uint32_t>(lev);return true;
}
bool Scheduled(MySQL*d,uint32_t captured=0){
 const std::string at=captured?"DATE_ADD('1970-01-01',INTERVAL "+N(captured)+" SECOND)":"UTC_TIMESTAMP()";
 return Query(d,"SELECT 1 FROM d_taiwan.dnf_event_info WHERE event_id=433 AND start_date<>'0000-00-00' AND end_date<>'0000-00-00' AND "+at+">=DATE_SUB(start_date,INTERVAL 8 HOUR) AND "+at+"<DATE_SUB(DATE_ADD(end_date,INTERVAL 1 DAY),INTERVAL 8 HOUR) LIMIT 2",1)&&d->get_n_rows()==1;
}
bool LockCharacter(MySQL*d,const Message&m,Transaction&tx){
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(S)+"(campaign_id,server_group,character_id,account_id) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+" FROM DUAL WHERE "+tx.Guard())||!tx.Same())return false;
 uint64_t account=0;
 return Query(d,"SELECT account_id FROM "+std::string(S)+" WHERE "+CharacterKey(m)+" FOR UPDATE",1)&&d->get_n_rows()==1&&d->fetch()&&Number(d,0,UINT32_MAX,account)&&account==m.account_id&&tx.Same();
}
bool ReadState(MySQL*d,Message&m){
 m.clears=0;m.claimed_mask=0;uint64_t count=0;
 if(!Query(d,"SELECT proper_clears FROM "+std::string(S)+" WHERE "+CharacterKey(m),1)||d->get_n_rows()!=1||!d->fetch()||!Number(d,0,32767,count))return false;
 m.clears=static_cast<uint32_t>(count);
 if(!Query(d,"SELECT selector,phase FROM "+std::string(C)+" WHERE "+CharacterKey(m),2)||d->get_n_rows()>event433::kGoals||d->get_n_rows()<0)return false;
 const int rows=d->get_n_rows();unsigned seen=0;
 for(int i=0;i<rows;++i){uint64_t selector=0,phase=0;if(!d->fetch()||!Number(d,0,14,selector)||!Number(d,1,2,phase)||(seen&(1u<<selector)))return false;seen|=1u<<selector;if(phase==kCommitted)m.claimed_mask|=1u<<selector;}
 return true;
}
bool ReadClaim(MySQL*d,Message&m){
 m.phase=kUnclaimed;m.state_version=m.expected_version=m.reservation_token=0;std::memset(&m.plan,0,sizeof(m.plan));
 if(!Query(d,"SELECT state_version,reservation_token,phase,plan FROM "+std::string(C)+" WHERE "+Key(m),4))return false;
 if(d->get_n_rows()==0)return true;uint64_t phase=0;
 if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT64_MAX,m.state_version)||!Number(d,1,UINT64_MAX,m.reservation_token)||!Number(d,2,2,phase))return false;
 m.phase=static_cast<uint32_t>(phase);if(!phase)return !m.state_version&&!m.reservation_token;
 if(m.reservation_token!=1||m.state_version!=(phase==kPrepared?1u:2u)||d->get_binary_length(3)!=sizeof(Plan)||!d->get_binary(3,&m.plan,sizeof(Plan))||!ValidPlan(m.plan))return false;
 return m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&m.plan.selector==m.selector;
}
bool PendingSelector(MySQL*d,const Message&m,uint32_t*selector,bool*present){
 if(!Query(d,"SELECT selector FROM "+std::string(C)+" WHERE "+CharacterKey(m)+" AND phase=1 LIMIT 2",1)||d->get_n_rows()>1||d->get_n_rows()<0)return false;
 *present=d->get_n_rows()!=0;if(!*present)return true;uint64_t n=0;
 if(!d->fetch()||!Number(d,0,14,n))return false;*selector=static_cast<uint32_t>(n);return true;
}
bool Persisted(const Plan&p,bool after){return inventory_mutation_barrier::HasExactPersistedInventoryImageAndEventCoin(p.origin_group,p.origin_character,after?p.after_sha:p.before_sha,p.event_coin);}
bool Finalize(MySQL*d,Message&m){
 const Message request=m;Transaction tx(d);
 if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadClaim(d,m)||!tx.Same())return false;
 if(m.phase==kUnclaimed||request.reservation_token!=1||request.state_version!=1||request.expected_version||std::memcmp(&request.plan,&m.plan,sizeof(Plan))){m.code=kConflict;return true;}
 if(m.phase==kCommitted){if(!ReadState(d,m)||!tx.Commit())return false;m.code=kOk;return true;}
 if(!Persisted(m.plan,true)){m.code=kPending;return true;}
 if(!Sql(d,"UPDATE "+std::string(C)+" SET phase=2,state_version=2 WHERE "+Key(m)+" AND phase=1 AND state_version=1 AND reservation_token=1 AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||!ReadState(d,m)||!tx.Commit())return false;
 m.phase=kCommitted;m.state_version=2;m.code=kOk;return true;
}
bool Load(MySQL*d,Message&m){
 if(!Character(d,m,0)){m.code=kUnavailable;return true;}
 bool pending=false;Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadState(d,m)||!PendingSelector(d,m,&m.selector,&pending)||!tx.Same())return false;
 if(pending){if(!ReadClaim(d,m)||m.phase!=kPrepared||!tx.Commit())return false;
  if(Persisted(m.plan,true))return Finalize(d,m);
  if(!Persisted(m.plan,false)){m.code=kConflict;return true;}
 }else{m.phase=kUnclaimed;m.state_version=m.expected_version=m.reservation_token=0;std::memset(&m.plan,0,sizeof(m.plan));if(!tx.Commit())return false;}
 m.code=kOk;return true;
}
bool Prepare(MySQL*d,Message&m){
 const Message request=m;uint32_t level=0;
 if(!ValidPlan(request.plan)||request.plan.origin_group!=m.server_group||request.plan.origin_character!=m.character_id||request.plan.selector!=m.selector||!Scheduled(d)||!Character(d,m,&level)){m.code=kUnavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadState(d,m)||!tx.Same())return false;
 bool pending=false;uint32_t selector=0;if(!PendingSelector(d,m,&selector,&pending)||!tx.Same())return false;
 if(pending){m.code=kPending;return true;}
 if(!event433::Eligible(event433_runtime::Config(),m.selector,4,level,m.clears,m.claimed_mask)){m.code=kUnavailable;return true;}
 if(request.expected_version||!Persisted(request.plan,false)){m.code=kConflict;return true;}
 char*blob=d->blob_to_str(0,const_cast<Plan*>(&request.plan),sizeof(Plan));if(!blob)return false;
 const std::string query="INSERT INTO "+std::string(C)+"(campaign_id,server_group,character_id,account_id,selector,state_version,reservation_token,phase,plan) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+","+N(m.selector)+",1,1,1,'"+blob+"' FROM DUAL WHERE "+tx.Guard();
 if(!Sql(d,query)||d->getAffectedRowCount()!=1||!tx.Commit())return false;
 m.plan=request.plan;m.phase=kPrepared;m.state_version=m.reservation_token=1;m.expected_version=0;m.code=kOk;return true;
}
bool Clear(MySQL*d,Message&m){
 if(!m.run_key||!m.utc_time||!Scheduled(d,m.utc_time)||!Character(d,m,0)){m.code=kUnavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx))return false;
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(R)+"(campaign_id,server_group,character_id,run_key) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.run_key)+" FROM DUAL WHERE "+tx.Guard()))return false;
 const uint64_t changed=d->getAffectedRowCount();if(changed>1||!tx.Same())return false;
 if(changed&&!Sql(d,"UPDATE "+std::string(S)+" SET proper_clears=LEAST(32767,proper_clears+1) WHERE "+CharacterKey(m)+" AND "+tx.Guard()))return false;
 if(!tx.Same()||!ReadState(d,m)||!tx.Commit())return false;m.code=kOk;return true;
}
#ifndef EVENT433_DB_CORE_TEST
bool Send(const Message&m,int queue){StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;
 // Clear acknowledgements must drain durable intents even after logout.
 const int dispatch_user=(queue==MsgQueueMgr::DISPATCH_Q&&m.operation==kClear)?-1:m.user_idx;
 CStreamGuard g(s,true);*g<<static_cast<int>(kSignal);*g<<dispatch_user;Message*out=reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;
 return queue==-1?legacy_feature_fence::QueueAfterLegacy(static_cast<legacy_feature_fence::FenceKind>(kFenceKind),g):q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),g)==1;
}
#endif
}
bool HashPlan(Plan&p){CNChecksumSha256 h;return h.MakeChecksumFromMemory(reinterpret_cast<const unsigned char*>(&p),offsetof(Plan,plan_sha),p.plan_sha,32)==CHECKSUM_RESULT_OK;}
bool ValidPlan(const Plan&p){
 const event433::Rule&r=event433_runtime::Config();if(!r.valid||p.selector>=event433::kGoals||p.origin_group<0||p.origin_group>=18||!p.origin_character||p.reserved||p.slot>=oldsrv::config::kMainInventoryPrimaryItemCount)return false;
 int32_t a=0,b=0,n=0,v=0;std::memcpy(&a,p.before_item+2,4);std::memcpy(&b,p.after_item+2,4);std::memcpy(&n,p.before_item+7,4);std::memcpy(&v,p.after_item+7,4);
 if(b!=static_cast<int32_t>(r.goals[p.selector].item)||n<0||n==INT32_MAX||v!=n+1)return false;
 if(a==0){if(n||v!=1)return false;}else if(a!=b||std::memcmp(p.before_item,p.after_item,7)||std::memcmp(p.before_item+11,p.after_item+11,50))return false;
 if(!std::memcmp(p.before_sha,p.after_sha,32))return false;Plan copy=p;return HashPlan(copy)&&!std::memcmp(copy.plan_sha,p.plan_sha,32);
}
#ifndef EVENT433_DB_CORE_TEST
bool Queue(const Message&m){return Header(m)&&(m.operation==kLoad||m.operation==kClear)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueuePrepareAfterInventory(const Message&m){return Header(m)&&m.operation==kPrepare&&m.phase==kUnclaimed&&!m.expected_version&&!m.reservation_token&&ValidPlan(m.plan)&&Send(m,-1);}
bool QueueFinalizeAfterInventory(const Message&m){return Header(m)&&m.operation==kFinalize&&m.phase==kPrepared&&m.state_version==1&&m.reservation_token==1&&!m.expected_version&&ValidPlan(m.plan)&&Send(m,-1);}
bool ValidateFenceEnvelope(const uint8_t*b,size_t n){
 if(!b||n!=sizeof(Message)+8)return false;int signal=0,uid=0;Message m;std::memcpy(&signal,b,4);std::memcpy(&uid,b+4,4);std::memcpy(&m,b+8,sizeof(m));
 if(signal!=kSignal||uid!=m.user_idx||!Header(m)||m.code!=kOk||!ValidPlan(m.plan)||m.plan.selector!=m.selector||m.plan.origin_group!=m.server_group||m.plan.origin_character!=m.character_id)return false;
 return m.operation==kPrepare?m.phase==kUnclaimed&&!m.expected_version&&!m.reservation_token:m.operation==kFinalize&&m.phase==kPrepared&&m.state_version==1&&m.reservation_token==1&&!m.expected_version;
}
bool Database::dispatch(int signal,int uid,Stream*stream){
 if(signal!=kSignal||!stream||!DBDispatcher::dispatch(signal,uid,stream)||stream->length()!=sizeof(Message))return false;
 Message m;std::memcpy(&m,stream->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
 m.code=kDatabaseError;MySQL*d=Db2(m.server_group);bool done=false;const int schema=d?Schema(d):-1;
 if(schema==0){m.code=kSchemaUnavailable;done=true;}else if(schema==1){switch(m.operation){case kLoad:done=Load(d,m);break;case kPrepare:done=Prepare(d,m);break;case kFinalize:done=Finalize(d,m);break;case kClear:done=Clear(d,m);break;}}
 if(!done)m.code=kDatabaseError;return Send(m,MsgQueueMgr::DISPATCH_Q);
}
int Reply::dispatch_sig(CUser*u,char*b,int n){if(b&&n==sizeof(Message)){Message m;std::memcpy(&m,b,n);event433_runtime::OnDatabaseResult(u,m);}return 0;}
#endif
}
