#ifndef EVENT11_SHARED_MAIL_CORE_TEST
#include "old_data/db/mail/event11_tracked_mail.h"
#include "old_data/db/core/mysql.h"
#include "event11_special_mail.h"
#include "db_event425.h"
#include "event457_native.h"
#include "db_event116.h"
#include "event116_runtime.h"
#include "event366_reward.h"
#include "event11_remaining_mail.h"
#endif
#include <atomic>
#include <cstring>
#include <cstdio>

namespace event11_tracked_mail {
namespace {
std::atomic<unsigned> enabled(0u);
const char* const barrier="cn12_event11_mail_barrier";
bool Sql(MySQL*d,const std::string&q){return d&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Columns(MySQL*d,int n){return d&&n>0&&d->is_valid_col(n-1)&&!d->is_valid_col(n);}
std::string Number(unsigned long long n){char b[32];std::snprintf(b,sizeof(b),"%llu",n);return b;}
std::string Hex(const uint8_t*p,unsigned n){const char digits[]="0123456789abcdef";std::string s;for(unsigned i=0;i<n;++i){s+=digits[p[i]>>4];s+=digits[p[i]&15];}return s;}
bool Scalar(MySQL*d,const std::string&q,unsigned&out){return Sql(d,q)&&Columns(d,1)&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,out);}
bool Session(MySQL*d,unsigned&connection){
 unsigned autocommit=0;
 return Sql(d,"SELECT CONNECTION_ID(),@@autocommit")&&Columns(d,2)&&d->get_n_rows()==1&&d->fetch()&&
 d->get_uint(0,connection)&&connection&&d->get_uint(1,autocommit)&&autocommit==1;
}
bool Context(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c){
 return c.magic==MAILBOX_PERSISTENCE_CONTEXT_MAGIC&&c.version==MAILBOX_PERSISTENCE_CONTEXT_VERSION&&
 IsConsumer(c.consumer)&&MailboxPersistenceCorrelationValid(c)&&c.receiver_charac_no&&
 c.reward_item_id&&c.server_group>=0&&c.server_group<18;
}
std::string Key(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c){
 return "receiver_charac_no="+Number(c.receiver_charac_no)+" AND delivery_token=UNHEX('"+Hex(c.delivery_token,16)+"')";
}
bool Read(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const uint8_t sha[32],bool&completed){
 completed=false;unsigned consumer=0,group=0,done=0,version=0;uint8_t hash[32]={};
 if(!Sql(d,"SELECT consumer,server_group,payload_sha256,completed,schema_version FROM "+std::string(barrier)+" WHERE "+Key(c)+" LIMIT 2")||
 !Columns(d,5)||d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,consumer)||consumer!=c.consumer||
 !d->get_uint(1,group)||group!=static_cast<unsigned>(c.server_group)||
 d->get_binary_length(2)!=32||!d->get_binary(2,hash,32)||std::memcmp(hash,sha,32)||
 !d->get_uint(3,done)||done>1||!d->get_uint(4,version)||version!=1)return false;
 completed=done==1;return true;
}
// -1 means malformed/unavailable, 0 definitively absent, 1 validated.
int Probe(MySQL*d){
 unsigned count=0;
 if(!Scalar(d,"SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_event11_mail_barrier'",count))return -1;
 if(count==0)return 0;if(count!=1)return -1;
 if(!Scalar(d,"SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_event11_mail_barrier' AND ENGINE='InnoDB'",count)||count!=1)return -1;
 if(!Scalar(d,"SELECT COUNT(*) FROM information_schema.columns WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_event11_mail_barrier' AND ((COLUMN_NAME='receiver_charac_no' AND COLUMN_TYPE='int(10) unsigned') OR (COLUMN_NAME='delivery_token' AND DATA_TYPE='binary' AND CHARACTER_MAXIMUM_LENGTH=16) OR (COLUMN_NAME='consumer' AND COLUMN_TYPE='smallint(5) unsigned') OR (COLUMN_NAME='server_group' AND DATA_TYPE='int') OR (COLUMN_NAME='payload_sha256' AND DATA_TYPE='binary' AND CHARACTER_MAXIMUM_LENGTH=32) OR (COLUMN_NAME='completed' AND COLUMN_TYPE='tinyint(3) unsigned') OR (COLUMN_NAME='schema_version' AND COLUMN_TYPE='tinyint(3) unsigned'))",count)||count!=7)return -1;
 if(!Scalar(d,"SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_event11_mail_barrier' AND NON_UNIQUE=0 GROUP BY INDEX_NAME HAVING GROUP_CONCAT(COLUMN_NAME ORDER BY SEQ_IN_INDEX)='receiver_charac_no,delivery_token') event11_keys",count)||count!=1)return -1;
 if(!Sql(d,"SELECT receiver_charac_no,delivery_token,consumer,server_group,payload_sha256,completed,schema_version FROM cn12_event11_mail_barrier LIMIT 0")||!Columns(d,7)||d->get_n_rows()!=0)return -1;
 return 1;
}
}
bool IsConsumer(unsigned c){return c>=5&&c<=10;}
int ReplayResult(unsigned c){return IsConsumer(c)?-24000-static_cast<int>(c):-1;}
bool IsSuccessfulReply(unsigned c,int result){return IsConsumer(c)&&(result==0||result==ReplayResult(c));}
bool ConfigureVerifiedConsumers(unsigned mask){
 if(!CN12_EVENT11_MAIL_BARRIER_DEPLOYED||(mask&~0x7e0u))return false;
 enabled.store(mask);return true;
}
bool ConsumerEnabled(unsigned c){return IsConsumer(c)&&(enabled.load()&(1u<<c));}
bool SchemaReady(MySQL*d){return CN12_EVENT11_MAIL_BARRIER_DEPLOYED&&Probe(d)==1;}
bool Reserve(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const uint8_t sha[32]){
 if(!sha||!Context(c)||!ConsumerEnabled(c.consumer)||!SchemaReady(d))return false;
 unsigned connection=0;if(!Session(d,connection))return false;
 const std::string q="INSERT IGNORE INTO "+std::string(barrier)+
 "(receiver_charac_no,delivery_token,consumer,server_group,payload_sha256,completed,schema_version,created_at) SELECT "+
 Number(c.receiver_charac_no)+",UNHEX('"+Hex(c.delivery_token,16)+"'),"+Number(c.consumer)+","+Number(c.server_group)+
 ",UNHEX('"+Hex(sha,32)+"'),0,1,NOW() FROM DUAL WHERE CONNECTION_ID()="+Number(connection);
 // A retry may observe an uncertain accepted INSERT. Exact reread decides.
 (void)Sql(d,q);unsigned after=0;bool done=false;
 return Session(d,after)&&after==connection&&Read(d,c,sha,done);
}
Completion Complete(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const uint8_t sha[32]){
 if(!sha||!Context(c)||!ConsumerEnabled(c.consumer))return Failed;
 bool done=false;if(!Read(d,c,sha,done))return Failed;if(done)return Replay;
 unsigned connection=0;if(!Session(d,connection))return Failed;
 const bool accepted=Sql(d,"UPDATE "+std::string(barrier)+
 " SET completed=1,completed_at=NOW() WHERE "+Key(c)+" AND consumer="+Number(c.consumer)+
 " AND server_group="+Number(c.server_group)+" AND payload_sha256=UNHEX('"+Hex(sha,32)+
 "') AND schema_version=1 AND completed=0 AND CONNECTION_ID()="+Number(connection));
 const unsigned long long changed=d->getAffectedRowCount();
 unsigned after=0;if(!Session(d,after)||after!=connection||!Read(d,c,sha,done)||!done)return Failed;
 // Failed/ambiguous execution can only be replay: never manufacture first.
 if(!accepted)return Replay;
 if(changed>1)return Failed;
 return changed==1?First:Replay;
}
bool BuildVisibleMailCondition(MySQL*d,bool letter,std::string&condition){
 condition.clear();const int schema=Probe(d);
 if(schema<0)return false;
 if(schema==0){
   // This legacy-only state is forbidden for deployed consumers, including
   // restart/disablement. Default builds may never have created consumer5..9.
   if(CN12_EVENT11_MAIL_BARRIER_DEPLOYED||enabled.load()!=0)return false;
   condition="1=1";return true;
 }
 const std::string table=letter?"letter":"postal",receiver=table+(letter?".charac_no":".receive_charac_no"),
 token=table+".native_delivery_token_0828",hash=table+".native_delivery_payload_sha256_0828";
 const std::string match="b.receiver_charac_no="+receiver+" AND b.delivery_token="+token;
 condition="(NOT EXISTS(SELECT 1 FROM "+std::string(barrier)+" b WHERE "+match+
 ") OR EXISTS(SELECT 1 FROM "+std::string(barrier)+" b WHERE "+match+
 " AND b.consumer BETWEEN 5 AND 10 AND b.schema_version=1 AND b.payload_sha256="+hash+" AND b.completed=1))";
 return true;
}
#ifndef EVENT11_SHARED_MAIL_CORE_TEST
Authorization Authorize(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
 if(!Context(c)||!ConsumerEnabled(c.consumer)||!SchemaReady(d))return Denied;
 switch(c.consumer){
 case 5:{const event11_special_mail::MailAuthorization a=event11_special_mail::AuthorizeMail(d,c,r);
   return a==event11_special_mail::kMailReady?Ready:a==event11_special_mail::kMailAlreadyDelivered?AlreadyDelivered:Denied;}
 case 6:if(!event425_runtime::Ready()||!event425_db::MailPreflight(d,c,r))return Denied;
   return event425_db::MailAlreadyPersisted(d,c)?AlreadyDelivered:Ready;
 case 7:if(!event457_native::MailPreflight(d,c,r))return Denied;
   return event457_native::MailAlreadyPersisted(d,c)?AlreadyDelivered:Ready;
 case 8:{const event116_db::MailAuthorization a=event116_db::AuthorizeMail(d,c,r);
   return a==event116_db::MailReady?Ready:a==event116_db::MailAlreadyDelivered?AlreadyDelivered:Denied;}
 case 9:{const event366_reward::MailAuthorization a=event366_reward::AuthorizeMail(d,c,r);
   return a==event366_reward::kReady?Ready:a==event366_reward::kAlreadyDelivered?AlreadyDelivered:Denied;}
 case 10:{const auto a=event11_remaining_mail::AuthorizeMail(d,c,r);
   return a==event11_remaining_mail::Ready?Ready:a==event11_remaining_mail::AlreadyDelivered?AlreadyDelivered:Denied;}
 default:return Denied;
 }
}
bool MarkFeature(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
 switch(c.consumer){
 case 5:{const event11_special_mail::MailPersistResult m=event11_special_mail::MarkMailPersisted(d,c);
   return m==event11_special_mail::kPersistFirstDelivery||m==event11_special_mail::kPersistAlreadyDelivered;}
 case 6:return event425_db::MarkMailPersisted(d,c,r);
 case 7:return event457_native::MarkMailPersisted(d,c,r);
 case 8:return true; // Q6 Confirm alone advances phase after exact native receipt.
 case 9:return event366_reward::MarkMailPersisted(d,c,r);
 case 10:return event11_remaining_mail::MarkMailPersisted(d,c,r);
 default:return false;
 }
}
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,bool ok){
 switch(c.consumer){
 case 5:event11_special_mail::OnTrackedMailResult(c,ok);break;
 case 6:event425_runtime::OnTrackedMailResult(c,ok);break;
 case 7:event457_native::OnTrackedMailResult(c,ok);break;
 case 8:event116_runtime::OnTrackedMailResult(c,ok);break;
 case 9:event366_reward::OnTrackedMailResult(c,ok);break;
 case 10:event11_remaining_mail::OnTrackedMailResult(c,ok);break;
 default:break;
 }
}
#endif
}
