#include "old_data/db/event/db_cn_rental.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_data/db/core/mysql.h"
#include "common/config.h"
#include "old_game/economy/equipment/cn_rental_catalog.h"
#include "infra/security/policy/checksum.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>
#ifndef CN_RENTAL_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#endif
namespace cn_rental {
const Catalog* GetCatalog();
bool GetStarAmount(uint32_t,uint32_t*);
}
namespace cn_rental_db {
// CN_RENTAL_DB_CORE_BEGIN: actual core is compiled against isolated MySQL.
namespace {
const char* const kAccount="taiwan_login.cn12_rental_account";
const char* const kLease="taiwan_login.cn12_rental_lease";
const char* const kReceipt="taiwan_login.cn12_rental_receipt";
const char* const kAwardTable="taiwan_login.cn12_rental_clear_award";
const unsigned kPrimary=oldsrv::config::kMainInventoryPrimaryItemCount*61,kExpanded=kInventoryBytes-kPrimary;
static_assert(kInventoryBytes==oldsrv::config::kMainInventoryItemCount*61&&kEquipmentBytes==oldsrv::config::kOrdinaryEquipmentTypeCount*61,"Rental inventory domains");
typedef std::vector<uint8_t> Bytes;
template<class T>std::string N(T n){std::ostringstream s;s.imbue(std::locale::classic());s<<n;return s.str();}
bool Zero(const void* p,size_t n){const uint8_t*b=static_cast<const uint8_t*>(p);for(size_t i=0;i<n;++i)if(b[i])return false;return true;}
bool Same(const void*a,const void*b,size_t n){return !std::memcmp(a,b,n);}
uint32_t Word(const uint8_t*p){uint32_t n=0;std::memcpy(&n,p,4);return n;}
void PutWord(uint8_t*p,uint32_t n){std::memcpy(p,&n,4);}
bool Sql(MySQL*d,const std::string&q){return d&&q.size()<24000&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool U64(MySQL*d,int col,uint64_t&v){unsigned long long x=0;if(!d->get_ulonglong(col,x))return false;v=x;return true;}
std::string Hex(const void*p,size_t n){static const char h[]="0123456789abcdef";const uint8_t*b=static_cast<const uint8_t*>(p);std::string s(n*2,'0');for(size_t i=0;i<n;++i){s[2*i]=h[b[i]>>4];s[2*i+1]=h[b[i]&15];}return s;}
bool Digest(const void*p,size_t n,uint8_t(&out)[32]){CNChecksumSha256 h;return n<=INT_MAX&&h.MakeChecksumFromMemory(static_cast<const unsigned char*>(p),n,out,32)==CHECKSUM_RESULT_OK;}
const cn_rental::Catalog* Catalog(){const cn_rental::Catalog*c=cn_rental::GetCatalog();return c&&c->ready&&c->limit_points>0&&c->limit_points<=999&&c->gold_per_point>0?c:0;}
bool SameLeases(const Snapshot&a,const Snapshot&b){return a.lease_count==b.lease_count&&Same(a.leases,b.leases,sizeof(a.leases));}
const Lease* Find(const Snapshot&s,uint32_t id){for(unsigned i=0;i<s.lease_count;++i)if(s.leases[i].item_id==id)return &s.leases[i];return 0;}
bool EmptyAfter(const uint8_t*before,const uint8_t*after){uint8_t empty[kItemBytes]={};std::memcpy(empty+21,before+21,10);return Same(empty,after,kItemBytes);}
unsigned Count(const ApplyRequest&r,uint32_t id,bool after){unsigned n=0;const uint8_t*b=after?r.after_inventory:r.before_inventory;const uint8_t*e=after?r.after_equipment:r.before_equipment;for(unsigned i=0;i<kInventoryBytes;i+=61)if(Word(b+i+2)==id)++n;for(unsigned i=0;i<kEquipmentBytes;i+=61)if(Word(e+i+2)==id)++n;return n;}
bool PlainImages(const ApplyRequest&r){return Same(r.before_inventory,r.after_inventory,kInventoryBytes)&&Same(r.before_equipment,r.after_equipment,kEquipmentBytes);}
bool RentalCost(const cn_rental::Catalog&c,uint32_t id,uint32_t price){
    for(std::map<uint32_t,cn_rental::Group>::const_iterator g=c.groups.begin();g!=c.groups.end();++g)
        for(size_t p=0;p<g->second.packages.size();++p)for(size_t i=0;i<g->second.packages[p].size();++i){
            const cn_rental::RentalEntry&e=g->second.packages[p][i];int cost=0;
            if(e.item_id==static_cast<int>(id)&&((cn_rental::RentalPointCost(c,e,false,&cost)&&cost>=0&&price==static_cast<unsigned>(cost))||
               (cn_rental::RentalPointCost(c,e,true,&cost)&&cost>=0&&price==static_cast<unsigned>(cost))))return true;
        }return false;
}
bool ValidateRemoval(const ApplyRequest&r,const uint8_t*b,const uint8_t*a,unsigned bytes){
    for(unsigned i=0;i<bytes;i+=61){if(Same(b+i,a+i,61))continue;
        const uint32_t id=Word(b+i+2);const Lease*l=Find(r.before,id);
        if((bytes==kInventoryBytes&&i<3*61)||!id||b[i+1]!=1||!l||l->expires_at>r.server_now||Find(r.after,id)||!EmptyAfter(b+i,a+i))return false;
    }return true;
}
MySQL* Db(int index,int group);
struct Connection {
    MySQL*db;unsigned id;explicit Connection(MySQL*d):db(d),id(0){}
    bool ReadId(unsigned&n){unsigned ac=0;return Sql(db,"SELECT CONNECTION_ID(),@@autocommit")&&db->get_n_rows()==1&&db->fetch()&&db->get_uint(0,n)&&n&&db->get_uint(1,ac)&&ac==1;}
    bool Pin(){return ReadId(id);}bool Same(){unsigned n=0;return id&&ReadId(n)&&n==id;}
    std::string Guard()const{return "CONNECTION_ID()="+N(id);}
};
struct Transaction {
    Connection&c;bool active;explicit Transaction(Connection&v):c(v),active(false){}
    bool Begin(){if(!c.Same())return false;active=true;return Sql(c.db,"START TRANSACTION")&&c.Same();}
    bool Commit(){if(!active||!c.Same()||!Sql(c.db,"COMMIT"))return false;active=false;return c.Same();}
    ~Transaction(){if(active&&!Sql(c.db,"ROLLBACK"))(void)c.db->reset_connection_redacted();}
};
struct AccountLock {
    Connection&c;std::string name;bool attempted;
    AccountLock(Connection&v,uint32_t a):c(v),name("cn12rental:"+N(a)),attempted(false){}
    bool Acquire(){if(!c.Same())return false;attempted=true;unsigned yes=0;return Sql(c.db,"SELECT GET_LOCK('"+name+"',0)")&&c.db->fetch()&&c.db->get_uint(0,yes)&&yes==1&&c.Same();}
    ~AccountLock(){if(attempted&&!Sql(c.db,"DO RELEASE_LOCK('"+name+"')"))(void)c.db->reset_connection_redacted();}
};
bool ReadBytes(MySQL*d,int col,unsigned cap,Bytes&b){int n=d->get_binary_length(col);if(n<0||unsigned(n)>cap)return false;b.assign(n,0);return !n||d->get_binary(col,b.data(),n);}
bool Compress(const void*p,unsigned n,Bytes&out){uLongf size=compressBound(n);out.assign(size+4,0);std::memcpy(out.data(),&n,4);if(compress2(out.data()+4,&size,static_cast<const Bytef*>(p),n,Z_DEFAULT_COMPRESSION)!=Z_OK)return false;out.resize(size+4);return true;}
bool Decode(const Bytes&b,unsigned n,Bytes&out,bool exact){out.assign(n,0);if(b.empty())return !exact;if(b.size()<4||b.size()>compressBound(n)+4)return false;unsigned len=Word(b.data())&0x3fffffffu;if(len>n||(exact?len!=n:len%61!=0))return false;uLongf got=len;return uncompress(out.data(),&got,b.data()+4,b.size()-4)==Z_OK&&got==len;}
bool Stage(Connection&c,const char*name,const void*p,unsigned n){
    if(!c.Same()||!Sql(c.db,"SET @"+std::string(name)+"=''"))return false;const uint8_t*b=static_cast<const uint8_t*>(p);
    for(unsigned off=0;off<n;off+=8000)if(!c.Same()||!Sql(c.db,"SET @"+std::string(name)+"=CONCAT(@"+name+",UNHEX('"+Hex(b+off,std::min(8000u,n-off))+"'))"))return false;
    Bytes check;return c.Same()&&Sql(c.db,"SELECT @"+std::string(name))&&c.db->fetch()&&ReadBytes(c.db,0,n,check)&&check.size()==n&&(!n||Same(check.data(),p,n))&&c.Same();
}
bool CharacterOwner(const Header&h){MySQL*d=Db(2,h.server_group);unsigned account=0;return Sql(d,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(h.charac_no)+" AND delete_flag=0 LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,account)&&account==h.account_id;}
int Schema(MySQL*d){
    if(!Sql(d,"SELECT table_name,engine FROM information_schema.tables WHERE table_schema='taiwan_login' AND table_name IN('cn12_rental_account','cn12_rental_lease','cn12_rental_receipt','cn12_rental_clear_award')"))return -1;
    if(!d->get_n_rows())return 0;if(d->get_n_rows()!=4)return -1;
    for(int i=0;i<4;++i){char engine[16]={};if(!d->fetch()||!d->get_str(1,engine,16)||std::strcmp(engine,"InnoDB"))return -1;}return 1;
}
std::string CharKey(const Header&h){return "server_group="+N(h.server_group)+" AND charac_no="+N(h.charac_no)+" AND m_id="+N(h.account_id);}
bool ReadSnapshot(Connection&c,const Header&h,Snapshot&s,uint64_t&pending,bool lock=false){
    std::memset(&s,0,sizeof(s));pending=0;
    if(!c.Same()||!Sql(c.db,"SELECT points,revision,COALESCE(pending_token,0) FROM "+std::string(kAccount)+" WHERE m_id="+N(h.account_id)+(lock?" FOR UPDATE":""))||c.db->get_n_rows()!=1||!c.db->fetch()||!c.db->get_uint(0,s.balance)||!U64(c.db,1,s.account_revision)||!U64(c.db,2,pending))return false;
    if(!Sql(c.db,"SELECT item_id,expires_at,revision FROM "+std::string(kLease)+" WHERE "+CharKey(h)+" ORDER BY item_id"+(lock?" FOR UPDATE":""))||c.db->get_n_rows()<1||c.db->get_n_rows()>11)return false;
    bool meta=false;for(int i=0,n=c.db->get_n_rows();i<n;++i){unsigned id=0,expiry=0;uint64_t rev=0;
        if(!c.db->fetch()||!c.db->get_uint(0,id)||!c.db->get_uint(1,expiry)||!U64(c.db,2,rev))return false;
        if(!id){if(meta||expiry)return false;meta=true;s.lease_revision=rev;}else{if(!meta||rev!=s.lease_revision||s.lease_count>=10)return false;s.leases[s.lease_count].item_id=id;s.leases[s.lease_count++].expires_at=expiry;}}
    return meta&&ValidSnapshot(s)&&c.Same();
}
bool Ensure(Connection&c,const Header&h){
    return c.Same()&&Sql(c.db,"INSERT INTO "+std::string(kAccount)+"(m_id) SELECT "+N(h.account_id)+" FROM DUAL WHERE "+c.Guard()+" ON DUPLICATE KEY UPDATE m_id=VALUES(m_id)")&&c.Same()&&
      Sql(c.db,"INSERT INTO "+std::string(kLease)+"(server_group,charac_no,m_id,item_id,expires_at,revision) SELECT "+N(h.server_group)+","+N(h.charac_no)+","+N(h.account_id)+",0,0,0 FROM DUAL WHERE "+c.Guard()+" ON DUPLICATE KEY UPDATE item_id=VALUES(item_id)")&&c.Same();
}
struct Stored {unsigned state;std::unique_ptr<ApplyRequest> request;uint8_t hash[32];Stored():state(0),request(new ApplyRequest()),hash(){} };
bool ReadStored(Connection&c,uint64_t token,Stored&s,bool&found){
    found=false;if(!c.Same()||!Sql(c.db,"SELECT phase,payload_sha256,payload FROM "+std::string(kReceipt)+" WHERE operation_token="+N(token)+" LIMIT 2"))return false;
    if(!c.db->get_n_rows())return c.Same();if(c.db->get_n_rows()!=1||!c.db->fetch()||!c.db->get_uint(0,s.state)||s.state>2||c.db->get_binary_length(1)!=32||!c.db->get_binary(1,s.hash,32))return false;
    Bytes b,raw;uint8_t hash[32];if(!ReadBytes(c.db,2,compressBound(sizeof(ApplyRequest))+4,b)||!Decode(b,sizeof(ApplyRequest),raw,true))return false;
    std::memcpy(s.request.get(),raw.data(),sizeof(ApplyRequest));if(s.request->header.token!=token||!ValidApply(*s.request)||!Digest(s.request.get(),sizeof(ApplyRequest),hash)||!Same(hash,s.hash,32))return false;
    found=true;return c.Same();
}
struct Domain {Bytes p,e,q,raw_p,raw_e,raw_q;unsigned money;Domain():money(0){} };
bool ReadDomain(Connection&c,const Header&h,Domain&d){
    if(!c.Same()||!Sql(c.db,"SELECT i.inventory,x.jewel,i.equipslot,i.money FROM inventory i JOIN charac_inven_expand x ON x.charac_no=i.charac_no WHERE i.charac_no="+N(h.charac_no)+" LIMIT 2")||c.db->get_n_rows()!=1||!c.db->fetch())return false;
    return ReadBytes(c.db,0,compressBound(kPrimary)+4,d.p)&&ReadBytes(c.db,1,compressBound(kExpanded)+4,d.e)&&ReadBytes(c.db,2,compressBound(kEquipmentBytes)+4,d.q)&&
      c.db->get_uint(3,d.money)&&d.money<=INT_MAX&&Decode(d.p,kPrimary,d.raw_p,false)&&Decode(d.e,kExpanded,d.raw_e,false)&&Decode(d.q,kEquipmentBytes,d.raw_q,false)&&c.Same();
}
bool IsDomain(const Domain&d,const ApplyRequest&r,bool after){return d.money==(after?r.after_money:r.before_money)&&Same(d.raw_p.data(),after?r.after_inventory:r.before_inventory,kPrimary)&&Same(d.raw_e.data(),(after?r.after_inventory:r.before_inventory)+kPrimary,kExpanded)&&Same(d.raw_q.data(),after?r.after_equipment:r.before_equipment,kEquipmentBytes);}
bool Recoverable(const Domain&d,const ApplyRequest&r){return (d.money==r.before_money||d.money==r.after_money)&&
    (Same(d.raw_p.data(),r.before_inventory,kPrimary)||Same(d.raw_p.data(),r.after_inventory,kPrimary))&&
    (Same(d.raw_e.data(),r.before_inventory+kPrimary,kExpanded)||Same(d.raw_e.data(),r.after_inventory+kPrimary,kExpanded))&&
    (Same(d.raw_q.data(),r.before_equipment,kEquipmentBytes)||Same(d.raw_q.data(),r.after_equipment,kEquipmentBytes));}
bool WriteDomain(Connection& c, const ApplyRequest& r, const Domain& d) {
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireForCharacter(r.header.server_group, r.header.charac_no) ||
      !write_guard.CoversDatabase(c.db) ||
      (gm_web_job_legacy::Enabled() && write_guard.BoundRoute().member != r.header.account_id))
    return false;
  if (!Recoverable(d, r))
    return false;
  Bytes p, e, q;
  if (!Compress(r.after_inventory, kPrimary, p) ||
      !Compress(r.after_inventory + kPrimary, kExpanded, e) ||
      !Compress(r.after_equipment, kEquipmentBytes, q))
    return false;
  if (!Same(d.raw_p.data(), r.after_inventory, kPrimary) ||
      !Same(d.raw_q.data(), r.after_equipment, kEquipmentBytes) || d.money != r.after_money) {
    if (!Stage(c, "rental_op", d.p.data(), d.p.size()) ||
        !Stage(c, "rental_np", p.data(), p.size()) ||
        !Stage(c, "rental_oq", d.q.data(), d.q.size()) ||
        !Stage(c, "rental_nq", q.data(), q.size()) || !c.Same() ||
        !Sql(c.db,
             "UPDATE inventory SET inventory=@rental_np,equipslot=@rental_nq,money=" +
                 N(r.after_money) + " WHERE charac_no=" + N(r.header.charac_no) +
                 " AND BINARY inventory=@rental_op AND BINARY equipslot=@rental_oq AND money=" +
                 N(d.money) + " AND " + c.Guard()) ||
        c.db->getAffectedRowCount() != 1 || !c.Same())
      return false;
  }
  if (!Same(d.raw_e.data(), r.after_inventory + kPrimary, kExpanded)) {
    if (!Stage(c, "rental_oe", d.e.data(), d.e.size()) ||
        !Stage(c, "rental_ne", e.data(), e.size()) || !c.Same() ||
        !Sql(c.db,
             "UPDATE charac_inven_expand SET jewel=@rental_ne WHERE charac_no=" +
                 N(r.header.charac_no) + " AND BINARY jewel=@rental_oe AND " + c.Guard()) ||
        c.db->getAffectedRowCount() != 1 || !c.Same())
      return false;
  }
  Domain verified;
  return write_guard.Finish(ReadDomain(c, r.header, verified) && IsDomain(verified, r, true));
}


bool SameRequest(const Stored&s,const ApplyRequest&r){return Same(s.request.get(),&r,sizeof(r));}
bool MarkApplied(Connection&c,const Stored&s){
    const ApplyRequest&r=*s.request;Snapshot current;uint64_t pending=0;Stored old;bool found=false;Transaction tx(c);
    if(!tx.Begin()||!ReadSnapshot(c,r.header,current,pending,true)||pending!=r.header.token||!Same(&current,&r.before,sizeof(current))||!ReadStored(c,r.header.token,old,found)||!found||old.state||!SameRequest(old,r))return false;
    if(!Sql(c.db,"UPDATE "+std::string(kAccount)+" SET points="+N(r.after.balance)+",revision="+N(r.after.account_revision)+" WHERE m_id="+N(r.header.account_id)+" AND pending_token="+N(r.header.token)+" AND revision="+N(r.before.account_revision)+" AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same())return false;
    if(r.after.lease_revision!=r.before.lease_revision){
      if(!Sql(c.db,"DELETE FROM "+std::string(kLease)+" WHERE "+CharKey(r.header)+" AND item_id<>0 AND "+c.Guard())||!c.Same())return false;
      for(unsigned i=0;i<r.after.lease_count;++i)if(!Sql(c.db,"INSERT INTO "+std::string(kLease)+"(server_group,charac_no,m_id,item_id,expires_at,revision) SELECT "+N(r.header.server_group)+","+N(r.header.charac_no)+","+N(r.header.account_id)+","+N(r.after.leases[i].item_id)+","+N(r.after.leases[i].expires_at)+","+N(r.after.lease_revision)+" FROM DUAL WHERE "+c.Guard())||!c.Same())return false;
      if(!Sql(c.db,"UPDATE "+std::string(kLease)+" SET revision="+N(r.after.lease_revision)+" WHERE "+CharKey(r.header)+" AND item_id=0 AND revision="+N(r.before.lease_revision)+" AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same())return false;
    }
    if(!Sql(c.db,"UPDATE "+std::string(kReceipt)+" SET phase=1 WHERE operation_token="+N(r.header.token)+" AND phase=0 AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same())return false;
    return tx.Commit();
}
bool MarkFinal(Connection&c,const Stored&s){
    const ApplyRequest&r=*s.request;Snapshot current;uint64_t pending=0;Stored old;bool found=false;Transaction tx(c);
    if(!tx.Begin()||!ReadSnapshot(c,r.header,current,pending,true)||pending!=r.header.token||!Same(&current,&r.after,sizeof(current))||!ReadStored(c,r.header.token,old,found)||!found||old.state!=1||!SameRequest(old,r))return false;
    if(!Sql(c.db,"UPDATE "+std::string(kAccount)+" SET pending_token=NULL WHERE m_id="+N(r.header.account_id)+" AND pending_token="+N(r.header.token)+" AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same()||
       !Sql(c.db,"UPDATE "+std::string(kReceipt)+" SET phase=2 WHERE operation_token="+N(r.header.token)+" AND phase=1 AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same())return false;
    return tx.Commit();
}
bool Resume(Connection&c,Stored&s,bool finalize){
    const ApplyRequest&r=*s.request;if(s.state==2)return true;
    if(!CharacterOwner(r.header)||!c.Same())return false;
    Snapshot current;uint64_t pending=0;if(!ReadSnapshot(c,r.header,current,pending)||pending!=r.header.token)return false;
    const bool account_only=r.header.action==kProperDungeon;
    Connection domain(Db(3,r.header.server_group));Domain image;if(!account_only&&(!domain.Pin()||!ReadDomain(domain,r.header,image)))return false;
    if(s.state==0){if(!Same(&current,&r.before,sizeof(current))||(!account_only&&!WriteDomain(domain,r,image))||!c.Same()||!MarkApplied(c,s))return false;}
    else if(s.state!=1||!Same(&current,&r.after,sizeof(current))||(!account_only&&!IsDomain(image,r,true)))return false;
    Stored applied;bool found=false;if(!ReadStored(c,r.header.token,applied,found)||!found||applied.state!=1||!SameRequest(applied,r))return false;
    s.state=1;return !finalize||MarkFinal(c,applied);
}
bool RecoverAccount(Connection&c,uint32_t account){
    uint64_t token=0;if(!c.Same()||!Sql(c.db,"SELECT COALESCE(pending_token,0) FROM "+std::string(kAccount)+" WHERE m_id="+N(account))||c.db->get_n_rows()!=1||!c.db->fetch()||!U64(c.db,0,token))return false;
    if(!token){unsigned unfinished=0;return Sql(c.db,"SELECT COUNT(*) FROM "+std::string(kReceipt)+" WHERE m_id="+N(account)+" AND phase<2")&&c.db->fetch()&&c.db->get_uint(0,unfinished)&&!unfinished&&c.Same();}
    Stored s;bool found=false;return ReadStored(c,token,s,found)&&found&&s.request->header.account_id==account&&s.state<2&&Resume(c,s,true);
}
// AccountLock must be held. Never advance points/revision while a normal
// item/equipment receipt still owns the expected live graph.
bool DrainAwards(Connection&c,const Header&h){
    const cn_rental::Catalog*catalog=Catalog();
    if(!catalog){unsigned pending_awards=0;return Sql(c.db,"SELECT COUNT(*) FROM "+std::string(kAwardTable)+" WHERE m_id="+N(h.account_id)+" AND phase=0")&&c.db->fetch()&&c.db->get_uint(0,pending_awards)&&!pending_awards&&c.Same();}
    Transaction tx(c);Snapshot current;uint64_t pending=0;if(!tx.Begin()||!ReadSnapshot(c,h,current,pending,true)||pending)return false;
    if(!Sql(c.db,"SELECT clear_run_key,point_amount FROM "+std::string(kAwardTable)+" WHERE m_id="+N(h.account_id)+" AND phase=0 ORDER BY clear_run_key LIMIT 64 FOR UPDATE"))return false;
    struct Award {uint64_t key;unsigned points;};std::vector<Award> awards;
    for(int i=0,n=c.db->get_n_rows();i<n;++i){Award a={};if(!c.db->fetch()||!U64(c.db,0,a.key)||!a.key||!c.db->get_uint(1,a.points)||!a.points||a.points>999)return false;awards.push_back(a);}
    unsigned balance=current.balance;
    for(size_t i=0;i<awards.size();++i){unsigned legacy_clear=0;if(!Sql(c.db,"SELECT COUNT(*) FROM "+std::string(kReceipt)+" WHERE m_id="+N(h.account_id)+" AND clear_run_key="+N(awards[i].key))||!c.db->fetch()||!c.db->get_uint(0,legacy_clear)||legacy_clear>1)return false;
      const unsigned credit=legacy_clear?0:std::min(awards[i].points,static_cast<unsigned>(catalog->limit_points)-balance);balance+=credit;
      if(!c.Same()||!Sql(c.db,"UPDATE "+std::string(kAwardTable)+" SET phase=1,granted_points="+N(credit)+" WHERE m_id="+N(h.account_id)+" AND clear_run_key="+N(awards[i].key)+" AND phase=0 AND "+c.Guard())||c.db->getAffectedRowCount()!=1)return false;
    }
    if(balance!=current.balance){if(current.account_revision==UINT64_MAX||!c.Same()||!Sql(c.db,"UPDATE "+std::string(kAccount)+" SET points="+N(balance)+",revision=revision+1 WHERE m_id="+N(h.account_id)+" AND pending_token IS NULL AND points="+N(current.balance)+" AND revision="+N(current.account_revision)+" AND "+c.Guard())||c.db->getAffectedRowCount()!=1)return false;}
    return tx.Commit();
}
bool ValidAward(const AwardRequest&r){const cn_rental::Catalog*c=Catalog();return c&&ValidHeader(r.header,kAward)&&r.header.action==kProperDungeon&&r.clear_run_key&&r.registration_only<=1&&r.dungeon_index>0&&!c->except_dungeons.count(r.dungeon_index)&&r.server_now&&r.server_now<=INT_MAX&&c->proper_dungeon_points>0&&c->proper_dungeon_points<=999;}
Code AwardCore(const AwardRequest&r,Snapshot&out){
    if(!ValidAward(r)||!CharacterOwner(r.header))return kInvalid;
    Connection c(Db(2,r.header.server_group));if(Schema(c.db)!=1||!c.Pin())return kRecoveryPending;
    // This unique immutable clear row is durable before contending on the
    // account operation lock. A busy native purchase cannot discard a clear.
    if(!Sql(c.db,"INSERT INTO "+std::string(kAwardTable)+"(m_id,clear_run_key,server_group,charac_no,dungeon_index,point_amount,requested_at) SELECT "+N(r.header.account_id)+","+N(r.clear_run_key)+","+N(r.header.server_group)+","+N(r.header.charac_no)+","+N(r.dungeon_index)+","+N(Catalog()->proper_dungeon_points)+","+N(r.server_now)+" FROM DUAL WHERE "+c.Guard()+" ON DUPLICATE KEY UPDATE clear_run_key=VALUES(clear_run_key)")||!c.Same())return kRecoveryPending;
    unsigned group=0,character=0,dungeon=0,points=0,when=0;
    if(!Sql(c.db,"SELECT server_group,charac_no,dungeon_index,point_amount,requested_at FROM "+std::string(kAwardTable)+" WHERE m_id="+N(r.header.account_id)+" AND clear_run_key="+N(r.clear_run_key))||c.db->get_n_rows()!=1||!c.db->fetch()||!c.db->get_uint(0,group)||!c.db->get_uint(1,character)||!c.db->get_uint(2,dungeon)||!c.db->get_uint(3,points)||!c.db->get_uint(4,when)||!c.Same())return kRecoveryPending;
    // requested_at is the first receipt's audit time, not clear identity:
    // retries may be reconstructed after a session or wall-clock change.
    if(group!=unsigned(r.header.server_group)||character!=r.header.charac_no||dungeon!=unsigned(r.dungeon_index)||points!=unsigned(Catalog()->proper_dungeon_points))return kConflict;
    if(r.registration_only)return kBusy;
    AccountLock lock(c,r.header.account_id);if(!lock.Acquire())return kBusy;
    if(!Ensure(c,r.header))return kRecoveryPending;uint64_t pending=0;if(!ReadSnapshot(c,r.header,out,pending))return kRecoveryPending;if(pending)return kBusy;
    if(!RecoverAccount(c,r.header.account_id)||!DrainAwards(c,r.header)||!ReadSnapshot(c,r.header,out,pending)||pending)return kRecoveryPending;
    return kSuccess;
}
Code LoadCore(const Header&h,Snapshot&out,bool recover=false){
    if(!ValidHeader(h,kLoad)||!CharacterOwner(h))return kInvalid;Connection c(Db(2,h.server_group));if(Schema(c.db)!=1||!c.Pin())return kDatabaseFailure;
    AccountLock lock(c,h.account_id);if(!lock.Acquire())return kBusy;
    if(!Ensure(c,h))return kRecoveryPending;
    uint64_t pending=0;if(!ReadSnapshot(c,h,out,pending))return kRecoveryPending;
    // A normal CMD load can race a different live channel's apply. Only the
    // trusted login barrier may finish that account's prior native graph.
    if(pending&&!recover)return kBusy;
    // With no pending token this is a read-only orphan-receipt check.
    if((recover||!pending)&&!RecoverAccount(c,h.account_id))return kRecoveryPending;
    if(!DrainAwards(c,h))return kRecoveryPending;
    return ReadSnapshot(c,h,out,pending)&&!pending?kSuccess:kRecoveryPending;
}
Code ApplyCore(const ApplyRequest&r,Snapshot&out){
    if(!ValidApply(r))return kInvalid;if(!CharacterOwner(r.header))return kConflict;
    Connection c(Db(2,r.header.server_group));if(Schema(c.db)!=1||!c.Pin())return kRecoveryPending;
    AccountLock lock(c,r.header.account_id);if(!lock.Acquire())return kBusy;
    Stored old;bool found=false;if(!ReadStored(c,r.header.token,old,found))return kRecoveryPending;
    if(found){if(!SameRequest(old,r))return kConflict;if(old.state==2){out=r.after;return kSuccess;}if(!Resume(c,old,false))return kRecoveryPending;out=r.after;return kSuccess;}
    if(r.header.action==kProperDungeon){unsigned count=0;if(!Sql(c.db,"SELECT (SELECT COUNT(*) FROM "+std::string(kReceipt)+" WHERE m_id="+N(r.header.account_id)+" AND clear_run_key="+N(r.clear_run_key)+")+(SELECT COUNT(*) FROM "+std::string(kAwardTable)+" WHERE m_id="+N(r.header.account_id)+" AND clear_run_key="+N(r.clear_run_key)+")")||!c.db->fetch()||!c.db->get_uint(0,count))return kRecoveryPending;if(count)return kConflict;}
    Snapshot current;uint64_t pending=0;if(!ReadSnapshot(c,r.header,current,pending))return kRecoveryPending;if(pending)return kBusy;if(!RecoverAccount(c,r.header.account_id))return kRecoveryPending;
    // The same-token receipt was proven absent above. This metadata-only
    // race is safe to reject/resync: no intent or legacy write happened.
    if(!Same(&current,&r.before,sizeof(current))){out=current;return kStaleSnapshot;}
    Connection domain(Db(3,r.header.server_group));Domain image;if(r.header.action!=kProperDungeon){if(!domain.Pin()||!ReadDomain(domain,r.header,image))return kDatabaseFailure;if(!IsDomain(image,r,false))return kConflict;}
    Bytes encoded;uint8_t hash[32];if(!Digest(&r,sizeof(r),hash)||!Compress(&r,sizeof(r),encoded)||!Stage(c,"rental_payload",encoded.data(),encoded.size()))return kDatabaseFailure;
    {
      Transaction tx(c);if(!tx.Begin()||!ReadSnapshot(c,r.header,current,pending,true)||pending||!Same(&current,&r.before,sizeof(current)))return kDatabaseFailure;
      if(!Sql(c.db,"INSERT INTO "+std::string(kReceipt)+"(operation_token,m_id,server_group,charac_no,action,clear_run_key,payload_sha256,payload,phase) SELECT "+N(r.header.token)+","+N(r.header.account_id)+","+N(r.header.server_group)+","+N(r.header.charac_no)+","+N(r.header.action)+","+(r.clear_run_key?N(r.clear_run_key):"NULL")+",UNHEX('"+Hex(hash,32)+"'),@rental_payload,0 FROM DUAL WHERE "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same()||
         !Sql(c.db,"UPDATE "+std::string(kAccount)+" SET pending_token="+N(r.header.token)+" WHERE m_id="+N(r.header.account_id)+" AND pending_token IS NULL AND revision="+N(r.before.account_revision)+" AND "+c.Guard())||c.db->getAffectedRowCount()!=1||!c.Same())return kDatabaseFailure;
      if(!tx.Commit())return kRecoveryPending;
    }
    Stored intent;if(!ReadStored(c,r.header.token,intent,found)||!found||!SameRequest(intent,r)||!Resume(c,intent,false))return kRecoveryPending;
    out=r.after;return kSuccess;
}
Code FinalizeCore(const Header&h,Snapshot&out){
    if(!ValidHeader(h,kFinalize)||!CharacterOwner(h))return kInvalid;Connection c(Db(2,h.server_group));if(Schema(c.db)!=1||!c.Pin())return kRecoveryPending;AccountLock lock(c,h.account_id);if(!lock.Acquire())return kBusy;
    Stored s;bool found=false;if(!ReadStored(c,h.token,s,found)||!found)return kRecoveryPending;Header expected=h;expected.operation=kApply;if(!Same(&expected,&s.request->header,sizeof(h)))return kConflict;
    if(s.state==2){out=s.request->after;return kSuccess;}if(s.state!=1||!Resume(c,s,true))return kRecoveryPending;out=s.request->after;return kSuccess;
}
bool ExpireBeforeLoad(const Header&owner,Snapshot&state){
    MySQL*identity=Db(2,owner.server_group);uint32_t now=0;uint64_t token=0;
    if(!Sql(identity,"SELECT UNIX_TIMESTAMP(),UUID_SHORT()")||identity->get_n_rows()!=1||!identity->fetch()||!identity->get_uint(0,now)||!U64(identity,1,token)||!now||now>INT_MAX||!token)return false;
    unsigned expired=0;for(unsigned i=0;i<state.lease_count;++i)if(state.leases[i].expires_at<=now)++expired;if(!expired)return true;
    std::unique_ptr<ApplyRequest>r(new ApplyRequest());r->header=owner;r->header.operation=kApply;r->header.action=kExpire;r->header.token=token;r->header.source_slot=-1;r->header.item_space=0;r->dungeon_index=-1;r->server_now=now;r->before=state;r->after=state;
    if(state.account_revision==UINT64_MAX||state.lease_revision==UINT64_MAX)return false;
    ++r->after.account_revision;++r->after.lease_revision;r->after.lease_count=0;std::memset(r->after.leases,0,sizeof(r->after.leases));
    for(unsigned i=0;i<state.lease_count;++i)if(state.leases[i].expires_at>now)r->after.leases[r->after.lease_count++]=state.leases[i];
    Connection domain(Db(3,owner.server_group));Domain image;if(!domain.Pin()||!ReadDomain(domain,owner,image))return false;
    r->before_money=r->after_money=image.money;std::memcpy(r->before_inventory,image.raw_p.data(),kPrimary);std::memcpy(r->before_inventory+kPrimary,image.raw_e.data(),kExpanded);std::memcpy(r->before_equipment,image.raw_q.data(),kEquipmentBytes);std::memcpy(r->after_inventory,r->before_inventory,kInventoryBytes);std::memcpy(r->after_equipment,r->before_equipment,kEquipmentBytes);
    for(unsigned i=0;i<state.lease_count;++i){const Lease&l=state.leases[i];if(l.expires_at>now)continue;if(Count(*r,l.item_id,false)!=1)return false;
      for(unsigned kind=0;kind<2;++kind){uint8_t*b=kind?r->after_equipment:r->after_inventory;const unsigned size=kind?kEquipmentBytes:kInventoryBytes;
        for(unsigned off=0;off<size;off+=61)if(Word(b+off+2)==l.item_id){uint8_t guid[10];std::memcpy(guid,b+off+21,10);std::memset(b+off,0,61);std::memcpy(b+off+21,guid,10);}}
    }
    if(ApplyCore(*r,state)!=kSuccess)return false;Header final=r->header;final.operation=kFinalize;return FinalizeCore(final,state)==kSuccess;
}
}

bool ValidHeader(const Header&h,Operation op){
    return h.magic==kMagic&&h.version==kVersion&&h.operation==static_cast<unsigned>(op)&&h.token&&h.user_idx>=0&&h.server_group>=0&&h.server_group<18&&h.account_id&&h.charac_no&&h.charac_no<=INT_MAX&&h.item_space==0&&(op!=kAward||h.action==kProperDungeon)&&
      ((op==kLoad&&h.action==kDisplay&&h.source_slot==-1)||
        (h.action>=kUseStar&&h.action<=kProperDungeon&&
         (h.action==kUseStar?h.source_slot>=3&&h.source_slot<kInventoryBytes/61:h.source_slot==-1)));
}
bool ValidSnapshot(const Snapshot&s){
    const cn_rental::Catalog*c=Catalog();if(s.balance>static_cast<unsigned>(c?c->limit_points:999)||s.lease_count>10||(!c&&s.lease_count))return false;
    for(unsigned i=0;i<10;++i){const Lease&l=s.leases[i];if(i>=s.lease_count){if(l.item_id||l.expires_at)return false;continue;}
      if(!l.item_id||l.item_id>INT_MAX||!l.expires_at||l.expires_at>INT_MAX||!c->IsRentalItem(l.item_id)||(i&&s.leases[i-1].item_id>=l.item_id))return false;}
    return true;
}
bool ValidApply(const ApplyRequest&r){
    const cn_rental::Catalog*c=Catalog();if(!c||!ValidHeader(r.header,kApply)||!ValidSnapshot(r.before)||!ValidSnapshot(r.after)||r.before_money>INT_MAX||r.after_money>INT_MAX||!r.server_now||r.server_now>INT_MAX||r.before.account_revision==UINT64_MAX||r.after.account_revision!=r.before.account_revision+1)return false;
    const bool lease_action=r.header.action==kRent||r.header.action==kExpire;
    if(lease_action?(r.before.lease_revision==UINT64_MAX||r.after.lease_revision!=r.before.lease_revision+1):(r.after.lease_revision!=r.before.lease_revision||!SameLeases(r.before,r.after)))return false;
    if(r.header.action!=kProperDungeon&&(r.clear_run_key||r.dungeon_index!=-1))return false;
    if(r.header.action==kUseStar){
      uint32_t amount=0;if(!r.source_item||!cn_rental::GetStarAmount(r.source_item,&amount)||!amount||r.add_amount!=amount||r.star_cost||r.gold_cost||r.before_money!=r.after_money||uint64_t(r.before.balance)+amount!=r.after.balance||!Zero(r.rental_item,61)||!Same(r.before_equipment,r.after_equipment,kEquipmentBytes))return false;
      const unsigned off=r.header.source_slot*61;const uint8_t*b=r.before_inventory+off;const uint32_t count=Word(b+7);if(b[1]!=2||Word(b+2)!=r.source_item||!count||count>INT_MAX)return false;
      uint8_t expected[61];std::memcpy(expected,b,61);if(count==1){std::memset(expected,0,61);std::memcpy(expected+21,b+21,10);}else PutWord(expected+7,count-1);
      return Same(expected,r.after_inventory+off,61)&&Same(r.before_inventory,r.after_inventory,off)&&Same(r.before_inventory+off+61,r.after_inventory+off+61,kInventoryBytes-off-61);
    }
    if(r.header.action==kBuyStars){return !r.source_item&&r.add_amount&&!r.star_cost&&uint64_t(r.add_amount)*static_cast<unsigned>(c->gold_per_point)==r.gold_cost&&r.gold_cost<=r.before_money&&r.after_money==r.before_money-r.gold_cost&&uint64_t(r.before.balance)+r.add_amount==r.after.balance&&PlainImages(r)&&Zero(r.rental_item,61);}
    if(r.header.action==kProperDungeon){const unsigned expected=std::min(static_cast<unsigned>(c->proper_dungeon_points),static_cast<unsigned>(c->limit_points)-r.before.balance);return c->proper_dungeon_points>=0&&!r.source_item&&!r.star_cost&&!r.gold_cost&&r.clear_run_key&&r.dungeon_index>0&&!c->except_dungeons.count(r.dungeon_index)&&expected&&r.add_amount==expected&&r.after.balance==r.before.balance+expected&&r.before_money==r.after_money&&PlainImages(r)&&Zero(r.rental_item,61);}
    if(r.add_amount||r.gold_cost||r.before_money!=r.after_money)return false;
    if(r.header.action==kRent){
      if(!r.source_item||!c->IsRentalItem(r.source_item)||!RentalCost(*c,r.source_item,r.star_cost)||r.star_cost>r.before.balance||r.after.balance!=r.before.balance-r.star_cost||uint64_t(r.server_now)+cn_rental::kLeaseSeconds>INT_MAX||!Same(r.before_equipment,r.after_equipment,kEquipmentBytes))return false;
      const Lease*was=Find(r.before,r.source_item);const Lease*now=Find(r.after,r.source_item);if(!now||now->expires_at!=r.server_now+cn_rental::kLeaseSeconds||r.after.lease_count!=r.before.lease_count+(was?0:1))return false;
      for(unsigned i=0;i<r.before.lease_count;++i)if(r.before.leases[i].item_id!=r.source_item){const Lease*l=Find(r.after,r.before.leases[i].item_id);if(!l||!Same(l,&r.before.leases[i],sizeof(Lease)))return false;}
      if(was)return Zero(r.rental_item,61)&&PlainImages(r)&&Count(r,r.source_item,false)==1;
      if(r.rental_item[1]!=1||Word(r.rental_item+2)!=r.source_item||Count(r,r.source_item,false)!=0||Count(r,r.source_item,true)!=1)return false;
      unsigned inserted=0;for(unsigned off=0;off<kInventoryBytes;off+=61)if(!Same(r.before_inventory+off,r.after_inventory+off,61)){if(off<3*61||Word(r.before_inventory+off+2)||!Same(r.after_inventory+off,r.rental_item,61))return false;++inserted;}return inserted==1;
    }
    if(r.header.action==kExpire){
      if(r.source_item||r.star_cost||r.after.balance!=r.before.balance||!Zero(r.rental_item,61)||r.after.lease_count>=r.before.lease_count)return false;
      unsigned expired=0;for(unsigned i=0;i<r.before.lease_count;++i){const Lease&l=r.before.leases[i];const Lease*n=Find(r.after,l.item_id);if(l.expires_at<=r.server_now){if(n||Count(r,l.item_id,false)!=1||Count(r,l.item_id,true)!=0)return false;++expired;}else if(!n||!Same(n,&l,sizeof(l)))return false;}
      return expired&&r.after.lease_count+expired==r.before.lease_count&&ValidateRemoval(r,r.before_inventory,r.after_inventory,kInventoryBytes)&&ValidateRemoval(r,r.before_equipment,r.after_equipment,kEquipmentBytes);
    }return false;
}
// CN_RENTAL_DB_CORE_END

#ifndef CN_RENTAL_DB_CORE_TEST
namespace {
MySQL* Db(int index,int group){DBMgr*m=GlobalData::s_db_mgr;if(!m||group<0||group>=18)return 0;return m->isActiveGlobalDB()?m->GetDBHandleServerGroup(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group)):m->GetDBHandleExact(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group));}
bool QueueBytes(const Header&h,const void*p,unsigned n,MsgQueueMgr::QUEUE_IDX queue){BigStreamPool*pool=GlobalData::big_stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!pool||!q||!p||n+8>=65536)return false;Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard guard(s,true);if(s->size()<static_cast<int>(n+8)||!s->enable_in(n+8))return false;*guard<<static_cast<int>(kDbSignal);*guard<<h.user_idx;void*out=guard.GetInBufferUntyped(n);if(!out)return false;std::memcpy(out,p,n);return q->put(queue,guard)==1;}
}
bool QueueLoad(const LoadRequest&r){return ValidHeader(r.header,kLoad)&&QueueBytes(r.header,&r,sizeof(r),MsgQueueMgr::DB_Q);}
bool QueueApply(const ApplyRequest&r){return ValidApply(r)&&QueueBytes(r.header,&r,sizeof(r),MsgQueueMgr::DB_Q);}
bool QueueFinalize(const Header&input){Header h=input;h.operation=kFinalize;return ValidHeader(h,kFinalize)&&QueueBytes(h,&h,sizeof(h),MsgQueueMgr::DB_Q);}
bool QueueProperAward(const Header&input,int32_t dungeon,uint64_t key,uint32_t now){AwardRequest r={};r.header=input;r.header.operation=kAward;r.header.action=kProperDungeon;r.header.source_slot=-1;r.header.item_space=0;r.clear_run_key=key;r.dungeon_index=dungeon;r.server_now=now;return ValidAward(r)&&QueueBytes(r.header,&r,sizeof(r),MsgQueueMgr::DB_Q);}
bool QueueProperAward(const AwardRequest&r){return ValidAward(r)&&QueueBytes(r.header,&r,sizeof(r),MsgQueueMgr::DB_Q);}
bool LoadForCharacterDB(int group,uint32_t character,Snapshot&out){
    if(group<0||group>=18||!character||character>INT_MAX)return false;Header h={};h.magic=kMagic;h.version=kVersion;h.operation=kLoad;h.action=kDisplay;h.token=1;h.user_idx=0;h.server_group=group;h.charac_no=character;h.source_slot=-1;
    MySQL*d=Db(2,group);if(!Sql(d,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(character)+" AND delete_flag=0 LIMIT 2")||d->get_n_rows()!=1||!d->fetch()||!d->get_uint(0,h.account_id))return false;
    return LoadCore(h,out,true)==kSuccess&&ExpireBeforeLoad(h,out);
}
bool RecoverPendingForCharacter(int group,uint32_t character){MySQL*d=Db(2,group);const int schema=Schema(d);if(!schema)return true;if(schema!=1)return false;Snapshot s;return LoadForCharacterDB(group,character,s);}
bool Database::dispatch(int signal,int uid,Stream*stream){
    if(signal!=kDbSignal||!stream||!stream->enable_out(sizeof(Header)))return false;Header h;std::memcpy(&h,stream->get_buffer(),sizeof(h));if(h.user_idx!=uid)return false;Result out={};out.header=h;out.code=kInvalid;const int size=stream->length();
    try{if(h.operation==kLoad&&size==sizeof(LoadRequest))out.code=LoadCore(h,out.snapshot);
      else if(h.operation==kApply&&size==sizeof(ApplyRequest)){std::unique_ptr<ApplyRequest>r(new ApplyRequest);std::memcpy(r.get(),stream->get_buffer(),sizeof(*r));out.code=ApplyCore(*r,out.snapshot);}
      else if(h.operation==kFinalize&&size==sizeof(Header))out.code=FinalizeCore(h,out.snapshot);
      else if(h.operation==kAward&&size==sizeof(AwardRequest)){AwardRequest r;std::memcpy(&r,stream->get_buffer(),sizeof(r));out.code=AwardCore(r,out.snapshot);}
    }catch(...){out.code=kRecoveryPending;}
    return QueueBytes(h,&out,sizeof(out),MsgQueueMgr::DISPATCH_Q);
}
int Reply::dispatch_sig(CUser*user,char*bytes,int size){if(!bytes||size!=sizeof(Result))return 0;Result r;std::memcpy(&r,bytes,sizeof(r));if(r.header.magic==kMagic&&r.header.version==kVersion&&r.code<=kStaleSnapshot&&r.header.operation>=kLoad&&r.header.operation<=kAward)cn_rental::OnDatabaseResult(user,r);return 0;}
#endif
}
