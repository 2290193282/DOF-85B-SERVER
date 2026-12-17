#ifndef CN12_DB_EVENT363_H
#define CN12_DB_EVENT363_H
#include "event363_policy.h"
#include "event11_remaining_mail.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
class PacketBuf;
namespace event363_db {
enum{kSignal=795,kFenceKind=15,kMagic=0x33363345,kVersion=1};
static const uint64_t kCampaign=202609270363ULL;
enum Operation{kLoad=1,kPrepare=2,kFinalize=3,kClear=4,kBeginApply=5,kCancelExpired=6,kReserveMail=7};
enum Code{kOk=0,kUnavailable=1,kConflict=2,kPending=3,kDatabaseError=4,kSchemaUnavailable=5};
// ExpiredConsumed closes an expired, admitted or uncertain claim without
// replay or refund. It consumes that historical day, not a delivery proof.
enum Phase{kUnclaimed=0,kPrepared=1,kCommitted=2,kExpiredConsumed=3};
#pragma pack(push,1)
struct Plan {
 int32_t origin_group;uint32_t origin_character,selector,day;
 uint16_t slot,reserved;uint32_t event_coin;
 uint8_t before_item[61],after_item[61],before_sha[32],after_sha[32],plan_sha[32];
};
struct Message {
 uint32_t magic,version,operation,code;int32_t user_idx,server_group;
 uint32_t unique_id,account_id,character_id,session_token;
 uint64_t campaign_id,expected_version,state_version,reservation_token;
 uint32_t phase,selector,claim_day,view_day,clears,claimed_mask,application_started,due_mail_mask,mail_count,utc_time;
 uint64_t run_key,direct_versions[5];Plan plan;
 event11_remaining_mail::Envelope envelope,mail[2];
};
#pragma pack(pop)
static_assert(sizeof(Plan)==242,"363 native one-slot immutable plan");
static_assert(sizeof(Message)+8<2048,"363 envelope fits shared causal fence");
bool HashPlan(Plan&);bool ValidPlan(const Plan&);int64_t ExpiresAt(const Plan&);
bool Queue(const Message&);bool QueueFenced(const Message&);bool ValidateFenceEnvelope(const uint8_t*,size_t);
class Database:public DBDispatcher{public:virtual bool dispatch(int,int,Stream*);};
class Reply:public ISigDispatcher{public:virtual int dispatch_sig(CUser*,char*,int);};
}
namespace event363_runtime {
struct ItemRule{bool stackable;int period;};
const event363::Rule&Config();const ItemRule&ItemConfig(unsigned selector);
bool Initialize(bool mail_ready);bool IsReadyForUser(CUser*);bool HasPendingUser(int);
void OnCharacterReady(CUser*);void OnDisconnect(CUser*);void OnProperDungeonClear(CUser*,uint64_t);void Tick();
int OnRequest(CUser*,PacketBuf&);void OnDatabaseResult(CUser*,const event363_db::Message&);
void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool);
}
#endif
