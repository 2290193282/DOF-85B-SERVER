#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/equipment/cn_rental_catalog.h"
#include "old_game/economy/equipment/cn_rental_protocol.h"
#include "old_data/db/event/db_cn_rental.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/appearance/pet/creature.h"
#include "old_data/PVF/data/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/config.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/log/format/log_manager.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <memory>

namespace cn_rental {
namespace {
namespace db = cn_rental_db;
namespace wire = cn_rental_protocol;
Catalog catalog;
std::map<uint32_t,uint32_t> star_amounts;
struct ClearAward {
    db::AwardRequest request; bool queued;
    std::chrono::steady_clock::time_point last_attempt;
    ClearAward():queued(false),last_attempt(std::chrono::steady_clock::now()) {
        std::memset(&request,0,sizeof(request));
    }
};
struct Session {
    CUser* owner; uint32_t unique,account,character; int group;
    bool loaded,refresh; db::Snapshot snapshot; std::deque<ClearAward> awards;
    Session():owner(0),unique(0),account(0),character(0),group(-1),loaded(false),refresh(false) {
        std::memset(&snapshot,0,sizeof(snapshot));
    }
};
struct Pending {
    db::Header header; CUser* owner; uint32_t unique,argument,group_key;
    uint64_t clear_key; int dungeon;
    InventoryMemory before_memory,after_memory; CInventory before,after;
    lottery_transaction::InventoryEffectJournal effects;
    std::unique_ptr<db::ApplyRequest> request;
    PacketBuf bag_packet,equipment_packet,response,balance_packet,snapshot_packet;
    std::vector<int> equipment_slots;
    bool bag_changed,equipment_changed,applying,finalizing,failed;
    std::chrono::steady_clock::time_point began;
    Pending():owner(0),unique(0),argument(0),group_key(0),clear_key(0),dungeon(-1),
        bag_changed(false),equipment_changed(false),applying(false),finalizing(false),failed(false),
        began(std::chrono::steady_clock::now()) { std::memset(&header,0,sizeof(header)); }
};
typedef std::map<int,std::unique_ptr<Pending> > PendingMap;
PendingMap pending;
std::map<int,Session> sessions;
std::atomic<uint32_t> sequence(1);
const uint32_t nonce=static_cast<uint32_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count()) ^
    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&sequence));
uint64_t NewTransactionToken() {
    uint32_t next=sequence.fetch_add(1); if(!next)next=sequence.fetch_add(1);
    return (uint64_t(std::time(0))<<32)|uint64_t(next*0x9e3779b9u^nonce);
}
void Trace(const char* stage,const db::Header& h,int code) {
    LogManager::logFormat(1,__FILE__,"LuckyStarRental",__LINE__,
        "[CN_RENTAL] stage=%s char=%u group=%d action=%u result=%d",stage,h.charac_no,h.server_group,h.action,code);
}
bool Identity(CUser* u,const Session& s) {
    return u&&u==s.owner&&uint32_t(u->get_unique_id())==s.unique&&
        uint32_t(u->get_acc_id())==s.account&&uint32_t(u->getCurCharacNo())==s.character&&u->GetServerGroup()==s.group;
}
bool Identity(CUser* u,const Pending& p) {
    return u&&u==p.owner&&u->GetUID()==p.header.user_idx&&uint32_t(u->get_unique_id())==p.unique&&
        uint32_t(u->get_acc_id())==p.header.account_id&&uint32_t(u->getCurCharacNo())==p.header.charac_no&&
        u->GetServerGroup()==p.header.server_group;
}
bool Ready(CUser* u) {
    return catalog.ready&&u&&u->GetUID()>=0&&u->get_unique_id()!=0&&u->get_acc_id()>0&&
        u->getCurCharacNo()>0&&u->GetServerGroup()>=0&&u->GetServerGroup()<18&&
        !u->isLocked4DataLoad()&&u->getCurCharacInvenR()&&
        (u->get_state()==3||u->get_state()==4||u->get_state()==5);
}
bool OtherOwner(CUser* u) {
    return avatar_emblem_mutation::HasPendingUser(u->GetUID())||
        increase_chance_lottery::HasPendingUser(u->GetUID())||expert_job_giveup::HasPendingUser(u)||
        raid_inventory_reward::HasPendingUser(u->GetUID());
}
void Fail(CUser* u,Pending& p) {
    p.failed=true; Trace("reload-required",p.header,17);
    if(u){(void)u->lock4DataLoad();increase_chance_lottery::InvalidateCharacterCache(u);
        u->DisConnSig(static_cast<DISCONN_SIG>(6),false,0);}
}
bool Send(CUser* u,PacketBuf& b) {
    PacketGuard p(&b); return u&&p.is_finallized()&&!p.getLastError()&&u->Send(p)!=0;
}
bool SnapshotPacket(PacketGuard& packet,const db::Snapshot& s) {
    if(!db::ValidSnapshot(s))return false;
    wire::RentalRecord rows[db::kMaxLeases];
    for(uint32_t i=0;i<s.lease_count;++i){rows[i].item_id=s.leases[i].item_id;rows[i].expires_at=s.leases[i].expires_at;}
    return wire::BuildSnapshot(packet,s.balance,rows,s.lease_count);
}
void Error(CUser* u,const db::Header& h,int error,int business=0,const db::Snapshot* state=0) {
    if(!u)return;
    PacketGuard packet;
    bool built=false;
    if(h.action==db::kUseStar)built=wire::BuildStarUseReply(packet,false,static_cast<uint8_t>(error),h.source_slot,h.item_space);
    else if(h.action==db::kRent)built=wire::BuildRentReply(packet,business!=0,business?0:static_cast<uint8_t>(error),business);
    else if(h.action==db::kBuyStars)built=wire::BuildChargeReply(packet,false,static_cast<uint8_t>(error),1,0,0);
    if(built)(void)u->Send(packet);
    // 793 alone does not refresh the native zero-lease window's cached star
    // count. 806 mode2 is the existing unsolicited balance consumer.
    if(state&&(h.action==db::kUseStar||h.action==db::kBuyStars)) {
        PacketGuard update;
        if(wire::BuildChargeReply(update,true,0,2,1,state->balance))(void)u->Send(update);
    }
}
Session& BindSession(CUser* u) {
    Session& s=sessions[u->GetUID()];
    if(!Identity(u,s)) {
        s=Session();s.owner=u;s.unique=u->get_unique_id();s.account=u->get_acc_id();
        s.character=u->getCurCharacNo();s.group=u->GetServerGroup();
    }
    return s;
}
bool Expired(const db::Snapshot& s,uint32_t now) {
    for(uint32_t i=0;i<s.lease_count;++i)if(s.leases[i].expires_at<=now)return true;
    return false;
}
int LeaseIndex(const db::Snapshot& s,uint32_t id) {
    for(uint32_t i=0;i<s.lease_count;++i)if(s.leases[i].item_id==id)return i;
    return -1;
}
int CountItem(const CInventory& inventory,uint32_t id,int* type=0,int* slot=0) {
    int count=0;
    for(int i=1;i<oldsrv::config::kMainInventoryItemCount;++i)
        if(uint32_t(inventory.GetInvenSlot(1,i).item_id_)==id){++count;if(type)*type=1;if(slot)*slot=i;}
    for(int i=11;i<=22;++i)if(uint32_t(inventory.GetInvenSlot(0,i).item_id_)==id){++count;if(type)*type=0;if(slot)*slot=i;}
    return count;
}
bool Project(CUser& u,const CInventory& inventory,uint8_t* bag,uint8_t* equipped) {
    const Inven_Item* source=inventory.GetInvenStart(1); if(!source)return false;
    Inven_Item equipment[oldsrv::config::kEquipmentTransferItemCount];
    Inven_Item items[oldsrv::config::kMainInventoryItemCount];
    for(int i=0;i<oldsrv::config::kEquipmentTransferItemCount;++i){
        const Inven_Item* item=inventory.GetEquipmentSlotR(i);if(!item)return false;equipment[i]=*item;}
    std::memcpy(items,source,sizeof(items));CInventory::RemoveKCItem(equipment,items);
    if(u.get_state()==10)CInventory::RemoveFPItem(equipment,items);
    for(int type=1;type<=2;++type){
        std::vector<InstanceRentalSystem::RentalInfo> old;
        if(u.getCurrentCharacRentalInfo(old,type)!=1)continue;
        for(size_t i=0;i<old.size();++i){int slot=0;bool worn=false;
            if(inventory.CheckExistItemInInventoryOrEquipment(old[i].item_id,slot,worn)!=1)continue;
            if(worn){if(slot<11||slot>22)return false;equipment[slot].reset();}
            else {if(slot<0||slot>=oldsrv::config::kMainInventoryItemCount)return false;items[slot].reset();}}
    }
    std::memcpy(bag,items,db::kInventoryBytes);
    std::memcpy(equipped,equipment+11,db::kEquipmentBytes);return true;
}
bool BuildChanges(CUser* u,Pending& p) {
    std::vector<int> bag;
    if(p.before.get_money()!=p.after.get_money())bag.push_back(0);
    for(int i=1;i<oldsrv::config::kMainInventoryItemCount;++i){
        const Inven_Item a=p.before.GetInvenSlot(1,i),b=p.after.GetInvenSlot(1,i);
        if(std::memcmp(&a,&b,sizeof(a)))bag.push_back(i);}
    for(int i=11;i<=22;++i){const Inven_Item a=p.before.GetInvenSlot(0,i),b=p.after.GetInvenSlot(0,i);
        if(std::memcmp(&a,&b,sizeof(a)))p.equipment_slots.push_back(i);}
    p.bag_changed=!bag.empty();p.equipment_changed=!p.equipment_slots.empty();
    p.after.set_parent(u);
    bool ok=true;
    for(int which=0;which<2&&ok;++which){
        const std::vector<int>& slots=which?p.equipment_slots:bag;if(slots.empty())continue;
        PacketGuard packet(which?&p.equipment_packet:&p.bag_packet);
        ok=packet.put_header(0,ENUM_NOTIPACKET_UPDATE_ITEM_LIST)==1&&packet.put_byte(which?3:0)==1&&
            packet.put_short(slots.size())==1;
        for(size_t i=0;i<slots.size()&&ok;++i)ok=p.after.MakeItemPacket(static_cast<INVEN_TYPE>(which?0:1),slots[i],packet)!=0;
        ok=ok&&!packet.getLastError()&&packet.finalize(true)!=0&&packet.is_finallized();
    }
    p.after.set_parent(0);return ok;
}
// Every mutation first saves dirty state to the same native FIFO, then fences
// subsequent snapshots until durable finalization. No socket or worker exists.
int Begin(CUser* u,db::Action action,int slot,uint32_t space,uint32_t argument=0,
          uint32_t group_key=0,uint64_t clear_key=0,int dungeon=-1) {
    if(!Ready(u)||pending.count(u->GetUID())||OtherOwner(u)||u->CheckInTrade())return 17;
    if((action==db::kRent||action==db::kBuyStars)&&u->get_state()!=3&&u->get_state()!=4)return 23;
    Session& session=BindSession(u);
    if((action==db::kUseStar||action==db::kRent||action==db::kBuyStars)&&!session.awards.empty())return 17;
    if(action!=db::kDisplay&&!session.loaded)return 17;
    if(action!=db::kDisplay&&action!=db::kExpire&&Expired(session.snapshot,std::time(0)))return 17;
    std::unique_ptr<Pending> p(new Pending);
    p->owner=u;p->unique=u->get_unique_id();p->argument=argument;p->group_key=group_key;p->clear_key=clear_key;p->dungeon=dungeon;
    p->header.magic=db::kMagic;p->header.version=db::kVersion;p->header.operation=db::kLoad;p->header.action=action;
    p->header.token=NewTransactionToken();p->header.user_idx=u->GetUID();p->header.server_group=u->GetServerGroup();
    p->header.account_id=u->get_acc_id();p->header.charac_no=u->getCurCharacNo();p->header.source_slot=slot;p->header.item_space=space;
    if(action!=db::kDisplay){
        if(!p->before.SetInventoryMemory(&p->before_memory)||!p->after.SetInventoryMemory(&p->after_memory)||
           !p->before.copy_transaction_state(*u->getCurCharacInvenR())||!p->after.copy_transaction_state(p->before))return 17;
        p->after.set_parent(0);
        // Proper-dungeon credit changes only the account ledger. It must
        // not persist a stale dungeon bag while native clear/drop owners run.
        if(action!=db::kProperDungeon){
            if(u->SaveInventory()!=1)return 17;
            increase_chance_lottery::InvalidateCharacterCache(u);
        }
    }
    db::LoadRequest request;request.header=p->header;
    pending.insert(std::make_pair(u->GetUID(),std::move(p)));
    if(!db::QueueLoad(request)){pending.erase(u->GetUID());return 17;}return 0;
}
int Prepare(CUser* u,Pending& p,const db::Snapshot& state,int* business) {
    if(!db::ValidSnapshot(state)||state.balance>uint32_t(catalog.limit_points))return 17;
    p.request.reset(new db::ApplyRequest());db::ApplyRequest& r=*p.request;
    r.header=p.header;r.header.operation=db::kApply;r.before=state;r.after=state;
    if(state.account_revision==UINT64_MAX)return 17;
    ++r.after.account_revision;
    const int money=p.before.get_money();if(money<0)return 17;
    r.before_money=r.after_money=money;r.server_now=std::time(0);r.dungeon_index=-1;
    if(p.header.action==db::kUseStar){
        if(p.header.item_space!=0||p.header.source_slot<1||p.header.source_slot>=oldsrv::config::kMainInventoryItemCount)return 21;
        const Inven_Item source=p.before.GetInvenSlot(1,p.header.source_slot);
        r.source_item=source.item_id_;
        if(!GetStarAmount(r.source_item,&r.add_amount)||source.item_category_!=2||source.get_add_info()<1)return 23;
        int balance=0;if(!CanAddPoints(state.balance,r.add_amount,catalog.limit_points,&balance)){*business=3;return 23;}
        r.after.balance=balance;
        if(!lottery_transaction::PreviewDeleteInventoryItem(p.after,static_cast<INVEN_TYPE>(1),p.header.source_slot,1,
            static_cast<eItemDelReason>(3),p.effects))return 17;
    }else if(p.header.action==db::kBuyStars){
        int balance=0,cost=0;
        if(p.argument>INT_MAX||!GoldChargeCost(p.argument,catalog.gold_per_point,&cost))return 23;
        if(!CanAddPoints(state.balance,p.argument,catalog.limit_points,&balance)){*business=3;return 23;}
        if(r.before_money<uint32_t(cost))return 10;
        r.add_amount=p.argument;r.gold_cost=cost;r.after.balance=balance;r.after_money-=cost;
        p.after.set_money(r.after_money);p.effects.RecordMoneySubtract(r.after_money,cost,cost,45);
    }else if(p.header.action==db::kRent){
        uint32_t expected_key=0;
        const RentalEntry* entry=catalog.FindEntry(u->get_charac_job(),u->get_charac_level(),p.argument,&expected_key);
        if(!entry||expected_key!=p.group_key)return 23;
        // Native event318 applicability is not guessed from a different
        // server event enum. Current verified catalogue prices are all zero.
        int cost=0;if(!RentalPointCost(catalog,*entry,false,&cost)||uint32_t(cost)>state.balance)return 23;
        r.source_item=p.argument;r.star_cost=cost;r.after.balance-=cost;
        if(state.lease_revision==UINT64_MAX)return 17;++r.after.lease_revision;
        const int existing=LeaseIndex(state,p.argument);int expires=0;
        if(!ResetLeaseDeadline(r.server_now,&expires))return 17;
        if(existing>=0){
            if(CountItem(p.before,p.argument)!=1)return 17;
            r.after.leases[existing].expires_at=expires;
        }else{
            if(state.lease_count>=db::kMaxLeases){*business=1;return 23;}
            // The catalogue uses dedicated IDs. Never adopt an unregistered
            // GM/permanent instance into a lease and never delete it later.
            if(CountItem(p.before,p.argument)!=0)return 23;
            Inven_Item item;(void)item.globally_unique_id_.reset();item.item_id_=p.argument;
            G_CDataManager()->get_item_list()->create_item(static_cast<ENUM_ITEM_CREATE_TYPE>(2),item,1);
            if(item.item_id_!=int(p.argument)||item.item_category_!=1||item.IsCreatureItemType()||item.isAvatarItemType())return 17;
            const int inserted=lottery_transaction::PreviewInsertInventoryItem(p.after,item,static_cast<eItemAddReason>(3),p.effects);
            if(inserted<0){*business=2;return 4;}
            const Inven_Item saved=p.after.GetInvenSlot(1,inserted);std::memcpy(r.rental_item,&saved,sizeof(saved));
            db::Lease& lease=r.after.leases[r.after.lease_count++];lease.item_id=p.argument;lease.expires_at=expires;
            std::sort(r.after.leases,r.after.leases+r.after.lease_count,
                [](const db::Lease& a,const db::Lease& b){return a.item_id<b.item_id;});
        }
    }else if(p.header.action==db::kExpire){
        if(state.lease_revision==UINT64_MAX)return 17;
        std::memset(r.after.leases,0,sizeof(r.after.leases));r.after.lease_count=0;
        bool removed=false;
        for(uint32_t i=0;i<state.lease_count;++i){
            const db::Lease& lease=state.leases[i];
            if(lease.expires_at>r.server_now){r.after.leases[r.after.lease_count++]=lease;continue;}
            int type=-1,slot=-1;
            if(!catalog.IsRentalItem(lease.item_id)||CountItem(p.after,lease.item_id,&type,&slot)!=1)return 17;
            const Inven_Item item=p.after.GetInvenSlot(type,slot);if(item.item_category_!=1)return 17;
            if(type==1){if(!lottery_transaction::PreviewDeleteInventoryItem(p.after,static_cast<INVEN_TYPE>(1),slot,1,
                    static_cast<eItemDelReason>(19),p.effects))return 17;}
            else {
                if(p.after.delete_item(static_cast<INVEN_TYPE>(0),slot,1,static_cast<eItemDelReason>(19),false)!=1)return 17;
                p.effects.RecordItemDelete(0,0,1,item,19);p.effects.RecordEventWeaponRemoved(lease.item_id);
            }
            removed=true;
        }
        if(!removed)return -1;
        ++r.after.lease_revision;
    }else if(p.header.action==db::kProperDungeon){
        if(!p.clear_key||catalog.except_dungeons.count(p.dungeon)||catalog.proper_dungeon_points<=0)return -1;
        r.add_amount=std::min(uint32_t(catalog.proper_dungeon_points),uint32_t(catalog.limit_points)-state.balance);
        if(!r.add_amount)return -1;
        r.after.balance+=r.add_amount;r.clear_run_key=p.clear_key;r.dungeon_index=p.dungeon;
    }else return 17;
    if(!Project(*u,p.before,r.before_inventory,r.before_equipment)||!Project(*u,p.after,r.after_inventory,r.after_equipment)||
       !p.effects.Prepare(*u)||!BuildChanges(u,p)||!db::ValidApply(r))return 17;
    PacketGuard snap(&p.snapshot_packet);if(!SnapshotPacket(snap,r.after))return 17;
    if(p.header.action==db::kRent){PacketGuard response(&p.response);if(!wire::BuildRentReply(response,true,0,0))return 17;}
    else if(p.header.action==db::kUseStar){PacketGuard response(&p.response);
        if(!wire::BuildStarUseReply(response,true,0,p.header.source_slot,p.header.item_space))return 17;}
    if(p.header.action==db::kUseStar||p.header.action==db::kBuyStars||p.header.action==db::kProperDungeon){
        PacketGuard balance(&p.balance_packet);
        if(!wire::BuildChargeReply(balance,true,0,p.header.action==db::kBuyStars?1:2,0,r.after.balance))return 17;}
    return 0;
}
void RemoveAward(Session& session,uint64_t key) {
    for(std::deque<ClearAward>::iterator i=session.awards.begin();i!=session.awards.end();++i)
        if(i->request.clear_run_key==key){session.awards.erase(i);return;}
}
bool Publish(CUser* u,Pending& p) {
    CInventory* inventory=u->getCurCharacInvenW();WongWork::CAvatarItemMgr replaced;
    if(!inventory||(p.header.action!=db::kProperDungeon&&
        !inventory->commit_transaction_state_reversible(p.before,p.after,replaced))){Fail(u,p);return false;}
    // Database already owns the post-image. On notification failure retain
    // the fence and reload it; do not restore a pre-image that could be saved.
    // Native CMD516 success itself subtracts one source item. Deliver it
    // before the authoritative post-image; reverse order subtracts twice in
    // the client's cache even though the durable server consumption is one.
    bool sent=p.header.action!=db::kUseStar||Send(u,p.response);
    if(sent)sent=(!p.bag_changed||Send(u,p.bag_packet))&&(!p.equipment_changed||Send(u,p.equipment_packet));
    if(sent&&p.header.action==db::kRent)sent=Send(u,p.response);
    if(sent&&(p.header.action==db::kUseStar||p.header.action==db::kBuyStars||p.header.action==db::kProperDungeon))sent=Send(u,p.balance_packet);
    if(sent)sent=Send(u,p.snapshot_packet);
    if(!sent){Fail(u,p);return false;}
    p.effects.Publish(*u);
    for(size_t i=0;i<p.equipment_slots.size();++i){
        u->character_view().enableSaveCharacView();u->send_equip(p.equipment_slots[i]);}
    if(p.header.action==db::kUseStar){
        CItem* item=G_CDataManager()->find_item(p.request->source_item);
        if(item&&item->is_stackable())u->_processContinuousItem(p.request->source_item,static_cast<CStackableItem*>(item));}
    p.finalizing=true;if(!db::QueueFinalize(p.request->header)){Fail(u,p);return false;}
    Trace("published",p.header,0);return true;
}
} // namespace

bool Initialize() {
    Catalog parsed;std::string error;
    if(!ImportCatalog(&parsed,&error)){db::Header h={};Trace("pvf-unavailable",h,17);return false;}
    CDataManager* data=G_CDataManager();CItemList* items=data?data->get_item_list():0;
    const CItemGradeList* grades=items?items->getItemGradeList():0;if(!grades)return false;
    std::map<uint32_t,uint32_t> amounts;
    for(int grade=0;grade<201;++grade)for(CItemGradeList::const_iterator i=grades[grade].begin();i!=grades[grade].end();++i){
        CItem* item=i->second;if(!item||item->is_stackable()!=1)continue;
        const CStackableItem* stack=static_cast<const CStackableItem*>(item);
        if(!stack->verifyStackableAction(static_cast<StackableAction::Type>(103)))continue;
        const std::vector<int>& values=stack->action_values();
        if(values.size()!=1||values[0]<=0||values[0]>parsed.limit_points)return false;
        amounts[i->first]=values[0];
    }
    if(amounts.empty())return false;
    for(std::map<uint32_t,Group>::const_iterator g=parsed.groups.begin();g!=parsed.groups.end();++g)
        for(size_t p=0;p<g->second.packages.size();++p)for(size_t e=0;e<g->second.packages[p].size();++e){
            CItem* item=items->find_item(g->second.packages[p][e].item_id);
            if(!item||item->is_stackable()||item->vtable_->is_avatar_item(item)||item->vtable_->is_creature_item(item))return false;
        }
    catalog=parsed;star_amounts.swap(amounts);db::Header h={};Trace("pvf-ready",h,star_amounts.size());return true;
}
const Catalog* GetCatalog(){return catalog.ready?&catalog:0;}
bool GetStarAmount(uint32_t id,uint32_t* amount){
    std::map<uint32_t,uint32_t>::const_iterator i=star_amounts.find(id);
    if(!catalog.ready||!amount||i==star_amounts.end())return false;*amount=i->second;return true;
}
bool IsRentalItem(int id){return catalog.ready&&catalog.IsRentalItem(id);}
bool ForbidsEquipmentEffect(int id){return catalog.ready&&catalog.ForbidsEquipmentEffect(id);}
bool HasRegisteredLease(CUser* u,uint32_t id){
    if(!u)return false;std::map<int,Session>::const_iterator i=sessions.find(u->GetUID());
    return i!=sessions.end()&&Identity(u,i->second)&&i->second.loaded&&LeaseIndex(i->second.snapshot,id)>=0;
}
bool HasPendingUser(int uid){return pending.count(uid)!=0;}
void ClearLiveSidecar(CUser* u){if(!u)return;
    PendingMap::iterator p=pending.find(u->GetUID());if(p!=pending.end()&&p->second->owner==u)pending.erase(p);
    std::map<int,Session>::iterator s=sessions.find(u->GetUID());if(s!=sessions.end()&&s->second.owner==u)sessions.erase(s);
}
void LoadState(CUser* u){if(!Ready(u))return;
    BindSession(u); // Other login owners may be pending; the existing tick retries.
    (void)Begin(u,db::kDisplay,-1,0);
}
int UseStar(CUser* u,int slot,uint8_t space){return Begin(u,db::kUseStar,slot,space);}
uint64_t NewClearRunKey(){return NewTransactionToken();}
void OnProperDungeonClear(CUser* u,int dungeon,uint64_t key){
    if(!catalog.ready||!u||!key||dungeon<0||catalog.except_dungeons.count(dungeon)||catalog.proper_dungeon_points<=0)return;
    Session& s=BindSession(u);
    for(size_t i=0;i<s.awards.size();++i)if(s.awards[i].request.clear_run_key==key)return;
    ClearAward a;
    a.request.header.magic=db::kMagic;a.request.header.version=db::kVersion;
    a.request.header.operation=db::kAward;a.request.header.action=db::kProperDungeon;
    a.request.header.token=NewTransactionToken();a.request.header.user_idx=u->GetUID();
    a.request.header.server_group=s.group;a.request.header.account_id=s.account;
    a.request.header.charac_no=s.character;a.request.header.source_slot=-1;
    a.request.clear_run_key=key;a.request.dungeon_index=dungeon;a.request.server_now=std::time(0);
    a.request.registration_only=HasPendingUser(u->GetUID())||OtherOwner(u)?1:0;
    s.awards.push_back(a);
    // The full immutable clear identity is queued now, not after a live-user
    // Load callback. DB_Q can persist it even if this character logs out.
    s.awards.back().queued=db::QueueProperAward(s.awards.back().request);
    if(!s.awards.back().queued)Trace("clear-queue-retry",a.request.header,17);
}
void Tick(){
    CGameManager* manager=G_CGameManager();if(!manager||!catalog.ready)return;
    const std::chrono::steady_clock::time_point now=std::chrono::steady_clock::now();
    for(PendingMap::iterator i=pending.begin();i!=pending.end();++i){Pending& p=*i->second;
        if(p.failed||now-p.began>=std::chrono::seconds(30)){
            CUser* u=manager->getUser(p.header.user_idx,0);if(Identity(u,p))Fail(u,p);}}
    // Iterate known selections only, no world scan or per-client worker.
    for(std::map<int,Session>::iterator i=sessions.begin();i!=sessions.end();){
        CUser* u=manager->getUser(i->first,0);Session& s=i->second;
        if(!Identity(u,s)){sessions.erase(i++);continue;}
        ++i;
        if(!s.awards.empty()) {
            ClearAward& a=s.awards.front();
            if(!a.queued||now-a.last_attempt>=std::chrono::seconds(2)){
                // A mutation's Load->Apply window has not yet installed its
                // DB pending token. Register the clear durably, but defer
                // balance/revision changes until that live owner finishes.
                a.request.registration_only=HasPendingUser(u->GetUID())||OtherOwner(u)?1:0;
                a.last_attempt=now;a.queued=db::QueueProperAward(a.request);
            }
        }
        if(!Ready(u)||HasPendingUser(u->GetUID())||OtherOwner(u)||u->CheckInTrade())continue;
        if(!s.loaded||s.refresh){(void)Begin(u,db::kDisplay,-1,0);continue;}
        if(Expired(s.snapshot,std::time(0))){(void)Begin(u,db::kExpire,-1,0);continue;}
    }
}
void OnDatabaseResult(CUser*,const db::Result& result){
    if(result.header.operation==db::kAward){
        std::map<int,Session>::iterator found=sessions.find(result.header.user_idx);
        if(found==sessions.end())return;
        Session& s=found->second;CGameManager* manager=G_CGameManager();
        CUser* u=manager?manager->getUser(result.header.user_idx,0):0;
        if(!Identity(u,s))return;
        std::deque<ClearAward>::iterator award=s.awards.begin();
        for(;award!=s.awards.end();++award)
            if(!std::memcmp(&award->request.header,&result.header,sizeof(result.header)))break;
        if(award==s.awards.end())return;
        if(result.code!=db::kSuccess){
            // Busy means already durably registered; an identical retry or
            // login Load drains it after the account's active mutation ends.
            award->queued=false;Trace("clear-deferred",result.header,result.code);return;
        }
        s.awards.erase(award);
        if(!db::ValidSnapshot(result.snapshot)){s.refresh=true;return;}
        if(!Ready(u)||HasPendingUser(u->GetUID())||OtherOwner(u)){s.refresh=true;return;}
        PacketGuard balance,snapshot;
        if(!wire::BuildChargeReply(balance,true,0,2,0,result.snapshot.balance)||
           !SnapshotPacket(snapshot,result.snapshot)||!u->Send(balance)||!u->Send(snapshot)){
            s.refresh=true;return;
        }
        s.snapshot=result.snapshot;s.loaded=true;s.refresh=false;return;
    }
    PendingMap::iterator found=pending.find(result.header.user_idx);if(found==pending.end())return;
    Pending& p=*found->second;if(p.failed)return;
    db::Header expected=p.header;expected.operation=p.finalizing?db::kFinalize:p.applying?db::kApply:db::kLoad;
    if(std::memcmp(&expected,&result.header,sizeof(expected)))return;
    CGameManager* manager=G_CGameManager();CUser* u=manager?manager->getUser(p.header.user_idx,0):0;
    if(!Identity(u,p)){pending.erase(found);return;}
    if(!Ready(u)){Fail(u,p);return;}
    if(result.code!=db::kSuccess){
        Trace("db-result",p.header,result.code);
        // This code is returned only before any receipt/domain write, after
        // another account operation changed the loaded revision. Reject the
        // untouched request normally; do not disconnect a healthy character.
        if(p.applying&&!p.finalizing&&result.code==db::kStaleSnapshot&&db::ValidSnapshot(result.snapshot)){
            Session& state=BindSession(u);state.snapshot=result.snapshot;state.loaded=true;state.refresh=true;
            Error(u,p.header,17);pending.erase(found);return;
        }
        if(p.applying||p.finalizing||result.code==db::kRecoveryPending||result.code==db::kConflict)Fail(u,p);
        else {Error(u,p.header,17);pending.erase(found);}return;
    }
    if(!db::ValidSnapshot(result.snapshot)){Fail(u,p);return;}
    Session& s=BindSession(u);
    if(p.header.action==db::kDisplay){
        PacketGuard snapshot;
        if(s.loaded&&(s.refresh||s.snapshot.balance!=result.snapshot.balance)){PacketGuard balance;
            if(!wire::BuildChargeReply(balance,true,0,2,0,result.snapshot.balance)||!u->Send(balance)){Fail(u,p);return;}}
        if(!SnapshotPacket(snapshot,result.snapshot)||!u->Send(snapshot)){Fail(u,p);return;}
        s.loaded=true;s.refresh=false;s.snapshot=result.snapshot;pending.erase(found);return;
    }
    if(!p.applying){
        s.loaded=true;s.snapshot=result.snapshot;
        int business=0;const int error=Prepare(u,p,result.snapshot,&business);
        if(error){
            if(error>0)Error(u,p.header,error,business,
                business==3?&result.snapshot:0);
            if(p.header.action==db::kProperDungeon)RemoveAward(s,p.clear_key);
            if(p.header.action==db::kExpire&&error>0){Fail(u,p);return;}
            pending.erase(found);return;
        }
        p.applying=true;
        if(!db::QueueApply(*p.request)){Error(u,p.header,17);pending.erase(found);}return;
    }
    if(!p.request||std::memcmp(&p.request->after,&result.snapshot,sizeof(result.snapshot))){Fail(u,p);return;}
    if(!p.finalizing){(void)Publish(u,p);return;}
    s.snapshot=result.snapshot;s.loaded=true;
    if(p.header.action==db::kProperDungeon)RemoveAward(s,p.clear_key);
    Trace("finalized",p.header,0);pending.erase(found);
}
int RentDispatcher::dispatch_sig(CUser* u,PacketBuf& packet){
    wire::RentRequest request;if(!wire::ReadRentRequest(packet,&request))return 0;
    const int error=Begin(u,db::kRent,-1,0,request.item_id,request.group_key);
    if(error){db::Header h={};h.action=db::kRent;Error(u,h,error);}return 0;
}
int RentDispatcher::read(PacketBuf&,MSG_BASE&){return 0;}
int RentDispatcher::process(CUser*,MSG_BASE&,ParamBase&){return 0;}
int ChargeDispatcher::dispatch_sig(CUser* u,PacketBuf& packet){
    wire::ChargeRequest request;if(!wire::ReadChargeRequest(packet,&request))return 0;
    const int error=Begin(u,db::kBuyStars,-1,0,request.count);
    if(error){db::Header h={};h.action=db::kBuyStars;Error(u,h,error);}return 0;
}
int ChargeDispatcher::read(PacketBuf&,MSG_BASE&){return 0;}
int ChargeDispatcher::process(CUser*,MSG_BASE&,ParamBase&){return 0;}
} // namespace cn_rental
