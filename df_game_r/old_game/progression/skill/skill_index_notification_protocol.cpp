#include "old_game/progression/skill/skill_index_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace progression {
namespace {

static_assert(ENUM_NOTIPACKET_SKILL_INDEX == 851,
              "SKILL_INDEX notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleSkillIndexNotification @ 0x00B715B0 reads u8
// group count, then each u8 group id, u16 entry count, and count pairs of
// u8 skill index plus u8 enabled.  The loop has an exact packet tail.
bool BuildSkillIndexNotification(PacketGuard& destination,
                                 const SkillIndexGroup* groups,
                                 size_t group_count) {
    if (!destination.get() || group_count > 0xffu ||
        (group_count != 0u && !groups)) {
        return false;
    }
    for (size_t group = 0u; group < group_count; ++group) {
        if (groups[group].entry_count > 0xffffu ||
            (groups[group].entry_count != 0u && !groups[group].entries)) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SKILL_INDEX) != 1 ||
        scratch.put_byte(static_cast<int>(group_count)) != 1) {
        return false;
    }
    for (size_t group = 0u; group < group_count; ++group) {
        const SkillIndexGroup& current = groups[group];
        if (scratch.put_byte(static_cast<int>(current.group_index)) != 1 ||
            scratch.put_short(static_cast<int>(current.entry_count)) != 1) {
            return false;
        }
        for (size_t entry = 0u; entry < current.entry_count; ++entry) {
            if (scratch.put_byte(
                    static_cast<int>(current.entries[entry].skill_index)) != 1 ||
                scratch.put_byte(
                    static_cast<int>(current.entries[entry].enabled)) != 1) {
                return false;
            }
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace progression
