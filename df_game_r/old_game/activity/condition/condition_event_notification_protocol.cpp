#include "old_game/activity/condition/condition_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace condition_event_notification_protocol {
namespace {

enum {
    kBodyBytes = 4,
    kMinimumClientEventIndex = 1,
    kMaximumClientEventIndex = 6,
};

static_assert(ENUM_NOTIPACKET_CONDITION_EVENT_CLEAR_INFO == 234,
              "condition-event notification id changed");

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiConditionEventClearInfo @0x00B45250 reads
// u16,u8,u8 and accepts event indices 1..6 for its state-table update.
bool BuildConditionEventClearInfoNotification(PacketBuf& destination,
                                              uint16_t event_index,
                                              uint8_t current_step,
                                              uint8_t reward_step) {
    if (event_index < kMinimumClientEventIndex ||
        event_index > kMaximumClientEventIndex) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CONDITION_EVENT_CLEAR_INFO) == 1 &&
        candidate->put_short(static_cast<int>(event_index)) == 1 &&
        candidate->put_byte(static_cast<int>(current_step)) == 1 &&
        candidate->put_byte(static_cast<int>(reward_step)) == 1 &&
        candidate->get_index() == PacketBuf::PACKET_HEADER_SIZE + kBodyBytes &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        candidate->finalize(true) != 0 && candidate->is_finallized() &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace condition_event_notification_protocol
