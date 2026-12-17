#include "db_event363.h"
#include "common/config.h"
#ifndef EVENT363_DB_CORE_TEST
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
#include <ctime>
#include <sstream>
#include <string>
namespace event363_db {
namespace {
const char*C="taiwan_login.cn12_event363_claim";
const char*S="taiwan_login.cn12_event363_character";
const char*R="taiwan_login.cn12_event363_clear";
std::string N(uint64_t n){std::ostringstream s;s<<n;return s.str();}
uint32_t Now(){
#ifdef EVENT363_DB_CORE_TEST
 return Event363TestNow();
#else
 return static_cast<uint32_t>(std::time(0));
#endif
}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Query(MySQL*d,const std::string&q,int cols){return Sql(d,q)&&d->is_valid_col(cols-1)&&!d->is_valid_col(cols);}
bool Number(MySQL*d,int col,uint64_t max,uint64_t&out){unsigned long long n=0;if(!d->is_valid_data(col)||!d->get_ulonglong(col,n)||n>max)return false;out=n;return true;}
MySQL* Db2(int group){
#ifdef EVENT363_DB_CORE_TEST
 return Event363TestDb(group);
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
std::string Key(const Message&m){return CharacterKey(m)+" AND selector="+N(m.selector)+" AND claim_day="+N(m.claim_day);}
bool Header(const Message&m){return m.magic==kMagic&&m.version==kVersion&&m.campaign_id==kCampaign&&m.user_idx>=0&&m.unique_id&&m.account_id&&m.character_id&&m.session_token&&m.server_group>=0&&m.server_group<18&&m.selector<event363::kGoals;}
int Schema(MySQL*d){
 if(!Query(d,"SELECT TABLE_NAME,ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event363_claim','cn12_event363_character','cn12_event363_clear','cn12_event11_remaining_outbox')",2))return -1;
 if(d->get_n_rows()!=4)return 0;
 for(unsigned i=0;i<4;++i){char engine[16]={};if(!d->fetch()||!d->get_str(1,engine,sizeof(engine)))return -1;if(std::strcmp(engine,"InnoDB"))return 0;}return 1;
}
bool Character(MySQL*d,const Message&m,uint32_t*level){
 uint64_t account=0,job=0,lev=0;const event363::Rule&r=event363_runtime::Config();
 if(!r.valid||!Query(d,"SELECT m_id,job,lev FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+" AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2",3)||d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,account)||!Number(d,1,255,job)||!Number(d,2,255,lev)||account!=m.account_id||job!=r.job||lev<r.minimum)return false;
 if(level)*level=static_cast<uint32_t>(lev);return true;
}
bool Scheduled(MySQL*d,uint32_t captured=0){
 const std::string at=captured?"DATE_ADD('1970-01-01',INTERVAL "+N(captured)+" SECOND)":"UTC_TIMESTAMP()";
 return Query(d,"SELECT 1 FROM d_taiwan.dnf_event_info WHERE event_id=363 AND start_date<>'0000-00-00' AND end_date<>'0000-00-00' AND "+at+">=DATE_SUB(start_date,INTERVAL 8 HOUR) AND "+at+"<DATE_SUB(DATE_ADD(end_date,INTERVAL 1 DAY),INTERVAL 8 HOUR) LIMIT 2",1)&&d->get_n_rows()==1;
}
bool LockCharacter(MySQL*d,const Message&m,Transaction&tx){
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(S)+"(campaign_id,server_group,character_id,account_id) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+" FROM DUAL WHERE "+tx.Guard())||!tx.Same())return false;
 uint64_t account=0;
 return Query(d,"SELECT account_id FROM "+std::string(S)+" WHERE "+CharacterKey(m)+" FOR UPDATE",1)&&d->get_n_rows()==1&&d->fetch()&&Number(d,0,UINT32_MAX,account)&&account==m.account_id&&tx.Same();
}
bool ReadState(MySQL*d,Message&m){
 m.view_day=event363::BusinessDay(Now());m.clears=0;m.claimed_mask=0;m.due_mail_mask=0;std::memset(m.direct_versions,0,sizeof(m.direct_versions));uint64_t count=0;if(!m.view_day)return false;
 if(!Query(d,"SELECT proper_clears FROM "+std::string(S)+" WHERE "+CharacterKey(m),1)||d->get_n_rows()!=1||!d->fetch()||!Number(d,0,255,count))return false;
 m.clears=static_cast<uint32_t>(count);
 if(!Query(d,"SELECT selector,phase,state_version,envelope FROM "+std::string(C)+" WHERE "+CharacterKey(m)+" AND ((selector<5 AND claim_day="+N(m.view_day)+") OR (selector>=5 AND claim_day=0))",4)||d->get_n_rows()>event363::kGoals||d->get_n_rows()<0)return false;
 const int rows=d->get_n_rows();unsigned seen=0;
 struct MailRow{uint32_t selector;event11_remaining_mail::Envelope envelope;};std::vector<MailRow> mails;
 for(int i=0;i<rows;++i){uint64_t selector=0,phase=0,version=0;if(!d->fetch()||!Number(d,0,8,selector)||!Number(d,1,3,phase)||!Number(d,2,UINT64_MAX,version)||(seen&(1u<<selector)))return false;seen|=1u<<selector;
  if(selector<5){m.direct_versions[selector]=version;if(phase==kCommitted||phase==kExpiredConsumed)m.claimed_mask|=1u<<selector;}
  else{MailRow row;row.selector=selector;if(phase!=kPrepared||version!=1||d->get_binary_length(3)!=sizeof(row.envelope)||!d->get_binary(3,&row.envelope,sizeof(row.envelope))||!event11_remaining_mail::Valid(row.envelope)||row.envelope.account!=m.account_id||row.envelope.feature!=363||row.envelope.campaign!=kCampaign||row.envelope.request.server_group!=m.server_group||row.envelope.request.receiver_charac_no!=static_cast<int>(m.character_id)||row.envelope.logical0||row.envelope.logical1!=selector)return false;mails.push_back(row);}
 }
 for(size_t i=0;i<mails.size();++i){bool delivered=false;if(!event11_remaining_mail::Delivered(d,mails[i].envelope,delivered))return false;if(delivered)m.claimed_mask|=1u<<mails[i].selector;}
 const event363::Rule&r=event363_runtime::Config();
 for(unsigned i=5;i<9;++i)if(!(seen&(1u<<i))&&m.clears>=r.threshold[i])m.due_mail_mask|=1u<<i;
 return true;
}
bool MailBatch(MySQL*d,Message&m){std::vector<event11_remaining_mail::Envelope>pending;if(!event11_remaining_mail::Pending(d,363,kCampaign,m.account_id,m.server_group,pending)||pending.size()>2)return false;m.mail_count=static_cast<uint32_t>(pending.size());std::memset(m.mail,0,sizeof(m.mail));for(size_t i=0;i<pending.size();++i)m.mail[i]=pending[i];return true;}
bool ReadClaim(MySQL*d,Message&m){
 if(m.selector>=5||!m.claim_day)return false;
 m.phase=kUnclaimed;m.state_version=m.expected_version=m.reservation_token=0;m.application_started=0;std::memset(&m.plan,0,sizeof(m.plan));
 if(!Query(d,"SELECT state_version,reservation_token,phase,plan,application_started FROM "+std::string(C)+" WHERE "+Key(m),5))return false;
 if(d->get_n_rows()==0)return true;uint64_t phase=0;
 uint64_t started=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT64_MAX,m.state_version)||!Number(d,1,UINT64_MAX,m.reservation_token)||!Number(d,2,3,phase)||!Number(d,4,1,started))return false;
 m.phase=static_cast<uint32_t>(phase);m.application_started=started;if(!phase)return !m.reservation_token&&!m.application_started;
 if(!m.reservation_token||m.reservation_token==UINT64_MAX||(phase==kPrepared?m.state_version!=m.reservation_token:m.state_version!=m.reservation_token+1)||d->get_binary_length(3)!=sizeof(Plan)||!d->get_binary(3,&m.plan,sizeof(Plan))||!ValidPlan(m.plan))return false;
 m.expected_version=m.reservation_token-1;
 return (phase!=kCommitted||m.application_started)&&m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&m.plan.selector==m.selector&&m.plan.day==m.claim_day;
}
bool PendingSelector(MySQL*d,const Message&m,uint32_t*selector,uint32_t*day,bool*present){
 if(!Query(d,"SELECT selector,claim_day FROM "+std::string(C)+" WHERE "+CharacterKey(m)+" AND selector<5 AND phase=1 LIMIT 2",2)||d->get_n_rows()>1||d->get_n_rows()<0)return false;
 *present=d->get_n_rows()!=0;if(!*present)return true;uint64_t n=0;
 uint64_t value=0;if(!d->fetch()||!Number(d,0,4,n)||!Number(d,1,UINT32_MAX,value)||!value)return false;*selector=static_cast<uint32_t>(n);*day=static_cast<uint32_t>(value);return true;
}
bool Persisted(const Plan&p,bool after){return inventory_mutation_barrier::HasExactPersistedInventoryImageAndEventCoin(p.origin_group,p.origin_character,after?p.after_sha:p.before_sha,p.event_coin);}
bool Finalize(MySQL*d,Message&m){
 const Message request=m;Transaction tx(d);
 if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadClaim(d,m)||!tx.Same())return false;
 if((m.phase!=kPrepared&&m.phase!=kCommitted)||!m.application_started||request.application_started!=1||request.reservation_token!=m.reservation_token||request.state_version!=m.reservation_token||request.expected_version!=m.expected_version||std::memcmp(&request.plan,&m.plan,sizeof(Plan))){m.code=kConflict;return true;}
 if(m.phase==kCommitted){if(!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;m.code=kOk;return true;}
 if(!Persisted(m.plan,true)){m.code=kPending;return true;}
 if(m.state_version==UINT64_MAX||!Sql(d,"UPDATE "+std::string(C)+" SET phase=2,state_version=state_version+1 WHERE "+Key(m)+" AND phase=1 AND state_version="+N(m.state_version)+" AND reservation_token="+N(m.reservation_token)+" AND application_started=1 AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;
 m.phase=kCommitted;++m.state_version;m.code=kOk;return true;
}
bool Load(MySQL*d,Message&m){
 if(!Character(d,m,0)){m.code=kUnavailable;return true;}
 bool pending=false;Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadState(d,m)||!PendingSelector(d,m,&m.selector,&m.claim_day,&pending)||!tx.Same())return false;
 if(pending){if(!ReadClaim(d,m)||m.phase!=kPrepared||!tx.Commit())return false;
  if(ExpiresAt(m.plan)<=Now()){if(!MailBatch(d,m))return false;m.code=kOk;return true;}
  if(Persisted(m.plan,true)){if(!m.application_started){m.code=kConflict;return true;}return Finalize(d,m);}
  if(!Persisted(m.plan,false)){m.code=kConflict;return true;}
 }else{m.phase=kUnclaimed;m.state_version=m.expected_version=m.reservation_token=0;m.application_started=0;std::memset(&m.plan,0,sizeof(m.plan));if(!tx.Commit())return false;}
 if(!MailBatch(d,m))return false;m.code=kOk;return true;
}
bool Prepare(MySQL*d,Message&m){
 const Message request=m;uint32_t level=0;
 if(m.selector>=5||m.claim_day!=event363::BusinessDay(Now())||request.plan.day!=m.claim_day||!ValidPlan(request.plan)||ExpiresAt(request.plan)<=Now()||request.plan.origin_group!=m.server_group||request.plan.origin_character!=m.character_id||request.plan.selector!=m.selector||!Scheduled(d)||!Character(d,m,&level)){m.code=kUnavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadState(d,m)||!tx.Same())return false;
 bool pending=false;uint32_t selector=0,day=0;if(!PendingSelector(d,m,&selector,&day,&pending)||!tx.Same())return false;
 if(pending){m.code=kPending;return true;}
 if(!event363::Eligible(event363_runtime::Config(),m.selector,5,level,m.clears,m.claimed_mask)){m.code=kUnavailable;return true;}
 if(!ReadClaim(d,m)||!tx.Same())return false;
 if(m.phase!=kUnclaimed){m.code=kUnavailable;return true;}
 if(m.state_version!=request.expected_version||m.state_version>UINT64_MAX-2||!Persisted(request.plan,false)){m.code=kConflict;return true;}
 char*blob=d->blob_to_str(0,const_cast<Plan*>(&request.plan),sizeof(Plan));if(!blob)return false;
 const std::string bytes=blob;
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(C)+"(campaign_id,server_group,character_id,account_id,selector,claim_day) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+","+N(m.selector)+","+N(m.claim_day)+" FROM DUAL WHERE "+tx.Guard())||!tx.Same())return false;
 const uint64_t token=m.state_version+1;
 if(!Sql(d,"UPDATE "+std::string(C)+" SET state_version="+N(token)+",reservation_token="+N(token)+",phase=1,application_started=0,plan='"+bytes+"' WHERE "+Key(m)+" AND phase=0 AND state_version="+N(m.state_version)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||!tx.Commit())return false;
 m.plan=request.plan;m.phase=kPrepared;m.state_version=m.reservation_token=token;m.expected_version=request.expected_version;m.application_started=0;m.code=kOk;return true;
}
bool Clear(MySQL*d,Message&m){
 if(!m.run_key||!m.utc_time||!Scheduled(d,m.utc_time)||!Character(d,m,0)){m.code=kUnavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx))return false;
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(R)+"(campaign_id,server_group,character_id,run_key) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.run_key)+" FROM DUAL WHERE "+tx.Guard()))return false;
 const uint64_t changed=d->getAffectedRowCount();if(changed>1||!tx.Same())return false;
 if(changed&&!Sql(d,"UPDATE "+std::string(S)+" SET proper_clears=LEAST(255,proper_clears+1) WHERE "+CharacterKey(m)+" AND "+tx.Guard()))return false;
 if(!tx.Same()||!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;m.code=kOk;return true;
}
bool BeginApply(MySQL*d,Message&m){
 const Message request=m;Transaction tx(d);if(!ValidPlan(request.plan)||ExpiresAt(request.plan)<=Now()){m.code=kUnavailable;return true;}
 if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadClaim(d,m)||!tx.Same())return false;
 if(m.phase!=kPrepared||request.reservation_token!=m.reservation_token||request.state_version!=m.state_version||request.expected_version!=m.expected_version||std::memcmp(&request.plan,&m.plan,sizeof(Plan))){m.code=kConflict;return true;}
 if(m.application_started){if(!tx.Commit())return false;m.code=kOk;return true;}
 if(!Persisted(m.plan,false)||Persisted(m.plan,true)){m.code=kConflict;return true;}
 if(!Sql(d,"UPDATE "+std::string(C)+" SET application_started=1 WHERE "+Key(m)+" AND phase=1 AND application_started=0 AND state_version="+N(m.state_version)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
 m.application_started=1;m.code=kOk;return true;
}
bool CancelExpired(MySQL*d,Message&m){
 const Message request=m;Transaction tx(d);if(!ValidPlan(request.plan)||!request.reservation_token||request.state_version==UINT64_MAX||request.state_version!=request.reservation_token||request.expected_version+1!=request.reservation_token||ExpiresAt(request.plan)>Now()){m.code=kUnavailable;return true;}
 if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadClaim(d,m)||!tx.Same())return false;
 if((m.phase==kUnclaimed||m.phase==kExpiredConsumed)&&m.state_version==request.state_version+1){if(!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;m.code=kOk;return true;}
 if(m.phase!=kPrepared||m.state_version==UINT64_MAX||request.reservation_token!=m.reservation_token||request.state_version!=m.state_version||request.application_started!=m.application_started||std::memcmp(&request.plan,&m.plan,sizeof(Plan))){m.code=kConflict;return true;}
 // Native expiry clears an equipment slot but may retain its GUID; other
 // timed slots may expire too. Never restore old full-inventory bytes. Only
 // a positively unchanged, unadmitted preimage refunds the historical claim.
 // Every other expired disposition closes without item mutation or refund.
 const bool used=m.application_started!=0||Persisted(m.plan,true)||!Persisted(m.plan,false);
 const std::string update=used?"phase=3,state_version=state_version+1":"phase=0,state_version=state_version+1,reservation_token=0,application_started=0,plan=NULL";
 if(!Sql(d,"UPDATE "+std::string(C)+" SET "+update+" WHERE "+Key(m)+" AND phase=1 AND state_version="+N(m.state_version)+" AND application_started="+N(m.application_started)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||!ReadClaim(d,m)||!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;
 m.code=kOk;return true;
}
bool ReserveMail(MySQL*d,Message&m){
 const auto&e=m.envelope;const auto&r=event363_runtime::Config();
 if(m.selector<5||m.selector>=9||m.claim_day||!event11_remaining_mail::Valid(e)||e.feature!=363||e.campaign!=kCampaign||e.account!=m.account_id||e.request.server_group!=m.server_group||e.request.receiver_charac_no!=static_cast<int>(m.character_id)||e.logical0||e.logical1!=m.selector||e.request.item_id!=static_cast<int>(r.item[m.selector])||e.request.add_info!=1||!Character(d,m,0)){m.code=kUnavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!LockCharacter(d,m,tx)||!ReadState(d,m)||!tx.Same())return false;
 if(!(m.due_mail_mask&(1u<<m.selector))){if(!MailBatch(d,m)||!tx.Commit())return false;m.code=kOk;return true;}
 if(!event11_remaining_mail::Reserve(d,e,tx.id,true)||!tx.Same())return false;
 char*blob=d->blob_to_str(0,const_cast<event11_remaining_mail::Envelope*>(&e),sizeof(e));if(!blob)return false;
 if(!Sql(d,"INSERT INTO "+std::string(C)+"(campaign_id,server_group,character_id,account_id,selector,claim_day,state_version,reservation_token,phase,envelope) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+","+N(m.selector)+",0,1,1,1,'"+blob+"' FROM DUAL WHERE "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||!ReadState(d,m)||!MailBatch(d,m)||!tx.Commit())return false;
 m.code=kOk;return true;
}
#ifndef EVENT363_DB_CORE_TEST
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
 const event363::Rule&r=event363_runtime::Config();if(!r.valid||p.selector>=5||!p.day||p.origin_group<0||p.origin_group>=18||!p.origin_character||p.reserved||p.slot>=oldsrv::config::kMainInventoryPrimaryItemCount)return false;
 int32_t a=0,b=0,n=0,v=0;std::memcpy(&a,p.before_item+2,4);std::memcpy(&b,p.after_item+2,4);std::memcpy(&n,p.before_item+7,4);std::memcpy(&v,p.after_item+7,4);
 const auto&item=event363_runtime::ItemConfig(p.selector);
 if(b!=static_cast<int32_t>(r.item[p.selector])||item.period<0||item.period>365)return false;
 if(item.stackable){if(n<0||n==INT32_MAX||v!=n+1)return false;if(a==0){if(n||v!=1)return false;}else if(item.period||a!=b||std::memcmp(p.before_item,p.after_item,7)||std::memcmp(p.before_item+11,p.after_item+11,50))return false;}
 else if(a||n)return false;
 if(item.period&&(ExpiresAt(p)<=1151683200LL||ExpiresAt(p)>INT32_MAX))return false;
 if(!std::memcmp(p.before_sha,p.after_sha,32))return false;Plan copy=p;return HashPlan(copy)&&!std::memcmp(copy.plan_sha,p.plan_sha,32);
}
int64_t ExpiresAt(const Plan&p){if(p.selector>=5)return 0;if(!event363_runtime::ItemConfig(p.selector).period)return INT64_MAX;uint16_t day=0;std::memcpy(&day,p.after_item+11,2);return 1151683200LL+static_cast<int64_t>(day)*86400LL;}
#ifndef EVENT363_DB_CORE_TEST
bool Queue(const Message&m){return Header(m)&&(m.operation==kLoad||m.operation==kClear||m.operation==kReserveMail)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool ValidateFenceEnvelope(const uint8_t*b,size_t n){
 if(!b||n!=sizeof(Message)+8)return false;int signal=0,uid=0;Message m;std::memcpy(&signal,b,4);std::memcpy(&uid,b+4,4);std::memcpy(&m,b+8,sizeof(m));
 if(signal!=kSignal||uid!=m.user_idx||!Header(m)||m.code!=kOk||!ValidPlan(m.plan)||m.plan.selector!=m.selector||m.plan.day!=m.claim_day||m.plan.origin_group!=m.server_group||m.plan.origin_character!=m.character_id)return false;
 if(m.operation==kPrepare)return m.phase==kUnclaimed&&!m.reservation_token&&!m.application_started;
 if(m.phase!=kPrepared||!m.reservation_token||m.state_version!=m.reservation_token||m.expected_version==UINT64_MAX||m.expected_version+1!=m.reservation_token)return false;
 return (m.operation==kFinalize&&m.application_started==1)||(m.operation==kBeginApply&&m.application_started<=1)||(m.operation==kCancelExpired&&m.application_started<=1&&ExpiresAt(m.plan)<=Now());
}
bool QueueFenced(const Message&m){uint8_t bytes[sizeof(Message)+8];const int signal=kSignal;std::memcpy(bytes,&signal,4);std::memcpy(bytes+4,&m.user_idx,4);std::memcpy(bytes+8,&m,sizeof(m));return ValidateFenceEnvelope(bytes,sizeof(bytes))&&Send(m,-1);}
bool Database::dispatch(int signal,int uid,Stream*stream){
 if(signal!=kSignal||!stream||!DBDispatcher::dispatch(signal,uid,stream)||stream->length()!=sizeof(Message))return false;
 Message m;std::memcpy(&m,stream->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
 m.code=kDatabaseError;MySQL*d=Db2(m.server_group);bool done=false;const int schema=d?Schema(d):-1;
 if(schema==0){m.code=kSchemaUnavailable;done=true;}else if(schema==1){switch(m.operation){case kLoad:done=Load(d,m);break;case kPrepare:done=Prepare(d,m);break;case kFinalize:done=Finalize(d,m);break;case kClear:done=Clear(d,m);break;case kBeginApply:done=BeginApply(d,m);break;case kCancelExpired:done=CancelExpired(d,m);break;case kReserveMail:done=ReserveMail(d,m);break;}}
 if(!done)m.code=kDatabaseError;return Send(m,MsgQueueMgr::DISPATCH_Q);
}
int Reply::dispatch_sig(CUser*u,char*b,int n){if(b&&n==sizeof(Message)){Message m;std::memcpy(&m,b,n);event363_runtime::OnDatabaseResult(u,m);}return 0;}
#endif
}
