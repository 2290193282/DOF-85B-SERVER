#include "old_game/progression/quest/quest_trigger_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace quest_trigger_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_QUEST_TRIGGER_LIST == 291,
              "quest-trigger list notification id changed");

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

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiQuestTriggerList @ 0x00B45690 consumes u16
// count followed by count exact records of u16 trigger id + i32 value.
bool BuildTriggerListNotification(PacketGuard& destination,
                                  const TriggerRecord* records,
                                  size_t record_count) {
    if (!destination.get() || record_count > 0xffffu ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_QUEST_TRIGGER_LIST) != 1 ||
        scratch.put_short(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_short(static_cast<int>(records[index].trigger_id)) !=
                1 ||
            scratch.put_int(records[index].trigger_value) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace quest_trigger_notification_protocol
