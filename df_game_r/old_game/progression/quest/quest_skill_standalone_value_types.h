#ifndef OLDSRV_OLD_GAME_QUEST_SKILL_STANDALONE_VALUE_TYPES_H_
#define OLDSRV_OLD_GAME_QUEST_SKILL_STANDALONE_VALUE_TYPES_H_

#include <stdint.h>

#include <string>
#include <vector>

#include "common/manager/play_info_public_abi.h"

// IDA unit: 08_quest_skill_growth/QuestMovieInfo.
// The original i386 object consists of exactly two adjacent libstdc++ string
// objects.  The names are intentionally positional: the raw parser is the
// only available evidence for their eventual script meanings.
struct QuestMovieInfo {
    QuestMovieInfo();
    QuestMovieInfo(const QuestMovieInfo& other);
    ~QuestMovieInfo();

    QuestMovieInfo& operator=(QuestMovieInfo& other);
    bool operator==(const QuestMovieInfo& other);
    void clear();

    std::string text_00;  // +0x00
    std::string text_04;  // +0x04 in the old i386 libstdc++ ABI
};

// IDA unit: 08_quest_skill_growth/CNRepeatQuestList.
// This object is the vector itself, with no wrapper fields before or after it.
struct CNRepeatQuestList {
    CNRepeatQuestList();
    ~CNRepeatQuestList();

    void clear();

    std::vector<int> quest_indices;  // +0x00
};

// IDA unit: 08_quest_skill_growth/Skill.
// IData is the original empty marker base.  The four scalar words are proven
// by both Reset and operator+=; the fourth word is incremented on every merge.
struct Skill : public IData {
    Skill();
    ~Skill();

    Skill* Reset();
    Skill& operator+=(const Skill& other);

    uint32_t value_00;       // +0x00
    uint32_t value_04;       // +0x04
    uint32_t value_08;       // +0x08
    uint32_t merge_count_0c; // +0x0c
};

#if defined(__i386__)
static_assert(sizeof(std::string) == 0x04u,
              "old-server i386 libstdc++ string ABI must stay four bytes");
static_assert(sizeof(QuestMovieInfo) == 0x08u,
              "QuestMovieInfo must contain two adjacent i386 strings");
static_assert(sizeof(std::vector<int>) == 0x0cu,
              "old-server i386 std::vector ABI must stay twelve bytes");
static_assert(sizeof(CNRepeatQuestList) == 0x0cu,
              "CNRepeatQuestList must be its vector child only");
static_assert(sizeof(Skill) == 0x10u,
              "Skill must preserve its four-word i386 layout");
#endif

#endif  // OLDSRV_OLD_GAME_QUEST_SKILL_STANDALONE_VALUE_TYPES_H_
