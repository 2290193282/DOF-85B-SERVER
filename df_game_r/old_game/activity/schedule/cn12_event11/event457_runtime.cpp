#include "event457_native.h"
#include "event11_schedule_runtime.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/server_xml_runtime.h"
#include "core/config/env/environment.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/inventory.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
extern "C++" int GetRandomRange(int minimum,int maximum);
namespace event457_native {
namespace p=cn12_event457;
namespace {
std::atomic<bool>ready(false),initialized(false);
std::atomic<uint32_t>sequence(1);
SIG_MAILBOX_SEND_NEW_MAIL::Request templates[14];
std::string mail_title,mail_text;
struct Session {
 CUser*owner;uint32_t unique,account,character,token;int group;
 bool waiting,loaded,requested,awaiting_receive;Message request,snapshot;
 std::chrono::steady_clock::time_point last,last_mail;
 Session():owner(0),unique(0),account(0),character(0),token(0),group(-1),waiting(false),loaded(false),requested(false),awaiting_receive(false),last(std::chrono::steady_clock::now()),last_mail(last){std::memset(&request,0,sizeof(request));std::memset(&snapshot,0,sizeof(snapshot));}
};
std::map<int,Session>sessions;
bool Identity(CUser*u,const Session&s){return u&&u==s.owner&&u->get_unique_id()==s.unique&&static_cast<uint32_t>(u->get_acc_id())==s.account&&static_cast<uint32_t>(u->getCurCharacNo())==s.character&&u->GetServerGroup()==s.group;}
bool Token(int type,const char*text,int value){int n=0;float f=0;std::string s;DNFLEX_TOKEN t=ScanAll(&n,&f,&s);return static_cast<int>(t)==type&&(text?s==text:n==value);}
bool Tag(const char*s){return Token(DNF_TOK_TYPE,s,0);}bool Int(int n){return Token(DNF_TOK_DECIMAL,0,n);}
bool LoadRule(){if(!loadRDARScriptFile("Event/chn_event/","chn_aimforthelegendary.evt"))return false;
 bool ok=Tag("[postal title index]")&&Int(1293)&&Tag("[/postal title index]")&&Tag("[postal content index]")&&Int(1294)&&Tag("[/postal content index]")&&Tag("[item count per accrue day]");
 for(unsigned i=1;ok&&i<5;++i)ok=Int(i)&&Int(1u<<i);
 ok=ok&&Tag("[/item count per accrue day]")&&Tag("[reward items]");for(size_t i=0;ok&&i<Rules().rewards.size();++i){const p::Reward&r=Rules().rewards[i];ok=Int(r.item)&&Int(r.count)&&Int(r.weight);}
 // The source really has a repeated opening tag, not [/reward items].
 ok=ok&&Tag("[reward items]")&&Token(DNF_TOK_EOF,0,0);unloadRDARScriptFile();return ok;
}
bool Template(unsigned index){const uint32_t id=Rules().rewards[index].item;SIG_MAILBOX_SEND_NEW_MAIL::Request&out=templates[index];std::memset(&out,0,sizeof(out));
 std::memcpy(out.sender_charac_name,mail_title.c_str(),mail_title.size()+1);std::memcpy(out.letter_text,mail_text.c_str(),mail_text.size()+1);out.letter_text_length=mail_text.size();
 if(id==1){out.item_id=1;out.endurance=1;return true;} // native package coin owner: activity coin, not a bag stack
 CItem*p=G_CDataManager()?G_CDataManager()->find_item(id):0;if(!p||!p->vtable_||!p->is_stackable()||p->getUsablePeriod()!=0||p->getExpirationDate()!=0||static_cast<CStackableItem*>(p)->getStackableLimit()<16)return false;
 Inven_Item item;item.item_id_=id;p->vtable_->make_item(p,item);item.set_add_info(1);if(item.IsCreatureItemType())return false;InvenItemMailRecord r;std::memset(&r,0,sizeof(r));item.ExportMailRecord(r);const uint8_t zero[10]={};if(r.item_id!=id||r.avatar_flag||r.creature_flag||std::memcmp(r.item_guid,zero,10))return false;
 out.item_id=id;out.seal_flag=r.seal_flag;out.upgrade=r.item_attr;out.endurance=r.endurance;out.extend_info=r.extend_info;out.amplify_option=r.amplify_option;out.amplify_value=r.amplify_value;out.chronicle_value=r.chronicle_value;out.separate_upgrade=r.separate_upgrade;std::memcpy(out.random_option,r.random_option,14);return true;
}
bool Send(CUser*u,int type,int id,const uint8_t*body,size_t n){if(!u||!body||n>32)return false;PacketGuard packet;return packet.put_header(type,id)==1&&packet.put_binary(reinterpret_cast<const char*>(body),n)==1&&packet.finalize(true)!=0&&packet.is_finallized()&&packet.getLastError()==PacketBuf::PACKETBUF_ERROR_NONE&&u->Send(packet)!=0;}
void Error(CUser*u){const uint8_t body[2]={0,1};(void)Send(u,1,944,body,2);}
void Notify(CUser*u,const Message&m){uint8_t body[16];if(p::BuildNotification(static_cast<p::State>(m.state),Rules(),body))(void)Send(u,0,927,body,16);}
void Success(CUser*u,uint32_t action){uint8_t body[13];if(p::BuildSuccessBody(static_cast<p::Action>(action),body))(void)Send(u,1,944,body,13);}
bool SubmitMail(const MailImage&image){if(!ValidMail(image))return false;StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard guard(s,true);*guard<<128;*guard<<-1;
 SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*out=reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*>(guard.GetInBufferUntyped(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED)));if(!out)return false;std::memset(out,0,sizeof(*out));std::memcpy(&out->mail.request,image.request,sizeof(out->mail.request));out->context.magic=MAILBOX_PERSISTENCE_CONTEXT_MAGIC;out->context.version=1;out->context.consumer=kMailConsumer;out->context.receiver_charac_no=image.claim.recipient;out->context.reward_item_id=image.claim.item;out->context.server_group=image.claim.group;std::memcpy(out->context.delivery_token,image.token,16);return q->put(MsgQueueMgr::DB_Q,guard)==1;
}
void MailOutbox(Session&s){if(!s.snapshot.has_mail||s.snapshot.mail_persisted||!ValidMail(s.snapshot.mail))return;if(SubmitMail(s.snapshot.mail))s.last_mail=std::chrono::steady_clock::now();}
bool Request(CUser*u,Session&s,uint32_t op,uint32_t action){if(!Identity(u,s)||s.waiting)return false;Message m;std::memset(&m,0,sizeof(m));m.magic=kMagic;m.version=kVersion;m.campaign=kCampaign;m.scope=kAccountScope;m.operation=op;m.user_idx=u->GetUID();m.group=s.group;m.unique=s.unique;m.account=s.account;m.character=s.character;m.session=s.token;m.utc=std::time(0);if(!p::BusinessDay(m.utc,&m.day))return false;
 const int draw=GetRandomRange(0,99999);if(draw<0||draw>=100000)return false;m.draw=draw;m.request_serial=sequence.fetch_add(1);if(!m.request_serial)m.request_serial=sequence.fetch_add(1);m.action=action;m.expected_revision=s.snapshot.state.revision;if(!Queue(m))return false;s.request=m;s.waiting=true;s.requested=op==kChoose;s.last=std::chrono::steady_clock::now();return true;
}
}
bool Ready(){return ready.load();}
bool IsReadyForUser(CUser*u){if(!Ready()||!u)return false;auto it=sessions.find(u->GetUID());return it!=sessions.end()&&Identity(u,it->second)&&it->second.loaded;}
bool Initialize(Scope scope,unsigned reset_hour,bool mail_ready){if(initialized.exchange(true))return Ready();if(scope!=kAccountScope||reset_hour!=6||!mail_ready||!G_CEnvironment()||G_CEnvironment()->get_fatigue_time()!=6||!LoadRule())return false;
 bool title_found=false,text_found=false;mail_title=g_ServerString_.GetServerString(1293,&title_found);mail_text=g_ServerString_.GetServerString(1294,&text_found);
 if(!title_found||!text_found||mail_title.empty()||mail_title.size()>=30||mail_text.empty()||mail_text.size()>=256||mail_title.find('\0')!=std::string::npos||mail_text.find('\0')!=std::string::npos)return false;
 for(unsigned i=0;i<14;++i)if(!Template(i))return false;ready.store(true);return true;}
bool CanonicalTemplate(uint32_t item,SIG_MAILBOX_SEND_NEW_MAIL::Request&out){if(!Ready())return false;for(unsigned i=0;i<14;++i)if(item==Rules().rewards[i].item){out=templates[i];return true;}return false;}
void OnCharacterReady(CUser*u){if(!Ready()||!u||u->GetUID()<0||!u->get_unique_id()||u->get_acc_id()<=0||u->getCurCharacNo()<=0||u->GetServerGroup()<0||u->GetServerGroup()>=18)return;Session s;s.owner=u;s.unique=u->get_unique_id();s.account=u->get_acc_id();s.character=u->getCurCharacNo();s.group=u->GetServerGroup();s.token=sequence.fetch_add(1);if(!s.token)s.token=sequence.fetch_add(1);sessions[u->GetUID()]=s;(void)Request(u,sessions[u->GetUID()],kVisit,0);}
void OnDisconnect(CUser*u){if(!u)return;std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i!=sessions.end()&&Identity(u,i->second))sessions.erase(i);}
int OnRequest(CUser*u,PacketBuf&packet){uint8_t body[20];p::Action action;if(!u||packet.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE||packet.get_binary(reinterpret_cast<char*>(body),20)!=1||!packet.is_business_read_complete()||packet.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE||!p::ReadRequest(body,20,&action)){Error(u);return 0;}
 std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(!Ready()||i==sessions.end()||!Identity(u,i->second)||!i->second.loaded||i->second.waiting||u->get_state()!=3||u->isLocked4DataLoad()||u->CheckInTrade()||!cn12_event11::runtime::IsScheduled(457,std::time(0))||!Request(u,i->second,kChoose,action))Error(u);return 0;
}
void OnDatabaseResult(CUser*u,const Message&m){if(!u)return;std::map<int,Session>::iterator i=sessions.find(u->GetUID());if(i==sessions.end())return;Session&s=i->second;
 if(!Identity(u,s)||!s.waiting||m.magic!=kMagic||m.version!=kVersion||m.campaign!=kCampaign||m.scope!=kAccountScope||m.user_idx!=u->GetUID()||m.group!=s.group||m.unique!=s.unique||m.account!=s.account||m.character!=s.character||m.session!=s.token||m.request_serial!=s.request.request_serial||m.operation!=s.request.operation||m.day!=s.request.day||m.expected_revision!=s.request.expected_revision)return;
 const bool requested=s.requested;s.waiting=false;s.requested=false;s.last=std::chrono::steady_clock::now();if(m.code!=kOk){s.loaded=false;if(requested)Error(u);return;}
 s.snapshot=m;s.loaded=true;Notify(u,m);MailOutbox(s);
 if(requested&&m.action==p::kAccumulate)Success(u,m.action);
 if(requested&&m.action==p::kReceive)s.awaiting_receive=true;
 if(s.awaiting_receive&&m.state.phase==p::kClaimed&&m.state.recipient==s.character&&m.state.group==static_cast<uint32_t>(s.group)){Success(u,p::kReceive);s.awaiting_receive=false;}
}
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,bool persisted){
 if(!Ready()||!persisted||c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=1||c.consumer!=kMailConsumer)return;
 // Offline ACKs need no CUser. Exact outbox is reconciled on every Visit.
 // Online sessions reload so UI goes from pending to delivered only after receipt.
 for(std::map<int,Session>::iterator i=sessions.begin();i!=sessions.end();++i){Session&s=i->second;if(s.snapshot.has_mail&&!std::memcmp(s.snapshot.mail.token,c.delivery_token,16))s.loaded=false;}
}
void Tick(){if(!Ready())return;const std::chrono::steady_clock::time_point now=std::chrono::steady_clock::now();uint32_t day=0;if(!p::BusinessDay(std::time(0),&day))return;
 for(std::map<int,Session>::iterator i=sessions.begin();i!=sessions.end();++i){Session&s=i->second;CUser*u=s.owner;if(!Identity(u,s))continue;
  if(s.waiting){if(std::chrono::duration_cast<std::chrono::seconds>(now-s.last).count()>=10){s.waiting=false;s.loaded=false;if(s.requested)Error(u);s.requested=false;}else continue;}
  const bool open=cn12_event11::runtime::IsScheduled(457,std::time(0));
  if((!s.loaded||(open&&s.snapshot.state.day!=day)||s.snapshot.state.phase==p::kClaimPending)&&std::chrono::duration_cast<std::chrono::seconds>(now-s.last).count()>=(s.loaded?3:30))(void)Request(u,s,kVisit,0);
  if(std::chrono::duration_cast<std::chrono::seconds>(now-s.last_mail).count()>=15)MailOutbox(s);
 }
}
}
