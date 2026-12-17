#include "old_game/player/core/hidden_character_info_packet_dispatchers.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/hidden_character_info_protocol.h"

#include <stdint.h>

namespace {

bool SendEmptyHiddenCharacterInfoSnapshot(CUser* user) {
    if (!user) {
        return false;
    }
    PacketBuf storage;
    PacketGuard response(&storage);
    if (!hidden_character_info_protocol::
             BuildHiddenCharacterInfoSuccessResponse(response, 0, 0u)) {
        return false;
    }
    return user->Send(response) != 0;
}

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

}  // namespace

Dispatcher_CharacViewHiddenCharacInfo::
    Dispatcher_CharacViewHiddenCharacInfo()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_CharacViewHiddenCharacInfo::
    ~Dispatcher_CharacViewHiddenCharacInfo() {}

int Dispatcher_CharacViewHiddenCharacInfo::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    if (!hidden_character_info_protocol::
            ReadHiddenCharacterInfoRequest(packet)) {
        return 0;
    }

    // CLIENT_IDA_EVIDENCE: Client_HandleLoginResponse @0x00B027B9 always
    // requests CMD646 during character-selection initialization, and
    // Client_HandleHiddenCharacterInfoResponse @0x00B05920 explicitly accepts
    // success=1,count=0 as a complete empty snapshot.  This official server
    // tree has no hidden-character persistence owner, so its authoritative
    // hidden set is empty.  Publish that capability state without inventing
    // any per-character record or mutating the visible character list.
    if (!SendEmptyHiddenCharacterInfoSnapshot(user)) {
        return LineFunc(
            646,
            "virtual int Dispatcher_CharacViewHiddenCharacInfo::dispatch_sig(CUser*, PacketBuf&)",
            0,
            user ? user->get_acc_id() : 0);
    }
    return 0;
}

int Dispatcher_CharacViewHiddenCharacInfo::read(PacketBuf& packet,
                                                MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_CharacViewHiddenCharacInfo::process(CUser* user,
                                                   MSG_BASE& message,
                                                   ParamBase& param) {
    return ProcessUnused(user, message, param);
}
