#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "common/config.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/security/policy/checksum.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <memory>
#include <sstream>
#include <vector>
#include <zlib.h>

namespace raid {
bool EnsureInventoryRewardOverflowMail(MySQL*,unsigned long long,
    const raid_phase_reward_delivery::Message&,const raid_phase_reward_delivery::Entry&,const char*);
}
namespace raid_inventory_reward {
namespace {
const char* const kTable="raid_phase_inventory_reward";
const unsigned kPrimary=oldsrv::config::kMainInventoryPrimaryItemCount*61;
const unsigned kExpanded=kInventoryBytes-kPrimary;
typedef std::vector<unsigned char> Bytes;
template<class T> std::string N(T n){std::ostringstream s;s<<n;return s.str();}
bool Zero(const void* p,size_t n){const unsigned char* b=static_cast<const unsigned char*>(p);for(size_t i=0;i<n;++i)if(b[i])return false;return true;}
std::string Hex(const void* p,size_t n){const unsigned char* b=static_cast<const unsigned char*>(p);const char* d="0123456789abcdef";std::string s(n*2,0);for(size_t i=0;i<n;++i){s[i*2]=d[b[i]>>4];s[i*2+1]=d[b[i]&15];}return s;}
bool Sql(MySQL* d,const std::string& q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool Owner(const Plan& p){return p.account_id&&p.charac_no&&p.server_group>=0&&p.server_group<18&&p.reserved[0]==1&&!p.reserved[1]&&!p.reserved[2];}
bool ValidPlan(const Plan& p){
    if(!Owner(p)||p.phase>1||p.entry_count>4||Zero(p.grant_token,16))return false;
    for(unsigned i=0;i<4;++i){
        const raid_phase_reward_delivery::Entry& e=p.entries[i];
        if(i>=p.entry_count){if(!Zero(&e,sizeof(e)))return false;continue;}
        if(e.reserved||e.item.item_id_<0||e.gold>INT_MAX)return false;
        if(!e.item.item_id_){if(!e.gold||!Zero(&e.item,sizeof(e.item)))return false;}
        else {
            // CStackableItem::make_item emits 3 for materials (including the
            // Raid ore), 4 for quest items, 9/10 for the other main-bag tabs.
            // These are canonical Inven_Item categories, NOT inventory IDs.
            // Keep avatar/creature/unknown records out of the main-bag owner.
            switch(e.item.item_category_){
                case 1:case 2:case 3:case 4:case 9:case 10:break;
                default:return false;
            }
            if(e.item.IsCreatureItemType()||e.item.isAvatarItemType())return false;
        }
    }
    return true;
}
Plan Canonical(Plan p){p.reply_user_idx=0;p.operation=1;p.result=0;p.delivered_mask=0;return p;}
bool SamePlan(const Plan& a,const Plan& b){const Plan ca=Canonical(a),cb=Canonical(b);return !std::memcmp(&ca,&cb,sizeof(ca));}
bool Digest(const void* p,size_t n,unsigned char (&out)[32]){CNChecksumSha256 h;return h.MakeChecksumFromMemory(static_cast<const unsigned char*>(p),static_cast<int>(n),out,32)==CHECKSUM_RESULT_OK;}
bool Compress(const void* p,unsigned n,Bytes& out){uLongf size=compressBound(n);out.assign(size+4,0);std::memcpy(out.data(),&n,4);if(compress2(out.data()+4,&size,static_cast<const Bytef*>(p),n,Z_DEFAULT_COMPRESSION)!=Z_OK)return false;out.resize(size+4);return true;}
bool Decode(const Bytes& encoded,unsigned size,Bytes& out,bool exact){
    out.assign(size,0);if(encoded.empty())return !exact;
    if(encoded.size()<4||encoded.size()>compressBound(size)+4)return false;
    unsigned n=0;std::memcpy(&n,encoded.data(),4);n&=0x3fffffff;
    if(n>size||(exact&&n!=size)||(!exact&&n%61))return false;
    uLongf length=n;return uncompress(out.data(),&length,encoded.data()+4,encoded.size()-4)==Z_OK&&length==n;
}
bool ReadBytes(MySQL* d,int col,unsigned cap,Bytes& b){int n=d->get_binary_length(col);if(n<0||static_cast<unsigned>(n)>cap)return false;b.assign(n,0);return !n||d->get_binary(col,b.data(),n);}
struct Connection {
    MySQL* db;unsigned id;
    explicit Connection(MySQL* d):db(d),id(0){}
    bool ReadId(unsigned& n){unsigned autocommit=0;return Sql(db,"SELECT CONNECTION_ID(),@@autocommit")&&db->get_n_rows()==1&&db->fetch()&&db->get_uint(0,n)&&n&&db->get_uint(1,autocommit)&&autocommit==1;}
    bool Pin(){return ReadId(id);}
    bool Same(){unsigned n=0;return id&&ReadId(n)&&n==id;}
    std::string Guard()const{return "CONNECTION_ID()="+N(id);}
};
struct Lock {
    Connection& c;std::string name;bool held;
    Lock(Connection& d,const Plan& p):c(d),name("raidbag:"+N(p.server_group)+":"+N(p.charac_no)),held(false){}
    bool Acquire(){unsigned yes=0;held=c.Same()&&Sql(c.db,"SELECT GET_LOCK('"+name+"',0)")&&c.db->fetch()&&c.db->get_uint(0,yes)&&yes==1&&c.Same();return held;}
    ~Lock(){if(held&&c.Same())(void)Sql(c.db,"SELECT RELEASE_LOCK('"+name+"')");}
};
bool SetBlob(Connection& c,const char* variable,const void* data,size_t n){
    if(!c.Same()||!Sql(c.db,"SET @"+std::string(variable)+"=''"))return false;
    const unsigned char* p=static_cast<const unsigned char*>(data);
    for(size_t off=0;off<n;off+=8000){const size_t count=std::min<size_t>(8000,n-off);
        if(!c.Same()||!Sql(c.db,"SET @"+std::string(variable)+"=CONCAT(@"+variable+",UNHEX('"+Hex(p+off,count)+"'))"))return false;}
    Bytes check;
    return c.Same()&&Sql(c.db,"SELECT @"+std::string(variable))&&c.db->fetch()&&ReadBytes(c.db,0,static_cast<unsigned>(n),check)&&check.size()==n&&(!n||!std::memcmp(check.data(),data,n))&&c.Same();
}
std::string Key(const Plan& p){return "server_group="+N(p.server_group)+" AND m_id="+N(p.account_id)+" AND charac_no="+N(p.charac_no)+" AND token0="+N(p.grant_token[0])+" AND token1="+N(p.grant_token[1])+" AND token2="+N(p.grant_token[2])+" AND token3="+N(p.grant_token[3])+" AND phase="+N(unsigned(p.phase));}
bool CharacterOwner(MySQL* d,const Plan& p){unsigned account=0;return Sql(d,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(p.charac_no)+" AND delete_flag=0 LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,account)&&account==p.account_id;}
int Schema(MySQL* d){
    if(!Sql(d,"SELECT engine FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name='raid_phase_inventory_reward'"))return -1;
    if(!d->get_n_rows())return 0;
    char engine[16]={};return d->get_n_rows()==1&&d->fetch()&&d->get_str(0,engine,16)&&!std::strcmp(engine,"InnoDB")?1:-1;
}
struct Stored {
    unsigned long long id;unsigned state,mail;Plan plan;unsigned char hash[32];
    std::unique_ptr<Request> request;
    Stored():id(0),state(0),mail(0),plan(),hash(),request(new Request){}
};
bool ValidApply(const Request& r){
    if(!ValidPlan(r.plan))return false;
    const unsigned full=(1u<<r.plan.entry_count)-1;
    return r.magic==kMagic&&r.operation==kApply&&r.attempt&&!(r.mail_mask&~full)&&r.before_money<=INT_MAX&&r.after_money<=INT_MAX&&r.after_money>=r.before_money;
}
bool ReadStored(Connection& c,const Plan& p,Stored& s,bool& found){
    found=false;
    if(!c.Same()||!Sql(c.db,"SELECT grant_id,delivery_state,mail_mask,plan_blob,apply_sha,apply_blob FROM "+std::string(kTable)+" WHERE "+Key(p)+" LIMIT 2"))return false;
    if(!c.db->get_n_rows())return c.Same();
    if(c.db->get_n_rows()!=1||!c.db->fetch()||!c.db->get_ulonglong(0,s.id)||!s.id||s.id>0x0003ffffffffffffULL||
       !c.db->get_uint(1,s.state)||s.state>3||!c.db->get_uint(2,s.mail)||
       c.db->get_binary_length(3)!=sizeof(Plan)||!c.db->get_binary(3,&s.plan,sizeof(Plan))||!ValidPlan(s.plan)||!SamePlan(s.plan,p))return false;
    if(s.mail&~((1u<<s.plan.entry_count)-1))return false;
    if(s.state){
        Bytes encoded,decoded;
        if(c.db->get_binary_length(4)!=32||!c.db->get_binary(4,s.hash,32)||
           !ReadBytes(c.db,5,compressBound(sizeof(Request))+4,encoded)||!Decode(encoded,sizeof(Request),decoded,true))return false;
        std::memcpy(s.request.get(),decoded.data(),sizeof(Request));unsigned char hash[32];
        if(!ValidApply(*s.request)||!SamePlan(s.request->plan,s.plan)||s.request->mail_mask!=s.mail||
           !Digest(s.request.get(),sizeof(Request),hash)||std::memcmp(hash,s.hash,32))return false;
    }
    found=true;return c.Same();
}
struct Domain { Bytes primary,expanded,raw;unsigned money;Domain():money(0){} };
bool ReadDomain(Connection& c,unsigned character,Domain& d){
    if(!c.Same()||!Sql(c.db,"SELECT i.inventory,e.jewel,i.money FROM inventory i JOIN charac_inven_expand e ON e.charac_no=i.charac_no WHERE i.charac_no="+N(character)+" LIMIT 2")||c.db->get_n_rows()!=1||!c.db->fetch())return false;
    Bytes a,b;
    if(!ReadBytes(c.db,0,compressBound(kPrimary)+4,d.primary)||!ReadBytes(c.db,1,compressBound(kExpanded)+4,d.expanded)||
       !c.db->get_uint(2,d.money)||d.money>INT_MAX||!Decode(d.primary,kPrimary,a,false)||!Decode(d.expanded,kExpanded,b,false))return false;
    d.raw=a;d.raw.insert(d.raw.end(),b.begin(),b.end());return c.Same();
}
bool IsDomain(const Domain& d,const unsigned char* p,unsigned money){return d.money==money&&d.raw.size()==kInventoryBytes&&!std::memcmp(d.raw.data(),p,kInventoryBytes);}
bool Recoverable(const Domain& d,const Request& r){return d.raw.size()==kInventoryBytes&&(d.money==r.before_money||d.money==r.after_money)&&
    (!std::memcmp(d.raw.data(),r.before_inventory,kPrimary)||!std::memcmp(d.raw.data(),r.after_inventory,kPrimary))&&
    (!std::memcmp(d.raw.data()+kPrimary,r.before_inventory+kPrimary,kExpanded)||!std::memcmp(d.raw.data()+kPrimary,r.after_inventory+kPrimary,kExpanded));}
bool WriteDomain(Connection& c, const Request& r, const Domain& d) {
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireForCharacter(r.plan.server_group, r.plan.charac_no) ||
      !write_guard.CoversDatabase(c.db) ||
      (gm_web_job_legacy::Enabled() && write_guard.BoundRoute().member != r.plan.account_id))
    return false;
  if (!Recoverable(d, r))
    return false;
  Bytes a, b;
  if (!Compress(r.after_inventory, kPrimary, a) ||
      !Compress(r.after_inventory + kPrimary, kExpanded, b))
    return false;
  if (std::memcmp(d.raw.data(), r.after_inventory, kPrimary) || d.money != r.after_money) {
    if (!SetBlob(c, "raidbag_old", d.primary.data(), d.primary.size()) ||
        !SetBlob(c, "raidbag_new", a.data(), a.size()) || !c.Same() ||
        !Sql(c.db,
             "UPDATE inventory SET inventory=@raidbag_new,money=" + N(r.after_money) +
                 " WHERE charac_no=" + N(r.plan.charac_no) +
                 " AND BINARY inventory=@raidbag_old AND money=" + N(d.money) + " AND " +
                 c.Guard()) ||
        c.db->getAffectedRowCount() != 1 || !c.Same())
      return false;
  }
  if (std::memcmp(d.raw.data() + kPrimary, r.after_inventory + kPrimary, kExpanded)) {
    if (!SetBlob(c, "raidbag_old", d.expanded.data(), d.expanded.size()) ||
        !SetBlob(c, "raidbag_new", b.data(), b.size()) || !c.Same() ||
        !Sql(c.db,
             "UPDATE charac_inven_expand SET jewel=@raidbag_new WHERE charac_no=" +
                 N(r.plan.charac_no) + " AND BINARY jewel=@raidbag_old AND " + c.Guard()) ||
        c.db->getAffectedRowCount() != 1 || !c.Same())
      return false;
  }
  Domain verified;
  return write_guard.Finish(ReadDomain(c, r.plan.charac_no, verified) &&
                            IsDomain(verified, r.after_inventory, r.after_money));
}


bool Transition(Connection& c,Stored& s,unsigned from,unsigned to){
    if(!c.Same()||!Sql(c.db,"UPDATE "+std::string(kTable)+" SET delivery_state="+N(to)+",updated_at=NOW() WHERE grant_id="+N(s.id)+" AND delivery_state="+N(from)+" AND "+c.Guard())||!c.Same())return false;
    Stored verified;bool found=false;
    if(!ReadStored(c,s.plan,verified,found)||!found||verified.state!=to)return false;
    s.state=to;return true;
}
bool Resume(Connection& c,Stored& s,bool finalize){
    if(s.state==3)return true;
    if(!s.state)return true;
    const Request& r=*s.request;Domain d;
    if(!ReadDomain(c,r.plan.charac_no,d))return false;
    if(s.state==1){
        if(!WriteDomain(c,r,d))return false;
        for(unsigned i=0;i<r.plan.entry_count;++i)if(r.mail_mask&(1u<<i)){
            const unsigned long long key=0xD390000000000000ULL|(s.id<<2)|i;
            const std::string lock_name="raidbag:"+N(r.plan.server_group)+":"+N(r.plan.charac_no);
            if(!raid::EnsureInventoryRewardOverflowMail(c.db,key,r.plan,r.plan.entries[i],lock_name.c_str())||!c.Same())return false;
        }
        if(!Transition(c,s,1,2))return false;
    }else if(s.state!=2||!IsDomain(d,r.after_inventory,r.after_money))return false;
    return !finalize||Transition(c,s,2,3);
}
unsigned Process(MySQL* identity,MySQL* db,const Request& input,Stored& s){
    if(!ValidPlan(input.plan)||!CharacterOwner(identity,input.plan)||Schema(db)!=1)return kDatabase;
    Connection c(db);if(!c.Pin())return kDatabase;Lock lock(c,input.plan);if(!lock.Acquire())return kDatabase;
    bool found=false;if(!ReadStored(c,input.plan,s,found))return kConflict;
    if(!found){
        if(input.operation!=kReserve)return kConflict;
        const Plan p=Canonical(input.plan);
        if(!Sql(db,"INSERT INTO "+std::string(kTable)+"(server_group,m_id,charac_no,token0,token1,token2,token3,phase,plan_blob,created_at,updated_at) SELECT "+
            N(p.server_group)+","+N(p.account_id)+","+N(p.charac_no)+","+N(p.grant_token[0])+","+N(p.grant_token[1])+","+N(p.grant_token[2])+","+N(p.grant_token[3])+","+N(unsigned(p.phase))+
            ",UNHEX('"+Hex(&p,sizeof(p))+"'),NOW(),NOW() FROM DUAL WHERE "+c.Guard())||!ReadStored(c,p,s,found)||!found)return kDatabase;
    }
    if(input.operation==kReserve)return kOk;
    if(input.operation==kFinalize)return s.state>=2&&input.attempt==s.request->attempt&&Resume(c,s,true)?kOk:kDatabase;
    if(input.operation!=kApply||!ValidApply(input))return kConflict;
    if(s.state==3)return kOk; // stale ready reply may propose a new attempt; never apply again
    Request r=input;r.plan=Canonical(r.plan);unsigned char hash[32];
    if(!Digest(&r,sizeof(r),hash))return kDatabase;
    if(s.state){if(std::memcmp(s.hash,hash,32)||std::memcmp(s.request.get(),&r,sizeof(r)))return kConflict;return Resume(c,s,false)?kOk:kDatabase;}
    Domain current;if(!ReadDomain(c,r.plan.charac_no,current)||!IsDomain(current,r.before_inventory,r.before_money))return kConflict;
    Bytes encoded;if(!Compress(&r,sizeof(r),encoded)||!SetBlob(c,"raidbag_apply",encoded.data(),encoded.size()))return kDatabase;
    if(!c.Same()||!Sql(db,"UPDATE "+std::string(kTable)+" SET apply_sha=UNHEX('"+Hex(hash,32)+"'),apply_blob=@raidbag_apply,mail_mask="+N(r.mail_mask)+
         ",delivery_state=1,updated_at=NOW() WHERE grant_id="+N(s.id)+" AND delivery_state=0 AND "+c.Guard())||!c.Same()||
       !ReadStored(c,r.plan,s,found)||!found||s.state!=1||std::memcmp(s.hash,hash,32))return kDatabase;
    return Resume(c,s,false)?kOk:kDatabase;
}
MySQL* Db(int index,int group){DBMgr* m=GlobalData::s_db_mgr;if(!m||group<0||group>=18)return 0;return m->isActiveGlobalDB()?m->GetDBHandleServerGroup(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group)):m->GetDBHandleExact(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group));}
bool Queue(const void* bytes,unsigned size,int queue){
    BigStreamPool* pool=GlobalData::big_stream_pool();MsgQueueMgr* q=GlobalData::msgq_mgr();if(!pool||!q||size+16>=65536)return false;
    Stream* s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard g(s,true);
    if(s->size()<static_cast<int>(size+16)||!s->enable_in(size+16))return false;
    Taiwan::internal_stream(g,kInnerCode,-1);void* out=g.GetInBufferUntyped(size);if(!out)return false;
    std::memcpy(out,bytes,size);return q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),g)==1;
}
bool Recover(MySQL* identity,MySQL* db,const Plan& owner,bool notify){
    const int schema=Schema(db);if(!schema)return true;
    if(schema!=1||!CharacterOwner(identity,owner))return false;
    if(!Sql(db,"SELECT plan_blob FROM "+std::string(kTable)+" WHERE server_group="+N(owner.server_group)+" AND m_id="+N(owner.account_id)+" AND charac_no="+N(owner.charac_no)+
            " AND delivery_state<3 ORDER BY grant_id LIMIT 64"))return false;
    std::vector<Plan> plans;
    for(int i=0,n=db->get_n_rows();i<n;++i){Plan p;if(!db->fetch()||db->get_binary_length(0)!=sizeof(p)||!db->get_binary(0,&p,sizeof(p))||!ValidPlan(p)||p.charac_no!=owner.charac_no||p.account_id!=owner.account_id)return false;plans.push_back(p);}
    for(size_t i=0;i<plans.size();++i){
        Connection c(db);if(!c.Pin())return false;Lock lock(c,plans[i]);if(!lock.Acquire())return false;
        Stored s;bool found=false;if(!ReadStored(c,plans[i],s,found)||!found||!Resume(c,s,true))return false;
        if(notify){Reply reply={};reply.magic=kMagic;reply.operation=kReserve;reply.result=kOk;reply.plan=plans[i];reply.plan.reply_user_idx=owner.reply_user_idx;reply.state=s.state;reply.mail_mask=s.mail;(void)Queue(&reply,sizeof(reply),MsgQueueMgr::DISPATCH_Q);}
    }
    return true;
}
}

bool QueueRequest(const Request& r){return r.magic==kMagic&&Owner(r.plan)&&r.operation>=kReserve&&r.operation<=kRecover&&Queue(&r,sizeof(r),MsgQueueMgr::DB_Q);}
bool QueuePlan(const Plan& p){if(!ValidPlan(p))return false;std::unique_ptr<Request> r(new Request());r->magic=kMagic;r->operation=kReserve;r->plan=p;return QueueRequest(*r);}
bool RecoverBeforeInventory(int group,uint32_t character){
    MySQL* identity=Db(2,group);MySQL* db=Db(3,group);Plan p={};p.server_group=group;p.charac_no=character;p.reserved[0]=1;
    const int schema=Schema(db);if(schema==0)return true;
    if(schema!=1||!Sql(identity,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(character)+" AND delete_flag=0 LIMIT 2")||identity->get_n_rows()!=1||!identity->fetch()||!identity->get_uint(0,p.account_id))return false;
    return Recover(identity,db,p,false);
}
Database::Database():TaiwanInterfaceDBDispatcher(static_cast<TaiwanInternalPack::T>(kInnerCode)){}
int Database::dispatch(int,int,Stream* stream){
    if(!stream||stream->length()!=sizeof(Request))return 0;std::unique_ptr<Request> r(new Request());
    if(stream->get_binary(r.get(),sizeof(Request))!=1||r->magic!=kMagic||!Owner(r->plan))return 0;
    MySQL* identity=Db(2,r->plan.server_group);MySQL* db=Db(3,r->plan.server_group);
    try {
        if(r->operation==kRecover){(void)Recover(identity,db,r->plan,true);return 1;}
        Stored s;Reply reply={};reply.magic=kMagic;reply.operation=r->operation;reply.plan=r->plan;reply.attempt=r->attempt;
        reply.result=Process(identity,db,*r,s);reply.state=s.state;reply.mail_mask=s.mail;
        (void)Queue(&reply,sizeof(reply),MsgQueueMgr::DISPATCH_Q);
    }catch(...){Reply reply={};reply.magic=kMagic;reply.operation=r->operation;reply.plan=r->plan;reply.attempt=r->attempt;reply.result=kDatabase;(void)Queue(&reply,sizeof(reply),MsgQueueMgr::DISPATCH_Q);}
    return 1;
}
Inter::Inter():TaiwanInterfaceInterDispatcher(static_cast<TaiwanInternalPack::T>(kInnerCode)){}
int Inter::dispatch_sig(CUser*,char* p,int size){if(!p||size!=sizeof(Reply))return 0;Reply r;std::memcpy(&r,p,sizeof(r));if(r.magic==kMagic&&r.operation>=kReserve&&r.operation<=kFinalize&&r.state<=3&&r.result<=kDatabase&&ValidPlan(r.plan))OnReply(r);return 0;}
}
