#ifndef OLDSRV_NAME_TAG_RUNTIME_H_
#define OLDSRV_NAME_TAG_RUNTIME_H_
#include "old_game/appearance/fashion/name_tag_policy.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
class CUser;
class CCeraShopGoods;
class ItemVendingMachine;
class PacketGuard;
struct stCeraShopIPGRequest_t;
namespace WongWork { namespace IPG { struct SIPGData; } }
namespace name_tag {
enum PurchaseFlow { kNotOwned = 0, kDeferred = 1, kCommitted = 2 };
bool IsNameTag(uint32_t item_id);
void BeginSession(CUser* user);
name_tag_policy::State Snapshot(CUser* user);
bool CanPurchase(CUser* user, const CCeraShopGoods* goods);
PurchaseFlow InterceptPurchase(ItemVendingMachine* machine, CUser* user,
    WongWork::IPG::SIPGData* request, WongWork::IPG::SIPGData* response,
    const stCeraShopIPGRequest_t& record, int callback_price);
void Publish(CUser* user, bool purchase_notice);
class Reply : public ISigDispatcher {
public:
    virtual int dispatch_sig(CUser* user, char* payload, int size);
};
}  // namespace name_tag
#endif
