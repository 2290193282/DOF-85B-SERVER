#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_TAG_CHARACTER_NOTIFICATION_WIRE_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_TAG_CHARACTER_NOTIFICATION_WIRE_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"

namespace tag_character_notification_wire {

enum {
    kMaximumSkillCount = 204,
    kAdditionalInfoSize = 0x52,
};

// NOTI415 uses one opcode with two record endings.  The producer context is
// authoritative: the town/world update is consumed by sub_FA2CD0 and ends
// after the skill rows, while CParty's dungeon-start update is consumed by
// sub_FA4370 -> sub_F9A4E0 and requires the D7E060/D7E860 five-byte tail.
// Do not infer this shape from channel type; the client selects it from its
// runtime state and the same PvE session exercises both paths.
enum RecordWireContext : int {
    RECORD_WIRE_CONTEXT_TOWN_SHORT = 0,
    RECORD_WIRE_CONTEXT_DUNGEON_PARTY_LONG = 1,
};

enum RecordRuntimeScene : int {
    RECORD_RUNTIME_SCENE_SELECT_CHANNEL = 0,
    RECORD_RUNTIME_SCENE_TOWN = 1,
    RECORD_RUNTIME_SCENE_PENDING_DUNGEON = 2,
    RECORD_RUNTIME_SCENE_DUNGEON = 3,
    RECORD_RUNTIME_SCENE_RETURN_TOWN = 4,
    RECORD_RUNTIME_SCENE_UNKNOWN = 5,
};

struct RecordRuntimeFacts {
    RecordRuntimeScene scene;
    int user_state;
    int party_state;
    int playing_dungeon_index;
    int target_dungeon_index;
    bool has_party;
};

// Resolve only runtime states observed on the two production paths.  A party
// enters the pending-dungeon state before GameWorld moves each CUser to state
// 5, so that transition is represented explicitly and must agree on party
// state 2 and the selected dungeon index.  Unknown or inconsistent transitions
// fail closed rather than guessing a client parser mode.
inline bool ResolveRecordWireContext(const RecordRuntimeFacts& facts,
                                     RecordWireContext* context) {
    if (!context) {
        return false;
    }
    switch (facts.scene) {
    case RECORD_RUNTIME_SCENE_SELECT_CHANNEL:
        if (facts.user_state <= 0 || facts.user_state > 2 ||
            facts.has_party || facts.party_state >= 0 ||
            facts.playing_dungeon_index >= 0 ||
            facts.target_dungeon_index >= 0) {
            return false;
        }
        *context = RECORD_WIRE_CONTEXT_TOWN_SHORT;
        return true;
    case RECORD_RUNTIME_SCENE_TOWN:
    case RECORD_RUNTIME_SCENE_RETURN_TOWN:
        if (facts.user_state != 3 || facts.playing_dungeon_index >= 0 ||
            (facts.has_party && facts.party_state == 2)) {
            return false;
        }
        *context = RECORD_WIRE_CONTEXT_TOWN_SHORT;
        return true;
    case RECORD_RUNTIME_SCENE_PENDING_DUNGEON:
        if (facts.user_state != 3 || !facts.has_party ||
            facts.party_state != 2 || facts.playing_dungeon_index < 0 ||
            facts.target_dungeon_index != facts.playing_dungeon_index) {
            return false;
        }
        *context = RECORD_WIRE_CONTEXT_DUNGEON_PARTY_LONG;
        return true;
    case RECORD_RUNTIME_SCENE_DUNGEON:
        if ((facts.user_state != 5 && facts.user_state != 10) ||
            !facts.has_party || facts.party_state != 2 ||
            facts.playing_dungeon_index < 0 ||
            facts.target_dungeon_index != facts.playing_dungeon_index) {
            return false;
        }
        *context = RECORD_WIRE_CONTEXT_DUNGEON_PARTY_LONG;
        return true;
    default:
        return false;
    }
}

struct SkillEntry {
    uint8_t slot_index;
    uint8_t skill_index;
    uint8_t skill_level;
};

// D7E060 applies this bit to the tag actor just constructed by sub_F9A4E0,
// not to the local player's actor.
inline uint8_t TagGrowAvatarVisible(uint8_t tag_character_visible_flags) {
    return (tag_character_visible_flags & 2u) != 0u ? 1u : 0u;
}

// CLIENT_EA: HandleTagCharacterParticipantListNotification @0x00F9FC30.
// The leading count is followed by complete participant records.  The client
// reads each record from the same packet inside sub_FA4370 -> sub_F9A4E0; a
// count followed by bare u16 ids leaves that nested reader beyond packet end.
template <typename PacketType>
bool Begin(PacketType& packet, int* count_index) {
    if (!count_index ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_TAG_CHARACTER_INFO) != 1) {
        return false;
    }
    *count_index = packet.get_index();
    return packet.put_short(0) == 1;
}

// CLIENT_EA: sub_F9A4E0 @0x00F9A4E0, before
// ParseFullEquipmentItemList @0x00B5FA80.
template <typename PacketType>
bool PutRecordPrefix(PacketType& packet,
                     uint16_t participant_unique_id,
                     const char* character_name,
                     size_t character_name_length,
                     uint8_t level,
                     uint8_t job,
                     uint8_t packed_growth_type,
                     uint8_t striker_skill_index,
                     const void* additional_info,
                     size_t additional_info_size) {
    if (participant_unique_id == 0u || !character_name ||
        character_name_length > 29u || !additional_info ||
        additional_info_size != kAdditionalInfoSize) {
        return false;
    }
    return packet.put_short(static_cast<int>(participant_unique_id)) == 1 &&
           packet.put_int(static_cast<int>(character_name_length)) == 1 &&
           packet.put_str(character_name,
                          static_cast<int>(character_name_length)) == 1 &&
           packet.put_byte(static_cast<int>(level)) == 1 &&
           packet.put_byte(static_cast<int>(job)) == 1 &&
           packet.put_byte(static_cast<int>(packed_growth_type)) == 1 &&
           packet.put_byte(static_cast<int>(striker_skill_index)) == 1 &&
           packet.put_int(static_cast<int>(additional_info_size)) == 1 &&
           packet.put_binary(
               reinterpret_cast<const char*>(additional_info),
               static_cast<int>(additional_info_size)) == 1;
}

// CLIENT_EA: sub_D7EEA0 @0x00D7EEA0 consumes count, active tree, then
// exactly count three-byte mastered-skill rows.
template <typename PacketType>
bool PutSkillList(PacketType& packet,
                  uint8_t active_skill_tree,
                  const SkillEntry* entries,
                  size_t entry_count) {
    if (active_skill_tree > 1u || entry_count > kMaximumSkillCount ||
        (entry_count != 0u && !entries) ||
        packet.put_byte(static_cast<int>(entry_count)) != 1 ||
        packet.put_byte(static_cast<int>(active_skill_tree)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (packet.put_byte(static_cast<int>(entries[index].slot_index)) != 1 ||
            packet.put_byte(static_cast<int>(entries[index].skill_index)) != 1 ||
            packet.put_byte(static_cast<int>(entries[index].skill_level)) != 1) {
            return false;
        }
    }
    return true;
}

// CLIENT_EA: short path sub_FA2CD0 ends after mastered-skill rows.
// CLIENT_EA: long path sub_F9A4E0 then consumes:
//   sub_D7E060: u8 grow-avatar visibility
//   sub_D7E860: u32 completed-special-quest count + count*u32 ids
// There is no authoritative completed-special-quest producer in this server,
// so the dungeon record emits the protocol-defined empty list.
template <typename PacketType>
bool PutRecordContextTail(PacketType& packet,
                          RecordWireContext context,
                          uint8_t grow_avatar_visible) {
    if (context == RECORD_WIRE_CONTEXT_TOWN_SHORT) {
        return true;
    }
    if (context != RECORD_WIRE_CONTEXT_DUNGEON_PARTY_LONG ||
        grow_avatar_visible > 1u) {
        return false;
    }
    return packet.put_byte(static_cast<int>(grow_avatar_visible)) == 1 &&
           packet.put_int(0) == 1;
}

template <typename PacketType>
bool Finish(PacketType& packet, int count_index, uint16_t participant_count) {
    return count_index >= 0 &&
           packet.put_short(count_index,
                            static_cast<int>(participant_count)) == 1 &&
           packet.finalize(true) != 0 && packet.is_finallized();
}

}  // namespace tag_character_notification_wire

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_TAG_CHARACTER_NOTIFICATION_WIRE_H_
