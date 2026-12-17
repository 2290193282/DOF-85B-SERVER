#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_DREAM_AVATAR_BIND_RUNTIME_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_DREAM_AVATAR_BIND_RUNTIME_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "old_game/appearance/avatar/dream_avatar_bind_protocol.h"

#include <stdint.h>

class CUser;
namespace dream_avatar_bind_db { struct Result; }

namespace dream_avatar_bind {

// Packet, clock, teardown and DB callbacks run on the native gameplay owner.
// QueueApply is only a queued intent: no live mutation occurs before its ACK.
bool Handle(CUser* user, const dream_avatar_bind_protocol::Request& request);
bool HasPendingUser(int user_idx);
void EndSession(CUser* user);
// Only after native reset has unbound the old selected character and every
// old UpdateData/cache save has finished. This never finalizes a DB intent.
bool ReleaseAfterInventoryUnbound(CUser* user);
void Tick(uint32_t now_seconds);
void OnDatabaseResult(const dream_avatar_bind_db::Result& result);

class InterDreamAvatarBind : public TaiwanInterfaceInterDispatcher {
public:
    InterDreamAvatarBind();
    virtual ~InterDreamAvatarBind();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace dream_avatar_bind

#endif
