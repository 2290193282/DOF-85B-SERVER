#include "old_data/db/event/db_raid_phase_reward.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"

#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_game/player/core/cuser.h"

namespace raid {
namespace {
using namespace raid_phase_reward_delivery;
const char kTable[] = "raid_phase_reward_delivery";
const unsigned long long kMailNamespace = 0xD380000000000000ULL;
const unsigned long long kMaximumGrantId = 0x0003FFFFFFFFFFFFULL;
const unsigned int kRecoveryBatch = 64u;

bool Zero(const void* data, size_t size) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) if (bytes[i] != 0u) return false;
    return true;
}

bool ValidIdentity(const Message& m, int user_idx) {
    return user_idx >= 0 && m.reply_user_idx == user_idx &&
           m.account_id > 0u && m.charac_no > 0u &&
           m.server_group >= 0 && m.server_group < kMaximumServerGroups &&
           Zero(m.reserved, sizeof(m.reserved));
}

bool ValidEntry(const Entry& entry) {
    if (entry.reserved != 0u || entry.card_index >= kMaximumEntries ||
        entry.item.item_id_ < 0) return false;
    if (entry.item.item_id_ == 0)
        return entry.gold > 0u && Zero(&entry.item, sizeof(entry.item));
    // These fields have no column in the canonical postal projection. Do
    // not silently strip equipment effects/emblems or item lock metadata.
    if (!Zero(&entry.item.reserved_capacity_, sizeof(entry.item.reserved_capacity_)) ||
        entry.item.amplify_option_.lock_ != 0u ||
        !Zero(entry.item.chronicle_random_option_.enchanted_skill_options_,
              sizeof(entry.item.chronicle_random_option_.enchanted_skill_options_)) ||
        (entry.item.upgrade_separate_.bits_ & 0xe0u) != 0u) return false;
    return true;
}

bool ValidPlan(const Message& m) {
    if (m.operation != kOperationDeliver || m.phase > 1u ||
        m.entry_count > kMaximumEntries ||
        Zero(m.grant_token, sizeof(m.grant_token))) return false;
    for (size_t i = 0; i < kMaximumEntries; ++i) {
        if (i < m.entry_count) {
            if (!ValidEntry(m.entries[i])) return false;
        } else if (!Zero(&m.entries[i], sizeof(Entry))) return false;
    }
    return true;
}

bool ValidRequest(const Message& m, int user_idx) {
    if (!ValidIdentity(m, user_idx) || m.result != 0u || m.delivered_mask != 0u)
        return false;
    if (m.operation == kOperationRecover)
        return m.phase == 0u && m.entry_count == 0u &&
               Zero(m.grant_token, sizeof(m.grant_token)) &&
               Zero(m.entries, sizeof(m.entries));
    return ValidPlan(m);
}

Message CanonicalPlan(const Message& source) {
    Message plan = source;
    plan.reply_user_idx = 0;
    plan.result = 0u;
    plan.delivered_mask = 0u;
    return plan;
}

std::string Hex(const void* data, size_t size) {
    static const char digits[] = "0123456789abcdef";
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    std::string result(size * 2u, '0');
    for (size_t i = 0; i < size; ++i) {
        result[2u*i] = digits[bytes[i] >> 4u];
        result[2u*i+1u] = digits[bytes[i] & 15u];
    }
    return result;
}

MySQL* Database(ENUM_DB_HANDLE_IDX handle, int group) {
    return GlobalData::s_db_mgr && group >= 0 && group < kMaximumServerGroups
        ? GlobalData::s_db_mgr->GetDBHandleExact(handle, static_cast<ENUM_SERVER_GROUP>(group)) : 0;
}
bool Begin(MySQL* db) { return db && db->set_query("start transaction") && db->exec_redacted(); }
bool Commit(MySQL* db) { return db && db->set_query("commit") && db->exec_redacted(); }
void Rollback(MySQL* db) {
    if (db && (!db->set_query("rollback") || !db->exec_redacted()))
        (void)db->reset_connection_redacted();
}

bool CharacterMatches(MySQL* db, const Message& m) {
    unsigned int character = 0;
    return db && db->set_query(
        "seLect charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2",
        m.charac_no, m.account_id) && db->exec_redacted() &&
        db->get_n_rows() == 1 && db->fetch() && db->get_uint(0, character) && character == m.charac_no;
}

struct Stored {
    unsigned long long id;
    unsigned int mask, state;
    Message plan;
    Stored():id(0),mask(0),state(0),plan(){}
};

bool ReadStored(MySQL* db, Stored* out) {
    if (!db || !out || !db->fetch() || !db->get_ulonglong(0, out->id) ||
        !db->get_uint(1, out->mask) || !db->get_uint(2, out->state) ||
        db->get_binary_length(3) != static_cast<int>(sizeof(Message)) ||
        !db->get_binary(3, &out->plan, static_cast<int>(sizeof(Message))) ||
        out->id == 0ULL || out->id > kMaximumGrantId || out->state > 1u ||
        !ValidRequest(out->plan, 0)) return false;
    const unsigned int full = (1u << out->plan.entry_count) - 1u;
    return (out->mask & ~full) == 0u && (out->state == 0u || out->mask == full);
}

bool SelectLocked(MySQL* db, const Message& request, Stored* out) {
    return db->set_query(
        "seLect grant_id,delivered_mask,delivery_state,plan_blob from %s where server_group=%d and "
        "grant_token0=%u and grant_token1=%u and grant_token2=%u and grant_token3=%u and charac_no=%u and phase=%u for update",
        kTable, request.server_group, request.grant_token[0], request.grant_token[1],
        request.grant_token[2], request.grant_token[3], request.charac_no,
        static_cast<unsigned int>(request.phase)) && db->exec_redacted() &&
        db->get_n_rows() == 1 && ReadStored(db, out);
}

bool Matches(const Stored& stored, const Message& request) {
    const Message canonical = CanonicalPlan(request);
    return std::memcmp(&stored.plan, &canonical, sizeof(Message)) == 0;
}

bool Reserve(MySQL* db, const Message& request, Stored* out, bool* conflict) {
    *conflict = false;
    const Message plan = CanonicalPlan(request);
    const std::string blob = Hex(&plan, sizeof(plan));
    if (!Begin(db)) return false;
    if (!db->set_query(
            "inSert into %s(server_group,m_id,charac_no,grant_token0,grant_token1,grant_token2,grant_token3,"
            "phase,entry_count,plan_blob,delivered_mask,delivery_state,created_at,updated_at) "
            "values(%d,%u,%u,%u,%u,%u,%u,%u,%u,UNHEX('%s'),0,0,now(),now()) "
            "on duplicate key update grant_id=last_insert_id(grant_id)",
            kTable, plan.server_group, plan.account_id, plan.charac_no,
            plan.grant_token[0],plan.grant_token[1],plan.grant_token[2],plan.grant_token[3],
            static_cast<unsigned int>(plan.phase),static_cast<unsigned int>(plan.entry_count),blob.c_str()) ||
        !db->exec_redacted() || !SelectLocked(db,request,out)) {
        Rollback(db); return false;
    }
    if (!Matches(*out,request)) { *conflict=true; Rollback(db); return false; }
    if (!Commit(db)) { Rollback(db); return false; }
    return true;
}

bool MailMatches(MySQL* db, const Message& plan, const Entry& entry) {
    InvenItemMailRecord record = {};
    entry.item.ExportMailRecord(record);
    unsigned int value=0; int signed_value=0;
    const unsigned int expected[] = {
        plan.charac_no, record.seal_flag, record.item_id, record.endurance,
        record.item_attr, record.amplify_option, record.amplify_value, entry.gold,
        record.creature_flag?1u:0u, record.avatar_flag?1u:0u,
        record.chronicle_value, record.separate_upgrade, 0u, 0u, 0u
    };
    const int columns[] = {0,1,2,4,5,6,7,8,9,10,14,15,16,17,18};
    for (size_t i=0;i<sizeof(columns)/sizeof(columns[0]);++i)
        if (!db->get_uint(columns[i],value) || value!=expected[i]) return false;
    if (!db->get_int(3,signed_value) || static_cast<uint32_t>(signed_value)!=record.add_info ||
        !db->get_int(11,signed_value) || static_cast<uint32_t>(signed_value)!=record.extend_info) return false;
    uint8_t guid[10]={},random[14]={};
    return db->get_binary_length(12)==10 && db->get_binary_length(13)==14 &&
           db->get_binary(12,guid,10) && db->get_binary(13,random,14) &&
           std::memcmp(guid,record.item_guid,10)==0 && std::memcmp(random,record.random_option,14)==0;
}

bool FindMail(MySQL* db,unsigned long long key,const Message& plan,const Entry& entry,bool* found) {
    *found=false;
    if (!db->set_query(
        "seLect receive_charac_no,seal_flag,item_id,add_info,endurance,upgrade,amplify_option,amplify_value,"
        "gold,creature_flag,avata_flag,extend_info,item_guid,random_option,chronicle_value,seperate_upgrade,"
        "unlimit_flag,send_charac_no,type from postal where auction_id=%llu limit 2",key) ||
        !db->exec_redacted()) return false;
    if (db->get_n_rows()==0) return true;
    if (db->get_n_rows()!=1 || !db->fetch() || !MailMatches(db,plan,entry)) return false;
    *found=true; return true;
}

class PostalLock {
public:
    PostalLock(MySQL* database, int group, unsigned long long key)
        : database_(database), held_(false) {
        std::snprintf(name_,sizeof(name_),"raid-phase:%d:%llu",group,key);
    }
    ~PostalLock() { if (held_) (void)Release(); }
    const char* name() const { return name_; }
    bool Acquire() {
        unsigned int acquired=0;
        if (!database_->set_query("seLect GET_LOCK('%s',5)",name_) ||
            !database_->exec_redacted() || database_->get_n_rows()!=1 ||
            !database_->fetch() || !database_->get_uint(0,acquired)) {
            // A failed response may still have acquired the server lock.
            (void)database_->reset_connection_redacted();
            return false;
        }
        held_=acquired==1u;
        return held_;
    }
    bool Release() {
        unsigned int released=0;
        const bool ok=database_->set_query("seLect RELEASE_LOCK('%s')",name_) &&
            database_->exec_redacted() && database_->get_n_rows()==1 &&
            database_->fetch() && database_->get_uint(0,released) && released==1u;
        held_=false;
        if (!ok) (void)database_->reset_connection_redacted();
        return ok;
    }
private:
    MySQL* database_;
    bool held_;
    char name_[64];
    PostalLock(const PostalLock&);
    PostalLock& operator=(const PostalLock&);
};

bool EnsureMailUnderLock(MySQL* db,unsigned long long key,const Message& plan,const Entry& entry,const char* lock_name) {
    bool found=false;
    if (!FindMail(db,key,plan,entry,&found)) return false;
    if (found) return true;
    InvenItemMailRecord r={};entry.item.ExportMailRecord(r);
    const std::string guid=Hex(r.item_guid,sizeof(r.item_guid));
    const std::string random=Hex(r.random_option,sizeof(r.random_option));
    const bool inserted = db->set_query(
        "inSert into postal(occ_time,send_charac_no,receive_charac_no,seal_flag,item_id,add_info,endurance,"
        "upgrade,amplify_option,amplify_value,gold,send_charac_name,creature_flag,avata_flag,letter_id,"
        "extend_info,item_guid,auction_id,random_option,chronicle_value,seperate_upgrade,unlimit_flag,type) "
        "select now(),0,%u,%u,%u,%d,%u,%u,%u,%u,%u,'Raid Phase Reward',%u,%u,0,%d,UNHEX('%s'),%llu,UNHEX('%s'),%u,%u,0,0 "
        "from dual where IS_USED_LOCK('%s')=CONNECTION_ID() "
        "and not exists (select 1 from postal where auction_id=%llu)",
        plan.charac_no,static_cast<unsigned int>(r.seal_flag),r.item_id,static_cast<int32_t>(r.add_info),
        static_cast<unsigned int>(r.endurance),static_cast<unsigned int>(r.item_attr),
        static_cast<unsigned int>(r.amplify_option),static_cast<unsigned int>(r.amplify_value),entry.gold,
        r.creature_flag?1u:0u,r.avatar_flag?1u:0u,static_cast<int32_t>(r.extend_info),guid.c_str(),key,
        random.c_str(),r.chronicle_value,static_cast<unsigned int>(r.separate_upgrade),lock_name,key) && db->exec_redacted();
    // Also reconcile an ambiguous INSERT result; never blindly issue it twice.
    // The INSERT checks session lock ownership itself: an automatic reconnect
    // cannot resume a stale SELECT/INSERT decision on a newly unlocked socket.
    // NOT EXISTS also makes same-session low-level statement retries harmless.
    (void)inserted;
    return FindMail(db,key,plan,entry,&found) && found;
}
bool EnsureMail(MySQL* db,unsigned long long key,const Message& plan,const Entry& entry) {
    PostalLock lock(db,plan.server_group,key);
    return lock.Acquire() && EnsureMailUnderLock(db,key,plan,entry,lock.name()) && lock.Release();
}

bool Deliver(MySQL* journal,MySQL* postal,const Message& request,Stored* state,bool* already) {
    *already=state->state==1u;
    if (*already) return true;
    const unsigned int full=(1u<<request.entry_count)-1u;
    for (unsigned int index=0;index<=request.entry_count;++index) {
        if (!Begin(journal)) return false;
        Stored locked;
        if (!SelectLocked(journal,request,&locked) || !Matches(locked,request)) {Rollback(journal);return false;}
        if (locked.state==1u) {
            *state=locked;
            if (!Commit(journal)) {Rollback(journal);return false;}
            return true;
        }
        unsigned int mask=locked.mask;
        if (index<request.entry_count && (mask&(1u<<index))==0u) {
            const unsigned long long key=kMailNamespace|(locked.id<<2u)|index;
            if (!EnsureMail(postal,key,locked.plan,locked.plan.entries[index])) {Rollback(journal);return false;}
            mask|=1u<<index;
        }
        const unsigned int done=mask==full?1u:0u;
        if ((mask!=locked.mask || done!=locked.state) &&
            (!journal->set_query(
                "upDate %s set delivered_mask=%u,delivery_state=%u,updated_at=now(),"
                "delivered_at=if(%u=1,now(),delivered_at) where grant_id=%llu and delivered_mask=%u and delivery_state=0",
                kTable,mask,done,done,locked.id,locked.mask) || !journal->exec_redacted() || journal->getAffectedRowCount()!=1u)) {
            Rollback(journal);return false;
        }
        if (!Commit(journal)) {Rollback(journal);return false;}
        locked.mask=mask;locked.state=done;*state=locked;
        if (done) return true;
    }
    return false;
}

bool QueueResponse(int user_idx,const Message& message) {
    StreamPool* pool=GlobalData::stream_pool();MsgQueueMgr* queues=GlobalData::msgq_mgr();
    if (!pool||!queues) return false;
    Stream* stream=pool->Acquire(__FILE__,__LINE__);if(!stream)return false;
    // DB acknowledgements are detached from the original socket. The outer
    // dispatcher must not discard a durable grant merely because it logged
    // out or its UID has since been reused. Keep the original UID in Message
    // only for diagnostics; the gameplay owner resolves stable identity.
    (void)user_idx;
    CStreamGuard guard(stream,true);Taiwan::internal_stream(guard,kTaiwanInnerCode,-1);
    Message* out=reinterpret_cast<Message*>(guard.GetInBufferUntyped(static_cast<int>(sizeof(Message))));
    if(!out)return false;*out=message;return queues->put(MsgQueueMgr::DISPATCH_Q,guard)==1;
}

void Process(MySQL* journal,MySQL* postal,int user_idx,const Message& request) {
    Message response=request;response.result=kResultDatabase;
    bool conflict=false,already=false;Stored stored;
    if (!CharacterMatches(journal,request)) response.result=kResultInvalidIdentity;
    else if (journal&&postal&&Reserve(journal,request,&stored,&conflict)&&
             Deliver(journal,postal,request,&stored,&already)) {
        response.result=already?kResultAlreadyDelivered:kResultSuccess;
        response.delivered_mask=static_cast<uint8_t>(stored.mask);
    } else if (conflict) response.result=kResultPlanConflict;
    (void)QueueResponse(user_idx,response);
}

void Recover(MySQL* journal,MySQL* postal,int user_idx,const Message& request) {
    if (!journal||!postal||!CharacterMatches(journal,request)) return;
    // A bounded read avoids monopolizing the feature worker. Pending entries
    // retain their rows after any failure and the next login retries them.
    if (!journal->set_query(
        "seLect grant_id,delivered_mask,delivery_state,plan_blob from %s where server_group=%d "
        "and m_id=%u and charac_no=%u and delivery_state=0 order by grant_id limit %u",
        kTable,request.server_group,request.account_id,request.charac_no,kRecoveryBatch) ||
        !journal->exec_redacted()) return;
    const int count=journal->get_n_rows();
    if(count<0||count>static_cast<int>(kRecoveryBatch))return;
    std::vector<Message> plans;
    for(int i=0;i<count;++i) {
        Stored row;if(!ReadStored(journal,&row))return;
        if(row.plan.account_id!=request.account_id||row.plan.charac_no!=request.charac_no||
           row.plan.server_group!=request.server_group)return;
        row.plan.reply_user_idx=user_idx;plans.push_back(row.plan);
    }
    for(size_t i=0;i<plans.size();++i)Process(journal,postal,user_idx,plans[i]);
}
}  // namespace

DBRaidPhaseReward::DBRaidPhaseReward():TaiwanInterfaceDBDispatcher(static_cast<TaiwanInternalPack::T>(raid_phase_reward_delivery::kTaiwanInnerCode)){}
bool EnsureInventoryRewardOverflowMail(MySQL* db,unsigned long long key,
    const raid_phase_reward_delivery::Message& plan,const raid_phase_reward_delivery::Entry& entry,
    const char* lock_name) {
    // MySQL5.5 permits only one named lock per session: reuse the direct
    // inventory owner's character lock rather than silently releasing it.
    return lock_name && ValidEntry(entry) && EnsureMailUnderLock(db,key,plan,entry,lock_name);
}
DBRaidPhaseReward::~DBRaidPhaseReward(){}

bool QueuePhaseRewardDelivery(int user_idx,const raid_phase_reward_delivery::Message& request) {
    if(!ValidRequest(request,user_idx))return false;
    StreamPool* pool=GlobalData::stream_pool();MsgQueueMgr* queues=GlobalData::msgq_mgr();
    if(!pool||!queues)return false;Stream* stream=pool->Acquire(__FILE__,__LINE__);if(!stream)return false;
    CStreamGuard guard(stream,true);Taiwan::internal_stream(guard,raid_phase_reward_delivery::kTaiwanInnerCode,user_idx);
    raid_phase_reward_delivery::Message* out=reinterpret_cast<raid_phase_reward_delivery::Message*>(guard.GetInBufferUntyped(static_cast<int>(sizeof(request))));
    if(!out)return false;*out=request;return queues->put(MsgQueueMgr::FEATURE_DB_Q,guard)==1;
}

bool RecoverPhaseRewardsForCharacter(CUser* user) {
    if(!user||user->get_acc_id()<=0||user->get_charac_no(-1)<=0)return false;
    (void)raid_inventory_reward::RecoverForUser(user);
    raid_phase_reward_delivery::Message request;
    std::memset(&request,0,sizeof(request));request.account_id=user->get_acc_id();request.charac_no=user->get_charac_no(-1);
    request.server_group=user->GetServerGroup();request.reply_user_idx=user->GetUID();request.operation=raid_phase_reward_delivery::kOperationRecover;
    return QueuePhaseRewardDelivery(request.reply_user_idx,request);
}

int DBRaidPhaseReward::dispatch(int signal,int user_idx,Stream* stream) {
    (void)signal;
    if(!stream||stream->length()!=static_cast<int>(sizeof(raid_phase_reward_delivery::Message)))return 0;
    raid_phase_reward_delivery::Message request;
    if(stream->get_binary(&request,static_cast<int>(sizeof(request)))!=1||!ValidRequest(request,user_idx))return 0;
    MySQL* journal=Database(DB_HANDLE_FEATURE_DB2,request.server_group);
    MySQL* postal=Database(DB_HANDLE_FEATURE_DB3,request.server_group);
    try {
        if(request.operation==raid_phase_reward_delivery::kOperationRecover)Recover(journal,postal,user_idx,request);
        else Process(journal,postal,user_idx,request);
    } catch (...) {
        Rollback(journal);
        // No success callback after an interrupted persistence operation.
        request.result=raid_phase_reward_delivery::kResultDatabase;
        (void)QueueResponse(user_idx,request);
    }
    return 1;
}

InterRaidPhaseReward::InterRaidPhaseReward():TaiwanInterfaceInterDispatcher(static_cast<TaiwanInternalPack::T>(raid_phase_reward_delivery::kTaiwanInnerCode)){}
InterRaidPhaseReward::~InterRaidPhaseReward(){}
int InterRaidPhaseReward::dispatch_sig(CUser* user,char* payload,int payload_size) {
    using namespace raid_phase_reward_delivery;
    (void)user;
    if(!payload||payload_size!=static_cast<int>(sizeof(Message)))return 0;
    Message result;std::memcpy(&result,payload,sizeof(result));
    if(!ValidIdentity(result,result.reply_user_idx)||!ValidPlan(result)||
       (result.result!=kResultSuccess&&result.result!=kResultAlreadyDelivered&&
        result.result!=kResultInvalidIdentity&&result.result!=kResultPlanConflict&&result.result!=kResultDatabase))return 0;
    const unsigned int full=(1u<<result.entry_count)-1u;
    if((result.delivered_mask&~full)!=0u ||
       ((result.result==kResultSuccess||result.result==kResultAlreadyDelivered)&&result.delivered_mask!=full))return 0;
    OnPhaseRewardDelivery(0,result);return 0;
}
}  // namespace raid
