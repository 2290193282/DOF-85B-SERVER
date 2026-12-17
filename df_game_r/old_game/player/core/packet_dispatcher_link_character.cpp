#include "old_game/player/core/packet_dispatcher_link_character.h"

#include "common/manager/global_tools.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "old_game/player/core/character_link_command_protocol.h"
#include "old_game/player/core/cuser.h"


namespace {

const uint8_t kLinkOperationFailed = 1u;

bool IsCharacterListAvailable(CUser* user) {
    return user->get_state() == 2 &&
           !static_cast<unsigned char>(user->isLocked4DataLoad()) &&
           !static_cast<unsigned char>(user->isLockedCreateCharac()) &&
           !static_cast<unsigned char>(user->isLockedDeleteCharac());
}

}  // namespace

Dispatcher_ConnectLinkCharacter::Dispatcher_ConnectLinkCharacter()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_ConnectLinkCharacter::~Dispatcher_ConnectLinkCharacter() {}

int Dispatcher_ConnectLinkCharacter::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    character_link_protocol::ConnectLinkCharacterRequest request;
    if (!user ||
        !character_link_protocol::ReadConnectLinkCharacterRequest(
            packet, request)) {
        return LineFunc(
            __LINE__,
            "Dispatcher_ConnectLinkCharacter::dispatch_sig(CUser*,PacketBuf&)",
            0,
            0);
    }

    // CLIENT_IDA_EVIDENCE: DNF12 sender 0x01E07580 writes selected slot A/B
    // then the two selected grow-type bytes.  Registered CMD312 handler
    // 0x00AFFA00 consumes only the common result byte; success has no tail.
    if (!IsCharacterListAvailable(user) ||
        !user->ConnectLinkCharacters(request.first_slot,
                                     request.second_slot,
                                     request.first_grow_type,
                                     request.second_grow_type)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_CONNECT_LINK_CHARAC,
                                 kLinkOperationFailed);
        return 0;
    }

    // The success packet is emitted only by signal-824's Inter owner after
    // the dedicated DB worker reply passes session and slot-identity checks.
    return 0;
}

int Dispatcher_ConnectLinkCharacter::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_ConnectLinkCharacter::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_DisconnectLinkCharacter::Dispatcher_DisconnectLinkCharacter()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_DisconnectLinkCharacter::~Dispatcher_DisconnectLinkCharacter() {}

int Dispatcher_DisconnectLinkCharacter::dispatch_sig(CUser* user,
                                                      PacketBuf& packet) {
    character_link_protocol::DisconnectLinkCharacterRequest request;
    if (!user ||
        !character_link_protocol::ReadDisconnectLinkCharacterRequest(
            packet, request)) {
        return LineFunc(
            __LINE__,
            "Dispatcher_DisconnectLinkCharacter::dispatch_sig(CUser*,PacketBuf&)",
            0,
            0);
    }

    // CLIENT_IDA_EVIDENCE: DNF12 sender 0x01E082C0 writes exactly the two
    // linked-character slots.  Registered CMD313 handler 0x00AFFA60 reads
    // no success tail.
    if (!IsCharacterListAvailable(user) ||
        !user->DisconnectLinkCharacters(request.first_slot,
                                        request.second_slot)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISCONNECT_LINK_CHARAC,
                                 kLinkOperationFailed);
        return 0;
    }

    // See CMD312 above: a queued request is not yet a successful operation.
    return 0;
}

int Dispatcher_DisconnectLinkCharacter::read(PacketBuf& packet,
                                             MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_DisconnectLinkCharacter::process(CUser* user,
                                                MSG_BASE& message,
                                                ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
