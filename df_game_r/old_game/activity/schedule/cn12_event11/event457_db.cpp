#include "event457_native.h"
#include "event11_schedule_runtime.h"
#ifndef EVENT457_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_mgr.h"
#include "infra/security/policy/checksum.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#endif
#include <cstring>
#include <ctime>
#include <sstream>
#include <string>
namespace event457_native {
namespace p=cn12_event457;
namespace {
const char*S="taiwan_login.cn12_event457_state";
const char*M="taiwan_login.cn12_event457_mail";
template<class T>std::string N(T v){std::ostringstream o;o<<v;return o.str();}
std::string Hex(const void*v,size_t n){const uint8_t*b=static_cast<const uint8_t*>(v);const char*h="0123456789abcdef";std::string s(n*2,'0');for(size_t i=0;i<n;++i){s[i*2]=h[b[i]>>4];s[i*2+1]=h[b[i]&15];}return s;}
bool Hash(const void*v,size_t n,uint8_t*out){CNChecksumSha256 h;return n<2147483647&&h.MakeChecksumFromMemory(static_cast<const unsigned char*>(v),static_cast<int>(n),out,32)==CHECKSUM_RESULT_OK;}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Num(MySQL*d,int col,uint64_t max,uint64_t&out){if(!d||!d->is_valid_data(col))return false;int n=d->get_binary_length(col);char b[24]={};if(n<1||n>=24||!d->get_str(col,b,24)||std::strlen(b)!=static_cast<size_t>(n))return false;uint64_t v=0;for(int i=0;i<n;++i){if(b[i]<'0'||b[i]>'9')return false;unsigned x=b[i]-'0';if(x>max||v>(max-x)/10)return false;v=v*10+x;}out=v;return true;}
bool Blob(MySQL*d,int col,void*out,size_t n){return d->is_valid_data(col)&&d->get_binary_length(col)==static_cast<int>(n)&&d->get_binary(col,out,static_cast<int>(n));}
bool Columns(MySQL*d,int n){return d&&d->is_valid_col(n-1)&&!d->is_valid_col(n);}
std::string Key(uint32_t account){return "campaign_id="+N(kCampaign)+" AND scope=1 AND account_id="+N(account);}
struct Transaction {
 MySQL*d;unsigned connection;bool active;explicit Transaction(MySQL*x):d(x),connection(0),active(false){}
 bool Identity(unsigned&out){uint64_t a=0,b=0;if(!Sql(d,"SELECT CONNECTION_ID(),@@autocommit")||!Columns(d,2)||d->get_n_rows()!=1||!d->fetch()||!Num(d,0,UINT32_MAX,a)||!a||!Num(d,1,1,b)||b!=1)return false;out=static_cast<unsigned>(a);return true;}
 bool Same(){unsigned c=0;return Identity(c)&&c==connection;}
 bool Begin(){if(!Identity(connection))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
 std::string Guard()const{return "CONNECTION_ID()="+N(connection);}
 bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
 ~Transaction(){if(active&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
};
bool Header(const Message&m){if(m.magic!=kMagic||m.version!=kVersion||m.campaign!=kCampaign||m.scope!=kAccountScope||m.group<0||m.group>=18)return false;
 if(m.operation==kMailAck)return m.user_idx==-1&&ValidMail(m.mail)&&m.group==static_cast<int>(m.mail.claim.group)&&m.character==m.mail.claim.recipient&&m.account==m.mail.claim.account;
 uint32_t day=0;return (m.operation==kVisit||m.operation==kChoose)&&m.user_idx>=0&&m.unique&&m.account&&m.character&&m.session&&m.request_serial&&p::BusinessDay(m.utc,&day)&&m.day==day&&m.day&&m.draw<100000;
}
bool Character(MySQL*d,const Message&m){uint64_t account=0;return Sql(d,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character)+" AND delete_flag=0 LIMIT 2")&&Columns(d,1)&&d->get_n_rows()==1&&d->fetch()&&Num(d,0,UINT32_MAX,account)&&account==m.account;}
bool Schema(MySQL*d){if(!Sql(d,"SELECT TABLE_NAME,ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event457_state','cn12_event457_mail') ORDER BY TABLE_NAME")||!Columns(d,2)||d->get_n_rows()!=2)return false;for(unsigned i=0;i<2;++i){char e[16]={};if(!d->fetch()||!d->get_str(1,e,16)||std::strcmp(e,"InnoDB"))return false;}return true;}
bool ValidState(const p::State&s){
 if(!s.account||s.accrued>4||s.revision==UINT64_MAX)return false;
 if(s.phase==p::kEmpty)return !s.day&&!s.item&&!s.base_count&&!s.accrued&&!s.recipient&&!s.group&&!s.revision;
 uint8_t out[16];if(!s.day||!s.revision||!p::BuildNotification(s,Rules(),out))return false;
 if(s.phase==p::kClaimPending||s.phase==p::kClaimed)return s.recipient&&s.group<18;
 return !s.recipient&&!s.group;
}
bool Read(MySQL*d,uint32_t account,p::State&out){
 if(!Sql(d,"SELECT day_key,item_id,base_count,accrued,recipient,origin_group,revision,phase FROM "+std::string(S)+" WHERE "+Key(account)+" FOR UPDATE")||!Columns(d,8)||d->get_n_rows()!=1||!d->fetch())return false;
 uint64_t v[8]={};for(unsigned i=0;i<8;++i)if(!Num(d,i,i==6?UINT64_MAX:UINT32_MAX,v[i]))return false;
 p::State s;s.account=account;s.day=v[0];s.item=v[1];s.base_count=v[2];s.accrued=v[3];s.recipient=v[4];s.group=v[5];s.revision=v[6];s.phase=static_cast<p::Phase>(v[7]);if(!ValidState(s))return false;out=s;return true;
}
bool Write(MySQL*d,const p::State&before,const p::State&after,Transaction&tx){
 if(!ValidState(before)||!ValidState(after)||before.account!=after.account||after.revision!=before.revision+1)return false;
 return Sql(d,"UPDATE "+std::string(S)+" SET day_key="+N(after.day)+",item_id="+N(after.item)+",base_count="+N(after.base_count)+",accrued="+N(after.accrued)+",recipient="+N(after.recipient)+",origin_group="+N(after.group)+",revision="+N(after.revision)+",phase="+N(static_cast<unsigned>(after.phase))+" WHERE "+Key(after.account)+" AND revision="+N(before.revision)+" AND "+tx.Guard())&&d->getAffectedRowCount()==1&&tx.Same();
}
bool ReadMail(MySQL*d,const uint8_t token[16],MailImage&out,uint32_t&persisted){
 if(!Sql(d,"SELECT mail_image,persisted FROM "+std::string(M)+" WHERE campaign_id="+N(kCampaign)+" AND scope=1 AND delivery_token=UNHEX('"+Hex(token,16)+"') LIMIT 2")||!Columns(d,2)||d->get_n_rows()!=1||!d->fetch())return false;
 uint64_t value=0;if(!Blob(d,0,&out,sizeof(out))||!Num(d,1,1,value)||!ValidMail(out)||std::memcmp(out.token,token,16))return false;persisted=value;return true;
}
bool StateMail(MySQL*d,const p::State&s,MailImage&mail,uint32_t&persisted){
 p::Claim c={s.account,s.day,s.recipient,s.group,s.item,s.base_count*(1u<<s.accrued),s.revision};MailImage wanted;
 return BuildCanonicalMail(c,wanted)&&ReadMail(d,wanted.token,mail,persisted)&&!std::memcmp(&wanted,&mail,sizeof(mail));
}
bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const MailImage&i){return c.magic==MAILBOX_PERSISTENCE_CONTEXT_MAGIC&&c.version==1&&c.consumer==kMailConsumer&&c.server_group==static_cast<int>(i.claim.group)&&c.receiver_charac_no==i.claim.recipient&&c.reward_item_id==i.claim.item&&!std::memcmp(c.delivery_token,i.token,16);}
bool AckCore(MySQL*d,Message&m){MailImage mail;uint32_t persisted=0;
 if(!ReadMail(d,m.mail.token,mail,persisted)||!persisted||std::memcmp(&mail,&m.mail,sizeof(mail))){m.code=kDenied;return true;}
 Transaction tx(d);p::State state;if(!tx.Begin()||!Read(d,mail.claim.account,state)||!tx.Same())return false;
 if(state.phase==p::kClaimPending){p::State next=state;p::ClaimProof proof={mail.claim,true};if(!p::ConfirmDelivery(&next,proof)){m.code=kConflict;return true;}if(!Write(d,state,next,tx))return false;state=next;}
 // A delayed ACK for a previously completed day is benign; it cannot mutate a new day.
 if(!tx.Commit())return false;m.state=state;m.code=kOk;return true;
}
#ifndef EVENT457_CORE_TEST
bool Send(const Message&m,MsgQueueMgr::QUEUE_IDX queue){StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);*g<<kSignal;*g<<m.user_idx;Message*out=reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;return q->put(queue,g)==1;}
#endif
}
const p::Rules& Rules(){static const p::Rules rules=[](){p::Rules r;const p::Reward v[]={{10088421,1,6000},{10088413,1,6000},{10088409,1,6000},{10088417,1,6000},{10088418,1,7000},{10088415,1,7000},{10088436,1,7000},{2600022,1,10000},{2600021,1,5000},{2660834,1,5000},{14,1,5000},{10000844,1,10000},{1,1,10000},{4473,1,10000}};r.rewards.assign(v,v+14);for(unsigned i=0;i<5;++i)r.multipliers[i]=1u<<i;return r;}();return rules;}
bool BuildCanonicalMail(const p::Claim&c,MailImage&out){
 if(!c.account||!c.day||!c.recipient||c.group>=18||!c.reserved_revision||c.reserved_revision==UINT64_MAX)return false;
 bool found=false;for(size_t i=0;i<Rules().rewards.size();++i)for(unsigned j=0;j<5;++j)if(c.item==Rules().rewards[i].item&&c.count==Rules().rewards[i].count*Rules().multipliers[j])found=true;if(!found)return false;
 MailImage image;std::memset(&image,0,sizeof(image));image.claim=c;SIG_MAILBOX_SEND_NEW_MAIL::Request&r=*reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL::Request*>(image.request);
 if(!CanonicalTemplate(c.item,r))return false;
 r.item_id=c.item;r.add_info=c.count;r.receiver_charac_no=c.recipient;r.server_group=c.group;r.occ_time=15;
 uint8_t domain[48]={};uint32_t magic=kMagic,scope=kAccountScope;std::memcpy(domain,&magic,4);std::memcpy(domain+4,&scope,4);std::memcpy(domain+8,&kCampaign,8);std::memcpy(domain+16,&c,sizeof(c));uint8_t hash[32];
 if(!Hash(domain,sizeof(domain),hash)||!Hash(image.request,sizeof(image.request),image.sha))return false;std::memcpy(image.token,hash,16);out=image;return true;
}
bool ValidMail(const MailImage&i){MailImage wanted;return BuildCanonicalMail(i.claim,wanted)&&!std::memcmp(&i,&wanted,sizeof(i));}
bool ProcessCore(MySQL*d,Message&m,uint32_t now,bool scheduled){
 m.code=kDatabaseError;if(!Ready()||!Header(m)||!Schema(d))return false;if(m.operation==kMailAck)return AckCore(d,m);
 uint32_t current_day=0;if(!p::BusinessDay(now,&current_day)||!Character(d,m)){m.code=kDenied;return true;}
 // A stale queue may recover an old pending mail, but must not create a new old-day choice.
 const bool open=scheduled&&m.day==current_day;
 Transaction tx(d);if(!tx.Begin())return false;
 if(!Sql(d,"INSERT IGNORE INTO "+std::string(S)+"(campaign_id,scope,account_id) SELECT "+N(kCampaign)+",1,"+N(m.account)+" FROM DUAL WHERE "+tx.Guard())||!tx.Same())return false;
 p::State state;if(!Read(d,m.account,state)||!tx.Same())return false;m.has_mail=0;m.mail_persisted=0;std::memset(&m.mail,0,sizeof(m.mail));
 if(state.phase==p::kClaimPending){
  if(!StateMail(d,state,m.mail,m.mail_persisted)||!tx.Same())return false;m.has_mail=1;
  if(m.mail_persisted){p::State next=state;p::ClaimProof proof={m.mail.claim,true};if(!p::ConfirmDelivery(&next,proof)||!Write(d,state,next,tx))return false;state=next;m.has_mail=0;}
 }
 if(m.operation==kVisit){
  p::State next=state;p::Reward sampled;if(!p::SelectReward(Rules(),m.draw,&sampled))return false;p::Result result=p::Visit(&next,m.account,m.day,Rules(),&sampled,open);
  if(result==p::kOk){if(next.revision!=state.revision&&!Write(d,state,next,tx))return false;state=next;}
  else if(result!=p::kPending&&result!=p::kNotOpen){m.code=kDenied;return true;}
 }else{
  if(state.revision!=m.expected_revision||state.phase!=p::kOpen||state.day!=m.day||!open){m.state=state;m.code=kConflict;return true;}
  p::State next=state;p::Claim claim={};p::Result result=p::Choose(&next,static_cast<p::Action>(m.action),m.day,m.character,m.group,Rules(),&claim,open);
  if(result!=p::kNeedsAtomicCommit){m.code=kDenied;return true;}
  if(m.action==p::kReceive){
   if(!BuildCanonicalMail(claim,m.mail))return false;
   if(!Sql(d,"INSERT INTO "+std::string(M)+"(campaign_id,scope,account_id,day_key,revision,delivery_token,payload_sha,mail_image) SELECT "+N(kCampaign)+",1,"+N(claim.account)+","+N(claim.day)+","+N(claim.reserved_revision)+",UNHEX('"+Hex(m.mail.token,16)+"'),UNHEX('"+Hex(m.mail.sha,32)+"'),UNHEX('"+Hex(&m.mail,sizeof(m.mail))+"') FROM DUAL WHERE "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same())return false;m.has_mail=1;
  }
  if(!Write(d,state,next,tx))return false;state=next;
 }
 if(!tx.Commit())return false;m.state=state;m.code=kOk;return true;
}
bool MailPreflight(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){MailImage mail;uint32_t persisted=0;return Ready()&&ReadMail(d,c.delivery_token,mail,persisted)&&Context(c,mail)&&!std::memcmp(mail.request,&r,sizeof(r));}
bool MailAlreadyPersisted(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c){MailImage mail;uint32_t persisted=0;return Ready()&&ReadMail(d,c.delivery_token,mail,persisted)&&persisted&&Context(c,mail);}
bool MarkMailPersisted(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
 if(!MailPreflight(d,c,r))return false;uint8_t hash[32];if(!Hash(&r,sizeof(r),hash))return false;
 if(!Sql(d,"UPDATE "+std::string(M)+" SET persisted=1 WHERE campaign_id="+N(kCampaign)+" AND scope=1 AND delivery_token=UNHEX('"+Hex(c.delivery_token,16)+"') AND payload_sha=UNHEX('"+Hex(hash,32)+"')"))return false;
 return MailAlreadyPersisted(d,c);
}
bool BuildVisibleMailCondition(bool letter,std::string&condition){
 const std::string table=letter?"letter":"postal",token=table+".native_delivery_token_0828",hash=table+".native_delivery_payload_sha256_0828";
 // Existing unrelated mail remains visible. A457 token is visible only after
 // the exact persisted payload was acknowledged by its own outbox owner.
 condition="(NOT EXISTS(SELECT 1 FROM "+std::string(M)+" e457 WHERE e457.delivery_token="+token+") OR EXISTS(SELECT 1 FROM "+std::string(M)+" e457 WHERE e457.delivery_token="+token+" AND e457.payload_sha="+hash+" AND e457.persisted=1))";return true;
}
#ifndef EVENT457_CORE_TEST
bool Queue(const Message&m){return Ready()&&Header(m)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool Database::dispatch(int signal,int uid,Stream*s){if(signal!=kSignal||!s||!DBDispatcher::dispatch(signal,uid,s)||s->length()!=sizeof(Message))return false;Message m;std::memcpy(&m,s->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
 MySQL*d=GlobalData::s_db_mgr?GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(m.group)):0;const uint32_t now=std::time(0);
 if(!d||!ProcessCore(d,m,now,cn12_event11::runtime::IsScheduled(457,now)))m.code=kDatabaseError;if(m.operation==kMailAck)return m.code==kOk;return Send(m,MsgQueueMgr::DISPATCH_Q);}
int Reply::dispatch_sig(CUser*u,char*b,int n){if(b&&n==sizeof(Message)){Message m;std::memcpy(&m,b,sizeof(m));OnDatabaseResult(u,m);}return 0;}
#endif
}
