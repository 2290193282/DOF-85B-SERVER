#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "common/config.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/dungeon/raid/raid_phase_result_service.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/appearance/pet/creature.h"
#include "old_data/PVF/data/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/log/format/log_manager.h"
#include <chrono>
#include <climits>
#include <cstring>
#include <map>
#include <memory>

namespace raid_inventory_reward {
namespace {
struct GrantKey {
    int group;uint32_t account,character,token[4];unsigned phase;
    explicit GrantKey(const Plan& p):group(p.server_group),account(p.account_id),character(p.charac_no),phase(p.phase){std::memcpy(token,p.grant_token,16);}
    bool operator<(const GrantKey& b)const{
        if(group!=b.group)return group<b.group;if(account!=b.account)return account<b.account;
        if(character!=b.character)return character<b.character;
        for(unsigned i=0;i<4;++i)if(token[i]!=b.token[i])return token[i]<b.token[i];return phase<b.phase;
    }
};
struct Pending {
    InventoryMemory before_memory,after_memory;
    CInventory before,after;
    lottery_transaction::InventoryEffectJournal effects;
    std::unique_ptr<Request> request;
    PacketBuf notification;
    CUser* owner;int uid;unsigned session;bool finalizing,failed;
    std::chrono::steady_clock::time_point began;
    Pending():request(new Request()),owner(0),uid(-1),session(0),finalizing(false),failed(false),began(std::chrono::steady_clock::now()){}
};
std::map<GrantKey,Plan> ready;
std::map<int,std::unique_ptr<Pending> > pending;
uint64_t NewAttempt(){
    static const uint64_t nonce=static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    static uint64_t sequence=0;
    uint64_t result=nonce+(++sequence);if(!result)result=nonce+(++sequence);return result;
}
CUser* Resolve(const Plan& p){GameWorld* w=G_GameWorld();CUser* u=w?w->find_user_from_world_byaccid(p.account_id):0;return u&&u->getCurCharacNo()==static_cast<int>(p.charac_no)&&u->GetServerGroup()==p.server_group?u:0;}
bool SamePlan(const Plan& a,const Plan& b){return a.account_id==b.account_id&&a.charac_no==b.charac_no&&a.server_group==b.server_group&&a.phase==b.phase&&a.entry_count==b.entry_count&&
    !std::memcmp(a.grant_token,b.grant_token,16)&&!std::memcmp(a.entries,b.entries,sizeof(a.entries));}
bool Identity(CUser* u,const Pending& p){return u&&u==p.owner&&u->GetUID()==p.uid&&static_cast<unsigned>(u->get_unique_id())==p.session;}
void Fail(CUser* u,Pending& p){p.failed=true;if(u){(void)u->lock4DataLoad();increase_chance_lottery::InvalidateCharacterCache(u);u->DisConnSig(static_cast<DISCONN_SIG>(6),false,0);}}
bool Ready(CUser* u){return u&&(u->get_state()==3||u->get_state()==4)&&!u->isLocked4DataLoad()&&u->GetUID()>=0&&u->get_unique_id()!=0&&u->getCurCharacInvenR();}
bool Project(CUser& user,const CInventory& snapshot,uint8_t (&bytes)[kInventoryBytes]){
    const Inven_Item* source=snapshot.GetInvenStart(1);if(!source)return false;
    Inven_Item equipment[oldsrv::config::kEquipmentTransferItemCount],items[oldsrv::config::kMainInventoryItemCount];
    for(int i=0;i<oldsrv::config::kEquipmentTransferItemCount;++i){const Inven_Item* item=snapshot.GetEquipmentSlotR(i);if(!item)return false;equipment[i]=*item;}
    std::memcpy(items,source,sizeof(items));CInventory::RemoveKCItem(equipment,items);
    if(user.get_state()==10)CInventory::RemoveFPItem(equipment,items);
    for(int type=1;type<=2;++type){std::vector<InstanceRentalSystem::RentalInfo> rentals;
        if(user.getCurrentCharacRentalInfo(rentals,type)!=1)continue;
        for(size_t i=0;i<rentals.size();++i){int slot=0;bool equipped=false;
            if(snapshot.CheckExistItemInInventoryOrEquipment(rentals[i].item_id,slot,equipped)!=1||equipped)continue;
            if(slot<0||slot>=oldsrv::config::kMainInventoryItemCount)return false;items[slot].reset();}}
    std::memcpy(bytes,items,sizeof(items));return true;
}


bool Prepare(CUser& u, const Plan& plan, Pending& p) {
  if (!carry_gold::CanMutateWallet(&u))
    return false;
  if (!p.before.SetInventoryMemory(&p.before_memory) ||
      !p.after.SetInventoryMemory(&p.after_memory) ||
      !p.before.copy_transaction_state(*u.getCurCharacInvenR()) ||
      !p.after.copy_transaction_state(p.before))
    return false;
  p.after.set_parent(0);
  Request& r = *p.request;
  r.magic = kMagic;
  r.operation = kApply;
  r.attempt = NewAttempt();
  r.plan = plan;
  r.plan.reply_user_idx = u.GetUID();
  const int initial = p.before.get_money();
  if (initial < 0)
    return false;
  r.before_money = r.after_money = initial;
  const int cap = carry_gold::LimitForUser(
      &u, G_CDataManager()->GetMoneyLimitPerLevel(u.get_charac_level() - 1, u.get_acc_name()));
  for (unsigned i = 0; i < plan.entry_count; ++i) {
    const raid_phase_reward_delivery::Entry& e = plan.entries[i];
    if (e.gold && (cap < 0 || r.after_money > static_cast<unsigned>(cap) ||
                   e.gold > static_cast<unsigned>(cap) - r.after_money)) {
      r.mail_mask |= 1u << i;
      continue;
    }
    if (e.item.item_id_) {
      // Each preview is detached. A failed insertion cannot consume
      // free slots or partially modify a stack before mail fallback.
      InventoryMemory memory;
      CInventory trial;
      lottery_transaction::InventoryEffectJournal effects;
      if (!trial.SetInventoryMemory(&memory) || !trial.copy_transaction_state(p.after))
        return false;
      trial.set_parent(0);
      const int slot = lottery_transaction::PreviewInsertInventoryItem(
          trial, e.item, static_cast<eItemAddReason>(3), effects);
      if (slot < 0) {
        r.mail_mask |= 1u << i;
        continue;
      }
      if (!p.after.copy_transaction_state(trial))
        return false;
      p.after.set_parent(0);
      p.effects.Append(effects);
    }
    if (e.gold) {
      r.after_money += e.gold;
      p.after.set_money(r.after_money);
      p.effects.RecordMoneyAdd(r.after_money, e.gold, 14);
    }
  }
  if (!Project(u, p.before, r.before_inventory) || !Project(u, p.after, r.after_inventory) ||
      !p.effects.Prepare(u))
    return false;
  std::vector<int> slots;
  if (r.before_money != r.after_money)
    slots.push_back(0);
  for (int i = 3; i < oldsrv::config::kMainInventoryItemCount; ++i) {
    const Inven_Item before_item = p.before.GetInvenSlot(1, i);
    const Inven_Item after_item = p.after.GetInvenSlot(1, i);
    if (std::memcmp(&before_item, &after_item, sizeof(Inven_Item)))
      slots.push_back(i);
  }
  PacketGuard packet(&p.notification);
  if (packet.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST) != 1 || packet.put_byte(0) != 1 ||
      packet.put_short(static_cast<int>(slots.size())) != 1)
    return false;
  // Serialization reads owner-dependent Chronicle/PvP metadata. Bind only
  // for this read-only projection; detached insertion above had no owner.
  p.after.set_parent(&u);
  bool serialized = true;
  for (size_t i = 0; i < slots.size(); ++i)
    if (!p.after.MakeItemPacket(static_cast<INVEN_TYPE>(1), slots[i], packet)) {
      serialized = false;
      break;
    }
  p.after.set_parent(0);
  if (!serialized)
    return false;
  return !packet.getLastError() && packet.finalize(true) != 0;
}


bool Begin(CUser* u,const Plan& plan){
    if(!Ready(u)||pending.count(u->GetUID())||avatar_emblem_mutation::HasPendingUser(u->GetUID())||
       increase_chance_lottery::HasPendingUser(u->GetUID())||expert_job_giveup::HasPendingUser(u))return false;
    std::unique_ptr<Pending> p(new Pending);if(!Prepare(*u,plan,*p))return false;
    p->owner=u;p->uid=u->GetUID();p->session=static_cast<unsigned>(u->get_unique_id());
    // FIFO native save before our fenced DB_Q apply: preserve all dirty items
    // accumulated during this raid, not just the older database image.
    if(u->SaveInventory()!=1)return false;increase_chance_lottery::InvalidateCharacterCache(u);
    const int uid=u->GetUID();pending.insert(std::make_pair(uid,std::move(p)));
    if(!QueueRequest(*pending[uid]->request)){pending.erase(uid);return false;}
    return true;
}
void Delivered(Plan p,unsigned mail_mask){
    p.operation=raid_phase_reward_delivery::kOperationDeliver;p.result=raid_phase_reward_delivery::kResultSuccess;
    p.delivered_mask=static_cast<uint8_t>((1u<<p.entry_count)-1);p.reserved[2]=static_cast<uint8_t>(mail_mask);
    raid::OnPhaseRewardDelivery(0,p);ready.erase(GrantKey(p));
}
}
bool HasPendingUser(int uid){return pending.count(uid)!=0;}
void ClearLiveSidecar(CUser* user){if(!user)return;std::map<int,std::unique_ptr<Pending> >::iterator p=pending.find(user->GetUID());
    if(p!=pending.end()&&p->second->owner==user){(void)user->lock4DataLoad();increase_chance_lottery::InvalidateCharacterCache(user);pending.erase(p);}}
bool RecoverForUser(CUser* u){if(!u||u->get_acc_id()<=0||u->getCurCharacNo()<=0)return false;
    std::unique_ptr<Request> r(new Request());r->magic=kMagic;r->operation=kRecover;r->plan.account_id=u->get_acc_id();
    r->plan.charac_no=u->getCurCharacNo();r->plan.server_group=u->GetServerGroup();r->plan.reply_user_idx=u->GetUID();r->plan.reserved[0]=1;return QueueRequest(*r);}
void Tick(){
    const std::chrono::steady_clock::time_point now=std::chrono::steady_clock::now();
    for(std::map<int,std::unique_ptr<Pending> >::iterator p=pending.begin();p!=pending.end();++p)
        if(p->second->failed||now-p->second->began>=std::chrono::seconds(30)){
            CUser* u=Resolve(p->second->request->plan);if(Identity(u,*p->second))Fail(u,*p->second);}
    for(std::map<GrantKey,Plan>::iterator i=ready.begin();i!=ready.end();){
        CUser* u=Resolve(i->second);if(!u){ready.erase(i++);continue;}
        if(Begin(u,i->second))ready.erase(i++);else ++i;
    }
}
void OnReply(const Reply& reply){
    CUser* u=Resolve(reply.plan);
    if(reply.operation==kReserve){
        if(reply.result!=kOk)return;
        raid::OnPhaseRewardReserved(reply.plan);
        if(reply.state==3){Delivered(reply.plan,reply.mail_mask);return;}
        if(!u)return; // durable state0 is retried by next login, not sent by mail
        if(reply.plan.reply_user_idx!=u->GetUID())return; // stale prior transport
        if(pending.count(u->GetUID()))return;
        if(reply.state!=0){(void)u->lock4DataLoad();u->DisConnSig(static_cast<DISCONN_SIG>(6),false,0);return;}
        ready.insert(std::make_pair(GrantKey(reply.plan),reply.plan));Tick();return;
    }
    if(!u)return;
    std::map<int,std::unique_ptr<Pending> >::iterator found=pending.find(u->GetUID());
    if(found==pending.end())return;Pending& p=*found->second;
    if(!Identity(u,p)||!SamePlan(p.request->plan,reply.plan)||p.failed||
       reply.attempt!=p.request->attempt||reply.plan.reply_user_idx!=p.uid)return;
    if(reply.operation!=(p.finalizing?kFinalize:kApply))return;
    if(reply.result!=kOk||!Ready(u)){Fail(u,p);return;}
    if(p.finalizing){if(reply.state!=3){Fail(u,p);return;}Delivered(reply.plan,reply.mail_mask);pending.erase(found);return;}
    if(reply.state==3){Delivered(reply.plan,reply.mail_mask);pending.erase(found);return;}
    if(reply.state!=2||reply.mail_mask!=p.request->mail_mask){Fail(u,p);return;}
    CInventory* live=u->getCurCharacInvenW();WongWork::CAvatarItemMgr replaced;
    if(!live||!live->commit_transaction_state_reversible(p.before,p.after,replaced)){Fail(u,p);return;}
    PacketGuard notification(&p.notification);
    if(!u->Send(notification)){(void)live->rollback_transaction_state(p.after,p.before,replaced);Fail(u,p);return;}
    p.effects.Publish(*u);p.finalizing=true;p.request->operation=kFinalize;
    if(!QueueRequest(*p.request))Fail(u,p);
    LogManager::logFormat(1,__FILE__,"RaidBagReward",0,"[RAID_BAG_REWARD] char=%u phase=%u mail_mask=%u inventory_published=1",reply.plan.charac_no,unsigned(reply.plan.phase),reply.mail_mask);
}
}
