#include "old_game/pvp/battlefield/timer_power_war_runtime.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/power_parameter_script.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/battlefield/battle_lifecycle_notification_protocol.h"
#include "old_game/pvp/battlefield/power_war_notification_protocol.h"
#include "old_game/pvp/battlefield/power_war_runtime.h"
#include "old_game/world/region/game_world.h"

#include <algorithm>
#include <cstdlib>
#include <limits.h>

namespace {

enum {
    kPowerWarVillage = 7,
    kTimerObjectGlobal = 0,
    kTimerObjectSystem = 2,
    kPowerUpCountdownTickSeconds = 5,
    kPowerSideA = 1,
    kPowerSideB = 2,
    kMaximumRandomSelectionAttempts = 10000,
};

int MinutesToSeconds(int minutes) {
    if (minutes <= 0 || minutes > INT_MAX / 60) {
        return 0;
    }
    return minutes * 60;
}

bool InsertTimer(int object_type, int message, int delay_seconds) {
    TimerQueue* const queue = G_TimerQueue();
    return queue && delay_seconds > 0 &&
           queue->InsertTimer(object_type,
                              0,
                              message,
                              delay_seconds,
                              0u,
                              0) != 0;
}

double ClampPowerUpPointModifier(double value) {
    const double kMaximumModifier = 0.9;
    const double kMinimumModifier = -0.9;
    return std::max(kMinimumModifier, std::min(kMaximumModifier, value));
}

int ClampSelectionCount(int value, size_t available) {
    if (value <= 0 || available == 0u) {
        return 0;
    }
    if (available < static_cast<size_t>(value)) {
        return static_cast<int>(available);
    }
    return value;
}

}  // namespace

// IDA_EA: 0x82688BE
// DEMANGLED: CPowerManager::SetPowerUpRemainTime(int)
void CPowerManager::SetPowerUpRemainTime(int remaining_time) {
    power_up_remain_time_ = remaining_time;
}

// IDA_EA: 0x863BDAC
// DEMANGLED: CPowerManager::GetPowerUpRemainTime(void)
int CPowerManager::GetPowerUpRemainTime() {
    return power_up_remain_time_;
}

// IDA_EA: 0x82688CC
// DEMANGLED: CPowerManager::SetPowerUpTimerPeriod(int)
void CPowerManager::SetPowerUpTimerPeriod(int period) {
    power_up_timer_period_ = period;
}

// IDA_EA: 0x863BDB8
// DEMANGLED: CPowerManager::GetPowerUpTimerPeriod(void)
int CPowerManager::GetPowerUpTimerPeriod() {
    return power_up_timer_period_;
}

// IDA_EA: 0x84801DA
// DEMANGLED: CPowerManager::GetPowerUserCount(char)
int CPowerManager::GetPowerUserCount(char power_side) {
    return power_side == 1 ? power_user_count_a_ : power_user_count_b_;
}

// IDA_EA: 0x84801FC
// DEMANGLED: CPowerManager::GetPowerWarPointInChannel(char)
int CPowerManager::GetPowerWarPointInChannel(char power_side) {
    return power_side == 1 ? channel_power_a_ : channel_power_b_;
}

// IDA_EA: 0x8480E78
// DEMANGLED: CPowerManager::GetPowerWarPoint(ENUM_POWER_SIDE_TYPE)
int CPowerManager::GetPowerWarPoint(ENUM_POWER_SIDE_TYPE power_side) {
    return static_cast<int>(power_side) == 1 ? power_a_ : power_b_;
}

namespace power_war_runtime {

bool StartEventRuntime() {
    CPowerManager* const manager = GlobalData::s_power_manager;
    CDataManager* const data_manager = G_CDataManager();
    GameWorld* const world = G_GameWorld();
    if (!manager || !data_manager || !world) {
        return false;
    }

    PacketGuard start_packet;
    PacketBuf* const packet_buffer = start_packet.get();
    if (!packet_buffer ||
        !battle_lifecycle_notification_protocol::
            BuildPowerWarStartNotification(*packet_buffer)) {
        return false;
    }

    const PowerParameterScript* const parameters =
        data_manager->get_power_war_parameter_script();
    if (!parameters) {
        return false;
    }

    manager->Init();
    world->CleanupPowerWarVillToStart();

    bool timer_state_valid = true;
    if (parameters->value_30 > 0) {
        timer_state_valid =
            TimerRefreshPowerWarProcessInfo::RegisterNextTimer(
                parameters->value_30);
    }

    const int generation_seconds = MinutesToSeconds(parameters->value_48);
    if (generation_seconds > 0) {
        manager->SetPowerUpRemainTime(generation_seconds);
        manager->SetPowerUpTimerPeriod(0);
        timer_state_valid =
            TimerGeneratePowerUp::RegisterNextTimer(generation_seconds) &&
            timer_state_valid;
        if (!parameters->values_20.empty()) {
            timer_state_valid =
                TimerGeneratePowerUpNotiTime::RegisterNextTimer(
                    kPowerUpCountdownTickSeconds) &&
                timer_state_valid;
        }
    }

    if (!timer_state_valid) {
        return false;
    }
    return world->send_all(start_packet);
}

}  // namespace power_war_runtime

int TimerRefreshPowerWarProcessInfo::dispatch_sig(int,
                                                   int,
                                                   unsigned int) {
    if (!CPowerManager::IsPowerWarEventOn()) {
        return 1;
    }
    GameWorld* const world = G_GameWorld();
    const PowerParameterScript* const parameters =
        G_CDataManager()->get_power_war_parameter_script();
    if (!world || !parameters || parameters->value_30 <= 0) {
        return 1;
    }
    world->OnRefreshPowerWarProcessInfo();
    RegisterNextTimer(parameters->value_30);
    return 1;
}

bool TimerRefreshPowerWarProcessInfo::RegisterNextTimer(int delay_seconds) {
    return InsertTimer(kTimerObjectGlobal,
                       power_war_runtime::kRefreshProcessInfoTimerMessage,
                       delay_seconds);
}

int TimerGeneratePowerUpNotiTime::dispatch_sig(int,
                                                int,
                                                unsigned int) {
    CPowerManager* const manager = GlobalData::s_power_manager;
    const PowerParameterScript* const parameters =
        G_CDataManager()->get_power_war_parameter_script();
    if (!manager || !parameters || !CPowerManager::IsPowerWarEventOn() ||
        parameters->values_20.empty()) {
        return 1;
    }

    int notification_index = manager->GetPowerUpTimerPeriod();
    if (notification_index < 0 ||
        static_cast<size_t>(notification_index) >=
            parameters->values_20.size()) {
        manager->SetPowerUpTimerPeriod(0);
        return 1;
    }

    const int remaining_time =
        manager->GetPowerUpRemainTime() - kPowerUpCountdownTickSeconds;
    manager->SetPowerUpRemainTime(remaining_time);

    const int notification_time =
        parameters->values_20[static_cast<size_t>(notification_index)];
    bool keep_timer = true;
    if (notification_time >= remaining_time &&
        SendNotificationTime(notification_time)) {
        ++notification_index;
        manager->SetPowerUpTimerPeriod(notification_index);
        if (static_cast<size_t>(notification_index) >=
            parameters->values_20.size()) {
            manager->SetPowerUpTimerPeriod(0);
            keep_timer = false;
        }
    }

    if (keep_timer) {
        RegisterNextTimer(kPowerUpCountdownTickSeconds);
    }
    return 1;
}

bool TimerGeneratePowerUpNotiTime::SendNotificationTime(int remaining_time) {
    PacketGuard packet;
    PacketBuf* const packet_buffer = packet.get();
    GameWorld* const world = G_GameWorld();
    if (!packet_buffer || !world ||
        !power_war_notification_protocol::
            BuildPowerWarPowerUpTimeNotification(
                *packet_buffer, static_cast<int32_t>(remaining_time))) {
        return false;
    }
    world->send_to_vill(kPowerWarVillage, packet);
    return true;
}

bool TimerGeneratePowerUpNotiTime::RegisterNextTimer(int delay_seconds) {
    return InsertTimer(kTimerObjectSystem,
                       power_war_runtime::kNotifyPowerUpTimeTimerMessage,
                       delay_seconds);
}

int TimerGeneratePowerUp::dispatch_sig(int, int, unsigned int) {
    CPowerManager* const manager = GlobalData::s_power_manager;
    const PowerParameterScript* const parameters =
        G_CDataManager()->get_power_war_parameter_script();
    GameWorld* const world = G_GameWorld();
    if (!manager || !parameters || !world ||
        !CPowerManager::IsPowerWarEventOn()) {
        return 1;
    }

    const int generation_seconds = MinutesToSeconds(parameters->value_48);
    if (generation_seconds <= 0) {
        return 1;
    }
    manager->SetPowerUpRemainTime(generation_seconds);
    manager->SetPowerUpTimerPeriod(0);
    if (!parameters->values_20.empty()) {
        TimerGeneratePowerUpNotiTime::RegisterNextTimer(
            kPowerUpCountdownTickSeconds);
    }
    RegisterNextTimer(generation_seconds);

    world->CancelPowerUp();
    power_a_candidates_.clear();
    power_b_candidates_.clear();

    const int point_modifier = parameters->value_a8;
    const int power_a_channel_point =
        manager->GetPowerWarPointInChannel(static_cast<char>(kPowerSideA));
    const int power_b_channel_point =
        manager->GetPowerWarPointInChannel(static_cast<char>(kPowerSideB));
    if (point_modifier == 0 || power_a_channel_point == 0 ||
        power_b_channel_point == 0) {
        SendPowerUpInfo(0, 0);
        return 1;
    }

    const int power_a_point = manager->GetPowerWarPoint(
        static_cast<ENUM_POWER_SIDE_TYPE>(kPowerSideA));
    const int power_b_point = manager->GetPowerWarPoint(
        static_cast<ENUM_POWER_SIDE_TYPE>(kPowerSideB));
    const double power_a_modifier = ClampPowerUpPointModifier(
        (static_cast<double>(power_b_point) -
         static_cast<double>(power_a_point)) /
        static_cast<double>(point_modifier));
    const double power_b_modifier = ClampPowerUpPointModifier(
        (static_cast<double>(power_a_point) -
         static_cast<double>(power_b_point)) /
        static_cast<double>(point_modifier));
    const double power_up_ratio =
        static_cast<double>(parameters->value_1c) / 100.0;

    int power_a_count = static_cast<int>(
        static_cast<double>(manager->GetPowerUserCount(
            static_cast<char>(kPowerSideB))) *
        power_up_ratio *
        (static_cast<double>(power_b_channel_point) /
         static_cast<double>(power_a_channel_point)) *
        (1.0 + power_a_modifier));
    int power_b_count = static_cast<int>(
        static_cast<double>(manager->GetPowerUserCount(
            static_cast<char>(kPowerSideA))) *
        power_up_ratio *
        (static_cast<double>(power_a_channel_point) /
         static_cast<double>(power_b_channel_point)) *
        (1.0 + power_b_modifier));

    world->GetPowerUpDomain(power_a_candidates_, power_b_candidates_);
    power_a_count =
        ClampSelectionCount(power_a_count, power_a_candidates_.size());
    power_b_count =
        ClampSelectionCount(power_b_count, power_b_candidates_.size());

    GeneratePowerUp(power_a_candidates_, power_a_count);
    GeneratePowerUp(power_b_candidates_, power_b_count);
    SendPowerUpInfo(power_a_count, power_b_count);
    return 1;
}

void TimerGeneratePowerUp::GeneratePowerUp(std::vector<CUser*>& candidates,
                                            int requested_count) {
    if (requested_count <= 0 || candidates.empty()) {
        std::vector<CUser*> selected;
        G_GameWorld()->SendPowerUpList(
            static_cast<ENUM_POWER_UP_ACTIVATE_TYPE>(1), selected);
        return;
    }

    std::vector<CUser*> selected;
    int attempt_count = 0;
    while (static_cast<int>(selected.size()) < requested_count &&
           attempt_count <= kMaximumRandomSelectionAttempts) {
        const size_t index =
            static_cast<size_t>(std::rand()) % candidates.size();
        CUser* const user = candidates[index];
        if (user && !user->IsPowerUp()) {
            user->SetPowerUp(true);
            selected.push_back(user);
        }
        ++attempt_count;
    }
    G_GameWorld()->SendPowerUpList(
        static_cast<ENUM_POWER_UP_ACTIVATE_TYPE>(1), selected);
}

bool TimerGeneratePowerUp::SendPowerUpInfo(int power_a_count,
                                            int power_b_count) {
    PacketGuard packet;
    PacketBuf* const packet_buffer = packet.get();
    GameWorld* const world = G_GameWorld();
    if (!packet_buffer || !world ||
        !power_war_notification_protocol::
            BuildPowerWarPowerUpInfoNotification(
                *packet_buffer,
                static_cast<int32_t>(power_a_count),
                static_cast<int32_t>(power_b_count))) {
        return false;
    }
    world->send_to_vill(kPowerWarVillage, packet);
    return true;
}

bool TimerGeneratePowerUp::RegisterNextTimer(int delay_seconds) {
    return InsertTimer(kTimerObjectSystem,
                       power_war_runtime::kGeneratePowerUpTimerMessage,
                       delay_seconds);
}

int TimerCheckPowerWarAbuser::dispatch_sig(int, int, unsigned int) {
    if (CPowerManager::IsPowerWarEventOn()) {
        G_GameWorld()->OnBanAbuserFromPowerWar();
        RegisterNextTimer(60);
    }
    return 1;
}

bool TimerCheckPowerWarAbuser::RegisterNextTimer(int delay_seconds) {
    return InsertTimer(kTimerObjectSystem,
                       power_war_runtime::kCheckAbuserTimerMessage,
                       delay_seconds);
}
