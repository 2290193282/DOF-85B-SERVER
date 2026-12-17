#include "old_game/appearance/knight_shield/knight_shield_dispatcher.h"

#include "common/manager/global_tools.h"
#include "infra/network/packet/packet_buf.h"
#include "old_game/appearance/knight_shield/knight_shield_protocol.h"
#include "old_game/appearance/knight_shield/knight_shield_runtime.h"
#include "old_game/player/core/cuser.h"


Dispatcher_ChangeDeckInfo::Dispatcher_ChangeDeckInfo()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

Dispatcher_ChangeDeckInfo::~Dispatcher_ChangeDeckInfo() {}

int Dispatcher_ChangeDeckInfo::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }
    knight_shield::Deck candidate;
    const knight_shield::DeckChangeReadResult read_result =
        knight_shield::ReadDeckChangeRequest(packet, candidate);
    if (read_result != knight_shield::DECK_CHANGE_READ_SUCCESS) {
        return LineFunc(
            65801,
            "virtual int Dispatcher_ChangeDeckInfo::dispatch_sig(CUser*,PacketBuf&)",
            0,
            0);
    }
    knight_shield::RequestDeckChange(user, candidate);
    return 0;
}

int Dispatcher_ChangeDeckInfo::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_ChangeDeckInfo::process(CUser* user,
                                       MSG_BASE& message,
                                       ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
