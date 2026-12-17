#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace gunner_second_awakening_event_protocol {

enum {
    kDirectRewardSlotCount = 5,
    kTrackedClearRewardCount = 9,
};

struct ClearRewardRequest {
    ClearRewardRequest();

    // One-based slot selected by the target client.  The only producer maps
    // UI controls 701..705 to values 1..5.
    uint8_t reward_slot;
};

// CMD677's target request producer is not statically attributable: the
// registered response handler proves only the S2C common envelope.  There is
// intentionally no accepting CMD677 reader in this protocol boundary.

// CMD678 C2S body is exactly reward_slot:u8, with no trailing bytes.
// On any failure the PacketBuf cursor is restored and output is unchanged.
bool ReadClearRewardRequest(PacketBuf& packet,
                            ClearRewardRequest* request);

// Both command responses use only the common command envelope.  Success is
// {u8 1}; failure is {u8 0, u8 framework_error_code}; there is no
// packet-specific tail.
bool BuildUserRewardResponse(PacketBuf& destination,
                             bool success,
                             uint8_t framework_error_code);
bool BuildClearRewardResponse(PacketBuf& destination,
                              bool success,
                              uint8_t framework_error_code);

// NOTI615 packet-specific body is exactly six bytes in this order.
bool BuildEventInfoNotification(
    PacketBuf& destination,
    uint8_t user_reward_state,
    uint8_t proper_dungeon_clear_count,
    uint32_t proper_dungeon_clear_reward_mask);

}  // namespace gunner_second_awakening_event_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PROTOCOL_H_
