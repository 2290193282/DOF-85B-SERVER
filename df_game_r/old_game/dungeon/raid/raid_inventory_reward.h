#ifndef OLDSRV_RAID_INVENTORY_REWARD_H_
#define OLDSRV_RAID_INVENTORY_REWARD_H_
#include "old_game/dungeon/raid/raid_phase_reward_delivery.h"
#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "common/config.h"
class CUser;
namespace raid_inventory_reward {
typedef raid_phase_reward_delivery::Message Plan;
enum { kInnerCode=39, kMagic=0x52424731, kReserve=1, kApply=2,
       kFinalize=3, kRecover=4, kOk=0, kConflict=1, kDatabase=2,
       kInventoryBytes=oldsrv::config::kMainInventoryItemCount*61 };
#pragma pack(push,1)
struct Request {
    uint32_t magic, operation;
    uint64_t attempt;
    Plan plan;
    uint32_t mail_mask, before_money, after_money;
    uint8_t before_inventory[kInventoryBytes], after_inventory[kInventoryBytes];
};
struct Reply {
    uint32_t magic, operation, result, state, mail_mask;
    uint64_t attempt;
    Plan plan;
};
#pragma pack(pop)
static_assert(sizeof(Request)==43288 && sizeof(Reply)==344,
              "Raid bag reward pointer-free queue ABI drift");
static_assert(sizeof(Request)+16<65536,"Raid reward requires BigStreamPool");
bool QueuePlan(const Plan& plan);
bool QueueRequest(const Request& request);
bool RecoverForUser(CUser* user);
bool RecoverBeforeInventory(int group,uint32_t character);
bool HasPendingUser(int user_idx);
void ClearLiveSidecar(CUser* user);
void Tick();
void OnReply(const Reply& reply);
class Database : public TaiwanInterfaceDBDispatcher {
public:
    Database();
    virtual int dispatch(int signal,int user_idx,Stream* stream);
};
class Inter : public TaiwanInterfaceInterDispatcher {
public:
    Inter();
    virtual int dispatch_sig(CUser* user,char* payload,int size);
};
}
#endif
