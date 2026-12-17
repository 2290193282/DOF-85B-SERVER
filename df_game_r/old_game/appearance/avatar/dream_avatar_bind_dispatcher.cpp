#include "old_game/appearance/avatar/dream_avatar_bind_dispatcher.h"

#include "old_game/appearance/avatar/dream_avatar_bind_protocol.h"
#include "old_game/appearance/avatar/dream_avatar_bind_runtime.h"
#include "old_game/player/core/cuser.h"
#include "common/manager/global_data.h"
#include "infra/security/policy/secu_protection_field_abi.h"


Dispatcher_DreamAvatarBind::Dispatcher_DreamAvatarBind()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}


Dispatcher_DreamAvatarBind::~Dispatcher_DreamAvatarBind() {}


int Dispatcher_DreamAvatarBind::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || !user->getCurCharacR() || user->IsProgLogout()) return 0;
    // Preserve the account-protection boundary used by the native avatar
    // composition owner; eight-item binding is not a protection bypass.
    if (!GlobalData::s_pSecuProtectionField ||
        GlobalData::s_pSecuProtectionField->Check(user,
            static_cast<SECURITY_PROTCTION>(18)) != 0) {
        (void)dream_avatar_bind_protocol::SendFailure(user, 1u);
        return 0;
    }
    dream_avatar_bind_protocol::Request request = {};
    if (!dream_avatar_bind_protocol::ReadRequest(packet, &request)) {
        (void)dream_avatar_bind_protocol::SendFailure(user, 1u);
        return 0;
    }
    (void)dream_avatar_bind::Handle(user, request);
    return 0;
}
