#include "old_game/pvp/colosseum/pvp_colosseum_packet_dispatchers.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/colosseum/pvp_colosseum_request_contracts.h"

#include <stdint.h>

namespace {

const uint8_t kColosseumOwnerUnavailableError = 1u;

bool IsSupportedFailClosedCommand(int command_id) {
    return command_id == ENUM_CMDPACKET_REQUEST_COLOSSEUM_PURCHASE_TICKET ||
           command_id == ENUM_CMDPACKET_USE_PVP_DOLL_SKILL ||
           command_id == ENUM_CMDPACKET_DISJOINT_COLOSSEUM_ITEM;
}

void SendUnavailable(CUser* user, int command_id) {
    if (!user || !IsSupportedFailClosedCommand(command_id)) return;
    PacketBuf storage;
    if (storage.clear() == 0 ||
        storage.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        storage.put_byte(0) != 1 ||
        storage.put_byte(kColosseumOwnerUnavailableError) != 1 ||
        storage.finalize(true) == 0 || !storage.is_finallized() ||
        storage.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return;
    }
    PacketGuard response(&storage);
    (void)user->Send(response);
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

Dispatcher_RequestColosseumPurchaseTicket::
    Dispatcher_RequestColosseumPurchaseTicket()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RequestColosseumPurchaseTicket::
    ~Dispatcher_RequestColosseumPurchaseTicket() {}

int Dispatcher_RequestColosseumPurchaseTicket::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    pvp::colosseum::RequestColosseumPurchaseTicketRequest request = {};
    (void)pvp::colosseum::ReadRequestColosseumPurchaseTicket(
        packet, &request);
    SendUnavailable(user, ENUM_CMDPACKET_REQUEST_COLOSSEUM_PURCHASE_TICKET);
    return 0;
}

int Dispatcher_RequestColosseumPurchaseTicket::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RequestColosseumPurchaseTicket::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_UsePvpDollSkill::Dispatcher_UsePvpDollSkill()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_UsePvpDollSkill::~Dispatcher_UsePvpDollSkill() {}

int Dispatcher_UsePvpDollSkill::dispatch_sig(CUser* user,
                                             PacketBuf& packet) {
    pvp::colosseum::UsePvpDollSkillRequest request = {};
    (void)pvp::colosseum::ReadUsePvpDollSkillRequest(packet, &request);
    SendUnavailable(user, ENUM_CMDPACKET_USE_PVP_DOLL_SKILL);
    return 0;
}

int Dispatcher_UsePvpDollSkill::read(PacketBuf& packet,
                                     MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_UsePvpDollSkill::process(CUser* user,
                                        MSG_BASE& message,
                                        ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_DisjointColosseumItem::Dispatcher_DisjointColosseumItem()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_DisjointColosseumItem::~Dispatcher_DisjointColosseumItem() {}

int Dispatcher_DisjointColosseumItem::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    pvp::colosseum::DisjointColosseumItemRequest request = {};
    (void)pvp::colosseum::ReadDisjointColosseumItemRequest(packet, &request);
    SendUnavailable(user, ENUM_CMDPACKET_DISJOINT_COLOSSEUM_ITEM);
    return 0;
}

int Dispatcher_DisjointColosseumItem::read(PacketBuf& packet,
                                           MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_DisjointColosseumItem::process(CUser* user,
                                              MSG_BASE& message,
                                              ParamBase& param) {
    return ProcessUnused(user, message, param);
}
