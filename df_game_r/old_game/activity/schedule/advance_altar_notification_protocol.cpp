#include "old_game/activity/schedule/advance_altar_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace advancealtar {
namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

template <typename T>
bool PutExact(PacketGuard& packet, const T& value, int expected_size) {
    return static_cast<int>(sizeof(T)) == expected_size &&
           packet.put_binary(reinterpret_cast<const char*>(&value),
                             expected_size) == 1;
}

bool IsCountRepresentable(size_t count) {
    return count <= static_cast<size_t>(INT_MAX);
}

}  // namespace

bool BuildStageInfoNotification(PacketGuard& destination,
                                int32_t stage_index,
                                int32_t stage_difficulty) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_STAGE_INFO) != 1 ||
        scratch.put_int(stage_index) != 1 ||
        scratch.put_int(stage_difficulty) != 1) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildStartMapNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarMapInfo& map_info,
    const std::vector<_PhaseSummary>& phases,
    const std::vector<_MapMonsterSummary>& monsters) {
    if (!destination.get() || !IsCountRepresentable(phases.size()) ||
        !IsCountRepresentable(monsters.size())) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_START_MAP) != 1 ||
        !PutExact(scratch, map_info, 20) ||
        scratch.put_int(static_cast<int>(phases.size())) != 1) return false;
    for (size_t i = 0; i < phases.size(); ++i)
        if (!PutExact(scratch, phases[i], 12)) return false;
    if (scratch.put_int(static_cast<int>(monsters.size())) != 1) return false;
    for (size_t i = 0; i < monsters.size(); ++i)
        if (!PutExact(scratch, monsters[i], 13)) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildSpawnUnitNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarSpawnUnit& notification) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_SPAWN_UNIT) != 1 ||
        !PutExact(scratch, notification, 40)) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildTestCheckGageNotification(PacketGuard& destination,
                                    int32_t gauge_value_0,
                                    int32_t gauge_value_1) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_TEST_CHECK_GAGE) != 1 ||
        scratch.put_int(gauge_value_0) != 1 ||
        scratch.put_int(gauge_value_1) != 1) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildEplpStateNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarEplpState& notification) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_EPLP_STATE) != 1 ||
        !PutExact(scratch, notification, 8)) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildClearStageNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarClearStage& notification,
    const std::vector<_RewardItem>& rewards,
    const std::vector<_BuyItem>& unlocked_items,
    const std::map<int, _Reward>& achievement_rewards) {
    if (!destination.get() || !IsCountRepresentable(rewards.size()) ||
        !IsCountRepresentable(unlocked_items.size()) ||
        !IsCountRepresentable(achievement_rewards.size())) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_CLEAR_STAGE) != 1 ||
        !PutExact(scratch, notification, 28) ||
        scratch.put_int(static_cast<int>(rewards.size())) != 1) return false;
    for (size_t i = 0; i < rewards.size(); ++i)
        if (!PutExact(scratch, rewards[i], 12)) return false;
    if (scratch.put_int(static_cast<int>(unlocked_items.size())) != 1)
        return false;
    for (size_t i = 0; i < unlocked_items.size(); ++i)
        if (!PutExact(scratch, unlocked_items[i], 12)) return false;
    if (scratch.put_int(static_cast<int>(achievement_rewards.size())) != 1)
        return false;
    for (std::map<int, _Reward>::const_iterator it =
             achievement_rewards.begin();
         it != achievement_rewards.end(); ++it)
        if (!PutExact(scratch, it->second, 5)) return false;
    return FinalizeAndCommit(destination, scratch);
}

bool BuildUpdateRidableNotification(PacketGuard& destination,
                                    uint8_t notice_value,
                                    const AdvanceAltarData& altar_data) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADVANCE_ALTAR_UPDATE_RIDABLE) != 1 ||
        scratch.put_byte(static_cast<int>(notice_value)) != 1 ||
        !putRidableInfoToPacket(scratch, altar_data)) return false;
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace advancealtar
