#include "old_game/dungeon/instance/packet_dispatcher_break_trap_result.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/instance/break_trap_result_protocol.h"
#include "old_game/dungeon/instance/time_spiral_runtime.h"
#include "old_game/player/core/cuser.h"

namespace {

const unsigned char kGenericInvalidTrapContext = 19;

bool IsExactEmptyBreakTrapResultRequest(PacketBuf& packet) {
    // The target senders have no business payload: the declared semantic frame is
    // exactly the CS header.  Do not probe the bound buffer's physical tail
    // here; inbound decryption deliberately leaves cipher-block padding after
    // that semantic frame.
    if (packet.get_index() != static_cast<int>(sizeof(CS_Header))) {
        return false;
    }

    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
           header->type == ENUM_CMDPACKET_BREAK_TRAP_RESULT &&
           header->length == sizeof(CS_Header);
}

void SendInvalidTrapContext(CUser* user) {
    if (user) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_BREAK_TRAP_RESULT,
                                 kGenericInvalidTrapContext);
    }
}

bool SendBreakTrapResultSuccess(
        CUser* user,
        const time_spiral::BreakTrapSelection& selection) {
    if (!user) {
        return false;
    }

    PacketGuard response;
    const break_trap_result_protocol::SuccessBody body(
        selection.target_x, selection.target_y, selection.result);
    if (!break_trap_result_protocol::BuildSuccessPacket(response, body)) {
        return false;
    }
    return user->Send(response) != 0;
}

}  // namespace

Dispatcher_BreakTrapResult::Dispatcher_BreakTrapResult()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(5)>() {}

Dispatcher_BreakTrapResult::~Dispatcher_BreakTrapResult() {}

int Dispatcher_BreakTrapResult::check_state(CUser* user, PacketBuf& packet) {
    // dispatch_template invokes check_state before read().  Defer malformed
    // frames to read() so wire errors cannot be disguised as an ordinary
    // business failure; only an already-proven exact frame gets a state
    // failure envelope here.
    if (!IsExactEmptyBreakTrapResultRequest(packet)) return 0;
    if (!user || user->get_state() != 5 || user->is_fighting() == 0) {
        SendInvalidTrapContext(user);
        return 1;
    }
    return 0;
}

int Dispatcher_BreakTrapResult::dispatch_sig(CUser* user,
                                                PacketBuf& packet) {
    (void)packet;
    time_spiral::BreakTrapSelection selection;
    if (time_spiral::SelectOrReplay(user, &selection)) {
        // SelectOrReplay keeps the chosen route replayable.  If packet
        // allocation, serialization, or Send fails, a repeated exact request
        // receives the same selection instead of drawing a second route.
        (void)SendBreakTrapResultSuccess(user, selection);
        return 0;
    }

    // The 0828 failure envelope is proven, but its TimeSpiral-specific code
    // is not.  Use the server's existing generic invalid-context code without
    // claiming it as a recovered mechanism-specific value.
    SendInvalidTrapContext(user);
    return 0;
}

int Dispatcher_BreakTrapResult::read(PacketBuf& packet, MSG_BASE& message) {
    (void)message;
    return IsExactEmptyBreakTrapResultRequest(packet) ? 0 : 1;
}

int Dispatcher_BreakTrapResult::process(CUser* user,
                                          MSG_BASE& message,
                                          ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
