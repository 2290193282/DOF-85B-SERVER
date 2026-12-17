#ifndef CN12_EVENT425_DB_H
#define CN12_EVENT425_DB_H
#include <stddef.h>
#include <stdint.h>
#include "event425_policy.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#ifdef EVENT425_HOST_MAIL_FIXTURE
#include "event425_mail_abi_fixture.h"
#else
#include "old_data/db/mail/mailbox_payload.h"
#endif
class MySQL;
class PacketBuf;
namespace event425_db {
enum {kSignal=809,kFenceKind=11,kMailConsumer=6,kMagic=0x35323445,kVersion=1,kItemBytes=61,kMailBytes=364};
static const uint64_t kCampaign=202609270425ULL;
enum Operation{kLoad=1,kClear=2,kPrepare=3,kFinalize=4,kMailAck=5};
enum Code{kOk=0,kUnavailable=1,kConflict=2,kPending=3,kDatabaseError=4};
enum Phase{kNone=0,kPrepared=1,kCommitted=2};
#pragma pack(push,1)
struct Slot {uint16_t slot;uint8_t before[kItemBytes],after[kItemBytes];};
struct Plan {
    int32_t origin_group;uint32_t origin_character,day,event_coin;
    uint8_t claim_mask,slot_count;uint16_t reserved;
    Slot slots[3];uint8_t before_sha[32],after_sha[32],plan_sha[32];
};
struct MailImage {uint8_t token[16],payload_sha[32],request[kMailBytes];};
struct Message {
    uint32_t magic,version,operation,code;
    int32_t user_idx,server_group;
    uint32_t unique_id,account_id,character_id,session_token,utc_time,day;
    uint64_t campaign_id,expected_version,state_version,reservation_token,clear_key;
    int32_t dungeon_index;uint32_t level;
    uint8_t selector,phase,mail_mask,reserved;
    event425::State state;Plan plan;MailImage mail[2];
};
#pragma pack(pop)
static_assert(sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request)==kMailBytes,"mail projection ABI");
static_assert(sizeof(Plan)==488,"fixed three-slot inventory bundle");
static_assert(sizeof(Message)+8<2048,"native q6 Stream limit");
bool HashPlan(Plan&);bool ValidPlan(const Plan&);
bool MakeMailToken(uint32_t account,unsigned tier,uint8_t token[16]);
bool ValidMail(const MailImage&,uint32_t account,unsigned tier);
bool Queue(const Message&); // load/clear/mail ack; main actor never executes SQL
bool QueueFenced(const Message&); // prepare/finalize after legacy inventory save
bool ValidateFenceEnvelope(const uint8_t*,size_t);
// Shared consumer6 mail route must call these, using its ACTUAL group DB3.
// These are candidate integration hooks, not new default mail fallbacks.
bool MailPreflight(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MailAlreadyPersisted(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&);
bool MarkMailPersisted(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
class Database:public DBDispatcher {public:virtual bool dispatch(int,int,Stream*);};
class Reply:public ISigDispatcher {public:virtual int dispatch_sig(CUser*,char*,int);};
}
namespace event425_runtime {
// Startup only; mail_route_ready is supplied only after consumer6 plumbing
// has been integrated and verified. Default caller must leave event unready.
bool Initialize(bool mail_route_ready);
bool Ready();bool HasPendingUser(int);
bool IsReadyForUser(CUser*);
void OnCharacterReady(CUser*);void OnDisconnect(CUser*);
// Use the existing native CParty clear-run key. Caller has already established
// proper-dungeon eligibility; never accept a client-supplied dungeon/run key.
bool OnProperDungeonClear(CUser*,int dungeon,uint64_t clear_run_key);
int OnRequest(CUser*,PacketBuf&);
void OnDatabaseResult(CUser*,const event425_db::Message&);
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool persisted);
void Tick();
}
#endif
