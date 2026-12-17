#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_PLAYER_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_PLAYER_STATE_NOTIFICATION_PROTOCOL_H_

#include "common/config.h"

#include <stdint.h>

class PacketBuf;

namespace player_state_notification {

enum {
    kGameEtcOptionWireSize = 0x74,
    kQuickChatOptionWireSize = 0x12c,
};

static_assert(kGameEtcOptionWireSize == oldsrv::config::kGameEtcOptionBytes,
              "NOTI173 must use the configured current CN ETC extent");

struct ContinuousItemEntry {
    int32_t item_index;
    int32_t remaining_seconds;
};

bool BuildHasNoGoWithApcQuestInPartyNotification(PacketBuf& destination,
                                                  uint16_t quest_index);
bool BuildLoadCoolTimeItemInfoNotification(
    PacketBuf& destination,
    const ContinuousItemEntry* entries,
    uint32_t entry_count);
bool BuildGameOptionNotification(PacketBuf& destination,
                                 const uint8_t* etc_option,
                                 uint32_t etc_option_size,
                                 const uint8_t* first_quick_chat,
                                 uint32_t first_quick_chat_size,
                                 const uint8_t* second_quick_chat,
                                 uint32_t second_quick_chat_size);
bool BuildLoadEffectItemInfoNotification(
    PacketBuf& destination,
    const ContinuousItemEntry* entries,
    uint32_t entry_count);
bool BuildShopCoinEventNotification(PacketBuf& destination,
                                    uint8_t open_coin_state);
bool BuildSetDurabilityNotification(PacketBuf& destination,
                                    int32_t durability_rate);
bool BuildOneDayLetheInitNotification(PacketBuf& destination,
                                      uint8_t operation,
                                      uint8_t skill_tree_number);

}  // namespace player_state_notification

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_PLAYER_STATE_NOTIFICATION_PROTOCOL_H_
