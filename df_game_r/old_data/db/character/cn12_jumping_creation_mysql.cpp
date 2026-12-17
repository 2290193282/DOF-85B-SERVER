#include "old_data/db/character/cn12_jumping_creation_mysql.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/character/create_charac_payload.h"
#include "common/config.h"
#include "common/manager/reliable_person.h"
#include "infra/security/policy/checksum.h"
#include <cstring>
#include <climits>
#include <locale>
#include <sstream>
#include <zlib.h>
#include <cctype>

namespace cn12_jumping_creation_store {
namespace {
template<class T> std::string N(T n){std::ostringstream s;s.imbue(std::locale::classic());s<<n;return s.str();}
std::string B(const void* bytes,size_t size){return std::string(static_cast<const char*>(bytes),size);}
bool Compress(const void* raw,size_t size,std::string* output){
    if(!raw||!output||size>UINT32_MAX)return false;
    uLongf length=compressBound(static_cast<uLong>(size));Bytes bytes(length+4u,0);
    const uint32_t raw_size=static_cast<uint32_t>(size);
    for(unsigned i=0;i<4;++i)bytes[i]=static_cast<uint8_t>(raw_size>>(8*i));
    if(compress2(&bytes[4],&length,static_cast<const Bytef*>(raw),static_cast<uLong>(size),Z_DEFAULT_COMPRESSION)!=Z_OK)return false;
    output->assign(reinterpret_cast<const char*>(&bytes[0]),length+4u);return true;
}
bool Literal(MySQL* d,const std::string& q){return d&&q.size()<24000u&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
bool One(Database& db,const std::string& q,const std::string& expected){Rows rows;return db.Query(q,1,&rows)&&rows.size()==1&&rows[0].size()==1&&rows[0][0]==expected;}
std::string Compact(const std::string&in){std::string out;for(size_t i=0;i<in.size();++i){unsigned char c=static_cast<unsigned char>(in[i]);if(!std::isspace(c))out+=static_cast<char>(std::tolower(c));}return out;}
bool KnownTriggers(Database&db,const std::string&schema,const std::string&table,int*tutorial){
    Rows rows;if(!db.Query("SELECT ACTION_TIMING,EVENT_MANIPULATION,ACTION_STATEMENT FROM information_schema.triggers WHERE event_object_schema='"+schema+"' AND event_object_table='"+table+"'",3,&rows))return false;
    if(tutorial)*tutorial=0;if(rows.empty())return true;if(rows.size()!=1||rows[0].size()!=3)return false;
    const std::string body=Compact(rows[0][2]);
    if(table=="charac_stat"&&rows[0][0]=="BEFORE"&&rows[0][1]=="INSERT"&&body=="beginsetnew.tutorial_flag=-1;end"){if(tutorial)*tutorial=-1;return true;}
    return table=="pvp_result"&&rows[0][0]=="BEFORE"&&rows[0][1]=="UPDATE"&&body=="beginifnew.play_count<old.play_countthensignalsqlstate'45000'setmessage_text='cannotdecreaseplay_countvalue.';endif;end";
}
}
NativeDatabase::NativeDatabase(MySQL* d):db_(d){}
bool NativeDatabase::Execute(const std::string& sql,uint64_t* affected){if(!affected||!Literal(db_,sql))return false;const unsigned long long n=db_->getAffectedRowCount();if(n==~0ULL)return false;*affected=n;return true;}
bool NativeDatabase::Query(const std::string& sql,size_t columns,Rows* output){
    if(!output||!columns||columns>64||!Literal(db_,sql)||
       !db_->is_valid_col(static_cast<int>(columns-1))||db_->is_valid_col(static_cast<int>(columns)))return false;
    const int count=db_->get_n_rows();if(count<0||count>1024)return false;Rows rows;
    for(int i=0;i<count;++i){if(!db_->fetch())return false;Row row;for(size_t c=0;c<columns;++c){if(!db_->is_valid_data(static_cast<int>(c)))return false;const int n=db_->get_binary_length(static_cast<int>(c));if(n<0||n>kMaximumPlanBytes)return false;std::string value(static_cast<size_t>(n),'\0');if(n&&!db_->get_binary(static_cast<int>(c),&value[0],n))return false;row.push_back(value);}rows.push_back(row);}output->swap(rows);return true;
}
bool NativeDatabase::Sha256(const Bytes& bytes,std::string* output){if(!output||bytes.empty()||bytes.size()>INT_MAX)return false;unsigned char hash[32]={};CNChecksumSha256 checksum;if(checksum.MakeChecksumFromMemory(&bytes[0],static_cast<int>(bytes.size()),hash,32)!=CHECKSUM_RESULT_OK)return false;output->assign(reinterpret_cast<const char*>(hash),32);return true;}
void NativeDatabase::ResetUncertainSession(){if(db_)(void)db_->reset_connection_redacted();}
bool NormalizeCreationPlan(Database&db,const Routes&r,Plan*plan){
    if(!plan||!r.Valid()||!ValidatePlan(*plan))return false;int tutorial=0;
    if(!KnownTriggers(db,r.game_schema,"charac_stat",&tutorial))return false;
    plan->values[kStat][5]=tutorial==-1?"-1":"0";return ValidatePlan(*plan);
}

bool BuildNativePlan(const SIG_CREATE_CHARAC& p,const cn12_jumping_creation::CreationExtension& e,uint32_t slots,uint32_t now,uint32_t coin,Plan* output){
    static_assert(sizeof(SIG_CREATE_CHARAC)==kLegacyPayloadBytes,"legacy create ABI remains fixed");
    if(!output||!cn12_jumping_creation::ValidateExtension(e,p.account_id,p.job)||p.character_no||p.result||p.event_character_grow_type||p.remain_sp!=e.sp_first||p.has_inventory>1||p.has_equipment>1||p.sex>1||!std::memchr(p.character_name,0,sizeof(p.character_name)))return false;
    Plan plan;plan.account_id=p.account_id;plan.job=static_cast<uint32_t>(p.job);plan.slot_limit=slots;plan.created_at=now;
    const CREATE_CHARACTER_INITIAL_STATS& s=p.initial_stats;
    Row& info=plan.values[kInfo];info.push_back(p.character_name);info.push_back(N(static_cast<int>(p.job)));info.push_back(N(static_cast<unsigned>(p.sex)));
    info.push_back(N(s.max_hp));info.push_back(N(s.max_mp));info.push_back(N(s.physical_attack));info.push_back(N(s.physical_defense));info.push_back(N(s.magical_attack));info.push_back(N(s.magical_defense));
    info.push_back(B(s.element_resist,sizeof(s.element_resist)));info.push_back(B(s.spec_property,sizeof(s.spec_property)));info.push_back(N(s.inventory_weight));info.push_back(N(s.hp_regeneration));info.push_back(N(s.mp_regeneration));info.push_back(N(s.move_speed));info.push_back(N(s.attack_speed));info.push_back(N(s.cast_speed));info.push_back(N(s.hit_recovery));info.push_back(N(s.jump));info.push_back(N(s.character_weight));info.push_back(N(DEFAULT_MAX_FATIGUE));info.push_back(N(now));info.push_back(N(static_cast<int>(p.expert_job)));info.push_back("20");info.push_back("0");info.push_back("0");
    Row& stat=plan.values[kStat];stat.push_back(N(static_cast<unsigned>(p.initial_village?p.initial_village:1)));stat.push_back(N(e.experience));stat.push_back("100");stat.push_back("0");stat.push_back("0");stat.push_back("0");stat.push_back(std::string(16,'\0'));
    std::string inventory,equipment,first,second;
    if((p.has_inventory&&!Compress(p.inventory,sizeof(p.inventory),&inventory))||(p.has_equipment&&!Compress(p.equipment,sizeof(p.equipment),&equipment))||!Compress(p.skill_slot,sizeof(p.skill_slot),&first)||!Compress(p.skill_slot_second,sizeof(p.skill_slot_second),&second))return false;
    plan.values[kInventory].push_back(inventory);plan.values[kInventory].push_back(N(coin));plan.values[kInventory].push_back(equipment);
    plan.values[kExpand].push_back("");plan.values[kExpand].push_back("0");plan.values[kExpand].push_back("");
    Row& skill=plan.values[kSkill];skill.push_back(N(e.sp_first));skill.push_back(first);skill.push_back(N(e.sp_second));skill.push_back(second);skill.push_back("0");skill.push_back("0");
    plan.values[kQuest].push_back("");plan.values[kNpc].push_back("0");plan.values[kNpc].push_back("");plan.values[kMemberDungeon].push_back("");
    plan.original_payload.resize(sizeof(p)+cn12_jumping_creation::kExtensionBytes);
    std::memcpy(&plan.original_payload[0],&p,sizeof(p));
    if(!cn12_jumping_creation::EncodeExtension(e,&plan.original_payload[sizeof(p)],cn12_jumping_creation::kExtensionBytes)||!ValidatePlan(plan))return false;*output=plan;return true;
}

bool CheckNativeSchema(Database& db,const Routes& r){
    if(!r.Valid())return false;
    const std::string base=" FROM information_schema.tables WHERE table_schema='"+r.game_schema+"' AND ";
    if(!One(db,"SELECT COUNT(*)"+base+"table_name='charac_info' AND engine='InnoDB'","1")||
       !One(db,"SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='"+r.quota_schema+"' AND table_name IN('cn12_jumping_creation_journal','cn12_jumping_creation_parts') AND engine='InnoDB'","2"))return false;
    if(!One(db,"SELECT COUNT(*) FROM information_schema.columns WHERE table_schema='"+r.game_schema+"' AND table_name='charac_info' AND column_name='cn12_creation_ready' AND data_type='tinyint' AND is_nullable='NO' AND column_default='1'","1"))return false;
    if(!One(db,"SELECT COUNT(*) FROM (SELECT index_name FROM information_schema.statistics WHERE table_schema='"+r.game_schema+"' AND table_name='charac_info' AND non_unique=0 GROUP BY index_name HAVING COUNT(*)=1 AND MAX(column_name)='charac_name' AND MAX(sub_part) IS NULL) cn12_unique_name","1"))return false;
    if(!One(db,"SELECT COUNT(*) FROM information_schema.columns WHERE table_schema='"+r.quota_schema+"' AND table_name='cn12_jumping_creation_journal' AND ((column_name='campaign_id' AND data_type='bigint') OR (column_name='account_id' AND data_type='int') OR (column_name='charac_no' AND data_type='int' AND is_nullable='YES') OR (column_name='state' AND data_type='tinyint') OR (column_name='plan_size' AND data_type='int') OR (column_name='plan_sha256' AND data_type='binary' AND character_maximum_length=32) OR (column_name IN('game_schema','inventory_schema') AND data_type='varchar' AND character_maximum_length=40))","8")||!One(db,"SELECT COUNT(*) FROM information_schema.columns WHERE table_schema='"+r.quota_schema+"' AND table_name='cn12_jumping_creation_parts' AND ((column_name='campaign_id' AND data_type='bigint') OR (column_name='account_id' AND data_type='int') OR (column_name='part_no' AND data_type='int') OR (column_name='payload' AND data_type='varbinary' AND character_maximum_length=4096))","4"))return false;
    const char* durable[]={"cn12_jumping_creation_journal","cn12_jumping_creation_parts"};
    for(unsigned t=0;t<2;++t){const std::string table=durable[t];
        if(!One(db,"SELECT COUNT(*) FROM information_schema.statistics WHERE table_schema='"+r.quota_schema+"' AND table_name='"+table+"' AND index_name='PRIMARY'",t?"3":"2")||!One(db,"SELECT COUNT(*) FROM information_schema.statistics WHERE table_schema='"+r.quota_schema+"' AND table_name='"+table+"' AND index_name='PRIMARY' AND ((seq_in_index=1 AND column_name='campaign_id') OR (seq_in_index=2 AND column_name='account_id')"+(t?" OR (seq_in_index=3 AND column_name='part_no')":"")+")",t?"3":"2")||!One(db,"SELECT COUNT(*) FROM information_schema.triggers WHERE event_object_schema='"+r.quota_schema+"' AND event_object_table='"+table+"'","0"))return false;
    }
    // Child tables are intentionally not claimed transactional. Require all
    // active names, exact unique primary identity and no triggers that could
    // mutate a postimage between materialization and verification.
    const char* game[]={"charac_info","charac_stat","pvp_result","new_charac_quest","charac_npc","member_dungeon"};
    const char* inv[]={"inventory","charac_inven_expand","skill"};
    for(unsigned group=0;group<2;++group){const unsigned count=group?3u:6u;for(unsigned i=0;i<count;++i){const std::string schema=group?r.inventory_schema:r.game_schema;const std::string table=group?inv[i]:game[i];const std::string key=table=="member_dungeon"?"m_id":"charac_no";
        if(!One(db,"SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='"+schema+"' AND table_name='"+table+"' AND engine IN('InnoDB','MyISAM')","1")||!One(db,"SELECT COUNT(*) FROM information_schema.statistics WHERE table_schema='"+schema+"' AND table_name='"+table+"' AND index_name='PRIMARY'","1")||!One(db,"SELECT COUNT(*) FROM information_schema.statistics WHERE table_schema='"+schema+"' AND table_name='"+table+"' AND index_name='PRIMARY' AND column_name='"+key+"' AND non_unique=0","1")||!KnownTriggers(db,schema,table,0))return false;
    }}
    return true;
}
} // namespace cn12_jumping_creation_store
