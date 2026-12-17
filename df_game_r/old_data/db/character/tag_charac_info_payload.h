#ifndef OLDSRV_DB_TAG_CHARAC_INFO_PAYLOAD_H_
#define OLDSRV_DB_TAG_CHARAC_INFO_PAYLOAD_H_

#include "old_game/player/core/character_tag_data.h"
#include <stddef.h>
#include <stdint.h>

// IDA_EA: Stream::GetOutBuffer<SIG_REQUEST_TAG_CHARAC_INFO> @0x8454514,
// Stream::GetInBuffer<...> @0x823A984, and CStreamGuard::GetInBuffer<...>
// @0x823744E. The target clear-avatar slot extends the typed inventory tail.
struct SIG_REQUEST_TAG_CHARAC_INFO {
    uint32_t charac_no;                    // +0x0000
    uint8_t striker_skill_index;           // +0x0004
    TAG_CHARAC_DATA tag_charac_data;       // +0x0005
    TAG_CHARAC_INVEN_DATA inventory;       // +0x007d
    CHARAC_QUEST_SHOP_DATA quest_shop;
    // CN12 actor creation must consume the same authoritative skill snapshot
    // as the refreshed TAG identity; CMD485's preview is a separate cache.
    TAG_CHARAC_ETC_DATA skill_data;
    uint32_t snapshot_magic;
    uint32_t snapshot_version;
    uint32_t snapshot_size;
    uint32_t requester_account;
    uint32_t requester_character;
    int32_t load_result;
    uint8_t skills_loaded;
};

namespace tag_charac_snapshot {
const uint32_t kMagic = 0x54414732u;  // TAG2, internal queue payload only.
const uint32_t kVersion = 1u;
inline bool ValidEnvelope(const SIG_REQUEST_TAG_CHARAC_INFO& data) {
    return data.snapshot_magic == kMagic && data.snapshot_version == kVersion &&
           data.snapshot_size == sizeof(SIG_REQUEST_TAG_CHARAC_INFO) &&
           data.requester_account != 0u && data.requester_character != 0u &&
           data.charac_no != 0u && data.charac_no != data.requester_character;
}
inline bool ValidTree(char index) {
    return index == -1 || index == 0 || index == 1;
}
inline bool HasSelectedSkill(const SIG_REQUEST_TAG_CHARAC_INFO& data) {
    if (data.skills_loaded != 1u || !ValidTree(data.tag_charac_data.skill_tree_index) ||
        data.striker_skill_index == 0u) return false;
    const int tree = data.tag_charac_data.skill_tree_index == 1 ? 1 : 0;
    for (unsigned i = 0; i < 204u; ++i) {
        const _Mastered_skill& skill = data.skill_data.skill_trees[tree][i];
        if (skill.skill_index == data.striker_skill_index && skill.skill_level > 0)
            return true;
    }
    return false;
}
}

static_assert(sizeof(TAG_CHARAC_INVEN_DATA) ==
                  offsetof(TAG_CHARAC_INVEN_DATA,
                           avatar_inventory_expansion_slot_count) +
                      sizeof(((TAG_CHARAC_INVEN_DATA*)0)->
                                 avatar_inventory_expansion_slot_count),
              "TAG current payload must end after avatar expansion count");
static_assert(offsetof(SIG_REQUEST_TAG_CHARAC_INFO, tag_charac_data) == 5u,
              "TAG request charac data offset must stay 5");
static_assert(offsetof(SIG_REQUEST_TAG_CHARAC_INFO, inventory) ==
                  offsetof(SIG_REQUEST_TAG_CHARAC_INFO, tag_charac_data) +
                      sizeof(TAG_CHARAC_DATA),
              "TAG request inventory must follow character data");
static_assert(offsetof(SIG_REQUEST_TAG_CHARAC_INFO, quest_shop) ==
                  offsetof(SIG_REQUEST_TAG_CHARAC_INFO, inventory) +
                      sizeof(TAG_CHARAC_INVEN_DATA),
              "TAG request quest-shop must follow current inventory data");
static_assert(offsetof(SIG_REQUEST_TAG_CHARAC_INFO, skill_data) ==
                  offsetof(SIG_REQUEST_TAG_CHARAC_INFO, quest_shop) +
                    sizeof(CHARAC_QUEST_SHOP_DATA),
              "TAG skills must follow the original quest-shop payload");
static_assert(sizeof(SIG_REQUEST_TAG_CHARAC_INFO) ==
                  ((offsetof(SIG_REQUEST_TAG_CHARAC_INFO, skills_loaded) + 1u + 3u) & ~3u),
              "TAG versioned snapshot must include its complete skills and envelope");
// Signal and user index precede the same full snapshot in both queues.
// The CN payload exceeds the default 16 KiB pool; both producers use BigStream.
static_assert(sizeof(SIG_REQUEST_TAG_CHARAC_INFO) + 2u * sizeof(int32_t) <=
                  0x3ffffu,
              "TAG snapshot must fit the selected big stream pool");


#endif  // OLDSRV_DB_TAG_CHARAC_INFO_PAYLOAD_H_
