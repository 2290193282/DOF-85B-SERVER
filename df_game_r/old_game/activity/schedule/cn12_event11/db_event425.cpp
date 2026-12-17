#include "db_event425.h"
#include "event11_schedule_runtime.h"
#include "common/config.h"
#ifndef EVENT425_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "old_data/db/inventory/db_inventory_mutation_barrier.h"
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
#include <limits>

namespace event425_db {
namespace {
const char*A="taiwan_login.cn12_event425_account";
const char*C="taiwan_login.cn12_event425_character";
const char*P="taiwan_login.cn12_event425_pending";
const char*R="taiwan_login.cn12_event425_clear_receipt";
const char*AR="taiwan_login.cn12_event425_account_clear";
const char*M="taiwan_login.cn12_event425_mail_outbox";
const event425::Rules rules={20,85,0,1,{5,15,30},{50,99},{10004573,10004573,10004573},{10004571,10004572}};
template<class T>std::string N(T value){std::ostringstream s;s<<value;return s.str();}
std::string Hex(const void*data,size_t n){const uint8_t*p=static_cast<const uint8_t*>(data);const char*h="0123456789abcdef";std::string s(n*2,'0');for(size_t i=0;i<n;++i){s[i*2]=h[p[i]>>4];s[i*2+1]=h[p[i]&15];}return s;}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Number(MySQL*d,int col,uint64_t max,uint64_t&out){
    if(!d||!d->is_valid_data(col))return false;int len=d->get_binary_length(col);char b[24]={};
    if(len<=0||len>=static_cast<int>(sizeof(b))||!d->get_str(col,b,sizeof(b))||std::strlen(b)!=static_cast<size_t>(len))return false;
    uint64_t v=0;for(int i=0;i<len;++i){if(b[i]<'0'||b[i]>'9')return false;unsigned x=b[i]-'0';if(x>max||v>(max-x)/10)return false;v=v*10+x;}out=v;return true;
}
bool Blob(MySQL*d,int col,void*out,size_t n){return d->is_valid_data(col)&&d->get_binary_length(col)==static_cast<int>(n)&&d->get_binary(col,out,static_cast<int>(n));}
#ifndef EVENT425_DB_CORE_TEST
MySQL* Db(int group){return GlobalData::s_db_mgr&&group>=0&&group<18?GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(group)):0;}
#endif
bool Digest(const void*p,size_t n,uint8_t*out){CNChecksumSha256 h;return n<=INT32_MAX&&h.MakeChecksumFromMemory(static_cast<const unsigned char*>(p),static_cast<int>(n),out,32)==CHECKSUM_RESULT_OK;}
std::string AccountKey(const Message&m){return "campaign_id="+N(kCampaign)+" AND account_id="+N(m.account_id);}
std::string CharacterKey(const Message&m){return "campaign_id="+N(kCampaign)+" AND server_group="+N(m.server_group)+" AND character_id="+N(m.character_id);}
std::string DayKey(const Message&m,uint32_t day){return CharacterKey(m)+" AND day_key="+N(day);}
struct Transaction {
    MySQL*d;unsigned id;bool active;
    explicit Transaction(MySQL*x):d(x),id(0),active(false){}
    bool Id(unsigned&out){uint64_t a=0,b=0;if(!Sql(d,"SELECT CONNECTION_ID(),@@autocommit")||d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,a)||!a||!Number(d,1,1,b)||b!=1)return false;out=static_cast<unsigned>(a);return true;}
    bool Same(){unsigned now=0;return id&&Id(now)&&now==id;}
    bool Begin(){if(!Id(id))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
    std::string Guard()const{return "CONNECTION_ID()="+N(id);}
    bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
    ~Transaction(){if(active&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
};
bool Header(const Message&m){
    if(m.magic!=kMagic||m.version!=kVersion||m.campaign_id!=kCampaign||m.server_group<0||m.server_group>=18)return false;
    if(m.operation==kMailAck)return m.user_idx==-1;
    return m.user_idx>=0&&m.unique_id&&m.account_id&&m.character_id&&m.session_token&&m.day&&m.day==event425::ActivityDay(m.utc_time);
}
bool Character(MySQL*d,const Message&m,bool level_gate){uint64_t account=0,level=0;
    return Sql(d,"SELECT m_id,lev FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+" AND delete_flag=0 LIMIT 2")&&
        d->get_n_rows()==1&&d->fetch()&&Number(d,0,UINT32_MAX,account)&&Number(d,1,255,level)&&account==m.account_id&&
        (!level_gate||(level>=20&&level<=85));
}
bool Schema(MySQL*d){
    if(!Sql(d,"SELECT TABLE_NAME,ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME IN ('cn12_event425_account','cn12_event425_character','cn12_event425_pending','cn12_event425_clear_receipt','cn12_event425_account_clear','cn12_event425_mail_outbox') ORDER BY TABLE_NAME")||d->get_n_rows()!=6)return false;
    for(int i=0;i<6;++i){char engine[16]={};if(!d->fetch()||!d->is_valid_data(1)||!d->get_str(1,engine,sizeof(engine))||std::strcmp(engine,"InnoDB"))return false;}return true;
}
bool EnsureRows(MySQL*d,const Message&m,Transaction&tx){
    return Sql(d,"INSERT IGNORE INTO "+std::string(A)+"(campaign_id,account_id) SELECT "+N(kCampaign)+","+N(m.account_id)+" FROM DUAL WHERE "+tx.Guard())&&tx.Same()&&
        Sql(d,"INSERT IGNORE INTO "+std::string(C)+"(campaign_id,server_group,character_id,account_id,day_key) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+","+N(m.day)+" FROM DUAL WHERE "+tx.Guard())&&tx.Same();
}
bool ReadCounters(MySQL*d,Message&m,bool lock){
    std::memset(&m.state,0,sizeof(m.state));m.state.day=m.day;m.state_version=0;
    if(!Sql(d,"SELECT clear_count,mail_mask FROM "+std::string(A)+" WHERE "+AccountKey(m)+(lock?" FOR UPDATE":"")))return false;
    if(d->get_n_rows()){uint64_t count=0,mask=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,255,count)||!Number(d,1,3,mask))return false;m.state.account_count=count;m.state.account_mail_mask=mask;}
    if(!Sql(d,"SELECT account_id,clear_count,claimed_mask,state_version FROM "+std::string(C)+" WHERE "+DayKey(m,m.day)+(lock?" FOR UPDATE":"")))return false;
    if(d->get_n_rows()){uint64_t account=0,count=0,mask=0,version=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,account)||account!=m.account_id||!Number(d,1,255,count)||!Number(d,2,7,mask)||!Number(d,3,UINT64_MAX,version))return false;m.state.character_count=count;m.state.character_claim_mask=mask;m.state_version=version;}
    return true;
}
bool ReadPending(MySQL*d,Message&m,bool lock){
    m.phase=kNone;m.reservation_token=0;std::memset(&m.plan,0,sizeof(m.plan));
    if(!Sql(d,"SELECT account_id,reservation_token,phase,plan FROM "+std::string(P)+" WHERE "+CharacterKey(m)+(lock?" FOR UPDATE":"")))return false;
    if(d->get_n_rows()==0)return true;
    uint64_t account=0,token=0,phase=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,account)||account!=m.account_id||!Number(d,1,UINT64_MAX,token)||!Number(d,2,2,phase))return false;
    m.phase=phase;m.reservation_token=token;if(!phase)return !token;
    return token&&Blob(d,3,&m.plan,sizeof(m.plan))&&ValidPlan(m.plan)&&m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id;
}
bool ReadMail(MySQL*d,Message&m){
    m.mail_mask=0;std::memset(m.mail,0,sizeof(m.mail));
    if(!Sql(d,"SELECT tier,mail_image,persisted FROM "+std::string(M)+" WHERE "+AccountKey(m)+" ORDER BY tier LIMIT 3")||d->get_n_rows()>2)return false;
    unsigned seen=0;int n=d->get_n_rows();if(n<0)return false;
    for(int i=0;i<n;++i){uint64_t tier=0,persisted=0;if(!d->fetch()||!Number(d,0,1,tier)||(seen&(1u<<tier))||!Blob(d,1,&m.mail[tier],sizeof(MailImage))||!Number(d,2,1,persisted)||!ValidMail(m.mail[tier],m.account_id,tier))return false;
        seen|=1u<<tier;if(persisted)m.state.account_mail_mask|=1u<<tier;else m.mail_mask|=1u<<tier;}
    return true;
}
bool Persisted(const Plan&p,bool after){return inventory_mutation_barrier::HasExactPersistedInventoryImageAndEventCoin(p.origin_group,p.origin_character,after?p.after_sha:p.before_sha,p.event_coin);}
bool Finalize(MySQL*d,Message&m){
    const Message requested=m;Transaction tx(d);Message locking=m;locking.day=requested.plan.day;
    if(!tx.Begin()||!ReadCounters(d,locking,true)||!tx.Same()||!ReadPending(d,m,true)||!tx.Same())return false;
    if(m.phase==kNone||m.reservation_token!=requested.reservation_token||std::memcmp(&m.plan,&requested.plan,sizeof(Plan))){m.code=kConflict;return true;}
    if(m.phase==kCommitted){if(!tx.Commit())return false;m.code=kOk;return ReadCounters(d,m,false)&&ReadMail(d,m);}
    if(!Persisted(m.plan,true)){m.code=kPending;return true;}
    const uint8_t mask=m.plan.claim_mask;
    if(!Sql(d,"UPDATE "+std::string(C)+" SET claimed_mask=claimed_mask|"+N(static_cast<unsigned>(mask))+",state_version=state_version+1 WHERE "+DayKey(m,m.plan.day)+" AND account_id="+N(m.account_id)+" AND state_version<18446744073709551615 AND (claimed_mask&"+N(static_cast<unsigned>(mask))+")=0 AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||
       !Sql(d,"UPDATE "+std::string(P)+" SET phase=2 WHERE "+CharacterKey(m)+" AND reservation_token="+N(m.reservation_token)+" AND phase=1 AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
    m.phase=kCommitted;m.code=kOk;return ReadCounters(d,m,false)&&ReadMail(d,m);
}
bool Load(MySQL*d,Message&m){
    if(!Character(d,m,false)||!ReadCounters(d,m,false)||!ReadPending(d,m,false))return false;
    if(m.phase==kPrepared){if(Persisted(m.plan,true)){if(!Finalize(d,m))return false;}else if(!Persisted(m.plan,false)){m.code=kConflict;return true;}}
    if(!ReadMail(d,m))return false;m.code=kOk;return true;
}
bool Prepare(MySQL*d,Message&m){
    const Message requested=m;
    if(!Character(d,m,true)||m.day!=event425::ActivityDay(static_cast<uint32_t>(std::time(0)))||!cn12_event11::runtime::IsScheduled(425,std::time(0))||!ValidPlan(m.plan)||m.plan.day!=m.day||m.plan.origin_group!=m.server_group||m.plan.origin_character!=m.character_id){m.code=kUnavailable;return true;}
    Transaction tx(d);if(!tx.Begin()||!EnsureRows(d,m,tx)||!ReadCounters(d,m,true)||!tx.Same())return false;
    uint8_t claim=0;if(m.state_version!=requested.expected_version||!event425::ClaimMask(rules,m.state,requested.selector,&claim)||claim!=requested.plan.claim_mask){m.code=kUnavailable;return true;}
    if(!Sql(d,"INSERT IGNORE INTO "+std::string(P)+"(campaign_id,server_group,character_id,account_id) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.account_id)+" FROM DUAL WHERE "+tx.Guard())||!tx.Same()||!ReadPending(d,m,true)||!tx.Same())return false;
    if(m.phase==kPrepared){if(!tx.Commit())return false;m.code=kPending;return true;}
    if(m.reservation_token==UINT64_MAX||!Persisted(requested.plan,false)){m.code=kConflict;return true;}
    const uint64_t token=m.reservation_token+1;
    if(!Sql(d,"UPDATE "+std::string(P)+" SET phase=1,reservation_token="+N(token)+",plan=UNHEX('"+Hex(&requested.plan,sizeof(Plan))+"') WHERE "+CharacterKey(m)+" AND phase<>1 AND reservation_token="+N(m.reservation_token)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Commit())return false;
    m.plan=requested.plan;m.phase=kPrepared;m.reservation_token=token;m.code=kOk;return true;
}
bool Clear(MySQL*d,Message&m){
    const Message requested=m;
    if(!m.clear_key||m.dungeon_index<0||m.level<20||m.level>85||!cn12_event11::runtime::IsScheduled(425,m.utc_time)||!Character(d,m,true)||!ValidMail(m.mail[0],m.account_id,0)||!ValidMail(m.mail[1],m.account_id,1)){m.code=kUnavailable;return true;}
    Transaction tx(d);if(!tx.Begin()||!EnsureRows(d,m,tx)||!ReadCounters(d,m,true)||!tx.Same())return false;
    const std::string receipt=CharacterKey(m)+" AND clear_key="+N(m.clear_key);
    if(!Sql(d,"SELECT account_id,day_key,dungeon_index,clear_time FROM "+std::string(R)+" WHERE "+receipt+" FOR UPDATE"))return false;
    if(d->get_n_rows()){
        uint64_t a=0,b=0,c=0,t=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,UINT32_MAX,a)||!Number(d,1,UINT32_MAX,b)||!Number(d,2,INT32_MAX,c)||!Number(d,3,INT32_MAX,t)||a!=m.account_id||b!=m.day||c!=static_cast<uint32_t>(m.dungeon_index)||t!=m.utc_time){m.code=kConflict;return true;}
        if(!tx.Commit())return false;return Load(d,m);
    }
    const std::string account_receipt=AccountKey(m)+" AND clear_key="+N(m.clear_key);
    if(!Sql(d,"SELECT dungeon_index FROM "+std::string(AR)+" WHERE "+account_receipt+" FOR UPDATE"))return false;
    const bool first_account_clear=d->get_n_rows()==0;
    if(!first_account_clear){uint64_t dungeon=0;if(d->get_n_rows()!=1||!d->fetch()||!Number(d,0,INT32_MAX,dungeon)||dungeon!=static_cast<uint32_t>(m.dungeon_index)){m.code=kConflict;return true;}}
    if(m.state_version==UINT64_MAX)return false;
    unsigned before=m.state.account_count,after=first_account_clear&&before<255?before+1:before;
    if(!Sql(d,"INSERT INTO "+std::string(R)+"(campaign_id,server_group,character_id,clear_key,account_id,day_key,dungeon_index,clear_time) SELECT "+N(kCampaign)+","+N(m.server_group)+","+N(m.character_id)+","+N(m.clear_key)+","+N(m.account_id)+","+N(m.day)+","+N(m.dungeon_index)+","+N(m.utc_time)+" FROM DUAL WHERE "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same())return false;
    if(first_account_clear&&(!Sql(d,"INSERT INTO "+std::string(AR)+"(campaign_id,account_id,clear_key,dungeon_index) SELECT "+N(kCampaign)+","+N(m.account_id)+","+N(m.clear_key)+","+N(m.dungeon_index)+" FROM DUAL WHERE "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same()||
       !Sql(d,"UPDATE "+std::string(A)+" SET clear_count=LEAST(clear_count+1,255) WHERE "+AccountKey(m)+" AND "+tx.Guard())||!tx.Same()))return false;
    if(!Sql(d,"UPDATE "+std::string(C)+" SET clear_count=LEAST(clear_count+1,255),state_version=state_version+1 WHERE "+DayKey(m,m.day)+" AND account_id="+N(m.account_id)+" AND state_version="+N(m.state_version)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same())return false;
    for(unsigned tier=0;tier<2;++tier){if(before>=static_cast<unsigned>(rules.account_threshold[tier])||after<static_cast<unsigned>(rules.account_threshold[tier]))continue;
        const MailImage&mail=requested.mail[tier];const SIG_MAILBOX_SEND_NEW_MAIL::Request*req=reinterpret_cast<const SIG_MAILBOX_SEND_NEW_MAIL::Request*>(mail.request);
        if(req->server_group!=m.server_group||static_cast<uint32_t>(req->receiver_charac_no)!=m.character_id)return false;
        if(!Sql(d,"INSERT INTO "+std::string(M)+"(campaign_id,account_id,tier,origin_group,receiver_character,delivery_token,payload_sha,mail_image) SELECT "+N(kCampaign)+","+N(m.account_id)+","+N(tier)+","+N(m.server_group)+","+N(m.character_id)+",UNHEX('"+Hex(mail.token,16)+"'),UNHEX('"+Hex(mail.payload_sha,32)+"'),UNHEX('"+Hex(&mail,sizeof(mail))+"') FROM DUAL WHERE "+tx.Guard())||d->getAffectedRowCount()!=1||!tx.Same())return false;
    }
    if(!tx.Commit())return false;return Load(d,m);
}
bool MailRow(MySQL*d,const uint8_t*token,uint32_t&account,unsigned&tier,MailImage&image,unsigned&persisted){
    if(!Sql(d,"SELECT account_id,tier,mail_image,persisted FROM "+std::string(M)+" WHERE campaign_id="+N(kCampaign)+" AND delivery_token=UNHEX('"+Hex(token,16)+"') LIMIT 2")||d->get_n_rows()!=1||!d->fetch())return false;
    uint64_t a=0,t=0,p=0;if(!Number(d,0,UINT32_MAX,a)||!a||!Number(d,1,1,t)||!Blob(d,2,&image,sizeof(image))||!Number(d,3,1,p)||!ValidMail(image,a,t)||std::memcmp(token,image.token,16))return false;
    account=a;tier=t;persisted=p;return true;
}
bool Ack(MySQL*d,const Message&m){uint32_t account=0;unsigned tier=0,persisted=0;MailImage mail;
    if(!MailRow(d,m.mail[0].token,account,tier,mail,persisted)||!persisted)return false;
    const SIG_MAILBOX_SEND_NEW_MAIL::Request*req=reinterpret_cast<const SIG_MAILBOX_SEND_NEW_MAIL::Request*>(mail.request);
    if(req->server_group!=m.server_group||static_cast<uint32_t>(req->receiver_charac_no)!=m.character_id)return false;
    return Sql(d,"UPDATE "+std::string(A)+" SET mail_mask=mail_mask|"+N(1u<<tier)+" WHERE campaign_id="+N(kCampaign)+" AND account_id="+N(account));
}
#ifndef EVENT425_DB_CORE_TEST
bool Send(const Message&m,int queue){StreamPool*p=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!p||!q)return false;
    Stream*s=p->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);*g<<kSignal;*g<<m.user_idx;
    Message*out=reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;
    return queue<0?legacy_feature_fence::QueueAfterLegacy(static_cast<legacy_feature_fence::FenceKind>(kFenceKind),g):q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),g)==1;}
#endif
}
bool HashPlan(Plan&p){return Digest(&p,offsetof(Plan,plan_sha),p.plan_sha);}
bool ValidPlan(const Plan&p){
    if(p.origin_group<0||p.origin_group>=18||!p.origin_character||!p.day||p.reserved||!p.claim_mask||p.claim_mask>7||!p.slot_count||p.slot_count>3||p.slot_count>event425::BitCount(p.claim_mask)||!std::memcmp(p.before_sha,p.after_sha,32))return false;
    unsigned added=0;
    for(unsigned i=0;i<3;++i){const Slot&s=p.slots[i];if(i>=p.slot_count){const Slot zero={};if(std::memcmp(&s,&zero,sizeof(s)))return false;continue;}
        if(s.slot>=oldsrv::config::kMainInventoryPrimaryItemCount)return false;
        for(unsigned j=0;j<i;++j)if(s.slot==p.slots[j].slot)return false;
        int32_t before=0,after=0,before_count=0,after_count=0;std::memcpy(&before,s.before+2,4);std::memcpy(&after,s.after+2,4);std::memcpy(&before_count,s.before+7,4);std::memcpy(&after_count,s.after+7,4);
        // Actual packed10004573 stack limit=3. Allow native merges but only
        // the add_info field may change in an existing canonical item.
        if(after!=event425::kPersonalReward||before_count<0||after_count<1||after_count>3||after_count<=before_count)return false;
        if(before==0){if(before_count!=0)return false;}
        else if(before!=event425::kPersonalReward||before_count<1||before_count>3||std::memcmp(s.before,s.after,7)||std::memcmp(s.before+11,s.after+11,kItemBytes-11))return false;
        added+=static_cast<unsigned>(after_count-before_count);
    }
    if(added!=event425::BitCount(p.claim_mask))return false;
    Plan copy=p;return HashPlan(copy)&&!std::memcmp(copy.plan_sha,p.plan_sha,32);
}
bool MakeMailToken(uint32_t account,unsigned tier,uint8_t token[16]){
    if(!account||tier>1||!token)return false;uint8_t input[20]={};const uint32_t domain=kMagic;
    std::memcpy(input,&domain,4);std::memcpy(input+4,&kCampaign,8);std::memcpy(input+12,&account,4);std::memcpy(input+16,&tier,4);
    uint8_t hash[32];if(!Digest(input,sizeof(input),hash))return false;std::memcpy(token,hash,16);return true;
}
bool ValidMail(const MailImage&i,uint32_t account,unsigned tier){
    uint8_t token[16],hash[32];if(!MakeMailToken(account,tier,token)||std::memcmp(token,i.token,16)||!Digest(i.request,sizeof(i.request),hash)||std::memcmp(hash,i.payload_sha,32))return false;
    const SIG_MAILBOX_SEND_NEW_MAIL::Request&r=*reinterpret_cast<const SIG_MAILBOX_SEND_NEW_MAIL::Request*>(i.request);
    return r.item_id==static_cast<uint32_t>(rules.account_item[tier])&&r.add_info==1&&r.receiver_charac_no>0&&r.server_group>=0&&r.server_group<18&&r.sender_charac_no==0&&r.gold==0&&!r.avatar_flag&&!r.creature_flag&&!r.db_work&&!r.unlimit_flag&&r.occ_time==15&&!r.old_letter_id&&
        !std::memcmp(r.sender_charac_name,"Chronicle Reward",sizeof("Chronicle Reward"))&&r.letter_text_length==sizeof("Chronicle milestone")-1&&!std::memcmp(r.letter_text,"Chronicle milestone",sizeof("Chronicle milestone"));
}
bool MailPreflight(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
    if(c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=1||c.consumer!=kMailConsumer||c.server_group!=r.server_group||c.receiver_charac_no!=static_cast<uint32_t>(r.receiver_charac_no)||c.reward_item_id!=r.item_id)return false;
    uint32_t account=0;unsigned tier=0,persisted=0;MailImage image;
    return MailRow(d,c.delivery_token,account,tier,image,persisted)&&!std::memcmp(image.request,&r,sizeof(r));
}
bool MailAlreadyPersisted(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c){
    if(c.magic!=MAILBOX_PERSISTENCE_CONTEXT_MAGIC||c.version!=1||c.consumer!=kMailConsumer)return false;
    uint32_t a=0;unsigned t=0,p=0;MailImage i;if(!MailRow(d,c.delivery_token,a,t,i,p)||p!=1)return false;
    const SIG_MAILBOX_SEND_NEW_MAIL::Request&r=*reinterpret_cast<const SIG_MAILBOX_SEND_NEW_MAIL::Request*>(i.request);
    return r.server_group==c.server_group&&static_cast<uint32_t>(r.receiver_charac_no)==c.receiver_charac_no&&r.item_id==c.reward_item_id;
}
bool MarkMailPersisted(MySQL*d,const SIG_MAILBOX_PERSISTENCE_CONTEXT&c,const SIG_MAILBOX_SEND_NEW_MAIL::Request&r){
    if(!MailPreflight(d,c,r))return false;
    uint8_t hash[32];if(!Digest(&r,sizeof(r),hash))return false;
    if(!Sql(d,"UPDATE "+std::string(M)+" SET persisted=1 WHERE campaign_id="+N(kCampaign)+" AND delivery_token=UNHEX('"+Hex(c.delivery_token,16)+"') AND payload_sha=UNHEX('"+Hex(hash,32)+"')"))return false;
    return MailAlreadyPersisted(d,c);
}
#ifndef EVENT425_DB_CORE_TEST
bool Queue(const Message&m){return Header(m)&&(m.operation==kLoad||m.operation==kClear||m.operation==kMailAck)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueueFenced(const Message&m){return Header(m)&&ValidPlan(m.plan)&&(m.operation==kPrepare||m.operation==kFinalize)&&Send(m,-1);}
bool ValidateFenceEnvelope(const uint8_t*b,size_t bytes){if(!b||bytes!=sizeof(Message)+8)return false;int signal=0,uid=0;Message m;std::memcpy(&signal,b,4);std::memcpy(&uid,b+4,4);std::memcpy(&m,b+8,sizeof(m));
    return signal==kSignal&&uid==m.user_idx&&Header(m)&&ValidPlan(m.plan)&&m.plan.origin_group==m.server_group&&m.plan.origin_character==m.character_id&&
        ((m.operation==kPrepare&&!m.reservation_token&&m.phase==kNone)||(m.operation==kFinalize&&m.reservation_token&&m.phase==kPrepared));}
bool Database::dispatch(int signal,int uid,Stream*s){if(signal!=kSignal||!s||!DBDispatcher::dispatch(signal,uid,s)||s->length()!=sizeof(Message))return false;Message m;std::memcpy(&m,s->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
    MySQL*d=Db(m.server_group);m.code=kDatabaseError;bool done=false;if(d&&Schema(d)){switch(m.operation){case kLoad:done=Load(d,m);break;case kClear:done=Clear(d,m);break;case kPrepare:done=Prepare(d,m);break;case kFinalize:done=Finalize(d,m);break;case kMailAck:return Ack(d,m);default:break;}}
    if(!done)m.code=kDatabaseError;return Send(m,MsgQueueMgr::DISPATCH_Q);}
int Reply::dispatch_sig(CUser*u,char*p,int n){if(p&&n==sizeof(Message)){Message m;std::memcpy(&m,p,sizeof(m));event425_runtime::OnDatabaseResult(u,m);}return 0;}
#endif
}
