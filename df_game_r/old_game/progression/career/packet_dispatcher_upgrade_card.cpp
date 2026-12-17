#include "old_game/progression/career/packet_dispatcher_upgrade_card.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/career/monster_card_upgrade_command_protocol.h"
#include "old_game/progression/career/monster_card_upgrade_runtime.h"

namespace {

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

bool SendFailure(CUser* user, uint8_t error) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !monster_card_upgrade_protocol::
             BuildUpgradeCardFailureResponse(*response.get(), error)) {
        return false;
    }
    return user->Send(response) == 1;
}

}  // namespace

Dispatcher_UpgradeCard::Dispatcher_UpgradeCard()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_UpgradeCard::~Dispatcher_UpgradeCard() {}

int Dispatcher_UpgradeCard::dispatch_sig(CUser* user, PacketBuf& packet) {
    monster_card_upgrade_protocol::UpgradeCardRequest request;
    if (!monster_card_upgrade_protocol::ReadUpgradeCardRequest(
            packet, &request)) {
        // A malformed, truncated or overlong body is not a target CMD604
        // request.  Do not acknowledge it as the supported-but-unavailable
        // operation below.
        return 0;
    }
    const int error = monster_card_upgrade_runtime::Execute(user, request);
    if (error != 0 && !SendFailure(user, static_cast<uint8_t>(error))) {
        LogManager::logFormat(
            1,
            "packet_dispatcher_upgrade_card.cpp",
            "Dispatcher_UpgradeCard::dispatch_sig(CUser*,PacketBuf&)",
            __LINE__,
            "CMD604 failure response build/send failed error=%d", error);
    }
    return 0;
}

int Dispatcher_UpgradeCard::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_UpgradeCard::process(CUser* user,
                                    MSG_BASE& message,
                                    ParamBase& param) {
    return ProcessUnused(user, message, param);
}
