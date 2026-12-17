#include "old_game/dungeon/raid/raid_reward_packet_dispatchers.h"
#include "old_game/dungeon/raid/raid_progress_service.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_phase_result_service.h"
#include "old_game/dungeon/raid/raid_reward_packet_protocol.h"
#include "old_game/player/core/cuser.h"

#include <stdint.h>

namespace {

const uint8_t kRaidRewardOwnerUnavailable =
    static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED);

bool SendRaidEntryCostInfoUnavailable(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !raid_reward_protocol::BuildRaidEntryCostInfoResponse(
            *response.get(), false, kRaidRewardOwnerUnavailable)) {
        return false;
    }
    return user->Send(response) != 0;
}

bool SendRaidMovieSkipUnavailable(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !raid_reward_protocol::BuildRaidMovieSkipResponse(
            *response.get(), false, kRaidRewardOwnerUnavailable)) {
        return false;
    }
    return user->Send(response) != 0;
}

bool SendRaidRewardCardUnavailable(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !raid_reward_protocol::BuildSelectRaidRewardCardResponse(
            *response.get(),
            false,
            kRaidRewardOwnerUnavailable,
            kRaidRewardOwnerUnavailable)) {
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

int Dispatcher_RaidSetSymbol::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (packet.get_len() - packet.get_index() != 9) return 0;
    int symbol = 0, amount = 0;
    char operation = 0;
    if (packet.get_int(symbol) != 1 || packet.get_int(amount) != 1 ||
        packet.get_byte(operation) != 1 || !packet.is_read_complete()) return 0;
    (void)raid::HandleRaidEnergySymbol(user, symbol, amount, static_cast<unsigned char>(operation));
    return 0;
}

Dispatcher_RaidEntryCostInfo::Dispatcher_RaidEntryCostInfo()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RaidEntryCostInfo::~Dispatcher_RaidEntryCostInfo() {}

int Dispatcher_RaidEntryCostInfo::dispatch_sig(CUser* user,
                                                PacketBuf& packet) {
    raid_reward_protocol::RaidEntryCostInfoRequest request;
    const bool exact_target_request =
        raid_reward_protocol::ReadRaidEntryCostInfoRequest(packet, &request);
    (void)exact_target_request;

    // P1 fail-closed: DNF12 proves the one-byte request and NOTI597 wire, but
    // not the entry-cost inventory owner, item identity, reservation boundary,
    // party-wide atomic consume, rollback or reconnect recovery.  Never mutate
    // inventory or Raid state from the 86JP reference assumptions.
    (void)SendRaidEntryCostInfoUnavailable(user);
    return 0;
}

int Dispatcher_RaidEntryCostInfo::read(PacketBuf& packet,
                                       MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RaidEntryCostInfo::process(CUser* user,
                                          MSG_BASE& message,
                                          ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_RaidMovieSkip::Dispatcher_RaidMovieSkip()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RaidMovieSkip::~Dispatcher_RaidMovieSkip() {}

int Dispatcher_RaidMovieSkip::dispatch_sig(CUser* user,
                                            PacketBuf& packet) {
    raid_reward_protocol::RaidMovieSkipRequest request;
    const bool exact_target_request =
        raid_reward_protocol::ReadRaidMovieSkipRequest(packet, &request);
    const bool accepted = exact_target_request && raid::HandleRaidResultMovie(user, request.movie_state);
    if (!accepted) (void)SendRaidMovieSkipUnavailable(user);
    else {
        PacketGuard response;
        if (response.get() && raid_reward_protocol::BuildRaidMovieSkipResponse(*response.get(), true, 0))
            user->Send(response);
    }
    return 0;
}

int Dispatcher_RaidMovieSkip::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RaidMovieSkip::process(CUser* user,
                                      MSG_BASE& message,
                                      ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_SelectRaidRewardCard::Dispatcher_SelectRaidRewardCard()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_SelectRaidRewardCard::~Dispatcher_SelectRaidRewardCard() {}

int Dispatcher_SelectRaidRewardCard::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    raid_reward_protocol::RaidRewardCardSelectionRequest request;
    const bool exact_target_request =
        raid_reward_protocol::ReadRaidRewardCardSelectionRequest(
            packet, &request);
    const bool accepted = exact_target_request && raid::HandleRaidRewardSelection(
        user, request.operation_code, request.card_index);
    if (!accepted) (void)SendRaidRewardCardUnavailable(user);
    else {
        PacketGuard response;
        if (response.get() && raid_reward_protocol::BuildSelectRaidRewardCardResponse(*response.get(), true, 0, 0))
            user->Send(response);
    }
    return 0;
}

int Dispatcher_SelectRaidRewardCard::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_SelectRaidRewardCard::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    return ProcessUnused(user, message, param);
}
