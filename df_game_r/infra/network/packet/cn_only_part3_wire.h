#ifndef OLDSRV_INFRA_NETWORK_PACKET_CN_ONLY_PART3_WIRE_H_
#define OLDSRV_INFRA_NETWORK_PACKET_CN_ONLY_PART3_WIRE_H_

#include <stdint.h>

// Small, dependency-free codecs for the ABACA command bodies closed by the
// part-3 CN packet audit.  Keeping the byte decisions here lets production
// writers and the standalone regression fixture exercise the same code.
namespace cn_only_part3_wire {

enum BlueHorseRewardSelector {
    // ABACA sub_9CB3D0 emits 0 after the movement/combo animation reaches its
    // authoritative target.
    BLUE_HORSE_REWARD_AFTER_MOVEMENT = 0,
    // ABACA sub_9CAB10 emits 1 from the explicit reward UI control.
    BLUE_HORSE_REWARD_EXPLICIT_CONTROL = 1
};

inline bool ExchangeRandomItemIdentityMatches(int32_t actual_item_id,
                                              uint32_t wire_item_id) {
    return actual_item_id > 0 && wire_item_id != 0u &&
           wire_item_id <= 0x7fffffffu &&
           static_cast<uint32_t>(actual_item_id) == wire_item_id;
}

inline bool MapPositiveCommandError(int error, uint8_t& wire_error) {
    if (error <= 0 || error > 0xff) {
        wire_error = 0u;
        return false;
    }
    wire_error = static_cast<uint8_t>(error);
    return true;
}

template <typename Reader>
bool ReadExchangeRandomItemSelection(Reader& packet,
                                     uint16_t& slot,
                                     uint32_t& item_id) {
    return packet.get_short(slot) == 1 && packet.get_int(item_id) == 1;
}

template <typename Reader>
bool ReadBlueHorseRewardSelector(Reader& packet, uint8_t& selector) {
    if (packet.get_byte(selector) != 1) {
        return false;
    }
    return selector == BLUE_HORSE_REWARD_AFTER_MOVEMENT ||
           selector == BLUE_HORSE_REWARD_EXPLICIT_CONTROL;
}

template <typename Writer>
bool PutQuickPartyFailure(Writer& packet, uint8_t error) {
    if (error == 0u) return false;
    if (packet.put_byte(0) != 1 || packet.put_byte(error) != 1) return false;
    return packet.getLastError() == 0;
}

template <typename Writer>
bool PutEventDungeonDestroySuccess(Writer& packet) {
    return packet.put_byte(1) == 1 && packet.getLastError() == 0;
}

template <typename Writer>
bool PutStackableActionResult(Writer& packet,
                              bool success,
                              uint8_t error,
                              int16_t slot,
                              uint8_t item_space,
                              uint8_t action_type) {
    if (!success && error == 0u) return false;
    if (packet.put_byte(success ? 1 : 0) != 1 ||
        (!success && packet.put_byte(error) != 1) ||
        packet.put_short(slot) != 1 || packet.put_byte(item_space) != 1 ||
        packet.put_byte(action_type) != 1) {
        return false;
    }
    return packet.getLastError() == 0;
}

template <typename Writer>
bool PutCubeContractResult(Writer& packet,
                           uint8_t error,
                           uint8_t enabled,
                           uint8_t premium_type) {
    const bool success = error == 0u;
    if (packet.put_byte(success ? 1 : 0) != 1) return false;
    if (success) {
        if (packet.put_byte(enabled) != 1 ||
            packet.put_byte(premium_type) != 1) {
            return false;
        }
    } else {
        if (packet.put_byte(error) != 1) return false;
    }
    return packet.getLastError() == 0;
}

template <typename Writer>
bool PutBlueHorseSlotResult(Writer& packet,
                            bool success,
                            uint8_t error,
                            uint8_t result) {
    if (!success && error == 0u) return false;
    if (packet.put_byte(success ? 1 : 0) != 1) return false;
    if (success) {
        if (packet.put_byte(result) != 1) return false;
    } else {
        if (packet.put_byte(error) != 1) return false;
    }
    return packet.getLastError() == 0;
}

template <typename Writer>
bool PutBlueHorseRewardResult(Writer& packet,
                              bool success,
                              uint8_t error,
                              uint8_t combo_reward,
                              uint8_t complete_reward) {
    if (!success && error == 0u) return false;
    if (packet.put_byte(success ? 1 : 0) != 1) return false;
    if (success) {
        if (packet.put_byte(combo_reward) != 1 ||
            packet.put_byte(complete_reward) != 1) {
            return false;
        }
    } else {
        if (packet.put_byte(error) != 1) return false;
    }
    return packet.getLastError() == 0;
}

}  // namespace cn_only_part3_wire

#endif  // OLDSRV_INFRA_NETWORK_PACKET_CN_ONLY_PART3_WIRE_H_
