#include "old_game/appearance/fashion/name_tag_runtime.h"
#include "old_game/appearance/fashion/premium_name_tag_notification_protocol.h"
#include "old_data/db/character/db_name_tag.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/ipg_runtime.h"
#include "common/manager/system_time.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include <cstring>
#include <map>
#include <memory>

namespace name_tag {
namespace {
struct Session {
    Session() : account(0), character(0), generation(0), uid(-1), group(0),
                loaded(false), purchasing(false), last_load(0), state() {}
    uint32_t account, character, generation;
    int uid, group;
    bool loaded, purchasing;
    uint32_t last_load;
    name_tag_policy::State state;
};
struct Pending {
    ItemVendingMachine* machine;
    CUser* user;
    Session identity;
    WongWork::IPG::SIPGData request, response;
    stCeraShopIPGRequest_t record;
    int callback_price;
    uint32_t token;
    std::shared_ptr<CStreamGuard> continuation;
};
Mutex g_mutex;
std::map<CUser*, Session> g_sessions;
// Pool-backed continuation guards must not destruct after GlobalData has
// already torn down StreamPool. Normal DB replies erase each entry promptly;
// retain the registry itself for process lifetime, as other pooled owners do.
std::map<uint32_t,std::shared_ptr<Pending> >& g_pending =
    *new std::map<uint32_t,std::shared_ptr<Pending> >();
uint32_t g_token=1;
// Reentry is possible only while the validated DB reply owns this stack.
// It cannot be selected by a client packet or a stale pooled user pointer.
__thread const Pending* g_resuming=0;

uint32_t NextToken() {
    uint32_t t=g_token++;
    if (!t) t=g_token++;
    return t;
}
bool Current(CUser* user,const Session& session) {
    return user && user->get_state()>2 && user->getCurCharacR() &&
        session.uid==user->GetUID() &&
        session.account==static_cast<uint32_t>(user->get_acc_id()) &&
        session.character==static_cast<uint32_t>(user->getCurCharacNo()) &&
        session.group==user->GetServerGroup();
}
int ResponseGroup(const stCeraShopIPGRequest_t& record) {
    const CCeraShopGoods* goods=G_CDataManager()->FindGoods(record.goods_no);
    return goods && goods->GetSubGroupIndex()>=0
               ? goods->GetSubGroupIndex() : record.group_index;
}
void Reject(ItemVendingMachine* machine,CUser* user,
            WongWork::IPG::SIPGData* request,WongWork::IPG::SIPGData* response,
            const stCeraShopIPGRequest_t& record) {
    if (GlobalData::s_pIPGHelper && request && response)
        GlobalData::s_pIPGHelper->IPGOutputCancel(request,response);
    if (user && machine) machine->RejectNameTagPurchase(
        user,record.goods_no,ResponseGroup(record),record.item_order,record.item_count);
}
void ReplaySuccess(CUser* user,const stCeraShopIPGRequest_t& record) {
    PacketGuard p;
    if (p.put_header(1,ENUM_CMDPACKET_BUY_CERASHOP_ITEM)!=1 ||
        p.put_byte(1)!=1 || p.put_byte(0)!=1 ||
        p.put_int(ResponseGroup(record))!=1 || p.put_int(record.goods_no)!=1 ||
        p.put_int(record.item_order)!=1 || p.put_int(record.item_count)!=1 ||
        p.put_int(-1)!=1 || p.put_short(0)!=1 ||
        p.finalize(true)==0 || !p.is_finallized() || p.getLastError()) return;
    user->Send(p);
    user->SendCashData(false);
}
}  // namespace

bool IsNameTag(uint32_t item_id) {
    CItem* item=G_CDataManager() ? G_CDataManager()->find_item(item_id) : 0;
    return item && !item->is_stackable() && item->vtable_ &&
        item->vtable_->get_item_type(item)==oldsrv::config::kEquipmentTypeNameTag;
}

void BeginSession(CUser* user) {
    if (!user || !user->getCurCharacR() || user->get_state()<=2) return;
    name_tag_db::Message message={};
    message.account_id=user->get_acc_id();message.charac_no=user->getCurCharacNo();
    message.server_group=user->GetServerGroup();message.operation=name_tag_db::kLoad;
    {
        MutexGuard lock(&g_mutex);
        Session session;
        session.account=message.account_id;session.character=message.charac_no;
        session.uid=user->GetUID();session.group=message.server_group;
        session.generation=NextToken();message.token=session.generation;
        session.last_load=GlobalData::s_systemTime_.getCurSec();
        g_sessions[user]=session;
    }
    if (!name_tag_db::DB_NameTag::Queue(user->GetUID(),message)) {
        cMyTrace trace("NameTag::BeginSession",0,0);
        trace("load enqueue failed charac=%u group=%d",message.charac_no,message.server_group);
    }
}

name_tag_policy::State Snapshot(CUser* user) {
    MutexGuard lock(&g_mutex);
    std::map<CUser*,Session>::const_iterator it=g_sessions.find(user);
    if (it==g_sessions.end() || !it->second.loaded || !Current(user,it->second))
        return name_tag_policy::State();
    return name_tag_policy::Active(it->second.state,GlobalData::s_systemTime_.getCurSec());
}

bool CanPurchase(CUser* user,const CCeraShopGoods* goods) {
    if (!user || !goods || !IsNameTag(goods->GetItemIdx()) ||
        goods->GetStackCount()!=1 || goods->GetExpiryDate()<=0 ||
        goods->GetExpiryDate()>3650) {
        cMyTrace trace("NameTag::CanPurchase",0,0);
        trace("reject catalog item=%d count=%d days=%d",goods?goods->GetItemIdx():0,
              goods?goods->GetStackCount():0,goods?goods->GetExpiryDate():0);
        return false;
    }
    bool retry=false, allowed=false;
    const char* reason="expiry_range";
    const uint32_t now=GlobalData::s_systemTime_.getCurSec();
    {
        MutexGuard lock(&g_mutex);
        std::map<CUser*,Session>::const_iterator it=g_sessions.find(user);
        if (it==g_sessions.end() || !Current(user,it->second)) {
            retry=true;reason="session_missing";
        } else if (it->second.purchasing) {
            reason="purchase_pending";
        } else if (!it->second.loaded) {
            // A failed startup DB load must recover after an additive schema
            // migration. Requeue without billing; generation fences stale replies.
            retry=now>=it->second.last_load && now-it->second.last_load>=5u;
            reason="state_not_loaded";
        } else {
            name_tag_policy::State next;
            allowed=name_tag_policy::Project(it->second.state,goods->GetItemIdx(),
                goods->GetExpiryDate(),now,next);
        }
    }
    if (retry) BeginSession(user);
    if (!allowed) {
        cMyTrace trace("NameTag::CanPurchase",0,0);
        trace("reject charac=%d item=%d days=%d reason=%s reload=%d",
              user->getCurCharacNo(),goods->GetItemIdx(),goods->GetExpiryDate(),reason,retry?1:0);
    }
    return allowed;
}

PurchaseFlow InterceptPurchase(ItemVendingMachine* machine,CUser* user,
    WongWork::IPG::SIPGData* request,WongWork::IPG::SIPGData* response,
    const stCeraShopIPGRequest_t& record,int callback_price) {
    if (!IsNameTag(record.item_index)) return kNotOwned;
    if (g_resuming && g_resuming->machine==machine && g_resuming->user==user &&
        std::memcmp(&g_resuming->record,&record,sizeof(record))==0 &&
        Current(user,g_resuming->identity)) return kCommitted;
    if (request) {
        MutexGuard lock(&g_mutex);
        for (std::map<uint32_t,std::shared_ptr<Pending> >::const_iterator it=g_pending.begin();
             it!=g_pending.end(); ++it) {
            const Pending& p=*it->second;
            if (p.user==user && p.record.goods_no==record.goods_no &&
                p.record.item_index==record.item_index &&
                std::memcmp(p.request.wire.output.order_id,request->wire.output.order_id,
                            sizeof(request->wire.output.order_id))==0)
                return kDeferred;
        }
    }
    CCeraShopGoods* goods=G_CDataManager()->FindGoods(record.goods_no);
    if (!machine || !request || !response || record.gift || record.buy_type!=0 ||
        record.item_count!=1 || record.item_order!=1 ||
        !CanPurchase(user,goods)) {
        Reject(machine,user,request,response,record);return kDeferred;
    }
    const size_t order_len=strnlen(request->wire.output.order_id,
                                   sizeof(request->wire.output.order_id));
    if (!order_len || order_len>=sizeof(request->wire.output.order_id)) {
        Reject(machine,user,request,response,record);return kDeferred;
    }
    std::shared_ptr<Pending> pending(new Pending());
    pending->machine=machine;pending->user=user;pending->request=*request;
    pending->response=*response;pending->request.callback_stream=0;
    pending->response.callback_stream=0;pending->record=record;
    pending->callback_price=callback_price;
    Stream* continuation=GlobalData::stream_pool()->Acquire(__FILE__,__LINE__);
    if (!continuation) {
        Reject(machine,user,request,response,record);return kDeferred;
    }
    pending->continuation.reset(new CStreamGuard(continuation,true));
    if (continuation->put_binary(&pending->record,sizeof(pending->record))!=1) {
        Reject(machine,user,request,response,record);return kDeferred;
    }
    *pending->continuation->Get() << callback_price;
    name_tag_db::Message message={};
    {
        MutexGuard lock(&g_mutex);
        Session& session=g_sessions[user];
        pending->identity=session;pending->token=NextToken();
        session.purchasing=true;g_pending[pending->token]=pending;
    }
    message.account_id=pending->identity.account;message.charac_no=pending->identity.character;
    message.server_group=pending->identity.group;message.token=pending->token;
    message.operation=name_tag_db::kPurchase;message.item_id=record.item_index;
    message.days=goods->GetExpiryDate();
    std::memcpy(message.order_id,request->wire.output.order_id,order_len);
    if (!name_tag_db::DB_NameTag::Queue(user->GetUID(),message)) {
        { MutexGuard lock(&g_mutex);g_pending.erase(pending->token);
          g_sessions[user].purchasing=false; }
        Reject(machine,user,request,response,record);
    }
    return kDeferred;
}

void Publish(CUser* user,bool purchase_notice) {
    if (!user || !user->getCurCharacR() || user->get_state()<=2) return;
    const name_tag_policy::State state=Snapshot(user);
    PacketGuard own;
    if (own.put_header(0,ENUM_NOTIPACKET_USERINFO)==1 && own.put_byte(1)==1 &&
        user->make_basic_info(own,1)==1 && own.finalize(true)!=0 &&
        own.is_finallized() && !own.getLastError()) user->Send(own);
    PacketGuard area;
    if (area.put_header(0,ENUM_NOTIPACKET_USERINFO)==1 && area.put_byte(0)==1 &&
        area.put_short(1)==1 && user->make_basic_info(area,0)==1 &&
        !area.getLastError() && G_GameWorld())
        G_GameWorld()->send_basic_user_info(area,user);
    if (purchase_notice && state.item_id) {
        PacketGuard notice;
        if (appearance::BuildCharacterPremiumNameTagNotification(
                notice,state.item_id,state.expires_at)) user->Send(notice);
    }
}

int Reply::dispatch_sig(CUser* user,char* payload,int size) {
    if (!payload || size!=static_cast<int>(sizeof(name_tag_db::Message))) return 0;
    const name_tag_db::Message& message=*reinterpret_cast<const name_tag_db::Message*>(payload);
    if (message.operation==name_tag_db::kLoad) {
        bool publish=false;
        { MutexGuard lock(&g_mutex);
          std::map<CUser*,Session>::iterator it=g_sessions.find(user);
          if (it==g_sessions.end() || !Current(user,it->second) ||
              it->second.generation!=message.token || it->second.account!=message.account_id ||
              it->second.character!=message.charac_no || it->second.group!=message.server_group)
              return 0;
          if (message.result==name_tag_db::kOk &&
              (!message.item_id || IsNameTag(message.item_id))) {
              it->second.state.item_id=message.item_id;
              it->second.state.expires_at=message.expires_at;
              it->second.loaded=true;publish=true;
          }
        }
        if (publish) Publish(user,false);
        else {
            cMyTrace trace("NameTag::LoadReply",0,0);
            trace("load failed charac=%u group=%d result=%u item=%u",
                  message.charac_no,message.server_group,message.result,message.item_id);
        }
        return 0;
    }
    if (message.operation!=name_tag_db::kPurchase) return 0;
    std::shared_ptr<Pending> pending;
    bool current=false;
    { MutexGuard lock(&g_mutex);
      std::map<uint32_t,std::shared_ptr<Pending> >::iterator found=g_pending.find(message.token);
      if (found==g_pending.end()) return 0;
      pending=found->second;
      if (pending->identity.account!=message.account_id ||
          pending->identity.character!=message.charac_no || pending->identity.group!=message.server_group ||
          std::strncmp(pending->request.wire.output.order_id,message.order_id,sizeof(message.order_id)))
          return 0;
      g_pending.erase(found);
      std::map<CUser*,Session>::iterator it=g_sessions.find(pending->user);
      current=user==pending->user && it!=g_sessions.end() &&
          it->second.generation==pending->identity.generation && Current(user,it->second);
      if (current) {
          it->second.purchasing=false;
          if (message.result==name_tag_db::kOk || message.result==name_tag_db::kReplay) {
              it->second.state.item_id=message.item_id;
              it->second.state.expires_at=message.expires_at;
          }
      }
    }
    if (message.result!=name_tag_db::kOk && message.result!=name_tag_db::kReplay) {
        Reject(pending->machine,current?user:0,&pending->request,&pending->response,pending->record);
        return 0;
    }
    if (!current || message.result==name_tag_db::kReplay) {
        // The entitlement is already durable. Confirm the same billing order,
        // but never repeat client-wallet debits or extend an existing receipt.
        if (GlobalData::s_pIPGHelper)
            GlobalData::s_pIPGHelper->IPGOutputConfirm(&pending->request,&pending->response);
        if (current) { ReplaySuccess(user,pending->record);Publish(user,true); }
        return 0;
    }
    Stream* stream=pending->continuation->Get();
    struct ResumeScope {
        const Pending* previous;
        explicit ResumeScope(const Pending* p):previous(g_resuming) { g_resuming=p; }
        ~ResumeScope() { g_resuming=previous; }
    } resume(pending.get());
    pending->machine->ProcessIPG_ResultOutput(user,&pending->request,&pending->response,stream);
    Publish(user,true);
    return 0;
}
}  // namespace name_tag
