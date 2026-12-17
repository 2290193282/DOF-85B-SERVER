#include "old_data/PVF/event/blue_marble_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <limits.h>
#include <new>
#include <stddef.h>
#include <stdio.h>
#include <string>
#include <vector>


namespace {

enum { kBlueMarbleMaximumTokenCount = 4096 };

struct BlueMarbleScriptToken {
    BlueMarbleScriptToken()
        : type(DNF_TOK_ERROR), integer(0), real(0.0f), text() {}

    DNFLEX_TOKEN type;
    int integer;
    float real;
    std::string text;
};

class BlueMarbleRdarUnloadGuard {
public:
    BlueMarbleRdarUnloadGuard() {}
    ~BlueMarbleRdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    BlueMarbleRdarUnloadGuard(const BlueMarbleRdarUnloadGuard&);
    BlueMarbleRdarUnloadGuard& operator=(const BlueMarbleRdarUnloadGuard&);
};

bool IsBlueMarbleIntegerToken(DNFLEX_TOKEN token) {
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}

bool ReadBlueMarbleTokens(std::vector<BlueMarbleScriptToken>* output) {
    if (!output) {
        return false;
    }

    std::vector<BlueMarbleScriptToken> tokens;
    for (int index = 0; index < kBlueMarbleMaximumTokenCount; ++index) {
        BlueMarbleScriptToken token;
        token.type = ScanAll(&token.integer, &token.real, &token.text);
        if (token.type == DNF_TOK_EOF) {
            output->swap(tokens);
            return true;
        }
        if (!IsBlueMarbleIntegerToken(token.type) &&
            token.type != DNF_TOK_FLOAT && token.type != DNF_TOK_TYPE) {
            fprintf(stderr,
                    "[PVF][BlueMarble] unsupported token=%d at index=%d\n",
                    static_cast<int>(token.type), index);
            return false;
        }
        tokens.push_back(token);
    }
    fprintf(stderr,
            "[PVF][BlueMarble] token limit exceeded: maximum=%d\n",
            kBlueMarbleMaximumTokenCount);
    return false;
}

class BlueMarbleTokenCursor {
public:
    explicit BlueMarbleTokenCursor(
        const std::vector<BlueMarbleScriptToken>& tokens)
        : tokens_(tokens), index_(0) {}

    bool AtEnd() const { return index_ == tokens_.size(); }
    size_t Index() const { return index_; }
    DNFLEX_TOKEN CurrentType() const {
        return index_ < tokens_.size() ? tokens_[index_].type : DNF_TOK_EOF;
    }
    int CurrentInteger() const {
        return index_ < tokens_.size() ? tokens_[index_].integer : 0;
    }
    const char* CurrentText() const {
        return index_ < tokens_.size() ? tokens_[index_].text.c_str()
                                      : "<EOF>";
    }
    bool IsType(const char* expected) const {
        return index_ < tokens_.size() &&
               tokens_[index_].type == DNF_TOK_TYPE &&
               tokens_[index_].text == expected;
    }
    bool TakeType(const char* expected) {
        if (!IsType(expected)) {
            return false;
        }
        ++index_;
        return true;
    }
    bool TakeInteger(int32_t* output) {
        if (!output || index_ >= tokens_.size() ||
            !IsBlueMarbleIntegerToken(tokens_[index_].type)) {
            return false;
        }
        *output = static_cast<int32_t>(tokens_[index_].integer);
        ++index_;
        return true;
    }
    bool TakeFloat(float* output) {
        if (!output || index_ >= tokens_.size() ||
            tokens_[index_].type != DNF_TOK_FLOAT) {
            return false;
        }
        *output = tokens_[index_].real;
        ++index_;
        return true;
    }

private:
    const std::vector<BlueMarbleScriptToken>& tokens_;
    size_t index_;

    BlueMarbleTokenCursor(const BlueMarbleTokenCursor&);
    BlueMarbleTokenCursor& operator=(const BlueMarbleTokenCursor&);
};

bool ReportBlueMarbleFailure(const char* stage,
                             const BlueMarbleTokenCursor& cursor) {
    fprintf(stderr,
            "[PVF][BlueMarble] %s at token=%u type=%d int=%d text=%s\n",
            stage ? stage : "schema failure",
            static_cast<unsigned int>(cursor.Index()),
            static_cast<int>(cursor.CurrentType()), cursor.CurrentInteger(),
            cursor.CurrentText());
    return false;
}

bool TakeBlueMarbleInteger(BlueMarbleTokenCursor* cursor,
                           const char* tag,
                           int32_t* output) {
    return cursor && cursor->TakeType(tag) && cursor->TakeInteger(output);
}

bool TakeBlueMarbleFloat(BlueMarbleTokenCursor* cursor,
                         const char* tag,
                         float* output) {
    return cursor && cursor->TakeType(tag) && cursor->TakeFloat(output);
}

bool TakeBlueMarbleItemPair(BlueMarbleTokenCursor* cursor,
                            const char* tag,
                            int32_t* item_id,
                            int32_t* count) {
    return cursor && cursor->TakeType(tag) && cursor->TakeInteger(item_id) &&
           cursor->TakeInteger(count) && *item_id > 0 && *count > 0;
}

bool ParseBlueMarbleDungeonList(
    BlueMarbleTokenCursor* cursor,
    const char* open_tag,
    const char* close_tag,
    std::vector<BlueMarbleRandomDungeonInfo>* output) {
    if (!cursor || !output || !output->empty() ||
        !cursor->TakeType(open_tag)) {
        return false;
    }
    while (!cursor->IsType(close_tag)) {
        BlueMarbleRandomDungeonInfo row;
        if (!cursor->TakeInteger(&row.min_level) ||
            !cursor->TakeInteger(&row.max_level) ||
            !cursor->TakeInteger(&row.dungeon_index) ||
            row.min_level <= 0 || row.max_level < row.min_level ||
            row.dungeon_index <= 0) {
            return false;
        }
        output->push_back(row);
    }
    return !output->empty() && cursor->TakeType(close_tag);
}

bool ParseBlueMarbleDifficultyList(
    BlueMarbleTokenCursor* cursor,
    std::vector<BlueMarbleDungeonDifficulty>* output) {
    if (!cursor || !output || !output->empty() ||
        !cursor->TakeType("[dungeon difficulty list]")) {
        return false;
    }
    while (!cursor->IsType("[/dungeon difficulty list]")) {
        BlueMarbleDungeonDifficulty row;
        if (!cursor->TakeInteger(&row.dungeon_index) ||
            !cursor->TakeInteger(&row.difficulty) ||
            row.dungeon_index <= 0 || row.difficulty < 0) {
            return false;
        }
        output->push_back(row);
    }
    return !output->empty() &&
           cursor->TakeType("[/dungeon difficulty list]");
}

bool ParseBlueMarbleRewardList(
    BlueMarbleTokenCursor* cursor,
    std::vector<BlueMarbleRewardInfo>* output) {
    if (!cursor || !output || !output->empty() ||
        !cursor->TakeType("[reward item]")) {
        return false;
    }
    while (!cursor->IsType("[/reawrd item]")) {
        BlueMarbleRewardInfo row;
        if (!cursor->TakeInteger(&row.first_dword) ||
            !cursor->TakeInteger(&row.second_dword) ||
            row.first_dword <= 0 || row.second_dword <= 0) {
            return false;
        }
        output->push_back(row);
    }
    return !output->empty() && cursor->TakeType("[/reawrd item]");
}

bool ParseBlueMarbleItemList(
    BlueMarbleTokenCursor* cursor,
    std::vector<BlueMarbleRandomItemInfo>* output,
    int32_t* probability_total) {
    if (!cursor || !output || !probability_total || !output->empty() ||
        !cursor->TakeType("[item list]")) {
        return false;
    }
    long long total = 0;
    while (!cursor->IsType("[/item list]")) {
        BlueMarbleRandomItemInfo row;
        if (!cursor->TakeInteger(&row.first_dword) ||
            !cursor->TakeInteger(&row.second_dword) ||
            row.first_dword <= 0 || row.second_dword <= 0) {
            return false;
        }
        total += row.second_dword;
        if (total > INT_MAX) {
            return false;
        }
        output->push_back(row);
    }
    if (output->empty() || total <= 0 ||
        !cursor->TakeType("[/item list]")) {
        return false;
    }
    *probability_total = static_cast<int32_t>(total);
    return true;
}

bool ParseBlueMarbleTilePositions(
    BlueMarbleTokenCursor* cursor,
    std::vector<BlueMarbleTilePos>* output) {
    if (!cursor || !output || !output->empty() ||
        !cursor->TakeType("[tile pos]")) {
        return false;
    }
    while (!cursor->IsType("[/tile pos]")) {
        BlueMarbleTilePos row;
        if (!cursor->TakeInteger(&row.first_dword) ||
            !cursor->TakeInteger(&row.second_dword)) {
            return false;
        }
        output->push_back(row);
    }
    return !output->empty() && cursor->TakeType("[/tile pos]");
}

bool ParseBlueMarbleInfoTokens(
    const std::vector<BlueMarbleScriptToken>& tokens,
    BlueMarbleInfoScript* output) {
    if (!output) {
        return false;
    }

    BlueMarbleInfoScript candidate;
    BlueMarbleTokenCursor cursor(tokens);
    if (!TakeBlueMarbleInteger(&cursor, "[player max]",
                               &candidate.player_max) ||
        candidate.player_max <= 0 ||
        !TakeBlueMarbleInteger(&cursor, "[enter level]",
                               &candidate.enter_level) ||
        !TakeBlueMarbleInteger(&cursor, "[enter max level]",
                               &candidate.enter_max_level) ||
        candidate.enter_level <= 0 ||
        candidate.enter_max_level < candidate.enter_level ||
        !TakeBlueMarbleInteger(&cursor, "[enter count]",
                               &candidate.enter_count) ||
        candidate.enter_count <= 0 ||
        !TakeBlueMarbleItemPair(
            &cursor, "[enter ticket count]",
            &candidate.entry_ticket.item_id,
            &candidate.entry_ticket.maximum_additional_entries) ||
        !TakeBlueMarbleItemPair(&cursor, "[decrease coin count]",
                                &candidate.decrease_coin.item_id,
                                &candidate.decrease_coin.item_count) ||
        !TakeBlueMarbleInteger(
            &cursor, "[monster drop routine]",
            &candidate.monster_drop_routine_count) ||
        candidate.monster_drop_routine_count <= 0 ||
        !TakeBlueMarbleInteger(
            &cursor, "[monster appear routine]",
            &candidate.monster_appear_routine_count) ||
        candidate.monster_appear_routine_count <= 0 ||
        !TakeBlueMarbleInteger(&cursor, "[die count]",
                               &candidate.die_count) ||
        candidate.die_count < 0 || !cursor.TakeType("[dice value]") ||
        !cursor.TakeInteger(&candidate.dice_min) ||
        !cursor.TakeInteger(&candidate.dice_max) ||
        candidate.dice_min <= 0 || candidate.dice_max < candidate.dice_min ||
        !TakeBlueMarbleInteger(&cursor, "[dungeon difficulty]",
                               &candidate.default_dungeon_difficulty) ||
        candidate.default_dungeon_difficulty < 0 ||
        !ParseBlueMarbleDifficultyList(&cursor,
                                       &candidate.dungeon_difficulties) ||
        !TakeBlueMarbleInteger(&cursor, "[super armor time]",
                               &candidate.super_armor_time) ||
        candidate.super_armor_time < 0 ||
        !TakeBlueMarbleInteger(&cursor, "[buff max value]",
                               &candidate.buff_max_value) ||
        candidate.buff_max_value < 0 ||
        !TakeBlueMarbleInteger(&cursor, "[equipment upgrade max]",
                               &candidate.equipment_upgrade_max) ||
        candidate.equipment_upgrade_max < 0 ||
        !TakeBlueMarbleFloat(&cursor, "[gold base]", &candidate.gold_base) ||
        candidate.gold_base < 0.0f ||
        !TakeBlueMarbleFloat(&cursor, "[gold multi]", &candidate.gold_multi) ||
        candidate.gold_multi < 0.0f ||
        !ParseBlueMarbleRewardList(&cursor, &candidate.reward_items) ||
        candidate.reward_items.size() !=
            static_cast<size_t>(candidate.player_max) ||
        !ParseBlueMarbleDungeonList(&cursor, "[dungeon list]",
                                    "[/dungeon list]",
                                    &candidate.random_dungeons) ||
        !ParseBlueMarbleDungeonList(&cursor, "[boss dungeon list]",
                                    "[/boss dungeon list]",
                                    &candidate.boss_dungeons) ||
        !ParseBlueMarbleDungeonList(&cursor, "[unique dungeon list]",
                                    "[/unique dungeon list]",
                                    &candidate.unique_dungeons) ||
        !ParseBlueMarbleDungeonList(&cursor, "[end dungeon list]",
                                    "[/end dungeon list]",
                                    &candidate.end_dungeons) ||
        !ParseBlueMarbleItemList(&cursor, &candidate.random_items,
                                 &candidate.item_probability_total) ||
        !ParseBlueMarbleTilePositions(&cursor, &candidate.tile_positions) ||
        !cursor.AtEnd()) {
        return ReportBlueMarbleFailure("schema/order/physical EOF", cursor);
    }

    *output = candidate;
    return true;
}

}  // namespace


// IDA_EA: 0x88D8EE0
// IDA_NAME: _ZN27BlueMarbleRandomDungeonInfoD2Ev
// DEMANGLED: BlueMarbleRandomDungeonInfo::~BlueMarbleRandomDungeonInfo()
BlueMarbleRandomDungeonInfo::~BlueMarbleRandomDungeonInfo() {}

// IDA_EA: 0x88D97E0
// IDA_NAME: _ZN27BlueMarbleDungeonDifficultyD2Ev
// DEMANGLED: BlueMarbleDungeonDifficulty::~BlueMarbleDungeonDifficulty()
BlueMarbleDungeonDifficulty::~BlueMarbleDungeonDifficulty() {}

// IDA_EA: 0x88D9120
// IDA_NAME: _ZN24BlueMarbleRandomItemInfoD2Ev
// DEMANGLED: BlueMarbleRandomItemInfo::~BlueMarbleRandomItemInfo()
BlueMarbleRandomItemInfo::~BlueMarbleRandomItemInfo() {}

// IDA_EA: 0x88D9360
// IDA_NAME: _ZN20BlueMarbleRewardInfoD2Ev
// DEMANGLED: BlueMarbleRewardInfo::~BlueMarbleRewardInfo()
BlueMarbleRewardInfo::~BlueMarbleRewardInfo() {}

// IDA_EA: 0x88D95A0
// IDA_NAME: _ZN17BlueMarbleTilePosD2Ev
// DEMANGLED: BlueMarbleTilePos::~BlueMarbleTilePos()
BlueMarbleTilePos::~BlueMarbleTilePos() {}

// IDA_EA: 0x88D5068
// IDA_NAME: _ZN20BlueMarbleTileScriptC2Ev
// DEMANGLED: BlueMarbleTileScript::BlueMarbleTileScript(void)
BlueMarbleTileScript::BlueMarbleTileScript() {
    clear();
}

// IDA_EA: 0x88D507C
// IDA_NAME: _ZN20BlueMarbleTileScript5clearEv
// DEMANGLED: BlueMarbleTileScript::clear(void)
BlueMarbleTileScript* BlueMarbleTileScript::clear() {
    tile_type = 0;
    enter_dungeon = 0;
    value = 0;
    return this;
}

// IDA_EA: 0x88D520A
// IDA_NAME: _ZN20BlueMarbleTileScript6toTypeESs
// DEMANGLED: BlueMarbleTileScript::toType(std::string)
int BlueMarbleTileScript::toType(std::string type_name) {
    if (type_name == "empty") return TYPE_NONE;
    if (type_name == "start") return TYPE_START;
    if (type_name == "end") return TYPE_END;
    if (type_name == "gold") return TYPE_GOLD;
    if (type_name == "exp") return TYPE_EXPERIENCE;
    if (type_name == "drop") return TYPE_DROP;
    if (type_name == "item") return TYPE_ITEM;
    if (type_name == "unique item") return TYPE_UNIQUE_ITEM;
    if (type_name == "boss unique") return TYPE_BOSS_UNIQUE;
    if (type_name == "move") return TYPE_MOVE;
    if (type_name == "jump") return TYPE_JUMP;
    if (type_name == "gold goblin") return TYPE_GOLD_GOBLIN;
    if (type_name == "rope") return TYPE_ROPE;
    if (type_name == "kick") return TYPE_KICK;
    if (type_name == "gaunis") return TYPE_GAUNIS;
    if (type_name == "nmaug") return TYPE_NMAUG;
    if (type_name == "bakal") return TYPE_BAKAL;
    if (type_name == "tiamat") return TYPE_TIAMAT;
    if (type_name == "racing") return TYPE_RACING;
    if (type_name == "misile") return TYPE_MISILE;
    return TYPE_NONE;
}

// IDA_EA: 0x88D509C
// IDA_NAME: _ZN20BlueMarbleTileScript12importScriptEPKc
// DEMANGLED: BlueMarbleTileScript::importScript(char const*)
int BlueMarbleTileScript::importScript(const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::string tag;
    std::string text;
    int enter_dungeon = 0;
    while (ScanType(tag, true) == 1) {
        if (tag == "[type]") {
            ScanStr(&text);
            tile_type = toType(text);
            if (tile_type == TYPE_NONE && text != "empty") {
                fprintf(stderr,
                        "[PVF][BlueMarble] unknown tile type: %s file=%s\n",
                        text.c_str(), filename ? filename : "<null>");
                return 0;
            }
        } else if (tag == "[enter dungeon]") {
            ScanInt(&enter_dungeon);
            if (enter_dungeon) {
                this->enter_dungeon = 1;
            }
        }
    }
    return 1;
}

// IDA_EA: 0x88D53D6
// IDA_NAME: _ZN19BlueMarbleMapScriptC2Ev
// DEMANGLED: BlueMarbleMapScript::BlueMarbleMapScript(void)
BlueMarbleMapScript::BlueMarbleMapScript() : tiles() {
    clear();
}

// IDA_EA: 0x88D5418
// IDA_NAME: _ZN19BlueMarbleMapScriptD2Ev
// DEMANGLED: BlueMarbleMapScript::~BlueMarbleMapScript()
BlueMarbleMapScript::~BlueMarbleMapScript() {
    for (std::vector<BlueMarbleTileScript*>::size_type index = 0;
         index < tiles.size(); ++index) {
        delete tiles[index];
        tiles[index] = 0;
    }
    tiles.clear();
}

// IDA_EA: 0x88D54CE
// IDA_NAME: _ZN19BlueMarbleMapScript5clearEv
// DEMANGLED: BlueMarbleMapScript::clear(void)
int BlueMarbleMapScript::clear() {
    tiles.clear();
    return 0;
}

// IDA_EA: 0x88D54E2
// IDA_NAME: _ZN19BlueMarbleMapScript12importScriptEPKc
// DEMANGLED: BlueMarbleMapScript::importScript(char const*)
int BlueMarbleMapScript::importScript(const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::string tag;
    int tile_index = 0;
    while (ScanType(tag, true) == 1) {
        if (tag == "[tile]") {
            tiles.clear();
            while (ScanInt(&tile_index)) {
                BlueMarbleTileScript* base =
                    BlueMarbleScriptManager::getInsance()->getTile(tile_index);
                if (!base) {
                    return 0;
                }
                if (!ScanInt(&tile_index)) {
                    break;
                }

                BlueMarbleTileScript* row = new BlueMarbleTileScript();
                *row = *base;
                row->value = tile_index;
                tiles.push_back(row);
            }
        }
    }
    return 1;
}

// IDA_EA: 0x88D5644
// IDA_NAME: _ZN19BlueMarbleMapScript7getTileEj
// DEMANGLED: BlueMarbleMapScript::getTile(unsigned int)
BlueMarbleTileScript* BlueMarbleMapScript::getTile(unsigned int board_zone) {
    if (tiles.size() < board_zone || board_zone == 0) {
        return 0;
    }
    return tiles[board_zone - 1];
}

// IDA_EA: 0x837E218
// IDA_NAME: _ZN20BlueMarbleInfoScriptD2Ev
// DEMANGLED: BlueMarbleInfoScript::~BlueMarbleInfoScript()
BlueMarbleInfoScript::~BlueMarbleInfoScript() {}

// IDA_EA: 0x88D5690
// IDA_NAME: _ZN20BlueMarbleInfoScriptC2Ev
// DEMANGLED: BlueMarbleInfoScript::BlueMarbleInfoScript(void)
BlueMarbleInfoScript::BlueMarbleInfoScript()
    : player_max(0),
      enter_level(0),
      enter_max_level(0),
      enter_count(0),
      entry_ticket(),
      decrease_coin(),
      monster_drop_routine_count(0),
      monster_appear_routine_count(0),
      die_count(0),
      dice_min(0),
      dice_max(0),
      item_probability_total(0),
      default_dungeon_difficulty(0),
      dungeon_difficulties(),
      super_armor_time(0),
      buff_max_value(0),
      gold_base(0.0f),
      gold_multi(0.0f),
      equipment_upgrade_max(1000),
      random_dungeons(),
      boss_dungeons(),
      unique_dungeons(),
      end_dungeons(),
      random_items(),
      reward_items(),
      tile_positions() {
    clear();
}

// IDA_EA: 0x88D57C0
// IDA_NAME: _ZN20BlueMarbleInfoScript5clearEv
// DEMANGLED: BlueMarbleInfoScript::clear(void)
BlueMarbleInfoScript* BlueMarbleInfoScript::clear() {
    player_max = 0;
    enter_level = 0;
    enter_max_level = 0;
    enter_count = 0;
    entry_ticket.item_id = 0;
    entry_ticket.maximum_additional_entries = 0;
    decrease_coin.item_id = 0;
    decrease_coin.item_count = 0;
    monster_drop_routine_count = 0;
    monster_appear_routine_count = 0;
    die_count = 0;
    dice_min = 0;
    dice_max = 0;
    item_probability_total = 0;
    default_dungeon_difficulty = 0;
    dungeon_difficulties.clear();
    super_armor_time = 0;
    buff_max_value = 0;
    gold_base = 0.0f;
    gold_multi = 0.0f;
    random_dungeons.clear();
    boss_dungeons.clear();
    unique_dungeons.clear();
    end_dungeons.clear();
    random_items.clear();
    reward_items.clear();
    tile_positions.clear();
    equipment_upgrade_max = 1000;
    return this;
}

// IDA_EA: 0x88D589C
// IDA_NAME: _ZN20BlueMarbleInfoScript12importScriptEPKcS1_
// DEMANGLED: BlueMarbleInfoScript::importScript(char const*,char const*)
int BlueMarbleInfoScript::importScript(const char* dir, const char* filename) {
    if (!loadRDARScriptFile(dir, filename)) {
        fprintf(stderr,
                "[PVF][BlueMarble] load failed: directory=%s file=%s\n",
                dir ? dir : "", filename ? filename : "<null>");
        return 0;
    }
    BlueMarbleRdarUnloadGuard unload;

    std::vector<BlueMarbleScriptToken> tokens;
    if (!ReadBlueMarbleTokens(&tokens)) {
        return 0;
    }
    return ParseBlueMarbleInfoTokens(tokens, this) ? 1 : 0;
}

// IDA_EA: 0x88D5E92
// IDA_NAME: _ZN20BlueMarbleInfoScript21getRandomDungeonIndexEi
// DEMANGLED: BlueMarbleInfoScript::getRandomDungeonIndex(int)
std::vector<int> BlueMarbleInfoScript::getRandomDungeonIndex(
    int charac_level) {
    std::vector<int> result;
    for (std::vector<BlueMarbleRandomDungeonInfo>::size_type index = 0;
         index < random_dungeons.size(); ++index) {
        const BlueMarbleRandomDungeonInfo& row = random_dungeons[index];
        if (row.min_level <= charac_level && row.max_level >= charac_level) {
            result.push_back(row.dungeon_index);
        }
    }
    return result;
}

// IDA_EA: 0x88D5F38
// IDA_NAME: _ZN20BlueMarbleInfoScript19getBossDungeonIndexEi
// DEMANGLED: BlueMarbleInfoScript::getBossDungeonIndex(int)
std::vector<int> BlueMarbleInfoScript::getBossDungeonIndex(int charac_level) {
    std::vector<int> result;
    for (std::vector<BlueMarbleRandomDungeonInfo>::size_type index = 0;
         index < boss_dungeons.size(); ++index) {
        const BlueMarbleRandomDungeonInfo& row = boss_dungeons[index];
        if (row.min_level <= charac_level && row.max_level >= charac_level) {
            result.push_back(row.dungeon_index);
        }
    }
    return result;
}

// IDA_EA: 0x88D5FDE
// IDA_NAME: _ZN20BlueMarbleInfoScript21getUniqueDungeonIndexEi
// DEMANGLED: BlueMarbleInfoScript::getUniqueDungeonIndex(int)
std::vector<int> BlueMarbleInfoScript::getUniqueDungeonIndex(
    int charac_level) {
    std::vector<int> result;
    for (std::vector<BlueMarbleRandomDungeonInfo>::size_type index = 0;
         index < unique_dungeons.size(); ++index) {
        const BlueMarbleRandomDungeonInfo& row = unique_dungeons[index];
        if (row.min_level <= charac_level && row.max_level >= charac_level) {
            result.push_back(row.dungeon_index);
        }
    }
    return result;
}

std::vector<int> BlueMarbleInfoScript::getEndDungeonIndex(int charac_level) {
    std::vector<int> result;
    for (std::vector<BlueMarbleRandomDungeonInfo>::size_type index = 0;
         index < end_dungeons.size(); ++index) {
        const BlueMarbleRandomDungeonInfo& row = end_dungeons[index];
        if (row.min_level <= charac_level && row.max_level >= charac_level) {
            result.push_back(row.dungeon_index);
        }
    }
    return result;
}

const BlueMarbleEntryTicketInfo&
BlueMarbleInfoScript::getEntryTicketInfo() const {
    return entry_ticket;
}

const BlueMarbleDecreaseCoinInfo&
BlueMarbleInfoScript::getDecreaseCoinInfo() const {
    return decrease_coin;
}

int BlueMarbleInfoScript::getMonsterDropRoutineCount() const {
    return monster_drop_routine_count;
}

int BlueMarbleInfoScript::getMonsterAppearRoutineCount() const {
    return monster_appear_routine_count;
}

// IDA_EA: 0x88D6084
// IDA_NAME: _ZN20BlueMarbleInfoScript20getDungeonDifficultyEi
// DEMANGLED: BlueMarbleInfoScript::getDungeonDifficulty(int)
int BlueMarbleInfoScript::getDungeonDifficulty(int dungeon_index) {
    for (std::vector<BlueMarbleDungeonDifficulty>::size_type index = 0;
         index < dungeon_difficulties.size(); ++index) {
        if (dungeon_difficulties[index].dungeon_index == dungeon_index) {
            return dungeon_difficulties[index].difficulty;
        }
    }
    return default_dungeon_difficulty;
}

// IDA_EA: 0x837E354
// IDA_NAME: _ZN23BlueMarbleScriptManagerD2Ev
// DEMANGLED: BlueMarbleScriptManager::~BlueMarbleScriptManager()
BlueMarbleScriptManager::~BlueMarbleScriptManager() {}

// IDA_EA: 0x88D60F2
// IDA_NAME: _ZN23BlueMarbleScriptManager10getInsanceEv
// DEMANGLED: BlueMarbleScriptManager::getInsance(void)
BlueMarbleScriptManager* BlueMarbleScriptManager::getInsance() {
    static BlueMarbleScriptManager* instance = 0;
    if (!instance) {
        instance = new BlueMarbleScriptManager();
    }
    return instance;
}

// IDA_EA: 0x88D614A
// IDA_NAME: _ZN23BlueMarbleScriptManagerC2Ev
// DEMANGLED: BlueMarbleScriptManager::BlueMarbleScriptManager(void)
BlueMarbleScriptManager::BlueMarbleScriptManager()
    : map_file_list(),
      tile_file_list(),
      info_script(),
      tile_scripts(),
      map_scripts() {
    clear();
}

// IDA_EA: 0x88D622C
// IDA_NAME: _ZN23BlueMarbleScriptManager5clearEv
// DEMANGLED: BlueMarbleScriptManager::clear(void)
int BlueMarbleScriptManager::clear() {
    map_file_list.Clear();
    tile_file_list.Clear();
    tile_scripts.clear();
    map_scripts.clear();
    return 0;
}

// IDA_EA: 0x88D626E
// IDA_NAME: _ZN23BlueMarbleScriptManager12initTileListEPKcS1_
// DEMANGLED: BlueMarbleScriptManager::initTileList(char const*,char const*)
int BlueMarbleScriptManager::initTileList(const char* dir,
                                          const char* filename) {
    if (loadRDARScriptListFile(&tile_file_list, dir, filename) != 1) {
        return 0;
    }

    tile_scripts.clear();
    for (STScriptFileList::iterator it = tile_file_list.begin();
         it != tile_file_list.end(); ++it) {
        BlueMarbleTileScript* script = new BlueMarbleTileScript();
        const int index = it->first;
        std::string full_name(dir != 0 ? dir : "");
        full_name += it->second;
        if (script->importScript(full_name.c_str()) == 1) {
            tile_scripts[index] = script;
        } else {
            delete script;
            script = 0;
        }
    }
    return 1;
}

// IDA_EA: 0x88D6438
// IDA_NAME: _ZN23BlueMarbleScriptManager11initMapListEPKcS1_
// DEMANGLED: BlueMarbleScriptManager::initMapList(char const*,char const*)
int BlueMarbleScriptManager::initMapList(const char* dir,
                                         const char* filename) {
    if (loadRDARScriptListFile(&map_file_list, dir, filename) != 1) {
        return 0;
    }

    map_scripts.clear();
    for (STScriptFileList::iterator it = map_file_list.begin();
         it != map_file_list.end(); ++it) {
        BlueMarbleMapScript* script = new BlueMarbleMapScript();
        const int index = it->first;
        std::string full_name(dir != 0 ? dir : "");
        full_name += it->second;
        if (script->importScript(full_name.c_str()) == 1) {
            map_scripts[index] = script;
        } else {
            delete script;
            script = 0;
        }
    }
    return 1;
}

// IDA_EA: 0x88D6622
// IDA_NAME: _ZN23BlueMarbleScriptManager18initBlueMarbleInfoEPKcS1_
// DEMANGLED: BlueMarbleScriptManager::initBlueMarbleInfo(char const*,char const*)
int BlueMarbleScriptManager::initBlueMarbleInfo(const char* dir,
                                                const char* filename) {
    return info_script.importScript(dir, filename);
}

// IDA_EA: 0x88D6646
// IDA_NAME: _ZN23BlueMarbleScriptManager7getTileEi
// DEMANGLED: BlueMarbleScriptManager::getTile(int)
BlueMarbleTileScript* BlueMarbleScriptManager::getTile(int tile_index) {
    std::map<int, BlueMarbleTileScript*>::iterator it =
        tile_scripts.find(tile_index);
    if (it != tile_scripts.end()) {
        return it->second;
    }
    return 0;
}

// IDA_EA: 0x88D66B6
// IDA_NAME: _ZN23BlueMarbleScriptManager6getMapEi
// DEMANGLED: BlueMarbleScriptManager::getMap(int)
BlueMarbleMapScript* BlueMarbleScriptManager::getMap(int map_index) {
    std::map<int, BlueMarbleMapScript*>::iterator it =
        map_scripts.find(map_index);
    if (it != map_scripts.end()) {
        return it->second;
    }
    return 0;
}

// IDA_EA: 0x88D6726
// IDA_NAME: _ZN23BlueMarbleScriptManager16getMapTotalCountEv
// DEMANGLED: BlueMarbleScriptManager::getMapTotalCount(void)
int BlueMarbleScriptManager::getMapTotalCount() {
    return static_cast<int>(map_scripts.size());
}
