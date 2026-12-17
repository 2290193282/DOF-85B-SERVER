#include "event116_runtime.h"
#include "db_event116.h"
#include "event11_schedule_runtime.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/security/policy/checksum.h"
#include <cstring>
#include <ctime>
#include <map>
#include <chrono>
namespace event116_runtime {
namespace {
namespace db=event116_db;
event116::Rule rule;bool initialized=false,normal_only=false;
bool schema_disabled[18]={};
struct Session {
 CUser*user;uint32_t unique,account,character,token,serial;int group;
 bool loaded,waiting,main_blocked;uint32_t retry_seconds;db::Message state,request;
 std::chrono::steady_clock::time_point last;
 Session():user(0),unique(0),account(0),character(0),token(0),serial(0),group(-1),loaded(false),waiting(false),main_blocked(false),retry_seconds(2),last(std::chrono::steady_clock::now()){std::memset(&state,0,sizeof(state));std::memset(&request,0,sizeof(request));}
};
std::map<int,Session> sessions;uint32_t next_token=0;
bool Identity(CUser*u,const Session&s){return u&&u==s.user&&u->get_unique_id()==s.unique&&u->get_acc_id()>0&&static_cast<uint32_t>(u->get_acc_id())==s.account&&u->GetServerGroup()==s.group&&
 (s.character?u->getCurCharacNo()>0&&static_cast<uint32_t>(u->getCurCharacNo())==s.character:u->get_state()==2);}
bool ReplyIdentity(CUser*u,const Session&s,const db::Message&m){return Identity(u,s)&&s.waiting&&m.magic==db::kMagic&&m.version==db::kVersion&&m.campaign==event116::kCampaign&&m.user_idx==u->GetUID()&&m.unique_id==s.unique&&m.account_id==s.account&&m.character_id==s.character&&m.server_group==s.group&&m.session_token==s.token&&m.request_token==s.request.request_token&&m.operation==s.request.operation;}
bool Scheduled(){return initialized&&rule.valid&&cn12_event11::runtime::IsScheduled(116,std::time(0));}
bool Eligible(CUser*u){const _Charac_info*c=u?u->getCurCharacR():0;return c&&event116::RewardEligible(rule,Scheduled(),c->fields_.job_,static_cast<unsigned char>(c->fields_.grow_type_.growth_type)&15,static_cast<long>(c->fields_.create_time_),normal_only);}
void Error(CUser*u,uint8_t error){if(!u)return;PacketGuard p;if(event116::Failure(p,error))(void)u->Send(p);}
void State(CUser*u,const db::Message&m){PacketGuard p;if(event116::State(p,m.target,m.main_delivered!=0))(void)u->Send(p);}
void Init(db::Message&m,CUser*u,Session&s,db::Operation op){std::memset(&m,0,sizeof(m));m.magic=db::kMagic;m.version=db::kVersion;m.campaign=event116::kCampaign;m.operation=op;m.user_idx=u->GetUID();m.server_group=s.group;m.unique_id=s.unique;m.account_id=s.account;m.character_id=s.character;m.session_token=s.token;if(++s.serial==0)++s.serial;m.request_token=s.serial;}
bool Queue(CUser*u,Session&s,db::Message&m,bool fenced){if(!Identity(u,s))return false;s.request=m;s.waiting=true;s.last=std::chrono::steady_clock::now();const bool ok=fenced?db::QueueAfterCharacterSave(m):db::Queue(m);if(!ok)s.waiting=false;return ok;}
void Load(CUser*u,Session&s){if(s.waiting||s.group<0||s.group>=18||schema_disabled[s.group])return;db::Message m;Init(m,u,s,db::Load);(void)Queue(u,s,m,false);}
bool MakePlan(CUser*u,Session&s,event116::ClaimKind kind,const event116::Reward&r,db::Plan&p){
 std::memset(&p,0,sizeof(p));if(!event116::MakeKey(s.account,s.group,s.character,kind,r.level,p.key))return false;p.owner_group=s.group;p.owner_character=s.character;p.milestone=r.level;
 CItem*prototype=G_CDataManager()?G_CDataManager()->find_item(r.item):0;if(!prototype||!prototype->vtable_||!prototype->is_stackable())return false;
 Inven_Item item;item.item_id_=r.item;prototype->vtable_->make_item(prototype,item);item.set_add_info(r.count);if(item.IsCreatureItemType())return false;
 InvenItemMailRecord rec;std::memset(&rec,0,sizeof(rec));item.ExportMailRecord(rec);if(rec.avatar_flag||rec.creature_flag)return false;
 SIG_MAILBOX_SEND_NEW_MAIL::Request&q=p.request;std::strcpy(q.sender_charac_name,"Ninja Level-Up");std::strcpy(q.letter_text,"Ninja Level-Up Reward");q.letter_text_length=sizeof("Ninja Level-Up Reward")-1;
 q.receiver_charac_no=s.character;q.item_id=rec.item_id;q.add_info=rec.add_info;q.seal_flag=rec.seal_flag;q.upgrade=rec.item_attr;q.endurance=rec.endurance;q.extend_info=rec.extend_info;
 std::memcpy(q.item_guid,rec.item_guid,sizeof(q.item_guid));q.amplify_option=rec.amplify_option;q.amplify_value=rec.amplify_value;std::memcpy(q.random_option,rec.random_option,sizeof(q.random_option));q.separate_upgrade=rec.separate_upgrade;q.chronicle_value=rec.chronicle_value;q.occ_time=15;q.server_group=s.group;
 // Domain-separated stable delivery identity. Random item/GUID fields are in
 // the exact Request above and are persisted before any signal128 is queued.
 uint8_t token_input[64]={};std::memcpy(token_input,"CN12EVENT116MAIL1",16);std::memcpy(token_input+16,&p.key,sizeof(p.key));std::memcpy(token_input+44,&p.owner_group,4);std::memcpy(token_input+48,&p.owner_character,4);std::memcpy(token_input+52,&p.milestone,4);
 uint8_t digest[32]={};CNChecksumSha256 h;if(h.MakeChecksumFromMemory(token_input,sizeof(token_input),digest,32)!=CHECKSUM_RESULT_OK)return false;std::memcpy(p.delivery_token,digest,16);
 return db::HashPlan(p)&&db::ValidPlan(p);
}
bool SendMail(const db::Plan&p){
 if(!db::ValidPlan(p))return false;StreamPool*pool=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!pool||!q)return false;
 Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);*g<<128;*g<<-1;
 SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*t=reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*>(g.GetInBufferUntyped(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED)));if(!t)return false;std::memset(t,0,sizeof(*t));t->mail.request=p.request;
 t->context.magic=MAILBOX_PERSISTENCE_CONTEXT_MAGIC;t->context.version=MAILBOX_PERSISTENCE_CONTEXT_VERSION;t->context.consumer=event116::kMailConsumer;std::memcpy(t->context.delivery_token,p.delivery_token,16);t->context.receiver_charac_no=p.owner_character;t->context.reward_item_id=p.request.item_id;t->context.server_group=p.owner_group;
 return q->put(MsgQueueMgr::DB_Q,g)==1;
}
void Pump(CUser*u,Session&s){
 if(!Identity(u,s)||s.waiting||!s.loaded||!s.character||s.group<0||s.group>=18||schema_disabled[s.group])return;
 if(s.state.phase==db::Prepared){
  if(s.state.plan.owner_character!=s.character||s.state.plan.owner_group!=s.group)return;
  (void)SendMail(s.state.plan);db::Message m;Init(m,u,s,db::Confirm);m.phase=db::Prepared;m.state_version=1;m.plan=s.state.plan;
  // Confirmation is only a worker receipt read; send acceptance is never an
  // ACK. If signal128 is later in DB_Q this returns Pending and retries.
  (void)Queue(u,s,m,false);return;
 }
 if(!Eligible(u)||u->isLocked4DataLoad()||cn_rental::HasPendingUser(u->GetUID())||expert_job_giveup::HasPendingUser(u))return;
 const uint32_t level=u->get_charac_level();const event116::Reward*r=0;event116::ClaimKind kind=event116::Sub;
 if(s.state.target&&!s.state.main_delivered&&!s.main_blocked&&level>=s.state.target){r=event116::FindReward(rule.main,s.state.target);kind=event116::Main;}
 if(!r){for(size_t i=0;i<rule.sub.size();++i)if(level>=rule.sub[i].level&&!(s.state.sub_delivered_mask&(1u<<i))){r=&rule.sub[i];break;}}
 if(!r)return;db::Message m;Init(m,u,s,db::Reserve);m.kind=kind;m.milestone=r->level;
 if(!MakePlan(u,s,kind,*r,m.plan))return;
 // The level/grow transition must be durable before the independent queue6
 // worker rechecks charac_info. A failed/omitted legacy save is a retryable
 // eligibility refusal, never a disconnect or falsely successful grant.
 u->enableSaveCharacInfo();u->_SaveCharacData();(void)Queue(u,s,m,true);
}
void Start(CUser*u,uint32_t character){if(!u||u->GetUID()<0||u->get_acc_id()<=0||!initialized||!rule.valid)return;const int group=u->GetServerGroup();if(group<0||group>=18||schema_disabled[group])return;Session s;s.user=u;s.unique=u->get_unique_id();s.account=u->get_acc_id();s.group=group;s.character=character;if(++next_token==0)++next_token;s.token=next_token;sessions[u->GetUID()]=s;Load(u,sessions[u->GetUID()]);}
}
bool Initialize(bool normal_server){
 if(initialized)return rule.valid&&normal_only==normal_server;initialized=true;normal_only=normal_server;if(!normal_server||!loadRDARScriptFile("Event/","decidelevelupevent.evt"))return false;
 std::vector<event116::Token>tokens;bool ok=true;for(unsigned i=0;i<2048;++i){const DNFLEX_TOKEN t=g_dnfLex.getToken();if(t==DNF_TOK_EOF)break;
  if(t==DNF_TOK_TYPE)tokens.push_back(event116::Token(event116::Token::Tag,g_dnfLex.getType()));
  else if(t==DNF_TOK_DECIMAL)tokens.push_back(event116::Token(g_dnfLex.getDecimal()));
  else if(t==DNF_TOK_STRING)tokens.push_back(event116::Token(event116::Token::String,g_dnfLex.getString()));
  else {ok=false;break;}if(i==2047)ok=false;
 }unloadRDARScriptFile();return ok&&event116::ParseRule(tokens,rule);
}
const event116::Rule&Config(){return rule;}bool NormalOnlyServer(){return normal_only;}
bool RosterEligible(const _Charac_info&c){return event116::RosterEligible(rule,Scheduled(),c.fields_.job_,static_cast<long>(c.fields_.create_time_),normal_only);}
bool IsReadyForUser(CUser*u){if(!u||!Scheduled())return false;auto it=sessions.find(u->GetUID());return it!=sessions.end()&&Identity(u,it->second)&&it->second.loaded&&it->second.group>=0&&it->second.group<18&&!schema_disabled[it->second.group];}
void OnLogin(CUser*u){Start(u,0);}
void OnCharacterReady(CUser*u){if(u&&u->getCurCharacNo()>0)Start(u,u->getCurCharacNo());}
void OnLevelUp(CUser*u){if(!u)return;std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i!=sessions.end()&&Identity(u,i->second))Pump(u,i->second);}
void OnGrowTypeChanged(CUser*u){OnLevelUp(u);}
void OnDisconnect(CUser*u){if(!u)return;std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i!=sessions.end()&&i->second.user==u&&i->second.unique==static_cast<uint32_t>(u->get_unique_id()))sessions.erase(i);}
int OnDecide(CUser*u,PacketBuf&p){uint32_t target=0;if(!u||!event116::ReadTarget(p,target)){Error(u,1);return 0;}
 std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i==sessions.end()||!Identity(u,i->second)||u->get_state()!=2||!i->second.loaded||i->second.waiting||!Scheduled()){Error(u,19);return 0;}
 if(!event116::TargetAllowed(rule,target)){Error(u,1);return 0;}if(i->second.state.target){Error(u,18);return 0;}
 db::Message m;Init(m,u,i->second,db::Decide);m.target=target;if(!Queue(u,i->second,m,false))Error(u,179);return 0;
}
void OnDatabaseResult(CUser*u,const db::Message&m){
 if(!u)return;std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i==sessions.end()||!ReplyIdentity(u,i->second,m))return;Session&s=i->second;s.waiting=false;s.last=std::chrono::steady_clock::now();
 if(m.code!=db::Ok){
  if(m.code==db::SchemaUnavailable){schema_disabled[s.group]=true;s.loaded=false;}
  else if(m.code==db::DatabaseError)s.retry_seconds=s.retry_seconds<30?s.retry_seconds*2:60;
  else s.retry_seconds=2;
  if(m.operation==db::Decide)Error(u,m.code==db::AlreadyDecided?18:m.code==db::NotEligible?19:179);return;
 }
 s.retry_seconds=2;
 const bool was_main=s.state.main_delivered!=0;s.loaded=true;
 if(m.operation==db::Confirm){
  // Exact immutable reservation and state-version check; unrelated/stale ACK
  // can never produce NOTI496. Main receipt is re-read by queue6, not trusted
  // from the signal128 boolean callback.
  if(m.phase!=db::Delivered||m.state_version!=2||s.request.state_version!=1||std::memcmp(&s.request.plan,&m.plan,sizeof(m.plan)))return;
  s.state=m;if(m.plan.key.kind==event116::Main){s.state.main_delivered=1;if(!was_main){PacketGuard p;if(event116::MainDelivered(p))(void)u->Send(p);}}
  else for(size_t n=0;n<rule.sub.size();++n)if(rule.sub[n].level==m.plan.milestone)s.state.sub_delivered_mask|=1u<<n;
  State(u,s.state);Load(u,s);return;
 }
 s.state=m;
 if(m.operation==db::Load)s.main_blocked=false;
 if(m.operation==db::Decide){PacketGuard p;if(event116::Decided(p,m.target))(void)u->Send(p);}
 State(u,m);
 if(m.phase==db::Prepared&&(m.plan.owner_character!=s.character||m.plan.owner_group!=s.group)){s.main_blocked=true;s.state.phase=db::Absent;std::memset(&s.state.plan,0,sizeof(s.state.plan));}
 if(m.phase==db::Delivered&&m.plan.key.kind==event116::Main&&!was_main&&m.plan.owner_character==s.character&&m.plan.owner_group==s.group){PacketGuard p;if(event116::MainDelivered(p))(void)u->Send(p);}
 Pump(u,s);
}
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,bool){
 if(c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=MAILBOX_PERSISTENCE_CONTEXT_VERSION||c.consumer!=event116::kMailConsumer)return;
 for(std::map<int,Session>::iterator i=sessions.begin();i!=sessions.end();++i){Session&s=i->second;if(!Identity(s.user,s)||s.state.phase!=db::Prepared||s.character!=c.receiver_charac_no||s.group!=c.server_group||s.state.plan.request.item_id!=c.reward_item_id||std::memcmp(s.state.plan.delivery_token,c.delivery_token,16))continue;
  if(!s.waiting)Load(s.user,s); // Boolean result never grants or marks claimed.
 }
}
void Tick(){const std::chrono::steady_clock::time_point now=std::chrono::steady_clock::now();for(std::map<int,Session>::iterator i=sessions.begin();i!=sessions.end();++i){Session&s=i->second;if(!Identity(s.user,s)||s.group<0||s.group>=18||schema_disabled[s.group])continue;
 const long long age=std::chrono::duration_cast<std::chrono::seconds>(now-s.last).count();
 if(s.waiting&&age>=30){s.waiting=false;Load(s.user,s);}
 else if(!s.waiting&&age>=s.retry_seconds){
  if(!s.loaded)Load(s.user,s);
  else Pump(s.user,s); // Loaded idle sessions do not issue periodic SQL.
 }
}}
}
