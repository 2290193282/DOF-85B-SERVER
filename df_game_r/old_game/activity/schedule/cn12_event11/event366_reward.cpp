#include "event366_reward.h"
#include "event11_schedule_runtime.h"
#include <atomic>
#include <cstring>
#include <ctime>
#include <sstream>
#include <vector>
#ifndef EVENT366_CORE_TEST
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/character/db_save_charac.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "core/config/env/environment.h"
#include "infra/security/policy/checksum.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/log/format/log_manager.h"
#endif

namespace event366_reward {
namespace {
using event366_policy::State;
const char*S="taiwan_login.cn12_event366_state";
const char*M="taiwan_login.cn12_event366_mail";
std::atomic<bool> initialized(false),ready(false);
SIG_MAILBOX_SEND_NEW_MAIL::Request templates[7];
template<class T>std::string N(T n){std::ostringstream s;s<<n;return s.str();}
std::string Hex(const void*data,size_t n){const uint8_t*b=static_cast<const uint8_t*>(data);const char*h="0123456789abcdef";std::string s(n*2,'0');for(size_t i=0;i<n;++i){s[i*2]=h[b[i]>>4];s[i*2+1]=h[b[i]&15];}return s;}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Num(MySQL*d,int col,uint64_t max,uint64_t&out){
 if(!d||!d->is_valid_data(col))return false;int n=d->get_binary_length(col);char text[24]={};
 if(n<=0||n>=static_cast<int>(sizeof(text))||!d->get_str(col,text,sizeof(text))||std::strlen(text)!=static_cast<size_t>(n))return false;
 uint64_t value=0;for(int i=0;i<n;++i){if(text[i]<'0'||text[i]>'9')return false;unsigned digit=text[i]-'0';if(digit>max||value>(max-digit)/10)return false;value=value*10+digit;}out=value;return true;
}
bool Blob(MySQL*d,int col,void*out,size_t n){return d&&d->is_valid_data(col)&&d->get_binary_length(col)==static_cast<int>(n)&&d->get_binary(col,out,static_cast<int>(n));}
bool Hash(const void*p,size_t n,uint8_t out[32]){CNChecksumSha256 h;return n<=INT32_MAX&&h.MakeChecksumFromMemory(static_cast<const unsigned char*>(p),static_cast<int>(n),out,32)==CHECKSUM_RESULT_OK;}
bool IdentityValid(const Identity&i){return i.account&&i.character&&i.character<=INT32_MAX&&i.group>=0&&i.group<18;}
std::string Key(const Identity&i){return "campaign_id="+N(kCampaign)+" AND server_group="+N(i.group)+" AND character_id="+N(i.character);}
std::string MailKey(const Identity&i,unsigned tier){return Key(i)+" AND tier="+N(tier);}
struct Transaction{
 MySQL*d;unsigned connection;bool active;
 explicit Transaction(MySQL*x):d(x),connection(0),active(false){}
 bool Id(unsigned&out){uint64_t id=0,autocommit=0;if(!Sql(d,"SELECT CONNECTION_ID(),@@autocommit")||d->get_n_rows()!=1||!d->fetch()||!Num(d,0,UINT32_MAX,id)||!id||!Num(d,1,1,autocommit)||autocommit!=1)return false;out=static_cast<unsigned>(id);return true;}
 bool Same(){unsigned id=0;return connection&&Id(id)&&id==connection;}
 bool Begin(){if(!Id(connection))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
 std::string Guard()const{return "CONNECTION_ID()="+N(connection);}
 bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
 ~Transaction(){if(active&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
};
bool Character(MySQL*d,const Identity&i,int&level,int&job){uint64_t account=0,lv=0,j=0;
 if(!IdentityValid(i)||!Sql(d,"SELECT m_id,lev,job FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(i.character)+" AND delete_flag=0 LIMIT 2")||d->get_n_rows()!=1||!d->fetch()||!Num(d,0,UINT32_MAX,account)||account!=i.account||!Num(d,1,200,lv)||!lv||!Num(d,2,255,j))return false;level=static_cast<int>(lv);job=static_cast<int>(j);return true;}
bool ReadState(MySQL*d,const Identity&i,State&state,bool&found,bool lock){found=false;std::memset(&state,0,sizeof(state));
 if(!Sql(d,"SELECT account_id,high_water,scheduled_mask,confirmed_mask,delivered_mask FROM "+std::string(S)+" WHERE "+Key(i)+(lock?" FOR UPDATE":"")))return false;
 int n=d->get_n_rows();if(n==0)return true;uint64_t a=0,h=0,s=0,c=0,m=0;
 if(n!=1||!d->fetch()||!Num(d,0,UINT32_MAX,a)||!Num(d,1,200,h)||!Num(d,2,127,s)||!Num(d,3,127,c)||!Num(d,4,127,m))return false;
 state.account=static_cast<uint32_t>(a);state.high_water=static_cast<uint8_t>(h);state.scheduled=static_cast<uint8_t>(s);state.confirmed=static_cast<uint8_t>(c);state.delivered=static_cast<uint8_t>(m);
 found=event366_policy::ValidState(state,i.account);return found;
}
bool Schema(MySQL*d){if(!Sql(d,"SELECT ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event366_state','cn12_event366_mail') ORDER BY TABLE_NAME")||d->get_n_rows()!=2)return false;
 for(int n=0;n<2;++n){char engine[16]={};if(!d->fetch()||!d->is_valid_data(0)||!d->get_str(0,engine,sizeof(engine))||std::strcmp(engine,"InnoDB"))return false;}return true;}
bool EnsureState(MySQL*d,const Identity&i,int old_level,Transaction&tx){return Sql(d,"INSERT IGNORE INTO "+std::string(S)+"(campaign_id,server_group,character_id,account_id,high_water) SELECT "+N(kCampaign)+","+N(i.group)+","+N(i.character)+","+N(i.account)+","+N(old_level)+" FROM DUAL WHERE "+tx.Guard())&&tx.Same();}
bool MailExact(MySQL*d,const Identity&i,unsigned tier,bool&delivered,SIG_MAILBOX_SEND_NEW_MAIL::Request*saved=0){
 if(!Sql(d,"SELECT account_id,delivery_token,request_sha,request_image,delivered FROM "+std::string(M)+" WHERE "+MailKey(i,tier))||d->get_n_rows()!=1||!d->fetch())return false;
 uint64_t account=0,done=0;uint8_t token[16],hash[32],expected_token[16],actual_hash[32];SIG_MAILBOX_SEND_NEW_MAIL::Request request,expected;
 if(!Num(d,0,UINT32_MAX,account)||account!=i.account||!Blob(d,1,token,16)||!Blob(d,2,hash,32)||!Blob(d,3,&request,sizeof(request))||!Num(d,4,1,done)||!BuildToken(i,tier,expected_token)||std::memcmp(token,expected_token,16)||!Hash(&request,sizeof(request),actual_hash)||std::memcmp(hash,actual_hash,32)||!BuildCanonicalMail(i,tier,expected)||std::memcmp(&request,&expected,sizeof(expected)))return false;
 delivered=done!=0;if(saved)*saved=request;return true;
}
bool EnsureMail(MySQL*d,const Identity&i,unsigned tier,Transaction&tx){
 SIG_MAILBOX_SEND_NEW_MAIL::Request request;uint8_t token[16],hash[32];
 if(!BuildCanonicalMail(i,tier,request)||!BuildToken(i,tier,token)||!Hash(&request,sizeof(request),hash))return false;
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(M)+"(campaign_id,server_group,character_id,tier,account_id,delivery_token,request_sha,request_image) SELECT "+N(kCampaign)+","+N(i.group)+","+N(i.character)+","+N(tier)+","+N(i.account)+",UNHEX('"+Hex(token,16)+"'),UNHEX('"+Hex(hash,32)+"'),UNHEX('"+Hex(&request,sizeof(request))+"') FROM DUAL WHERE "+tx.Guard())||!tx.Same())return false;
 bool delivered=false;return MailExact(d,i,tier,delivered);
}
bool ScheduleIntent(MySQL*d,const Identity&i,int old_level,int new_level,bool top_login,SaveIntent*intent){
 Transaction tx(d);if(!tx.Begin()||!EnsureState(d,i,old_level,tx))return false;State state;bool found=false;
 if(!ReadState(d,i,state,found,true)||!found||!tx.Same())return false;
 uint8_t mask=top_login?64u:event366_policy::Crossing(old_level,new_level,state.high_water);
 mask=static_cast<uint8_t>(mask&~state.scheduled);
 for(unsigned tier=0;tier<7;++tier)if((mask&(1u<<tier))&&!EnsureMail(d,i,tier,tx))return false;
 if(!Sql(d,"UPDATE "+std::string(S)+" SET high_water=GREATEST(high_water,"+N(old_level)+"),scheduled_mask=scheduled_mask|"+N(static_cast<unsigned>(mask))+" WHERE "+Key(i)+" AND account_id="+N(i.account)+" AND "+tx.Guard())||!tx.Commit())return false;
 State persisted;if(!ReadState(d,i,persisted,found,false)||!found||(persisted.scheduled&mask)!=mask)return false;
 if(intent){intent->identity=i;intent->previous_level=old_level;intent->target_level=new_level;intent->prepared=true;}return true;
}
#ifndef EVENT366_CORE_TEST
bool Resolve(int uid,Identity&i){DBMgr*m=GlobalData::s_db_mgr;if(!m||(!m->isActiveGlobalDB()&&!G_CEnvironment()))return false;
 i.group=m->isActiveGlobalDB()?m->GetServerType(uid):G_CEnvironment()->get_server_group();return IdentityValid(i)&&(!m->isActiveGlobalDB()||i.group!=0);}
MySQL*StateDb(int group){DBMgr*m=GlobalData::s_db_mgr;return m&&group>=0&&group<18?m->GetDBHandleExact(DB_HANDLE_2,static_cast<ENUM_SERVER_GROUP>(group)):0;}
void Error(const char*phase,const Identity&i){LogManager::logFormat(1,__FILE__,__FUNCTION__,__LINE__,"[EVENT366] phase=%s char=%u group=%d reward_pending=1",phase,i.character,i.group);}
bool QueueMail(const Identity&i,unsigned tier,const SIG_MAILBOX_SEND_NEW_MAIL::Request&request){
 StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);*g<<128;*g<<-1;
 SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*out=reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*>(g.GetInBufferUntyped(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED)));if(!out)return false;std::memset(out,0,sizeof(*out));out->mail.request=request;
 out->context.magic=MAILBOX_PERSISTENCE_CONTEXT_MAGIC;out->context.version=1;out->context.consumer=9;out->context.server_group=i.group;out->context.receiver_charac_no=i.character;out->context.reward_item_id=event366_policy::Item(tier);
 if(!BuildToken(i,tier,out->context.delivery_token))return false;return q->put(MsgQueueMgr::DB_Q,g)==1;
}
bool QueuePending(MySQL*d,const Identity&i){State state;bool found=false;if(!ReadState(d,i,state,found,false))return false;if(!found)return true;bool all=true;
 for(unsigned tier=0;tier<7;++tier)if((state.confirmed&(1u<<tier))&&!(state.delivered&(1u<<tier))){bool delivered=false;SIG_MAILBOX_SEND_NEW_MAIL::Request request;
  if(!MailExact(d,i,tier,delivered,&request)){all=false;continue;}if(!delivered&&!QueueMail(i,tier,request))all=false;}
 return all;
}
bool ReadToken(int type,const char*text,int value){int i=0;float f=0;std::string s;DNFLEX_TOKEN t=ScanAll(&i,&f,&s);return static_cast<int>(t)==type&&(text?s==text:i==value);}
bool Tag(const char*s){return ReadToken(DNF_TOK_TYPE,s,0);}bool Int(int v){return ReadToken(DNF_TOK_DECIMAL,0,v);}bool String(const char*s){return ReadToken(DNF_TOK_STRING,s,0);}
bool Rule(){if(!loadRDARScriptFile("Event/","CharacRewardAsLevelEvent.evt"))return false;
 bool ok=Tag("[job]")&&Int(5)&&Tag("[reward]");
 for(unsigned tier=0;ok&&tier<7;++tier)ok=Tag("[level]")&&Int(event366_policy::Level(tier))&&Tag("[item]")&&Int(event366_policy::Item(tier))&&Int(1)&&Tag("[/item]");
 ok=ok&&Tag("[/reward]")&&Tag("[view reward]");for(unsigned tier=0;ok&&tier<7;++tier)ok=Int(event366_policy::Item(tier))&&Int(1);
 ok=ok&&Tag("[/view reward]")&&Tag("[already maxlev check time]")&&String("2015-03-26 06:00:00")&&Tag("[already maxlev reward info]")&&Int(10004929)&&Int(1)&&Tag("[/already maxlev reward info]")&&ReadToken(DNF_TOK_EOF,0,0);
 unloadRDARScriptFile();return ok;
}
bool Template(unsigned tier){CItem*p=G_CDataManager()?G_CDataManager()->find_item(event366_policy::Item(tier)):0;
 if(!p||!p->vtable_||!p->is_stackable()||p->getUsablePeriod()!=0||p->getExpirationDate()!=0)return false;
 Inven_Item item;item.item_id_=p->get_index();p->vtable_->make_item(p,item);item.set_add_info(1);if(item.IsCreatureItemType())return false;
 InvenItemMailRecord r;std::memset(&r,0,sizeof(r));item.ExportMailRecord(r);uint8_t guid[10]={};
 if(r.item_id!=event366_policy::Item(tier)||r.add_info!=1||r.avatar_flag||r.creature_flag||std::memcmp(r.item_guid,guid,10))return false;
 SIG_MAILBOX_SEND_NEW_MAIL::Request&out=templates[tier];std::memset(&out,0,sizeof(out));out.item_id=r.item_id;out.add_info=r.add_info;out.seal_flag=r.seal_flag;out.upgrade=r.item_attr;out.endurance=r.endurance;out.extend_info=r.extend_info;out.amplify_option=r.amplify_option;out.amplify_value=r.amplify_value;out.chronicle_value=r.chronicle_value;out.separate_upgrade=r.separate_upgrade;std::memcpy(out.random_option,r.random_option,14);
 return true;
}
#else
bool QueuePending(MySQL*,const Identity&){return true;}
#endif
bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,Identity&i,unsigned&tier){
 if(c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=1||c.consumer!=9||c.server_group<0||c.server_group>=18||!c.receiver_charac_no)return false;
 uint32_t words[4]={};for(unsigned w=0;w<4;++w)for(unsigned b=0;b<4;++b)words[w]|=static_cast<uint32_t>(c.delivery_token[w*4+b])<<(8*b);
 if(words[0]!=kTokenNamespace||words[1]!=kCampaign||words[2]!=c.receiver_charac_no||(words[3]>>16)!=static_cast<uint32_t>(c.server_group))return false;
 unsigned level=words[3]&65535u;for(tier=0;tier<7;++tier)if(level==static_cast<unsigned>(event366_policy::Level(tier)))break;
 if(tier>=7||c.reward_item_id!=event366_policy::Item(tier))return false;i.character=c.receiver_charac_no;i.group=c.server_group;i.account=0;return true;
}
bool Owner(MySQL*d,Identity&i){uint64_t account=0;return Sql(d,"SELECT account_id FROM "+std::string(S)+" WHERE "+Key(i)+" LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&Num(d,0,UINT32_MAX,account)&&account&&(i.account=static_cast<uint32_t>(account))!=0;}
}
bool BuildToken(const Identity&i,unsigned tier,uint8_t out[16]){if(!out||!IdentityValid(i)||tier>=7)return false;uint32_t words[4]={kTokenNamespace,kCampaign,i.character,(static_cast<uint32_t>(i.group)<<16)|static_cast<uint32_t>(event366_policy::Level(tier))};for(unsigned w=0;w<4;++w)for(unsigned b=0;b<4;++b)out[w*4+b]=static_cast<uint8_t>(words[w]>>(8*b));return true;}
bool BuildCanonicalMail(const Identity&i,unsigned tier,SIG_MAILBOX_SEND_NEW_MAIL::Request&out){if(!IdentityValid(i)||tier>=7||!ready.load())return false;out=templates[tier];if(out.item_id!=event366_policy::Item(tier)||out.add_info!=1)return false;
 std::memcpy(out.sender_charac_name,"Female Gunner Level",sizeof("Female Gunner Level"));std::memcpy(out.letter_text,"Event366 milestone reward",sizeof("Event366 milestone reward"));out.letter_text_length=sizeof("Event366 milestone reward")-1;out.receiver_charac_no=i.character;out.server_group=i.group;out.occ_time=15;return true;}
bool Ready(){return ready.load();}
bool PrepareCore(MySQL*d,const Identity&i,int proposed,bool open,SaveIntent&intent){intent=SaveIntent();if(!ready.load()||!IdentityValid(i)||!event366_policy::ValidLevel(proposed))return false;
 int saved=0,job=0;if(!Character(d,i,saved,job))return false;intent.identity=i;intent.previous_level=saved;intent.target_level=proposed;
 if(job!=5||!open||proposed<=saved)return true;
 if(!Schema(d))return false;return ScheduleIntent(d,i,saved,proposed,false,&intent);
}
bool ConfirmCore(MySQL*d,const Identity&i){State state;bool found=false;if(!ReadState(d,i,state,found,false))return false;if(!found)return true;
 int saved=0,job=0;if(!Character(d,i,saved,job)||job!=5)return false;Transaction tx(d);if(!tx.Begin()||!ReadState(d,i,state,found,true)||!found||!tx.Same())return false;
 const uint8_t confirmed=static_cast<uint8_t>(state.scheduled&event366_policy::Through(saved));
 if(!Sql(d,"UPDATE "+std::string(S)+" SET high_water=GREATEST(high_water,"+N(saved)+"),confirmed_mask=confirmed_mask|"+N(static_cast<unsigned>(confirmed))+" WHERE "+Key(i)+" AND account_id="+N(i.account)+" AND "+tx.Guard())||!tx.Commit())return false;
 return QueuePending(d,i);
}
bool LoginCore(MySQL*d,const Identity&i,bool open){if(!ready.load()||!IdentityValid(i))return false;int saved=0,job=0;if(!Character(d,i,saved,job))return false;if(job!=5)return true;
 if(open){if(!Schema(d)||!ScheduleIntent(d,i,saved,saved,event366_policy::LoginGift(job,saved,true)!=0,0))return false;}
 return ConfirmCore(d,i);
}
MailAuthorization AuthorizeCore(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){Identity i;unsigned tier=0;if(!d||!Ready()||!Context(c,i,tier)||!Owner(d,i))return kReject;
 State state;bool found=false;bool delivered=false;SIG_MAILBOX_SEND_NEW_MAIL::Request saved;if(!ReadState(d,i,state,found,false)||!found||!(state.confirmed&(1u<<tier))||!MailExact(d,i,tier,delivered,&saved)||std::memcmp(&saved,&r,sizeof(r)))return kReject;
 return delivered?kAlreadyDelivered:kReady;
}
bool MarkCore(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){if(AuthorizeCore(d,c,r)==kReject)return false;Identity i;unsigned tier=0;if(!Context(c,i,tier)||!Owner(d,i))return false;
 uint8_t hash[32];if(!Hash(&r,sizeof(r),hash))return false;Transaction tx(d);if(!tx.Begin())return false;
 if(!Sql(d,"UPDATE "+std::string(M)+" SET delivered=1 WHERE "+MailKey(i,tier)+" AND account_id="+N(i.account)+" AND request_sha=UNHEX('"+Hex(hash,32)+"') AND "+tx.Guard())||!tx.Same()||
 !Sql(d,"UPDATE "+std::string(S)+" SET delivered_mask=delivered_mask|"+N(1u<<tier)+" WHERE "+Key(i)+" AND account_id="+N(i.account)+" AND (confirmed_mask&"+N(1u<<tier)+")<>0 AND "+tx.Guard())||!tx.Commit())return false;
 bool done=false;return MailExact(d,i,tier,done)&&done;
}
#ifndef EVENT366_CORE_TEST
bool Initialize(bool mail_ready){if(initialized.exchange(true))return ready.load();if(!mail_ready||!Rule())return false;for(unsigned tier=0;tier<7;++tier)if(!Template(tier))return false;ready.store(true);return true;}
bool PrepareSave(int uid,const SIG_SAVE_CHARAC&p,SaveIntent&intent){intent=SaveIntent();if(!Ready()||!p.save_charac_info)return true;Identity i={p.account_id,p.charac_no,0};if(!Resolve(uid,i))return false;MySQL*d=StateDb(i.group);return PrepareCore(d,i,p.character_level,cn12_event11::runtime::IsScheduled(366,std::time(0)),intent);}
void ConfirmSave(const SaveIntent&i){if(!Ready()||!IdentityValid(i.identity))return;if(!ConfirmCore(StateDb(i.identity.group),i.identity))Error("confirm",i.identity);}
void RecoverAtLogin(int uid,uint32_t account,uint32_t character){if(!Ready())return;Identity i={account,character,0};if(!Resolve(uid,i))return;if(!LoginCore(StateDb(i.group),i,cn12_event11::runtime::IsScheduled(366,std::time(0))))Error("recover",i);}
MailAuthorization AuthorizeMail(MySQL*mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){return mail_db?AuthorizeCore(StateDb(c.server_group),c,r):kReject;}
bool MarkMailPersisted(MySQL*mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){return mail_db&&MarkCore(StateDb(c.server_group),c,r);}
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,bool persisted){Identity i;unsigned tier=0;if(Context(c,i,tier))LogManager::logFormat(1,__FILE__,__FUNCTION__,__LINE__,"[EVENT366] mail char=%u group=%d tier=%u persisted=%d",i.character,i.group,tier,persisted?1:0);}
bool BuildVisibleMailCondition(int uid,uint32_t character,bool letter,std::string&condition){condition.clear();Identity i={1,character,0};if(!Resolve(uid,i))return false;const std::string table=letter?"letter":"postal",token=table+".native_delivery_token_0828",hash=table+".native_delivery_payload_sha256_0828";std::string tokens;
 for(unsigned tier=0;tier<7;++tier){uint8_t b[16];if(!BuildToken(i,tier,b))return false;if(tier)tokens+=",";tokens+="UNHEX('"+Hex(b,16)+"')";}
 condition="("+token+" IS NULL OR "+token+" NOT IN ("+tokens+") OR EXISTS(SELECT 1 FROM "+std::string(M)+" e366 WHERE e366.campaign_id="+N(kCampaign)+" AND e366.server_group="+N(i.group)+" AND e366.character_id="+N(character)+" AND e366.delivery_token="+token+" AND e366.request_sha="+hash+" AND e366.delivered=1))";
 return true;
}
#endif
}
