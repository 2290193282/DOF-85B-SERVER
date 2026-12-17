#ifndef OLDSRV_MONSTER_CARD_UPGRADE_RUNTIME_H_
#define OLDSRV_MONSTER_CARD_UPGRADE_RUNTIME_H_

class CUser;
namespace monster_card_upgrade_protocol { struct UpgradeCardRequest; }

namespace monster_card_upgrade_runtime {
// Returns a native CMD604 error code (zero means response and notifications
// were queued). The one attempt is prepared and committed on the game thread.
int Execute(CUser* user,
            const monster_card_upgrade_protocol::UpgradeCardRequest& request);
}

#endif
