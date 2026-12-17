#ifndef OLDSRV_DB_CN_RENTAL_H_
#define OLDSRV_DB_CN_RENTAL_H_
#include <stdint.h>
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

namespace cn_rental_db {
enum { kDbSignal=804,kMagic=0x544e5243,kVersion=1,kMaxLeases=10,
       kItemBytes=61,kInventoryBytes=21472,kEquipmentBytes=732 };
enum Operation { kLoad=1,kApply=2,kFinalize=3,kAward=4 };
enum Action { kDisplay=0,kUseStar=1,kBuyStars=2,kRent=3,kExpire=4,kProperDungeon=5 };
enum Code { kSuccess=0,kInvalid=1,kConflict=2,kDatabaseFailure=3,
            kRecoveryPending=4,kBusy=5,kStaleSnapshot=6 };
#pragma pack(push,1)
struct Header {
    uint32_t magic,version,operation,action;
    uint64_t token;
    int32_t user_idx,server_group;
    uint32_t account_id,charac_no;
    int32_t source_slot;
    uint32_t item_space;
};
struct Lease { uint32_t item_id,expires_at; };
struct Snapshot {
    uint32_t balance,lease_count;
    uint64_t account_revision,lease_revision;
    Lease leases[kMaxLeases]; // Canonical ascending item_id, unused rows zero.
};
struct LoadRequest { Header header; };
struct AwardRequest { Header header;uint64_t clear_run_key;int32_t dungeon_index;uint32_t server_now,registration_only; };
struct ApplyRequest {
    Header header;
    Snapshot before,after;
    uint32_t before_money,after_money,source_item,add_amount,star_cost,gold_cost,server_now;
    uint64_t clear_run_key; // kProperDungeon only; stable across same clear retries.
    int32_t dungeon_index;
    uint8_t rental_item[kItemBytes]; // Exact inserted item or zero for non-insertion.
    uint8_t before_inventory[kInventoryBytes],after_inventory[kInventoryBytes];
    uint8_t before_equipment[kEquipmentBytes],after_equipment[kEquipmentBytes];
};
struct Result { Header header;uint32_t code;Snapshot snapshot; };
#pragma pack(pop)
static_assert(sizeof(Header)==48 && sizeof(Snapshot)==104,"Rental identity ABI");
static_assert(sizeof(AwardRequest)==68,"Rental proper-dungeon award ABI");
static_assert(sizeof(ApplyRequest)==44765 && sizeof(Result)==156,"Rental payload ABI");
static_assert(sizeof(ApplyRequest)+8<65536,"Rental apply requires BigStreamPool");

bool ValidHeader(const Header&,Operation);
bool ValidSnapshot(const Snapshot&);
bool ValidApply(const ApplyRequest&);
bool QueueLoad(const LoadRequest&);
bool QueueApply(const ApplyRequest&);
bool QueueFinalize(const Header&);
// A trusted clear is enqueued directly, not held until a live Load reply.
bool QueueProperAward(const Header&,int32_t dungeon_index,uint64_t clear_run_key,uint32_t server_now);
bool QueueProperAward(const AwardRequest&);
// Native DB_Q only, before reading authoritative inventory. Account pending
// may refer to a different origin character/group and is recovered there.
bool RecoverPendingForCharacter(int server_group,uint32_t charac_no);
bool LoadForCharacterDB(int server_group,uint32_t charac_no,Snapshot& out);
class Database:public DBDispatcher {
public:virtual bool dispatch(int signal,int user_idx,Stream* stream);
};
class Reply:public ISigDispatcher {
public:virtual int dispatch_sig(CUser*,char*,int);
};
}
namespace cn_rental { void OnDatabaseResult(CUser*,const cn_rental_db::Result&); }
#endif
