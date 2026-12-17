#include "event11_special_mail.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "common/manager/global_data.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/inventory/item.h"
#include "infra/security/policy/checksum.h"
#include <cstring>
#include <climits>
#include <string>

namespace event11_special_mail {
namespace {
using event11_special::MahjongMailPlan;
struct Stored {MahjongMailPlan plan;uint32_t account,character;unsigned int delivered;uint8_t hash[32];};
MailResultCallback callback=0;
static_assert(sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request)==event11_special::kNativeMailRequestBytes,
              "mail owner Request ABI drift");
MySQL* StateDb(int group,bool feature_worker) {
    DBMgr* mgr=GlobalData::s_db_mgr;
    if(!mgr||group<0||group>255)return 0;
    const ENUM_SERVER_GROUP server=static_cast<ENUM_SERVER_GROUP>(group);
    // Queue 6 must not share the legacy DB128 worker's DB2 connection.
    const ENUM_DB_HANDLE_IDX handle=feature_worker?DB_HANDLE_FEATURE_DB2:DB_HANDLE_2;
    return mgr->GetDBHandleExact(handle,server);
}
std::string Hex(const void* p,std::size_t n) {
    const uint8_t* bytes=static_cast<const uint8_t*>(p);const char digits[]="0123456789abcdef";
    std::string out;out.reserve(n*2);
    for(std::size_t i=0;i<n;++i){out+=digits[bytes[i]>>4];out+=digits[bytes[i]&15];}return out;
}
bool Digest(const MahjongMailPlan& plan,uint8_t out[32]) {
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(plan.request.data(),plan.request.size(),out,32)==CHECKSUM_RESULT_OK;
}
bool ReadStored(MySQL* db,int group,const uint8_t token[16],Stored& out) {
    if(!db||!token)return false;
    Stored row={};std::memcpy(row.plan.token.data(),token,16);
    const std::string token_hex=Hex(token,16);
    if(!db->set_query("SELECT account_id,receiver_charac_no,request_blob,payload_sha256,delivered "
       "FROM cn12_mahjong_round_outbox WHERE server_group=%d AND delivery_token=X'%s'",
       group,token_hex.c_str())||!db->exec_redacted()||db->get_n_rows()!=1||!db->fetch()||
       !db->get_uint(0,row.account)||!db->get_uint(1,row.character)||
       db->get_binary_length(2)!=event11_special::kNativeMailRequestBytes||
       !db->get_binary(2,row.plan.request.data(),event11_special::kNativeMailRequestBytes)||
       db->get_binary_length(3)!=32||!db->get_binary(3,row.hash,32)||
       !db->get_uint(4,row.delivered)||row.delivered>1)return false;
    event11_special::GameKey key;unsigned round=0;int token_group=0;uint8_t hash[32];
    if(!event11_special::ReadMahjongMailToken(row.plan.token,key,round,token_group)||
       token_group!=group||key.account_id!=row.account||!event11_special::ValidateMahjongMailPlan(row.plan)||
       !Digest(row.plan,hash)||std::memcmp(hash,row.hash,32))return false;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;
    std::memcpy(&request,row.plan.request.data(),sizeof(request));
    if(request.receiver_charac_no<=0||static_cast<uint32_t>(request.receiver_charac_no)!=row.character)return false;
    out=row;return true;
}
bool ContextValid(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context) {
    std::array<uint8_t,16> token;std::memcpy(token.data(),context.delivery_token,16);
    event11_special::GameKey key;unsigned round=0;int group=0;
    return context.magic==MAILBOX_PERSISTENCE_CONTEXT_MAGIC&&
        context.version==MAILBOX_PERSISTENCE_CONTEXT_VERSION&&
        context.consumer==event11_special::kSpecialMailConsumer&&
        context.receiver_charac_no>0&&context.receiver_charac_no<=INT_MAX&&
        context.reward_item_id==10004875&&
        event11_special::ReadMahjongMailToken(token,key,round,group)&&group==context.server_group;
}
bool CharacterOwned(MySQL* db,uint32_t account,uint32_t character) {
    unsigned int owner=0;int deleted=1;
    return db&&db->set_query("SELECT m_id,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND charac_no=%u LIMIT 2",character)&&
        db->exec(true)&&db->get_n_rows()==1&&db->fetch()&&db->get_uint(0,owner)&&owner==account&&
        db->get_int(1,deleted)&&deleted==0;
}
}
bool ReserveInCurrentStateTransaction(MySQL* db,const MahjongMailPlan& plan,uint32_t connection_id) {
    if(!db||!connection_id||!event11_special::ValidateMahjongMailPlan(plan))return false;
    event11_special::GameKey key;unsigned round=0;int group=0;uint8_t digest[32];
    if(!event11_special::ReadMahjongMailToken(plan.token,key,round,group)||!Digest(plan,digest))return false;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;
    std::memcpy(&request,plan.request.data(),sizeof(request));
    if(!CharacterOwned(db,key.account_id,static_cast<uint32_t>(request.receiver_charac_no)))return false;
    const std::string token=Hex(plan.token.data(),16),blob=Hex(plan.request.data(),plan.request.size()),hash=Hex(digest,32);
    if(!db->set_query("INSERT IGNORE INTO cn12_mahjong_round_outbox"
       "(server_group,account_id,day_key,game_ordinal,round_index,receiver_charac_no,item_id,item_count,delivery_token,request_blob,payload_sha256) "
       "SELECT %d,%u,%u,%u,%u,%u,%u,%u,X'%s',X'%s',X'%s' FROM DUAL WHERE CONNECTION_ID()=%u",group,key.account_id,
       static_cast<unsigned int>(key.day_key),key.ordinal,round,
       static_cast<unsigned int>(request.receiver_charac_no),request.item_id,request.add_info,
       token.c_str(),blob.c_str(),hash.c_str(),connection_id)||!db->exec_redacted())return false;
    Stored existing;
    return ReadStored(db,group,plan.token.data(),existing)&&existing.plan.request==plan.request;
}
bool QueueReservedMail(int group,const uint8_t token[16]) {
    Stored row;if(!ReadStored(StateDb(group,true),group,token,row))return false;
    if(row.delivered)return true;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;std::memcpy(&request,row.plan.request.data(),sizeof(request));
    SIG_MAILBOX_PERSISTENCE_CONTEXT context={};
    context.magic=MAILBOX_PERSISTENCE_CONTEXT_MAGIC;context.version=MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    context.consumer=event11_special::kSpecialMailConsumer;std::memcpy(context.delivery_token,token,16);
    context.receiver_charac_no=row.character;context.reward_item_id=request.item_id;context.server_group=group;
    InvenItemMailRecord item={};item.item_id=request.item_id;item.add_info=request.add_info;
    // Canonical material-only plan explicitly fixes all GUID/options at zero.
    // Native helper reconstructs the stored Request bytes without make_item().
    return WongWork::CMailBoxHelper::ReqDBSendNewSystemMailTrackedRecord(
        request.sender_charac_name,item,0,row.character,request.letter_text,
        request.letter_text_length,15,static_cast<ENUM_SERVER_GROUP>(group),false,false,context)==0;
}
MailAuthorization AuthorizeMail(MySQL* mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request) {
    if(!mail_db||!ContextValid(context))return kMailRejected;
    MySQL* state_db=StateDb(context.server_group,false);Stored row;
    if(!ReadStored(state_db,context.server_group,context.delivery_token,row)||
       row.character!=context.receiver_charac_no||
       std::memcmp(&request,row.plan.request.data(),sizeof(request)))return kMailRejected;
    if(row.delivered)return kMailAlreadyDelivered;
    return CharacterOwned(state_db,row.account,row.character)?kMailReady:kMailRejected;
}
MailPersistResult MarkMailPersisted(MySQL* mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT& context) {
    if(!mail_db||!ContextValid(context))return kPersistFailed;
    MySQL* db=StateDb(context.server_group,false);Stored row;
    if(!ReadStored(db,context.server_group,context.delivery_token,row)||row.character!=context.receiver_charac_no)
        return kPersistFailed;
    if(row.delivered)return kPersistAlreadyDelivered;
    const std::string token=Hex(context.delivery_token,16),hash=Hex(row.hash,32);
    if(!db->set_query("UPDATE cn12_mahjong_round_outbox SET delivered=1,delivered_at=NOW() "
       "WHERE server_group=%d AND delivery_token=X'%s' AND payload_sha256=X'%s' AND delivered=0",
       context.server_group,token.c_str(),hash.c_str())||!db->exec_redacted())return kPersistFailed;
    const unsigned long long changed=db->getAffectedRowCount();
    if(changed>1||!ReadStored(db,context.server_group,context.delivery_token,row)||!row.delivered)return kPersistFailed;
    return changed==1?kPersistFirstDelivery:kPersistAlreadyDelivered;
}
bool ReadRoundCommitProof(int group,const uint8_t token[16],event11_special::RoundRewardCommitProof& out) {
    Stored row;if(!ReadStored(StateDb(group,true),group,token,row))return false;
    event11_special::RoundRewardCommitProof proof;int token_group=0;
    if(!event11_special::ReadMahjongMailToken(row.plan.token,proof.intent.game,proof.intent.round,token_group))return false;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request;std::memcpy(&request,row.plan.request.data(),sizeof(request));
    proof.intent.reward.item=request.item_id;proof.intent.reward.count=request.add_info;
    proof.database_committed=row.delivered!=0;out=proof;return true;
}
void SetMailResultCallback(MailResultCallback cb) {callback=cb;}
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,bool success) {
    if(ContextValid(context)&&callback)callback(context,success);
}
} // namespace event11_special_mail
