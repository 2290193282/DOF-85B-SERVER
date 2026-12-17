#include "old_data/db/event/db_increase_chance_lottery.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "common/config.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/mysql.h"
#include "old_game/economy/inventory/inventory.h"
#include "infra/security/policy/checksum.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>

namespace increase_chance_lottery_db {

// FURY_DB_CORE_BEGIN: independently exercised against isolated MySQL5.5.
namespace {
using increase_chance_lottery::Pool;
using increase_chance_lottery::Progress;
const char* const kStateTable = "increase_chance_lottery_state_cn12";
const char* const kOutboxTable = "increase_chance_lottery_outbox_cn12";
const unsigned kPrimaryBytes = oldsrv::config::kMainInventoryPrimaryItemCount * kItemBytes;
const unsigned kExpandedBytes = kInventoryBytes - kPrimaryBytes;
const size_t kSqlLimit = 24000u;
const size_t kBlobChunk = 8000u;

template<class T> std::string Number(T value) {
    std::ostringstream out; out << value; return out.str();
}
std::string Hex(const void* data, size_t size) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    static const char digits[] = "0123456789abcdef";
    std::string result(size * 2u, '0');
    for (size_t i = 0; i < size; ++i) {
        result[i*2u] = digits[bytes[i] >> 4]; result[i*2u+1] = digits[bytes[i] & 15u];
    }
    return result;
}
bool Digest(const void* data, size_t size, unsigned char (&out)[32]) {
    if (!data || size > INT_MAX) return false;
    CNChecksumSha256 digest;
    return digest.MakeChecksumFromMemory(static_cast<const unsigned char*>(data),
        static_cast<int>(size), out, sizeof(out)) == CHECKSUM_RESULT_OK;
}
bool Sql(MySQL* db, const std::string& statement) {
    // MySQL::set_query uses vsprintf BEFORE checking length. Never call it
    // with an unbounded image or with the statement itself as a format string.
    return db && statement.size() < kSqlLimit &&
        db->set_query("%s", statement.c_str()) && db->exec_redacted();
}
void Error(const Header& h, const char* phase) {
    LogManager::logFormat(1, __FILE__, "FuryDB", __LINE__,
        "[FURY_DB] phase=%s group=%d charac=%u action=%u", phase,
        h.server_group, h.charac_no, h.action);
}
bool ConnectionId(MySQL* db, unsigned& value) {
    unsigned autocommit=0;
    return Sql(db, "SELECT CONNECTION_ID(),@@autocommit") && db->get_n_rows() == 1 &&
        db->fetch() && db->get_uint(0, value) && value != 0 &&
        db->get_uint(1,autocommit) && autocommit==1;
}
class Connection {
public:
    explicit Connection(MySQL* value) : db(value), id(0) {}
    bool pin() { return ConnectionId(db, id); }
    bool same() { unsigned current=0; return id && ConnectionId(db,current) && current==id; }
    std::string condition() const { return "CONNECTION_ID()=" + Number(id); }
    MySQL* db; unsigned id;
};
class Transaction {
public:
    explicit Transaction(Connection& value) : connection(value), active(false) {}
    bool begin() {
        if (!connection.same()) return false;
        // START may be replayed by the native MySQL owner on a new session.
        // Even a failed acknowledgement therefore requires current-session
        // cleanup; restricting rollback to the original id would leak a TX.
        active=true;
        return Sql(connection.db,"START TRANSACTION") && connection.same();
    }
    bool commit() {
        if (!active || !connection.same() || !Sql(connection.db,"COMMIT")) return false;
        active=false; return connection.same();
    }
    ~Transaction() {
        if(active && !Sql(connection.db,"ROLLBACK"))
            (void)connection.db->reset_connection_redacted();
    }
private: Connection& connection; bool active;
};
class CharacterLock {
public:
    CharacterLock(Connection& c, int group, unsigned character)
        : connection(c), attempted(false), name("cn12.fury."+Number(group)+"."+Number(character)) {}
    bool acquire() {
        if(!connection.same())return false;
        attempted=true;
        int got=0;
        const bool held = Sql(connection.db,"SELECT GET_LOCK('"+name+"',0)") &&
            connection.db->get_n_rows()==1 && connection.db->fetch() &&
            connection.db->get_int(0,got) && got==1;
        return held && connection.same();
    }
    ~CharacterLock() {
        // RELEASE_LOCK only releases a lock held by the current session;
        // this also cleans a GET_LOCK replayed after reconnect.
        if(attempted && !Sql(connection.db,"DO RELEASE_LOCK('"+name+"')"))
            (void)connection.db->reset_connection_redacted();
    }
private: Connection& connection; bool attempted; std::string name;
};
std::string StateWhere(const Header& h) {
    return "server_group="+Number(h.server_group)+" AND charac_no="+Number(h.charac_no)+
        " AND box_item_id="+Number(increase_chance_lottery::kBoxItemId);
}
std::string TokenWhere(const Header& h) {
    return "server_group="+Number(h.server_group)+" AND operation_token="+Number(h.token);
}
bool CharacterOwner(MySQL* db, unsigned character, unsigned& owner) {
    int deleted=1;
    return Sql(db,"SELECT m_id,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+Number(character)+" LIMIT 2") &&
        db->get_n_rows()==1 && db->fetch() && db->get_uint(0,owner) && owner &&
        db->get_int(1,deleted) && deleted==0;
}
// 0=both optional tables absent, 1=exact compatible schema, -1=partial/unreadable.
int Schema(MySQL* db) {
    if (!Sql(db,"SELECT table_name,engine FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN ('"+
            std::string(kStateTable)+"','"+kOutboxTable+"')")) return -1;
    if (db->get_n_rows()==0) return 0;
    if (db->get_n_rows()!=2) return -1;
    for (int i=0;i<2;++i) { char engine[16]={}; if(!db->fetch() || !db->get_str(1,engine,sizeof(engine)) || std::strcmp(engine,"InnoDB")) return -1; }
    struct Column {const char* table;const char* name;const char* type;bool unsigned_type;bool nullable;unsigned octets;};
    const Column columns[]={
        {kStateTable,"server_group","smallint",true,false,0},
        {kStateTable,"charac_no","int",true,false,0},
        {kStateTable,"box_item_id","int",true,false,0},
        {kStateTable,"account_id","int",true,false,0},
        {kStateTable,"pool_sha256","binary",false,false,32},
        {kStateTable,"progress","binary",false,false,15},
        {kStateTable,"pending_token","bigint",true,true,0},
        {kStateTable,"updated_at","datetime",false,false,0},
        {kOutboxTable,"server_group","smallint",true,false,0},
        {kOutboxTable,"operation_token","bigint",true,false,0},
        {kOutboxTable,"charac_no","int",true,false,0},
        {kOutboxTable,"box_item_id","int",true,false,0},
        {kOutboxTable,"account_id","int",true,false,0},
        {kOutboxTable,"payload_sha256","binary",false,false,32},
        {kOutboxTable,"payload","mediumblob",false,false,16777215},
        {kOutboxTable,"phase","tinyint",true,false,0},
        {kOutboxTable,"created_at","datetime",false,false,0},
        {kOutboxTable,"updated_at","datetime",false,false,0}
    };
    if(!Sql(db,"SELECT table_name,column_name,data_type,column_type,is_nullable,COALESCE(character_octet_length,0) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name IN ('"+
        std::string(kStateTable)+"','"+kOutboxTable+"')") || db->get_n_rows()!=18)return -1;
    unsigned seen=0;
    for(unsigned row=0;row<18;++row) {
        char table[80]={},name[40]={},type[32]={},fulltype[64]={},nullable[8]={};unsigned octets=0;
        if(!db->fetch() || !db->get_str(0,table,sizeof(table)) || !db->get_str(1,name,sizeof(name)) ||
            !db->get_str(2,type,sizeof(type)) || !db->get_str(3,fulltype,sizeof(fulltype)) ||
            !db->get_str(4,nullable,sizeof(nullable)) || !db->get_uint(5,octets))return -1;
        unsigned i=0;for(;i<18;++i)if(!std::strcmp(table,columns[i].table) && !std::strcmp(name,columns[i].name))break;
        if(i==18 || (seen&(1u<<i)) || std::strcmp(type,columns[i].type) ||
            (std::strstr(fulltype,"unsigned")!=0)!=columns[i].unsigned_type ||
            std::strcmp(nullable,columns[i].nullable?"YES":"NO") || octets!=columns[i].octets)return -1;
        seen|=1u<<i;
    }
    struct Index {const char* table;const char* name;const char* columns;unsigned non_unique;};
    const Index indexes[]={
        {kStateTable,"PRIMARY","server_group,charac_no,box_item_id",0},
        {kOutboxTable,"PRIMARY","server_group,operation_token",0},
        {kOutboxTable,"pending_character","server_group,charac_no,phase",1}
    };
    for(unsigned i=0;i<3;++i) {
        char names[128]={};unsigned non_unique=9,prefixes=9;
        if(!Sql(db,"SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ','),MAX(non_unique),SUM(sub_part IS NOT NULL) FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='"+
            std::string(indexes[i].table)+"' AND index_name='"+indexes[i].name+"'") || !db->fetch() ||
            !db->get_str(0,names,sizeof(names)) || !db->get_uint(1,non_unique) || !db->get_uint(2,prefixes) ||
            std::strcmp(names,indexes[i].columns) || non_unique!=indexes[i].non_unique || prefixes)return -1;
    }
    return seen==((1u<<18)-1u)?1:-1;
}
bool ReadBytes(MySQL* db, int column, size_t limit, std::vector<unsigned char>& out) {
    if (!db->is_valid_data(column)) return false;
    int length=db->get_binary_length(column);
    if (length<0 || static_cast<size_t>(length)>limit) return false;
    out.assign(length,0);
    return length==0 || db->get_binary(column,out.data(),length);
}
bool ReadFixed(MySQL* db,int column,void* out,size_t size) {
    return db->is_valid_data(column) && db->get_binary_length(column)==static_cast<int>(size) &&
        db->get_binary(column,out,static_cast<int>(size));
}
bool Compress(const void* raw,unsigned size,std::vector<unsigned char>& out) {
    uLongf length=compressBound(size);out.assign(length+4u,0);std::memcpy(out.data(),&size,4);
    if(compress2(out.data()+4,&length,static_cast<const Bytef*>(raw),size,Z_DEFAULT_COMPRESSION)!=Z_OK)return false;
    out.resize(length+4u);return true;
}
bool Decode(const std::vector<unsigned char>& encoded,unsigned capacity,unsigned unit,
            std::vector<unsigned char>& raw,bool exact) {
    raw.assign(capacity,0);
    if(encoded.empty())return !exact;
    if(encoded.size()<4u || encoded.size()>compressBound(capacity)+4u)return false;
    unsigned declared=0;std::memcpy(&declared,encoded.data(),4);declared&=0x3fffffffu;
    if(declared>capacity || (unit && declared%unit) || (exact && declared!=capacity))return false;
    uLongf length=declared;
    return uncompress(raw.data(),&length,encoded.data()+4,encoded.size()-4)==Z_OK && length==declared;
}
bool SetBlob(Connection& c,const char* variable,const void* data,size_t size) {
    if(!c.same() || !Sql(c.db,"SET @"+std::string(variable)+"=''"))return false;
    const unsigned char* bytes=static_cast<const unsigned char*>(data);
    for(size_t off=0;off<size;off+=kBlobChunk) {
        size_t count=std::min(kBlobChunk,size-off);
        if(!c.same() || !Sql(c.db,"SET @"+std::string(variable)+"=CONCAT(@"+variable+",UNHEX('"+
                Hex(bytes+off,count)+"'))"))return false;
    }
    if(!c.same() || !Sql(c.db,"SELECT @"+std::string(variable)) || !c.db->fetch())return false;
    std::vector<unsigned char> check;
    return ReadBytes(c.db,0,size,check) && check.size()==size &&
        (size==0 || !std::memcmp(check.data(),data,size)) && c.same();
}
struct State {
    unsigned account;unsigned char pool_hash[32];Progress progress;uint64_t pending;
    State():account(0),pool_hash(),progress(),pending(0){}
};
bool ReadState(Connection& c,const Header& h,State& state,bool& found,bool lock=false) {
    found=false;
    if(!c.same() || !Sql(c.db,"SELECT account_id,pool_sha256,progress,COALESCE(pending_token,0) FROM "+
            std::string(kStateTable)+" WHERE "+StateWhere(h)+(lock?" FOR UPDATE":"")))return false;
    int rows=c.db->get_n_rows();if(rows==0)return c.same();
    unsigned long long pending=0;
    if(rows!=1 || !c.db->fetch() || !c.db->get_uint(0,state.account) ||
        !ReadFixed(c.db,1,state.pool_hash,32) || !ReadFixed(c.db,2,&state.progress,sizeof(state.progress)) ||
        !c.db->get_ulonglong(3,pending) || !increase_chance_lottery::ValidProgress(state.progress))return false;
    state.pending=pending;found=true;return c.same();
}
struct Stored {
    unsigned account,character,box,phase;unsigned char hash[32];
    std::unique_ptr<ApplyRequest> request;
    Stored():account(0),character(0),box(0),phase(0),hash(),request(new ApplyRequest){}
};
bool ReadStored(Connection& c,const Header& h,Stored& value,bool& found,bool lock=false) {
    found=false;
    if(!c.same() || !Sql(c.db,"SELECT account_id,charac_no,box_item_id,phase,payload_sha256,payload FROM "+
            std::string(kOutboxTable)+" WHERE "+TokenWhere(h)+(lock?" FOR UPDATE":"")))return false;
    int rows=c.db->get_n_rows();if(rows==0)return c.same();
    std::vector<unsigned char> encoded,raw;
    if(rows!=1 || !c.db->fetch() || !c.db->get_uint(0,value.account) || !c.db->get_uint(1,value.character) ||
        !c.db->get_uint(2,value.box) || !c.db->get_uint(3,value.phase) || value.phase>2 ||
        !ReadFixed(c.db,4,value.hash,32) || !ReadBytes(c.db,5,compressBound(sizeof(ApplyRequest))+4u,encoded) ||
        !Decode(encoded,sizeof(ApplyRequest),0,raw,true))return false;
    std::memcpy(value.request.get(),raw.data(),sizeof(ApplyRequest));
    unsigned char digest[32];const ApplyRequest& r=*value.request;
    if(!ValidApply(r) || !Digest(&r,sizeof(r),digest) || std::memcmp(digest,value.hash,32) ||
        r.header.token!=h.token || r.header.server_group!=h.server_group ||
        r.header.account_id!=value.account || r.header.charac_no!=value.character ||
        r.pool.box_item_id!=value.box)return false;
    found=true;return c.same();
}
struct Domain {
    std::vector<unsigned char> primary_encoded,expanded_encoded,raw;
    unsigned money;
};
bool ReadDomain(Connection& c,unsigned character,Domain& value) {
    if(!c.same() || !Sql(c.db,"SELECT i.inventory,e.jewel,i.money FROM inventory i JOIN charac_inven_expand e ON e.charac_no=i.charac_no WHERE i.charac_no="+Number(character)+" LIMIT 2") ||
        c.db->get_n_rows()!=1 || !c.db->fetch())return false;
    std::vector<unsigned char> primary,expanded;
    if(!ReadBytes(c.db,0,compressBound(kPrimaryBytes)+4u,value.primary_encoded) ||
        !ReadBytes(c.db,1,compressBound(kExpandedBytes)+4u,value.expanded_encoded) ||
        !c.db->get_uint(2,value.money) || value.money>INT_MAX ||
        !Decode(value.primary_encoded,kPrimaryBytes,kItemBytes,primary,false) ||
        !Decode(value.expanded_encoded,kExpandedBytes,kItemBytes,expanded,false))return false;
    value.raw=primary;value.raw.insert(value.raw.end(),expanded.begin(),expanded.end());return c.same();
}
bool DomainIs(const Domain& value,const uint8_t* inventory,unsigned money) {
    return value.money==money && value.raw.size()==kInventoryBytes &&
        std::memcmp(value.raw.data(),inventory,kInventoryBytes)==0;
}
bool DomainRecoverable(const Domain& d,const ApplyRequest& r) {
    return d.raw.size()==kInventoryBytes && (d.money==r.before_money || d.money==r.after_money) &&
        (!std::memcmp(d.raw.data(),r.before_inventory,kPrimaryBytes) || !std::memcmp(d.raw.data(),r.after_inventory,kPrimaryBytes)) &&
        (!std::memcmp(d.raw.data()+kPrimaryBytes,r.before_inventory+kPrimaryBytes,kExpandedBytes) ||
         !std::memcmp(d.raw.data()+kPrimaryBytes,r.after_inventory+kPrimaryBytes,kExpandedBytes));
}
bool WriteDomain(Connection& c, const ApplyRequest& r, const Domain& current) {
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireForCharacter(r.header.server_group, r.header.charac_no) ||
      !write_guard.CoversDatabase(c.db) ||
      (gm_web_job_legacy::Enabled() && write_guard.BoundRoute().member != r.header.account_id))
    return false;
  if (!DomainRecoverable(current, r))
    return false;
  std::vector<unsigned char> primary, expanded;
  if (!Compress(r.after_inventory, kPrimaryBytes, primary) ||
      !Compress(r.after_inventory + kPrimaryBytes, kExpandedBytes, expanded))
    return false;
  if (std::memcmp(current.raw.data(), r.after_inventory, kPrimaryBytes) ||
      current.money != r.after_money) {
    if (!SetBlob(c,
                 "fury_old_primary",
                 current.primary_encoded.data(),
                 current.primary_encoded.size()) ||
        !SetBlob(c, "fury_new_primary", primary.data(), primary.size()) || !c.same() ||
        !Sql(c.db,
             "UPDATE inventory SET inventory=@fury_new_primary,money=" + Number(r.after_money) +
                 " WHERE charac_no=" + Number(r.header.charac_no) +
                 " AND BINARY inventory=@fury_old_primary AND money=" + Number(current.money) +
                 " AND " + c.condition()) ||
        c.db->getAffectedRowCount() != 1 || !c.same())
      return false;
  }
  if (std::memcmp(
          current.raw.data() + kPrimaryBytes, r.after_inventory + kPrimaryBytes, kExpandedBytes)) {
    if (!SetBlob(c,
                 "fury_old_expanded",
                 current.expanded_encoded.data(),
                 current.expanded_encoded.size()) ||
        !SetBlob(c, "fury_new_expanded", expanded.data(), expanded.size()) || !c.same() ||
        !Sql(c.db,
             "UPDATE charac_inven_expand SET jewel=@fury_new_expanded WHERE charac_no=" +
                 Number(r.header.charac_no) + " AND BINARY jewel=@fury_old_expanded AND " +
                 c.condition()) ||
        c.db->getAffectedRowCount() != 1 || !c.same())
      return false;
  }
  Domain verified;
  return write_guard.Finish(ReadDomain(c, r.header.charac_no, verified) &&
                            DomainIs(verified, r.after_inventory, r.after_money));
}


bool SameBytes(const Inven_Item& a,const Inven_Item& b) {return !std::memcmp(&a,&b,sizeof(a));}
Inven_Item ItemAt(const uint8_t* bytes,unsigned index) {
    Inven_Item item;std::memcpy(&item,bytes+index*kItemBytes,sizeof(item));return item;
}
bool ValidateDelta(const ApplyRequest& r) {
    const unsigned source=static_cast<unsigned>(r.header.source_slot);
    Inven_Item box=ItemAt(r.before_inventory,source);
    if(box.item_id_!=increase_chance_lottery::kBoxItemId || box.item_category_!=2 || box.add_info_<=0)return false;
    if(r.header.action==kReset)return !std::memcmp(r.before_inventory,r.after_inventory,kInventoryBytes);
    Inven_Item desired_box=box;
    if(box.add_info_==1)desired_box.reset();else --desired_box.add_info_;
    Inven_Item reward;std::memcpy(&reward,r.reward,sizeof(reward));
    const increase_chance_lottery::Prize& prize=r.pool.prizes[r.selected-1u];
    if(reward.item_id_!=static_cast<int>(prize.item_id) || reward.item_category_!=2 ||
        reward.add_info_!=static_cast<int>(prize.count) || reward.item_id_==box.item_id_)return false;
    uint64_t added=0;unsigned changed_reward_slots=0;
    for(unsigned slot=0;slot<oldsrv::config::kMainInventoryItemCount;++slot) {
        Inven_Item before=slot==source?desired_box:ItemAt(r.before_inventory,slot);
        Inven_Item after=ItemAt(r.after_inventory,slot);
        if(SameBytes(before,after))continue;
        if(slot==0 || after.item_id_!=reward.item_id_ || after.item_category_!=2 || after.add_info_<=0)return false;
        if(before.item_id_==0) {
            Inven_Item expected=reward;expected.add_info_=after.add_info_;
            expected.globally_unique_id_=after.globally_unique_id_;
            if(!SameBytes(expected,after))return false;
            added+=static_cast<unsigned>(after.add_info_);
        } else {
            if(before.item_id_!=reward.item_id_ || before.add_info_<=0 || after.add_info_<=before.add_info_)return false;
            Inven_Item expected=before;expected.add_info_=after.add_info_;
            if(!SameBytes(expected,after))return false;
            added+=static_cast<unsigned>(after.add_info_-before.add_info_);
        }
        ++changed_reward_slots;
    }
    return added==prize.count && changed_reward_slots==1;
}
}  // namespace

bool ValidHeader(const Header& h,Operation operation) {
    return h.magic==kMagic && h.version==kVersion && h.operation==static_cast<unsigned>(operation) &&
        h.token!=0 && h.user_idx>=0 && h.server_group>=0 && h.server_group<18 &&
        h.account_id!=0 && h.charac_no!=0 && h.charac_no<=INT_MAX &&
        ((operation==kLoad && h.action==kDisplay && h.source_slot==-1) ||
         ((h.action==kDraw || h.action==kReset) && h.source_slot>0 &&
          h.source_slot<oldsrv::config::kMainInventoryItemCount));
}
bool ValidApply(const ApplyRequest& r) {
    if(!ValidHeader(r.header,kApply) || !increase_chance_lottery::ValidPool(r.pool) ||
        !increase_chance_lottery::ValidProgress(r.before) || !increase_chance_lottery::ValidProgress(r.after) ||
        r.before_money>INT_MAX || r.after_money>INT_MAX || r.reserved!=0 || r.automatic_reset>1)return false;
    Progress expected={};
    if(r.header.action==kDraw) {
        if(r.selected<1 || r.selected>10 || r.before_money!=r.after_money)return false;
        unsigned used=0;for(unsigned i=0;i<r.before.count;++i)used|=1u<<r.before.order[i];
        if(used&(1u<<r.selected))return false;
        uint32_t roll=0;for(unsigned i=1;i<r.selected;++i)if(!(used&(1u<<i)))roll+=r.pool.prizes[i-1].weight;
        uint8_t selected=0;bool automatic=false;
        if(!increase_chance_lottery::AdvanceDraw(r.pool,r.before,roll,expected,selected,automatic) ||
            selected!=r.selected || automatic!=(r.automatic_reset!=0))return false;
    } else {
        uint32_t money=0;unsigned char zero[kItemBytes]={};
        if(r.selected || r.automatic_reset || std::memcmp(r.reward,zero,sizeof(zero)) ||
            !increase_chance_lottery::AdvanceReset(r.pool,r.before,r.before_money,expected,money) || money!=r.after_money)return false;
    }
    return increase_chance_lottery::SameProgress(expected,r.after) && ValidateDelta(r);
}

namespace {
bool SamePool(const State& state,const Pool& pool) {
    unsigned char hash[32];return Digest(&pool,sizeof(pool),hash) && !std::memcmp(hash,state.pool_hash,32);
}
bool SameOwner(const Stored& stored,const Header& h) {
    return stored.account==h.account_id && stored.character==h.charac_no &&
        stored.box==increase_chance_lottery::kBoxItemId;
}
bool SameRequest(const Stored& stored,const ApplyRequest& request) {
    unsigned char hash[32];
    return SameOwner(stored,request.header) && Digest(&request,sizeof(request),hash) &&
        !std::memcmp(hash,stored.hash,32) && !std::memcmp(&request,stored.request.get(),sizeof(request));
}
bool EnsureState(Connection& c,const LoadRequest& request,State& state) {
    bool found=false;
    if(!ReadState(c,request.header,state,found))return false;
    if(found)return state.account==request.header.account_id && SamePool(state,request.pool);
    unsigned char hash[32];Progress zero={};
    if(!Digest(&request.pool,sizeof(request.pool),hash))return false;
    Transaction tx(c);
    if(!tx.begin() || !Sql(c.db,"INSERT INTO "+std::string(kStateTable)+
            "(server_group,charac_no,box_item_id,account_id,pool_sha256,progress,pending_token,updated_at) SELECT "+
            Number(request.header.server_group)+","+Number(request.header.charac_no)+","+Number(request.pool.box_item_id)+","+
            Number(request.header.account_id)+",UNHEX('"+Hex(hash,32)+"'),UNHEX('"+Hex(&zero,sizeof(zero))+"'),NULL,NOW() FROM DUAL WHERE "+c.condition()) ||
        c.db->getAffectedRowCount()!=1 || !tx.commit())return false;
    return ReadState(c,request.header,state,found) && found && state.account==request.header.account_id && SamePool(state,request.pool);
}

// Called only after immutable intent exists. Any false result is recovery-
// pending, never a normal failure permitting another random draw.
bool MarkApplied(Connection& c,const Stored& stored) {
    const ApplyRequest& r=*stored.request;State state;Stored current;bool found=false,operation_found=false;
    Transaction tx(c);
    if(!tx.begin() || !ReadState(c,r.header,state,found,true) || !found ||
        !ReadStored(c,r.header,current,operation_found,true) || !operation_found ||
        !SameRequest(current,r) || current.phase!=0 || state.account!=r.header.account_id ||
        state.pending!=r.header.token || !SamePool(state,r.pool) ||
        !increase_chance_lottery::SameProgress(state.progress,r.before))return false;
    if(!Sql(c.db,"UPDATE "+std::string(kStateTable)+" SET progress=UNHEX('"+Hex(&r.after,sizeof(r.after))+"'),updated_at=NOW() WHERE "+
            StateWhere(r.header)+" AND account_id="+Number(r.header.account_id)+" AND pending_token="+Number(r.header.token)+
            " AND BINARY progress=UNHEX('"+Hex(&r.before,sizeof(r.before))+"') AND "+c.condition()) || c.db->getAffectedRowCount()!=1 || !c.same() ||
        !Sql(c.db,"UPDATE "+std::string(kOutboxTable)+" SET phase=1,updated_at=NOW() WHERE "+TokenWhere(r.header)+
            " AND phase=0 AND "+c.condition()) || c.db->getAffectedRowCount()!=1)return false;
    return tx.commit();
}
bool MarkFinal(Connection& c,const Stored& stored) {
    const ApplyRequest& r=*stored.request;State state;Stored current;bool found=false,operation_found=false;
    Transaction tx(c);
    if(!tx.begin() || !ReadState(c,r.header,state,found,true) || !found ||
        !ReadStored(c,r.header,current,operation_found,true) || !operation_found ||
        !SameRequest(current,r) || current.phase!=1 || state.account!=r.header.account_id ||
        state.pending!=r.header.token || !SamePool(state,r.pool) ||
        !increase_chance_lottery::SameProgress(state.progress,r.after))return false;
    if(!Sql(c.db,"UPDATE "+std::string(kStateTable)+" SET pending_token=NULL,updated_at=NOW() WHERE "+StateWhere(r.header)+
            " AND account_id="+Number(r.header.account_id)+" AND pending_token="+Number(r.header.token)+
            " AND BINARY progress=UNHEX('"+Hex(&r.after,sizeof(r.after))+"') AND "+c.condition()) || c.db->getAffectedRowCount()!=1 || !c.same() ||
        !Sql(c.db,"UPDATE "+std::string(kOutboxTable)+" SET phase=2,updated_at=NOW() WHERE "+TokenWhere(r.header)+
            " AND phase=1 AND "+c.condition()) || c.db->getAffectedRowCount()!=1)return false;
    return tx.commit();
}
bool ResumeIntent(Connection& c,const Stored& stored,bool finalize) {
    const ApplyRequest& r=*stored.request;State state;bool found=false;
    if(!ReadState(c,r.header,state,found) || !found || state.account!=r.header.account_id ||
        state.pending!=r.header.token || !SamePool(state,r.pool))return false;
    Domain domain;
    if(!ReadDomain(c,r.header.charac_no,domain))return false;
    if(stored.phase==0) {
        if(!increase_chance_lottery::SameProgress(state.progress,r.before) ||
            !DomainRecoverable(domain,r) || !WriteDomain(c,r,domain) || !MarkApplied(c,stored))return false;
    } else if(stored.phase==1) {
        if(!increase_chance_lottery::SameProgress(state.progress,r.after) || !DomainIs(domain,r.after_inventory,r.after_money))return false;
    } else return false;
    if(!finalize)return true;
    Stored applied;bool operation_found=false;
    return ReadStored(c,r.header,applied,operation_found) && operation_found && applied.phase==1 &&
        SameRequest(applied,r) && MarkFinal(c,applied);
}
bool RecoverLocked(Connection& c,MySQL* identity_db,const Header& owner) {
    State state;bool found=false;
    if(!ReadState(c,owner,state,found))return false;
    if(found && state.account!=owner.account_id)return false;
    if(!found || !state.pending) {
        // A ledger transition always pairs these fields in one transaction.
        // Never hide an orphaned unfinished outbox row after corruption.
        unsigned count=0;
        return c.same() && Sql(c.db,"SELECT COUNT(*) FROM "+std::string(kOutboxTable)+
            " WHERE server_group="+Number(owner.server_group)+" AND charac_no="+Number(owner.charac_no)+" AND phase<2") &&
            c.db->fetch() && c.db->get_uint(0,count) && count==0 && c.same();
    }
    Header key=owner;key.token=state.pending;Stored stored;bool present=false;unsigned actual_owner=0;
    if(!ReadStored(c,key,stored,present) || !present || !SameOwner(stored,owner) || stored.phase>1 ||
        !CharacterOwner(identity_db,owner.charac_no,actual_owner) || actual_owner!=owner.account_id)return false;
    return ResumeIntent(c,stored,true);
}
Code LoadCore(MySQL* identity_db,MySQL* db,const LoadRequest& request,Progress& progress) {
    unsigned owner=0;
    if(!ValidHeader(request.header,kLoad) || !increase_chance_lottery::ValidPool(request.pool))return kInvalid;
    if(!CharacterOwner(identity_db,request.header.charac_no,owner))return kDatabaseFailure;
    if(owner!=request.header.account_id)return kConflict;
    const int schema=Schema(db);if(schema==0)return kDatabaseFailure;if(schema!=1)return kRecoveryPending;
    Connection c(db);if(!c.pin())return kRecoveryPending;
    CharacterLock lock(c,request.header.server_group,request.header.charac_no);if(!lock.acquire())return kRecoveryPending;
    if(!RecoverLocked(c,identity_db,request.header))return kRecoveryPending;
    State state;
    if(!EnsureState(c,request,state))return kRecoveryPending;
    progress=state.progress;return kSuccess;
}
Code ApplyCore(MySQL* identity_db,MySQL* db,const ApplyRequest& request,Progress& progress) {
    if(!ValidApply(request))return kInvalid;
    unsigned owner=0;
    // A duplicate request may already have durable intent. Do not classify
    // failures as harmless until this token's absence has actually been read.
    if(!CharacterOwner(identity_db,request.header.charac_no,owner))return kRecoveryPending;
    if(owner!=request.header.account_id)return kConflict;
    if(Schema(db)!=1)return kRecoveryPending;
    Connection c(db);if(!c.pin())return kRecoveryPending;
    CharacterLock lock(c,request.header.server_group,request.header.charac_no);if(!lock.acquire())return kRecoveryPending;
    Stored old;bool exists=false;
    if(!ReadStored(c,request.header,old,exists))return kRecoveryPending;
    if(exists) {
        if(!SameRequest(old,request))return kConflict;
        if(old.phase==2) { progress=request.after;return kSuccess; } // Never replay acknowledged native state.
        if(!ResumeIntent(c,old,false))return kRecoveryPending;
        progress=request.after;return kSuccess;
    }
    State state;bool found=false;
    if(!ReadState(c,request.header,state,found))return kRecoveryPending;
    if(!found || state.account!=request.header.account_id || !SamePool(state,request.pool) ||
        !increase_chance_lottery::SameProgress(state.progress,request.before))return kConflict;
    if(state.pending)return kRecoveryPending;
    Domain before;
    if(!ReadDomain(c,request.header.charac_no,before))return kDatabaseFailure;
    if(!DomainIs(before,request.before_inventory,request.before_money))return kConflict;
    unsigned char digest[32];std::vector<unsigned char> payload;
    if(!Digest(&request,sizeof(request),digest) || !Compress(&request,sizeof(request),payload) ||
        !SetBlob(c,"fury_payload",payload.data(),payload.size()))return kDatabaseFailure;
    {
        Transaction tx(c);
        if(!tx.begin() || !ReadState(c,request.header,state,found,true) || !found || state.pending ||
            state.account!=request.header.account_id || !SamePool(state,request.pool) ||
            !increase_chance_lottery::SameProgress(state.progress,request.before))return kDatabaseFailure;
        if(!Sql(c.db,"INSERT INTO "+std::string(kOutboxTable)+
                "(server_group,operation_token,charac_no,box_item_id,account_id,payload_sha256,payload,phase,created_at,updated_at) SELECT "+
                Number(request.header.server_group)+","+Number(request.header.token)+","+Number(request.header.charac_no)+","+
                Number(request.pool.box_item_id)+","+Number(request.header.account_id)+",UNHEX('"+Hex(digest,32)+"'),@fury_payload,0,NOW(),NOW() FROM DUAL WHERE "+c.condition()) ||
            c.db->getAffectedRowCount()!=1 || !c.same() ||
            !Sql(c.db,"UPDATE "+std::string(kStateTable)+" SET pending_token="+Number(request.header.token)+",updated_at=NOW() WHERE "+
                StateWhere(request.header)+" AND account_id="+Number(request.header.account_id)+" AND pending_token IS NULL AND BINARY progress=UNHEX('"+
                Hex(&request.before,sizeof(request.before))+"') AND "+c.condition()) || c.db->getAffectedRowCount()!=1)return kDatabaseFailure;
        // COMMIT may have reached the server even if its acknowledgement is
        // lost. From this point every error is recovery-pending.
        if(!tx.commit())return kRecoveryPending;
    }
    Stored intent;bool present=false;
    if(!ReadStored(c,request.header,intent,present) || !present || !SameRequest(intent,request) ||
        !ResumeIntent(c,intent,false))return kRecoveryPending;
    progress=request.after;return kSuccess;
}
Code FinalizeCore(MySQL* identity_db,MySQL* db,const Header& header,Progress& progress) {
    if(!ValidHeader(header,kFinalize))return kInvalid;
    unsigned owner=0;
    if(!CharacterOwner(identity_db,header.charac_no,owner) || owner!=header.account_id || Schema(db)!=1)return kRecoveryPending;
    Connection c(db);if(!c.pin())return kRecoveryPending;
    CharacterLock lock(c,header.server_group,header.charac_no);if(!lock.acquire())return kRecoveryPending;
    Stored stored;bool found=false;
    if(!ReadStored(c,header,stored,found) || !found || !SameOwner(stored,header))return kRecoveryPending;
    Header expected=header;expected.operation=kApply;
    if(std::memcmp(&expected,&stored.request->header,sizeof(Header)))return kConflict;
    if(stored.phase==2) {progress=stored.request->after;return kSuccess;}
    Domain domain;
    if(stored.phase!=1 || !ReadDomain(c,header.charac_no,domain) ||
        !DomainIs(domain,stored.request->after_inventory,stored.request->after_money) || !MarkFinal(c,stored))return kRecoveryPending;
    progress=stored.request->after;return kSuccess;
}
bool RecoverCore(MySQL* identity_db,MySQL* db,int group,unsigned character) {
    const int schema=Schema(db);
    if(schema==0)return true; // Feature not installed: ordinary native login remains available.
    unsigned owner=0;
    if(schema!=1 || !CharacterOwner(identity_db,character,owner))return false;
    Header h={};h.server_group=group;h.charac_no=character;h.account_id=owner;
    Connection c(db);if(!c.pin())return false;
    CharacterLock lock(c,group,character);return lock.acquire() && RecoverLocked(c,identity_db,h);
}
}  // namespace

// FURY_DB_CORE_END

namespace {
MySQL* DatabaseHandle(int index,int group) {
    DBMgr* const mgr=GlobalData::s_db_mgr;
    if(!mgr || group<0 || group>=18)return 0;
    return mgr->isActiveGlobalDB()
        ? mgr->GetDBHandleServerGroup(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group))
        : mgr->GetDBHandleExact(static_cast<ENUM_DB_HANDLE_IDX>(index),static_cast<ENUM_SERVER_GROUP>(group));
}
bool QueueBytes(const Header& header,const void* bytes,int size,int queue) {
    BigStreamPool* const pool=GlobalData::big_stream_pool();
    MsgQueueMgr* const queues=GlobalData::msgq_mgr();
    if(!pool || !queues || !bytes || size<=0 || size+8>=65536)return false;
    Stream* const stream=pool->Acquire(__FILE__,__LINE__);if(!stream)return false;
    CStreamGuard guard(stream,true);
    if(stream->size()<size+8 || !stream->enable_in(size+8) || !stream->get_buffer())return false;
    *guard<<static_cast<int>(kDbSignal);*guard<<header.user_idx;
    void* const data=guard.GetInBufferUntyped(size);if(!data)return false;
    std::memcpy(data,bytes,size);return queues->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),guard)==1;
}
}
bool QueueLoad(const LoadRequest& request) {
    return ValidHeader(request.header,kLoad) && increase_chance_lottery::ValidPool(request.pool) &&
        QueueBytes(request.header,&request,sizeof(request),MsgQueueMgr::DB_Q);
}
bool QueueApply(const ApplyRequest& request) {
    return ValidApply(request) && QueueBytes(request.header,&request,sizeof(request),MsgQueueMgr::DB_Q);
}
bool QueueFinalize(const Header& applied_header) {
    Header h=applied_header;h.operation=kFinalize;
    return ValidHeader(h,kFinalize) && QueueBytes(h,&h,sizeof(h),MsgQueueMgr::DB_Q);
}
bool RecoverPendingForCharacter(int group,uint32_t character) {
    if(group<0 || group>=18 || !character || character>INT_MAX)return false;
    return RecoverCore(DatabaseHandle(2,group),DatabaseHandle(3,group),group,character);
}
bool Database::dispatch(int signal,int user_idx,Stream* stream) {
    if(signal!=kDbSignal || !stream || !stream->enable_out(sizeof(Header)))return false;
    Header h;std::memcpy(&h,stream->get_buffer(),sizeof(h));
    if(h.user_idx!=user_idx)return false;
    const int size=stream->length();Result result={};result.header=h;result.code=kInvalid;
    MySQL* identity=DatabaseHandle(2,h.server_group);MySQL* state=DatabaseHandle(3,h.server_group);
    if(h.operation==kLoad && size==sizeof(LoadRequest)) {
        LoadRequest request;std::memcpy(&request,stream->get_buffer(),sizeof(request));
        result.code=LoadCore(identity,state,request,result.progress);
    } else if(h.operation==kApply && size==sizeof(ApplyRequest)) {
        std::unique_ptr<ApplyRequest> request(new ApplyRequest);
        std::memcpy(request.get(),stream->get_buffer(),sizeof(*request));
        result.code=ApplyCore(identity,state,*request,result.progress);
    } else if(h.operation==kFinalize && size==sizeof(Header)) {
        result.code=FinalizeCore(identity,state,h,result.progress);
    }
    if(result.code!=kSuccess)Error(h,"operation-failed");
    return QueueBytes(h,&result,sizeof(result),MsgQueueMgr::DISPATCH_Q);
}

}  // namespace increase_chance_lottery_db
