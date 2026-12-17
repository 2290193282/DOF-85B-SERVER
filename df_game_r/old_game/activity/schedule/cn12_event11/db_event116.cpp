#include "db_event116.h"
#include "event116_runtime.h"
#ifndef EVENT116_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#endif
#include <cstring>
#include <sstream>
#include <string>
namespace event116_db {
namespace {
const char*T="taiwan_login.cn12_event116_target";
const char*C="taiwan_login.cn12_event116_claim";
std::string N(uint64_t v){std::ostringstream o;o<<v;return o.str();}
bool Sql(MySQL*d,const std::string&q){return d&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
MySQL* DatabaseAt(int group,bool receipt){
#ifdef EVENT116_DB_CORE_TEST
 return Event116TestDb(group,receipt);
#else
 return GlobalData::s_db_mgr&&group>=0&&group<18?GlobalData::s_db_mgr->GetDBHandleExact(receipt?DB_HANDLE_FEATURE_DB3:DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(group)):0;
#endif
}
bool ReadU64(MySQL*d,int col,uint64_t&v){unsigned long long x=0;if(!d->get_ulonglong(col,x))return false;v=x;return true;}
struct Transaction {
 MySQL*d;unsigned id;bool active;explicit Transaction(MySQL*x):d(x),id(0),active(false){}
 bool Read(unsigned&v){unsigned ac=0;return Sql(d,"SELECT CONNECTION_ID(),@@autocommit")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,v)&&v&&d->get_uint(1,ac)&&ac==1;}
 bool Same(){unsigned v=0;return id&&Read(v)&&v==id;}
 bool Begin(){if(!Read(id))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
 std::string Guard()const{return "CONNECTION_ID()="+N(id);}
 bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
 ~Transaction(){if(active&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
};
bool Header(const Message&m){return m.magic==kMagic&&m.version==kVersion&&m.campaign==event116::kCampaign&&m.account_id&&m.unique_id&&m.session_token&&m.request_token&&m.user_idx>=0&&m.server_group>=0&&m.server_group<18;}
std::string Account(const Message&m){return "campaign_id="+N(m.campaign)+" AND account_id="+N(m.account_id);}
std::string Key(const event116::ClaimKey&k){return "campaign_id="+N(k.campaign)+" AND account_id="+N(k.account)+" AND kind="+N(k.kind)+" AND scope_group="+N(k.scope_group)+" AND scope_character="+N(k.scope_character)+" AND milestone="+N(k.level);}
std::string Hex(const uint8_t*p,size_t n){static const char h[]="0123456789abcdef";std::string s;s.reserve(n*2+3);s="X'";for(size_t i=0;i<n;++i){s+=h[p[i]>>4];s+=h[p[i]&15];}s+="'";return s;}


bool Scheduled(MySQL* d) {
  // Operator-managed dates are Beijing calendar dates; end_date is inclusive.
  return Sql(d,
             "SELECT 1 FROM d_taiwan.dnf_event_info "
             "WHERE event_id=116 AND start_date<>'0000-00-00' "
             "AND end_date<>'0000-00-00' "
             "AND UTC_TIMESTAMP()>=DATE_SUB(start_date,INTERVAL 8 HOUR) "
             "AND UTC_TIMESTAMP()<DATE_SUB(DATE_ADD(end_date,INTERVAL 1 DAY),"
             "INTERVAL 8 HOUR) LIMIT 2") &&
         d->get_n_rows() == 1;
}


// Distinguish a missing/nontransactional schema from a temporary SQL failure.
// The former closes this feature until restart; it must not poll every login.
int SchemaReady(MySQL*d){unsigned n=0;if(!Sql(d,"SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event116_target','cn12_event116_claim') AND ENGINE='InnoDB'")||d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,n))return -1;return n==2?1:0;}
bool Character(MySQL*d,const Message&m,bool ninja,uint32_t minimum){
 if(!event116_runtime::NormalOnlyServer())return false;
 const std::string char_where=m.character_id?"charac_no="+N(m.character_id)+" AND ":"";
 // These are authoritative DB charac_info fields, not request-supplied level,
 // class, or creation timestamp. Datetime comparison is the preserved CN PVF
 // wall clock; no MySQL/session Unix conversion can move the cutoff.
 return Sql(d,"SELECT charac_no FROM charac_info WHERE cn12_creation_ready=1 AND "+char_where+"m_id="+N(m.account_id)+" AND delete_flag=0 AND job=6 AND create_time>='2014-11-24 21:30:00'"+
  (ninja?" AND (grow_type & 15)=3":"")+" AND lev>="+N(minimum)+" LIMIT 1")&&d->get_n_rows()==1;
}
bool ReadTarget(MySQL*d,Message&m){m.target=0;return Sql(d,"SELECT target_level FROM "+std::string(T)+" WHERE "+Account(m)+" LIMIT 2")&&
 (d->get_n_rows()==0||(d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,m.target)&&event116::TargetAllowed(event116_runtime::Config(),m.target)));}
bool ReadPlan(MySQL*d,const event116::ClaimKey&key,Message&m,bool lock){
 if(!Sql(d,"SELECT phase,state_version,plan FROM "+std::string(C)+" WHERE "+Key(key)+(lock?" FOR UPDATE":" LIMIT 2")))return false;
 m.phase=Absent;m.state_version=0;std::memset(&m.plan,0,sizeof(m.plan));if(d->get_n_rows()==0)return true;
 if(d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,m.phase)||!ReadU64(d,1,m.state_version)||
   d->get_binary_length(2)!=sizeof(Plan)||!d->get_binary(2,&m.plan,sizeof(Plan))||!ValidPlan(m.plan)||!event116::SameKey(key,m.plan.key))return false;
 return (m.phase==Prepared&&m.state_version==1)||(m.phase==Delivered&&m.state_version==2);
}
bool Receipt(const Plan&p){
 MySQL*d=DatabaseAt(p.owner_group,true);unsigned item=0;uint8_t sha[32]={};
 return Sql(d,"SELECT reward_item_id,payload_sha256 FROM decide_levelup_mail_delivery_0828 WHERE receiver_charac_no="+N(p.owner_character)+" AND delivery_token="+Hex(p.delivery_token,16)+" LIMIT 2")&&
 d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,item)&&item==p.request.item_id&&d->get_binary_length(1)==32&&d->get_binary(1,sha,32)&&!std::memcmp(sha,p.payload_sha,32);
}
bool ConfirmPlan(MySQL*d,Message&m){
 const Message requested=m;if(requested.phase!=Prepared||requested.state_version!=1||!ValidPlan(requested.plan)||
   requested.plan.key.account!=requested.account_id||requested.plan.owner_character!=requested.character_id||
   requested.plan.owner_group!=requested.server_group){m.code=Unavailable;return true;}
 Transaction tx(d);if(!tx.Begin()||!ReadPlan(d,requested.plan.key,m,true)||!tx.Same())return false;
 if(!m.phase||std::memcmp(&m.plan,&requested.plan,sizeof(Plan))){m.code=Unavailable;return true;}
 if(m.phase==Delivered){if(!tx.Commit())return false;m.code=Ok;return true;}
 if(!Receipt(m.plan)){m.code=Pending;return true;}
 if(!Sql(d,"UPDATE "+std::string(C)+" SET phase=2,state_version=2,delivered_at=UTC_TIMESTAMP() WHERE "+Key(m.plan.key)+" AND phase=1 AND state_version=1 AND delivery_token="+Hex(m.plan.delivery_token,16)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
 m.phase=Delivered;m.state_version=2;m.code=Ok;return true;
}
bool Summary(MySQL*d,Message&m){
 m.main_delivered=0;m.sub_delivered_mask=0;
 if(!ReadTarget(d,m)||!Sql(d,"SELECT kind,milestone FROM "+std::string(C)+" WHERE "+Account(m)+" AND phase=2 AND (kind=1 OR (kind=2 AND scope_group="+N(m.server_group)+" AND scope_character="+N(m.character_id)+"))"))return false;
 const int n=d->get_n_rows();if(n<0||n>8)return false;
 for(int i=0;i<n;++i){unsigned kind=0,level=0;if(!d->fetch()||!d->get_uint(0,kind)||!d->get_uint(1,level))return false;
  if(kind==event116::Main){if(level)return false;m.main_delivered=1;}else if(kind==event116::Sub){bool match=false;const std::vector<event116::Reward>&r=event116_runtime::Config().sub;for(size_t j=0;j<r.size();++j)if(r[j].level==level){m.sub_delivered_mask|=1u<<j;match=true;}if(!match)return false;}else return false;
 }return true;
}
bool LoadState(MySQL*d,Message&m){
 if(!Summary(d,m))return false;
 // Resume only a plan owned by the selected character/shard. A main reward
 // reserved by another character may never be handed to this session.
 if(!m.character_id){m.phase=Absent;m.state_version=0;std::memset(&m.plan,0,sizeof(m.plan));m.code=Ok;return true;}
 if(!Sql(d,"SELECT kind,scope_group,scope_character,milestone FROM "+std::string(C)+" WHERE "+Account(m)+" AND phase=1 AND owner_group="+N(m.server_group)+" AND owner_character="+N(m.character_id)+" ORDER BY kind,milestone LIMIT 1"))return false;
 m.phase=Absent;m.state_version=0;std::memset(&m.plan,0,sizeof(m.plan));
 if(d->get_n_rows()){
  event116::ClaimKey k={};k.campaign=m.campaign;k.account=m.account_id;
  if(d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,k.kind)||!d->get_uint(1,k.scope_group)||!d->get_uint(2,k.scope_character)||!d->get_uint(3,k.level)||!ReadPlan(d,k,m,false))return false;
  // Existing plans recover even after end_time; expiration stops new claims,
  // never strands a reward already reserved before shutdown.
  if(m.phase==Prepared&&Receipt(m.plan)){if(!ConfirmPlan(d,m)||m.code!=Ok||!Summary(d,m))return false;}
 }
 m.code=Ok;return true;
}
bool DecideTarget(MySQL*d,Message&m){
 const unsigned wanted=m.target;
 if(!event116::TargetAllowed(event116_runtime::Config(),wanted)){m.code=Unavailable;return true;}
 if(!Scheduled(d)||!Character(d,m,false,1)){m.code=NotEligible;return true;}
 Transaction tx(d);if(!tx.Begin()||!Sql(d,"INSERT IGNORE INTO "+std::string(T)+"(campaign_id,account_id,target_level) SELECT "+N(m.campaign)+","+N(m.account_id)+","+N(wanted)+" FROM DUAL WHERE "+tx.Guard()))return false;
 const bool fresh=d->getAffectedRowCount()==1;
 if(!tx.Same()||!ReadTarget(d,m)||!tx.Commit()||!Summary(d,m))return false;m.code=fresh?Ok:AlreadyDecided;return true;
}
bool ReservePlan(MySQL*d,Message&m){
 const Plan wanted=m.plan;
 if(!ValidPlan(wanted)||wanted.key.account!=m.account_id||wanted.owner_character!=m.character_id||wanted.owner_group!=m.server_group||m.phase||m.state_version||!Scheduled(d)||!Character(d,m,true,wanted.milestone)){m.code=NotEligible;return true;}
 if(!ReadTarget(d,m))return false;
 if(wanted.key.kind==event116::Main&&m.target!=wanted.milestone){m.code=NotEligible;return true;}
 Transaction tx(d);if(!tx.Begin())return false;
 const std::string blob=Hex(reinterpret_cast<const uint8_t*>(&wanted),sizeof(wanted));
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(C)+"(campaign_id,account_id,kind,scope_group,scope_character,milestone,owner_group,owner_character,phase,state_version,delivery_token,plan) SELECT "+
 N(wanted.key.campaign)+","+N(wanted.key.account)+","+N(wanted.key.kind)+","+N(wanted.key.scope_group)+","+N(wanted.key.scope_character)+","+N(wanted.key.level)+","+N(wanted.owner_group)+","+N(wanted.owner_character)+",1,1,"+Hex(wanted.delivery_token,16)+","+blob+" FROM DUAL WHERE "+tx.Guard())||!tx.Same()||!ReadPlan(d,wanted.key,m,true)||!tx.Commit())return false;
 if(!m.phase)return false;m.code=Ok;return Summary(d,m);
}
#ifndef EVENT116_DB_CORE_TEST
bool Send(const Message&m,int queue){StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);*g<<static_cast<int>(event116::kDbSignal);*g<<m.user_idx;Message*out=reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;
 if(queue==-1)return legacy_feature_fence::QueueAfterLegacy(static_cast<legacy_feature_fence::FenceKind>(event116::kFence),g);return q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),g)==1;}
#endif
}
bool HashPlan(Plan&p){CNChecksumSha256 h;return h.MakeChecksumFromMemory(reinterpret_cast<const unsigned char*>(&p.request),sizeof(p.request),p.payload_sha,32)==CHECKSUM_RESULT_OK;}
bool ValidPlan(const Plan&p){
 event116::ClaimKey key={};if(!event116::MakeKey(p.key.account,p.owner_group,p.owner_character,static_cast<event116::ClaimKind>(p.key.kind),p.milestone,key)||!event116::SameKey(p.key,key))return false;
 const event116::Rule&r=event116_runtime::Config();const event116::Reward*reward=event116::FindReward(p.key.kind==event116::Main?r.main:r.sub,p.milestone);
 if(!r.valid||!reward||p.request.item_id!=reward->item||p.request.add_info!=reward->count||p.request.receiver_charac_no!=static_cast<int>(p.owner_character)||p.request.server_group!=p.owner_group||p.request.sender_charac_no||p.request.gold||p.request.old_letter_id||p.request.db_work||p.request.unlimit_flag||p.request.avatar_flag||p.request.creature_flag||p.request.occ_time!=15)return false;
 static const char title[]="Ninja Level-Up",body[]="Ninja Level-Up Reward";
 if(std::memcmp(p.request.sender_charac_name,title,sizeof(title))||p.request.letter_text_length!=sizeof(body)-1||std::memcmp(p.request.letter_text,body,sizeof(body)))return false;
 for(size_t i=sizeof(title);i<sizeof(p.request.sender_charac_name);++i)if(p.request.sender_charac_name[i])return false;
 for(size_t i=sizeof(body);i<sizeof(p.request.letter_text);++i)if(p.request.letter_text[i])return false;
 bool token=false;for(size_t i=0;i<16;++i)token=token||p.delivery_token[i];if(!token)return false;
 Plan copy=p;return HashPlan(copy)&&!std::memcmp(copy.payload_sha,p.payload_sha,32);
}
MailAuthorization AuthorizeMail(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
 if(!d||c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=MAILBOX_PERSISTENCE_CONTEXT_VERSION||c.consumer!=event116::kMailConsumer||c.receiver_charac_no!=static_cast<uint32_t>(r.receiver_charac_no)||c.reward_item_id!=r.item_id||c.server_group!=r.server_group)return MailDenied;
 if(!Sql(d,"SELECT phase,state_version,plan FROM "+std::string(C)+" WHERE campaign_id="+N(event116::kCampaign)+" AND delivery_token="+Hex(c.delivery_token,16)+" LIMIT 2"))return MailDenied;
 unsigned phase=0;uint64_t version=0;Plan p={};if(d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,phase)||!ReadU64(d,1,version)||d->get_binary_length(2)!=sizeof(p)||!d->get_binary(2,&p,sizeof(p))||!ValidPlan(p)||std::memcmp(&p.request,&r,sizeof(r))||std::memcmp(c.delivery_token,p.delivery_token,16))return MailDenied;
 if(phase==Delivered&&version==2)return MailAlreadyDelivered;
 return phase==Prepared&&version==1?MailReady:MailDenied;
}
#ifndef EVENT116_DB_CORE_TEST
bool Queue(const Message&m){return Header(m)&&(m.operation==Load||m.operation==Decide||m.operation==Confirm)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueueAfterCharacterSave(const Message&m){return Header(m)&&m.operation==Reserve&&!m.phase&&!m.state_version&&m.character_id&&ValidPlan(m.plan)&&Send(m,-1);}
bool ValidateFenceEnvelope(const uint8_t*b,size_t n){if(!b||n!=8+sizeof(Message))return false;int signal=0,uid=0;Message m;std::memcpy(&signal,b,4);std::memcpy(&uid,b+4,4);std::memcpy(&m,b+8,sizeof(m));return signal==event116::kDbSignal&&uid==m.user_idx&&Header(m)&&m.operation==Reserve&&!m.code&&!m.phase&&!m.state_version&&m.character_id&&m.plan.owner_character==m.character_id&&m.plan.owner_group==m.server_group&&m.plan.key.account==m.account_id&&ValidPlan(m.plan);}
bool Database::dispatch(int signal,int uid,Stream*s){if(signal!=event116::kDbSignal||!s||!DBDispatcher::dispatch(signal,uid,s)||s->length()!=sizeof(Message))return false;Message m;std::memcpy(&m,s->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
 MySQL*d=DatabaseAt(m.server_group,false);bool ok=false;m.code=DatabaseError;
 const int schema=d&&event116_runtime::Config().valid?SchemaReady(d):-1;
 if(schema==0){m.code=SchemaUnavailable;ok=true;}
 else if(schema==1){if(m.operation==Load)ok=LoadState(d,m);else if(m.operation==Decide)ok=DecideTarget(d,m);else if(m.operation==Reserve)ok=ReservePlan(d,m);else if(m.operation==Confirm){ok=ConfirmPlan(d,m);if(ok&&m.code==Ok)ok=Summary(d,m);}}
 if(!ok)m.code=DatabaseError;return Send(m,MsgQueueMgr::DISPATCH_Q);}
int Reply::dispatch_sig(CUser*u,char*p,int size){if(u&&p&&size==sizeof(Message)){Message m;std::memcpy(&m,p,sizeof(m));event116_runtime::OnDatabaseResult(u,m);}return 0;}
#endif
}
