#include "old_game/appearance/avatar/packet_dispatcher_get_avatar_spec_event.h"

#include "common/manager/global_tools.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/appearance/avatar/avatar_spec_event_protocol.h"
#include "old_game/player/core/cuser.h"

namespace {

const char kReadSignature[] =
    "virtual int Dispatcher_GetAvatarSpecEvent::read(PacketBuf&, MSG_BASE&)";

avatar_spec_event::RequestProvider g_avatar_spec_event_request_provider = 0;

}  // namespace

template class IPacketDispatcher<MSG_GET_AVATAR_SPEC_EVENT,
                                 stGetAvatarSpecEvent,
                                 static_cast<ch_state>(0)>;

MSG_GET_AVATAR_SPEC_EVENT::MSG_GET_AVATAR_SPEC_EVENT() : MSG_BASE() {}

stGetAvatarSpecEvent::stGetAvatarSpecEvent()
    : ParamBase(), is_success(0u), error_code(1u) {}

stGetAvatarSpecEvent::~stGetAvatarSpecEvent() {}

namespace avatar_spec_event {

bool SetRequestProvider(RequestProvider provider) {
    if (g_avatar_spec_event_request_provider && provider &&
        g_avatar_spec_event_request_provider != provider) {
        return false;
    }
    g_avatar_spec_event_request_provider = provider;
    return true;
}

RequestProvider GetRequestProvider() {
    return g_avatar_spec_event_request_provider;
}

}  // namespace avatar_spec_event

Dispatcher_GetAvatarSpecEvent::Dispatcher_GetAvatarSpecEvent()
    : IPacketDispatcher<MSG_GET_AVATAR_SPEC_EVENT,
                        stGetAvatarSpecEvent,
                        static_cast<ch_state>(0)>() {}

Dispatcher_GetAvatarSpecEvent::~Dispatcher_GetAvatarSpecEvent() {}

int Dispatcher_GetAvatarSpecEvent::read(PacketBuf& packet,
                                         MSG_BASE& message) {
    (void)message;
    return avatar_spec_event::ReadGetAvatarSpecEventRequest(packet)
               ? 0
               : LineFunc(634, kReadSignature, 0, 0);
}

int Dispatcher_GetAvatarSpecEvent::process(CUser* user,
                                            MSG_BASE& message,
                                            ParamBase& param) {
    (void)message;
    stGetAvatarSpecEvent& result =
        static_cast<stGetAvatarSpecEvent&>(param);
    result.is_success = 0u;
    result.error_code = 1u;

    avatar_spec_event::RequestProvider const provider =
        avatar_spec_event::GetRequestProvider();
    if (provider && user) {
        uint8_t provider_error = 1u;
        result.is_success = provider(user, &provider_error) ? 1u : 0u;
        result.error_code = provider_error;
    }
    return 0;
}

void Dispatcher_GetAvatarSpecEvent::send(CUser* user, ParamBase& param) {
    if (!user) {
        return;
    }

    const stGetAvatarSpecEvent& result =
        static_cast<const stGetAvatarSpecEvent&>(param);
    PacketGuard response;
    if (!avatar_spec_event::BuildGetAvatarSpecEventResponse(
            response, result.is_success != 0u, result.error_code)) {
        return;
    }
    user->Send(response);
}
