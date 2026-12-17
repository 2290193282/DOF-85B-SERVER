#include "old_game/activity/schedule/cn12_jumping_creation_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/character_view_data.h"
#include "old_data/db/character/create_charac_payload.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/reliable_person.h"
#include "old_game/activity/schedule/event_mgr_runtime.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "event11_schedule_runtime.h"
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <sstream>
#ifndef CN12_JUMPING_RUNTIME_CONNECTED
#define CN12_JUMPING_RUNTIME_CONNECTED 0
#endif
namespace cn12_jumping_runtime {
namespace s=cn12_jumping_creation_store;namespace p=cn12_jumping_creation;
namespace {
enum {kCreateReplyMagic=0x3252434a};
#pragma pack(push,1)
struct CreateTail {p::CreationExtension profile;p::JumpStatusRequest identity;uint32_t slots;};
struct CreateReply {p::JumpStatusRequest identity;uint32_t magic,result;CHARAC_LOGIN_DATA entry;uint8_t return_select;uint8_t reserved[3];};
#pragma pack(pop)
static_assert(sizeof(CreateTail)==100&&sizeof(CreateReply)==200,"exact rebuilt creation envelopes");
struct Session {CUser*user;uint32_t unique; p::JumpStatusRequest identity;bool remaining,loaded,creating;};
std::map<int,Session> sessions;uint32_t serial=0;
thread_local s::AccountCreationLease* ordinary_lease=0;
std::string Num(unsigned n){std::ostringstream o;o<<n;return o.str();}
bool Name(MySQL*d,std::string*out){if(!d||!out||!d->set_query("SELECT DATABASE()")||!d->exec_redacted()||!d->is_valid_col(0)||d->is_valid_col(1)||d->get_n_rows()!=1||!d->fetch())return false;char n[41]={};if(!d->get_str(0,n,sizeof(n)))return false;*out=n;return true;}
bool Routes(MySQL*g,MySQL*i,s::Routes*out){std::string game,inv;if(!out||!Name(g,&game)||!Name(i,&inv))return false;s::Routes r(game,inv);if(!r.Valid())return false;*out=r;return true;}
s::IntegrationGate Gate(s::NativeDatabase&db,const s::Routes&r){s::IntegrationGate g;if(!Connected())return g;g.schema_verified=s::CheckNativeSchema(db,r);g.ready_filters_installed=true;g.ordinary_create_uses_same_account_lock=true;g.pending_delete_and_save_guards_installed=true;g.versioned_view_publication_and_recovery_installed=true;return g;}
bool Identity(CUser*u,const Session&s){return u&&u==s.user&&u->get_state()==2&&u->get_unique_id()==s.unique&&u->GetUID()==s.identity.user_idx&&u->get_acc_id()>0&&static_cast<uint32_t>(u->get_acc_id())==s.identity.account_id&&u->GetServerGroup()==s.identity.server_group;}
bool Pair(int group,MySQL**game,MySQL**inventory){if(!GlobalData::s_db_mgr||group<0||group>=18)return false;*game=GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_2,static_cast<ENUM_SERVER_GROUP>(group));*inventory=GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_3,static_cast<ENUM_SERVER_GROUP>(group));return *game&&*inventory;}
bool Queue(int uid,const void*body,unsigned size,MsgQueueMgr::QUEUE_IDX q){if(!GlobalData::big_stream_pool()||!GlobalData::msgq_mgr()||!body||!size)return false;CStreamGuard guard(GlobalData::big_stream_pool()->Acquire(__FILE__,__LINE__),true);*guard<<4;*guard<<uid;return guard->put_binary(const_cast<void*>(body),size)==1&&GlobalData::msgq_mgr()->put(q,guard)==1;}
void Notify(CUser*u,bool remaining){PacketGuard packet;if(packet.put_header(0,908)==1&&packet.put_int(10028)==1&&packet.put_int(remaining?1:0)==1&&packet.put_int(20)==1&&packet.put_int(p::kExcludedJobMask)==1&&packet.put_int(10028)==1&&packet.finalize(true))u->Send(packet);}
bool Current(const p::JumpStatusRequest&a,const p::JumpStatusRequest&b){return std::memcmp(&a,&b,sizeof(a))==0;}
}
bool Connected(){return CN12_JUMPING_RUNTIME_CONNECTED!=0;}
bool CanCreate(CUser*u,int job){if(!Connected()||!p::ProfileReady()||!p::IsAllowedJob(job)||!u||!G_GameWorld()||G_GameWorld()->IsPVPChannel()||!cn12_event11::runtime::IsScheduled(10028,std::time(0)))return false;auto it=sessions.find(u->GetUID());return it!=sessions.end()&&Identity(u,it->second)&&it->second.loaded&&it->second.remaining&&!it->second.creating;}
void OnLogin(CUser*u){if(!Connected()||!u||u->get_state()!=2||u->get_acc_id()<=0)return;Session s={};s.user=u;s.unique=u->get_unique_id();s.identity.magic=p::kStatusRequestMagic;s.identity.version=1;s.identity.byte_size=sizeof(s.identity);s.identity.account_id=u->get_acc_id();s.identity.server_group=u->GetServerGroup();s.identity.user_idx=u->GetUID();if(++serial==0)++serial;s.identity.session_nonce=(uint64_t(s.unique)<<32)|serial;sessions[u->GetUID()]=s;Notify(u,false);if(p::ValidateStatusRequest(s.identity))Queue(u->GetUID(),&s.identity,sizeof(s.identity),MsgQueueMgr::DB_Q);}
void OnDisconnect(CUser*u){if(!u)return;auto it=sessions.find(u->GetUID());if(it!=sessions.end()&&it->second.user==u)sessions.erase(it);}
bool AppendCreate(CUser*u,SIG_CREATE_CHARAC*payload,CStreamGuard&guard){if(!payload||!CanCreate(u,payload->job))return false;CreateTail tail={};if(!p::BuildProfile(payload,&tail.profile))return false;Session&s=sessions[u->GetUID()];tail.identity=s.identity;tail.slots=u->getCharacSlotLimit();if(!tail.slots||tail.slots>36)return false;if(guard->put_binary(&tail,sizeof(tail))!=1)return false;s.creating=true;return true;}
bool HandleDatabase(int uid,Stream*stream,bool*handled){
 if(!handled)return false;*handled=false;if(!Connected()||!stream)return false;const int size=stream->length();if(size==sizeof(SIG_CREATE_CHARAC))return false;*handled=true;
 if(size==sizeof(p::JumpStatusRequest)){
  p::JumpStatusRequest q;std::memcpy(&q,stream->get_buffer(),sizeof(q));if(q.user_idx!=uid||!p::ValidateStatusRequest(q))return false;
  bool remaining=false,pending=false;uint32_t charac=0;uint32_t code=p::kStatusNotReady;MySQL*g=0,*i=0;
  if(Pair(q.server_group,&g,&i)){s::Routes r("","");if(Routes(g,i,&r)){s::NativeDatabase db(g);s::IntegrationGate gate=Gate(db,r);s::PersistentViewPublisher publisher(db,r);s::Store store(db,r,gate,&publisher);if(store.ReadEligibility(q.account_id,&remaining,&pending,&charac))code=p::kStatusOk;}}
  p::JumpStatusReply reply={};if(!p::MakeStatusReply(q,code,remaining,pending,charac,&reply))return false;return Queue(uid,&reply,sizeof(reply),MsgQueueMgr::DISPATCH_Q);
 }
 if(size!=sizeof(SIG_CREATE_CHARAC)+sizeof(CreateTail))return false;
 SIG_CREATE_CHARAC payload;CreateTail tail;std::memcpy(&payload,stream->get_buffer(),sizeof(payload));std::memcpy(&tail,stream->get_buffer()+sizeof(payload),sizeof(tail));
 if(!p::ValidateStatusRequest(tail.identity)||tail.identity.user_idx!=uid||tail.identity.account_id!=payload.account_id||!p::ValidateExtension(tail.profile,payload.account_id,payload.job)||!tail.slots||tail.slots>36)return false;
 CreateReply reply={};reply.identity=tail.identity;reply.magic=kCreateReplyMagic;reply.result=22;reply.return_select=payload.return_select_character_flag;
 MySQL*g=0,*i=0;if(Pair(tail.identity.server_group,&g,&i)){s::Routes r("","");if(Routes(g,i,&r)){s::NativeDatabase db(g);s::IntegrationGate gate=Gate(db,r);s::PersistentViewPublisher publisher(db,r);s::Store store(db,r,gate,&publisher);
  WongWork::CEventMgr manager;const int coin=manager.GetCoinCharacCreate();s::Plan plan;
  if(coin>=0&&p::ProfileReady()&&cn12_event11::runtime::IsScheduled(10028,std::time(0))&&s::BuildNativePlan(payload,tail.profile,tail.slots,std::time(0),static_cast<uint32_t>(coin),&plan)&&s::NormalizeCreationPlan(db,r,&plan)){
   const s::Result result=store.CreateOrResume(plan);
   if(result.status==s::kQuotaUsed)reply.result=20;
   else if(result.status==s::kSuccess){s::AccountCreationLease lease(db,r,payload.account_id);s::Bytes view;
    if(lease.Acquire()&&s::MergeReadyView(db,r,payload.account_id,lease,0,&view))for(unsigned n=0;n<36;++n){CHARAC_LOGIN_DATA entry;std::memcpy(&entry,&view[n*sizeof(entry)],sizeof(entry));if(entry.character_no==result.charac_no){reply.entry=entry;reply.result=0;break;}}
   }
  }
 }}return Queue(uid,&reply,sizeof(reply),MsgQueueMgr::DISPATCH_Q);
}
bool HandleReply(CUser*u,char*bytes,int size){
 if(!Connected()||size==sizeof(SIG_CREATE_CHARAC))return false;
 if(!u||!bytes)return true;auto it=sessions.find(u->GetUID());if(it==sessions.end()||!Identity(u,it->second))return true;Session&s=it->second;
 if(size==sizeof(p::JumpStatusReply)){p::JumpStatusReply reply;std::memcpy(&reply,bytes,sizeof(reply));if(!p::ValidateStatusReply(reply,s.identity))return true;s.loaded=reply.result==p::kStatusOk;s.remaining=s.loaded&&reply.remaining;Notify(u,s.remaining&&p::ProfileReady()&&cn12_event11::runtime::IsScheduled(10028,std::time(0)));return true;}
 if(size!=sizeof(CreateReply))return true;CreateReply reply;std::memcpy(&reply,bytes,sizeof(reply));if(reply.magic!=kCreateReplyMagic||!Current(reply.identity,s.identity)||!s.creating||reply.return_select>1)return true;s.creating=false;
 if(static_cast<unsigned char>(u->unlockCreateCharac())!=1u)return true;
 if(reply.result==0){if(!reply.entry.character_no||reply.entry.level<20||reply.entry.level>85||!p::IsAllowedJob(reply.entry.job))return true;
  if(reply.return_select){u->SetValidLastLoginCharac(false);u->SetLastLoginCharacNo(0);u->SetLastLoginChannelNo(0);}
  bool found=false;for(int n=0;n<u->get_charac_count();++n)if(static_cast<uint32_t>(u->get_charac_no(n))==reply.entry.character_no)found=true;
  if(!found){if(u->get_charac_count()>=36)return true;u->SetCharacInfo(1,reinterpret_cast<char*>(&reply.entry));}
  PacketGuard response;response.put_header(1,5);response.put_byte(1);if(response.finalize(true))u->Send(response);
  PacketGuard list;list.put_header(0,2);list.put_byte(2);if(u->make_basic_info(list,2)==1&&list.finalize(true))u->Send(list);s.remaining=false;Notify(u,false);
 }else{u->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_CHARACTER,static_cast<unsigned char>(reply.result));OnLogin(u);}return true;
}
bool ReadyCharacter(MySQL*d,unsigned account,unsigned character){if(!Connected())return true;if(!d||!character)return false;const std::string q="SELECT m_id FROM charac_info WHERE charac_no="+Num(character)+" AND cn12_creation_ready=1 AND delete_flag=0"+(account?" AND m_id="+Num(account):"")+" LIMIT 2";return d->set_query("%s",q.c_str())&&d->exec_redacted()&&d->is_valid_col(0)&&!d->is_valid_col(1)&&d->get_n_rows()==1;}
bool PrepareLoginView(MySQL*g,MySQL*i,unsigned account){if(!Connected())return true;s::Routes r("","");if(!Routes(g,i,&r))return false;s::NativeDatabase db(g);s::IntegrationGate gate=Gate(db,r);if(!gate.Ready())return false;s::PersistentViewPublisher publisher(db,r);s::Store store(db,r,gate,&publisher);const s::Result recovered=store.Recover(account);if(recovered.status!=s::kSuccess&&recovered.status!=s::kQuotaUsed&&recovered.status!=s::kInvalidPlan)return false;s::AccountCreationLease lease(db,r,account);s::Bytes view;return lease.Acquire()&&s::MergeReadyView(db,r,account,lease,0,&view);}
bool SaveMergedView(MySQL*g,MySQL*i,const SIG_UPDATE_CHARAC_VIEW&p){s::Routes r("","");if(!Connected()||!Routes(g,i,&r)||p.account_id<=0)return false;s::NativeDatabase db(g);s::AccountCreationLease lease(db,r,p.account_id);s::Bytes incoming(reinterpret_cast<const uint8_t*>(p.characters),reinterpret_cast<const uint8_t*>(p.characters)+sizeof(p.characters)),out;return lease.Acquire()&&s::MergeReadyView(db,r,p.account_id,lease,&incoming,&out);}
struct OrdinaryCreationGuard::Impl {s::Routes routes;s::NativeDatabase db;std::unique_ptr<s::AccountCreationLease> lease;unsigned account;bool acquired;Impl(MySQL*g,MySQL*i,unsigned a):routes("",""),db(g),account(a),acquired(false){if(Routes(g,i,&routes)){lease.reset(new s::AccountCreationLease(db,routes,a));acquired=lease->Acquire();}}};
OrdinaryCreationGuard::OrdinaryCreationGuard(MySQL*g,MySQL*i,unsigned a):impl_(Connected()&&!ordinary_lease?new Impl(g,i,a):0){if(impl_&&impl_->acquired)ordinary_lease=impl_->lease.get();}
OrdinaryCreationGuard::~OrdinaryCreationGuard(){if(impl_&&ordinary_lease==impl_->lease.get())ordinary_lease=0;delete impl_;}
std::string OrdinaryInsertPredicate(){if(!Connected())return "1=1";return ordinary_lease&&ordinary_lease->StillOwned()?ordinary_lease->GuardPredicate():"0=1";}
bool OrdinaryCreationGuard::Acquired()const{return !Connected()||(impl_&&impl_->acquired);}
bool OrdinaryCreationGuard::HasFreeSlot(){if(!Connected())return true;if(!Acquired())return false;s::Rows rows;const std::string q="SELECT COUNT(*),COALESCE((SELECT charac_slot_limit FROM `"+impl_->routes.game_schema+"`.charac_view WHERE m_id="+Num(impl_->account)+" LIMIT 1),36) FROM `"+impl_->routes.game_schema+"`.charac_info WHERE m_id="+Num(impl_->account)+" AND delete_flag=0";if(!impl_->db.Query(q,2,&rows)||rows.size()!=1||rows[0].size()!=2||!impl_->lease->StillOwned())return false;char*e=0;unsigned long count=std::strtoul(rows[0][0].c_str(),&e,10);if(!e||*e)return false;unsigned long limit=std::strtoul(rows[0][1].c_str(),&e,10);return e&&!*e&&limit>0&&limit<=36&&count<limit;}
}
