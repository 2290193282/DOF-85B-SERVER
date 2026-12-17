#include "old_game/economy/mall/cn_blackdiamond_runtime.h"
#include "old_game/economy/mall/cn_blackdiamond_policy.h"
#include "old_game/economy/mall/cerashop_purchase_request.h"
#include "old_data/db/event/db_cn_blackdiamond.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/game_manager.h"
#include "common/manager/ipg_runtime.h"
#include "common/manager/system_time.h"
#include "core/config/env/environment.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/premium_runtime.h"
#include "old_game/economy/inventory/gen_unique_no.h"
#include "old_game/economy/mall/cera_special_item_notification_protocol.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/log/format/trace.h"
#include <map>
#include <memory>
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace cn_blackdiamond {
namespace {
namespace db=cn_blackdiamond_db;
using WongWork::IPG::SIPGData;
// Client system messages use CP936, unlike the UTF-16 purchase dialog.
const char kSuccess[]="\xba\xda\xd7\xea\xb9\xba\xc2\xf2\xb3\xc9\xb9\xa6\xa3\xba\xd4\xf6\xbc\xd3%u\xcc\xec\xa3\xac\xcd\xac\xd5\xcb\xba\xc5\xcb\xf9\xd3\xd0\xbd\xc7\xc9\xab\xb9\xb2\xcf\xed\xa1\xa3";
const char kFailed[]="\xba\xda\xd7\xea\xb9\xba\xc2\xf2\xce\xb4\xcd\xea\xb3\xc9\xa3\xac\xc7\xeb\xbc\xec\xb2\xe9\xb5\xe3\xc8\xaf\xd3\xe0\xb6\xee\xba\xf3\xd6\xd8\xca\xd4\xa1\xa3";
const char kPaymentFailed[]="\xba\xda\xd7\xea\xd6\xa7\xb8\xb6\xca\xa7\xb0\xdc\xbb\xf2\xb5\xe3\xc8\xaf\xb2\xbb\xd7\xe3\xa3\xac\xb1\xbe\xb4\xce\xce\xb4\xbf\xaa\xcd\xa8\xba\xda\xd7\xea\xa1\xa3";
const char kLoading[]="\xc7\xeb\xcf\xc8\xbd\xf8\xc8\xeb\xb3\xc7\xd5\xf2\xa3\xac\xb5\xc8\xb4\xfd\xba\xda\xd7\xea\xca\xfd\xbe\xdd\xbc\xd3\xd4\xd8\xcd\xea\xb3\xc9\xba\xf3\xd4\xd9\xb9\xba\xc2\xf2\xa1\xa3";
const char kPending[]="\xc9\xcf\xb1\xca\xba\xda\xd7\xea\xb6\xa9\xb5\xa5\xc8\xd4\xd4\xda\xc8\xb7\xc8\xcf\xd6\xd0\xa3\xac\xc7\xeb\xce\xf0\xd6\xd8\xb8\xb4\xb9\xba\xc2\xf2\xa1\xa3";
const char kInsufficient[]="\xb5\xe3\xc8\xaf\xb2\xbb\xd7\xe3\xa3\xac\xce\xde\xb7\xa8\xb9\xba\xc2\xf2\xcb\xf9\xd1\xa1\xba\xda\xd7\xea\xcc\xd7\xb2\xcd\xa1\xa3";
const char kLate[]="\xba\xda\xd7\xea\xb6\xa9\xb5\xa5\xc8\xd4\xd4\xda\xc8\xb7\xc8\xcf\xd6\xd0\xa3\xac\xc7\xeb\xce\xf0\xd6\xd8\xb8\xb4\xb9\xba\xc2\xf2\xa3\xbb\xc8\xb7\xc8\xcf\xba\xf3\xd7\xd4\xb6\xaf\xc9\xfa\xd0\xa7\xa1\xa3";
struct Session {
    db::Message identity;bool loaded;uint32_t start,end,retry;int last_marker;
    Session():identity(),loaded(false),start(0),end(0),retry(0),last_marker(-1){}
};
struct Pending {
    db::Message message;SIPGData request,response;uint32_t created,retry,confirm_retry;
    bool confirmed,recovered,ui_released;
    Pending():message(),request(),response(),created(0),retry(0),confirm_retry(0),confirmed(false),recovered(false),ui_released(false){}
};
typedef std::map<int,Session> Sessions;
typedef std::map<uint32_t,std::shared_ptr<Pending> > Orders;
Sessions& All(){static Sessions value;return value;}Orders& Purchases(){static Orders value;return value;}
uint32_t Now(){return static_cast<uint32_t>(GlobalData::s_systemTime_.getCurSec());}
uint32_t Next(){static uint32_t n=0;if(!++n)++n;return n;}
int Group(){return G_CEnvironment()?G_CEnvironment()->get_server_group():-1;}
bool Current(CUser*u,const db::Message&m){return u&&u->getCurCharacR()&&u->GetUID()==m.user_idx&&uint32_t(u->get_acc_id())==m.account_id&&uint32_t(u->getCurCharacNo())==m.charac_no&&Group()==m.server_group;}
CUser* Resolve(const db::Message&m){CUser*u=G_CGameManager()?G_CGameManager()->getUser(m.user_idx,0):0;return Current(u,m)?u:0;}
bool Same(const db::Message&a,const db::Message&b){return a.user_idx==b.user_idx&&a.account_id==b.account_id&&a.charac_no==b.charac_no&&a.server_group==b.server_group&&a.generation==b.generation;}
void Request(db::Message&m){m.now=m.start=m.end=0;m.result=db::kRequest;}
void Notice(CUser*u,const char*text){if(u)u->SendNotiPacketMessage(text,static_cast<ENUM_MESSAGE_TYPE>(0));}
void Trace(const char*stage,const db::Message&m){LogManager::logFormat(1,__FILE__,"BlackDiamond",0,"[BLACKDIAMOND] stage=%s uid=%d txn=%llu goods=%u",stage,m.user_idx,static_cast<unsigned long long>(m.billing_txn),m.goods);}
void BuyReply(CUser*u,uint32_t goods,bool success){
    if(!u)return;PacketGuard p;p.put_header(1,ENUM_CMDPACKET_BUY_CERASHOP_ITEM);p.put_byte(success?1:0);
    if(!success)p.put_byte(19);
    p.put_byte(0);p.put_int(0);p.put_int(goods);p.put_int(1);p.put_int(1);p.put_int(-1);
    if(success)p.put_short(0);
    if(p.finalize(true)&&p.is_finallized())u->Send(p);
}
void Wallet(CUser*u){if(u&&GlobalData::s_pIPGHelper)(void)GlobalData::s_pIPGHelper->IPGQuery(u);}
void Marker(CUser*u){
    if(!u||!u->getCurCharacR())return;PacketGuard p;p.put_header(0,ENUM_NOTIPACKET_USERINFO);p.put_byte(0);p.put_short(1);
    if(u->make_basic_info(p,0)==1&&p.finalize(true)&&p.is_finallized())u->Send(p);
}
void Publish(CUser*u,Session&s,uint32_t start,uint32_t end){
    if(end<s.end)return;const bool was_active=u->isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(kPremiumType))!=0;
    const bool changed=!s.loaded||s.start!=start||s.end!=end;s.loaded=true;s.start=start;s.end=end;
    const bool active=end>Now()&&start&&start<end;
    if(changed&&(active||was_active)){
        WongWork::CHandlePremium::handleSetUserPremium(u,static_cast<ENUM_PREMIUM_TYPE>(kPremiumType),active?start:0,active?end:0,0,true);
        WongWork::CHandlePremium::handlePremiumEffect(u,static_cast<ENUM_PREMIUM_TYPE>(kPremiumType));
        PacketGuard p;if(cera_special_item_notification::BuildPremiumNotification(p,2,kPremiumType,active?int64_t(end-Now()):0))u->Send(p);
    }
    const int marker=DisplayMarker(u);if(changed||marker!=s.last_marker){Marker(u);s.last_marker=marker;}
}
bool Open(Session&s){db::Message m=s.identity;m.operation=db::kOpen;m.token=Next();s.identity.token=m.token;s.retry=Now()+(s.loaded?60u:2u);return db::Database::Queue(m);}
Stream* Context(const db::Message&m){
    StreamPool*pool=GlobalData::stream_pool();if(!pool)return 0;Stream*s=pool->Acquire(__FILE__,__LINE__);if(!s)return 0;
    if(s->put_binary(const_cast<db::Message*>(&m),sizeof(m))!=1){pool->Free(s);return 0;}return s;
}
void Cancel(const SIPGData&request,const SIPGData&result){
    if(!result.wire.output.transaction.transaction_id||!GlobalData::s_pIPGHelper)return;
    // Explicit native OUTPUT_CANCEL. Never use the historical two-pointer
    // overload whose zero type can be misread as IPG_INPUT/recharge.
    WongWork::IPG::CIPGMgr*mgr=GlobalData::s_pIPGHelper->GetIPGMgr();if(!mgr)return;
    SIPGData*cancel=mgr->AllocIPGData();if(!cancel)return;
    *cancel=request;cancel->data_type=WongWork::IPG::IPG_OUTPUT_CANCEL;cancel->queue_result=0;cancel->callback_stream=0;
    cancel->wire.output_cancel.transaction=result.wire.output.transaction;
    (void)mgr->PutIPGRequest(cancel,true);
}
bool Confirm(CUser*u,Pending&p){
    if(!u||!GlobalData::s_pIPGHelper||Now()<p.confirm_retry)return false;
    p.confirm_retry=Now()+5u;db::Message m=p.message;Request(m);m.operation=db::kFinalize;
    Stream*s=Context(m);if(!s)return false;
    Taiwan::BillTransaction tx=p.response.wire.output.transaction;
    (void)GlobalData::s_pIPGHelper->IPGOutputConfirm(u,p.response.wire.output.cancel_code_from_result(),p.request.wire.output.product_id_decimal,p.request.wire.output.price_decimal,p.message.order_id,"BlackDiamond","Account membership",s,&tx);
    p.confirmed=true;return true;
}
void Queue(Pending&p){Request(p.message);p.retry=Now()+2u;(void)db::Database::Queue(p.message);}
void ReleaseUi(CUser*u,Pending&p,const char*text){
    if(!p.ui_released&&!p.recovered){BuyReply(u,p.message.goods,false);Notice(u,text);p.ui_released=true;Wallet(u);}
}
void Apply(CUser*u,const db::Message&r){
    Sessions::iterator owner=All().find(r.user_idx);
    if(r.magic!=db::kMagic||r.version!=db::kVersion||owner==All().end()||!Current(u,r)||!Same(r,owner->second.identity))return;
    Session&s=owner->second;
    Orders::iterator entry=Purchases().find(r.account_id);
    std::shared_ptr<Pending> p=entry==Purchases().end()?std::shared_ptr<Pending>():entry->second;
    if(r.operation==db::kOpen){if(r.token!=s.identity.token)return;}
    else if(!p||!Same(p->message,r)||p->message.token!=r.token||p->message.operation!=r.operation||p->message.billing_txn!=r.billing_txn)return;
    if(r.result==db::kDatabaseFailure){if(p)p->retry=Now()+2;else s.retry=Now()+2;return;}
    if(!r.now||((r.start||r.end)&&(!r.start||r.start>=r.end||r.end>0x7fffffffu)))return;
    Publish(u,s,r.start,r.end);
    if(r.operation==db::kOpen){
        if(r.result==db::kNeedConfirm&&r.billing_txn&&!p){
            p.reset(new Pending());p->message=r;Request(p->message);p->message.operation=db::kFinalize;p->message.token=Next();p->created=Now();p->recovered=true;
            p->response.wire.output.transaction.transaction_id=r.billing_txn;
            std::snprintf(p->request.wire.output.product_id_decimal,sizeof(p->request.wire.output.product_id_decimal),"%u",r.goods);
            std::snprintf(p->request.wire.output.price_decimal,sizeof(p->request.wire.output.price_decimal),"%u",r.price);
            Purchases()[r.account_id]=p;(void)Confirm(u,*p);Queue(*p);
        }
        return;
    }
    if(r.result==db::kNeedConfirm||r.result==db::kPaymentPending){
        const bool transition=p->message.operation==db::kPrepare;
        if(transition){p->message.operation=db::kFinalize;p->message.token=Next();}
        (void)Confirm(u,*p);p->retry=Now()+2u;if(transition)Queue(*p);return;
    }
    if(r.result==db::kOk){
        Trace("complete",r);Purchases().erase(r.account_id);
        for(Sessions::iterator peer=All().begin();peer!=All().end();++peer)
            if(peer->first!=r.user_idx&&peer->second.identity.account_id==r.account_id){
                CUser*other=Resolve(peer->second.identity);if(other)Publish(other,peer->second,r.start,r.end);
            }
        if(!p->ui_released&&!p->recovered)BuyReply(u,r.goods,true);
        char text[180];std::snprintf(text,sizeof(text),kSuccess,r.days);Notice(u,text);Wallet(u);return;
    }
    if(!p->confirmed)Cancel(p->request,p->response);
    ReleaseUi(u,*p,kFailed);Purchases().erase(r.account_id);
}
}

void BeginSession(CUser*u){
    if(!u||!u->getCurCharacR()||Group()<0||Group()>=18)return;
    EndSession(u);Session s;s.identity.magic=db::kMagic;s.identity.version=db::kVersion;s.identity.user_idx=u->GetUID();s.identity.account_id=u->get_acc_id();s.identity.charac_no=u->getCurCharacNo();s.identity.server_group=Group();s.identity.generation=Next();s.identity.result=db::kRequest;
    All()[s.identity.user_idx]=s;(void)Open(All()[s.identity.user_idx]);
}
void EndSession(CUser*u){
    if(!u)return;Sessions::iterator s=All().find(u->GetUID());if(s==All().end())return;
    Orders::iterator p=Purchases().find(s->second.identity.account_id);
    if(p!=Purchases().end()&&Same(p->second->message,s->second.identity)){
        if(!p->second->confirmed)Cancel(p->second->request,p->second->response);
        Purchases().erase(p);
    }
    All().erase(s);
}
int DisplayMarker(CUser*u){
    const WongWork::SUserPremiumInfo* p=u&&u->GetPremiumInfo()?u->GetPremiumInfo()->GetPremiumInfo(kPremiumType):0;
    return p&&p->start_time>0&&p->start_time<=int64_t(Now())&&p->end_time>int64_t(Now())&&u->isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(kPremiumType))?1:u?u->GetPCRoomNo():0;
}
bool IsCallback(Stream*s){
    if(!s||s->length()!=sizeof(db::Message))return false;
    const db::Message*m=reinterpret_cast<const db::Message*>(s->get_buffer());
    return m&&m->magic==db::kMagic&&m->version==db::kVersion;
}
bool HandleIpg(CUser*u,const SIPGData*request,const SIPGData*result,Stream*callback){
    if(!IsCallback(callback))return false;
    const db::Message m=*reinterpret_cast<const db::Message*>(callback->get_buffer());
    Sessions::iterator s=All().find(m.user_idx);Orders::iterator it=Purchases().find(m.account_id);
    const bool current=s!=All().end()&&it!=Purchases().end()&&Current(u,m)&&Same(s->second.identity,m)&&Same(it->second->message,m)&&it->second->message.token==m.token;
    if(!current){if(request&&result&&request->data_type==WongWork::IPG::IPG_OUTPUT)Cancel(*request,*result);return true;}
    Pending&p=*it->second;
    if(!request)return true;
    if(request->data_type==WongWork::IPG::IPG_OUTPUT){
        if(!result||std::atoi(result->wire.output.result_code_decimal)||!result->wire.output.transaction.transaction_id){
            ReleaseUi(u,p,kPaymentFailed);Purchases().erase(it);return true;
        }
        p.request=*request;p.response=*result;p.request.callback_stream=p.response.callback_stream=0;
        p.message.billing_txn=result->wire.output.transaction.transaction_id;
        // The legacy display order buffer may truncate on three-digit raid
        // channels. Receipt idempotency uses the global billing transaction.
        // The internal DB wire validator requires zero bytes AFTER the NUL.
        // snprintf only replaces its prefix; the previous long display order
        // would otherwise survive behind a short transaction id and Queue()
        // rejects it before the DB dispatcher can create the receipt.
        std::memset(p.message.order_id,0,sizeof(p.message.order_id));
        std::snprintf(p.message.order_id,sizeof(p.message.order_id),"%llu",static_cast<unsigned long long>(p.message.billing_txn));
        p.message.operation=db::kPrepare;Trace("prepare",p.message);Queue(p);
    }else if(request->data_type==WongWork::IPG::IPG_OUTPUT_CONFIRM&&p.message.billing_txn==request->wire.output_cancel.transaction.transaction_id){
        Trace("confirmation_callback",p.message);Queue(p);
    }
    return true;
}
bool HandleBuy(CUser*u,const cerashop::CeraShopPurchaseRequest&r){
    bool ours=false;uint32_t goods=0;
    for(size_t i=0;i<r.entries.size();++i)if(r.entries[i].resolved_product_value>=kFirstGoods&&r.entries[i].resolved_product_value<=kLastGoods){ours=true;goods=r.entries[i].resolved_product_value;}
    if(!ours)return false;
    Plan plan;Sessions::iterator s=All().find(u?u->GetUID():-1);
    const bool shape=r.purchase_mode==0&&r.serialized_item_count==1&&r.global_option_present==0&&r.mode_target_cp936.empty()&&r.entries.size()==1&&r.entries[0].category_encoded_flag==0&&r.entries[0].entry_option_value==0&&r.entries[0].category_value==0&&r.entries[0].option_values.empty()&&r.entries[0].selection_values.empty()&&!r.entries[0].auxiliary_product_id&&!r.entries[0].auxiliary_mapped_value;
    if(!ResolvePlan(goods,&plan)||!shape||!u||u->CheckInTrade()||u->get_state()!=3||s==All().end()||!Current(u,s->second.identity)||!s->second.loaded||!GlobalData::s_pIPGHelper){BuyReply(u,goods,false);Notice(u,kLoading);return true;}
    if(Purchases().count(s->second.identity.account_id)){BuyReply(u,goods,false);Notice(u,kPending);return true;}
    if(u->GetCera()<static_cast<int>(plan.cera)){BuyReply(u,goods,false);Notice(u,kInsufficient);Wallet(u);return true;}
    std::shared_ptr<Pending>p(new Pending());p->message=s->second.identity;p->message.token=Next();p->message.goods=plan.goods;p->message.days=plan.days;p->message.price=plan.cera;p->message.operation=db::kPrepare;p->created=Now();
    WongWork::CGenUniqueNo::GenUniqueNo(p->message.order_id);
    Stream*stream=Context(p->message);if(!stream){BuyReply(u,goods,false);return true;}
    Purchases()[p->message.account_id]=p;
    char product[16],price[16];std::snprintf(product,sizeof(product),"%u",goods);std::snprintf(price,sizeof(price),"%u",plan.cera);
    Trace("reserve",p->message);
    (void)GlobalData::s_pIPGHelper->IPGOutput(u,product,price,p->message.order_id,"BlackDiamond",u->getCurCharacName(),stream);
    return true;
}
void Tick(uint32_t now){
    for(Sessions::iterator i=All().begin();i!=All().end();){CUser*u=Resolve(i->second.identity);if(!u){Sessions::iterator old=i++;All().erase(old);continue;}
        if(now>=i->second.retry&&!Purchases().count(i->second.identity.account_id))(void)Open(i->second);
        const int marker=DisplayMarker(u);if(i->second.loaded&&marker!=i->second.last_marker){Marker(u);i->second.last_marker=marker;}++i;
    }
    for(Orders::iterator i=Purchases().begin();i!=Purchases().end();){std::shared_ptr<Pending>p=i->second;CUser*u=Resolve(p->message);Sessions::iterator s=All().find(p->message.user_idx);
        if(!u||s==All().end()||!Same(s->second.identity,p->message)){if(!p->confirmed)Cancel(p->request,p->response);Orders::iterator old=i++;Purchases().erase(old);continue;}
        if(now>=p->created+30u)ReleaseUi(u,*p,kLate);
        if(!p->message.billing_txn){if(now>=p->created+180u){Orders::iterator old=i++;Purchases().erase(old);continue;}}
        else if(now>=p->retry){if(p->message.operation==db::kFinalize)(void)Confirm(u,*p);Queue(*p);}++i;
    }
}
Reply::Reply():ISigDispatcher(){}Reply::~Reply(){}
int Reply::dispatch_sig(CUser*u,char*p,int n){if(u&&p&&n==sizeof(db::Message))Apply(u,*reinterpret_cast<const db::Message*>(p));return 0;}
}
