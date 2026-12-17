#include "old_data/db/character/cn12_jumping_creation_store.h"
#include "old_game/activity/schedule/cn12_jumping_creation_profile.h"
#include <algorithm>
#include <limits>
#include <sstream>
#include <locale>

namespace cn12_jumping_creation_store {
namespace {
enum Kind { kNumber, kBytes, kTime };
struct Column { const char* name; Kind kind; };
const Column info[] = {
    {"charac_name",kBytes},{"job",kNumber},{"sex",kNumber},
    {"maxHP",kNumber},{"maxMP",kNumber},{"phy_attack",kNumber},
    {"phy_defense",kNumber},{"mag_attack",kNumber},{"mag_defense",kNumber},
    {"element_resist",kBytes},{"spec_property",kBytes},{"inven_weight",kNumber},
    {"hp_regen",kNumber},{"mp_regen",kNumber},{"move_speed",kNumber},
    {"attack_speed",kNumber},{"cast_speed",kNumber},{"hit_recovery",kNumber},
    {"jump",kNumber},{"charac_weight",kNumber},{"max_fatigue",kNumber},
    {"create_time",kTime},{"expert_job",kNumber},{"lev",kNumber},
    {"grow_type",kNumber},{"event_charac_level",kNumber}
};
const Column stat[] = {{"village",kNumber},{"exp",kNumber},{"HP",kNumber},
    {"forbidden_to_play",kNumber},{"forbidden_due_to",kTime},
    {"tutorial_flag",kNumber},{"escalade_tutorial_flag",kBytes}};
const Column inventory[] = {{"inventory",kBytes},{"coin",kNumber},{"equipslot",kBytes}};
const Column expand[] = {{"cargo",kBytes},{"cargo_capacity",kNumber},{"jewel",kBytes}};
const Column skill[] = {{"remain_sp",kNumber},{"skill_slot",kBytes},
    {"remain_sp_2nd",kNumber},{"skill_slot_2nd",kBytes},
    {"remain_sfp_1st",kNumber},{"remain_sfp_2nd",kNumber}};
const Column quest[] = {{"clear_quest",kBytes}};
const Column npc[] = {{"npc_cnt",kNumber},{"npc_data",kBytes}};
const Column dungeon[] = {{"dungeon",kBytes}};
struct Shape { const char* name; const Column* cols; size_t count; bool second; };
const Shape shapes[] = {
    {"charac_info",info,26,false},{"charac_stat",stat,7,false},
    {"inventory",inventory,3,true},{"charac_inven_expand",expand,3,true},
    {"skill",skill,6,true},{"pvp_result",0,0,false},
    {"new_charac_quest",quest,1,false},{"charac_npc",npc,2,false},
    {"member_dungeon",dungeon,1,false}
};
template<class T> std::string N(T v) { std::ostringstream s; s.imbue(std::locale::classic()); s<<v; return s.str(); }
bool Unsigned(const std::string& text, uint64_t* out) {
    if (!out || text.empty() || text.size()>20 || (text.size()>1 && text[0]=='0')) return false;
    uint64_t n=0;
    for(size_t i=0;i<text.size();++i) {
        if(text[i]<'0'||text[i]>'9') return false;
        const uint64_t d=static_cast<uint64_t>(text[i]-'0');
        if(n>(std::numeric_limits<uint64_t>::max()-d)/10u) return false;
        n=n*10u+d;
    }
    *out=n; return true;
}
bool Number(const std::string& s) {
    uint64_t n=0;
    if(!s.empty()&&s[0]=='-') return s!="-0"&&Unsigned(s.substr(1),&n)&&n<=UINT64_C(2147483648);
    return Unsigned(s,&n)&&n<=UINT64_C(4294967295);
}
bool Identifier(const std::string& s) {
    if(s.empty()||s.size()>40) return false;
    for(size_t i=0;i<s.size();++i) if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||(s[i]>='0'&&s[i]<='9')||s[i]=='_')) return false;
    return true;
}
std::string Hex(const std::string& s) {
    static const char h[]="0123456789abcdef"; std::string out(s.size()*2,'0');
    for(size_t i=0;i<s.size();++i){unsigned c=static_cast<unsigned char>(s[i]);out[i*2]=h[c>>4];out[i*2+1]=h[c&15];}return out;
}
std::string Binary(const std::string& s) { return "UNHEX('"+Hex(s)+"')"; }
std::string TableName(const Routes& r, Table t) { return "`"+(shapes[t].second?r.inventory_schema:r.game_schema)+"`.`"+shapes[t].name+"`"; }
std::string Journal(const Routes& r) { return "`"+r.quota_schema+"`.`cn12_jumping_creation_journal`"; }
std::string Parts(const Routes& r) { return "`"+r.quota_schema+"`.`cn12_jumping_creation_parts`"; }
std::string Key(uint32_t account) { return "campaign_id="+N(kCampaign)+" AND account_id="+N(account); }
std::string Columns(Table t, bool select) {
    std::string s;for(size_t i=0;i<shapes[t].count;++i){if(i)s+=",";if(select&&shapes[t].cols[i].kind==kTime)s+="UNIX_TIMESTAMP(`"+std::string(shapes[t].cols[i].name)+"`)";else s+="`"+std::string(shapes[t].cols[i].name)+"`";}return s;
}
std::string Value(const Column& c,const std::string& v) {
    // Names are CP936 from the authenticated CN client. UNHEX is binary:
    // explicitly label GBK before assignment into the UTF8 production column.
    // Every other byte field remains a byte-exact inventory/skill blob.
    if(std::string(c.name)=="charac_name")return "CONVERT("+Binary(v)+" USING gbk)";
    return c.kind==kBytes?Binary(v):(c.kind==kTime?(v=="0"?"'0000-00-00 00:00:00'":"FROM_UNIXTIME("+v+")"):v);
}
void Word(Bytes& b,uint32_t n){for(unsigned i=0;i<4;++i)b.push_back(static_cast<uint8_t>(n>>(8*i)));}
void String(Bytes& b,const std::string& s){Word(b,static_cast<uint32_t>(s.size()));b.insert(b.end(),s.begin(),s.end());}
struct Reader {
    const Bytes& bytes; size_t at; bool good;
    explicit Reader(const Bytes& b):bytes(b),at(0),good(true){}
    uint32_t Word(){if(!good||at>bytes.size()||bytes.size()-at<4){good=false;return 0;}uint32_t n=0;for(unsigned i=0;i<4;++i)n|=uint32_t(bytes[at++])<<(8*i);return n;}
    std::string String(){uint32_t n=Word();if(!good||n>kMaximumPlanBytes||at>bytes.size()||n>bytes.size()-at){good=false;return std::string();}std::string s(bytes.begin()+at,bytes.begin()+at+n);at+=n;return s;}
};
bool Query(Database& db,AccountCreationLease& lock,const std::string& sql,size_t columns,Rows* rows){return lock.StillOwned()&&db.Query(sql,columns,rows)&&lock.StillOwned();}
bool Execute(Database& db,AccountCreationLease& lock,const std::string& sql,uint64_t* n){return lock.StillOwned()&&db.Execute(sql,n)&&lock.StillOwned();}
class Transaction {
    Database& db_;AccountCreationLease& lock_;bool active_;
public:
    Transaction(Database& d,AccountCreationLease& l):db_(d),lock_(l),active_(false){}
    bool Begin(){uint64_t n=0;if(!lock_.StillOwned())return false;active_=true;return db_.Execute("START TRANSACTION",&n)&&lock_.StillOwned();}
    bool Commit(){uint64_t n=0;if(!active_||!lock_.StillOwned()||!db_.Execute("COMMIT",&n))return false;active_=false;return lock_.StillOwned();}
    ~Transaction(){if(active_){uint64_t n=0;if(!lock_.StillOwned()||!db_.Execute("ROLLBACK",&n))db_.ResetUncertainSession();}}
};
struct Stored {uint32_t charac;uint32_t state;uint32_t size;std::string digest;Plan plan;Stored():charac(0),state(0),size(0){} };
// 0 absent,1 complete immutable journal,-1 DB/corrupt. Never fabricate a plan.
int Load(Database& db,const Routes& routes,AccountCreationLease& lock,uint32_t account,Stored* out){
    Rows rows;if(!Query(db,lock,"SELECT charac_no,state,plan_size,plan_sha256,game_schema,inventory_schema FROM "+Journal(routes)+" WHERE "+Key(account)+" LIMIT 2",6,&rows))return -1;
    if(rows.empty())return 0;if(rows.size()!=1||rows[0].size()!=6)return -1;
    if(!Identifier(rows[0][4])||!Identifier(rows[0][5]))return -1;
    if(rows[0][4]!=routes.game_schema||rows[0][5]!=routes.inventory_schema)return -2;
    uint64_t c=0,s=0,n=0;if(!Unsigned(rows[0][0],&c)||!c||c>UINT32_MAX||!Unsigned(rows[0][1],&s)||s>2||!Unsigned(rows[0][2],&n)||!n||n>kMaximumPlanBytes||rows[0][3].size()!=32)return -1;
    Stored v;v.charac=static_cast<uint32_t>(c);v.state=static_cast<uint32_t>(s);v.size=static_cast<uint32_t>(n);v.digest=rows[0][3];
    if(!Query(db,lock,"SELECT part_no,payload FROM "+Parts(routes)+" WHERE "+Key(account)+" ORDER BY part_no",2,&rows))return -1;
    Bytes bytes;for(size_t i=0;i<rows.size();++i){uint64_t part=0;if(rows[i].size()!=2||!Unsigned(rows[i][0],&part)||part!=i||rows[i][1].empty()||rows[i][1].size()>kChunkBytes)return -1;if(i+1<rows.size()&&rows[i][1].size()!=kChunkBytes)return -1;bytes.insert(bytes.end(),rows[i][1].begin(),rows[i][1].end());if(bytes.size()>v.size)return -1;}
    std::string hash;if(bytes.size()!=v.size||!db.Sha256(bytes,&hash)||hash!=v.digest||!DecodePlan(bytes,&v.plan)||v.plan.account_id!=account)return -1;*out=v;return 1;
}
bool InfoMatches(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s,uint32_t ready){
    Rows rows;const std::string q="SELECT "+Columns(kInfo,true)+",cn12_creation_ready,delete_flag FROM "+TableName(r,kInfo)+" WHERE charac_no="+N(s.charac)+" AND m_id="+N(s.plan.account_id)+" LIMIT 2";
    if(!Query(db,lock,q,28,&rows)||rows.size()!=1||rows[0].size()!=28)return false;
    if(rows[0][26]!=N(ready)||rows[0][27]!="0")return false;
    return std::equal(s.plan.values[kInfo].begin(),s.plan.values[kInfo].end(),rows[0].begin());
}
// Build exact child row values in SQL session variables in <=4096-byte
// fragments. Variable readback and pinned-connection checks detect reconnect.
bool Stage(Database& db,AccountCreationLease& lock,const std::string& value){
    uint64_t n=0;if(!Execute(db,lock,"SET @cn12_jump_value=UNHEX('')",&n))return false;
    for(size_t off=0;off<value.size();off+=kChunkBytes)if(!Execute(db,lock,"SET @cn12_jump_value=CONCAT(@cn12_jump_value,"+Binary(value.substr(off,kChunkBytes))+")",&n))return false;
    Rows rows;return Query(db,lock,"SELECT @cn12_jump_value",1,&rows)&&rows.size()==1&&rows[0].size()==1&&rows[0][0]==value;
}
// SQL values for large blobs use one staged variable per column. Variables
// stay on the single leased connection; every eventual write guards its ID.
bool Values(Database& db,AccountCreationLease& lock,Table t,const Row& row,std::string* out){
    std::string values;for(size_t i=0;i<row.size();++i){if(i)values+=",";const Column& c=shapes[t].cols[i];
        if(c.kind==kBytes&&row[i].size()>1024){if(!Stage(db,lock,row[i]))return false;uint64_t n=0;const std::string var="@cn12_jump_field"+N(i);if(!Execute(db,lock,"SET "+var+"=@cn12_jump_value",&n))return false;values+=var;}
        else values+=Value(c,row[i]);}*out=values;return true;
}
bool ChildMatches(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s,Table t,bool* exists){
    const bool account=t==kMemberDungeon;std::string cols=shapes[t].count?Columns(t,true):"charac_no";
    Rows rows;if(!Query(db,lock,"SELECT "+cols+" FROM "+TableName(r,t)+" WHERE "+(account?"m_id=":"charac_no=")+N(account?s.plan.account_id:s.charac)+" LIMIT 2",shapes[t].count?shapes[t].count:1,&rows))return false;
    *exists=!rows.empty();if(rows.empty())return true;if(rows.size()!=1)return false;
    if(account)return true; // Account state is shared: never reset existing dungeon progress.
    if(t==kPvp)return rows[0].size()==1&&rows[0][0]==N(s.charac);
    return rows[0]==s.plan.values[t];
}
bool Materialize(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s){
    for(unsigned table=kStat;table<kTableCount;++table){Table t=static_cast<Table>(table);bool exists=false;
        if(!InfoMatches(db,r,lock,s,0)||!ChildMatches(db,r,lock,s,t,&exists))return false;
        if(exists)continue;std::string values;if(!Values(db,lock,t,s.plan.values[t],&values))return false;
        const bool account=t==kMemberDungeon;std::string cols=Columns(t,false);
        std::string q="INSERT INTO "+TableName(r,t)+" ("+(account?"m_id":"charac_no")+(cols.empty()?"":","+cols)+") SELECT "+N(account?s.plan.account_id:s.charac)+(values.empty()?"":","+values)+" FROM DUAL WHERE "+lock.GuardPredicate();uint64_t changed=0;
        // Any failed/ambiguous INSERT is reconciled by a fresh content read on
        // next recovery. Never replace an already-existing conflicting row.
        if(!Execute(db,lock,q,&changed)||changed!=1)return false;
        if(!ChildMatches(db,r,lock,s,t,&exists)||!exists)return false;
    }return true;
}
bool AllChildren(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s){for(unsigned t=kStat;t<kTableCount;++t){bool exists=false;if(!ChildMatches(db,r,lock,s,static_cast<Table>(t),&exists)||!exists)return false;}return true;}
bool Reserve(Database& db,const Routes& r,AccountCreationLease& lock,const Plan& p,Stored* out){
    Bytes bytes;std::string hash;if(!EncodePlan(p,&bytes)||!db.Sha256(bytes,&hash)||hash.size()!=32)return false;
    Transaction tx(db,lock);if(!tx.Begin())return false;Rows rows;
    if(!Query(db,lock,"SELECT COUNT(*) FROM "+TableName(r,kInfo)+" WHERE m_id="+N(p.account_id)+" AND delete_flag=0",1,&rows)||rows.size()!=1)return false;
    uint64_t count=0;if(!Unsigned(rows[0][0],&count)||count>=p.slot_limit)return false;
    uint64_t n=0;
    // Full immutable journal and auto-increment character identity are one
    // InnoDB commit. No MyISAM row is touched before that commit succeeds.
    if(!Execute(db,lock,"INSERT INTO "+Journal(r)+" (campaign_id,account_id,charac_no,state,plan_size,plan_sha256,game_schema,inventory_schema) SELECT "+N(kCampaign)+","+N(p.account_id)+",NULL,0,"+N(bytes.size())+","+Binary(hash)+","+Binary(r.game_schema)+","+Binary(r.inventory_schema)+" FROM DUAL WHERE "+lock.GuardPredicate(),&n)||n!=1)return false;
    std::string values;if(!Values(db,lock,kInfo,p.values[kInfo],&values))return false;
    if(!Execute(db,lock,"INSERT INTO "+TableName(r,kInfo)+" (m_id,"+Columns(kInfo,false)+",delete_flag,cn12_creation_ready) SELECT "+N(p.account_id)+","+values+",0,0 FROM DUAL WHERE "+lock.GuardPredicate(),&n)||n!=1)return false;
    if(!Query(db,lock,"SELECT LAST_INSERT_ID()",1,&rows)||rows.size()!=1)return false;uint64_t id=0;if(!Unsigned(rows[0][0],&id)||!id||id>UINT32_MAX)return false;
    if(!Execute(db,lock,"UPDATE "+Journal(r)+" SET charac_no="+N(id)+" WHERE "+Key(p.account_id)+" AND charac_no IS NULL AND state=0 AND "+lock.GuardPredicate(),&n)||n!=1)return false;
    for(size_t off=0;off<bytes.size();off+=kChunkBytes){std::string part(bytes.begin()+off,bytes.begin()+std::min(bytes.size(),off+kChunkBytes));
        if(!Execute(db,lock,"INSERT INTO "+Parts(r)+" (campaign_id,account_id,part_no,payload) SELECT "+N(kCampaign)+","+N(p.account_id)+","+N(off/kChunkBytes)+","+Binary(part)+" FROM DUAL WHERE "+lock.GuardPredicate(),&n)||n!=1)return false;}
    if(!tx.Commit())return false;
    const int loaded=Load(db,r,lock,p.account_id,out);return loaded==1&&out->charac==id&&out->digest==hash;
}
bool MarkReady(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s){
    Transaction tx(db,lock);if(!tx.Begin())return false;Rows rows;uint64_t n=0;
    if(!Query(db,lock,"SELECT state,charac_no,plan_sha256 FROM "+Journal(r)+" WHERE "+Key(s.plan.account_id)+" FOR UPDATE",3,&rows)||rows.size()!=1||rows[0].size()!=3||rows[0][0]!="0"||rows[0][1]!=N(s.charac)||rows[0][2]!=s.digest||!InfoMatches(db,r,lock,s,0)||!AllChildren(db,r,lock,s))return false;
    if(!Execute(db,lock,"UPDATE "+TableName(r,kInfo)+" SET cn12_creation_ready=1 WHERE charac_no="+N(s.charac)+" AND m_id="+N(s.plan.account_id)+" AND delete_flag=0 AND cn12_creation_ready=0 AND "+lock.GuardPredicate(),&n)||n!=1)return false;
    if(!Execute(db,lock,"UPDATE "+Journal(r)+" SET state=1 WHERE "+Key(s.plan.account_id)+" AND charac_no="+N(s.charac)+" AND state=0 AND plan_sha256="+Binary(s.digest)+" AND "+lock.GuardPredicate(),&n)||n!=1)return false;
    return tx.Commit();
}
bool ReadyIdentity(Database& db,const Routes& r,AccountCreationLease& lock,const Stored& s){
    // Once published, players may level or alter inventory. Never compare or
    // reapply starter postimages for state1/2. Identity/readiness alone matters.
    Rows rows;return Query(db,lock,"SELECT m_id,cn12_creation_ready,delete_flag FROM "+TableName(r,kInfo)+" WHERE charac_no="+N(s.charac)+" LIMIT 2",3,&rows)&&rows.size()==1&&rows[0].size()==3&&rows[0][0]==N(s.plan.account_id)&&rows[0][1]=="1"&&rows[0][2]=="0";
}
} // namespace

Plan::Plan():version(kPlanVersion),account_id(0),job(0),slot_limit(0),created_at(0){}
const char* ColumnNames(Table t){static const std::string all[kTableCount]={Columns(kInfo,false),Columns(kStat,false),Columns(kInventory,false),Columns(kExpand,false),Columns(kSkill,false),Columns(kPvp,false),Columns(kQuest,false),Columns(kNpc,false),Columns(kMemberDungeon,false)};return t<kInfo||t>=kTableCount?"":all[t].c_str();}
bool ValidatePlan(const Plan& p){
    if(p.version!=kPlanVersion||!p.account_id||p.job>=13||p.job==9||p.job==10||!p.slot_limit||p.slot_limit>kMaximumSlots||!p.created_at||p.original_payload.size()!=kLegacyPayloadBytes+cn12_jumping_creation::kExtensionBytes)return false;
    cn12_jumping_creation::CreationExtension extension;
    if(!cn12_jumping_creation::DecodeExtension(&p.original_payload[kLegacyPayloadBytes],cn12_jumping_creation::kExtensionBytes,p.account_id,static_cast<int>(p.job),&extension))return false;
    uint32_t raw_account=0;for(unsigned byte=0;byte<4;++byte)raw_account|=uint32_t(p.original_payload[byte])<<(byte*8);
    if(raw_account!=p.account_id||p.original_payload[0x22]!=p.job||p.original_payload[0x23]!=0)return false;
    size_t total=p.original_payload.size();for(unsigned t=0;t<kTableCount;++t){if(p.values[t].size()!=shapes[t].count)return false;for(size_t c=0;c<p.values[t].size();++c){total+=p.values[t][c].size();if(total>kMaximumPlanBytes/2||p.values[t][c].size()>32768)return false;if(shapes[t].cols[c].kind!=kBytes&&!Number(p.values[t][c]))return false;}}
    const Row& i=p.values[kInfo];const Row& s=p.values[kStat];const Row& sk=p.values[kSkill];uint64_t exp=0,sp=0;
    return i[0].size()>=4&&i[0].size()<=18&&i[0].find('\0')==std::string::npos&&i[0]==std::string(reinterpret_cast<const char*>(&p.original_payload[4]),i[0].size())&&p.original_payload[4+i[0].size()]==0&&i[1]==N(p.job)&&(i[2]=="0"||i[2]=="1")&&i[9].size()==8&&i[10].size()==34&&i[21]==N(p.created_at)&&i[23]=="20"&&i[24]=="0"&&i[25]=="0"&&Unsigned(s[1],&exp)&&exp==extension.experience&&s[2]=="100"&&s[3]=="0"&&s[4]=="0"&&(s[5]=="0"||s[5]=="-1")&&s[6]==std::string(16,'\0')&&Unsigned(sk[0],&sp)&&sp==extension.sp_first&&sk[0]==sk[2]&&sk[4]=="0"&&sk[5]=="0"&&!sk[1].empty()&&!sk[3].empty()&&p.values[kQuest][0].empty()&&p.values[kNpc][0]=="0"&&p.values[kNpc][1].empty()&&p.values[kMemberDungeon][0].empty();
}
bool EncodePlan(const Plan& p,Bytes* out){if(!out||!ValidatePlan(p))return false;Bytes b;Word(b,0x314a5043u);Word(b,p.version);Word(b,p.account_id);Word(b,p.job);Word(b,p.slot_limit);Word(b,p.created_at);Word(b,kTableCount);for(unsigned t=0;t<kTableCount;++t){Word(b,static_cast<uint32_t>(p.values[t].size()));for(size_t i=0;i<p.values[t].size();++i)String(b,p.values[t][i]);}String(b,std::string(p.original_payload.begin(),p.original_payload.end()));if(b.size()>kMaximumPlanBytes)return false;out->swap(b);return true;}
bool DecodePlan(const Bytes& bytes,Plan* out){if(!out||bytes.size()>kMaximumPlanBytes)return false;Reader r(bytes);if(r.Word()!=0x314a5043u)return false;Plan p;p.version=r.Word();p.account_id=r.Word();p.job=r.Word();p.slot_limit=r.Word();p.created_at=r.Word();if(r.Word()!=kTableCount)return false;for(unsigned t=0;t<kTableCount;++t){if(r.Word()!=shapes[t].count)return false;for(size_t c=0;c<shapes[t].count;++c)p.values[t].push_back(r.String());}std::string raw=r.String();p.original_payload.assign(raw.begin(),raw.end());if(!r.good||r.at!=bytes.size()||!ValidatePlan(p))return false;*out=p;return true;}
Routes::Routes(const std::string& g,const std::string& i,const std::string& q):game_schema(g),inventory_schema(i),quota_schema(q){}
bool Routes::Valid()const{return Identifier(game_schema)&&Identifier(inventory_schema)&&Identifier(quota_schema);}
IntegrationGate::IntegrationGate():schema_verified(false),ready_filters_installed(false),ordinary_create_uses_same_account_lock(false),pending_delete_and_save_guards_installed(false),versioned_view_publication_and_recovery_installed(false){}
bool IntegrationGate::Ready()const{return schema_verified&&ready_filters_installed&&ordinary_create_uses_same_account_lock&&pending_delete_and_save_guards_installed&&versioned_view_publication_and_recovery_installed;}
AccountCreationLease::AccountCreationLease(Database& d,const Routes& r,uint32_t account):db_(d),lock_name_(r.Valid()&&account?"cn12:create:"+r.quota_schema+":"+N(account):""),connection_id_(0),attempted_(false),held_(false){}
bool AccountCreationLease::Acquire(){if(lock_name_.empty()||lock_name_.size()>64||attempted_)return false;Rows rows;uint64_t n=0;if(!db_.Query("SELECT CONNECTION_ID(),@@autocommit",2,&rows)||rows.size()!=1||rows[0].size()!=2||!Unsigned(rows[0][0],&n)||!n||n>UINT32_MAX||rows[0][1]!="1")return false;connection_id_=static_cast<uint32_t>(n);attempted_=true;if(!db_.Query("SELECT GET_LOCK('"+lock_name_+"',0),CONNECTION_ID()",2,&rows)||rows.size()!=1||rows[0].size()!=2||rows[0][0]!="1"||rows[0][1]!=N(connection_id_))return false;held_=true;return StillOwned();}
std::string AccountCreationLease::GuardPredicate()const{return "CONNECTION_ID()="+N(connection_id_)+" AND IS_USED_LOCK('"+lock_name_+"')="+N(connection_id_);}
bool AccountCreationLease::StillOwned(){Rows r;return held_&&db_.Query("SELECT CONNECTION_ID(),IS_USED_LOCK('"+lock_name_+"')",2,&r)&&r.size()==1&&r[0].size()==2&&r[0][0]==N(connection_id_)&&r[0][1]==N(connection_id_);}
AccountCreationLease::~AccountCreationLease(){if(attempted_){Rows r;if(!db_.Query("SELECT RELEASE_LOCK('"+lock_name_+"'),CONNECTION_ID()",2,&r)||r.size()!=1||r[0].size()!=2||r[0][1]!=N(connection_id_)||(held_&&r[0][0]!="1"))db_.ResetUncertainSession();}}
Store::Store(Database& d,const Routes& r,const IntegrationGate& g,Publisher* p):db_(d),routes_(r),gate_(g),publisher_(p){}
Result Store::CreateOrResume(const Plan& requested){if(!ValidatePlan(requested))return Result(kInvalidPlan);return Run(requested.account_id,&requested);}
Result Store::Recover(uint32_t account){if(!account)return Result(kInvalidPlan);return Run(account,0);}
Result Store::Run(uint32_t account,const Plan* requested){
    if(!gate_.Ready()||!routes_.Valid()||!publisher_)return Result(kNotReady);
    AccountCreationLease lock(db_,routes_,account);if(!lock.Acquire())return Result(kBusy);
    Stored s;const int loaded=Load(db_,routes_,lock,account,&s);if(loaded==-2)return Result(kQuotaUsed);if(loaded<0)return Result(kDatabaseFailure);
    const bool already_ready=loaded==1&&s.state!=0;
    bool fresh=false;if(!loaded){if(!requested)return Result(kInvalidPlan);if(!Reserve(db_,routes_,lock,*requested,&s))return Result(kDatabaseFailure);fresh=true;}
    else if(requested&&(requested->job!=s.plan.job||requested->values[kInfo][0]!=s.plan.values[kInfo][0]))return Result(s.state?kQuotaUsed:kPendingOtherRequest,s.charac);
    if(s.state==0){if(!InfoMatches(db_,routes_,lock,s,0))return Result(kConflict,s.charac);if(!Materialize(db_,routes_,lock,s))return Result(kConflict,s.charac);if(!MarkReady(db_,routes_,lock,s))return Result(kDatabaseFailure,s.charac);s.state=1;}
    if(!ReadyIdentity(db_,routes_,lock,s))return Result(kQuotaUsed,s.charac); // Deleted ready character never refunds quota.
    if(!publisher_->PublishReady(s.plan,s.charac,lock)||!lock.StillOwned())return Result(kPublicationPending,s.charac);
    if(s.state==1){uint64_t n=0;if(!Execute(db_,lock,"UPDATE "+Journal(routes_)+" SET state=2 WHERE "+Key(account)+" AND state=1 AND charac_no="+N(s.charac)+" AND plan_sha256="+Binary(s.digest)+" AND "+lock.GuardPredicate(),&n)||n!=1)return Result(kPublicationPending,s.charac);}
    Result result(kSuccess,s.charac);result.newly_reserved=fresh;result.already_ready=already_ready;result.frozen_payload=s.plan.original_payload;return result;
}
bool Store::ReadEligibility(uint32_t account,bool* remaining,bool* pending,uint32_t* charac){
    if(!remaining||!pending||!charac||!account||!routes_.Valid()||!gate_.Ready())return false;
    Rows rows;if(!db_.Query("SELECT charac_no,state FROM "+Journal(routes_)+" WHERE "+Key(account)+" LIMIT 2",2,&rows)||rows.size()>1)return false;
    if(rows.empty()){*remaining=true;*pending=false;*charac=0;return true;}
    uint64_t c=0,s=0;if(rows[0].size()!=2||!Unsigned(rows[0][0],&c)||!c||c>UINT32_MAX||!Unsigned(rows[0][1],&s)||s>2)return false;
    *remaining=false;*pending=s<2;*charac=static_cast<uint32_t>(c);return true;
}
} // namespace cn12_jumping_creation_store
