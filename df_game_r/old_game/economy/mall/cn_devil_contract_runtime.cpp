#include "old_game/economy/mall/cn_devil_contract_runtime.h"
#include "old_game/economy/mall/cn_blackdiamond_runtime.h"
#include "old_game/economy/mall/cn_devil_contract_effects.h"

#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "common/manager/ipg_runtime.h"
#include "common/manager/data_manager.h"
#include "core/config/env/environment.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/localization/cn_devil_contract_catalog.h"
#include "old_data/db/event/db_cn_devil_contract.h"
#include "old_game/economy/mall/cn_devil_contract_protocol.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_state_runtime.h"

#include <cstring>
#include <map>
#include <memory>
#include <cstdlib>
#include <cstdio>

#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/log/format/trace.h"

namespace cn_devil_contract {
namespace {

const uint32_t kRetrySeconds = 15u;
const uint32_t kPurchaseRetrySeconds = 2u;
const uint32_t kPurchaseUiTimeoutSeconds = 30u;

struct PendingUse {
    PendingUse() : request(), completion(0), context(0), destroy_context(0), retry_at(0u),
        failures(0u) {
        std::memset(&request, 0, sizeof(request));
    }
    cn_devil_contract_db::Message request;
    UseCompletion completion;
    void* context;
    DestroyUseContext destroy_context;
    uint32_t retry_at;
    unsigned failures;
};

struct Session {
    Session() : user_idx(-1), account_id(0u), charac_no(0u), server_group(-1),
        generation(0u), request_token(0u), lease(0u), next_action(0u),
        dungeon_context(0u), loaded(false), retry_at(0u), recovery_txn(0u), pending() {
        std::memset(start, 0, sizeof(start));
        std::memset(end, 0, sizeof(end));
        std::memset(used, 0, sizeof(used));
    }
    int user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    int server_group;
    uint32_t generation;
    uint32_t request_token;
    uint64_t lease;
    uint64_t next_action;
    uint64_t dungeon_context;
    bool loaded;
    uint32_t retry_at;
    uint64_t recovery_txn;
    uint32_t start[cn_devil_contract_db::kServiceCount];
    uint32_t end[cn_devil_contract_db::kServiceCount];
    uint8_t used[cn_devil_contract_db::kServiceCount];
    std::map<unsigned int, PendingUse> pending;
};

typedef std::map<int, Session> SessionMap;
SessionMap& Sessions() { static SessionMap sessions; return sessions; }

struct PendingPurchase {
    PendingPurchase() : machine(0), user(0), generation(0u), token(0u), retry_at(0u),
        created_at(0u), confirm_retry_at(0u), waiting(false), wake_pending(false),
        confirmation_requested(false), ui_released(false),
        request(), response(), database_request(), record(), callback_price(0), continuation() {
        std::memset(&request, 0, sizeof(request));
        std::memset(&response, 0, sizeof(response));
        std::memset(&database_request, 0, sizeof(database_request));
        std::memset(&record, 0, sizeof(record));
    }
    ItemVendingMachine* machine;
    CUser* user;
    uint32_t generation;
    uint32_t token;
    uint32_t retry_at;
    uint32_t created_at, confirm_retry_at;
    bool waiting, wake_pending, confirmation_requested, ui_released;
    WongWork::IPG::SIPGData request;
    WongWork::IPG::SIPGData response;
    cn_devil_contract_db::Message database_request;
    stCeraShopIPGRequest_t record;
    int callback_price;
    std::shared_ptr<CStreamGuard> continuation;
};
// Session request tokens repeat between users. Only the durable billing ID
// uniquely owns an in-flight purchase in this process-wide map.
typedef std::map<uint64_t, std::shared_ptr<PendingPurchase> > PurchaseMap;
PurchaseMap& Purchases() { static PurchaseMap purchases; return purchases; }
// Re-entry is selected only by a validated DB result on this game thread.
const PendingPurchase* g_resuming_purchase = 0;

uint32_t NextGeneration() {
    static uint32_t value = 0u;
    if (++value == 0u) ++value;
    return value;
}
uint32_t NextRequestToken(Session* s) {
    if (!s) return 0u;
    if (++s->request_token == 0u) ++s->request_token;
    return s->request_token;
}
uint64_t NextAction(Session* s) {
    if (!s) return 0u;
    if (++s->next_action == 0u) ++s->next_action;
    return s->next_action;
}
int CurrentServerGroup() {
    CEnvironment* const environment = G_CEnvironment();
    return environment ? environment->get_server_group() : -1;
}
uint32_t Now() { return static_cast<uint32_t>(GlobalData::s_systemTime_.getCurSec()); }
uint32_t NextRetry(uint32_t now) {
    return now <= 0x7fffffffu - kRetrySeconds ? now + kRetrySeconds : 0x7fffffffu;
}
bool Current(const CUser* user, const Session& s) {
    return user && user->getCurCharacR() && s.user_idx == user->GetUID() &&
        s.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
        s.charac_no == static_cast<uint32_t>(user->getCurCharacNo()) &&
        s.server_group == CurrentServerGroup();
}
bool ValidInterval(uint32_t start, uint32_t end) {
    return (start == 0u && end == 0u) ||
        (start != 0u && start < end && end <= 0x7fffffffu);
}
bool Active(const Session& s, unsigned int service, uint32_t now) {
    return service < cn_devil_contract_db::kServiceCount && s.loaded &&
        s.start[service] && s.start[service] < s.end[service] && now < s.end[service];
}
bool Publish(CUser* user, const Session& s) {
    if (!Current(user, s)) return false;
    cn_devil_contract_protocol::ServiceSnapshot snapshot;
    bool selected = false;
    const uint32_t now = Now();
    for (unsigned int i = 0; i < cn_devil_contract_db::kServiceCount; ++i) {
        const bool active = Active(s, i, now);
        if (active && !selected) { snapshot.selected_service = static_cast<uint16_t>(i); selected = true; }
        if (!cn_devil_contract_wire::UpdateServiceRecord(&snapshot, i,
            active ? s.start[i] : 0u, active ? s.end[i] : 0u,
            active ? s.used[i] : 0u)) return false;
    }
    PacketGuard packet;
    return cn_devil_contract_protocol::BuildServiceSnapshot(packet, snapshot) && user->Send(packet) == 1;
}
void InitRequest(CUser* user, Session* s, cn_devil_contract_db::Message* m,
                 cn_devil_contract_db::Operation operation, unsigned int service) {
    std::memset(m, 0, sizeof(*m));
    m->user_idx = user->GetUID();
    m->account_id = static_cast<uint32_t>(user->get_acc_id());
    m->charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    m->server_group = CurrentServerGroup();
    m->generation = s->generation;
    m->request_token = NextRequestToken(s);
    m->session_id = s->lease;
    m->service_type = static_cast<uint8_t>(service);
    m->operation = static_cast<uint8_t>(operation);
    m->result = cn_devil_contract_db::kResultRequest;
}
bool Queue(const cn_devil_contract_db::Message& request) {
    return cn_devil_contract_db::DB_CnDevilContract::Queue(request.user_idx, request);
}
bool QueueOpen(CUser* user, Session* s) {
    if (!Current(user, *s)) return false;
    cn_devil_contract_db::Message m;
    InitRequest(user, s, &m, cn_devil_contract_db::kOperationOpen, 0u);
    m.session_id = 0u;
    s->retry_at = NextRetry(Now());
    return Queue(m);
}
bool QueueRefresh(CUser* user, Session* s) {
    if (!Current(user, *s) || !s->lease) return false;
    cn_devil_contract_db::Message m;
    InitRequest(user, s, &m, cn_devil_contract_db::kOperationRefresh, 0u);
    s->retry_at = NextRetry(Now());
    return Queue(m);
}
void Destroy(PendingUse* p) {
    if (!p) return;
    if (p->destroy_context && p->context) p->destroy_context(p->context);
    p->completion = 0; p->context = 0; p->destroy_context = 0;
}
void QueueRefund(const PendingUse& p) {
    cn_devil_contract_db::Message m = p.request;
    m.operation = cn_devil_contract_db::kOperationRefundUse;
    m.result = cn_devil_contract_db::kResultRequest;
    (void)Queue(m);
}
bool ReadSnapshot(const cn_devil_contract_db::Message& r, Session* s) {
    if (!s || !r.server_now) return false;
    for (unsigned int i = 0; i < cn_devil_contract_db::kServiceCount; ++i) {
        if (!ValidInterval(r.service_start[i], r.service_end[i])) return false;
    }
    for (unsigned int i = 0; i < cn_devil_contract_db::kServiceCount; ++i) {
        s->start[i] = r.service_start[i]; s->end[i] = r.service_end[i]; s->used[i] = r.used_count[i];
    }
    return true;
}
bool IsDoneOrDoingQuest(const UserQuest* quests, int quest_id) {
    if (!quests || quest_id <= 0) return false;
    for (int i = 0; i < 20; ++i) if (quests->play_quest[i] == static_cast<uint32_t>(quest_id)) return true;
    return quests->clear_quest.isClearedQuest(static_cast<uint32_t>(quest_id)) != 0;
}

bool SamePurchaseOwner(const PendingPurchase& purchase, CUser* user,
                       const Session& session) {
    return user && purchase.user == user && purchase.generation == session.generation &&
        Current(user, session);
}

bool OrderId(const char* value, size_t capacity) {
    if (!value || !capacity) return false;
    size_t length = 0u;
    while (length < capacity && value[length]) {
        if (value[length] < '0' || value[length] > '9') return false;
        ++length;
    }
    return length != 0u && length < capacity;
}

uint64_t TransactionId(const WongWork::IPG::SIPGData* result) {
    if (!result) return 0u;
    return result->wire.output.transaction.transaction_id;
}

void ResetForRequeue(cn_devil_contract_db::Message* m) {
    // A requeued request derived from a DB reply still carries the output-only
    // snapshot fields; ValidRequest rejects any request with them set.
    m->server_now = 0u;
    std::memset(m->service_start, 0, sizeof(m->service_start));
    std::memset(m->service_end, 0, sizeof(m->service_end));
    std::memset(m->used_count, 0, sizeof(m->used_count));
    std::memset(m->reserved, 0, sizeof(m->reserved));
    m->action_id = 0u;
    m->action_context = 0u;
}

uint32_t PurchaseRetryAt(const PendingPurchase& pending, uint32_t now) {
    const uint32_t delay = pending.ui_released ? 10u : kPurchaseRetrySeconds;
    return now <= 0x7fffffffu-delay ? now+delay : 0x7fffffffu;
}
void TracePurchase(const char* stage, const PendingPurchase& pending) {
    LogManager::logFormat(1, __FILE__, "DevilPurchase", 0,
        "[DEVIL_BUY] stage=%s txn=%llu uid=%d service=%u age_s=%u ui_released=%d",
        stage, static_cast<unsigned long long>(pending.database_request.billing_txn),
        pending.database_request.user_idx, unsigned(pending.database_request.service_type),
        Now()>=pending.created_at ? Now()-pending.created_at : 0u, pending.ui_released?1:0);
}
bool QueuePurchase(PendingPurchase& pending, uint32_t now) {
    pending.wake_pending=false;
    pending.retry_at=PurchaseRetryAt(pending,now);
    pending.waiting=Queue(pending.database_request);
    return pending.waiting;
}
bool QueueConfirmation(CUser* user,const cn_devil_contract_db::Message& identity,
                       const WongWork::IPG::SIPGData& request,
                       const WongWork::IPG::SIPGData& response) {
    if (!user || !GlobalData::s_pIPGHelper || !identity.billing_txn) return false;
    StreamPool* pool=GlobalData::stream_pool();if (!pool) return false;
    Stream* stream=pool->Acquire(__FILE__,__LINE__);if (!stream) return false;
    CStreamGuard guard(stream,true);
    cn_devil_contract_db::Message context=identity;
    ResetForRequeue(&context);
    context.operation=cn_devil_contract_db::kOperationFinalizePurchase;
    context.result=cn_devil_contract_db::kResultRequest;
    if (stream->put_binary(&context,sizeof(context))!=1) return false;
    Taiwan::BillTransaction transaction=response.wire.output.transaction;
    // Official typed IPG confirmation API and callback Stream ownership.
    // IPGResult / Inter_IPGResult frees the Stream even if the user logs out.
    (void)GlobalData::s_pIPGHelper->IPGOutputConfirm(user,
        response.wire.output.cancel_code_from_result(),request.wire.output.product_id_decimal,
        request.wire.output.price_decimal,request.wire.output.order_id,
        request.wire.output.product_name,request.wire.output.product_description,
        stream,&transaction);
    guard.Set(0);
    return true;
}
void ConfirmPurchase(PendingPurchase& pending, uint32_t now) {
    if (!GlobalData::s_pIPGHelper || now < pending.confirm_retry_at) return;
    pending.confirm_retry_at=now+5u;
    // Native PutIPGRequest returns ZERO after a successful asynchronous push.
    // Once a confirm may be queued, disconnect must not blindly cancel it.
    if (QueueConfirmation(pending.user,pending.database_request,pending.request,pending.response))
        pending.confirmation_requested=true;
}
void ReleasePurchaseUi(PendingPurchase& pending, CUser* user) {
    if (pending.ui_released || !pending.machine || !user) return;
    pending.ui_released=true;
    int group=static_cast<int>(pending.record.group_index);
    CCeraShopGoods* goods=G_CDataManager()?G_CDataManager()->FindGoods(pending.record.goods_no):0;
    if (goods && goods->GetSubGroupIndex()>=0) group=goods->GetSubGroupIndex();
    // This sends the existing failure envelope only. It does NOT cancel,
    // refund, retry the debit, or pretend the unsettled order succeeded.
    pending.machine->RejectNameTagPurchase(user,pending.record.goods_no,group,
        pending.record.item_order,pending.record.item_count);
    // CP936: order still confirming; do not buy again; entitlement activates later.
    static const char text[]="\xb6\xa9\xb5\xa5\xc8\xd4\xd4\xda\xc8\xb7\xc8\xcf\xd6\xd0\xa3\xac\xc7\xeb\xce\xf0\xd6\xd8\xb8\xb4\xb9\xba\xc2\xf2\xa3\xbb\xc8\xb7\xc8\xcf\xba\xf3\xc6\xf5\xd4\xbc\xbb\xe1\xd7\xd4\xb6\xaf\xc9\xfa\xd0\xa7\xa1\xa3";
    user->SendNotiPacketMessage(text,static_cast<ENUM_MESSAGE_TYPE>(0));
    if (GlobalData::s_pIPGHelper) (void)GlobalData::s_pIPGHelper->IPGQuery(user);
    TracePurchase("ui-timeout-pending",pending);
}

void ConfirmRecoveredReceipt(Session& session,const cn_devil_contract_db::Message& receipt) {
    if (!receipt.billing_txn || !GlobalData::s_pIPGHelper) return;
    CUser* user=G_CGameManager()?G_CGameManager()->getUser(session.user_idx,0):0;
    if (!Current(user,session)) return;
    // This metadata comes from the DB's owner-checked durable receipt, never
    // from client fields. Taiwan's usp_confirm consumes only transaction_id.
    WongWork::IPG::SIPGData request={},response={};
    std::snprintf(request.wire.output.product_id_decimal,sizeof(request.wire.output.product_id_decimal),"%u",receipt.goods_no);
    std::snprintf(request.wire.output.price_decimal,sizeof(request.wire.output.price_decimal),"%u",receipt.price);
    std::memcpy(request.wire.output.order_id,receipt.order_id,sizeof(request.wire.output.order_id));
    response.wire.output.transaction.transaction_id=receipt.billing_txn;
    if (QueueConfirmation(user,receipt,request,response)) session.recovery_txn=receipt.billing_txn;
}

void RejectPurchase(const std::shared_ptr<PendingPurchase>& pending) {
    if (!pending) return;
    // The SIPGData* cancel overload intentionally leaves data_type clear for
    // an old ABI caller; on this CN path that would be interpreted as an
    // IPG_INPUT charge (the observed 926169400 recharge rows).  Use the
    // typed output-cancel builder so a rejected contract can never mint Cera.
    if (GlobalData::s_pIPGHelper && pending->user)
        (void)GlobalData::s_pIPGHelper->IPGOutputCancel(
            pending->user,
            pending->response.wire.output.cancel_code_from_result(),
            pending->request.wire.output.product_id_decimal,
            pending->request.wire.output.price_decimal,
            pending->request.wire.output.order_id,
            pending->request.wire.output.product_name,
            pending->request.wire.output.product_description,
            0,
            &pending->response.wire.output.transaction);
    if (!pending->ui_released && pending->machine && pending->user)
        pending->machine->RejectNameTagPurchase(
            pending->user, pending->record.goods_no,
            static_cast<int>(pending->record.group_index),
            static_cast<int>(pending->record.item_order),
            static_cast<int>(pending->record.item_count));
}

bool ResumeCommittedPurchase(const std::shared_ptr<PendingPurchase>& pending,
                             CUser* user) {
    if (!pending || !pending->machine || !pending->continuation || !user)
        return false;
    Stream* stream = pending->continuation->Get();
    if (!stream) return false;
    const PendingPurchase* previous = g_resuming_purchase;
    g_resuming_purchase = pending.get();
    pending->machine->ProcessIPG_ResultOutput(
        user, &pending->request, &pending->response, stream);
    g_resuming_purchase = previous;
    return true;
}

}  // namespace

void HandleIPGConfirmation(CUser* user,const WongWork::IPG::SIPGData* request,
                            const WongWork::IPG::SIPGData* response,Stream* callback) {
    if (!user || !request || !callback ||
        request->data_type!=WongWork::IPG::IPG_OUTPUT_CONFIRM ||
        callback->length()!=sizeof(cn_devil_contract_db::Message)) return;
    cn_devil_contract_db::Message context;
    if (callback->get_binary(&context,sizeof(context))!=1 ||
        context.user_idx!=user->GetUID() || context.account_id!=uint32_t(user->get_acc_id()) ||
        context.charac_no!=uint32_t(user->getCurCharacNo()) || context.server_group!=CurrentServerGroup() ||
        context.operation!=cn_devil_contract_db::kOperationFinalizePurchase ||
        context.result!=cn_devil_contract_db::kResultRequest || !context.billing_txn ||
        context.billing_txn!=request->wire.output_cancel.transaction.transaction_id ||
        (response && (response->data_type!=WongWork::IPG::IPG_OUTPUT_CONFIRM ||
         response->wire.output.transaction.transaction_id!=context.billing_txn))) return;
    SessionMap::iterator owner=Sessions().find(context.user_idx);
    if (owner==Sessions().end() || !Current(user,owner->second) ||
        context.generation!=owner->second.generation || context.session_id!=owner->second.lease) return;
    const uint64_t billing_txn=context.billing_txn;
    const int result=response?std::atoi(response->wire.output.result_code_decimal):-1;
    PurchaseMap::iterator found=Purchases().find(billing_txn);
    if (found!=Purchases().end()) {
        PendingPurchase& pending=*found->second;
        if (!SamePurchaseOwner(pending,user,owner->second) ||
            pending.database_request.operation!=cn_devil_contract_db::kOperationFinalizePurchase ||
            context.request_token!=pending.database_request.request_token) return;
        pending.wake_pending=true;
        if (!pending.waiting) (void)QueuePurchase(pending,Now());
        TracePurchase(result==0?"billing-confirmed":"billing-confirm-error",pending);
        return;
    }
    if (owner->second.recovery_txn==billing_txn) {
        (void)QueueRefresh(user,&owner->second);
        owner->second.recovery_txn=0u;
    }
}

bool BeginSession(CUser* user) {
    cn_devil_contract_effects::ClearAutomaticStaminaRecovery(user);
    cn_blackdiamond::BeginSession(user);
    if (!user || !user->getCurCharacR() || CurrentServerGroup() < 0 ||
        CurrentServerGroup() >= 18 || !cn_devil_contract_catalog::IsReady()) {
        cMyTrace trace("cn_devil_contract::BeginSession", 0, 0);
        trace("skip user=%p group=%d ready=%d", static_cast<void*>(user),
              CurrentServerGroup(),
              cn_devil_contract_catalog::IsReady() ? 1 : 0);
        return false;
    }
    Session s;
    s.user_idx = user->GetUID(); s.account_id = static_cast<uint32_t>(user->get_acc_id());
    s.charac_no = static_cast<uint32_t>(user->getCurCharacNo()); s.server_group = CurrentServerGroup();
    s.generation = NextGeneration(); Sessions()[s.user_idx] = s;
    Session& stored = Sessions()[s.user_idx];
    // Never carry a previous character's contract snapshot into this world.
    (void)Publish(user, stored);
    const bool queued = QueueOpen(user, &stored);
    cMyTrace trace("cn_devil_contract::BeginSession", 0, 0);
    trace("open uid=%d acc=%d charac=%u gen=%u queued=%d", stored.user_idx,
          static_cast<int>(stored.account_id), stored.charac_no, stored.generation,
          queued ? 1 : 0);
    return queued;
}

void EndSession(CUser* user) {
    cn_devil_contract_effects::ClearAutomaticStaminaRecovery(user);
    cn_blackdiamond::EndSession(user);
    if (!user) return;
    SessionMap::iterator found = Sessions().find(user->GetUID());
    if (found == Sessions().end()) return;
    for (std::map<unsigned int, PendingUse>::iterator i = found->second.pending.begin();
         i != found->second.pending.end(); ++i) { QueueRefund(i->second); Destroy(&i->second); }
    for (PurchaseMap::iterator i = Purchases().begin(); i != Purchases().end();) {
        if (i->second->user == user && i->second->generation == found->second.generation) {
            if (!i->second->confirmation_requested) RejectPurchase(i->second);
            PurchaseMap::iterator stale = i++;
            Purchases().erase(stale);
        } else {
            ++i;
        }
    }
    Sessions().erase(found);
}

bool IsServiceActive(const CUser* user, unsigned int service) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    return found != Sessions().end() && Current(user, found->second) && Active(found->second, service, Now());
}
bool CanUse(const CUser* user, unsigned int service) {
    if (!IsServiceActive(user, service)) return false;
    SessionMap::const_iterator found = Sessions().find(user->GetUID());
    if (found == Sessions().end() || found->second.pending.find(service) != found->second.pending.end()) return false;
    cn_devil_contract_catalog::ServiceRules rules;
    if (!cn_devil_contract_catalog::GetServiceRules(service, &rules)) return false;
    if (rules.limit_scope == cn_devil_contract_catalog::kNoUseLimit ||
        rules.limit_scope == cn_devil_contract_catalog::kClientAvailabilityOnly) return true;
    if (service == kHpMpRecovery) return found->second.used[service] == 0u;
    return found->second.used[service] < rules.use_limit;
}
bool IsUsePending(const CUser* user, unsigned int service) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    return found != Sessions().end() && Current(user, found->second) &&
        found->second.pending.find(service) != found->second.pending.end();
}


uint32_t CurrentGeneration(const CUser* user) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    return found != Sessions().end() && Current(user, found->second)
        ? found->second.generation : 0u;
}


bool HasLoadedSession(const CUser* user) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    return found != Sessions().end() && Current(user, found->second) &&
           found->second.loaded && found->second.lease != 0u;
}


bool IsServiceActiveAt(const CUser* user, unsigned int service,
                       uint32_t at_time) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    if (service >= cn_devil_contract_db::kServiceCount ||
        found == Sessions().end() || !Current(user, found->second)) return false;
    const Session& s = found->second;
    return s.loaded && s.start[service] && s.start[service] <= at_time &&
           at_time < s.end[service];
}
bool RequestUse(CUser* user, unsigned int service, uint64_t context,
                UseCompletion completion, void* raw, DestroyUseContext destroy) {
    if (!user || !completion || !destroy || service >= cn_devil_contract_db::kServiceCount ||
        !CanUse(user, service)) return false;
    SessionMap::iterator found = Sessions().find(user->GetUID());
    if (found == Sessions().end() || !Current(user, found->second) || !found->second.lease) return false;
    Session& s = found->second;
    PendingUse p;
    InitRequest(user, &s, &p.request, cn_devil_contract_db::kOperationConsume, service);
    p.request.action_id = NextAction(&s); p.request.action_context = context;
    p.completion = completion; p.context = raw; p.destroy_context = destroy; p.retry_at = NextRetry(Now());
    if (!p.request.action_id || !Queue(p.request)) return false;
    s.pending.insert(std::make_pair(service, p));
    return true;
}
void BeginDungeon(CUser* user) {
    SessionMap::iterator found = Sessions().find(user ? user->GetUID() : -1);
    if (found == Sessions().end() || !Current(user, found->second)) return;
    if (++found->second.dungeon_context == 0u) ++found->second.dungeon_context;
    found->second.used[kHpMpRecovery] = 0u;
}
uint64_t CurrentDungeonContext(const CUser* user) {
    SessionMap::const_iterator found = Sessions().find(user ? user->GetUID() : -1);
    return found != Sessions().end() && Current(user, found->second) ? found->second.dungeon_context : 0u;
}

PurchaseFlow HandlePurchase(ItemVendingMachine* machine, CUser* user,
                            WongWork::IPG::SIPGData* request,
                            WongWork::IPG::SIPGData* response,
                            const stCeraShopIPGRequest_t& record,
                            int callback_price) {
    uint32_t service = 0u, days = 0u;
    if (!cn_devil_contract_catalog::ResolveServicePurchase(
            record.goods_no, record.item_index,
            cn_devil_contract_catalog::kCeraShopGroup,
            record.stack_count, &service, &days)) {
        if (!cn_devil_contract_catalog::ResolveServicePackPurchase(
                record.goods_no, record.item_index,
                cn_devil_contract_catalog::kCeraShopGroup,
                record.stack_count, &days)) return kNotContract;
        service = cn_devil_contract_db::kPackServiceType;
    }
    if (g_resuming_purchase && g_resuming_purchase->machine == machine &&
        g_resuming_purchase->user == user &&
        std::memcmp(&g_resuming_purchase->record, &record, sizeof(record)) == 0)
        return kPurchaseCommitted;

    SessionMap::iterator found = Sessions().find(user ? user->GetUID() : -1);
    if (!machine || !user || !request || !response || record.gift ||
        record.buy_type != 0u || record.stack_count != 1u || record.item_count == 0u ||
        callback_price <= 0 || found == Sessions().end() ||
        !Current(user, found->second) || !found->second.loaded || !found->second.lease ||
        TransactionId(response) == 0u) {
        cMyTrace trace("cn_devil_contract::HandlePurchase", 0, 0);
        trace("reject goods=%u item=%u gift=%d buy_type=%u stack=%u count=%d "
              "price=%d ptrs=%d%d%d sess=%d cur=%d loaded=%d lease=%llu txn=%llu",
              static_cast<unsigned>(record.goods_no),
              static_cast<unsigned>(record.item_index),
              static_cast<int>(record.gift),
              static_cast<unsigned>(record.buy_type),
              static_cast<unsigned>(record.stack_count),
              static_cast<int>(record.item_count), callback_price,
              machine ? 1 : 0, request ? 1 : 0, response ? 1 : 0,
              found != Sessions().end() ? 1 : 0,
              found != Sessions().end() && Current(user, found->second) ? 1 : 0,
              found != Sessions().end() && found->second.loaded ? 1 : 0,
              static_cast<unsigned long long>(
                  found != Sessions().end() ? found->second.lease : 0u),
              static_cast<unsigned long long>(TransactionId(response)));
        if (machine && user && request && response) {
            std::shared_ptr<PendingPurchase> rejected(new PendingPurchase());
            rejected->machine = machine; rejected->user = user;
            rejected->request = *request; rejected->response = *response;
            rejected->record = record; RejectPurchase(rejected);
        } else if (machine) {
            machine->RejectNameTagPurchase(
                user, record.goods_no, static_cast<int>(record.group_index),
                static_cast<int>(record.item_order),
                static_cast<int>(record.item_count));
        }
        return kPurchaseDeferred;
    }

    if (Purchases().find(TransactionId(response))!=Purchases().end()) return kPurchaseDeferred;
    for (PurchaseMap::const_iterator it = Purchases().begin(); it != Purchases().end(); ++it) {
        const PendingPurchase& pending = *it->second;
        if (OrderId(request->wire.output.order_id,
                    sizeof(request->wire.output.order_id)) && pending.user == user &&
            !std::strncmp(pending.request.wire.output.order_id,
                          request->wire.output.order_id,
                          sizeof(request->wire.output.order_id))) return kPurchaseDeferred;
    }
    std::shared_ptr<PendingPurchase> pending(new PendingPurchase());
    pending->machine = machine; pending->user = user;
    pending->generation = found->second.generation;
    pending->request = *request; pending->response = *response;
    pending->request.callback_stream = 0; pending->response.callback_stream = 0;
    pending->record = record; pending->callback_price = callback_price;
    StreamPool* pool = GlobalData::stream_pool();
    Stream* continuation = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
    if (!continuation) {
        cMyTrace trace("cn_devil_contract::HandlePurchase", 0, 0);
        trace("reject goods=%u reason=continuation_acquire",
              static_cast<unsigned>(record.goods_no));
        RejectPurchase(pending); return kPurchaseDeferred;
    }
    pending->continuation.reset(new CStreamGuard(continuation, true));
    if (continuation->put_binary(&pending->record, sizeof(pending->record)) != 1) {
        cMyTrace trace("cn_devil_contract::HandlePurchase", 0, 0);
        trace("reject goods=%u reason=continuation_write",
              static_cast<unsigned>(record.goods_no));
        RejectPurchase(pending); return kPurchaseDeferred;
    }
    *pending->continuation->Get() << callback_price;
    pending->token = NextRequestToken(&found->second);
    cn_devil_contract_db::Message message;
    InitRequest(user, &found->second, &message,
                cn_devil_contract_db::kOperationPreparePurchase, service);
    message.request_token = pending->token;
    message.billing_txn = TransactionId(response);
    message.goods_no = record.goods_no; message.item_id = record.item_index;
    message.duration_days = days; message.price = static_cast<uint32_t>(callback_price);
    if (OrderId(request->wire.output.order_id, sizeof(request->wire.output.order_id))) {
        // The wire order field is 20 bytes while the DB message field is 21;
        // copying the destination size reads one byte past the wire field and
        // Order() then rejects the message because that stray byte is nonzero.
        std::memcpy(message.order_id, request->wire.output.order_id,
                    sizeof(request->wire.output.order_id));
    } else {
        // Some local CN IPG gateways leave the order text empty while still
        // returning a durable transaction ID. Use that ID as a deterministic
        // server-side idempotency key; the billing transaction remains the
        // authoritative proof and no client text is trusted.
        std::snprintf(message.order_id, sizeof(message.order_id), "%llu",
                      static_cast<unsigned long long>(message.billing_txn));
    }
    pending->request.user_uid = user->GetUID();
    pending->database_request = message;
    pending->created_at=Now();
    Purchases()[message.billing_txn] = pending;
    if (!QueuePurchase(*pending,Now())) {
        Purchases().erase(message.billing_txn);
        cMyTrace trace("cn_devil_contract::HandlePurchase", 0, 0);
        trace("reject goods=%u reason=queue service=%u days=%u price=%d txn=%llu",
              static_cast<unsigned>(record.goods_no), service, days, callback_price,
              static_cast<unsigned long long>(message.billing_txn));
        RejectPurchase(pending); return kPurchaseDeferred;
    }
    {
        cMyTrace trace("cn_devil_contract::HandlePurchase", 0, 0);
        trace("prepare goods=%u service=%u days=%u price=%d txn=%llu token=%u",
              static_cast<unsigned>(record.goods_no), service, days, callback_price,
              static_cast<unsigned long long>(message.billing_txn), pending->token);
    }
    TracePurchase("prepare",*pending);
    return kPurchaseDeferred;
}
bool BeginPurchasedDailyQuest(CUser*, uint32_t, uint32_t, int, uint16_t, uint8_t, const char*) {
    // Deprecated post-delivery hook: entitlement comes only from a verified receipt.
    return false;
}

bool ApplyDatabaseResult(CUser* user, const cn_devil_contract_db::Message& r) {
    const bool pack_purchase_reply =
        r.service_type == cn_devil_contract_db::kPackServiceType &&
        (r.operation == cn_devil_contract_db::kOperationPreparePurchase ||
         r.operation == cn_devil_contract_db::kOperationFinalizePurchase);
    if (!user || !user->getCurCharacR() || r.user_idx != user->GetUID() ||
        r.account_id != static_cast<uint32_t>(user->get_acc_id()) ||
        r.charac_no != static_cast<uint32_t>(user->getCurCharacNo()) ||
        r.server_group != CurrentServerGroup() ||
        (r.service_type >= cn_devil_contract_db::kServiceCount &&
         !pack_purchase_reply)) return false;
    SessionMap::iterator found = Sessions().find(r.user_idx);
    {
        cMyTrace trace("cn_devil_contract::ApplyDatabaseResult", 0, 0);
        trace("reply uid=%d op=%u result=%u txn=%llu sess=%d",
              static_cast<int>(r.user_idx), static_cast<unsigned>(r.operation),
              static_cast<unsigned>(r.result),
              static_cast<unsigned long long>(r.billing_txn),
              found != Sessions().end() ? 1 : 0);
    }
    if (found == Sessions().end() || !Current(user, found->second) || r.generation != found->second.generation) return false;
    Session& s = found->second;
    PurchaseMap::iterator expected_purchase=Purchases().find(r.billing_txn);
    if (expected_purchase!=Purchases().end() &&
        (r.operation==cn_devil_contract_db::kOperationPreparePurchase || r.operation==cn_devil_contract_db::kOperationFinalizePurchase)) {
        const PendingPurchase& p=*expected_purchase->second;
        if (!SamePurchaseOwner(p,user,s) || r.request_token!=p.database_request.request_token ||
            r.operation!=p.database_request.operation) return false;
    }
    if (r.result != cn_devil_contract_db::kResultDatabaseFailure) {
        if (!r.session_id || !ReadSnapshot(r, &s)) return false;
        s.lease = r.session_id;
        s.loaded = true;
        cMyTrace trace("cn_devil_contract::ApplyDatabaseResult", 0, 0);
        trace("loaded uid=%d lease=%llu gen=%u", static_cast<int>(r.user_idx),
              static_cast<unsigned long long>(s.lease), s.generation);
    }
    if ((r.operation==cn_devil_contract_db::kOperationOpen || r.operation==cn_devil_contract_db::kOperationRefresh) &&
        r.result==cn_devil_contract_db::kResultNeedConfirm) ConfirmRecoveredReceipt(s,r);

    PurchaseMap::iterator purchase_it = Purchases().end();
    for (PurchaseMap::iterator it = Purchases().begin(); it != Purchases().end(); ++it) {
        if (it->second->user == user && it->second->generation == s.generation &&
            it->second->database_request.billing_txn == r.billing_txn &&
            it->second->database_request.billing_txn != 0u) {
            purchase_it = it;
            break;
        }
    }
    if (purchase_it != Purchases().end() &&
        (r.operation == cn_devil_contract_db::kOperationPreparePurchase ||
         r.operation == cn_devil_contract_db::kOperationFinalizePurchase)) {
        std::shared_ptr<PendingPurchase> pending = purchase_it->second;
        pending->waiting=false;
        if (r.result == cn_devil_contract_db::kResultDatabaseFailure) {
            pending->retry_at = PurchaseRetryAt(*pending,Now());
            return true;
        }
        if (r.result == cn_devil_contract_db::kResultNeedConfirm ||
            r.result == cn_devil_contract_db::kResultPaymentPending) {
            if (r.operation == cn_devil_contract_db::kOperationFinalizePurchase) {
                pending->retry_at = PurchaseRetryAt(*pending,Now());
                ConfirmPurchase(*pending,Now());
                if (pending->wake_pending) (void)QueuePurchase(*pending,Now());
                return true;
            }
            pending->database_request = r;
            pending->database_request.operation =
                static_cast<uint8_t>(cn_devil_contract_db::kOperationFinalizePurchase);
            pending->database_request.result = cn_devil_contract_db::kResultRequest;
            pending->database_request.request_token = NextRequestToken(&s);
            pending->database_request.generation = s.generation;
            ResetForRequeue(&pending->database_request);
            ConfirmPurchase(*pending,Now());
            if (!QueuePurchase(*pending,Now())) {
                cMyTrace trace("cn_devil_contract::ApplyDatabaseResult", 0, 0);
                trace("finalize queue rejected txn=%llu",
                      static_cast<unsigned long long>(r.billing_txn));
            }
            return true;
        }
        if (r.result == cn_devil_contract_db::kResultSuccess &&
            (r.operation == cn_devil_contract_db::kOperationPreparePurchase ||
             r.operation == cn_devil_contract_db::kOperationFinalizePurchase)) {
            Purchases().erase(purchase_it);
            if (!pending->ui_released) (void)ResumeCommittedPurchase(pending, user);
            if (GlobalData::s_pIPGHelper) (void)GlobalData::s_pIPGHelper->IPGQuery(user);
            TracePurchase("complete",*pending);
            return Publish(user, s);
        }
        Purchases().erase(purchase_it);
        RejectPurchase(pending);
        return true;
    }
    if (r.result == cn_devil_contract_db::kResultDatabaseFailure) {
        s.retry_at = Now();
        std::map<unsigned int, PendingUse>::iterator p = s.pending.find(r.service_type);
        if (p != s.pending.end() && p->second.request.action_id == r.action_id) {
            // A persistent failure must not wedge the service button forever:
            // IsUsePending swallows every later click and blocks the gold
            // fallback. Give up after a few retries and fail the use so the
            // client surfaces an error and the next click starts fresh.
            if (++p->second.failures >= 3u) {
                PendingUse claimed = p->second; s.pending.erase(p);
                claimed.completion(user, false, claimed.context);
                Destroy(&claimed);
            } else {
                p->second.retry_at = Now();
            }
        }
        return true;
    }
    std::map<unsigned int, PendingUse>::iterator p = s.pending.find(r.service_type);
    if (r.operation == cn_devil_contract_db::kOperationConsume && p != s.pending.end() &&
        p->second.request.action_id == r.action_id) {
        PendingUse claimed = p->second; s.pending.erase(p);
        const bool granted = r.result == cn_devil_contract_db::kResultSuccess;
        // NOTE: no local used[] bump here — every DB reply already carries a
        // fresh Snapshot (HandleRequest line ~620) that ReadSnapshot applied
        // above, so used[] is already the post-consume truth.
        const bool committed = claimed.completion(user, granted, claimed.context);
        if (granted && !committed) QueueRefund(claimed);
        Destroy(&claimed);
    }
    const bool published = Publish(user, s);
    cn_devil_contract_effects::RecheckAutomaticStaminaRecovery(user);
    return published;
}

void Tick(uint32_t now) {
    for (SessionMap::iterator it = Sessions().begin(); it != Sessions().end();) {
        CUser* const user = G_CGameManager() ? G_CGameManager()->getUser(it->first, 0) : 0;
        if (!Current(user, it->second)) {
            for (std::map<unsigned int, PendingUse>::iterator p = it->second.pending.begin();
                 p != it->second.pending.end(); ++p) { QueueRefund(p->second); Destroy(&p->second); }
            SessionMap::iterator stale = it++; Sessions().erase(stale); continue;
        }
        Session& s = it->second;
        if (!s.lease) (void)QueueOpen(user, &s);
        else if (!s.loaded || now >= s.retry_at) (void)QueueRefresh(user, &s);
        for (std::map<unsigned int, PendingUse>::iterator p = s.pending.begin(); p != s.pending.end(); ++p) {
            if (now >= p->second.retry_at) { p->second.retry_at = NextRetry(now); (void)Queue(p->second.request); }
        }
        if (s.loaded) (void)Publish(user, s);
        ++it;
    }
}
void TickPendingPurchases(uint32_t now) {
    cn_devil_contract_effects::TickAutomaticStaminaRecovery(now);
    cn_blackdiamond::Tick(now);
    for (PurchaseMap::iterator it=Purchases().begin();it!=Purchases().end();) {
        PendingPurchase& pending=*it->second;
        CUser* user=G_CGameManager()?G_CGameManager()->getUser(pending.database_request.user_idx,0):0;
        SessionMap::iterator session=Sessions().find(pending.database_request.user_idx);
        if (session==Sessions().end() || !SamePurchaseOwner(pending,user,session->second)) {
            // Any durable prepared receipt survives transport/session loss.
            PurchaseMap::iterator stale=it++;Purchases().erase(stale);continue;
        }
        if (!pending.ui_released && now>=pending.created_at && now-pending.created_at>=kPurchaseUiTimeoutSeconds)
            ReleasePurchaseUi(pending,user);
        if (now>=pending.retry_at) {
            (void)QueuePurchase(pending,now);
            if (pending.database_request.operation==cn_devil_contract_db::kOperationFinalizePurchase)
                ConfirmPurchase(pending,now);
        }
        ++it;
    }
}
bool IsDailyQuestActive(const CUser* user, uint32_t) { return IsServiceActive(user, kDailyQuest); }
bool CanAcceptDailyQuest(CUser* user, int quest_id, uint32_t current_time) {
    if (!user || !cn_devil_contract_catalog::IsReady()) return true;
    int paired = 0;
    if (cn_devil_contract_catalog::FindOrdinaryDailyQuest(quest_id, &paired))
        return IsDailyQuestActive(user, current_time);
    if (!cn_devil_contract_catalog::FindDevilDailyQuest(quest_id, &paired)) return true;
    return !IsDoneOrDoingQuest(user->getCurCharacQuestR(), paired);
}

}  // namespace cn_devil_contract
