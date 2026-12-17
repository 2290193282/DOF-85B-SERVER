#ifndef CN12_CANDIDATE_DB_WEAPON116_H
#define CN12_CANDIDATE_DB_WEAPON116_H
#include <stddef.h>
#include <stdint.h>
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
class PacketBuf;

namespace ninja116_weapon_db {
enum { kSignal=813, kFenceKind=12, kMagic=0x57363131, kVersion=1,
       kItemBytes=61, kReward=10004493 };
static const uint64_t kCampaign=202609270116ULL;
enum Operation { kLoad=1, kPrepare=2, kFinalize=3, kCancelExpired=4, kBeginApply=5 };
enum Code { kOk=0, kUnavailable=1, kConflict=2, kPending=3, kDatabaseError=4, kSchemaUnavailable=5 };
enum Phase { kUnclaimed=0, kPrepared=1, kCommitted=2 };
#pragma pack(push,1)
struct Plan {
    int32_t origin_group;
    uint32_t origin_character;
    uint16_t slot;
    uint16_t reserved;
    uint32_t event_coin;
    uint8_t before_item[kItemBytes],after_item[kItemBytes];
    uint8_t before_sha[32],after_sha[32],plan_sha[32];
};
struct Message {
    uint32_t magic,version,operation,code;
    int32_t user_idx,server_group;
    uint32_t unique_id,account_id,character_id,session_token;
    uint64_t campaign_id,expected_version,state_version,reservation_token;
    uint32_t phase,application_started;
    int32_t channel_type; // Captured from trusted GameWorld, never client body.
    Plan plan;
};
#pragma pack(pop)
static_assert(sizeof(Plan)==234,"weapon116 exact inventory plan ABI");
static_assert(sizeof(Message)==318 && sizeof(Message)+8<2048,"weapon116 native Stream ABI");
bool ValidPlan(const Plan&);
bool HashPlan(Plan&);
bool ChannelAllowed(int channel_type);
int64_t ExpiresAt(const Plan&);
bool Queue(const Message&); // load only on FEATURE_DB_Q6
bool QueuePrepareAfterInventory(const Message&); // preimage persistence fence12
bool QueueFinalizeAfterInventory(const Message&); // exact postimage fence12
bool QueueCancelExpiredAfterLegacy(const Message&); // NO preimage re-save/overwrite
bool QueueBeginApplyAfterLegacy(const Message&);
bool ValidateFenceEnvelope(const uint8_t* envelope,size_t bytes);
class Database:public DBDispatcher {
public:virtual bool dispatch(int signal,int user_idx,Stream* stream);
};
class Reply:public ISigDispatcher {
public:virtual int dispatch_sig(CUser*,char*,int);
};
}

namespace ninja116_weapon_runtime {
bool Initialize(bool normal_only_server); // Startup-only exact v4PVF rule.
bool NormalOnlyServer();
bool IsReadyForUser(CUser*); // Pure descriptor gate; no SQL or sends.
// Main thread only, after the ordinary inventory/character load finished.
void OnCharacterReady(CUser*);
void OnDisconnect(CUser*);
bool HasPendingUser(int user_idx);
int OnRequest(CUser*,PacketBuf&);
void OnDatabaseResult(CUser*,const ninja116_weapon_db::Message&);
void Tick();
}
#endif
