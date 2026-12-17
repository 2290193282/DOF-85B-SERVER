#ifndef CN12_DB_EVENT433_H
#define CN12_DB_EVENT433_H
#include "event433_policy.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include <stdint.h>
#include <stddef.h>
class PacketBuf;
namespace event433_db {
enum {kSignal=827,kFenceKind=14,kMagic=0x33333445,kVersion=1,kItemBytes=61};
static const uint64_t kCampaign=202609270433ULL;
enum Operation{kLoad=1,kPrepare=2,kFinalize=3,kClear=4};
enum Code{kOk=0,kUnavailable=1,kConflict=2,kPending=3,kDatabaseError=4,kSchemaUnavailable=5};
enum Phase{kUnclaimed=0,kPrepared=1,kCommitted=2};
#pragma pack(push,1)
struct Plan {
 int32_t origin_group;uint32_t origin_character,selector;
 uint16_t slot,reserved;uint32_t event_coin;
 uint8_t before_item[61],after_item[61],before_sha[32],after_sha[32],plan_sha[32];
};
struct Message {
 uint32_t magic,version,operation,code;int32_t user_idx,server_group;
 uint32_t unique_id,account_id,character_id,session_token;
 uint64_t campaign_id,expected_version,state_version,reservation_token;
 uint32_t phase,selector,clears,claimed_mask,utc_time;uint64_t run_key;
 Plan plan;
};
#pragma pack(pop)
static_assert(sizeof(Plan)==238,"433 inventory projection ABI");
static_assert(sizeof(Message)+8<2048,"433 fence transport bound");
bool HashPlan(Plan&);bool ValidPlan(const Plan&);
bool Queue(const Message&);bool QueuePrepareAfterInventory(const Message&);bool QueueFinalizeAfterInventory(const Message&);
bool ValidateFenceEnvelope(const uint8_t*,size_t);
class Database:public DBDispatcher{public:virtual bool dispatch(int,int,Stream*);};
class Reply:public ISigDispatcher{public:virtual int dispatch_sig(CUser*,char*,int);};
}
namespace event433_runtime {
const event433::Rule& Config();bool Initialize();bool IsReadyForUser(CUser*);
bool HasPendingUser(int);void OnCharacterReady(CUser*);void OnDisconnect(CUser*);
void OnProperDungeonClear(CUser*,uint64_t);void Tick();int OnRequest(CUser*,PacketBuf&);
void OnDatabaseResult(CUser*,const event433_db::Message&);
}
#endif
