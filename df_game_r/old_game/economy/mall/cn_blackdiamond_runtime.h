#ifndef OLDSRV_CN_BLACKDIAMOND_RUNTIME_H_
#define OLDSRV_CN_BLACKDIAMOND_RUNTIME_H_
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include <stdint.h>
class CUser;class Stream;
namespace cerashop {struct CeraShopPurchaseRequest;}
namespace WongWork {namespace IPG {struct SIPGData;}}
namespace cn_blackdiamond {
void BeginSession(CUser* user);
void EndSession(CUser* user);
void Tick(uint32_t now);
bool HandleBuy(CUser* user,const cerashop::CeraShopPurchaseRequest& request);
bool IsCallback(Stream* stream);
bool HandleIpg(CUser* user,const WongWork::IPG::SIPGData* request,
               const WongWork::IPG::SIPGData* result,Stream* callback);
int DisplayMarker(CUser* user);
class Reply:public ISigDispatcher {
public:Reply();virtual ~Reply();virtual int dispatch_sig(CUser*,char*,int);
};
}
#endif
