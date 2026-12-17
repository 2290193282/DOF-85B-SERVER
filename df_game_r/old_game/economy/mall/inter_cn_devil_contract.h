#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_INTER_CN_DEVIL_CONTRACT_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_INTER_CN_DEVIL_CONTRACT_H_

#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

class Inter_CnDevilContract : public ISigDispatcher {
public:
    Inter_CnDevilContract();
    virtual ~Inter_CnDevilContract();

    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(Inter_CnDevilContract) == 0x04u,
              "CN DevilContract Inter dispatcher must remain base-only");
#endif

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_INTER_CN_DEVIL_CONTRACT_H_
