#ifdef EVENT11_MAHJONG_DB_CORE_TEST
#include "mahjong_db_test_env.h"
#else
#include "db_event11_mahjong.h"
#include "event11_special_mail.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#endif
#include <cstring>
#include <sstream>
#include <string>
#include <ctime>

namespace event11_mahjong_db {
namespace {
using namespace event11_special;
const char* kStateTable="cn12_mahjong_account_state";
struct Row {uint64_t revision,lease;SnapshotBytes bytes;MahjongSnapshot state;Row():revision(0),lease(0),bytes(),state(){}};
std::string N(uint64_t n){std::ostringstream s;s<<n;return s.str();}
std::string Hex(const void* data,size_t n){const uint8_t*p=static_cast<const uint8_t*>(data);const char h[]="0123456789abcdef";std::string s;s.reserve(n*2);for(size_t i=0;i<n;++i){s+=h[p[i]>>4];s+=h[p[i]&15];}return s;}
bool Sql(MySQL*d,const std::string&q){return d&&d->set_query("%s",q.c_str())&&d->exec_redacted();}
MySQL* Db2(int group){
#ifdef EVENT11_MAHJONG_DB_CORE_TEST
    return Event11TestDb(group);
#else
    return GlobalData::s_db_mgr&&group>=0&&group<18?
        GlobalData::s_db_mgr->GetDBHandleExact(DB_HANDLE_FEATURE_DB2,static_cast<ENUM_SERVER_GROUP>(group)):0;
#endif
}
bool U64(MySQL*d,int col,uint64_t&out){unsigned long long n=0;if(!d->get_ulonglong(col,n))return false;out=n;return true;}
bool Header(const Message&m){return m.magic==kMagic&&m.version==kVersion&&m.user_idx>=0&&m.unique_id&&
    m.account_id&&m.character_id&&m.session_token&&m.server_group>=0&&m.server_group<18&&
    m.operation>=kLoadAtLogin&&m.operation<=kRecordClearIntent;}
std::string Key(const Message&m){return "server_group="+N(m.server_group)+" AND account_id="+N(m.account_id);}
struct Transaction {
    MySQL*d;unsigned id;bool active;explicit Transaction(MySQL*p):d(p),id(0),active(false){}
    bool ReadId(unsigned&n){unsigned ac=0;return Sql(d,"SELECT CONNECTION_ID(),@@autocommit")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,n)&&n&&d->get_uint(1,ac)&&ac==1;}
    bool Same(){unsigned n=0;return ReadId(n)&&n==id;}
    bool Begin(){if(!ReadId(id))return false;active=true;return Sql(d,"START TRANSACTION")&&Same();}
    std::string Guard()const{return "CONNECTION_ID()="+N(id);}
    bool Commit(){if(!active||!Same()||!Sql(d,"COMMIT"))return false;active=false;return Same();}
    ~Transaction(){if(active&&!Sql(d,"ROLLBACK"))d->reset_connection_redacted();}
};
bool Schema(MySQL*d){unsigned count=0;return Sql(d,"SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA=DATABASE() AND ENGINE='InnoDB' "
    "AND TABLE_NAME IN ('cn12_mahjong_account_state','cn12_mahjong_round_outbox','cn12_mahjong_clear_run')")&&
    d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,count)&&count==3;}
bool Character(MySQL*d,const Message&m){unsigned a=0,level=0;return Sql(d,"SELECT m_id,lev FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+
    " AND delete_flag=0 LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,a)&&d->get_uint(1,level)&&a==m.account_id&&level>=20;}
bool CharacterOwned(MySQL*d,const Message&m){unsigned a=0;return Sql(d,"SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no="+N(m.character_id)+
    " AND delete_flag=0 LIMIT 2")&&d->get_n_rows()==1&&d->fetch()&&d->get_uint(0,a)&&a==m.account_id;}
bool Schedule(MySQL*d){return Sql(d,"SELECT 1 FROM d_taiwan.dnf_event_info WHERE event_id=458 AND start_date<>'0000-00-00' AND end_date<>'0000-00-00' "
    "AND UTC_TIMESTAMP()>=DATE_SUB(start_date,INTERVAL 8 HOUR) AND UTC_TIMESTAMP()<DATE_SUB(DATE_ADD(end_date,INTERVAL 1 DAY),INTERVAL 8 HOUR) LIMIT 2")&&d->get_n_rows()==1;}
bool Now(MySQL*d,int64_t&now){unsigned long long n=0;if(!Sql(d,"SELECT UNIX_TIMESTAMP()")||d->get_n_rows()!=1||!d->fetch()||!d->get_ulonglong(0,n)||n>INT64_MAX)return false;now=static_cast<int64_t>(n);return true;}
bool Read(MySQL*d,const Message&m,Row&row,bool lock){return Sql(d,"SELECT revision,session_token,state_blob FROM "+std::string(kStateTable)+" WHERE "+Key(m)+(lock?" FOR UPDATE":""))&&
    d->get_n_rows()==1&&d->fetch()&&U64(d,0,row.revision)&&U64(d,1,row.lease)&&
    d->get_binary_length(2)==kMahjongSnapshotBytes&&d->get_binary(2,row.bytes.data(),kMahjongSnapshotBytes)&&
    DecodeMahjongSnapshot(row.bytes.data(),row.bytes.size(),row.state)&&row.state.account.account_id==m.account_id;}
bool Save(MySQL*d,const Message&m,Row&row,const MahjongSnapshot&next,uint64_t lease,const Transaction&tx){
    SnapshotBytes encoded;if(row.revision==UINT64_MAX||!EncodeMahjongSnapshot(next,encoded))return false;
    if(!Sql(d,"UPDATE "+std::string(kStateTable)+" SET revision=revision+1,session_token="+N(lease)+",state_blob=X'"+Hex(encoded.data(),encoded.size())+
       "' WHERE "+Key(m)+" AND revision="+N(row.revision)+" AND session_token="+N(row.lease)+" AND "+tx.Guard())||d->getAffectedRowCount()!=1)return false;
    ++row.revision;row.lease=lease;row.bytes=encoded;row.state=next;return true;
}
bool ReconcilePending(int group,MahjongSnapshot&state){
    if(state.game.phase!=RoundPhase::RewardPending)return true;
    std::array<uint8_t,16> token;
    if(!BuildMahjongMailToken(state.game.game,state.game.round,group,token))return false;
    RoundRewardCommitProof proof;
    if(!event11_special_mail::ReadRoundCommitProof(group,token.data(),proof))return false;
    if(!proof.database_committed)return true;
    return ConfirmMahjongRoundReward(proof,state.game)==EngineResult::Ok;
}
bool ConsumeClearIntents(MySQL*d,const Message&m,MahjongSnapshot&state,const Transaction&tx){
    if(!Sql(d,"SELECT run_id,day_key FROM cn12_mahjong_clear_run WHERE "+Key(m)+" AND applied=0 AND day_key<="+
        N(state.account.day_key)+" ORDER BY day_key,run_id FOR UPDATE"))return false;
    const int count=d->get_n_rows();if(count<0)return false;
    MahjongRules rule={};rule.clears_per_join=3;rule.max_join=5;
    for(int i=0;i<count;++i){uint64_t run=0;unsigned day=0;if(!d->fetch()||!U64(d,0,run)||!run||!d->get_uint(1,day))return false;
        if(day==static_cast<uint64_t>(state.account.day_key)&&CreditMahjongProperClear(rule,true,false,state.account)!=EngineResult::Ok)return false;}
    return Sql(d,"UPDATE cn12_mahjong_clear_run SET applied=1 WHERE "+Key(m)+" AND applied=0 AND day_key<="+
        N(state.account.day_key)+" AND "+tx.Guard());
}
void Fill(Message&m,const Row&r){m.revision=r.revision;std::memcpy(m.after,r.bytes.data(),r.bytes.size());m.code=r.state.game.phase==RoundPhase::RewardPending?kPendingMail:kOk;}
bool QueuePendingMail(int group,const Row&row){
    if(row.state.game.phase!=RoundPhase::RewardPending)return true;
    std::array<uint8_t,16> token;
    return BuildMahjongMailToken(row.state.game.game,row.state.game.round,group,token)&&
           event11_special_mail::QueueReservedMail(group,token.data());
}
bool LoadOrRefresh(MySQL*d,Message&m,bool login){
    if(!Character(d,m)){m.code=kUnavailable;return true;}
    int64_t now=0;if(!Now(d,now))return false;
    Transaction tx(d);if(!tx.Begin())return false;
    MahjongSnapshot initial;initial.account.account_id=m.account_id;
    if(ResetMahjongBusinessDay(now,initial.account,&initial.game)!=EngineResult::Ok)return false;
    SnapshotBytes bytes;if(!EncodeMahjongSnapshot(initial,bytes))return false;
    if(!Sql(d,"INSERT IGNORE INTO "+std::string(kStateTable)+"(server_group,account_id,revision,session_token,state_blob) SELECT "+
        N(m.server_group)+","+N(m.account_id)+",0,0,X'"+Hex(bytes.data(),bytes.size())+"' FROM DUAL WHERE "+tx.Guard()))return false;
    Row row;if(!Read(d,m,row,true)||!tx.Same())return false;
    if(!login&&row.lease!=m.session_token){m.code=kConflict;return true;}
    MahjongSnapshot next=row.state;
    if(ResetMahjongBusinessDay(now,next.account,&next.game)!=EngineResult::Ok||
       !ConsumeClearIntents(d,m,next,tx)||!ReconcilePending(m.server_group,next))return false;
    if(login&&row.lease!=m.session_token&&next.game.phase!=RoundPhase::Idle&&next.game.phase!=RoundPhase::Finished)
        EndMahjongGame(next.game,EndReason::Disconnected);
    SnapshotBytes canonical;if(!EncodeMahjongSnapshot(next,canonical))return false;
    if((row.lease!=m.session_token||canonical!=row.bytes)&&!Save(d,m,row,next,m.session_token,tx))return false;
    if(!tx.Commit())return false;
    Fill(m,row);(void)QueuePendingMail(m.server_group,row);return true;
}
bool ApplyStep(MySQL*d,Message&m){
    if(!Schedule(d)||!Character(d,m)){m.code=kUnavailable;return true;}
    MahjongSnapshot before,after;
    if(!DecodeMahjongSnapshot(m.before,sizeof(m.before),before)||!DecodeMahjongSnapshot(m.after,sizeof(m.after),after)||
       before.account.account_id!=m.account_id||after.account.account_id!=m.account_id||after.owner_character!=m.character_id){m.code=kConflict;return true;}
    if(m.command!=941&&m.command!=942&&m.command!=943){m.code=kConflict;return true;}
    int64_t utc_now=0,current_day=0;
    if(!Now(d,utc_now)||!BusinessDayUtc8At06(utc_now,current_day))return false;
    if(before.account.day_key!=current_day){m.code=kConflict;return true;}
    Transaction tx(d);if(!tx.Begin())return false;Row row;if(!Read(d,m,row,true)||!tx.Same())return false;
    if(row.lease!=m.session_token){m.code=kConflict;return true;}
    if(row.revision!=m.expected_revision){
        if(m.expected_revision!=UINT64_MAX&&row.revision==m.expected_revision+1&&!std::memcmp(row.bytes.data(),m.after,sizeof(m.after))){
            if(!tx.Commit())return false;Fill(m,row);(void)QueuePendingMail(m.server_group,row);return true;
        }
        m.code=kConflict;return true;
    }
    if(std::memcmp(row.bytes.data(),m.before,sizeof(m.before))){m.code=kConflict;return true;}
    // Replay the actual pure engine transition under the row lock. The only
    // non-recomputed input is the frozen, conserved shuffle of an allowed PVF
    // template, already generated by the server's approved uniform sampler.
    const MahjongRules* rules=event11_mahjong_runtime::ConfiguredRules();
    if(!rules){m.code=kUnavailable;return true;}
    MahjongSnapshot expected=before;EngineResult transition=EngineResult::InvalidRequest;
    if(m.command==942){
        if(m.flags!=0){m.code=kConflict;return true;}
        RoundRewardIntent intent;transition=DrawMahjong(*rules,expected.game,&intent);
    }else if(m.command==943){
        if(m.flags>255){m.code=kConflict;return true;}
        transition=DiscardMahjong(static_cast<uint8_t>(m.flags),expected.game);
    }else if(m.flags==0){
        Reward no_reward;transition=FinishWonMahjong(*rules,expected.game,no_reward);
    }else{
        const bool first=before.game.phase==RoundPhase::Idle||before.game.phase==RoundPhase::Lost||before.game.phase==RoundPhase::Finished||
            (before.game.phase==RoundPhase::Won&&before.game.round==static_cast<unsigned>(rules->max_round));
        const unsigned ordinal=first?before.account.started_games+1:before.game.game.ordinal;
        VerifiedDeal deal;deal.template_group=static_cast<int>(ordinal)-1;deal.draw_order=after.game.draw_order;
        for(const auto&t:rules->templates)if(t.group==deal.template_group&&t.npc==after.game.npc&&after.game.hand.size()==13){
            bool same=true;for(unsigned i=0;i<13;++i)if(t.user[i]!=after.game.hand[i])same=false;
            if(same){if(deal.source_policy_verified){m.code=kConflict;return true;}deal.user_variant=t.variant;deal.source_policy_verified=true;}
        }
        if(first){
            if(m.flags!=1||!before.account.available_games||before.account.started_games>=5){m.code=kConflict;return true;}
            expected.game=RoundState();expected.game.available_games=before.account.available_games;
            expected.game.game=GameKey(m.account_id,before.account.day_key,ordinal);
            expected.owner_character=m.character_id;
            transition=StartMahjongRound(*rules,1,deal,expected.game);
            if(transition==EngineResult::Ok){++expected.account.started_games;--expected.account.available_games;}
        }else transition=StartMahjongRound(*rules,m.flags,deal,expected.game);
    }
    SnapshotBytes expected_bytes;
    if((transition!=EngineResult::Ok&&transition!=EngineResult::NeedsAtomicRewardCommit)||
       !EncodeMahjongSnapshot(expected,expected_bytes)||std::memcmp(expected_bytes.data(),m.after,sizeof(m.after))){m.code=kConflict;return true;}
    if(after.game.phase==RoundPhase::RewardPending&&before.game.phase!=RoundPhase::RewardPending){
        RoundRewardIntent intent;
        if(RetryPendingMahjongReward(after.game,intent)!=EngineResult::NeedsAtomicRewardCommit)return false;
        MahjongMailPlan plan;
        if(!BuildMahjongMailPlan(intent,m.character_id,m.server_group,plan)||
           !event11_special_mail::ReserveInCurrentStateTransaction(d,plan,tx.id))return false;
    }
    if(!Save(d,m,row,after,row.lease,tx)||!tx.Commit())return false;
    Fill(m,row);(void)QueuePendingMail(m.server_group,row);return true;
}
bool CreditOrClose(MySQL*d,Message&m){
    if(m.operation==kCreditClear&&(!m.run_id||!Schedule(d)||!Character(d,m))){m.code=kUnavailable;return true;}
    int64_t now=0;if(!Now(d,now))return false;
    Transaction tx(d);if(!tx.Begin())return false;Row row;if(!Read(d,m,row,true)||!tx.Same())return false;
    if(row.lease!=m.session_token){m.code=kConflict;return true;}
    MahjongSnapshot next=row.state;
    if(ResetMahjongBusinessDay(now,next.account,&next.game)!=EngineResult::Ok)return false;
    if(m.operation==kCreditClear){
        if(!ConsumeClearIntents(d,m,next,tx))return false;
    }else{
        MahjongSnapshot requested;if(!DecodeMahjongSnapshot(m.before,sizeof(m.before),requested)){m.code=kConflict;return true;}
        if(requested.game.game.account_id!=next.game.game.account_id||requested.game.game.day_key!=next.game.game.day_key||
           requested.game.game.ordinal!=next.game.game.ordinal){m.code=kConflict;return true;}
        if(next.game.phase!=RoundPhase::Idle)(void)EndMahjongGame(next.game,m.flags==1?EndReason::WindowClosed:EndReason::Disconnected);
    }
    if(!ReconcilePending(m.server_group,next))return false;
    SnapshotBytes encoded;if(!EncodeMahjongSnapshot(next,encoded))return false;
    if(encoded!=row.bytes&&!Save(d,m,row,next,row.lease,tx))return false;
    if(!tx.Commit())return false;
    Fill(m,row);(void)QueuePendingMail(m.server_group,row);return true;
}
#ifndef EVENT11_MAHJONG_DB_CORE_TEST
bool Send(const Message&m,int queue){StreamPool*pool=GlobalData::stream_pool();MsgQueueMgr*q=GlobalData::msgq_mgr();if(!pool||!q)return false;
    Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return false;CStreamGuard guard(s,true);*guard<<static_cast<int>(kSignal);
    *guard<<((queue==MsgQueueMgr::DISPATCH_Q&&m.operation==kRecordClearIntent)?-1:m.user_idx);
    Message*out=reinterpret_cast<Message*>(guard.GetInBufferUntyped(sizeof(Message)));if(!out)return false;*out=m;
    if(queue<0)return legacy_feature_fence::QueueAfterLegacy(static_cast<legacy_feature_fence::FenceKind>(kFenceKind),guard);
    return q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue),guard)==1;}
#endif
bool RecordClear(MySQL*d,Message&m){
    if(!m.run_id||m.flags!=1||m.command||!Schedule(d)||!CharacterOwned(d,m)){m.code=kUnavailable;return true;}
    // Only the trusted native proper-dungeon-clear hook creates this message.
    // Recording a run is independent of the current inventory publication.
    if(!Sql(d,"INSERT IGNORE INTO cn12_mahjong_clear_run(server_group,account_id,run_id,day_key) VALUES("+
        N(m.server_group)+","+N(m.account_id)+","+N(m.run_id)+","+N(m.clear_day_key)+")"))return false;
    m.code=kOk;return true;
}
}
#ifndef EVENT11_MAHJONG_DB_CORE_TEST
bool QueueRead(const Message&m){return Header(m)&&(m.operation==kLoadAtLogin||m.operation==kReconcile)&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueueClearIntent(const Message&m){return Header(m)&&m.operation==kRecordClearIntent&&m.run_id&&m.flags==1&&m.command==0&&Send(m,MsgQueueMgr::FEATURE_DB_Q);}
bool QueueAfterLegacy(const Message&m){return Header(m)&&(m.operation==kApplyStep||m.operation==kCreditClear||m.operation==kClose)&&Send(m,-1);}
bool ValidateFenceEnvelope(const uint8_t*p,size_t n){if(!p||n!=sizeof(Message)+8)return false;int signal=0,user=0;Message m;
    std::memcpy(&signal,p,4);std::memcpy(&user,p+4,4);std::memcpy(&m,p+8,sizeof(m));
    if(signal!=kSignal||user!=m.user_idx||!Header(m)||m.code!=kOk)return false;
    if(m.operation==kCreditClear)return m.run_id&&m.flags==1&&m.command==0;
    event11_special::MahjongSnapshot before,after;
    if(!event11_special::DecodeMahjongSnapshot(m.before,sizeof(m.before),before)||before.account.account_id!=m.account_id)return false;
    if(m.operation==kClose)return m.command==0&&m.flags<=1;
    return m.operation==kApplyStep&&m.flags<=255&&(m.command==941||m.command==942||m.command==943)&&
        event11_special::DecodeMahjongSnapshot(m.after,sizeof(m.after),after)&&after.account.account_id==m.account_id;}
bool Database::dispatch(int signal,int uid,Stream*stream){if(signal!=kSignal||!stream||!DBDispatcher::dispatch(signal,uid,stream)||stream->length()!=sizeof(Message))return false;
    Message m;std::memcpy(&m,stream->get_buffer(),sizeof(m));if(uid!=m.user_idx||!Header(m))return false;
    MySQL*d=Db2(m.server_group);bool done=false;m.code=kDatabaseError;
    if(d&&Schema(d)){if(m.operation==kLoadAtLogin)done=LoadOrRefresh(d,m,true);else if(m.operation==kReconcile)done=LoadOrRefresh(d,m,false);
        else if(m.operation==kApplyStep)done=ApplyStep(d,m);else if(m.operation==kRecordClearIntent)done=RecordClear(d,m);else done=CreditOrClose(d,m);}
    if(!done)m.code=kDatabaseError;return Send(m,MsgQueueMgr::DISPATCH_Q);}
int Reply::dispatch_sig(CUser*u,char*p,int n){if(p&&n==sizeof(Message)){Message m;std::memcpy(&m,p,sizeof(m));event11_mahjong_runtime::OnDatabaseResult(u,m);}return 0;}
#endif
} // namespace event11_mahjong_db
