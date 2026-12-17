#include "old_game/dungeon/instance/dungeon_event_story_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace dungeon_event_story {

static_assert(ENUM_NOTIPACKET_DUNGEON_EVENT_STORY_PAUSE == 170,
              "dungeon-event story notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI170 handler VA 0x00B2FF70
// consumes exactly u16 user id, u8 pause state, u8 story type.
bool BuildDungeonEventStoryPauseNotification(PacketBuf& destination,
                                              uint16_t user_unique_id,
                                              uint8_t pause_state,
                                              uint8_t story_type) {
    PacketBuf scratch;
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DUNGEON_EVENT_STORY_PAUSE) != 1 ||
        scratch.put_short(user_unique_id) != 1 ||
        scratch.put_byte(pause_state) != 1 ||
        scratch.put_byte(story_type) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace dungeon_event_story
