#include "old_game/pvp/season/pvp_season_packet_dispatchers.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/season/pvp_season_request_contracts.h"

#include <stdint.h>

namespace {

const uint8_t kPvpSeasonOwnerUnavailableError = 1u;

void SendUnavailable(CUser* user, int command_id) {
    if (!user ||
        (command_id != ENUM_CMDPACKET_PVP_DAILY_WIN_COUNT &&
         command_id != ENUM_CMDPACKET_PVP_SEASON_REWARD)) {
        return;
    }
    PacketBuf storage;
    if (storage.clear() == 0 ||
        storage.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        storage.put_byte(0) != 1 ||
        storage.put_byte(kPvpSeasonOwnerUnavailableError) != 1 ||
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

Dispatcher_PvpDailyWinCount::Dispatcher_PvpDailyWinCount()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_PvpDailyWinCount::~Dispatcher_PvpDailyWinCount() {}

int Dispatcher_PvpDailyWinCount::dispatch_sig(CUser* user,
                                              PacketBuf& packet) {
    (void)pvp::season::ReadPvpDailyWinCountRequest(packet);
    SendUnavailable(user, ENUM_CMDPACKET_PVP_DAILY_WIN_COUNT);
    return 0;
}

int Dispatcher_PvpDailyWinCount::read(PacketBuf& packet,
                                      MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_PvpDailyWinCount::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_PvpSeasonReward::Dispatcher_PvpSeasonReward()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_PvpSeasonReward::~Dispatcher_PvpSeasonReward() {}

int Dispatcher_PvpSeasonReward::dispatch_sig(CUser* user,
                                             PacketBuf& packet) {
    pvp::season::PvpSeasonRewardRequest request = {};
    (void)pvp::season::ReadPvpSeasonRewardRequest(packet, &request);
    SendUnavailable(user, ENUM_CMDPACKET_PVP_SEASON_REWARD);
    return 0;
}

int Dispatcher_PvpSeasonReward::read(PacketBuf& packet,
                                     MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_PvpSeasonReward::process(CUser* user,
                                        MSG_BASE& message,
                                        ParamBase& param) {
    return ProcessUnused(user, message, param);
}
