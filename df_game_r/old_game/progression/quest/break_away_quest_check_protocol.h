#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_QUEST_CHECK_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_QUEST_CHECK_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace break_away {

struct BreakAwayQuestCheckRequest {
    uint8_t accept_reward;
};

// Reads the complete CMD364 request body:
//   u8 accept_reward
// A truncated or trailing body restores the packet cursor and leaves request
// unchanged.
bool ReadBreakAwayQuestCheckRequest(
    PacketBuf& packet,
    BreakAwayQuestCheckRequest* request);

// Builds the complete target-client CMD364 response frame.  The common CMD
// envelope is u8 is_success and, only on failure, u8 error_code.  CMD364 has
// no packet-specific success or failure body.  Failure leaves destination
// unchanged.
bool BuildBreakAwayQuestCheckResponse(PacketGuard& destination,
                                      bool is_success,
                                      uint8_t error_code);

}  // namespace break_away

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_QUEST_CHECK_PROTOCOL_H_
