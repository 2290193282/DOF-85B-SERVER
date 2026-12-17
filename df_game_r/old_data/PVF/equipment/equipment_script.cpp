#include "common/types/compiler_symbol.h"
#include "old_game/economy/equipment/equipment_part_set_public_abi.h"

#include "common/config.h"
#include "common/types/stackable_value_types.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/progression/quest/quest_skill_value_types.h"
#include "old_data/PVF/equipment/datamanager/equipment_script.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/datamanager/module_tag_table.h"
#include "old_data/PVF/itemshop/quest_shop_status.h"
#include "old_data/PVF/data/datamanager/script_file_list.h"
#include "old_data/PVF/common/script_value.h"
#include "common/manager/change_status_data.h"
#include "old_game/economy/equipment/enchant_system_data.h"
#include "old_game/economy/equipment/equipment_ani_script.h"
#include "common/manager/global_data.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "common/manager/global_tools.h"
#include "common/manager/striker_public_abi.h"
#include "infra/log/format/trace.h"

#include <map>
#include <cstdio>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

int g_EquipmentParameterInfoCount __asm__(DNF_COMPILER_SYMBOL("g_EquipmentParameterInfoCount"));
int g_EquipmentParameterInfoSize __asm__(DNF_COMPILER_SYMBOL("g_EquipmentParameterInfoSize"));

int EquipmentScriptSpecialMonsterDrop(STEquipmentScript* script,
                                      std::string tag,
                                      const char* filename);
int ImportEquipmentScript(STEquipmentScript* script,
                          const char* filename,
                          bool unknown,
                          int module_type,
                          int set_id);
int GetEquipmentType(const char* text);
int getAvatarEmblemType(const char* text);
int importEquipmentParameterInfo(EquipmentParameterInfo* info,
                                 std::string& tag,
                                 const char* filename,
                                 int& first,
                                 int& second);
static int ImportEquipmentParameterInfoImpl(
    EquipmentParameterInfo* info,
    EquipmentParameterScriptData* script_data,
    std::string& tag,
    const char* filename,
    int& first,
    int& second);
void scanIf(EquipmentParameterInfo* info, int unused);
void readCondtion(EquipmentParameterInfo* info,
                  std::string& tag,
                  std::vector<int>& values);
int scanThen(std::string filename, EquipmentParameterInfo* info, int unused);
int readAction(const std::string& filename,
               EquipmentParameterInfo* info,
               std::string& tag,
               std::vector<float>& values,
               int unused);
int scanRandomOptionValue(EquipmentParameterInfo* info, std::string& tag);
static __attribute__((noinline, used)) int GetExpertJobTypeList(
    STItemScript* script);
static __attribute__((noinline, used)) bool
GetExpertJobValueMaterialVariation(STItemScript* script);
static __attribute__((noinline, used)) bool GetExpertJobValueCompoundRate(
    STItemScript* script);
static __attribute__((noinline, used)) bool GetExpertJobResultVariation(
    STItemScript* script);
static __attribute__((noinline, used)) bool GetExpertJobDisjointBigWinRate(
    STItemScript* script);
static __attribute__((noinline, used)) bool
GetExpertJobDisjointResultVariation(STItemScript* script);
static __attribute__((noinline, used)) bool GetExpertJobAdditionalGainExp(
    STItemScript* script);
static __attribute__((noinline, used)) int GetItemCategory(
    STItemScript* script);
static __attribute__((noinline, used)) bool GetAuraAvatarOption(
    STEquipmentScript* script);
static int ImportColosseumDisjointInfo(STEquipmentScript* script);

struct AuraPositionValidationRow {
    int32_t layer;
    int job_index;
    int32_t x;
    int32_t y;
};

static int GetAuraPositionJobIndex(const std::string& selector) {
    static const char* const kJobSelectors[] = {
        "[swordman]",
        "[fighter]",
        "[gunner]",
        "[mage]",
        "[priest]",
        "[at gunner]",
        "[thief]",
        "[at fighter]",
        "[at mage]",
        "[demonic swordman]",
        "[creator mage]",
        "[at swordman]",
        "[knight]"
    };
    for (int index = 0; index < 13; ++index) {
        if (selector == kJobSelectors[index]) {
            return index;
        }
    }
    return -1;
}

static bool ReadAuraPositionInt32(int32_t* value) {
    if (value == 0) {
        return false;
    }
    int int_value = 0;
    float unused_float = 0.0f;
    std::string unused_text;
    const DNFLEX_TOKEN token =
        ScanAll(&int_value, &unused_float, &unused_text);
    if (token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL) {
        return false;
    }
    *value = static_cast<int32_t>(int_value);
    return true;
}

static bool ParseAuraPositionPackedDecimal(const std::string& text,
                                           size_t* cursor,
                                           int32_t* value) {
    if (cursor == 0 || value == 0 || *cursor >= text.size()) {
        return false;
    }
    size_t position = *cursor;
    bool negative = false;
    if (text[position] == '-') {
        negative = true;
        ++position;
    }
    if (position >= text.size() || text[position] < '0' ||
        text[position] > '9') {
        return false;
    }
    unsigned long long magnitude = 0;
    while (position < text.size() && text[position] >= '0' &&
           text[position] <= '9') {
        magnitude = magnitude * 10u +
                    static_cast<unsigned int>(text[position] - '0');
        if (magnitude > (negative ? 2147483648ULL : 2147483647ULL)) {
            return false;
        }
        ++position;
    }
    if (negative) {
        *value = magnitude == 2147483648ULL
            ? static_cast<int32_t>(0x80000000u)
            : -static_cast<int32_t>(magnitude);
    } else {
        *value = static_cast<int32_t>(magnitude);
    }
    *cursor = position;
    return true;
}

static bool ParsePackedAuraPositionRowPair(const std::string& packed,
                                           int32_t layer_a,
                                           AuraPositionValidationRow* row_a,
                                           int32_t* layer_b) {
    if (row_a == 0 || layer_b == 0 || packed.empty() || packed[0] != '[') {
        return false;
    }
    const size_t selector_end = packed.find("] ");
    if (selector_end == std::string::npos) {
        return false;
    }
    const std::string selector = packed.substr(0, selector_end + 1u);
    const int job_index = GetAuraPositionJobIndex(selector);
    if (job_index < 0) {
        return false;
    }

    size_t cursor = selector_end + 2u;
    int32_t x = 0;
    int32_t y = 0;
    if (!ParseAuraPositionPackedDecimal(packed, &cursor, &x) ||
        cursor >= packed.size() || packed[cursor++] != ' ' ||
        !ParseAuraPositionPackedDecimal(packed, &cursor, &y) ||
        cursor + 2u > packed.size() || packed[cursor++] != '\r' ||
        packed[cursor++] != '\n' ||
        !ParseAuraPositionPackedDecimal(packed, &cursor, layer_b) ||
        cursor + 1u != packed.size() || packed[cursor] != ' ') {
        return false;
    }

    row_a->layer = layer_a;
    row_a->job_index = job_index;
    row_a->x = x;
    row_a->y = y;
    return true;
}

static bool AppendAuraPositionValidationRow(
    const AuraPositionValidationRow& row,
    std::vector<AuraPositionValidationRow>* rows,
    std::set<std::pair<int, int> >* owners) {
    if (rows == 0 || owners == 0 || row.layer < 0 || row.layer > 5 ||
        row.job_index < 0 || row.job_index > 12 ||
        !owners->insert(std::make_pair(static_cast<int>(row.layer),
                                      row.job_index)).second) {
        return false;
    }
    rows->push_back(row);
    return true;
}

static bool ValidateAuraPositionRows(
    const std::vector<AuraPositionValidationRow>& rows,
    bool packed_encoding) {
    if (rows.empty()) {
        return false;
    }

    size_t jobs_per_layer = 1u;
    while (jobs_per_layer < rows.size() &&
           rows[jobs_per_layer].layer == rows[0].layer) {
        ++jobs_per_layer;
    }
    if ((jobs_per_layer != 12u && jobs_per_layer != 13u) ||
        rows.size() % jobs_per_layer != 0u ||
        (packed_encoding && jobs_per_layer != 13u)) {
        return false;
    }

    std::vector<int> layers;
    const size_t layer_count = rows.size() / jobs_per_layer;
    for (size_t layer_index = 0; layer_index < layer_count; ++layer_index) {
        const int layer = rows[layer_index * jobs_per_layer].layer;
        layers.push_back(layer);
        for (size_t job_index = 0; job_index < jobs_per_layer; ++job_index) {
            const AuraPositionValidationRow& row =
                rows[layer_index * jobs_per_layer + job_index];
            if (row.layer != layer ||
                row.job_index != static_cast<int>(job_index)) {
                return false;
            }
        }
    }

    if (layers.size() == 1u) {
        return layers[0] == 0 || layers[0] == 4;
    }
    if (layers.size() == 2u) {
        return (layers[0] == 0 && layers[1] == 1) ||
               (layers[0] == 4 && layers[1] == 5);
    }
    if (layers.size() == 3u) {
        return layers[0] == 0 && layers[1] == 1 && layers[2] == 2;
    }
    if (layers.size() == 4u) {
        return layers[0] == 0 && layers[1] == 1 && layers[2] == 2 &&
               layers[3] == 3;
    }
    return false;
}

static bool ValidateAuraPositionDataBlock() {
    // CLIENT_EA: ImportEquipmentScript token 4454 registration @0x020499B7,
    // handler @0x0204C7FD.  Each complete layer/job/x/y row becomes one
    // 48-byte record (four protected integers) in the equipment script's
    // client-only rendering vector at +0x2C0 via
    // AuraPositionRecordVector_PushBack
    // @0x02010780.  AuraEffect_RenderUsingEquipmentPositionData @0x010F2E30
    // selects the record by variant/job and adds x/y to render coordinates.
    // No server owner or gameplay consumer exists, so the official server
    // boundary is strict validation without an invented
    // STEquipmentScript/CEquipItem projection.
    std::vector<AuraPositionValidationRow> rows;
    std::set<std::pair<int, int> > owners;
    int encoding = 0;  // 1: normal quadruples, 2: packed row pairs.

    while (true) {
        int layer_value = 0;
        float unused_float = 0.0f;
        std::string token_text;
        const DNFLEX_TOKEN token =
            ScanAll(&layer_value, &unused_float, &token_text);
        if (token == DNF_TOK_TYPE) {
            return token_text == "[/aura pos datas]" &&
                   ValidateAuraPositionRows(rows, encoding == 2);
        }
        if (token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL) {
            return false;
        }

        std::string selector_or_packed;
        int unused_integer = 0;
        const DNFLEX_TOKEN selector_token =
            ScanAll(&unused_integer, &unused_float, &selector_or_packed);
        if (selector_token != DNF_TOK_STRING) {
            return false;
        }

        AuraPositionValidationRow first_row;
        first_row.layer = static_cast<int32_t>(layer_value);
        first_row.job_index = GetAuraPositionJobIndex(selector_or_packed);
        first_row.x = 0;
        first_row.y = 0;
        if (first_row.job_index >= 0) {
            if (encoding == 2) {
                return false;
            }
            encoding = 1;
            if (!ReadAuraPositionInt32(&first_row.x) ||
                !ReadAuraPositionInt32(&first_row.y) ||
                !AppendAuraPositionValidationRow(first_row, &rows, &owners)) {
                return false;
            }
            continue;
        }

        if (encoding == 1) {
            return false;
        }
        encoding = 2;
        int32_t second_layer = 0;
        if (!ParsePackedAuraPositionRowPair(
                selector_or_packed,
                static_cast<int32_t>(layer_value),
                &first_row,
                &second_layer) ||
            !AppendAuraPositionValidationRow(first_row, &rows, &owners)) {
            return false;
        }

        std::string second_selector;
        const DNFLEX_TOKEN second_selector_token =
            ScanAll(&unused_integer, &unused_float, &second_selector);
        AuraPositionValidationRow second_row;
        second_row.layer = second_layer;
        second_row.job_index = GetAuraPositionJobIndex(second_selector);
        second_row.x = 0;
        second_row.y = 0;
        if (second_selector_token != DNF_TOK_TYPE ||
            second_row.job_index < 0 ||
            !ReadAuraPositionInt32(&second_row.x) ||
            !ReadAuraPositionInt32(&second_row.y) ||
            !AppendAuraPositionValidationRow(second_row, &rows, &owners)) {
            return false;
        }
    }
}

static int32_t AddEquipmentParameterInt32(int32_t current, int32_t delta) {
    // The client performs 32-bit arithmetic on PVF numeric tokens.  Some
    // exported scripts spell negative values as their uint32 representation,
    // so make the intended two's-complement wrap explicit instead of relying
    // on undefined signed overflow.
    return static_cast<int32_t>(static_cast<uint32_t>(current) +
                                static_cast<uint32_t>(delta));
}

static int ReportEquipmentImportFailure(const char* filename,
                                        const std::string& tag,
                                        const char* stage) {
    std::fprintf(stderr,
                 "[equipment-parser] failed stage=%s file=%s tag=%s "
                 "line=%d token-kind=%d token=%s\n",
                 stage ? stage : "<unknown>",
                 filename ? filename : "<null>",
                 tag.empty() ? "<none>" : tag.c_str(),
                 g_dnfLex.getLastLineNo(),
                 static_cast<int>(g_dnfLex.getLastToken()),
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

static bool ReadEquipmentExpirationDate(int32_t* expiration_time32) {
    if (expiration_time32 == 0) {
        return false;
    }

    std::string date_text;
    if (ScanStr(&date_text) != 1) {
        return false;
    }

    // CLIENT_EA: [expiration date] handler @0x02044B9A reads one resolved
    // string, calls ParseUsableDateTime19ToTime32 @0x01F99D20 and writes the
    // protected STItemScript time32 at +0x1A4.  The server projects the same
    // meaning through STItemScript::values_f8[1] into CItem::expiration_date_.
    return ParseUsableDateTime19ToTime32(date_text, expiration_time32) == 1;
}

static bool ValidateEquipmentCreateDate() {
    std::string date_text;
    int32_t ignored_time32 = 0;
    // CLIENT_EA: [create date] handler @0x02044A68 writes client-only common
    // STItemScript metadata at +0x1B0.  No server CItem projection or consumer
    // exists, so validate the exact value without inventing a parallel owner.
    return ScanStr(&date_text) == 1 &&
           ParseUsableDateTime19ToTime32(date_text, &ignored_time32) == 1;
}

static bool ValidateEquipmentStackLimit(std::string* buffered_tag,
                                        bool* has_buffered_tag) {
    if (buffered_tag == 0 || has_buffered_tag == 0) {
        return false;
    }

    int integer_value = 0;
    float unused_float = 0.0f;
    std::string token_text;
    const DNFLEX_TOKEN token =
        ScanAll(&integer_value, &unused_float, &token_text);
    if (token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL) {
        // Every registered equipment payload is the singleton value 1.
        return integer_value == 1;
    }
    if (token == DNF_TOK_TYPE) {
        // One registered title omits the optional value.  Preserve the next
        // sibling instead of letting a failed ScanInt consume it.
        *buffered_tag = token_text;
        *has_buffered_tag = true;
        return true;
    }
    return token == DNF_TOK_EOF;
}

namespace {

int getEquipmentActiveStatusType(std::string& tag) {
    return getChangeStatusType(tag);
}

void scanEquipmentActiveStatusTail(std::string& tag,
                                   std::vector<int>& values) {
    if (tag == "[blind]" || tag == "[slow]" || tag == "[haste]") {
        values.push_back(ScanInt(static_cast<bool*>(0)));
        values.push_back(ScanInt(static_cast<bool*>(0)));
    } else if (tag == "[stone]" || tag == "[confuse]" ||
               tag == "[armor break]" || tag == "[weapon break]" ||
               tag == "[poison]" || tag == "[lightning]" ||
               tag == "[bleeding]") {
        values.push_back(ScanInt(static_cast<bool*>(0)));
    } else if (tag == "[burn]" || tag == "[bless]" || tag == "[curse]") {
        for (int i = 0; i <= 3; ++i) {
            values.push_back(ScanInt(static_cast<bool*>(0)));
        }
    }
}

int getAvatarAbilityVariationIndex(const std::string& tag) {
    static const char* const kTags[] = {
        "[none]", "[HP MAX]", "[MP MAX]", "[PHYSICAL_ATTACK]",
        "[PHYSICAL_DEFENSE]", "[MAGICAL_ATTACK]", "[MAGICAL_DEFENSE]",
        "[EQUIPMENT_PHYSICAL_ATTACK]", "[EQUIPMENT_PHYSICAL_DEFENSE]",
        "[EQUIPMENT_MAGICAL_ATTACK]", "[EQUIPMENT_MAGICAL_DEFENSE]",
        "[ELEMENT_TOLERANCE_FIRE]", "[ELEMENT_TOLERANCE_WATER]",
        "[ELEMENT_TOLERANCE_DARK]", "[ELEMENT_TOLERANCE_LIGHT]",
        "[ELEMENT_TOLERANCE_ALL]", "[ACTIVESTATUS_TOLERANCE_SLOW]",
        "[ACTIVESTATUS_TOLERANCE_FREEZE]",
        "[ACTIVESTATUS_TOLERANCE_POISON]",
        "[ACTIVESTATUS_TOLERANCE_STUN]",
        "[ACTIVESTATUS_TOLERANCE_CURSE]",
        "[ACTIVESTATUS_TOLERANCE_BLIND]",
        "[ACTIVESTATUS_TOLERANCE_LIGHTNING]",
        "[ACTIVESTATUS_TOLERANCE_STONE]",
        "[ACTIVESTATUS_TOLERANCE_SLEEP]",
        "[ACTIVESTATUS_TOLERANCE_BURN]",
        "[ACTIVESTATUS_TOLERANCE_WEAPON_BREAK]",
        "[ACTIVESTATUS_TOLERANCE_BLEEDING]",
        "[ACTIVESTATUS_TOLERANCE_PIERCE]",
        "[ACTIVESTATUS_TOLERANCE_STUCK]",
        "[ACTIVESTATUS_TOLERANCE_CONFUSE]",
        "[ACTIVESTATUS_TOLERANCE_HOLD]",
        "[ACTIVESTATUS_TOLERANCE_ALL]", "[INVENTORY_MAX_WEIGHT]",
        "[HP_REGENRATE]", "[MP_REGENRATE]", "[MP_REGENRATE_PERCENT_UP]",
        "[MOVE_SPEED]", "[ATTACK_SPEED]", "[CAST_SPEED]", "[HIT_RECOVERY]",
        "[JUMP_POWER]", "[CRITICAL]", "[SKILL_LEVEL]",
        "[PHYSICAL ABSOLUTE DEFENSE]", "[MAGICAL ABSOLUTE DEFENSE]",
        "[STUCK ON ATTACK]"};
    for (int i = 0; i <= 46; ++i) {
        if (tag == kTags[i]) {
            return i;
        }
    }
    return -1;
}

}  // namespace

// IDA_EA: 0x89BD079
// IDA_NAME: _Z18importArtifactInfoRN17STEquipmentScript13artifact_infoESs
// DEMANGLED: importArtifactInfo(STEquipmentScript::artifact_info &,std::string)
int importArtifactInfo(STEquipmentScript::artifact_info& info,
                       std::string tag) {
    enum ArtifactInfoTag {
        kCreatureMinimumLevel = 12009,
        kCreaturePhysicalAttack = 12012,
        kCreatureMagicalAttack = 12015,
        kCreatureSkillConsumeMpRate = 12018,
        kCreatureSkillChargeTimeRate = 12021,
        kCreatureSkillOverChargeTimeRate = 12024,
        kCreatureExperienceAmountRate = 12027,
        kCreaturePhysicalCriticalHit = 12030,
        kCreatureMagicalCriticalHit = 12033,
        kCreatureStuck = 12036,
        kCreaturePiercing = 12039,
    };

    struct ArtifactInfoTagEntry {
        const char* name;
        int value;
    };
    static const ArtifactInfoTagEntry kArtifactInfoTags[] = {
        {"[creature minimum level]", kCreatureMinimumLevel},
        {"[creature physical attack]", kCreaturePhysicalAttack},
        {"[creature magical attack]", kCreatureMagicalAttack},
        {"[creature skill consume mp rate]", kCreatureSkillConsumeMpRate},
        {"[creature skill charge time rate]", kCreatureSkillChargeTimeRate},
        {"[creature skill over charge time rate]",
         kCreatureSkillOverChargeTimeRate},
        {"[creature experience amount rate]",
         kCreatureExperienceAmountRate},
        {"[creature physical critical hit]", kCreaturePhysicalCriticalHit},
        {"[creature magical critical hit]", kCreatureMagicalCriticalHit},
        {"[creature stuck]", kCreatureStuck},
        {"[creature piercing]", kCreaturePiercing},
    };

    int artifact_tag = -1;
    for (std::size_t i = 0;
         i < sizeof(kArtifactInfoTags) / sizeof(kArtifactInfoTags[0]); ++i) {
        if (tag == kArtifactInfoTags[i].name) {
            artifact_tag = kArtifactInfoTags[i].value;
            break;
        }
    }
    if (artifact_tag < 0) {
        return 0;
    }

    switch (artifact_tag) {
        case kCreatureMinimumLevel:
            info.usable_type = ScanInt(static_cast<bool*>(0));
            return 1;
        case kCreaturePhysicalAttack:
            info.grade = ScanInt(static_cast<bool*>(0));
            return 1;
        case kCreatureMagicalAttack:
            info.rarity = ScanInt(static_cast<bool*>(0));
            return 1;
        case kCreatureSkillConsumeMpRate:
            info.physical_attack = ScanFloat(2, 0);
            return 1;
        case kCreatureSkillChargeTimeRate:
            info.magical_attack = ScanFloat(2, 0);
            return 1;
        case kCreatureSkillOverChargeTimeRate:
            info.physical_defense = ScanFloat(2, 0);
            return 1;
        case kCreatureExperienceAmountRate:
            info.magical_defense = ScanFloat(2, 0);
            return 1;
        case kCreaturePhysicalCriticalHit:
            info.strength = ScanFloat(1, 0);
            return 1;
        case kCreatureMagicalCriticalHit:
            info.vitality = ScanFloat(1, 0);
            return 1;
        case kCreatureStuck:
            info.spirit = ScanFloat(1, 0);
            return 1;
        case kCreaturePiercing:
            info.item_index = ScanInt(static_cast<bool*>(0));
            return 1;
    }
    return 0;
}

extern char g_szEquipmentScriptBaseDirectory[256];

bool loadRDARScriptFile(const char* dir, const char* filename);

// IDA_EA: 0x89C2D82
// IDA_NAME: _ZN24STAvatarAbilityVariationC2Ev
// DEMANGLED: STAvatarAbilityVariation::STAvatarAbilityVariation(void)
STAvatarAbilityVariation::STAvatarAbilityVariation() {
    // The member C2 runs before this body, exactly as old C2 constructs
    // LevelUpSkill at +0x0c before entering clear().
    clear();
}

// IDA_EA: 0x89C2DA4
// IDA_NAME: _ZN24STAvatarAbilityVariation5clearEv
// DEMANGLED: STAvatarAbilityVariation::clear(void)
LevelUpSkill* STAvatarAbilityVariation::clear() {
    ability_index = 0;
    sign_type = 0;
    value = 0.0f;
    return level_up_skill.clear();
}

// IDA_EA: 0x89D2AF0
// IDA_NAME: _ZN24STAvatarAbilityVariationD2Ev
// DEMANGLED: STAvatarAbilityVariation::~STAvatarAbilityVariation()
STAvatarAbilityVariation::~STAvatarAbilityVariation() {
    // The compiler emits the member LevelUpSkill D2 after this empty D2 body.
}

// IDA_EA: 0x8513A10
// IDA_NAME: _ZN20STSpecialMonsterDropC2Ev
// DEMANGLED: STSpecialMonsterDrop::STSpecialMonsterDrop(void)
STSpecialMonsterDrop::STSpecialMonsterDrop() {
    clear();
}

// IDA_EA: 0x8513A24
// IDA_NAME: _ZN20STSpecialMonsterDrop5clearEv
// DEMANGLED: STSpecialMonsterDrop::clear(void)
void* STSpecialMonsterDrop::clear() {
    enabled = 0;
    extra_drop_easy = 0;
    extra_drop_medium = 0;
    extra_drop_hard = 0;
    extra_drop_ultimate = 0;
    extra_drop_hero = 0;
    dungeon_normal = 0;
    dungeon_ancient = 0;
    dungeon_dimension = 0;
    return this;
}

// IDA_EA: 0x8513AC6
// IDA_NAME: _ZN7DyeInfoC2Ev
// DEMANGLED: DyeInfo::DyeInfo(void)
DyeInfo::DyeInfo() {
    clear();
}

// IDA_EA: 0x8513B0E
// IDA_NAME: _ZN7DyeInfo5clearEv
// DEMANGLED: DyeInfo::clear(void)
int DyeInfo::clear() {
    type = 1;
    colors.clear();
    return 0;
}

// IDA_EA: 0x851517A
// IDA_NAME: _ZN7DyeInfoaSERKS_
// DEMANGLED: DyeInfo::operator=(DyeInfo const&)
DyeInfo& DyeInfo::operator=(const DyeInfo& rhs) {
    type = rhs.type;
    colors = rhs.colors;
    return *this;
}

// IDA_EA: 0x898D37C
// IDA_NAME: _ZN7DyeInfo16getDyeColorIndexEv
// DEMANGLED: DyeInfo::getDyeColorIndex(void)
int DyeInfo::getDyeColorIndex() {
    if (type != 1) {
        return -1;
    }
    if (colors.empty()) {
        return -1;
    }
    return colors[0].first;
}

// IDA_EA: 0x849F34C
// IDA_NAME: _ZN12STItemScript10SEXPERTJOB24stExpertJobAdditionalExpC2Ev
// DEMANGLED: STItemScript::SEXPERTJOB::stExpertJobAdditionalExp::stExpertJobAdditionalExp(void)
STItemScript::SEXPERTJOB::stExpertJobAdditionalExp::stExpertJobAdditionalExp() {
    value_00 = 0.0f;
    value_04 = 0;
}

// IDA_EA: 0x850D0E8
// IDA_NAME: _ZN12STItemScript10SEXPERTJOB31stExpertCompoundResultVariationC2Ev
// DEMANGLED: STItemScript::SEXPERTJOB::stExpertCompoundResultVariation::stExpertCompoundResultVariation(void)
STItemScript::SEXPERTJOB::stExpertCompoundResultVariation::stExpertCompoundResultVariation() {
    value_00 = 0.0f;
    value_04 = 0.0f;
}

// IDA_EA: 0x89C36AA
// IDA_NAME: _ZN12STItemScript10SEXPERTJOBC2Ev
// DEMANGLED: STItemScript::SEXPERTJOB::SEXPERTJOB(void)
STItemScript::SEXPERTJOB::SEXPERTJOB() {
    disjoint_big_win_rate = 0.0f;
    disjoint_result_variation = 0.0f;
    material_variation = 0.0f;
    compound_rate = 0.0f;
}

// IDA_EA: 0x898D3C6
// IDA_NAME: _ZN12STItemScriptC2Ev
// DEMANGLED: STItemScript::STItemScript(void)
STItemScript::STItemScript() {
    Clear();
}

// IDA_EA: 0x898D718
// IDA_NAME: _ZN12STItemScript5ClearEv
// DEMANGLED: STItemScript::Clear(void)
STItemScript* STItemScript::Clear() {
    index = 0;
    grade = 1;
    for (int index = 0; index < 7; ++index) {
        values_08[index] = 0;
    }
    value_24 = -1;
    value_28 = -1;
    value_2c = 0;
    value_30 = 0;
    value_31 = 0;
    value_32 = 0;
    value_34 = 0;
    for (int index = 0; index < oldsrv::config::kCharacterJobCount; ++index) {
        usable_job_flags[index] = 0;
    }
    usable_jobs.clear();
    for (int value = 0; value < oldsrv::config::kCharacterJobCount; ++value) {
        usable_jobs.insert(value);
    }
    for (int index = 0; index < 4; ++index) {
        values_60[index] = 0;
    }
    icon.clear();
    icon_index = 0;
    field_image.clear();
    field_image_index = 0;
    tarotcard_view.clear();
    tarotcard_view_index = 0;
    name.clear();
    int_data.clear();
    string_data.clear();
    value_a4 = 0;
    values_a8[0] = 0;
    values_a8[1] = -1;
    for (int index = 0; index < 6; ++index) {
        strings_b0[index].clear();
    }
    values_c8[0] = -1;
    values_c8[1] = 0;
    values_c8[2] = 0;
    value_d4 = 0;
    value_d5 = 0;
    value_d8 = 0;
    value_dc = 0;
    value_dd = 0;
    value_de = 0;
    usable_worlds.clear();
    usable_worlds.insert(0);
    values_f8[0] = 0;
    values_f8[1] = 0;
    value_100 = 1;
    value_104 = 0;
    value_108 = 1;
    value_112 = 0;
    value_113 = 0;
    special_drop_items.clear();
    item_categories.clear();
    usable_upgrade_character_level = 0;
    expert_job.result_variation.value_00 = 0.0f;
    expert_job.result_variation.value_04 = 0.0f;
    expert_job.additional_exp.value_00 = 0.0f;
    expert_job.additional_exp.value_04 = 0;
    expert_job.disjoint_big_win_rate = 0.0f;
    expert_job.disjoint_result_variation = 0.0f;
    expert_job.material_variation = 0.0f;
    expert_job.compound_rate = 0.0f;
    expert_job.usable.clear();
    dye_info.clear();
    value_178.clear();
    return this;
}

// IDA_EA: 0x898DB2A
// IDA_NAME: _ZNK12STItemScript11hasCategoryENS_18ENUM_ITEM_CATEGORYE
// DEMANGLED: STItemScript::hasCategory(STItemScript::ENUM_ITEM_CATEGORY)const
bool STItemScript::hasCategory(ENUM_ITEM_CATEGORY category) const {
    return item_categories.find(category) != item_categories.end();
}

// IDA_EA: 0x89C5046
// IDA_NAME: _ZN22EquipmentParameterInfo11SASPROPERTYC2Ev
// DEMANGLED: EquipmentParameterInfo::SASPROPERTY::SASPROPERTY(void)
EquipmentParameterInfo::SASPROPERTY::SASPROPERTY() {
}

// IDA_EA: 0x83CB038
// IDA_NAME: _ZN22EquipmentParameterInfo11SASPROPERTYC2ERKS0_
// DEMANGLED: EquipmentParameterInfo::SASPROPERTY::SASPROPERTY(EquipmentParameterInfo::SASPROPERTY const&)
EquipmentParameterInfo::SASPROPERTY::SASPROPERTY(const SASPROPERTY& rhs)
    : item_growtype(rhs.item_growtype),
      item_id(rhs.item_id),
      skill_group(rhs.skill_group),
      lower_bound_level(rhs.lower_bound_level),
      upper_bound_level(rhs.upper_bound_level),
      value(rhs.value),
      extra_condition(rhs.extra_condition),
      skill_phase(rhs.skill_phase),
      values(rhs.values),
      text(rhs.text) {}

// IDA_EA: 0x83DBDFC
// IDA_NAME: _ZN22EquipmentParameterInfo11SASPROPERTYaSERKS0_
// DEMANGLED: EquipmentParameterInfo::SASPROPERTY::operator=(EquipmentParameterInfo::SASPROPERTY const&)
EquipmentParameterInfo::SASPROPERTY&
EquipmentParameterInfo::SASPROPERTY::operator=(const SASPROPERTY& rhs) {
    item_growtype = rhs.item_growtype;
    item_id = rhs.item_id;
    skill_group = rhs.skill_group;
    lower_bound_level = rhs.lower_bound_level;
    upper_bound_level = rhs.upper_bound_level;
    value = rhs.value;
    extra_condition = rhs.extra_condition;
    skill_phase = rhs.skill_phase;
    values = rhs.values;
    text = rhs.text;
    return *this;
}

// IDA_EA: 0x891935E
// IDA_NAME: _ZN22EquipmentParameterInfo20RebirthAppendageinfoC2Ev
// DEMANGLED: EquipmentParameterInfo::RebirthAppendageinfo::RebirthAppendageinfo(void)
EquipmentParameterInfo::RebirthAppendageinfo::RebirthAppendageinfo() {
    clear();
}

// IDA_EA: 0x8919380
// IDA_NAME: _ZN22EquipmentParameterInfo20RebirthAppendageinfo5clearEv
// DEMANGLED: EquipmentParameterInfo::RebirthAppendageinfo::clear(void)
EquipmentParameterInfo::RebirthAppendageinfo*
EquipmentParameterInfo::RebirthAppendageinfo::clear() {
    probability = 0;
    consume_item = -1;
    consume_item_count = 0;
    hp_recovery = 0;
    mp_recovery = 0;
    cooltime = 0;
    return this;
}

// IDA_EA: 0x89193C0
// IDA_NAME: _ZN22EquipmentParameterInfo5clearEv
// DEMANGLED: EquipmentParameterInfo::clear(void)
EquipmentParameterInfo* EquipmentParameterInfo::clear() {
    EquipmentParameterInfo* self = this;
    self->values_000[0].integer = 2;
    for (int index = 1; index <= 11; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 12; index <= 19; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 20; index <= 28; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 29; index <= 34; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 37; index <= 43; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 44; index <= 48; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 49; index <= 65; ++index) {
        self->values_000[index].integer = 0;
    }
    for (int index = 66; index <= 78; ++index) {
        self->values_000[index].integer = 0;
    }
    self->values_140[0].integer = 4;
    self->values_140[1].integer = 18;
    self->values_140[2].integer = 0;
    self->values_140[3].integer = 0;
    self->value_150 = 0;
    self->value_154.integer = 0;
    self->values_158.clear();
    self->value_164.integer = 0;
    self->value_168.integer = 18;
    self->value_16c.integer = 0;
    self->value_170.integer = 0;
    self->value_174 = 0;
    self->value_178.integer = 0;
    self->values_17c.clear();
    self->aura_infos_188.clear();
    self->values_194.clear();
    self->values_1a0[0].integer = 4;
    self->values_1a0[1].integer = 0;
    self->values_1a0[2].integer = 0;
    self->values_1a0[3].integer = 4;
    self->values_1a0[4].integer = 0;
    self->values_1a0[5].integer = 0;
    self->skill_data_up_1b8.clear();
    self->strings_1c4.clear();
    self->skill_data_up_1dc.clear();
    self->skill_data_up_1e8.clear();
    self->strings_1f4.clear();
    self->aura_appendages_200.clear();
    self->value_20c.integer = 0;
    self->value_210.integer = 0;
    self->hardcoding_parameters_214.clear();
    for (int index = 0; index < 3; ++index) {
        self->values_220[index].integer = 0;
    }
    self->value_22c = 0;
    self->value_230.integer = 0;
    self->value_234.integer = 0;
    self->value_238.integer = 0;
    self->value_23c = 0;
    self->value_23d = 0;
    self->recovery_statuses_240.clear();
    self->skill_levelups_24c.clear();
    self->skill_levelups_258.clear();
    self->avatar_select_abilities_264.clear();
    self->value_270.integer = -1;
    self->value_274.integer = 0;
    self->value_278.clear();
    self->value_27c.clear();
    for (int index = 0; index <= 5; ++index) {
        self->values_280[index].integer = 0;
    }
    self->values_280[6].integer = 0;
    for (int index = 7; index <= 61; ++index) {
        self->values_280[index].integer = 0;
    }
    for (int index = 61; index <= 65; ++index) {
        self->values_280[index].integer = 0;
    }
    self->values_280[66].integer = 0;
    self->values_280[67].integer = 0;
    self->values_280[68].integer = 0x3f800000;
    self->values_280[69].integer = 0x3f800000;
    self->values_280[70].integer = 0;
    self->values_280[71].integer = 0;
    for (int index = 72; index <= 84; ++index) {
        self->values_280[index].integer = 0;
    }
    self->values_280[88].integer = 0;
    for (int index = 90; index <= 97; index += 2) {
        self->values_280[index].integer = 0;
        self->values_280[index + 1].integer = 0x3f800000;
    }
    self->values_280[98].integer = 0;
    self->values_280[100].integer = 0;
    self->values_280[101].integer = 0;
    self->all_skill_items_418.clear();
    self->item_overpower_enabled_424 = 0;
    self->item_overpower_ready_425 = 0;
    self->item_overpower_stats_428.clear();
    self->values_434[0].integer = 0;
    self->values_434[1].integer = -1;
    self->values_434[2].integer = -1;
    self->value_440 = 0;
    self->values_444[0].integer = 0;
    self->values_444[1].integer = 0;
    self->values_444[2].integer = 0;
    self->values_000[35].integer = 0;
    self->values_000[36].integer = 0;
    self->rebirth_450.clear();
    self->conditional_values_468.clear();
    self->variable_stats_474.clear();
    return self;
}

// IDA_EA: 0x8919CE8
// IDA_NAME: _ZN22EquipmentParameterInfoC2Ev
// DEMANGLED: EquipmentParameterInfo::EquipmentParameterInfo(void)
EquipmentParameterInfo::EquipmentParameterInfo() {
    ++g_EquipmentParameterInfoCount;
    g_EquipmentParameterInfoSize = 1152 * g_EquipmentParameterInfoCount;
    clear();
}

// IDA_EA: 0x83662CA
// IDA_NAME: _ZN22EquipmentParameterInfoaSERKS_
// DEMANGLED: EquipmentParameterInfo::operator=(EquipmentParameterInfo const&)
EquipmentParameterInfo& EquipmentParameterInfo::operator=(
    const EquipmentParameterInfo& rhs_value) {
    for (int index = 0; index < 80; ++index) {
        values_000[index] = rhs_value.values_000[index];
    }
    for (int index = 0; index < 4; ++index) {
        values_140[index] = rhs_value.values_140[index];
    }
    value_150 = rhs_value.value_150;
    reserved_151 = rhs_value.reserved_151;
    reserved_152 = rhs_value.reserved_152;
    reserved_153 = rhs_value.reserved_153;
    value_154 = rhs_value.value_154;
    values_158 = rhs_value.values_158;
    value_164 = rhs_value.value_164;
    value_168 = rhs_value.value_168;
    value_16c = rhs_value.value_16c;
    value_170 = rhs_value.value_170;
    value_174 = rhs_value.value_174;
    reserved_175 = rhs_value.reserved_175;
    reserved_176 = rhs_value.reserved_176;
    reserved_177 = rhs_value.reserved_177;
    value_178 = rhs_value.value_178;
    values_17c = rhs_value.values_17c;
    aura_infos_188 = rhs_value.aura_infos_188;
    values_194 = rhs_value.values_194;
    for (int index = 0; index < 6; ++index) {
        values_1a0[index] = rhs_value.values_1a0[index];
    }
    skill_data_up_1b8 = rhs_value.skill_data_up_1b8;
    strings_1c4 = rhs_value.strings_1c4;
    skill_data_up_1dc = rhs_value.skill_data_up_1dc;
    skill_data_up_1e8 = rhs_value.skill_data_up_1e8;
    strings_1f4 = rhs_value.strings_1f4;
    aura_appendages_200 = rhs_value.aura_appendages_200;
    value_20c = rhs_value.value_20c;
    value_210 = rhs_value.value_210;
    hardcoding_parameters_214 = rhs_value.hardcoding_parameters_214;
    for (int index = 0; index < 3; ++index) {
        values_220[index] = rhs_value.values_220[index];
    }
    value_22c = rhs_value.value_22c;
    reserved_22d = rhs_value.reserved_22d;
    reserved_22e = rhs_value.reserved_22e;
    reserved_22f = rhs_value.reserved_22f;
    value_230 = rhs_value.value_230;
    value_234 = rhs_value.value_234;
    value_238 = rhs_value.value_238;
    value_23c = rhs_value.value_23c;
    value_23d = rhs_value.value_23d;
    reserved_23e = rhs_value.reserved_23e;
    recovery_statuses_240 = rhs_value.recovery_statuses_240;
    skill_levelups_24c = rhs_value.skill_levelups_24c;
    skill_levelups_258 = rhs_value.skill_levelups_258;
    avatar_select_abilities_264 = rhs_value.avatar_select_abilities_264;
    value_270 = rhs_value.value_270;
    value_274 = rhs_value.value_274;
    value_278 = rhs_value.value_278;
    value_27c = rhs_value.value_27c;
    for (int index = 0; index < 102; ++index) {
        values_280[index] = rhs_value.values_280[index];
    }
    all_skill_items_418 = rhs_value.all_skill_items_418;
    item_overpower_enabled_424 = rhs_value.item_overpower_enabled_424;
    item_overpower_ready_425 = rhs_value.item_overpower_ready_425;
    reserved_426 = rhs_value.reserved_426;
    item_overpower_stats_428 = rhs_value.item_overpower_stats_428;
    for (int index = 0; index < 3; ++index) {
        values_434[index] = rhs_value.values_434[index];
        values_444[index] = rhs_value.values_444[index];
    }
    value_440 = rhs_value.value_440;
    reserved_441 = rhs_value.reserved_441;
    reserved_442 = rhs_value.reserved_442;
    reserved_443 = rhs_value.reserved_443;
    rebirth_450 = rhs_value.rebirth_450;
    conditional_values_468 = rhs_value.conditional_values_468;
    variable_stats_474 = rhs_value.variable_stats_474;
    return *this;
}

// IDA_EA: 0x891A0D4
// IDA_NAME: _ZN22EquipmentParameterInfoC2ERKS_
// DEMANGLED: EquipmentParameterInfo::EquipmentParameterInfo(EquipmentParameterInfo const&)
EquipmentParameterInfo::EquipmentParameterInfo(
    const EquipmentParameterInfo& rhs_value) {
    ++g_EquipmentParameterInfoCount;
    g_EquipmentParameterInfoSize = 1152 * g_EquipmentParameterInfoCount;
    *this = rhs_value;
}

// IDA_EA: 0x89C2C42
// IDA_NAME: _ZN8PositionC2Ev
// DEMANGLED: Position::Position(void)
Position::Position() {
    x = 0;
    y = 0;
    z = 0;
}

// IDA_EA: 0x8513A6E
// IDA_NAME: _ZN16WpBonusPointDataC2Ev
// DEMANGLED: WpBonusPointData::WpBonusPointData(void)
WpBonusPointData::WpBonusPointData() {
    clear();
}

// IDA_EA: 0x8513A82
// IDA_NAME: _ZN16WpBonusPointData5clearEv
// DEMANGLED: WpBonusPointData::clear(void)
WpBonusPointData* WpBonusPointData::clear() {
    type = 2;
    value = 0;
    return this;
}

// IDA_EA: 0x8513A9A
// IDA_NAME: _ZN17ExpBonusPointDataC2Ev
// DEMANGLED: ExpBonusPointData::ExpBonusPointData(void)
ExpBonusPointData::ExpBonusPointData() {
    clear();
}

// IDA_EA: 0x8513AAE
// IDA_NAME: _ZN17ExpBonusPointData5clearEv
// DEMANGLED: ExpBonusPointData::clear(void)
ExpBonusPointData* ExpBonusPointData::clear() {
    type = 2;
    value = 0;
    return this;
}

// IDA_EA: 0x898F084
// IDA_NAME: _ZN17STEquipmentScript13artifact_infoC2Ev
// DEMANGLED: STEquipmentScript::artifact_info::artifact_info(void)
STEquipmentScript::artifact_info::artifact_info() {
    usable_type = 0;
    grade = 0;
    rarity = 0;
    physical_attack = 0.0f;
    magical_attack = 0.0f;
    physical_defense = 0.0f;
    magical_defense = 0.0f;
    strength = 0.0f;
    vitality = 0.0f;
    spirit = 0.0f;
    item_index = 0;
}

// IDA_EA: 0x898F0FE
// IDA_NAME: _ZNK17STEquipmentScript13artifact_info8isUsableEv
// DEMANGLED: STEquipmentScript::artifact_info::isUsable(void)const
int STEquipmentScript::artifact_info::isUsable() const {
    return usable_type || grade || rarity || physical_attack != 0.0f ||
           magical_attack != 0.0f || physical_defense != 0.0f ||
           magical_defense != 0.0f || strength != 0.0f || vitality != 0.0f ||
           spirit != 0.0f || item_index;
}

// IDA_EA: 0x898DB82
// IDA_NAME: _ZN17STEquipmentScriptC2Ev
// DEMANGLED: STEquipmentScript::STEquipmentScript(void)
STEquipmentScript::STEquipmentScript() {
    Clear();
}

// IDA_EA: 0x898E9E4
// IDA_NAME: _ZN17STEquipmentScript5ClearEv
// DEMANGLED: STEquipmentScript::Clear(void)
int STEquipmentScript::Clear() {
    STEquipmentScript* self = this;
    item.Clear();
    self->value_6c0 = 0;
    self->value_768 = 0;
    self->strings_6a8[0].clear();
    self->strings_6a8[2].clear();
    self->strings_6a8[5].clear();
    self->set_name_66c.clear();
    self->values_17c[0] = -1;
    self->values_17c[1] = oldsrv::config::kCharacterLevelMaximum;
    self->values_17c[2] = -1;
    self->values_17c[3] = -1;
    self->values_17c[4] = -1;
    self->string_1a8.clear();
    self->strings_1ac.clear();
    // An equipment script has no valid semantic type until [equipment type]
    // is parsed. Using any real vocabulary value here would turn a truncated
    // script into a different, apparently valid equipment prototype.
    self->values_1b8[0] = oldsrv::config::kEquipmentTypeInvalid;
    self->values_1b8[1] = 0;
    self->values_1b8[2] = 0;
    self->parameter_1c4.clear();
    self->animation_infos_644.clear();
    self->strings_65c.clear();
    self->directory_668.clear();
    self->values_670.clear();
    self->set_parameters_67c.clear();
    self->level_parameters_694.clear();
    self->value_6a0 = 0;
    self->value_6a4 = -1;
    self->avatar_type_select_6c4.clear();
    self->avatar_emblems_6d0.clear();
    self->value_6dc = -1;
    self->value_6e0 = -1;
    self->value_6e4 = 0;
    self->value_6e8 = -1;
    self->impossible_upgrade_6f8 = 0;
    self->impossible_amplify_6f9 = 0;
    self->impossible_disjoint_6fa = 0;
    self->item.value_d8 = 0;
    self->value_6fc = 0;
    self->usable_modules_718.clear();
    self->usable_modules_718.insert(20);
    self->value_730 = 0;
    self->value_731 = 0;
    self->value_734 = 0;
    self->value_738 = 0;
    self->values_76c.clear();
    self->values_778.clear();
    self->values_784.clear();
    self->value_790 = 0;
    self->value_794 = 0;
    self->value_798 = 0;
    self->value_79c = -1;
    self->value_7a0 = -1;
    self->values_7a4.clear();
    self->clear_avatar_7b0 = 0;
    self->strings_7b4.clear();
    self->value_7c0 = 0;
    self->value_7c4 = -1;
    self->value_7c8 = -1;
    self->value_7cc = 0;
    self->enchant_data_7d0.clear();
    self->pairs_7dc.clear();
    self->pairs_7e8.clear();
    self->string_7f4.clear();
    self->string_7f8.clear();
    self->key_command_808 = 0;
    self->value_80c = 3;
    self->character_name_x_810 = 0;
    self->character_name_y_812 = 0;
    self->value_814 = 0;
    self->value_818 = 2;
    self->value_81c = 0;
    self->value_830 = 0;
    self->values_834.clear();
    self->string_840.clear();
    self->back_images_844.clear();
    self->effects_850.clear();
    self->strings_85c.clear();
    self->values_868.clear();
    self->string_87c.clear();
    self->value_880 = 0;
    self->value_884 = 0xff;
    self->value_888 = 0;
    self->value_88c = 0;
    self->value_88d = 1;
    self->value_88e = 0;
    self->value_88f = 0;
    self->value_890 = 0;
    self->value_894 = 0;
    self->full_avatar_flag = 0;
    self->rental_service_type = 0;
    self->skin_emblem_socket_enabled = 0;
    self->hidden_grow_avatar_types.clear();
    self->dictionary_text.clear();
    self->upgrade_limit_table_name.clear();
    self->equipment_grade_text_id = 5;
    self->seed_correction_index = -1;
    self->equipment_growth_type = 0;
    self->equipment_growth_stage = 0;
    self->reserved_8ba = 0;
    self->spectrum_avatar_rgba = 0;
    self->spectrum_avatar_parameter_5 = 0;
    self->spectrum_avatar_parameter_6 = 2;
    self->weapon_overspec_stats.clear();
    self->weapon_overspec_item_categories.clear();
    self->colosseum_disjoint_info.clear();
    self->required_job_skills.clear();
    self->pvp_revision_grade = 0;
    self->special_equipment_type = 0;
    self->extended_equipment_type.clear();
    self->emancipate_type = -1;
    for (int index = 0; index < 0x18; ++index) {
        self->reserved_impossible_equip_module_924[index] = 0;
    }
    self->physical_back_attack_critical_hit = 0.0f;
    self->exp_advantage = 0;
    self->upgrade_exclusive_materials.clear();
    self->preload_appendages.clear();
    self->name_tag_bar_height_rate = 0;
    self->name_tag_bar_alpha = 0;
    for (int index = 0; index < 3; ++index) {
        self->name_tag_bar_offset[index] = 0;
        self->name_tag_offset[index] = 0;
        self->name_tag_image_frames[index] = 0;
    }
    self->name_tag_image.clear();
    self->creature_food_consume_rate = 0;
    self->title_expiry_date = 0;
    self->icon_animation.clear();
    self->icon_animation_index = 0;
    self->usable_creature_indexes.clear();
    self->usable_creature_names.clear();
    // CLIENT_EA: EquipmentScript_InitializeDefaults @0x02040DAD stores
    // the creature-costume enabled flag, then 0x02040DC5 initializes
    // [base visible] to true.  zodiac_04 relies on this default by omitting
    // the optional tag entirely.
    self->creature_costume_base_visible = 1;
    self->creature_costume_random_motions.clear();
    self->creature_costume_additional_animations.clear();
    self->zodiac_type = 0;
    self->charm_decrease_rate = 0;
    self->heraldry_item = 0;
    self->creature_costume_enabled = 0;
    self->reserved_9e6 = 0;
    self->custom_upgrade_type = 0;
    self->daily_purchase_limit = 0;
    self->daily_purchase_scope = ITEM_DAILY_PURCHASE_SCOPE_UNCONFIGURED;
    self->usable_expired_item = 0;
    self->reserved_9f5[0] = 0;
    self->reserved_9f5[1] = 0;
    self->reserved_9f5[2] = 0;
    self->skill_cooltime_set_item_rates.clear();
    return 0;
}

// IDA_EA: 0x898EFA8
// IDA_NAME: _ZN17STEquipmentScript10addAniInfoE17ENUM_CHARACTERJOB
// DEMANGLED: STEquipmentScript::addAniInfo(ENUM_CHARACTERJOB)
EquipmentAniInfoScript* STEquipmentScript::addAniInfo(ENUM_CHARACTERJOB job) {
    return &animation_infos_644[job];
}

// IDA_EA: 0x898EF1A
// IDA_NAME: _ZN17STEquipmentScript10getAniInfoE17ENUM_CHARACTERJOB
// DEMANGLED: STEquipmentScript::getAniInfo(ENUM_CHARACTERJOB)
EquipmentAniInfoScript* STEquipmentScript::getAniInfo(ENUM_CHARACTERJOB job) {
    std::map<ENUM_CHARACTERJOB, EquipmentAniInfoScript>::iterator found =
        animation_infos_644.find(job);
    if (found != animation_infos_644.end()) {
        return &found->second;
    }
    if (job == static_cast<ENUM_CHARACTERJOB>(
                   oldsrv::config::kCharacterJobCommon)) {
        return 0;
    }
    return getAniInfo(static_cast<ENUM_CHARACTERJOB>(
        oldsrv::config::kCharacterJobCommon));
}

// IDA_EA: 0x898EFC8
// IDA_NAME: _ZN17STEquipmentScript17isUpgradableLevelEN15ItemUpgradeType1TEi
// DEMANGLED: STEquipmentScript::isUpgradableLevel(ItemUpgradeType::T,int)
bool STEquipmentScript::isUpgradableLevel(ItemUpgradeType::T upgrade_type,
                                          int level) {
    std::map<ItemUpgradeType::T, std::pair<int, int> >::iterator found =
        upgradable_levels_700.find(upgrade_type);
    if (found != upgradable_levels_700.end() &&
        (found->second.first > level || found->second.second < level)) {
        return false;
    }
    return true;
}

// IDA_EA: 0x898F066
// IDA_NAME: _ZN17STEquipmentScript22isExistUpgradableLevelEv
// DEMANGLED: STEquipmentScript::isExistUpgradableLevel(void)
bool STEquipmentScript::isExistUpgradableLevel() {
    return upgradable_levels_700.size() != 0;
}

// IDA_EA: 0x83D6AC4
// IDA_NAME: _ZN16STKeyCommandUnitC2ERKS_
// DEMANGLED: STKeyCommandUnit::STKeyCommandUnit(STKeyCommandUnit const&)
STKeyCommandUnit::STKeyCommandUnit(const STKeyCommandUnit& rhs)
    : keys(rhs.keys), command(rhs.command), interval(rhs.interval) {}

// IDA_EA: 0x83DB2AE
// IDA_NAME: _ZN16STKeyCommandUnitD2Ev
// DEMANGLED: STKeyCommandUnit::~STKeyCommandUnit()
STKeyCommandUnit::~STKeyCommandUnit() {}

// IDA_EA: 0x83E4C6A
// IDA_NAME: _ZN16STKeyCommandUnitaSERKS_
// DEMANGLED: STKeyCommandUnit::operator=(STKeyCommandUnit const&)
STKeyCommandUnit& STKeyCommandUnit::operator=(const STKeyCommandUnit& rhs) {
    keys = rhs.keys;
    command = rhs.command;
    interval = rhs.interval;
    return *this;
}

// IDA_EA: 0x88C414C
// IDA_NAME: _ZN16STKeyCommandUnit5clearEv
// DEMANGLED: STKeyCommandUnit::clear(void)
STKeyCommandUnit* STKeyCommandUnit::clear() {
    keys.clear();
    command = 0;
    interval = 300;
    return this;
}

// IDA_EA: 0x88C4174
// IDA_NAME: _ZN16STKeyCommandUnitC2Ev
// DEMANGLED: STKeyCommandUnit::STKeyCommandUnit(void)
STKeyCommandUnit::STKeyCommandUnit() : keys(), command(0), interval(300) {
    clear();
}

// IDA_EA: 0x83660EC
// IDA_NAME: _ZN12STKeyCommand5clearEv
// DEMANGLED: STKeyCommand::clear(void)
STKeyCommand* STKeyCommand::clear() {
    key_commands.clear();
    command_states.clear();
    type = 1;
    value_1c = 0;
    enabled = 1;
    return this;
}

// IDA_EA: 0x8366128
// IDA_NAME: _ZN12STKeyCommandC2Ev
// DEMANGLED: STKeyCommand::STKeyCommand(void)
STKeyCommand::STKeyCommand()
    : key_commands(), command_states(), type(1), value_1c(0), enabled(1),
      reserved_21(0), reserved_22(0), reserved_23(0) {
    clear();
}

// IDA_EA: 0x83755FC
// IDA_NAME: _ZN12STKeyCommandD2Ev
// DEMANGLED: STKeyCommand::~STKeyCommand()
STKeyCommand::~STKeyCommand() {}

// IDA_EA: 0x88C167A
// IDA_NAME: _Z13importCommandP12STKeyCommand
// DEMANGLED: importCommand(STKeyCommand *)
int importCommand(STKeyCommand* command) {
    if (command == 0) {
        return 0;
    }

    STKeyCommandUnit unit;
    command->key_commands.clear();
    while (1) {
        const DNFLEX_TOKEN token = g_dnfLex.getToken();
        if (token == DNF_TOK_EOF || token == DNF_TOK_TYPE) {
            break;
        }

        if (token == DNF_TOK_CUSTOM_DATA) {
            const std::map<std::string, int>::const_iterator found =
                g_mapKeyNameIndexTable.find(
                    g_dnfLex.getCustomData());
            if (found != g_mapKeyNameIndexTable.end()) {
                unit.keys.push_back(found->second);
            }
        } else if (token == DNF_TOK_DECIMAL) {
            unit.command = g_dnfLex.getDecimal();
        } else if (token == DNF_TOK_STRING) {
            const char* state = g_dnfLex.getString();
            if (std::strcmp(state, "DOWN") == 0) {
                command->type = 0;
            } else if (std::strcmp(state, "DOWN ONCE") == 0) {
                command->type = 1;
            } else if (std::strcmp(state, "UP") == 0) {
                command->type = 2;
            } else if (std::strcmp(state, "UP ONCE") == 0) {
                command->type = 3;
            }
        } else if (token == DNF_TOK_CONNECTOR) {
            const char connector = *g_dnfLex.getConnector();
            if (connector == '&') {
                if (!unit.keys.empty()) {
                    command->command_states = unit.keys;
                }
            } else {
                if (connector == '!') {
                    unit.interval = 150;
                } else if (connector == ',') {
                    unit.interval = 300;
                } else if (connector == '~') {
                    unit.interval = 1000;
                }
                if (!unit.keys.empty()) {
                    command->key_commands.push_back(unit);
                }
            }
            unit.clear();
        }
    }
    if (!unit.keys.empty()) {
        command->key_commands.push_back(unit);
    }
    return 1;
}

// IDA_EA: 0x85141C4
// IDA_NAME: _ZN7DyeInfoD2Ev
// DEMANGLED: DyeInfo::~DyeInfo()
DyeInfo::~DyeInfo() {}

// IDA_EA: 0x89C36DA
// IDA_NAME: _ZN12STItemScript10SEXPERTJOBD2Ev
// DEMANGLED: STItemScript::SEXPERTJOB::~SEXPERTJOB()
STItemScript::SEXPERTJOB::~SEXPERTJOB() {}

// IDA_EA: 0x89C3AF6
// IDA_NAME: _ZN12STItemScript10SEXPERTJOBaSERKS0_
// DEMANGLED: STItemScript::SEXPERTJOB::operator=(STItemScript::SEXPERTJOB const&)
STItemScript::SEXPERTJOB& STItemScript::SEXPERTJOB::operator=(
    const SEXPERTJOB& rhs) {
    result_variation = rhs.result_variation;
    additional_exp = rhs.additional_exp;
    disjoint_big_win_rate = rhs.disjoint_big_win_rate;
    disjoint_result_variation = rhs.disjoint_result_variation;
    material_variation = rhs.material_variation;
    compound_rate = rhs.compound_rate;
    usable = rhs.usable;
    return *this;
}

// IDA_EA: 0x89D4C7A
// IDA_NAME: _ZN12STItemScript10SEXPERTJOB7SUSABLED2Ev
// DEMANGLED: STItemScript::SEXPERTJOB::SUSABLE::~SUSABLE()
STItemScript::SEXPERTJOB::SUSABLE::~SUSABLE() {}

// IDA_EA: 0x89C2C64
// IDA_NAME: _ZN6effect8STEffect5clearEv
// DEMANGLED: effect::STEffect::clear(void)
effect::STEffect* effect::STEffect::clear() {
    attach_target = 0;
    type = 0;
    attach_position = 0;
    z_revision = 0;
    index = 0;
    options = 0;
    module_type = 20;
    effect_name.clear();
    return this;
}

// IDA_EA: 0x89C2CB4
// IDA_NAME: _ZN6effect8STEffectC2Ev
// DEMANGLED: effect::STEffect::STEffect(void)
effect::STEffect::STEffect() : effect_name() {
    clear();
}

// IDA_EA: 0x89CB7C0
// IDA_NAME: _ZN6effect8STEffectC2ERKS0_
// DEMANGLED: effect::STEffect::STEffect(effect::STEffect const&)
effect::STEffect::STEffect(const STEffect& other) : effect_name(other.effect_name) {
    attach_target = other.attach_target;
    type = other.type;
    attach_position = other.attach_position;
    z_revision = other.z_revision;
    index = other.index;
    options = other.options;
    module_type = other.module_type;
}

// IDA_EA: 0x89CB8BA
// IDA_NAME: _ZN6effect8STEffectaSERKS0_
// DEMANGLED: effect::STEffect::operator=(effect::STEffect const&)
effect::STEffect& effect::STEffect::operator=(const STEffect& other) {
    attach_target = other.attach_target;
    type = other.type;
    attach_position = other.attach_position;
    z_revision = other.z_revision;
    index = other.index;
    options = other.options;
    module_type = other.module_type;
    effect_name = other.effect_name;
    return *this;
}

// IDA_EA: 0x89C4FD4
// IDA_NAME: _ZN6effect8STEffectD2Ev
// DEMANGLED: effect::STEffect::~STEffect()
effect::STEffect::~STEffect() {}

// IDA_EA: 0x83DB300
// IDA_NAME: _ZN22EquipmentParameterInfo11SASPROPERTYD2Ev
// DEMANGLED: EquipmentParameterInfo::SASPROPERTY::~SASPROPERTY()
EquipmentParameterInfo::SASPROPERTY::~SASPROPERTY() {}

// IDA_EA: 0x89D2CF2
// IDA_NAME: _ZN22EquipmentParameterInfo26EquipmentAuraAppendageDataD2Ev
// DEMANGLED: EquipmentParameterInfo::EquipmentAuraAppendageData::~EquipmentAuraAppendageData()
EquipmentParameterInfo::EquipmentAuraAppendageData::~EquipmentAuraAppendageData() {}

// IDA_EA: 0x891A4C6
// IDA_NAME: _ZN22EquipmentParameterInfoD2Ev
// DEMANGLED: EquipmentParameterInfo::~EquipmentParameterInfo()
EquipmentParameterInfo::~EquipmentParameterInfo() {
    --g_EquipmentParameterInfoCount;
    g_EquipmentParameterInfoSize = 1152 * g_EquipmentParameterInfoCount;
}

// IDA_EA: 0x89C2E48
// IDA_NAME: _ZN22EquipmentParameterInfo26getEquipmentPhysicalAttackEi
// DEMANGLED: EquipmentParameterInfo::getEquipmentPhysicalAttack(int)
char* EquipmentParameterInfo::getEquipmentPhysicalAttack(int index) {
    return values_000[21 + index].bytes;
}

// IDA_EA: 0x89C2E5C
// IDA_NAME: _ZN22EquipmentParameterInfo27getEquipmentPhysicalDefenseEi
// DEMANGLED: EquipmentParameterInfo::getEquipmentPhysicalDefense(int)
char* EquipmentParameterInfo::getEquipmentPhysicalDefense(int index) {
    return values_000[23 + index].bytes;
}

// IDA_EA: 0x89C2E70
// IDA_NAME: _ZN22EquipmentParameterInfo25getEquipmentMagicalAttackEi
// DEMANGLED: EquipmentParameterInfo::getEquipmentMagicalAttack(int)
char* EquipmentParameterInfo::getEquipmentMagicalAttack(int index) {
    return values_000[25 + index].bytes;
}

// IDA_EA: 0x89C2E84
// IDA_NAME: _ZN22EquipmentParameterInfo26getEquipmentMagicalDefenseEi
// DEMANGLED: EquipmentParameterInfo::getEquipmentMagicalDefense(int)
char* EquipmentParameterInfo::getEquipmentMagicalDefense(int index) {
    return values_000[27 + index].bytes;
}

// IDA_EA: 0x89C2E98
// IDA_NAME: _ZN22EquipmentParameterInfo9addStringESs
// DEMANGLED: EquipmentParameterInfo::addString(std::string)
int EquipmentParameterInfo::addString(std::string value) {
    std::map<int, std::string>* strings = &strings_1c4;

    int result = -1;
    for (std::map<int, std::string>::iterator it = strings->begin();
         it != strings->end();
         ++it) {
        if (it->second == value) {
            result = it->first;
            break;
        }
    }

    if (result == -1) {
        result = static_cast<int>(strings->size()) + 1;
        (*strings)[result] = value;
    }
    return result;
}

// IDA_EA: 0x89C36F0
// IDA_NAME: _ZN12STItemScriptD2Ev
// DEMANGLED: STItemScript::~STItemScript()
STItemScript::~STItemScript() {}

// IDA_EA: 0x89C3B6C
// IDA_NAME: _ZN12STItemScriptaSERKS_
// DEMANGLED: STItemScript::operator=(STItemScript const&)
STItemScript& STItemScript::operator=(const STItemScript& rhs_value) {
    STItemScript* self = this;
    const STItemScript* rhs = &rhs_value;
    self->index = rhs->index;
    self->grade = rhs->grade;
    for (int index = 0; index < 7; ++index) {
        self->values_08[index] = rhs->values_08[index];
    }
    self->value_24 = rhs->value_24;
    self->value_28 = rhs->value_28;
    self->value_2c = rhs->value_2c;
    self->value_30 = rhs->value_30;
    self->value_31 = rhs->value_31;
    self->value_32 = rhs->value_32;
    self->value_34 = rhs->value_34;
    for (int index = 0; index < oldsrv::config::kCharacterJobCount; ++index) {
        self->usable_job_flags[index] = rhs->usable_job_flags[index];
    }
    self->usable_jobs = rhs->usable_jobs;
    for (int index = 0; index < 4; ++index) {
        self->values_60[index] = rhs->values_60[index];
    }
    self->icon = rhs->icon;
    self->icon_index = rhs->icon_index;
    self->field_image = rhs->field_image;
    self->field_image_index = rhs->field_image_index;
    self->tarotcard_view = rhs->tarotcard_view;
    self->tarotcard_view_index = rhs->tarotcard_view_index;
    self->name = rhs->name;
    self->int_data = rhs->int_data;
    self->string_data = rhs->string_data;
    self->value_a4 = rhs->value_a4;
    self->value_a5 = rhs->value_a5;
    self->value_a6 = rhs->value_a6;
    self->value_a7 = rhs->value_a7;
    self->values_a8[0] = rhs->values_a8[0];
    self->values_a8[1] = rhs->values_a8[1];
    for (int index = 0; index < 6; ++index) {
        self->strings_b0[index] = rhs->strings_b0[index];
    }
    for (int index = 0; index < 3; ++index) {
        self->values_c8[index] = rhs->values_c8[index];
    }
    self->value_d4 = rhs->value_d4;
    self->value_d5 = rhs->value_d5;
    self->value_d6 = rhs->value_d6;
    self->value_d7 = rhs->value_d7;
    self->value_d8 = rhs->value_d8;
    self->value_dc = rhs->value_dc;
    self->value_dd = rhs->value_dd;
    self->value_de = rhs->value_de;
    self->value_df = rhs->value_df;
    self->usable_worlds = rhs->usable_worlds;
    self->values_f8[0] = rhs->values_f8[0];
    self->values_f8[1] = rhs->values_f8[1];
    self->value_100 = rhs->value_100;
    self->value_101 = rhs->value_101;
    self->value_102 = rhs->value_102;
    self->value_103 = rhs->value_103;
    self->value_104 = rhs->value_104;
    self->value_108 = rhs->value_108;
    self->special_monster_drop = rhs->special_monster_drop;
    self->value_112 = rhs->value_112;
    self->value_113 = rhs->value_113;
    self->special_drop_items = rhs->special_drop_items;
    self->item_categories = rhs->item_categories;
    self->usable_upgrade_character_level = rhs->usable_upgrade_character_level;
    self->value_13a = rhs->value_13a;
    self->expert_job = rhs->expert_job;
    self->dye_info = rhs->dye_info;
    self->value_178 = rhs->value_178;
    return *this;
}

// IDA_EA: 0x89D15C2
// IDA_NAME: _ZN18STChangeStatusRateD2Ev
// DEMANGLED: STChangeStatusRate::~STChangeStatusRate()
STChangeStatusRate::~STChangeStatusRate() {}

// IDA_EA: 0x89D1132
// IDA_NAME: _ZN22stSetItemBackImageInfoD2Ev
// DEMANGLED: stSetItemBackImageInfo::~stSetItemBackImageInfo()
stSetItemBackImageInfo::~stSetItemBackImageInfo() {}

// IDA_EA: 0x898E298
// IDA_NAME: _ZN17STEquipmentScriptD2Ev
// DEMANGLED: STEquipmentScript::~STEquipmentScript()
STEquipmentScript::~STEquipmentScript() {
    STKeyCommand* key_command = key_command_808;
    if (key_command != 0) {
        key_command->~STKeyCommand();
        ::operator delete(key_command);
    }
    key_command_808 = 0;
}

// IDA_EA: 0x8991856
// IDA_NAME: _Z33EquipmentScriptSpecialMonsterDropP17STEquipmentScriptSsPKc
// DEMANGLED: EquipmentScriptSpecialMonsterDrop(STEquipmentScript *,std::string,char const*)
int EquipmentScriptSpecialMonsterDrop(STEquipmentScript* script,
                                      std::string tag,
                                      const char*) {
    if (tag == "[special monster drop]") {
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        script->item.special_monster_drop.enabled = value != 0;
        return 1;
    }

    std::string text;
    if (tag == "[difficulty for extra drop]") {
        while (ScanStr(&text) == 1) {
            if (text == "[easy]") {
                script->item.special_monster_drop.extra_drop_easy = 1;
            } else if (text == "[medium]") {
                script->item.special_monster_drop.extra_drop_medium = 1;
            } else if (text == "[hard]") {
                script->item.special_monster_drop.extra_drop_hard = 1;
            } else if (text == "[ultimate]") {
                script->item.special_monster_drop.extra_drop_ultimate = 1;
            } else if (text == "[hero]") {
                script->item.special_monster_drop.extra_drop_hero = 1;
            } else if (text == "[all]") {
                script->item.special_monster_drop.extra_drop_easy = 1;
                script->item.special_monster_drop.extra_drop_medium = 1;
                script->item.special_monster_drop.extra_drop_hard = 1;
                script->item.special_monster_drop.extra_drop_ultimate = 1;
                script->item.special_monster_drop.extra_drop_hero = 1;
            }
        }
        return 1;
    }

    if (tag == "[dungeon type for extra drop]") {
        while (ScanStr(&text) == 1) {
            if (text == "[normal]") {
                script->item.special_monster_drop.dungeon_normal = 1;
            } else if (text == "[ancient]") {
                script->item.special_monster_drop.dungeon_ancient = 1;
            } else if (text == "[dimension]") {
                script->item.special_monster_drop.dungeon_dimension = 1;
            } else if (text == "[all]") {
                script->item.special_monster_drop.dungeon_normal = 1;
                script->item.special_monster_drop.dungeon_ancient = 1;
                script->item.special_monster_drop.dungeon_dimension = 1;
            }
        }
        return 1;
    }
    // Only the three special-monster-drop productions above belong to this
    // helper.  Returning success for every other tag used to make ScanType
    // consume an arbitrary payload as if it were a sequence of top-level
    // tags.  The outer importer now fails closed on every unowned production.
    return 0;
}

// CLIENT_EA: ImportEquipmentScript @0x2041ED0.
// The target client keeps [add rate] and [item] inside the owning
// [colosseum disjoint info] block.  Reading either child as a top-level tag
// loses its closing delimiter and was the concrete reason the old catch-all
// appeared to work while silently desynchronizing the token stream.
static int ImportColosseumDisjointInfo(STEquipmentScript* script) {
    if (script == 0) {
        return 0;
    }

    STEquipmentScript::ColosseumDisjointInfo staged;
    bool add_rate_seen = false;
    bool done = false;
    std::string tag;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/colosseum disjoint info]") {
            done = true;
            break;
        }
        if (tag == "[add rate]") {
            if (add_rate_seen) {
                return 0;
            }
            bool success = false;
            const int add_rate = ScanInt(&success);
            if (!success || add_rate < 0) {
                return 0;
            }
            std::string close_tag;
            if (ScanType(close_tag, true) != 1 ||
                close_tag != "[/add rate]") {
                return 0;
            }
            staged.add_rate = add_rate;
            add_rate_seen = true;
            continue;
        }
        if (tag == "[item]") {
            bool success = false;
            const int item_id = ScanInt(&success);
            if (!success || item_id <= 0) {
                return 0;
            }
            const int count = ScanInt(&success);
            if (!success || count <= 0) {
                return 0;
            }
            std::string close_tag;
            if (ScanType(close_tag, true) != 1 || close_tag != "[/item]") {
                return 0;
            }
            staged.reward_items.push_back(std::make_pair(item_id, count));
            continue;
        }
        return 0;
    }

    if (!done || !add_rate_seen || staged.reward_items.empty()) {
        return 0;
    }
    script->colosseum_disjoint_info = staged;
    return 1;
}

// IDA_EA: 0x8990F1F
// IDA_NAME: _Z16GetEquipmentTypePKc
// DEMANGLED: GetEquipmentType(char const*)
int GetEquipmentType(const char* text) {
    // CLIENT_EA: EquipmentType_FromPvfTokenW @0x01F98030.
    // The mapper owns the complete semantic vocabulary.  Physical inventory
    // routing is deliberately handled by CInventory's slot accessor instead
    // of collapsing vocabulary values here.
    static const char* const kTags[
        oldsrv::config::kEquipmentTypeVocabularyCount] = {
        "[hat avatar]", "[hair avatar]", "[face avatar]", "[coat avatar]",
        "[pants avatar]", "[shoes avatar]", "[breast avatar]",
        "[waist avatar]", "[skin avatar]", "[aurora avatar]",
        "[weapon avatar]", "[weapon]", "[title name]", "[coat]",
        "[shoulder]", "[pants]", "[shoes]", "[waist]", "[amulet]",
        "[wrist]", "[ring]", "[support]", "[magic stone]",
        "[support weapon]", "[creature]", "[artifact red]",
        "[artifact blue]", "[artifact green]", "[name tag]", "[charm]"};
    for (int i = 0;
         i < oldsrv::config::kEquipmentTypeVocabularyCount;
         ++i) {
        if (std::strcmp(text, kTags[i]) == 0) {
            return i;
        }
    }
    return oldsrv::config::kEquipmentTypeInvalid;
}

// CLIENT_EA: 0x14DFB60
// CLIENT_NAME: GetGrowAvatarTypeByName
// The client compares these PVF strings exactly and returns 37 when none
// matches. Several spellings are intentionally retained from the client.
ENUM_GROW_AVATAR_TYPE GetGrowAvatarTypeByName(const char* text) {
    static const char* const kGrowAvatarTypeNames[GROW_AVATAR_TYPE_INVALID] = {
        "Weapon Master Gloves",
        "Soul Bringer Aura",
        "Berserker Red Eye",
        "Asura Red Eye Patch",
        "Demonic Swordman Black Hand",
        "Nen Master Aura",
        "Striker Wrist Wrap",
        "Street Fighter Band",
        "Grappler Hair Band",
        "Ranger Cigarette",
        "Launcher Heavy Weapon",
        "Mechanic Robot",
        "Spitfire Magazine",
        "Ranger Necklace",
        "Crusader Aura",
        "Infighter Aura",
        "Exocist Ghost",
        "Avenger Aura",
        "Elemantal Master Aura",
        "Summoner Book",
        "Summoner Floor Mark",
        "Battle Mage Gloves",
        "Witch Aid Kit",
        "Creator Coordination",
        "Rogue White Eye",
        "Necromencer Aura",
        "Elemental Bomber Elemental",
        "Glacial Master Breath",
        "Sword Master Light",
        "Demon Slayer Aura",
        "JianShen Blue Eye",
        "JianShen Sword",
        "Darklord Aura",
        "Blood Evil Injury",
        "Blood Evil Blood",
        "Indaratian Tattoo",
        "Indaratian Power"
    };

    if (text == 0) {
        return GROW_AVATAR_TYPE_INVALID;
    }
    for (int type = GROW_AVATAR_WEAPON_MASTER_GLOVES;
         type < GROW_AVATAR_TYPE_INVALID; ++type) {
        if (std::strcmp(text, kGrowAvatarTypeNames[type]) == 0) {
            return static_cast<ENUM_GROW_AVATAR_TYPE>(type);
        }
    }
    return GROW_AVATAR_TYPE_INVALID;
}

// CLIENT_EA: 0x154DFF0
// CLIENT_NAME: GetEquipmentGradeTextIdByName
int GetEquipmentGradeTextIdByName(const char* text) {
    if (text == 0) {
        return 5;
    }
    if (std::strcmp(text, "lowest") == 0) {
        return 23207;
    }
    if (std::strcmp(text, "lower") == 0) {
        return 4006;
    }
    if (std::strcmp(text, "normal") == 0) {
        return 27171;
    }
    if (std::strcmp(text, "upper") == 0) {
        return 24048;
    }
    if (std::strcmp(text, "superlative") == 0) {
        return 29296;
    }
    return 5;
}

// IDA_EA: 0x8990F66
// IDA_NAME: _Z19getAvatarEmblemTypePKc
// DEMANGLED: getAvatarEmblemType(char const*)
int getAvatarEmblemType(const char* text) {
    if (std::strncmp(text, "[A socket]", 10u) == 0) return 1;
    if (std::strncmp(text, "[B socket]", 10u) == 0) return 2;
    if (std::strncmp(text, "[C socket]", 10u) == 0) return 4;
    if (std::strncmp(text, "[D socket]", 10u) == 0) return 8;
    if (std::strncmp(text, "[S socket]", 10u) == 0) return 16;
    if (std::strncmp(text, "[M socket]", 10u) == 0) return 65519;
    if (std::strncmp(text, "[All socket]", 12u) == 0) return 65535;
    return 0;
}

// IDA_EA: 0x89BF6CA
// IDA_NAME: _ZL20GetExpertJobTypeListP12STItemScript
// DEMANGLED: GetExpertJobTypeList(STItemScript *)
static __attribute__((noinline, used)) int GetExpertJobTypeList(
    STItemScript* script) {
    if (!script) {
        return 0;
    }
    std::vector<STItemScript::SEXPERTJOB::SUSABLE>* usable =
        &script->expert_job.usable;
    usable->clear();

    std::string text;
    while (ScanStr(&text) == 1) {
        int type = 0;
        if (text == "enchanter") {
            type = 1;
        } else if (text == "alchemist") {
            type = 2;
        } else if (text == "disjointer") {
            type = 3;
        } else if (text == "doll_controller") {
            type = 4;
        } else if (text == "all") {
            type = 5;
        } else {
            return 0;
        }
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        STItemScript::SEXPERTJOB::SUSABLE entry;
        entry.type = type;
        entry.value = value;
        usable->push_back(entry);
    }
    return !usable->empty();
}

// IDA_EA: 0x89BFC2F
// IDA_NAME: _ZL34GetExpertJobValueMaterialVariationP12STItemScript
// DEMANGLED: GetExpertJobValueMaterialVariation(STItemScript *)
static __attribute__((noinline, used)) bool
GetExpertJobValueMaterialVariation(STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.material_variation = ScanFloat(&success);
    return script->expert_job.material_variation > -100.0f && success;
}

// IDA_EA: 0x89BFC84
// IDA_NAME: _ZL29GetExpertJobValueCompoundRateP12STItemScript
// DEMANGLED: GetExpertJobValueCompoundRate(STItemScript *)
static __attribute__((noinline, used)) bool GetExpertJobValueCompoundRate(
    STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.compound_rate = ScanFloat(&success);
    return success;
}

// IDA_EA: 0x89BFCB5
// IDA_NAME: _ZL27GetExpertJobResultVariationP12STItemScript
// DEMANGLED: GetExpertJobResultVariation(STItemScript *)
static __attribute__((noinline, used)) bool GetExpertJobResultVariation(
    STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.result_variation.value_00 = ScanFloat(&success);
    if (success) {
        script->expert_job.result_variation.value_04 =
            ScanFloat(&success);
    }
    return success;
}

// IDA_EA: 0x89BFD0B
// IDA_NAME: _ZL30GetExpertJobDisjointBigWinRateP12STItemScript
// DEMANGLED: GetExpertJobDisjointBigWinRate(STItemScript *)
static __attribute__((noinline, used)) bool GetExpertJobDisjointBigWinRate(
    STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.disjoint_big_win_rate = ScanFloat(&success);
    return success;
}

// IDA_EA: 0x89BFD3C
// IDA_NAME: _ZL35GetExpertJobDisjointResultVariationP12STItemScript
// DEMANGLED: GetExpertJobDisjointResultVariation(STItemScript *)
static __attribute__((noinline, used)) bool
GetExpertJobDisjointResultVariation(STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.disjoint_result_variation =
        ScanFloat(&success);
    return success;
}

// IDA_EA: 0x89BFD6D
// IDA_NAME: _ZL29GetExpertJobAdditionalGainExpP12STItemScript
// DEMANGLED: GetExpertJobAdditionalGainExp(STItemScript *)
static __attribute__((noinline, used)) bool GetExpertJobAdditionalGainExp(
    STItemScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    script->expert_job.additional_exp.value_00 = ScanFloat(&success);
    if (success) {
        script->expert_job.additional_exp.value_04 = ScanInt(&success);
    }
    return success;
}

// CLIENT_EA: 0x02005FA0
// CLIENT_NAME: ReadItemCategoryList
static int GetOfficialItemCategory(const std::string& text,
                                   int* category) {
    if (category == 0) {
        return 0;
    }
    if (text == "monster card") {
        *category = STItemScript::ITEM_CATEGORY_MONSTER_CARD;
    } else if (text == "cannot bind") {
        *category = STItemScript::ITEM_CATEGORY_CANNOT_BIND;
    } else if (text == "boss drop") {
        *category = STItemScript::ITEM_CATEGORY_BOSS_DROP;
    } else if (text == "expertjob") {
        *category = STItemScript::ITEM_CATEGORY_EXPERT_JOB;
    } else if (text == "recipe") {
        *category = STItemScript::ITEM_CATEGORY_RECIPE;
    } else if (text == "legacy") {
        *category = STItemScript::ITEM_CATEGORY_LEGACY;
    } else if (text == "event") {
        *category = STItemScript::ITEM_CATEGORY_EVENT;
    } else if (text == "colosseum equipment") {
        *category = STItemScript::ITEM_CATEGORY_COLOSSEUM_EQUIPMENT;
    } else if (text == "ENUM_ITEM_CATEGORY_UNUPGRADABLE") {
        *category = STItemScript::ITEM_CATEGORY_UNUPGRADABLE;
    } else {
        return 0;
    }
    return 1;
}

int ReadItemCategoryList(std::set<int>* categories) {
    if (categories == 0) {
        return 0;
    }
    std::string text;
    while (ScanStr(&text) == 1) {
        int category = STItemScript::ITEM_CATEGORY_NONE;
        if (GetOfficialItemCategory(text, &category) != 1) {
            return 0;
        }
        categories->insert(category);
    }
    return 1;
}

static int ReadEquipmentItemCategoryList(STEquipmentScript* script) {
    if (script == 0) {
        return 0;
    }
    std::string text;
    while (ScanStr(&text) == 1) {
        if (text == "event_dimension_experience") {
            // CLIENT_EA: ReadItemCategoryList @0x02005FA0 consumes this
            // unregistered trailing STRING and returns false.  The equipment
            // importer call site @0x0204CE0A deliberately ignores that return,
            // so only the preceding official EVENT=8 category is retained.
            // Keep the exception equipment-local and require that exact
            // official prefix; shared stackable/weapon-overspec readers must
            // continue to reject unknown categories.
            if (script->item.item_categories.count(
                    STItemScript::ITEM_CATEGORY_EVENT) == 0) {
                return 0;
            }
            continue;
        }
        int category = STItemScript::ITEM_CATEGORY_NONE;
        if (GetOfficialItemCategory(text, &category) != 1) {
            return 0;
        }
        script->item.item_categories.insert(category);
    }
    return 1;
}

// IDA_EA: 0x89BFDC5
// IDA_NAME: _ZL15GetItemCategoryP12STItemScript
// DEMANGLED: GetItemCategory(STItemScript *)
static __attribute__((noinline, used)) int GetItemCategory(
    STItemScript* script) {
    if (!script) {
        return 0;
    }
    std::set<int>* categories = &script->item_categories;
    std::string text;
    while (ScanStr(&text) == 1) {
        int category = 0;
        if (text == "monster card") {
            category = 1;
        } else if (text == "cannot bind") {
            category = 2;
        } else if (text == "boss drop") {
            category = 3;
        } else {
            return 0;
        }
        categories->insert(category);
    }
    return 1;
}

// IDA_EA: 0x89C019B
// IDA_NAME: _ZL19GetAuraAvatarOptionP17STEquipmentScript
// DEMANGLED: GetAuraAvatarOption(STEquipmentScript *)
static __attribute__((noinline, used)) bool GetAuraAvatarOption(
    STEquipmentScript* script) {
    if (!script) {
        return false;
    }
    bool success = true;
    std::string text;
    ScanStr(&text);
    if (text == "[party teleport]") {
        script->value_884 = 0;
        script->value_888 = ScanInt(&success);
    } else if (text == "[none]") {
        script->value_884 = 1;
        script->value_888 = 0;
    } else if (text == "[solo teleport]") {
        script->value_884 = 2;
        script->value_888 = ScanInt(&success);
    } else {
        return false;
    }
    return success;
}

static float float_from_bits(int value) {
    float out = 0.0f;
    std::memcpy(&out, &value, sizeof(out));
    return out;
}

// IDA_EA: 0x8991086
// IDA_NAME: _Z15GetSkillLevelUpPSt6vectorIfSaIfEE
// DEMANGLED: GetSkillLevelUp(std::vector<float,std::allocator<float>> *)
bool GetSkillLevelUp(std::vector<float>* values)
    __asm__(DNF_COMPILER_SYMBOL("_Z15GetSkillLevelUpPSt6vectorIfSaIfEE"));
bool GetSkillLevelUp(std::vector<float>* values) {
    std::string text;
    bool is_type = false;
    int scanned = -1;
    while (ScanTypeOrStr(is_type, text, true) == 1) {
        if (is_type) {
            if (text == "[/skill levelup]") {
                return true;
            }
            if (text == "[Priest]") {
                // DNF12 title scripts use this exact capitalized TYPE token as
                // a job enum operand.  It is not a nested field and must map
                // to the official priest job rather than the common fallback.
                text = "[priest]";
                is_type = false;
            } else {
                return false;
            }
        }
        // CLIENT_EA: SASProperty_ParseSkillLevelupTriples @0x02113A4B;
        // EQUIPMENT_ACTION_SKILL_LEVEL_UP is dispatcher opcode 28.
        values->push_back(float_from_bits(1105199104));
        if (text == "[common]") {
            values->push_back(
                static_cast<float>(oldsrv::config::kCharacterJobCommon));
        } else {
            values->push_back(static_cast<float>(
                static_cast<unsigned int>(::getCharacterJob(text.c_str()))));
        }
        if (!ScanInt(&scanned)) {
            return false;
        }
        values->push_back(static_cast<float>(scanned));
        if (!ScanInt(&scanned)) {
            return false;
        }
        values->push_back(static_cast<float>(scanned));
    }
    return false;
}

// IDA_EA: 0x8991384
// IDA_NAME: _Z18GetStatByConditionPSt6vectorIfSaIfEE
// DEMANGLED: GetStatByCondition(std::vector<float,std::allocator<float>> *)
int GetStatByCondition(std::vector<float>* values)
    __asm__(DNF_COMPILER_SYMBOL("_Z18GetStatByConditionPSt6vectorIfSaIfEE"));
int GetStatByCondition(std::vector<float>* values) {
    values->push_back(float_from_bits(1108869120));
    std::string text;
    if (ScanStr(&text) != 1) {
        return 0;
    }
    const float status = static_cast<float>(getEquipmentActiveStatusType(text));
    if (ScanStr(&text) != 1) {
        return 0;
    }
    const float is_percent = (text == "%") ? 1.0f : 0.0f;
    bool success = false;
    const float value = static_cast<float>(ScanInt(&success));
    if (!success) {
        return 0;
    }
    values->push_back(status);
    values->push_back(is_percent);
    values->push_back(value);
    return 1;
}

// IDA_EA: 0x89914B9
// IDA_NAME: _Z12GetStatValuePSt6vectorIfSaIfEE
// DEMANGLED: GetStatValue(std::vector<float,std::allocator<float>> *)
int GetStatValue(std::vector<float>* values)
    __asm__(DNF_COMPILER_SYMBOL("_Z12GetStatValuePSt6vectorIfSaIfEE"));
int GetStatValue(std::vector<float>* values) {
    std::string text;
    if (ScanStr(&text) != 1) {
        return 0;
    }
    const float status = static_cast<float>(getEquipmentActiveStatusType(text));
    if (ScanStr(&text) != 1) {
        return 0;
    }
    const float is_percent = (text == "%") ? 1.0f : 0.0f;
    bool success = false;
    const float value = static_cast<float>(ScanInt(&success));
    if (!success) {
        return 0;
    }
    values->push_back(status);
    values->push_back(is_percent);
    values->push_back(value);
    return 1;
}

// IDA_EA: 0x89915D4
// IDA_NAME: _Z7GetStatPSt6vectorIfSaIfEE
// DEMANGLED: GetStat(std::vector<float,std::allocator<float>> *)
int GetStat(std::vector<float>* values) __asm__(DNF_COMPILER_SYMBOL("_Z7GetStatPSt6vectorIfSaIfEE"));
int GetStat(std::vector<float>* values) {
    values->push_back(float_from_bits(1094713344));
    return GetStatValue(values);
}

// IDA_EA: 0x89BD844
// IDA_NAME: _ZL15GetItemGrowtypePN22EquipmentParameterInfo11SASPROPERTYE
// DEMANGLED: GetItemGrowtype(EquipmentParameterInfo::SASPROPERTY *)
static __attribute__((noinline, used)) bool GetItemGrowtype(
    EquipmentParameterInfo::SASPROPERTY* property) {
    if (!property) {
        return false;
    }
    std::string text;
    if (ScanStr(&text) != 1) {
        return false;
    }
    property->item_growtype = ::getCharacterJob(text.c_str());
    return ScanInt(&property->item_id) != 0;
}

// IDA_EA: 0x89BD8EA
// IDA_NAME: _ZL22GetSkillApplyConditionPN22EquipmentParameterInfo11SASPROPERTYE
// DEMANGLED: GetSkillApplyCondition(EquipmentParameterInfo::SASPROPERTY *)
static __attribute__((noinline, used)) int GetSkillApplyCondition(
    EquipmentParameterInfo::SASPROPERTY* property) {
    if (!property) {
        return 0;
    }
    std::string tag;
    bool done = false;
    while (!done && ScanType(tag, true) == 1) {
        if (tag == "[/skill apply condition]") {
            done = true;
        } else if (tag == "[lower bound level]") {
            if (!ScanInt(&property->lower_bound_level)) {
                return 0;
            }
        } else if (tag == "[upper bound level]") {
            if (!ScanInt(&property->upper_bound_level)) {
                return 0;
            }
        } else if (tag == "[value]") {
            if (!ScanInt(&property->value)) {
                return 0;
            }
        } else if (tag == "[skill group]") {
            std::string group;
            if (ScanStr(&group) != 1) {
                return 0;
            }
            if (group == "[passive]") {
                property->skill_group = 1;
            } else if (group == "[active]") {
                property->skill_group = 0;
            } else if (group == "[all]") {
                property->skill_group = -1;
            } else {
                return 0;
            }
        } else if (tag == "[extra condition]") {
            int flags = 0;
            std::string condition;
            while (ScanStr(&condition) == 1) {
                if (condition == "[normal skill]") {
                    flags |= 1;
                } else if (condition == "[consume item skill]") {
                    flags |= 2;
                } else if (condition == "[ex skill]") {
                    flags |= 4;
                } else if (condition == "[except for ex skill]") {
                    flags |= 3;
                } else {
                    return 0;
                }
            }
            if (!flags) {
                return 0;
            }
            property->extra_condition = flags;
        } else {
            return 0;
        }
    }
    return done ? 1 : 0;
}

// IDA_EA: 0x89BE70C
// IDA_NAME: _ZL13GetSkillPhasePN22EquipmentParameterInfo11SASPROPERTYE
// DEMANGLED: GetSkillPhase(EquipmentParameterInfo::SASPROPERTY *)
static __attribute__((noinline, used)) int GetSkillPhase(
    EquipmentParameterInfo::SASPROPERTY* property) {
    if (!property) {
        return 0;
    }
    std::string text;
    if (ScanStr(&text) != 1) {
        return 0;
    }
    int phase = 0;
    if (text == "[all]") {
        phase = 5;
    } else if (text == "[common]") {
        phase = 4;
    } else if (text == "[first]") {
        phase = 0;
    } else if (text == "[second]") {
        phase = 1;
    } else if (text == "[third]") {
        phase = 2;
    } else if (text == "[fourth]") {
        phase = 3;
    } else {
        return 0;
    }
    property->skill_phase = phase;
    return 1;
}

// IDA_EA: 0x89BEC41
// IDA_NAME: _ZL18importAllSkillItemP22EquipmentParameterInfo
// DEMANGLED: importAllSkillItem(EquipmentParameterInfo *)
static __attribute__((noinline, used)) int importAllSkillItem(
    EquipmentParameterInfo* info) {
    EquipmentParameterInfo::SASPROPERTY property;
    property.item_growtype = oldsrv::config::kCharacterJobCommon;
    property.item_id = 0;
    property.skill_group = -1;
    property.lower_bound_level = 0;
    property.upper_bound_level = 0;
    property.value = 0;
    property.extra_condition = 7;
    property.skill_phase = 5;

    bool done = false;
    bool ok = true;
    bool manual_explain_seen = false;
    std::string tag;
    while (ok && !done && ScanType(tag, true) == 1) {
        if (tag == "[/all skill item]") {
            done = true;
        } else if (tag == "[item growtype]") {
            ok = GetItemGrowtype(&property);
        } else if (tag == "[skill apply condition]") {
            ok = GetSkillApplyCondition(&property) == 1;
        } else if (tag == "[skill phase]") {
            ok = GetSkillPhase(&property) == 1;
        } else if (tag == "[skill levelup]") {
            ok = GetSkillLevelUp(&property.values);
        } else if (tag == "[is skill explain by manual]") {
            // CLIENT_EA: EquipmentParameter_ParseTag @0x02021780 owns this
            // nested tooltip selector.  It has no server stat, eligibility,
            // persistence or packet producer; consume only the registered
            // boolean spelling so schema drift remains visible.
            std::string enabled;
            ok = !manual_explain_seen && ScanStr(&enabled) == 1 &&
                 (enabled == "true" || enabled == "false");
            manual_explain_seen = ok;
        } else {
            ok = false;
        }
    }

    if (ok && done &&
        (property.item_growtype != oldsrv::config::kCharacterJobCommon ||
         property.skill_phase == 5 ||
         property.skill_phase == 4) &&
        static_cast<unsigned int>(property.lower_bound_level) <=
            static_cast<unsigned int>(oldsrv::config::kCharacterLevelMaximum) &&
        static_cast<unsigned int>(property.upper_bound_level) <=
            static_cast<unsigned int>(oldsrv::config::kCharacterLevelMaximum) &&
        property.lower_bound_level <= property.upper_bound_level &&
        property.value > 0) {
        info->all_skill_items_418.push_back(property);
    } else {
        ok = false;
    }
    return ok ? 1 : 0;
}

// IDA_EA: 0x89BF290
// IDA_NAME: _ZL23importItemOverpowerDescP22EquipmentParameterInfo
// DEMANGLED: importItemOverpowerDesc(EquipmentParameterInfo *)
static __attribute__((noinline, used)) int importItemOverpowerDesc(
    EquipmentParameterInfo* info) {
    std::vector<std::vector<float> >* stats =
        &info->item_overpower_stats_428;
    bool done = false;
    std::string tag;
    while (!done && ScanType(tag, true) == 1) {
        if (tag == "[/item overpower desc]") {
            done = true;
        } else if (tag == "[stat]") {
            std::vector<float> stat;
            if (GetStat(&stat)) {
                stats->push_back(stat);
            }
        } else {
            return 0;
        }
    }
    if (!done || stats->empty()) {
        return 0;
    }
    info->item_overpower_enabled_424 = 1;
    info->item_overpower_ready_425 = 1;
    return 1;
}

// CLIENT_EA: 0x1554470
// CLIENT_NAME: EquipmentParameterInfo_ImportWeaponOverspecPerItem
static __attribute__((noinline, used)) int ImportWeaponOverspecPerItem(
    STEquipmentScript* script) {
    if (script == 0) {
        return 0;
    }

    bool done = false;
    std::string tag;
    while (!done && ScanType(tag, true) == 1) {
        if (tag == "[/weapon overspec per item]") {
            done = true;
        } else if (tag == "[stat]") {
            std::vector<float> stat;
            if (GetStat(&stat)) {
                script->weapon_overspec_stats.push_back(stat);
            }
        } else if (tag == "[item category]") {
            if (ReadItemCategoryList(
                    &script->weapon_overspec_item_categories) != 1) {
                return 0;
            }
        } else {
            return 0;
        }
    }
    return done && !script->weapon_overspec_stats.empty() ? 1 : 0;
}

static int ImportEquipmentParameterInfoImpl(
    EquipmentParameterInfo* info,
    EquipmentParameterScriptData* script_data,
    std::string& tag,
    const char* filename,
    int& first,
    int& second) {
#define PARAM_LOW_WORD(offset) (info->values_000[(offset) / 4])
#define PARAM_HIGH_WORD(offset) (info->values_280[((offset) - 0x280) / 4])
#define PARAM_INT(offset) \
    (((offset) < 0x140 ? PARAM_LOW_WORD(offset) : PARAM_HIGH_WORD(offset)).integer)
#define PARAM_FLOAT(offset) \
    (((offset) < 0x140 ? PARAM_LOW_WORD(offset) : PARAM_HIGH_WORD(offset)).real)

    if (tag == "[HP MAX]") {
        PARAM_INT(0x04) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[HP MAX rate]") {
        PARAM_FLOAT(0x08) = ScanFloat(1, 0);
        return 1;
    }
    if (tag == "[MP MAX]") {
        PARAM_INT(0x0c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[MP MAX rate]") {
        PARAM_FLOAT(0x10) = ScanFloat(1, 0);
        return 1;
    }
    if (tag == "[physical attack]") {
        PARAM_INT(0x14) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add physical attack]") {
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x14) += value;
        return 1;
    }
    if (tag == "[physical defense]") {
        PARAM_INT(0x18) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add physical defense]") {
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x18) += value;
        return 1;
    }
    if (tag == "[magical attack]") {
        PARAM_INT(0x1c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add magical attack]") {
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x1c) += value;
        return 1;
    }
    if (tag == "[magical defense]") {
        PARAM_INT(0x24) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add magical defense]") {
        bool success = false;
        const int value = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x24) += value;
        return 1;
    }
    if (tag == "[all stat]") {
        const int value = ScanInt(static_cast<bool*>(0));
        PARAM_INT(0x14) = value;
        PARAM_INT(0x18) = value;
        PARAM_INT(0x1c) = value;
        PARAM_INT(0x24) = value;
        return 1;
    }

    if (tag == "[equipment physical attack]") {
        info->values_000[21].integer =
            ScanInt(static_cast<bool*>(0));
        info->values_000[22].integer =
            ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add equipment physical attack]") {
        // CLIENT_EA: EquipmentParameter_ParseTag @0x2021780;
        // EquipmentParameter_GetEquipmentPhysicalAttackSlot @0x2103310.
        bool success = false;
        const int32_t slot0_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        const int32_t slot1_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        info->values_000[21].integer = AddEquipmentParameterInt32(
            info->values_000[21].integer, slot0_delta);
        info->values_000[22].integer = AddEquipmentParameterInt32(
            info->values_000[22].integer, slot1_delta);
        return 1;
    }
    if (tag == "[equipment physical defense]") {
        info->values_000[23].integer =
            ScanInt(static_cast<bool*>(0));
        info->values_000[24].integer =
            ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add equipment physical defense]") {
        bool success = false;
        const int slot0_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        const int slot1_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        info->values_000[23].integer += slot0_delta;
        info->values_000[24].integer += slot1_delta;
        return 1;
    }
    if (tag == "[equipment magical attack]") {
        info->values_000[25].integer =
            ScanInt(static_cast<bool*>(0));
        info->values_000[26].integer =
            ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add equipment magical attack]") {
        // CLIENT_EA: EquipmentParameter_ParseTag @0x2021780;
        // EquipmentParameter_GetEquipmentMagicalAttackSlot @0x2103330.
        bool success = false;
        const int32_t slot0_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        const int32_t slot1_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        info->values_000[25].integer = AddEquipmentParameterInt32(
            info->values_000[25].integer, slot0_delta);
        info->values_000[26].integer = AddEquipmentParameterInt32(
            info->values_000[26].integer, slot1_delta);
        return 1;
    }
    if (tag == "[equipment magical defense]") {
        info->values_000[27].integer =
            ScanInt(static_cast<bool*>(0));
        info->values_000[28].integer =
            ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add equipment magical defense]") {
        // CLIENT_EA: EquipmentParameter_ParseTag @0x2021780;
        // EquipmentParameter_GetEquipmentMagicalDefenseSlot @0x2103390.
        bool success = false;
        const int32_t slot0_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        const int32_t slot1_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        info->values_000[27].integer = AddEquipmentParameterInt32(
            info->values_000[27].integer, slot0_delta);
        info->values_000[28].integer = AddEquipmentParameterInt32(
            info->values_000[28].integer, slot1_delta);
        return 1;
    }
    if (tag == "[additional effect index]") {
        info->values_194.push_back(ScanInt(static_cast<bool*>(0)));
        return 1;
    }
    if (tag == "[recovery status]") {
        std::vector<std::vector<float> >* recovery =
            &info->recovery_statuses_240;
        recovery->clear();
        const int count = ScanInt(static_cast<bool*>(0));
        recovery->resize(count);
        if (count > 0) {
            bool success = false;
            float value = ScanFloat(&success);
            for (int i = 0; success; ++i) {
                (*recovery)[i % count].push_back(value);
                value = ScanFloat(&success);
            }
        }
        return 1;
    }
    if (tag == "[separate attack]") {
        PARAM_INT(0x388) = ScanInt(static_cast<bool*>(0));
        PARAM_INT(0x38c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add separate attack]") {
        bool success = false;
        const int slot0_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        const int slot1_delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x388) += slot0_delta;
        PARAM_INT(0x38c) += slot1_delta;
        return 1;
    }
    if (tag == "[separate rate]") {
        PARAM_FLOAT(0x390) = ScanFloat(static_cast<bool*>(0));
        PARAM_FLOAT(0x394) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }

    if (tag == "[physical absolute damage]") {
        PARAM_INT(0x74) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[physical damage reduce]") {
        PARAM_INT(0x78) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[physical absolute defense]") {
        PARAM_FLOAT(0x7c) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[magical absolute damage]") {
        PARAM_INT(0x80) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[magical damage reduce]") {
        PARAM_INT(0x84) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[magical absolute defense]") {
        PARAM_FLOAT(0x88) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[fire resistance]") {
        PARAM_INT(0xb0) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[water resistance]") {
        PARAM_INT(0xb4) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[dark resistance]") {
        PARAM_INT(0xb8) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[light resistance]") {
        PARAM_INT(0xbc) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[all elemental resistance]") {
        PARAM_INT(0xc0) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[slow resistance]") {
        PARAM_INT(0xc4) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[freeze resistance]") {
        PARAM_INT(0xc8) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[poison resistance]") {
        PARAM_INT(0xcc) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[stun resistance]") {
        PARAM_INT(0xd0) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[curse resistance]") {
        PARAM_INT(0xd4) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[blind resistance]") {
        PARAM_INT(0xd8) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[lightning resistance]") {
        PARAM_INT(0xdc) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[stone resistance]") {
        PARAM_INT(0xe0) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[sleep resistance]") {
        PARAM_INT(0xe4) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[burn resistance]") {
        PARAM_INT(0xe8) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[weapon break resistance]") {
        PARAM_INT(0xec) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[bleeding resistance]") {
        PARAM_INT(0xf0) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[piercing resistance]") {
        PARAM_INT(0xf4) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[stuck resistance]") {
        PARAM_INT(0xf8) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add stuck resistance]") {
        bool success = false;
        const int32_t delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0xf8) =
            AddEquipmentParameterInt32(PARAM_INT(0xf8), delta);
        return 1;
    }
    if (tag == "[confuse resistance]") {
        PARAM_INT(0xfc) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[hold resistance]") {
        PARAM_INT(0x100) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[armor break resistance]") {
        PARAM_INT(0x104) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[all activestatus resistance]") {
        PARAM_INT(0x108) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[inventory limit]") {
        PARAM_INT(0x10c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[HP regen speed]") {
        PARAM_INT(0x110) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[MP regen speed]") {
        PARAM_INT(0x114) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[MP regen speed rate]") {
        PARAM_FLOAT(0x118) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[move speed]") {
        PARAM_INT(0x11c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add move speed]") {
        bool success = false;
        const int32_t delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x11c) =
            AddEquipmentParameterInt32(PARAM_INT(0x11c), delta);
        return 1;
    }
    if (tag == "[x move dash speed]") {
        PARAM_FLOAT(0x120) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[y move dash speed]") {
        PARAM_FLOAT(0x124) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[attack speed]") {
        PARAM_INT(0x128) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add attack speed]") {
        bool success = false;
        const int32_t delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x128) =
            AddEquipmentParameterInt32(PARAM_INT(0x128), delta);
        return 1;
    }
    if (tag == "[cast speed]") {
        PARAM_INT(0x12c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add cast speed]") {
        bool success = false;
        const int32_t delta = ScanInt(&success);
        if (!success) {
            return -1;
        }
        PARAM_INT(0x12c) =
            AddEquipmentParameterInt32(PARAM_INT(0x12c), delta);
        return 1;
    }
    if (tag == "[hit recovery]") {
        PARAM_INT(0x130) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[jump power]" || tag == "[jump]") {
        PARAM_INT(0x134) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[elemental property]") {
        std::string text;
        ScanStr(&text);
        info->values_140[0].integer = getElement(text.c_str());
        return 1;
    }
    if (tag == "[physical critical hit]") {
        PARAM_FLOAT(0x138) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add physical critical hit]") {
        bool success = false;
        const float delta = ScanFloat(&success);
        if (!success) {
            return -1;
        }
        PARAM_FLOAT(0x138) += delta;
        return 1;
    }
    if (tag == "[magical critical hit]") {
        PARAM_FLOAT(0x13c) = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add magical critical hit]") {
        bool success = false;
        const float delta = ScanFloat(&success);
        if (!success) {
            return -1;
        }
        PARAM_FLOAT(0x13c) += delta;
        return 1;
    }

    if (tag == "[add absolute damage]") {
        std::string text;
        ScanStr(&text);
        if (text == "[physical]") {
            info->values_1a0[0].integer = 0;
        } else if (text == "[magical]") {
            info->values_1a0[0].integer = 1;
        }
        info->values_1a0[1].real = ScanFloat(static_cast<bool*>(0));
        info->values_1a0[2].integer = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add absolute defense]") {
        std::string text;
        ScanStr(&text);
        if (text == "[physical]") {
            info->values_1a0[3].integer = 2;
        } else if (text == "[magical]") {
            info->values_1a0[3].integer = 3;
        }
        info->values_1a0[4].real = ScanFloat(static_cast<bool*>(0));
        info->values_1a0[5].integer = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[item aura]") {
        ItemAuraInfo aura;
        aura.active_status_type = 0;
        aura.use_percent = 0;
        aura.reserved_05 = 0;
        aura.reserved_06 = 0;
        aura.reserved_07 = 0;
        aura.value = 0.0f;
        aura.duration = 0;
        std::string text;
        ScanStr(&text);
        aura.active_status_type = getEquipmentActiveStatusType(text);
        ScanStr(&text);
        aura.use_percent = text == "%";
        aura.value = ScanFloat(static_cast<bool*>(0));
        aura.duration = ScanInt(static_cast<bool*>(0));
        info->aura_infos_188.push_back(aura);
        return 1;
    }
    if (tag == "[skill data up]") {
        importSkillDataUp(info->skill_data_up_1b8);
        return g_dnfLex.getLastToken() == DNF_TOK_TYPE &&
                       g_dnfLex.getLastTokenDataAsString() ==
                           "[/skill data up]"
                   ? 1
                   : -1;
    }
    if (tag == "[push aside]") {
        info->values_220[0].integer = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[lift up]") {
        info->values_220[1].integer = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[stuck]") {
        info->values_220[2].real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[add stuck]") {
        bool success = false;
        const float delta = ScanFloat(&success);
        if (!success) {
            return -1;
        }
        info->values_220[2].real += delta;
        return 1;
    }
    if (tag == "[ignore defense]") {
        info->value_22c = ScanInt(static_cast<bool*>(0)) != 0;
        return 1;
    }
    if (tag == "[human damage rate]") {
        info->value_230.real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[fort damage rate]") {
        info->value_234.real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[monster damage rate]") {
        info->value_238.real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[HP drain]") {
        info->value_23c = ScanInt(static_cast<bool*>(0)) != 0;
        return 1;
    }
    if (tag == "[MP drain]") {
        info->value_23d = ScanInt(static_cast<bool*>(0)) != 0;
        return 1;
    }
    if (tag == "[skill levelup]") {
        info->skill_levelups_24c.clear();
        std::string text;
        while (ScanStr(&text) == 1) {
            LevelUpSkill value;
            value.clear();
            if (text == "[common]") {
                value.skill_type = oldsrv::config::kCharacterJobCommon;
            } else {
                value.skill_type = ::getCharacterJob(text.c_str());
            }
            value.skill_id = ScanInt(static_cast<bool*>(0));
            value.skill_level = ScanInt(static_cast<bool*>(0));
            info->skill_levelups_24c.push_back(value);
        }
        return 1;
    }
    if (tag == "[avatar select ability]") {
        info->avatar_select_abilities_264.clear();
        // 0828 changed this block from the 0627 tag-only sequence to a
        // keyed table: <option key> <ability tag> <payload>.  The client
        // stores it in std::map<int, STAvatarAbilityVariation>, so duplicate
        // keys are first-wins and the DNF12 200-entry limit applies to unique
        // keys.
        std::map<int, STAvatarAbilityVariation> parsed;
        bool next_is_type = false;
        bool next_ok = false;
        std::string next_tag;
        int option_key = ScanTypeOrInt(next_is_type, next_tag, next_ok, false);
        while (next_ok && !next_is_type) {
            if (option_key < 0 || option_key > 0xff) {
                return -1;
            }

            std::string text;
            if (ScanStr(&text) != 1) {
                // DNF12 client EquipmentParameter_ParseTag @0x2021780,
                // [avatar select ability] branch @0x2029AB9: after a key is
                // read, the resolved-string read at 0x2029AF1 is unchecked.
                // Consequently an orphan key immediately before EOF is
                // published as the value type's default-constructed record,
                // then the next key read observes EOF and ends the block.
                // Preserve that exact data meaning without weakening any
                // non-EOF parse failure.
                if (g_dnfLex.getLastToken() == DNF_TOK_EOF) {
                    if (parsed.size() < 200u) {
                        parsed.insert(std::make_pair(
                            option_key, STAvatarAbilityVariation()));
                    }
                    next_ok = false;
                    break;
                }
                return -1;
            }
            STAvatarAbilityVariation value;
            value.ability_index = getAvatarAbilityVariationIndex(text);
            value.sign_type = 0;
            value.value = 0.0f;
            value.level_up_skill.clear();
            if (value.ability_index < 0) {
                return -1;
            }
            if (value.ability_index == 43) {
                if (ScanStr(&text) != 1) {
                    return -1;
                }
                value.level_up_skill.skill_type = (text == "[common]")
                    ? oldsrv::config::kCharacterJobCommon
                    : ::getCharacterJob(text.c_str());
                if (value.level_up_skill.skill_type ==
                        oldsrv::config::kCharacterJobCommon &&
                    text != "[common]") {
                    return -1;
                }
                bool skill_ok = false;
                value.level_up_skill.skill_id = ScanInt(&skill_ok);
                if (!skill_ok) {
                    return -1;
                }
                value.level_up_skill.skill_level = ScanInt(&skill_ok);
                if (!skill_ok) {
                    return -1;
                }
            } else {
                if (ScanStr(&text) != 1) {
                    return -1;
                }
                if (text == "+") {
                    value.sign_type = 0;
                } else if (text == "*") {
                    value.sign_type = 1;
                } else {
                    return -1;
                }
                bool value_ok = false;
                value.value = ScanFloat(&value_ok);
                if (!value_ok) {
                    return -1;
                }
            }
            if (parsed.size() < 200u) {
                parsed.insert(std::make_pair(option_key, value));
            }
            option_key = ScanTypeOrInt(next_is_type, next_tag, next_ok, false);
        }

        if (!parsed.empty()) {
            const size_t extent =
                static_cast<size_t>(parsed.rbegin()->first) + 1u;
            info->avatar_select_abilities_264.resize(extent);
            for (size_t key = 0u; key < extent; ++key) {
                info->avatar_select_abilities_264[key].ability_index = -1;
            }
            for (std::map<int, STAvatarAbilityVariation>::const_iterator it =
                     parsed.begin();
                 it != parsed.end(); ++it) {
                info->avatar_select_abilities_264[
                    static_cast<size_t>(it->first)] = it->second;
            }
        }
        if (next_ok && next_is_type) {
            if (next_tag == "[/avatar select ability]") {
                // The numeric lookahead has consumed the block's first close
                // token.  DNF12 item 1640125 carries the client's official
                // double-close form at physical EOF: the first token is the
                // keyed-table sentinel and the adjacent second token closes
                // the surrounding production.  Consume at most that one
                // additional owned closer.  For the ordinary single-close
                // form, preserve a following outer field through the existing
                // buffered-tag return path.
                bool following_is_type = false;
                bool following_ok = false;
                std::string following_tag;
                const int following_value = ScanTypeOrInt(
                    following_is_type,
                    following_tag,
                    following_ok,
                    false);
                if (!following_ok) {
                    return g_dnfLex.getLastToken() == DNF_TOK_EOF ? 1 : -1;
                }
                if (!following_is_type) {
                    (void)following_value;
                    return -1;
                }
                if (following_tag == "[/avatar select ability]") {
                    bool trailing_is_type = false;
                    bool trailing_ok = false;
                    std::string trailing_tag;
                    (void)ScanTypeOrInt(trailing_is_type,
                                        trailing_tag,
                                        trailing_ok,
                                        false);
                    return !trailing_ok &&
                                   g_dnfLex.getLastToken() == DNF_TOK_EOF
                               ? 1
                               : -1;
                }
                tag = following_tag;
                return 2;
            }
            // The archive omitted the optional closer and the numeric
            // lookahead already consumed the next outer field.
            tag = next_tag;
            return 2;
        }
        return 1;
    }
    if (tag == "[room list move speed rate]") {
        info->value_274.real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[anti evil]") {
        PARAM_INT(0x280) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[rigidity]") {
        PARAM_INT(0x284) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[fire attack]") {
        PARAM_INT(0x288) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[water attack]") {
        PARAM_INT(0x28c) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[dark attack]") {
        PARAM_INT(0x290) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[light attack]") {
        PARAM_INT(0x294) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[all elemental attack]") {
        PARAM_INT(0x298) = ScanInt(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[active status]") {
        std::string text;
        ScanStr(&text);
        info->values_140[1].integer = getEquipmentActiveStatusType(text);
        info->values_140[2].real = ScanFloat(static_cast<bool*>(0));
        info->values_140[3].integer = ScanInt(static_cast<bool*>(0));
        info->value_150 = ScanInt(static_cast<bool*>(0)) != 0;
        info->value_154.integer = ScanInt(static_cast<bool*>(0));
        scanEquipmentActiveStatusTail(text, info->values_158);
        return 1;
    }
    if (tag == "[attacked active status]") {
        std::string text;
        ScanStr(&text);
        info->value_168.integer = getEquipmentActiveStatusType(text);
        info->value_16c.real = ScanFloat(static_cast<bool*>(0));
        info->value_170.integer = ScanInt(static_cast<bool*>(0));
        info->value_174 = ScanInt(static_cast<bool*>(0)) != 0;
        info->value_178.integer = ScanInt(static_cast<bool*>(0));
        scanEquipmentActiveStatusTail(text, info->values_17c);
        return 1;
    }
    if (tag == "[active status probability]" ||
        tag == "[active status level]") {
        std::string text;
        ScanStr(&text);
        const int status = getActiveStatusToEnumValue(text);
        const int value = ScanInt(static_cast<bool*>(0));
        const int base_index =
            tag == "[active status probability]" ? 167 : 185;
        if (status == 19) {
            for (int i = 0; i <= 17; ++i) {
                PARAM_INT(4 * (base_index + i)) = value;
            }
        } else if (status != 18 && status <= 17) {
            PARAM_INT(4 * (base_index + status)) = value;
        }
        return 1;
    }
    if (tag == "[active status control info]") {
        std::string text;
        ScanStr(&text);
        const int status = getActiveStatusToEnumValue(text);
        const int probability = ScanInt(static_cast<bool*>(0));
        const int level = ScanInt(static_cast<bool*>(0));
        const int control = ScanInt(static_cast<bool*>(0));
        if (status == 19) {
            for (int i = 0; i <= 17; ++i) {
                PARAM_INT(4 * (167 + i)) = probability;
                PARAM_INT(4 * (185 + i)) = level;
                PARAM_INT(4 * (203 + i)) = control;
            }
        } else if (status != 18 && status <= 17) {
            PARAM_INT(4 * (167 + status)) = probability;
            PARAM_INT(4 * (185 + status)) = level;
            PARAM_INT(4 * (203 + status)) = control;
            switch (status) {
                case 0:
                    ScanInt(static_cast<bool*>(0));
                    ScanInt(static_cast<bool*>(0));
                    break;
                case 2:
                    PARAM_INT(0x374) = ScanInt(static_cast<bool*>(0));
                    break;
                case 4:
                    ScanInt(static_cast<bool*>(0));
                    break;
                case 5:
                    ScanInt(static_cast<bool*>(0));
                    ScanInt(static_cast<bool*>(0));
                    break;
                case 6:
                    PARAM_INT(0x378) = ScanInt(static_cast<bool*>(0));
                    break;
                case 7:
                    PARAM_INT(0x37c) = ScanInt(static_cast<bool*>(0));
                    break;
                case 9:
                    PARAM_INT(0x380) = ScanInt(static_cast<bool*>(0));
                    ScanInt(static_cast<bool*>(0));
                    ScanInt(static_cast<bool*>(0));
                    break;
                case 10:
                    ScanInt(static_cast<bool*>(0));
                    break;
                case 11:
                    PARAM_INT(0x384) = ScanInt(static_cast<bool*>(0));
                    break;
                case 17:
                    ScanInt(static_cast<bool*>(0));
                    break;
                default:
                    break;
            }
        }
        return 1;
    }
    if (tag == "[account bind linear ability]") {
        return 1;
    }
    if (tag == "[level linear ability]") {
        bool success = false;
        const int level = ScanInt(&success);
        if (!success) {
            return 0;
        }
        PARAM_INT(0x28) = level;
        PARAM_INT(0x2c) = ScanInt(static_cast<bool*>(0));
        std::string inner;
        while (ScanType(inner, true) == 1) {
            if (inner == "[physical attack]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (12 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[magical attack]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (16 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[physical defense]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (14 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[magical defense]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (18 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[equipment physical attack]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_INT(4 * (232 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[equipment magical attack]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_INT(4 * (240 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[equipment physical defense]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_INT(4 * (236 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[equipment magical defense]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_INT(4 * (244 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[grade]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (248 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[separate attack]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_INT(4 * (250 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[separate rate]") {
                for (int i = 0; i <= 3; ++i) {
                    PARAM_FLOAT(4 * (254 + i)) =
                        ScanFloat(static_cast<bool*>(0));
                }
            } else if (inner == "[repair price]") {
                for (int i = 0; i <= 1; ++i) {
                    PARAM_INT(4 * (258 + i)) =
                        ScanInt(static_cast<bool*>(0));
                }
            } else if (inner == "[/level linear ability]") {
                break;
            }
        }
        return 1;
    }
    if (tag == "[item overpower part]") {
        info->item_overpower_ready_425 = 1;
        return 1;
    }
    if (tag == "[all skill item]") {
        return importAllSkillItem(info);
    }
    if (tag == "[item overpower desc]") {
        return importItemOverpowerDesc(info);
    }
    if (tag == "[ice appendage]") {
        EquipmentParameterInfo::EquipmentAuraAppendageData data;
        data.type = 0;
        data.value_04 = ScanInt(static_cast<bool*>(0));
        data.value_08 = ScanInt(static_cast<bool*>(0));
        data.value_0c = ScanInt(static_cast<bool*>(0));
        data.value_10 = 0;
        info->aura_appendages_200.push_back(data);
        return 1;
    }
    if (tag == "[curse appendage]") {
        EquipmentParameterInfo::EquipmentAuraAppendageData data;
        data.type = 1;
        data.value_04 = ScanInt(static_cast<bool*>(0));
        data.value_08 = ScanInt(static_cast<bool*>(0));
        data.value_0c = ScanInt(static_cast<bool*>(0));
        data.value_10 = ScanInt(static_cast<bool*>(0));
        info->aura_appendages_200.push_back(data);
        return 1;
    }
    if (tag == "[upgrade cost discount]") {
        info->values_444[0].real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[upgrade prob increase]") {
        info->values_444[1].real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[assault cost discount]") {
        info->values_444[2].real = ScanFloat(static_cast<bool*>(0));
        return 1;
    }
    if (tag == "[decrease critical damage]") {
        std::string text;
        ScanStr(&text);
        const float value =
            static_cast<float>(ScanInt(static_cast<bool*>(0)));
        if (text == "%") {
            info->value_20c.real = value / 100.0f;
        } else {
            info->value_210.real = value;
        }
        return 1;
    }
    if (tag == "[hardcoding parameter]") {
        bool success = false;
        int value = ScanInt(&success);
        while (success) {
            info->hardcoding_parameters_214.push_back(value);
            value = ScanInt(&success);
        }
        return 1;
    }
    if (tag == "[rebirth]") {
        std::string inner;
        bool closed = false;
        while (ScanType(inner, true) == 1) {
            if (inner == "[/rebirth]") {
                closed = true;
                break;
            }

            bool success = false;
            if (inner == "[probability]") {
                const int probability = ScanInt(&success);
                if (!success) return -1;
                info->rebirth_450.probability = probability;
            } else if (inner == "[consume item]") {
                const int consume_item = ScanInt(&success);
                if (!success) return -1;
                const int consume_item_count = ScanInt(&success);
                if (!success) return -1;
                info->rebirth_450.consume_item = consume_item;
                info->rebirth_450.consume_item_count = consume_item_count;
            } else if (inner == "[hp recovery]") {
                const int hp_recovery = ScanInt(&success);
                if (!success) return -1;
                info->rebirth_450.hp_recovery = hp_recovery;
            } else if (inner == "[mp recovery]") {
                const int mp_recovery = ScanInt(&success);
                if (!success) return -1;
                info->rebirth_450.mp_recovery = mp_recovery;
            } else if (inner == "[cooltime]") {
                const int cooltime = ScanInt(&success);
                if (!success) return -1;
                info->rebirth_450.cooltime = cooltime;
            } else {
                return -1;
            }
        }
        return closed ? 1 : -1;
    }
    if (tag == "[potion physical attack]" ||
        tag == "[potion magical attack]") {
        return 1;
    }
    if (tag == "[variable stat]") {
        info->variable_stats_474.clear();
        VariableStat value;
        while (scanVariableStat(value)) {
            info->variable_stats_474.push_back(value);
        }
        return 1;
    }

    if (tag == "[if]") {
        ++first;
        // Unknown or malformed conditions must abort the owning equipment
        // script.  The former void call silently advanced to [then], making a
        // newly introduced condition appear loaded while having no semantics.
        return scanIfWithScriptData(info, script_data, 0) == 1
                   ? 1
                   : -1;
    }
    if (tag == "[then]") {
        if (first <= second) {
            first = -first;
            second = -second;
            return 0;
        }
        ++second;
        return scanThenWithScriptData(
            std::string(filename ? filename : ""), info, script_data, 0);
    }
    if (tag == "[multiple then]") {
        std::string child_tag;
        while (ScanType(child_tag, true) == 1 &&
               child_tag != "[/multiple then]") {
            if (child_tag == "[then]" &&
                scanThenWithScriptData(
                    std::string(filename ? filename : ""),
                    info,
                    script_data,
                    0) != 1) {
                return 0;
            }
        }
        ++second;
        return 1;
    }

#undef PARAM_FLOAT
#undef PARAM_INT
#undef PARAM_HIGH_WORD
#undef PARAM_LOW_WORD
    return 0;
}

// IDA_EA: 0x89A75EA
// IDA_NAME: _Z28importEquipmentParameterInfoP22EquipmentParameterInfoRSsPKcRiS4_
// DEMANGLED: importEquipmentParameterInfo(EquipmentParameterInfo *,std::string &,char const*,int &,int &)
int importEquipmentParameterInfo(EquipmentParameterInfo* info,
                                 std::string& tag,
                                 const char* filename,
    int& first,
    int& second) {
    return ImportEquipmentParameterInfoImpl(
        info, 0, tag, filename, first, second);
}

int importEquipmentParameterInfoWithScriptData(
    EquipmentParameterInfo* info,
    EquipmentParameterScriptData* script_data,
    std::string& tag,
    const char* filename,
    int& first,
    int& second) {
    return ImportEquipmentParameterInfoImpl(
        info, script_data, tag, filename, first, second);
}

// IDA_EA: 0x89BF67F
// IDA_NAME: _Z21scanRandomOptionValueP22EquipmentParameterInfoRSs
// DEMANGLED: scanRandomOptionValue(EquipmentParameterInfo *,std::string &)
int scanRandomOptionValue(EquipmentParameterInfo* info, std::string& tag) {
    if (info == 0) {
        return 1;
    }

    int first = 0;
    int second = 0;
    return importEquipmentParameterInfo(info, tag, 0, first, second);
}

// IDA_EA: 0x8A97610
// IDA_NAME: _Z14isEndModuleTagPSsi
// DEMANGLED: isEndModuleTag(std::string *,int)
int isEndModuleTag(std::string* tag, int module_index) {
    return tag != 0 && module_index >= 0 && module_index <= 16 &&
           *tag == g_module_type_end_tags[module_index];
}

// IDA_EA: 0x8A97637
// IDA_NAME: _Z19processModuleTagSetRiS_PSsib
// DEMANGLED: processModuleTagSet(int &,int &,std::string *,int,bool)
int processModuleTagSet(int& tag_index,
                        int& parsed_module_type,
                        std::string* tag,
                        int module_type,
                        bool parse_equipment) {
    // The importer requests one of the 17 client module views.  Dungeon is
    // always the base section and the requested PVP/warroom/etc. section is an
    // override; duplicate "[dungeon]" table entries are remapped below to the
    // requested view.  The former hard-coded 3 silently discarded PVP data.
    tag_index = -1;
    parsed_module_type = -1;
    if (tag == 0 || module_type < 0 || module_type > 16) {
        return -1;
    }
    const int current_module_type = module_type;

    bool is_end_tag = false;
    for (int index = 0; index <= 16; ++index) {
        if (*tag == g_module_type_start_tags[index] ||
            isEndModuleTag(tag, index)) {
            tag_index = index;
            is_end_tag = isEndModuleTag(tag, index) != 0;
            if (index != current_module_type &&
                std::strcmp(g_module_type_start_tags[index],
                            g_module_type_start_tags[current_module_type]) == 0) {
                tag_index = current_module_type;
            }
            break;
        }
    }

    if (tag_index == current_module_type) {
        if (!is_end_tag) {
            parsed_module_type = current_module_type;
        }
    } else if (tag_index != -1) {
        if (std::strcmp(g_module_type_start_tags[tag_index],
                        "[dungeon]") == 0) {
            if (!is_end_tag) {
                parsed_module_type = current_module_type;
                LogManager::logFormat(
                    0,
                    "../RDARScriptSkill.cpp",
                    "processModuleTagSet",
                    0xC0,
                    "skillscript separating : \xBC\xBA\xB0\xF8 : "
                    "\xB1\xE2\xBA\xBB\xB0\xAA \xB8\xF0\xB5\xE2\xC5\xC2"
                    "\xB1\xD7\xC0\xCC\xB9\xC7\xB7\xCE \xC1\xF8\xC7\xE0 tag %s",
                    tag->c_str());
            }
        } else {
            bool reached_end_tag = false;
            do {
                // IDA_EA: 0x8A97637.  The official module dispatcher ignores
                // ScanType's mismatch return here: ScanType intentionally
                // consumes INT/STRING payloads until it reaches the next TYPE
                // tag.  Only physical EOF (no resulting tag) is a failure.
                tag->clear();
                (void)ScanType(*tag, false);
                if (tag->empty()) {
                    return -1;
                }
                if (isEndModuleTag(tag, tag_index)) {
                    reached_end_tag = true;
                }
            } while (!reached_end_tag);
            return 0;
        }
    }

    if (is_end_tag) {
        return 0;
    }
    if (!parse_equipment && tag_index != -1) {
        tag->clear();
        (void)ScanType(*tag, false);
        if (tag->empty()) {
            return -1;
        }
    }
    return 1;
}
// IDA_EA: 0x89C1CB9
// IDA_NAME: _Z24setEquipmentAniScriptLayPKSt3mapISs20STEquipmentAniScriptSt4lessISsESaISt4pairIKSsS0_EEEPS0_PSsiSB_P17STEquipmentScript17ENUM_CHARACTERJOBN16equipmentAniType1TE
// DEMANGLED: setEquipmentAniScriptLay(std::map<std::string,STEquipmentAniScript,std::less<std::string>,std::allocator<std::pair<std::string const,STEquipmentAniScript>>> const*,STEquipmentAniScript*,std::string *,int,std::string *,STEquipmentScript *,ENUM_CHARACTERJOB,equipmentAniType::T)
bool setEquipmentAniScriptLay(
    const std::map<std::string, STEquipmentAniScript>* templates,
    STEquipmentAniScript* destination,
    std::string* template_name,
    int layer,
    std::string* path,
    STEquipmentScript* script,
    int job,
    int animation_type)
    __asm__(DNF_COMPILER_SYMBOL("_Z24setEquipmentAniScriptLayPKSt3mapISs20STEquipmentAniScriptSt4lessISsESaISt4pairIKSsS0_EEEPS0_PSsiSB_P17STEquipmentScript17ENUM_CHARACTERJOBN16equipmentAniType1TE"));
bool setEquipmentAniScriptLay(
    const std::map<std::string, STEquipmentAniScript>* templates,
    STEquipmentAniScript* destination,
    std::string* template_name,
    int layer,
    std::string* path,
    STEquipmentScript* script,
    int job,
    int animation_type) {
    char formatted[512];
    std::memset(formatted, 0, sizeof(formatted));

    const STEquipmentAniScript& source =
        templates->find(*template_name)->second;
    if (destination->layer != 0) {
        EquipmentAniInfoScript* ani_info =
            script->addAniInfo(static_cast<ENUM_CHARACTERJOB>(job));
        if (animation_type == 2) {
            if (!ani_info->layer_lists.empty()) {
                ani_info->layer_lists.back().push_back(*destination);
            }
        } else if (animation_type == 1) {
            ani_info->layer_ani.push_back(*destination);
        } else {
            ani_info->base_ani.push_back(*destination);
        }
    }

    destination->clear();
    destination->layer = layer != 0 ? layer : source.layer;
    destination->reserved_motion = *path;

    std::snprintf(formatted, sizeof(formatted), source.waiting_motion.c_str(),
                  path->c_str());
    destination->waiting_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.move_motion.c_str(),
                  path->c_str());
    destination->move_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.sit_motion.c_str(),
                  path->c_str());
    destination->sit_motion = formatted;
    for (int index = 0; index < 2; ++index) {
        std::snprintf(formatted, sizeof(formatted),
                      source.damage_motion[index].c_str(), path->c_str());
        destination->damage_motion[index] = formatted;
    }
    std::snprintf(formatted, sizeof(formatted), source.down_motion.c_str(),
                  path->c_str());
    destination->down_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.overturn_motion.c_str(),
                  path->c_str());
    destination->overturn_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.jump_motion.c_str(),
                  path->c_str());
    destination->jump_motion = formatted;
    std::snprintf(formatted, sizeof(formatted),
                  source.jumpattack_motion.c_str(), path->c_str());
    destination->jumpattack_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.rest_motion.c_str(),
                  path->c_str());
    destination->rest_motion = formatted;
    for (int index = 0; index < 4; ++index) {
        std::snprintf(formatted, sizeof(formatted),
                      source.throw_motion_first[index].c_str(), path->c_str());
        destination->throw_motion_first[index] = formatted;
        std::snprintf(formatted, sizeof(formatted),
                      source.throw_motion_second[index].c_str(), path->c_str());
        destination->throw_motion_second[index] = formatted;
    }
    std::snprintf(formatted, sizeof(formatted), source.dash_motion.c_str(),
                  path->c_str());
    destination->dash_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.dashattack_motion.c_str(),
                  path->c_str());
    destination->dashattack_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.getitem_motion.c_str(),
                  path->c_str());
    destination->getitem_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.buff_motion.c_str(),
                  path->c_str());
    destination->buff_motion = formatted;
    std::snprintf(formatted, sizeof(formatted), source.back_motion.c_str(),
                  path->c_str());
    destination->back_motion = formatted;

    for (std::vector<std::string>::const_iterator it =
             source.attack_motion.begin();
         it != source.attack_motion.end(); ++it) {
        std::snprintf(formatted, sizeof(formatted), it->c_str(), path->c_str());
        destination->attack_motion.push_back(formatted);
    }
    for (std::vector<std::string>::const_iterator it =
             source.etc_motion.begin();
         it != source.etc_motion.end(); ++it) {
        std::snprintf(formatted, sizeof(formatted), it->c_str(), path->c_str());
        destination->etc_motion.push_back(formatted);
    }
    return false;
}
// IDA_EA: 0x88C1A0D
// IDA_NAME: _Z12importEffectRN6effect8STEffectE
// DEMANGLED: importEffect(effect::STEffect &)
int importEffect(effect::STEffect& effect)
    __asm__(DNF_COMPILER_SYMBOL("_Z12importEffectRN6effect8STEffectE"));
int importEffect(effect::STEffect& effect) {
    std::string value;
    std::string tag;
    while (true) {
        if (ScanType(tag, true) != 1) return 0;
        if (tag == "[/effect]") {
            return 1;
        } else if (tag == "[attach target]") {
            if (ScanStr(&value) != 1) return 0;
            if (value == "delegator") {
                effect.attach_target = 0;
            } else if (value == "target") {
                effect.attach_target = 1;
            } else {
                return 0;
            }
        } else if (tag == "[type]") {
            if (ScanStr(&value) != 1) return 0;
            if (value == "animation") {
                effect.type = 0;
            } else if (value == "particle") {
                effect.type = 1;
            } else {
                return 0;
            }
        } else if (tag == "[attach pos]") {
            if (ScanStr(&value) != 1) return 0;
            if (value == "bottom") {
                effect.attach_position = 2;
            } else if (value == "middle") {
                effect.attach_position = 1;
            } else if (value == "top") {
                effect.attach_position = 0;
            } else {
                return 0;
            }
        } else if (tag == "[z revision]") {
            bool success = false;
            const int z_revision = ScanInt(&success);
            if (!success) return 0;
            effect.z_revision = z_revision;
        } else if (tag == "[index]") {
            bool success = false;
            const int index = ScanInt(&success);
            if (!success) return 0;
            effect.index = index;
        } else if (tag == "[option]") {
            while (true) {
                bool is_type = false;
                if (ScanTypeOrStr(is_type, value, true) != 1) return 0;
                if (is_type) {
                    if (value != "[/option]") return 0;
                    break;
                }
                if (value == "keep direction") {
                    effect.options |= 1u;
                } else if (value == "floor") {
                    effect.options |= 2u;
                } else if (value == "auto remove") {
                    effect.options |= 4u;
                } else if (value == "apply custom color") {
                    effect.options |= 8u;
                } else if (value == "sync speed") {
                    effect.options |= 0x10u;
                } else if (value == "copy horizon") {
                    effect.options |= 0x20u;
                } else if (value == "copy vertical") {
                    effect.options |= 0x40u;
                } else if (value == "resize") {
                    effect.options |= 0x80u;
                } else {
                    return 0;
                }
            }
        } else if (tag == "[module]") {
            effect.module_type = scanModuleType();
            if (effect.module_type < 0 || effect.module_type > 16) return 0;
        } else if (tag == "[/module]") {
            continue;
        } else if (tag == "[file name]") {
            if (ScanStr(&effect.effect_name) != 1) return 0;
        } else {
            return 0;
        }
    }
}

// CLIENT_EA: ImportEquipmentScript_ReadEquipmentGrowthTypeAndStage
// @0x1579B89.
static bool ReadEquipmentGrowthTypeAndStage(STEquipmentScript* script) {
    if (script == 0) {
        return false;
    }

    bool success = false;
    const int growth_type = ScanInt(&success);
    if (!success) {
        return false;
    }
    const int growth_stage = ScanInt(&success);
    if (!success) {
        return false;
    }

    script->equipment_growth_type = static_cast<uint8_t>(growth_type);
    script->equipment_growth_stage = static_cast<uint8_t>(growth_stage);
    return true;
}

// CLIENT_EA: ImportEquipmentScript emancipation pair reader
// @0x0204AE73..0x0204B103.  The client only appends a pair after both
// integers were read.  A trailing first integer is consumed but deliberately
// not projected into the formal item/count container.
static bool ReadEmancipateItemPairList(
    std::vector<std::pair<int, int> >* values,
    const char* close_tag) {
    if (values == 0 || close_tag == 0) {
        return false;
    }

    bool success = false;
    int item_id = ScanInt(&success);
    while (success) {
        const int count = ScanInt(&success);
        if (!success) {
            break;
        }
        values->push_back(std::make_pair(item_id, count));
        item_id = ScanInt(&success);
    }

    // ScanInt consumes the non-numeric TYPE token on mismatch, matching the
    // client's consume_token=1 calls.  Validate that the consumed token was
    // the closer owned by this pair list; do not scan a second TYPE here.
    return g_dnfLex.getLastTokenDataAsString() == close_tag;
}

static bool ImportSkillCooltimeSetItemRate(
    SkillCooltimeSetItemRate* output) {
    if (!output) {
        return false;
    }
    SkillCooltimeSetItemRate candidate = {0, 0, 0.0f};
    bool lower_seen = false;
    bool upper_seen = false;
    bool rate_seen = false;
    std::string child_tag;
    while (ScanType(child_tag, true) == 1) {
        if (child_tag == "[/skill cooltime set item rate]") {
            if (!lower_seen || !upper_seen || !rate_seen ||
                candidate.lower_bound_level < 1 ||
                candidate.upper_bound_level < candidate.lower_bound_level ||
                candidate.upper_bound_level >
                    oldsrv::config::kCharacterLevelMaximum ||
                candidate.cooltime_rate >= 0.0f ||
                candidate.cooltime_rate <= -1.0f) {
                return false;
            }
            *output = candidate;
            return true;
        }
        if (child_tag == "[lower bound level]") {
            if (lower_seen || ScanInt(&candidate.lower_bound_level) != 1) {
                return false;
            }
            lower_seen = true;
        } else if (child_tag == "[upper bound level]") {
            if (upper_seen || ScanInt(&candidate.upper_bound_level) != 1) {
                return false;
            }
            upper_seen = true;
        } else if (child_tag == "[cooltime rate]") {
            if (rate_seen || ScanFloat(&candidate.cooltime_rate) != 1) {
                return false;
            }
            rate_seen = true;
        } else {
            return false;
        }
    }
    return false;
}

// CLIENT_EA: PVF_ModuleTypeFromStringW @0x01F9FFC0 maps [pvp type] to module
// selector 21; it is not a separately registered EquipmentParameter tag or
// prototype owner.  The registered block is a child of [set ability] and its
// contents are ordinary [if]/[then] programs.  The official server has no
// PvP-equipment evaluator, so validate the complete module body through the
// normal formal parser on a transient parameter record, then discard it.  This
// follows the current importer grammar without fabricating a persistent field,
// CEquipItem projection, or dead server-side state machine.
static int ImportEquipmentPvpTypeScope(const char* filename) {
    EquipmentParameterInfo pvp_parameter;
    int pvp_if_count = 0;
    int pvp_then_count = 0;
    bool expect_if = true;
    std::string child_tag;

    while (ScanType(child_tag, true) == 1) {
        if (child_tag == "[/pvp type]") {
            return expect_if && pvp_if_count > 0 &&
                           pvp_if_count == pvp_then_count
                       ? 1
                       : 0;
        }

        const char* const expected_tag = expect_if ? "[if]" : "[then]";
        if (child_tag != expected_tag ||
            ImportEquipmentParameterInfoImpl(&pvp_parameter,
                                             0,
                                             child_tag,
                                             filename,
                                             pvp_if_count,
                                             pvp_then_count) != 1) {
            return 0;
        }
        expect_if = !expect_if;
    }
    return 0;
}

// IDA_EA: 0x8991AEB
// IDA_NAME: _Z21ImportEquipmentScriptP17STEquipmentScriptPKcbii
// DEMANGLED: ImportEquipmentScript(STEquipmentScript *,char const*,bool,int,int)
int ImportEquipmentScript(STEquipmentScript* script,
                          const char* filename,
                          bool unknown,
                          int module_type,
                          int set_id) {
    if (script == 0 || filename == 0 || module_type < 0 || module_type > 16) {
        return 0;
    }

    if (loadRDARScriptFile(g_szEquipmentScriptBaseDirectory,
                                   filename) != 1) {
        return 0;
    }

#define EQUIP_FAIL()                                                       \
    do {                                                                   \
        ReportEquipmentImportFailure(filename, tag, "guard");             \
        unloadRDARScriptFile();                                            \
        return 0;                                                          \
    } while (false)

    script->Clear();
    getDirectoryPath(script->directory_668,
                             "%s%s",
                             g_szEquipmentScriptBaseDirectory,
                             filename);

    EquipmentParameterInfo* active_parameter = &script->parameter_1c4;
    EquipmentParameterInfo* set_ability_parameter = 0;
    // IDA locals v336/v335 start at zero and are reset for each parameter
    // scope.  They are parser state, not an unsupported-tag sentinel.
    int parameter_first = 0;
    int parameter_second = 0;
    int active_piece_set_id = 0;
    bool piece_set_scope_active = false;

    int animation_job = oldsrv::config::kCharacterJobInvalid;
    bool expand_animation = false;
    int level_section_animation = -1;
    int normal_layer_variation = 0;
    int expand_layer_variation = 0;
    int level_layer_variation = 0;
    std::string normal_animation_path;
    std::string expand_animation_path;
    std::string level_animation_path;
    STEquipmentAniScript normal_animation;
    STEquipmentAniScript expand_animation_script;
    STEquipmentAniScript level_animation;
    GrowthEquipmentInfo level_growth_info;

    std::string tag;
    bool has_buffered_tag = false;
    bool own_job_skill_text_visibility_seen = false;
    bool pvp_revision_grade_seen = false;
    bool special_equipment_seen = false;
    bool impossible_equip_modules_seen = false;
    bool exp_advantage_seen = false;
    bool upgrade_exclusive_material_seen = false;
    bool preload_appendage_seen = false;
    bool name_tag_bar_height_seen = false;
    bool name_tag_bar_alpha_seen = false;
    bool name_tag_bar_offset_seen = false;
    bool name_tag_offset_seen = false;
    bool name_tag_image_seen = false;
    bool creature_food_consume_rate_seen = false;
    bool title_expiry_date_seen = false;
    bool icon_animation_seen = false;
    bool creature_costume_seen = false;
    bool zodiac_type_seen = false;
    bool stray_skill_data_up_closer_seen = false;
    bool charm_decrease_rate_seen = false;
    bool heraldry_item_seen = false;
    bool expiration_date_seen = false;
    bool create_date_seen = false;
    bool stack_limit_seen = false;
    bool usable_expired_item_seen = false;
    bool using_limit_info_seen = false;
    bool usable_job_seen = false;
    bool stray_usable_job_closer_seen = false;
    bool avatar_type_select_seen = false;
    bool stray_avatar_type_select_closer_seen = false;
    while (has_buffered_tag || ScanType(tag, true) == 1) {
        has_buffered_tag = false;
        if (tag == "[name]") {
            ScanStr(&script->item.strings_b0[0]);
            if (unknown) {
                break;
            }
        } else if (tag == "[name2]") {
            ScanStr(&script->item.strings_b0[1]);
        } else if (tag == "[explain]" || tag == "[explain2]") {
            ScanStr(&script->item.strings_b0[2]);
        } else if (tag == "[flavor text]") {
            ScanStr(&script->item.strings_b0[3]);
        } else if (tag == "[dictionary text]") {
            // CLIENT_EA: ImportEquipmentScript_ReadDictionaryText
            // @0x1574290.
            ScanStr(&script->dictionary_text);
        } else if (tag == "[basic explain]") {
            ScanStr(&script->strings_6a8[0]);
        } else if (tag == "[detail explain]") {
            ScanStr(&script->strings_6a8[1]);
        } else if (tag == "[parameter basic explain]") {
            ScanStr(&script->parameter_1c4.value_278);
        } else if (tag == "[parameter detail explain]") {
            ScanStr(&script->parameter_1c4.value_27c);
        } else if (tag == "[attack info]") {
            ScanStr(&script->strings_6a8[5]);
        } else if (tag == "[fullset explain]") {
            ScanStr(&script->strings_6a8[2]);
        } else if (tag == "[fullset basic explain]") {
            ScanStr(&script->strings_6a8[3]);
        } else if (tag == "[fullset detail explain]") {
            ScanStr(&script->strings_6a8[4]);
        } else if (tag == "[set name]") {
            ScanStr(&script->set_name_66c);
        } else if (tag == "[grade]") {
            script->item.grade = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[revisionPvpGrade]") {
            // DNF12 registered shape: one integer in the closed 0..3 grade
            // domain.  This is prototype metadata, not the character's PvP
            // grade and not an alias for the ordinary equipment rarity.
            bool success = false;
            const int grade = ScanInt(&success);
            if (pvp_revision_grade_seen || !success || grade < 0 || grade > 3) {
                EQUIP_FAIL();
            }
            script->pvp_revision_grade = grade;
            pvp_revision_grade_seen = true;
        } else if (tag == "[special equipment]") {
            // The current registered corpus contains one official selector:
            // `gravity equip`.  Keep it as a typed prototype classification;
            // a new selector is schema evolution and must not be swallowed.
            std::string selector;
            if (special_equipment_seen || ScanStr(&selector) != 1 ||
                selector != "gravity equip") {
                EQUIP_FAIL();
            }
            script->special_equipment_type = 1;
            special_equipment_seen = true;
        } else if (tag == "[physical back attack critical hit]") {
            // This stat is absent from the frozen 0x480 Taiwan parameter
            // prefix.  Preserve its exact scalar on the equipment extension
            // instead of guessing an unused legacy word.
            float value = 0.0f;
            if (ScanFloat(&value) != 1 || value < 0.0f) {
                EQUIP_FAIL();
            }
            script->physical_back_attack_critical_hit = value;
        } else if (tag == "[exp advantage]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (exp_advantage_seen || !success || value < 0) {
                EQUIP_FAIL();
            }
            script->exp_advantage = value;
            exp_advantage_seen = true;
        } else if (tag == "[upgrade exclusive material]" ||
                   tag == "[preload appendage]") {
            const bool is_upgrade_material =
                tag == "[upgrade exclusive material]";
            if ((is_upgrade_material && upgrade_exclusive_material_seen) ||
                (!is_upgrade_material && preload_appendage_seen)) {
                EQUIP_FAIL();
            }
            const std::string close_tag = is_upgrade_material
                                              ? "[/upgrade exclusive material]"
                                              : "[/preload appendage]";
            bool is_type = false;
            bool success = false;
            bool closed = false;
            std::string token;
            size_t value_count = 0u;
            while (1) {
                const int value =
                    ScanTypeOrInt(is_type, token, success, true);
                if (is_type) {
                    closed = token == close_tag;
                    break;
                }
                if (!success || value <= 0) {
                    EQUIP_FAIL();
                }
                if (is_upgrade_material) {
                    script->upgrade_exclusive_materials.push_back(value);
                } else if (!script->preload_appendages.insert(value).second) {
                    EQUIP_FAIL();
                }
                ++value_count;
            }
            if (!closed || value_count == 0u) {
                EQUIP_FAIL();
            }
            upgrade_exclusive_material_seen |= is_upgrade_material;
            preload_appendage_seen |= !is_upgrade_material;
        } else if (tag == "[name tag bar height rate]" ||
                   tag == "[name tag bar alpha]") {
            if (script->extended_equipment_type != "[name tag]") {
                EQUIP_FAIL();
            }
            bool success = false;
            const int value = ScanInt(&success);
            const bool is_height = tag == "[name tag bar height rate]";
            if (!success || value < 0 ||
                (is_height && name_tag_bar_height_seen) ||
                (!is_height && name_tag_bar_alpha_seen)) {
                EQUIP_FAIL();
            }
            if (is_height) {
                script->name_tag_bar_height_rate = value;
                name_tag_bar_height_seen = true;
            } else {
                script->name_tag_bar_alpha = value;
                name_tag_bar_alpha_seen = true;
            }
        } else if (tag == "[name tag bar offset]" ||
                   tag == "[name tag offset]") {
            if (script->extended_equipment_type != "[name tag]") {
                EQUIP_FAIL();
            }
            const bool is_bar = tag == "[name tag bar offset]";
            if ((is_bar && name_tag_bar_offset_seen) ||
                (!is_bar && name_tag_offset_seen)) {
                EQUIP_FAIL();
            }
            int32_t* values = is_bar ? script->name_tag_bar_offset
                                     : script->name_tag_offset;
            for (int index = 0; index < 3; ++index) {
                bool success = false;
                values[index] = ScanInt(&success);
                if (!success) {
                    EQUIP_FAIL();
                }
            }
            std::string close_tag;
            if (ScanType(close_tag, true) != 1 ||
                close_tag != (is_bar ? "[/name tag bar offset]"
                                     : "[/name tag offset]")) {
                EQUIP_FAIL();
            }
            name_tag_bar_offset_seen |= is_bar;
            name_tag_offset_seen |= !is_bar;
        } else if (tag == "[name tag img]") {
            if (name_tag_image_seen ||
                script->extended_equipment_type != "[name tag]" ||
                ScanStr(&script->name_tag_image) != 1 ||
                script->name_tag_image.empty()) {
                EQUIP_FAIL();
            }
            for (int index = 0; index < 3; ++index) {
                bool success = false;
                script->name_tag_image_frames[index] = ScanInt(&success);
                if (!success || script->name_tag_image_frames[index] < 0) {
                    EQUIP_FAIL();
                }
            }
            std::string close_tag;
            if (ScanType(close_tag, true) != 1 ||
                close_tag != "[/name tag img]") {
                EQUIP_FAIL();
            }
            name_tag_image_seen = true;
        } else if (tag == "[creature food consume rate]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (creature_food_consume_rate_seen || !success || value < 0) {
                EQUIP_FAIL();
            }
            script->creature_food_consume_rate = value;
            creature_food_consume_rate_seen = true;
        } else if (tag == "[title expiry date]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (title_expiry_date_seen || !success || value < 0) {
                EQUIP_FAIL();
            }
            script->title_expiry_date = value;
            title_expiry_date_seen = true;
        } else if (tag == "[icon animation]") {
            bool success = false;
            if (icon_animation_seen || ScanStr(&script->icon_animation) != 1 ||
                script->icon_animation.empty()) {
                EQUIP_FAIL();
            }
            script->icon_animation_index = ScanInt(&success);
            if (!success || script->icon_animation_index < 0) {
                EQUIP_FAIL();
            }
            icon_animation_seen = true;
        } else if (tag == "[creature costume]") {
            if (creature_costume_seen) {
                EQUIP_FAIL();
            }
            bool indexes_seen = false;
            bool names_seen = false;
            bool base_visible_seen = false;
            bool random_motion_seen = false;
            bool additional_animation_seen = false;
            bool random_animation_seen = false;
            bool closed = false;
            std::string child;
            while (ScanType(child, true) == 1) {
                if (child == "[/creature costume]") {
                    closed = true;
                    break;
                }
                if (child == "[usable creature index]") {
                    if (indexes_seen) EQUIP_FAIL();
                    bool is_type = false;
                    bool success = false;
                    std::string token;
                    while (1) {
                        const int creature_index =
                            ScanTypeOrInt(is_type, token, success, true);
                        if (is_type) {
                            if (token != "[/usable creature index]") {
                                EQUIP_FAIL();
                            }
                            break;
                        }
                        if (!success || creature_index <= 0) EQUIP_FAIL();
                        script->usable_creature_indexes.push_back(
                            creature_index);
                    }
                    indexes_seen = !script->usable_creature_indexes.empty();
                    if (!indexes_seen) EQUIP_FAIL();
                    continue;
                }
                if (child == "[usable creature str]" ||
                    child == "[random motion]") {
                    const bool is_name = child == "[usable creature str]";
                    if ((is_name && names_seen) ||
                        (!is_name && random_motion_seen)) {
                        EQUIP_FAIL();
                    }
                    const std::string close_tag =
                        is_name ? "[/usable creature str]"
                                : "[/random motion]";
                    std::vector<std::string>* output =
                        is_name ? &script->usable_creature_names
                                : &script->creature_costume_random_motions;
                    bool is_type = false;
                    std::string token;
                    while (ScanTypeOrStr(is_type, token, true) == 1) {
                        if (is_type) {
                            if (token != close_tag) EQUIP_FAIL();
                            break;
                        }
                        if (token.empty()) EQUIP_FAIL();
                        output->push_back(token);
                    }
                    if (!is_type || output->empty()) EQUIP_FAIL();
                    names_seen |= is_name;
                    random_motion_seen |= !is_name;
                    continue;
                }
                if (child == "[base visible]") {
                    bool success = false;
                    const int visible = ScanInt(&success);
                    if (base_visible_seen || !success ||
                        (visible != 0 && visible != 1)) {
                        EQUIP_FAIL();
                    }
                    script->creature_costume_base_visible = visible;
                    base_visible_seen = true;
                    continue;
                }
                if (child == "[additional animation]") {
                    // The compiled DNF12 archive registers [random] as a
                    // STRING child selector (raw code 6), not a TYPE tag.
                    // Read the complete fixed record here; using ScanType in
                    // the outer loop would skip its scalar payload and only
                    // stop after consuming the parent close tag.
                    std::string selector;
                    bool success = false;
                    std::string animation;
                    if (additional_animation_seen || random_animation_seen ||
                        ScanStr(&selector) != 1 || selector != "[random]") {
                        EQUIP_FAIL();
                    }
                    const int enabled = ScanInt(&success);
                    if (!success || (enabled != 0 && enabled != 1) ||
                        ScanStr(&animation) != 1 || animation.empty()) {
                        EQUIP_FAIL();
                    }
                    script->creature_costume_additional_animations.push_back(
                        std::make_pair(enabled, animation));
                    additional_animation_seen = true;
                    random_animation_seen = true;
                    continue;
                }
                EQUIP_FAIL();
            }
            if (!closed || !indexes_seen || !names_seen ||
                !random_motion_seen || !additional_animation_seen ||
                !random_animation_seen) {
                EQUIP_FAIL();
            }
            script->creature_costume_enabled = 1;
            creature_costume_seen = true;
        } else if (tag == "[zodiac type]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (zodiac_type_seen || !success || value < 0) EQUIP_FAIL();
            script->zodiac_type = value;
            zodiac_type_seen = true;
        } else if (tag == "[charm decrease rate]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (charm_decrease_rate_seen || !success || value < 0 ||
                script->extended_equipment_type != "[charm]") {
                EQUIP_FAIL();
            }
            script->charm_decrease_rate = value;
            charm_decrease_rate_seen = true;
        } else if (tag == "[heraldry item]") {
            if (heraldry_item_seen ||
                script->extended_equipment_type != "[charm]") {
                EQUIP_FAIL();
            }
            script->heraldry_item = 1;
            heraldry_item_seen = true;
        } else if (tag == "[custom upgrade type]") {
            // CLIENT_EA: equipment handler @0x0204B201 and stackable handler
            // @0x0205DE5F share CustomUpgradeType_FromName @0x01FA3430.
            // Charm equipment gets enum 4 as its type default at 0x0204481B;
            // an explicit tag is still parsed and overwrites it (last-wins).
            std::string upgrade_type;
            if (ScanStr(&upgrade_type) != 1) {
                EQUIP_FAIL();
            }
            script->custom_upgrade_type =
                CustomUpgradeTypeFromName(upgrade_type);
        } else if (tag == "[daily purchase limit]") {
            // CLIENT_EA: ImportEquipmentScript_ParseDailyPurchaseLimit
            // @0x020461B1.  The client stores the required integer at +0x2B8
            // and the scope discriminator at +0x2BC.  Missing operands retain
            // the old/default word, while a repeated valid tag overwrites it.
            std::string purchase_scope;
            if (ScanStr(&purchase_scope) == 1) {
                script->daily_purchase_scope =
                    purchase_scope == "account"
                        ? ITEM_DAILY_PURCHASE_SCOPE_ACCOUNT
                        : ITEM_DAILY_PURCHASE_SCOPE_CHARACTER_OR_OTHER;
                bool success = false;
                const int purchase_limit = ScanInt(&success);
                if (success) {
                    script->daily_purchase_limit = purchase_limit;
                }
            }
        } else if (tag == "[equipment grade]") {
            // CLIENT_EA: ImportEquipmentScript_SetEquipmentGradeTextId
            // @0x157B0F1.
            std::string grade_name;
            if (ScanStr(&grade_name) != 1) {
                EQUIP_FAIL();
            }
            script->equipment_grade_text_id =
                GetEquipmentGradeTextIdByName(grade_name.c_str());
        } else if (tag == "[spectrum]") {
            const int r = ScanInt(static_cast<bool*>(0));
            const int g = ScanInt(static_cast<bool*>(0));
            const int b = ScanInt(static_cast<bool*>(0));
            const int a = ScanInt(static_cast<bool*>(0));
            script->value_794 = ((a & 0xff) << 24) |
                                ((b & 0xff) << 16) |
                                ((g & 0xff) << 8) | (r & 0xff);
            script->value_798 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[spectrum avatar]") {
            // CLIENT_EA: ImportEquipmentScript_ReadSpectrumAvatarParameters
            // @0x1574404.
            const int r = ScanInt(static_cast<bool*>(0));
            const int g = ScanInt(static_cast<bool*>(0));
            const int b = ScanInt(static_cast<bool*>(0));
            const int a = ScanInt(static_cast<bool*>(0));
            script->spectrum_avatar_rgba =
                (static_cast<uint32_t>(a) & 0xffu) << 24 |
                (static_cast<uint32_t>(b) & 0xffu) << 16 |
                (static_cast<uint32_t>(g) & 0xffu) << 8 |
                (static_cast<uint32_t>(r) & 0xffu);
            script->spectrum_avatar_parameter_5 =
                ScanInt(static_cast<bool*>(0));
            script->spectrum_avatar_parameter_6 =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[clear avatar]") {
            script->clear_avatar_7b0 =
                ScanInt(static_cast<bool*>(0)) == 1;
        } else if (tag == "[attach type]") {
            std::string text;
            ScanStr(&text);
            if (text == "[free]") {
                script->item.values_08[0] = 0;
            } else if (text == "[trade]") {
                script->item.values_08[0] = 1;
            } else if (text == "[trade delete]") {
                script->item.values_08[0] = 2;
            } else if (text == "[sealing]") {
                script->item.values_08[0] = 3;
            } else if (text == "[sealing trade]") {
                script->item.values_08[0] = 4;
            } else if (text == "[account]") {
                script->item.values_08[0] = 5;
            }
        } else if (tag == "[creation rate]") {
            script->item.values_08[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[rarity]") {
            script->item.values_08[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[weight]") {
            script->item.value_34 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[icon]") {
            ScanStr(&script->item.icon);
            script->item.icon_index = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[aura hud icon]") {
            script->values_17c[4] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[tarotcard view]") {
            ScanStr(&script->item.tarotcard_view);
            script->item.tarotcard_view_index =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[extra icon]") {
            std::string text;
            ScanStr(&text);
            script->strings_190.push_back(text);
            script->values_19c.push_back(
                ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[field image]") {
            ScanStr(&script->item.field_image);
            script->item.field_image_index =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[field animation]") {
            ScanStr(&script->string_1a8);
        } else if (tag == "[custom animation]") {
            std::vector<std::string>* animations = &script->strings_1ac;
            animations->clear();
            std::string text;
            while (ScanStr(&text) == 1) {
                animations->push_back(text);
            }
        } else if (tag == "[expand ani]") {
            EquipmentAniInfoScript* ani_info =
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job));
            expand_animation = true;
            ani_info->unknown_24 = ScanInt(static_cast<bool*>(0));
            ani_info->unknown_28 = ScanInt(static_cast<bool*>(0));
            ani_info->unknown_2C = ScanInt(static_cast<bool*>(0));
            ani_info->unknown_38 = ScanInt(static_cast<bool*>(0));
            ani_info->unknown_14 = 1;
        } else if (tag == "[/expand ani]") {
            expand_animation = false;
        } else if (tag == "[expand path]") {
            ScanStr(&script->addAniInfo(
                         static_cast<ENUM_CHARACTERJOB>(animation_job))
                         ->unknown_string_4C);
        } else if (tag == "[level section ani]") {
            bool success = false;
            const int item_index = ScanInt(&success);
            std::string job_name;
            if (success && ScanStr(&job_name) == 1) {
                animation_job = ::getCharacterJob(job_name.c_str());
                level_growth_info.clear();
                level_growth_info.item_index = item_index;
                level_growth_info.equipment_slot = script->values_1b8[0];
                level_section_animation = item_index;
                script->value_6a0 = 1;
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job))
                    ->layer_lists.push_back(std::vector<STEquipmentAniScript>());
            }
        } else if (tag == "[/level section ani]") {
            EquipmentAniInfoScript* ani_info =
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job));
            if (level_animation.layer != 0) {
                if (!ani_info->layer_lists.empty()) {
                    ani_info->layer_lists.back().push_back(level_animation);
                }
                level_animation.clear();
            }
            ani_info->growth_infos.push_back(level_growth_info);
            level_growth_info.clear();
            level_section_animation = -1;
        } else if (tag == "[level section path]") {
            ScanStr(&level_growth_info.ani_name);
        } else if (tag == "[layer variation]") {
            if (expand_animation) {
                expand_layer_variation = ScanInt(static_cast<bool*>(0));
                ScanStr(&expand_animation_path);
            } else if (level_section_animation == -1) {
                normal_layer_variation = ScanInt(static_cast<bool*>(0));
                ScanStr(&normal_animation_path);
            } else {
                bool success = false;
                const int layer = ScanInt(&success);
                if (success) {
                    ScanStr(&level_animation_path);
                    level_layer_variation = layer;
                }
            }
        } else if (tag == "[equipment ani script]") {
            std::string animation_name;
            ScanStr(&animation_name);
            const std::map<std::string, STEquipmentAniScript>* templates =
                getMapEquipmentAniScript();
            if (expand_animation) {
                setEquipmentAniScriptLay(templates, &expand_animation_script,
                                         &animation_name, expand_layer_variation,
                                         &expand_animation_path, script,
                                         animation_job, 1);
            } else if (level_section_animation == -1) {
                setEquipmentAniScriptLay(templates, &normal_animation,
                                         &animation_name, normal_layer_variation,
                                         &normal_animation_path, script,
                                         animation_job, 0);
            } else {
                setEquipmentAniScriptLay(templates, &level_animation,
                                         &animation_name, level_layer_variation,
                                         &level_animation_path, script,
                                         animation_job, 2);
            }
        } else if (tag == "[LAYER]") {
            const int parsed_layer = ScanInt(static_cast<bool*>(0));
            EquipmentAniInfoScript* ani_info =
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job));
            if (expand_animation) {
                if (expand_animation_script.layer != 0) {
                    ani_info->layer_ani.push_back(expand_animation_script);
                }
                expand_animation_script.clear();
                expand_animation_script.layer = expand_layer_variation != 0
                    ? expand_layer_variation : parsed_layer;
                expand_animation_script.reserved_motion = expand_animation_path;
            } else if (level_section_animation == -1) {
                if (normal_animation.layer != 0) {
                    ani_info->base_ani.push_back(normal_animation);
                }
                normal_animation.clear();
                normal_animation.layer = normal_layer_variation != 0
                    ? normal_layer_variation : parsed_layer;
                normal_animation.reserved_motion = normal_animation_path;
            } else {
                if (level_animation.layer != 0 &&
                    !ani_info->layer_lists.empty()) {
                    ani_info->layer_lists.back().push_back(level_animation);
                }
                level_animation.clear();
                level_animation.layer = level_layer_variation != 0
                    ? level_layer_variation : parsed_layer;
                level_animation.reserved_motion = level_animation_path;
            }
        } else if (tag == "[waiting motion]" || tag == "[move motion]" ||
                   tag == "[sit motion]" || tag == "[damage motion 1]" ||
                   tag == "[damage motion 2]" || tag == "[down motion]" ||
                   tag == "[overturn motion]" || tag == "[jump motion]" ||
                   tag == "[jumpattack motion]" || tag == "[rest motion]" ||
                   tag == "[throw motion 1-1]" ||
                   tag == "[throw motion 1-2]" ||
                   tag == "[throw motion 2-1]" ||
                   tag == "[throw motion 2-2]" ||
                   tag == "[throw motion 3-1]" ||
                   tag == "[throw motion 3-2]" ||
                   tag == "[throw motion 4-1]" ||
                   tag == "[throw motion 4-2]" || tag == "[dash motion]" ||
                   tag == "[dashattack motion]" || tag == "[getitem motion]" ||
                   tag == "[buff motion]" || tag == "[back motion]") {
            std::string motion_format;
            ScanStr(&motion_format);
            STEquipmentAniScript* animation = &normal_animation;
            const std::string* path = &normal_animation_path;
            if (expand_animation) {
                animation = &expand_animation_script;
                path = &expand_animation_path;
            } else if (level_section_animation != -1) {
                animation = &level_animation;
                path = &level_animation_path;
            }
            std::string* motion = 0;
            if (tag == "[waiting motion]") {
                motion = &animation->waiting_motion;
            } else if (tag == "[move motion]") {
                motion = &animation->move_motion;
            } else if (tag == "[sit motion]") {
                motion = &animation->sit_motion;
            } else if (tag == "[damage motion 1]") {
                motion = &animation->damage_motion[0];
            } else if (tag == "[damage motion 2]") {
                motion = &animation->damage_motion[1];
            } else if (tag == "[down motion]") {
                motion = &animation->down_motion;
            } else if (tag == "[overturn motion]") {
                motion = &animation->overturn_motion;
            } else if (tag == "[jump motion]") {
                motion = &animation->jump_motion;
            } else if (tag == "[jumpattack motion]") {
                motion = &animation->jumpattack_motion;
            } else if (tag == "[rest motion]") {
                motion = &animation->rest_motion;
            } else if (tag == "[throw motion 1-1]") {
                motion = &animation->throw_motion_first[0];
            } else if (tag == "[throw motion 1-2]") {
                motion = &animation->throw_motion_first[1];
            } else if (tag == "[throw motion 2-1]") {
                motion = &animation->throw_motion_second[0];
            } else if (tag == "[throw motion 2-2]") {
                motion = &animation->throw_motion_second[1];
            } else if (tag == "[throw motion 3-1]") {
                motion = &animation->throw_motion_first[2];
            } else if (tag == "[throw motion 3-2]") {
                motion = &animation->throw_motion_second[2];
            } else if (tag == "[throw motion 4-1]") {
                motion = &animation->throw_motion_first[3];
            } else if (tag == "[throw motion 4-2]") {
                motion = &animation->throw_motion_second[3];
            } else if (tag == "[dash motion]") {
                motion = &animation->dash_motion;
            } else if (tag == "[dashattack motion]") {
                motion = &animation->dashattack_motion;
            } else if (tag == "[getitem motion]") {
                motion = &animation->getitem_motion;
            } else if (tag == "[buff motion]") {
                motion = &animation->buff_motion;
            } else {
                motion = &animation->back_motion;
            }
            char formatted[512];
            std::memset(formatted, 0, sizeof(formatted));
            std::snprintf(formatted, sizeof(formatted), motion_format.c_str(),
                          path->c_str());
            *motion = formatted;
        } else if (tag == "[attack motion]" || tag == "[etc motion]") {
            STEquipmentAniScript* animation = &normal_animation;
            const std::string* path = &normal_animation_path;
            if (expand_animation) {
                animation = &expand_animation_script;
                path = &expand_animation_path;
            } else if (level_section_animation != -1) {
                animation = &level_animation;
                path = &level_animation_path;
            }
            std::vector<std::string>* motions = tag == "[attack motion]"
                ? &animation->attack_motion : &animation->etc_motion;
            motions->clear();
            std::string motion_format;
            while (ScanStr(&motion_format) == 1) {
                char formatted[512];
                std::memset(formatted, 0, sizeof(formatted));
                std::snprintf(formatted, sizeof(formatted), motion_format.c_str(),
                              path->c_str());
                motions->push_back(formatted);
            }
        } else if (tag == "[animation job]") {
            std::string job_name;
            ScanStr(&job_name);
            EquipmentAniInfoScript* ani_info =
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job));
            if (normal_animation.layer != 0) {
                ani_info->base_ani.push_back(normal_animation);
                normal_animation.layer = 0;
            }
            if (expand_animation_script.layer != 0) {
                ani_info->layer_ani.push_back(expand_animation_script);
                expand_animation_script.layer = 0;
            }
            if (level_animation.layer != 0) {
                if (!ani_info->layer_lists.empty()) {
                    ani_info->layer_lists.back().push_back(level_animation);
                }
                level_animation.layer = 0;
            }
            animation_job = ::getCharacterJob(job_name.c_str());
        } else if (tag == "[variation]") {
            EquipmentAniInfoScript* ani_info =
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job));
            if (expand_animation) {
                ani_info->unknown_30 = ScanInt(static_cast<bool*>(0));
                ani_info->unknown_34 = ScanInt(static_cast<bool*>(0));
            } else if (level_section_animation == -1) {
                ani_info->unknown_0C = ScanInt(static_cast<bool*>(0));
                ani_info->unknown_10 = ScanInt(static_cast<bool*>(0));
            } else {
                level_growth_info.required_level =
                    ScanInt(static_cast<bool*>(0));
                level_growth_info.grow_type =
                    ScanInt(static_cast<bool*>(0));
            }
        } else if (tag == "[setback img]") {
            ScanStr(&script->string_840);
            std::vector<stSetItemBackImageInfo>* images =
                &script->back_images_844;
            while (true) {
                stSetItemBackImageInfo image;
                bool success = false;
                image.values_00[0] = ScanInt(&success);
                if (!success) {
                    break;
                }
                image.values_00[1] = ScanInt(&success);
                if (!success) {
                    break;
                }
                image.values_00[2] = ScanInt(&success);
                if (!success) {
                    break;
                }
                images->push_back(image);
            }
        } else if (tag == "[/setback img]") {
            continue;
        } else if (tag == "[effect]") {
            effect::STEffect effect_data;
            if (importEffect(effect_data) != 1) EQUIP_FAIL();
            script->effects_850.push_back(effect_data);
        } else if (tag == "[usable job]") {
            std::string text;
            while (ScanStr(&text) == 1) {
                if (checkValiedJobName(text.c_str()) != 1) {
                    EQUIP_FAIL();
                }
                const int job = ::getCharacterJob(text.c_str());
                if (job == oldsrv::config::kCharacterJobCommon) {
                    for (int index = 0;
                         index < oldsrv::config::kCharacterJobCount;
                         ++index) {
                        script->item.usable_job_flags[index] = 1;
                    }
                    script->item.value_a4 = 1;
                } else if (job >= 0 &&
                           job < oldsrv::config::kCharacterJobCount) {
                    script->item.usable_job_flags[job] = 1;
                } else {
                    EQUIP_FAIL();
                }
            }
            // ScanStr follows the client consumeMismatch=1 reader, but the
            // official server boundary still fails closed if the consumed
            // structural token is not this block's exact paired closer.
            if (g_dnfLex.getLastToken() != DNF_TOK_TYPE ||
                g_dnfLex.getLastTokenDataAsString() != "[/usable job]") {
                EQUIP_FAIL();
            }
            usable_job_seen = true;
        } else if (tag == "[/usable job]") {
            // CLIENT_EA: ImportEquipmentScript case @0x02042BE2 and inline
            // handler @0x0204442A register only the opener.  Its repeated
            // PVF_TryReadStringW(..., consumeMismatch=1) consumes the normal
            // paired closer.  One DNF12 script contains a second, top-level
            // closer; the client map misses it and the unknown-TYPE fallback
            // @0x0204D382 -> @0x0204AE28 treats it as a benign no-op.  Mirror
            // that exact compatibility without reopening a generic
            // unknown-tag skip path.
            if (!usable_job_seen || stray_usable_job_closer_seen) {
                EQUIP_FAIL();
            }
            stray_usable_job_closer_seen = true;
        } else if (tag == "[suitable job]") {
            std::set<int>* jobs = &script->item.usable_jobs;
            jobs->clear();
            std::string text;
            while (ScanStr(&text) == 1) {
                const int job = ::getCharacterJob(text.c_str());
                if (job == oldsrv::config::kCharacterJobCommon) {
                    for (int i = 0;
                         i < oldsrv::config::kCharacterJobCount;
                         ++i) {
                        jobs->insert(i);
                    }
                } else if (job >= 0 &&
                           job < oldsrv::config::kCharacterJobCount) {
                    jobs->insert(job);
                }
            }
        } else if (tag == "[max having count]") {
            script->item.values_60[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[minimum level]") {
            script->item.values_60[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[maximum level]") {
            script->values_17c[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[equipment grow]") {
            if (!ReadEquipmentGrowthTypeAndStage(script)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[seed correction index]") {
            // CLIENT_EA: ImportEquipmentScript_ReadSeedCorrectionIndex
            // @0x1579C86.
            script->seed_correction_index =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[upgrade limit table]") {
            // CLIENT_EA: ImportEquipmentScript_ReadUpgradeLimitTableName
            // @0x157464C.
            ScanStr(&script->upgrade_limit_table_name);
        } else if (tag == "[minimum rank]") {
            script->item.values_60[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[control index]") {
            script->values_17c[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[required skill]") {
            script->values_17c[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[required job skill]") {
            // CLIENT_EA: ImportEquipmentScript @0x02041ED0, registered branch
            // 0x02042DFF and payload reader 0x020446FB.  The client reads each
            // selector with PVF_TryReadResolvedStringW @0x01F9D070 and its
            // skill index with PVF_TryReadNumericAsInt32 @0x01F9A6C0.  The
            // server keeps the corpus-proven exact TYPE closer as a strict
            // schema boundary.  Stage the map so malformed input cannot
            // partially mutate the formal equipment prototype owner.
            if (!script->required_job_skills.empty()) {
                EQUIP_FAIL();
            }
            std::map<int, int> required_job_skills;
            std::string job_selector;
            bool closed = false;
            bool is_type = false;
            while (ScanTypeOrStr(is_type, job_selector, true) == 1) {
                if (is_type) {
                    if (job_selector == "[/required job skill]") {
                        closed = true;
                        break;
                    }
                    EQUIP_FAIL();
                }
                if (checkValiedJobName(job_selector.c_str()) != 1) {
                    EQUIP_FAIL();
                }
                const int job = ::getCharacterJob(job_selector.c_str());
                if (job >= oldsrv::config::kCharacterJobCount ||
                    required_job_skills.find(job) !=
                        required_job_skills.end()) {
                    EQUIP_FAIL();
                }
                bool success = false;
                const int skill_index = ScanInt(&success);
                if (!success || skill_index < 0) {
                    EQUIP_FAIL();
                }
                required_job_skills.insert(
                    std::make_pair(job, skill_index));
            }
            if (!closed || required_job_skills.empty()) {
                EQUIP_FAIL();
            }
            script->required_job_skills.swap(required_job_skills);
        } else if (tag == "[only visible skill text to my job]") {
            // Client presentation flag: it filters skill-description text for
            // the viewing character's job and has no server stat, eligibility,
            // persistence, or packet producer.  Consume only the corpus-proven
            // boolean shape; any other value remains a hard parse failure.
            bool success = false;
            const int visible_to_own_job = ScanInt(&success);
            if (own_job_skill_text_visibility_seen || !success ||
                (visible_to_own_job != 0 &&
                 visible_to_own_job != 1)) {
                EQUIP_FAIL();
            }
            own_job_skill_text_visibility_seen = true;
        } else if (tag == "[cool time]") {
            script->item.values_60[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[usable even peace]") {
            script->value_790 = ScanInt(static_cast<bool*>(0)) == 1;
        } else if (tag == "[equipment type]") {
            std::string text;
            if (ScanStr(&text) != 1) {
                EQUIP_FAIL();
            }
            script->item.strings_b0[4] = text;
            // Preserve the authoritative type both as its source spelling and
            // as the exact client mapper value.  Inventory owners decide
            // whether that semantic type is embedded, creature-backed, or
            // specialized; the loader never aliases one type to another.
            script->extended_equipment_type = text;
            const int equipment_type = GetEquipmentType(text.c_str());
            if (equipment_type == oldsrv::config::kEquipmentTypeInvalid) {
                EQUIP_FAIL();
            }
            script->values_1b8[0] = equipment_type;
            if (equipment_type == oldsrv::config::kEquipmentTypeCharm) {
                // CLIENT_EA: ImportEquipmentScript @0x0204481B writes
                // customUpgradeType=4 for the official Charm type.
                script->custom_upgrade_type =
                    STACKABLE_CUSTOM_UPGRADE_CHARM_TABLE;
            }
            bool subtype_ok = false;
            script->item.values_a8[0] = ScanInt(&subtype_ok);
            if (!subtype_ok) {
                EQUIP_FAIL();
            }
        } else if (tag == "[sub type]") {
            if (expand_animation) {
                script->addAniInfo(
                    static_cast<ENUM_CHARACTERJOB>(animation_job))->unknown_3C =
                    ScanInt(static_cast<bool*>(0));
            } else if (level_section_animation == -1) {
                script->values_1b8[1] = ScanInt(static_cast<bool*>(0));
            } else {
                level_growth_info.unknown_10 =
                    ScanInt(static_cast<bool*>(0));
            }
        } else if (tag == "[durability]") {
            script->values_1b8[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature species]") {
            script->value_6c0 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature minimum level]") {
            script->artifact_73c.usable_type =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[hide layer]") {
            std::vector<int>* values = &script->values_778;
            values->clear();
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                values->push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[hide growtype avatar]") {
            std::vector<int>* values = &script->values_784;
            values->clear();
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                values->push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[hide grow avatar]") {
            // CLIENT_EA: parser @0x157B032, name conversion @0x157B057,
            // invalid sentinel branch @0x157B065, append @0x157B0C8.
            std::string grow_avatar_name;
            while (ScanStr(&grow_avatar_name) == 1) {
                const ENUM_GROW_AVATAR_TYPE grow_avatar_type =
                    GetGrowAvatarTypeByName(grow_avatar_name.c_str());
                if (grow_avatar_type != GROW_AVATAR_TYPE_INVALID) {
                    script->hidden_grow_avatar_types.push_back(
                        grow_avatar_type);
                }
            }
        } else if (tag == "[usable period]") {
            script->item.values_f8[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[expiration date]") {
            if (expiration_date_seen ||
                !ReadEquipmentExpirationDate(&script->item.values_f8[1])) {
                EQUIP_FAIL();
            }
            expiration_date_seen = true;
        } else if (tag == "[create date]") {
            if (create_date_seen || !ValidateEquipmentCreateDate()) {
                EQUIP_FAIL();
            }
            create_date_seen = true;
        } else if (tag == "[stack limit]") {
            // CLIENT_EA: Equipment ImportEquipmentScript @0x02041ED0 has no
            // registration or handler for this tag.  The independently named
            // stackable handler @0x0205783B belongs to STStackableScript and
            // must not be projected into non-stackable CEquipItem.  Consume
            // and validate only, keeping the official equipment ABI unchanged.
            if (stack_limit_seen ||
                !ValidateEquipmentStackLimit(&tag, &has_buffered_tag)) {
                EQUIP_FAIL();
            }
            stack_limit_seen = true;
        } else if (tag == "[usable expired item]") {
            // CLIENT_EA: ImportEquipmentScript @0x020462C4 branches to
            // 0x0204630B and writes 1 to STEquipmentScript+0x14A8 without
            // consuming a payload.  All nine registered DNF12 uses are
            // top-level, marker-only and terminate their equipment file.
            if (usable_expired_item_seen) {
                EQUIP_FAIL();
            }
            script->usable_expired_item = 1;
            usable_expired_item_seen = true;
        } else if (tag == "[weapon full avatar]") {
            script->value_731 = 1;
        } else if (tag == "[full avatar]") {
            // The tag is a valueless equipment-prototype classification.
            script->full_avatar_flag = 1;
        } else if (tag == "[Rental Service]" ||
                   tag == "[rental service]") {
            bool success = false;
            const int rental_service_type = ScanInt(&success);
            if (!success || rental_service_type < 1 ||
                rental_service_type > 3) {
                EQUIP_FAIL();
            }
            script->rental_service_type =
                static_cast<uint8_t>(rental_service_type);
        } else if (tag == "[skin emblem socket]") {
            // CLIENT_EA: token registration @0x15740F5, token 0x96C,
            // valueless handler @0x157510C.
            script->skin_emblem_socket_enabled = 1;
        } else if (tag == "[hide equipment]") {
            std::vector<int>* values = &script->values_76c;
            values->clear();
            std::string text;
            bool is_type = false;
            for (;;) {
                if (ScanTypeOrStr(is_type, text, true) != 1) {
                    EQUIP_FAIL();
                }
                if (is_type) {
                    if (text != "[/hide equipment]") {
                        EQUIP_FAIL();
                    }
                    break;
                }
                int equipment_type = oldsrv::config::kEquipmentTypeInvalid;
                if (text == "[hat avatar]") {
                    equipment_type = 0;
                } else if (text == "[hair avatar]") {
                    equipment_type = 1;
                } else if (text == "[face avatar]") {
                    equipment_type = 2;
                } else if (text == "[coat avatar]") {
                    equipment_type = 3;
                } else if (text == "[pants avatar]") {
                    equipment_type = 4;
                } else if (text == "[shoes avatar]") {
                    equipment_type = 5;
                } else if (text == "[breast avatar]") {
                    equipment_type = 6;
                } else if (text == "[waist avatar]") {
                    equipment_type = 7;
                } else if (text == "[skin avatar]") {
                    equipment_type = 8;
                } else if (text == "[aurora avatar]") {
                    equipment_type = 9;
                } else if (text == "[weapon avatar]") {
                    equipment_type = 10;
                } else if (text == "[weapon]") {
                    equipment_type = 11;
                } else if (text == "[title name]") {
                    equipment_type = 12;
                }
                if (equipment_type == oldsrv::config::kEquipmentTypeInvalid) {
                    EQUIP_FAIL();
                }
                values->push_back(equipment_type);
            }
        } else if (tag == "[emblem socket default]") {
            std::vector<unsigned short>* sockets = &script->avatar_emblems_6d0;
            std::string text;
            while (ScanStr(&text) == 1) {
                const int socket_type = getAvatarEmblemType(text.c_str());
                if (socket_type == 0) {
                    EQUIP_FAIL();
                }
                sockets->push_back(static_cast<unsigned short>(socket_type));
            }
            if (sockets->size() > 5u) {
                EQUIP_FAIL();
            }
        } else if (tag == "[usable module]") {
            std::set<int>* modules = &script->usable_modules_718;
            modules->clear();
            for (int value = scanModuleType(); value != 17; value = scanModuleType()) {
                modules->insert(value);
            }
        } else if (tag == "[impossible equip module]") {
            // CLIENT_EA: ImportEquipmentScript @0x02041ED0 registers token
            // 2659 at 0x02043754; handler 0x0204568D only sets the client
            // prototype presence flag at +0x1F8.  Its only proven readers
            // (0x005027B5, 0x01BDEA1A, 0x01C90498) feed UI presentation.
            // There is no module-name set or server gameplay consumer.
            //
            // DNF12 encodes the body as STRING and only the opener/closer as
            // TYPE.  Strictly validate that mixed grammar, but do not invent
            // a server-side owner or state machine for client-only metadata.
            if (impossible_equip_modules_seen) {
                EQUIP_FAIL();
            }
            std::set<std::string> validated_modules;
            std::string module_tag;
            bool done = false;
            bool is_type = false;
            while (ScanTypeOrStr(is_type, module_tag, true) == 1) {
                if (is_type) {
                    if (module_tag != "[/impossible equip module]") {
                        EQUIP_FAIL();
                    }
                    done = true;
                    break;
                }
                if (module_tag.size() < 2u || module_tag[0] != '[' ||
                    module_tag[module_tag.size() - 1u] != ']') {
                    EQUIP_FAIL();
                }
                if (!validated_modules.insert(module_tag).second) {
                    EQUIP_FAIL();
                }
            }
            if (!done || validated_modules.empty()) {
                EQUIP_FAIL();
            }
            impossible_equip_modules_seen = true;
        } else if (tag == "[usable world]") {
            std::set<int>* worlds = &script->item.usable_worlds;
            worlds->clear();
            for (int value = scanWorldType(); value != 2; value = scanWorldType()) {
                worlds->insert(value);
            }
        } else if (tag == "[piece set ability]") {
            bool success = false;
            const int piece_set_id = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
            EquipmentParameterInfo& parameter =
                script->set_parameters_67c[piece_set_id];
            parameter.clear();
            parameter.values_280[101].integer = 1;
            active_parameter = &parameter;
            active_piece_set_id = piece_set_id;
            piece_set_scope_active = true;
            parameter_first = 0;
            parameter_second = 0;
        } else if (tag == "[set ability]") {
            EquipmentParameterInfo& parameter = script->set_parameters_67c[0];
            parameter.clear();
            parameter.values_280[101].integer = 1;
            active_parameter = &parameter;
            set_ability_parameter = &parameter;
            piece_set_scope_active = false;
            parameter_first = 0;
            parameter_second = 0;
        } else if (tag == "[pvp type]") {
            if (set_ability_parameter == 0 ||
                active_parameter != set_ability_parameter ||
                ImportEquipmentPvpTypeScope(filename) != 1) {
                EQUIP_FAIL();
            }
        } else if (tag == "[/set ability]") {
            if (set_ability_parameter == 0 ||
                active_parameter != set_ability_parameter) {
                EQUIP_FAIL();
            }
            script->parameter_1c4.conditional_values_468 =
                active_parameter->conditional_values_468;
            active_parameter = &script->parameter_1c4;
            set_ability_parameter = 0;
        } else if (tag == "[/piece set ability]") {
            active_parameter = &script->parameter_1c4;
            piece_set_scope_active = false;
        } else if (tag == "[skill cooltime set item rate]") {
            SkillCooltimeSetItemRate rate;
            if (module_type != 3 || !piece_set_scope_active ||
                script->skill_cooltime_set_item_rates.find(
                    active_piece_set_id) !=
                    script->skill_cooltime_set_item_rates.end() ||
                !ImportSkillCooltimeSetItemRate(&rate)) {
                EQUIP_FAIL();
            }
            script->skill_cooltime_set_item_rates.insert(
                std::make_pair(active_piece_set_id, rate));
        } else if (tag == "[level section ability]") {
            int section_value = 0;
            if (ScanInt(&section_value) != 1) {
                EQUIP_FAIL();
            }
            script->level_parameters_694.push_back(EquipmentParameterInfo());
            active_parameter = &script->level_parameters_694.back();
            piece_set_scope_active = false;
            parameter_first = 0;
            parameter_second = 0;
        } else if (tag == "[/level section ability]") {
            active_parameter = &script->parameter_1c4;
            piece_set_scope_active = false;
        } else if (tag == "[avatar type select]") {
            if (avatar_type_select_seen ||
                stray_avatar_type_select_closer_seen) {
                EQUIP_FAIL();
            }
            std::vector<stAvatarTypeSelect_t>* selections =
                &script->avatar_type_select_6c4;
            stAvatarTypeSelect_t default_selection;
            default_selection.init();
            default_selection.usable_period = 7;
            selections->push_back(default_selection);

            while (true) {
                stAvatarTypeSelect_t selection;
                selection.init();
                bool success = false;
                selection.usable_period = ScanInt(&success);
                if (!success) {
                    break;
                }
                selection.gold_price = ScanInt(&success);
                if (!success) {
                    EQUIP_FAIL();
                }
                selection.win_point_price = ScanInt(&success);
                if (!success) {
                    EQUIP_FAIL();
                }
                selection.cera_price = ScanInt(&success);
                if (!success) {
                    EQUIP_FAIL();
                }
                // DNF12 NKPI widened each avatar-selection row from five to
                // seven integers.  The client importer validates the two new
                // compatibility slots but deliberately stores neither of
                // them; the seventh integer remains the socket count.
                if (IsNkpiScriptPack()) {
                    const int compatibility_reserved_1 = ScanInt(&success);
                    if (!success) {
                        EQUIP_FAIL();
                    }
                    const int compatibility_reserved_2 = ScanInt(&success);
                    if (!success) {
                        EQUIP_FAIL();
                    }
                    (void)compatibility_reserved_1;
                    (void)compatibility_reserved_2;
                }
                const int emblem_count = ScanInt(&success);
                if (!success || emblem_count < 0 || emblem_count > 5 ||
                    static_cast<unsigned int>(emblem_count) +
                            script->avatar_emblems_6d0.size() >
                        5u) {
                    EQUIP_FAIL();
                }
                selection.socket_count = emblem_count;
                for (int index = 0; index < emblem_count; ++index) {
                    std::string emblem;
                    if (ScanStr(&emblem) != 1) {
                        EQUIP_FAIL();
                    }
                    const int emblem_type = getAvatarEmblemType(emblem.c_str());
                    if (emblem_type == 0) {
                        EQUIP_FAIL();
                    }
                    selection.socket_types[index] =
                        static_cast<unsigned short>(emblem_type);
                }
                selections->push_back(selection);
            }
            // CLIENT_EA: opener token 0xF54 dispatches at @0x02048FDE to
            // the inline handler @0x0204AC51.  Its next-row
            // PVF_TryReadInt32(..., consumeMismatch=1) consumes the normal
            // closer.  Preserve that loop while making the server boundary
            // require the exact structural token that ended it.
            if (g_dnfLex.getLastToken() != DNF_TOK_TYPE ||
                g_dnfLex.getLastTokenDataAsString() !=
                    "[/avatar type select]") {
                EQUIP_FAIL();
            }
            avatar_type_select_seen = true;
        } else if (tag == "[/avatar type select]") {
            // One DNF12 avatar script has this closer without an opener.  The
            // client does not register a closer token: both tag maps miss and
            // @0x0204D382 -> @0x0204AE28 handles that unknown TYPE as a
            // benign no-op.  Accept only the corpus-proven mutually-exclusive
            // one-shot form; every other unknown tag still fails closed.
            if (avatar_type_select_seen ||
                stray_avatar_type_select_closer_seen) {
                EQUIP_FAIL();
            }
            stray_avatar_type_select_closer_seen = true;
        } else if (tag == "[avatar func filter]") {
            bool success = false;
            script->value_6dc = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[change status on change hp]") {
            std::vector<STChangeStatusRate>* rates =
                &script->change_status_rates_6ec;
            std::string status;
            while (ScanStr(&status) == 1) {
                if (status == "[/change status on change hp]") {
                    break;
                }
                const int appendage_type = loadAppendageType(status);
                if (appendage_type == -1) {
                    continue;
                }
                STChangeStatusRate rate;
                rate.active_status_type = appendage_type;
                bool success = true;
                rate.values_04[0] = static_cast<float>(ScanInt(&success));
                rate.values_04[2] = static_cast<float>(ScanInt(&success));
                rate.values_04[1] = static_cast<float>(ScanInt(&success));
                rate.values_04[3] = static_cast<float>(ScanInt(&success));
                if (success) {
                    rates->push_back(rate);
                }
            }
        } else if (tag == "[limit upgradable level]") {
            std::string upgrade_name;
            if (ScanStr(&upgrade_name) != 1) {
                // The 0828 PVF uses an empty closed block for equipment that
                // has no permitted upgrade-level range. Keep the map empty;
                // the following parser iteration consumes the closing tag.
                continue;
            }
            bool first_success = false;
            bool second_success = false;
            int minimum_level = ScanInt(&first_success);
            int maximum_level = ScanInt(&second_success);
            if (!first_success) {
                minimum_level = -1;
            }
            if (!second_success) {
                maximum_level = -1;
            }

            int upgrade_type = 5;
            if (upgrade_name == "all upgrade") {
                upgrade_type = 0;
            } else if (upgrade_name == "normal upgrade") {
                upgrade_type = 1;
            } else if (upgrade_name == "amplify upgrade") {
                upgrade_type = 2;
            } else if (upgrade_name == "separate upgrade") {
                upgrade_type = 3;
            } else if (upgrade_name == "3rd chronicle upgrade") {
                upgrade_type = 4;
            }

            if (minimum_level == -1) {
                minimum_level = 1;
            }
            if (maximum_level == -1) {
                maximum_level = oldsrv::config::kCharacterLevelMaximum;
            }
            std::map<ItemUpgradeType::T, std::pair<int, int> >* levels =
                &script->upgradable_levels_700;
            if (upgrade_type == 0 &&
                (first_success || second_success)) {
                for (int type = 1; type <= 4; ++type) {
                    const ItemUpgradeType::T typed_type =
                        static_cast<ItemUpgradeType::T>(type);
                    if (levels->find(typed_type) == levels->end()) {
                        levels->insert(std::make_pair(
                            typed_type,
                            std::make_pair(minimum_level, maximum_level)));
                    }
                }
            } else if (upgrade_type >= 1 && upgrade_type <= 4 &&
                       (first_success || second_success)) {
                const ItemUpgradeType::T typed_type =
                    static_cast<ItemUpgradeType::T>(upgrade_type);
                if (levels->find(typed_type) == levels->end()) {
                    levels->insert(std::make_pair(
                        typed_type,
                        std::make_pair(minimum_level, maximum_level)));
                }
            }
        } else if (tag == "[/limit upgradable level]") {
            continue;
        } else if (tag == "[character name y revision]") {
            script->character_name_y_812 = static_cast<unsigned short>(
                ScanInt(static_cast<bool*>(0)));
            script->character_name_x_810 = static_cast<unsigned short>(
                ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[routing priority]") {
            script->item.value_113 = 1;
            std::string job_name;
            bool is_type = false;
            for (;;) {
                if (ScanTypeOrStr(is_type, job_name, true) != 1) {
                    EQUIP_FAIL();
                }
                if (is_type) {
                    if (job_name != "[/routing priority]") {
                        EQUIP_FAIL();
                    }
                    break;
                }
                const int job = getCharacterJobToEnumValue(job_name);
                if (job == -1) {
                    EQUIP_FAIL();
                }
                bool success = false;
                const int priority = ScanInt(&success);
                if (!success || priority < 0 || priority > 4) {
                    EQUIP_FAIL();
                }
                script->item.special_drop_items.push_back(
                    std::make_pair(job, priority));
            }
        } else if (tag == "[particle]") {
            std::string particle_type;
            if (ScanStr(&particle_type) != 1) {
                EQUIP_FAIL();
            }
            if (particle_type == "same position") {
                if (ScanStr(&script->string_7f8) != 1) {
                    EQUIP_FAIL();
                }
                script->position_7fc.x = ScanInt(static_cast<bool*>(0));
                script->position_7fc.y = ScanInt(static_cast<bool*>(0));
                script->position_7fc.z = ScanInt(static_cast<bool*>(0));
                std::string end_tag;
                if (ScanType(end_tag, true) != 1) {
                    EQUIP_FAIL();
                }
            }
        } else if (tag == "[impossible contents]") {
            std::string content;
            while (ScanStr(&content) == 1) {
                if (content == "upgrade") {
                    script->impossible_upgrade_6f8 = 1;
                } else if (content == "amplify upgrade") {
                    script->impossible_amplify_6f9 = 1;
                } else if (content == "disjoint") {
                    script->impossible_disjoint_6fa = 1;
                } else if (content == "gift") {
                    script->item.value_d4 = 1;
                } else if (content == "trade") {
                    script->item.value_d5 = 1;
                } else if (content == "separate upgrade") {
                    script->item.value_d8 = 1;
                } else if (content == "charac cargo") {
                    script->item.value_de = 1;
                } else if (content == "ban redeemitem") {
                    script->item.value_dc = 1;
                }
            }
        } else if (tag == "[item group name]") {
            std::string group_name;
            if (ScanStr(&group_name) != 1) {
                EQUIP_FAIL();
            }
            std::map<std::string, int>* groups = getItemGroupNameTable();
            std::map<std::string, int>::iterator found = groups->find(group_name);
            if (found == groups->end()) {
                EQUIP_FAIL();
            }
            script->item.value_104 = found->second;
        } else if (tag == "[emancipate]") {
            script->item.value_112 = 1;
            enum EmancipateParseState {
                kEmancipateParseStart,
                kEmancipateParseAfterGrowth,
                kEmancipateParseExpectOutput,
                kEmancipateParseAfterOutput,
                kEmancipateParseAfterTerminal,
            };
            EmancipateParseState emancipate_state = kEmancipateParseStart;
            std::string section;
            bool done = false;
            bool equipment_grow_seen = false;
            bool type_seen = false;
            bool input_seen = false;
            bool output_seen = false;
            bool explain_seen = false;
            while (!done && ScanType(section, true) == 1) {
                if (section == "[equipment grow]") {
                    if (equipment_grow_seen ||
                        emancipate_state != kEmancipateParseStart ||
                        !ReadEquipmentGrowthTypeAndStage(script)) {
                        EQUIP_FAIL();
                    }
                    equipment_grow_seen = true;
                    emancipate_state = kEmancipateParseAfterGrowth;
                    continue;
                }
                if (section == "[input]") {
                    if (input_seen ||
                        (emancipate_state != kEmancipateParseStart &&
                         emancipate_state != kEmancipateParseAfterGrowth)) {
                        EQUIP_FAIL();
                    }
                    if (!ReadEmancipateItemPairList(
                            &script->pairs_7dc,
                            "[/input]")) {
                        EQUIP_FAIL();
                    }
                    input_seen = true;
                    emancipate_state = kEmancipateParseExpectOutput;
                    continue;
                }
                if (section == "[output]") {
                    if (output_seen ||
                        emancipate_state != kEmancipateParseExpectOutput) {
                        EQUIP_FAIL();
                    }
                    if (!ReadEmancipateItemPairList(
                            &script->pairs_7e8,
                            "[/output]")) {
                        EQUIP_FAIL();
                    }
                    // The registered singleton output is the literal `1` in
                    // item 401334.  Match the client: consume the incomplete
                    // tail, keep the formal result-pair container empty, and
                    // never synthesize a guessed (1, 1) result.
                    output_seen = true;
                    emancipate_state = kEmancipateParseAfterOutput;
                    continue;
                }
                if (section == "[emancipate type]") {
                    bool success = false;
                    const int emancipate_type = ScanInt(&success);
                    if (type_seen || equipment_grow_seen || explain_seen ||
                        emancipate_state != kEmancipateParseAfterOutput ||
                        !success || emancipate_type < 0 ||
                        emancipate_type > 255) {
                        EQUIP_FAIL();
                    }
                    script->emancipate_type = emancipate_type;
                    type_seen = true;
                    emancipate_state = kEmancipateParseAfterTerminal;
                    continue;
                }
                if (section == "[emancipate explain]") {
                    if (explain_seen || type_seen ||
                        (emancipate_state != kEmancipateParseAfterGrowth &&
                         emancipate_state != kEmancipateParseAfterOutput) ||
                        ScanStr(&script->string_7f4) != 1) {
                        EQUIP_FAIL();
                    }
                    explain_seen = true;
                    emancipate_state = kEmancipateParseAfterTerminal;
                    continue;
                }
                if (section == "[/emancipate]") {
                    if (emancipate_state != kEmancipateParseAfterOutput &&
                        emancipate_state != kEmancipateParseAfterTerminal) {
                        EQUIP_FAIL();
                    }
                    done = true;
                    continue;
                }
                EQUIP_FAIL();
            }
            if (!done) {
                EQUIP_FAIL();
            }
            const bool paired_transition = input_seen && output_seen;
            const bool explain_transition =
                paired_transition && explain_seen && !type_seen;
            const bool typed_transition =
                paired_transition && !equipment_grow_seen && !explain_seen &&
                type_seen;
            const bool growth_transition =
                equipment_grow_seen && paired_transition && !explain_seen &&
                !type_seen;
            const bool terminal_growth_explain =
                equipment_grow_seen && !input_seen && !output_seen &&
                explain_seen && !type_seen;
            if ((!explain_transition && !typed_transition &&
                 !growth_transition && !terminal_growth_explain) ||
                input_seen != output_seen) {
                EQUIP_FAIL();
            }
        } else if (tag == "[creature physical attack]") {
            script->artifact_73c.grade = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature magical attack]") {
            script->artifact_73c.rarity = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature skill consume mp rate]") {
            script->artifact_73c.physical_attack = ScanFloat(2, 0);
        } else if (tag == "[creature skill charge time rate]") {
            script->artifact_73c.magical_attack = ScanFloat(2, 0);
        } else if (tag == "[creature skill over charge time rate]") {
            script->artifact_73c.physical_defense = ScanFloat(2, 0);
        } else if (tag == "[creature experience amount rate]") {
            script->artifact_73c.magical_defense = ScanFloat(2, 0);
        } else if (tag == "[creature physical critical hit]") {
            script->artifact_73c.strength = ScanFloat(1, 0);
        } else if (tag == "[creature magical critical hit]") {
            script->artifact_73c.vitality = ScanFloat(1, 0);
        } else if (tag == "[avatar task num]") {
            ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature stuck]") {
            script->artifact_73c.spirit = ScanFloat(1, 0);
        } else if (tag == "[creature piercing]") {
            script->artifact_73c.item_index =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[output index]") {
            script->value_768 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[price]") {
            script->item.values_08[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[add price]") {
            // The client numeric wrapper treats a malformed value as zero;
            // the server startup importer deliberately fails closed so a
            // damaged authoritative PVF cannot be published.
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
            script->item.values_08[3] += value;
        } else if (tag == "[value]") {
            script->item.value_24 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[add value]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
            script->item.value_24 += value;
        } else if (tag == "[repair price]") {
            script->values_17c[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[add repair price]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
            script->values_17c[0] += value;
        } else if (tag == "[finish point price]") {
            script->item.values_08[6] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[cash]") {
            script->item.values_08[4] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[medal]") {
            script->item.values_08[5] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[usable upgrade chracter level]") {
            script->item.usable_upgrade_character_level =
                static_cast<unsigned short>(ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[using limit info]") {
            // CLIENT_EA: ImportEquipmentScript handler @0x02045837 writes
            // client STEquipmentScript+0x2B0=1.  It is projected to
            // CEquipItem+0x1F8 and consumed only by the client's visibility
            // fade state @0x010E4FC0.  Registered equipment grammar owns it
            // as a top-level, valueless marker; it does not wrap the next
            // [need material], [if], or [usable period] sibling.  The server
            // has no rendering consumer, so validate its exact multiplicity
            // without fabricating server prototype state or consuming a
            // second token.
            if (using_limit_info_seen) {
                EQUIP_FAIL();
            }
            using_limit_info_seen = true;
        } else if (tag == "[need material]") {
            script->item.value_28 = ScanInt(static_cast<bool*>(0));
            script->item.value_2c = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[recieve postal message]") {
            ScanStr(&script->item.value_178);
        } else if (tag == "[Uncompoundable]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (success && value == 1) {
                script->value_830 = 1;
            }
        } else if (tag == "[remove avatar]") {
            std::vector<int>* modules = &script->values_834;
            std::string text;
            while (ScanStr(&text) == 1) {
                modules->push_back(getModuleType(text.c_str()));
            }
        } else if (tag == "[auction free]") {
            script->item.value_30 = 1;
        } else if (tag == "[hidden option]") {
            script->item.value_31 = 1;
        } else if (tag == "[set item]") {
            std::vector<int>* values = &script->values_670;
            values->clear();
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                values->push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[set item master]") {
            script->value_6a4 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[int data]") {
            std::vector<int>* values = &script->item.int_data;
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                values->push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[string data]") {
            std::vector<std::string>* values = &script->item.string_data;
            std::string text;
            while (ScanStr(&text) == 1) {
                values->push_back(text);
            }
        } else if (tag == "[packagable]") {
            script->item.value_100 =
                ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[icon mark]") {
            ScanStr(&script->item.strings_b0[5]);
            script->item.values_c8[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[part set index]") {
            script->value_79c = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[effect part set index]") {
            script->value_7a0 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[reference effect part set index]") {
            script->values_7a4.push_back(
                ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[image packs]") {
            std::vector<std::string>* values = &script->strings_7b4;
            std::string text;
            while (ScanStr(&text) == 1) {
                values->push_back(text);
            }
        } else if (tag == "[fixed select type]") {
            script->value_6e4 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[not amplify]") {
            script->value_894 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[change type ultimateSkillCurScene]") {
            script->value_6e0 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[move wav]") {
            ScanStr(&script->item.name);
        } else if (tag == "[custom wav]") {
            if (expand_animation) {
                std::vector<std::string>* values =
                    &script->addAniInfo(
                        static_cast<ENUM_CHARACTERJOB>(animation_job))->string_list;
                values->clear();
                std::string text;
                while (ScanStr(&text) == 1) {
                    values->push_back(text);
                }
            } else {
                std::vector<std::string>* values = &script->strings_65c;
                values->clear();
                std::string text;
                while (ScanStr(&text) == 1) {
                    values->push_back(text);
                }
            }
        } else if (tag == "[command]") {
            STKeyCommand* command = new STKeyCommand();
            script->key_command_808 = command;
            importCommand(command);
        } else if (tag == "[npc gift disallowance]") {
            bool success = false;
            script->item.value_108 = ScanInt(&success) != 1;
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[hardcoding cooltime]") {
            bool success = false;
            script->value_6e8 = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[epic routing]") {
            bool success = false;
            script->value_7c0 = ScanInt(&success) == 1;
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[special ability]") {
            bool success = false;
            script->value_7c4 = ScanInt(&success);
        } else if (tag == "[chat emoticon index]") {
            bool success = false;
            script->value_7c8 = ScanInt(&success);
        } else if (tag == "[required full set for chatting emoticon]") {
            bool success = false;
            script->value_7cc = ScanInt(&success) != 0;
        } else if (tag == "[guild power war point]") {
            script->item.values_c8[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[user power war point]") {
            script->item.values_c8[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[hp recovery add rate]") {
            bool success = false;
            script->value_734 = ScanInt(&success);
        } else if (tag == "[mp recovery add rate]") {
            bool success = false;
            script->value_738 = ScanInt(&success);
        } else if (tag == "[possible kiri protect]") {
            script->item.value_dd = 1;
        } else if (tag == "[quest item drop rate bonus]") {
            script->value_814 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[Force Result Item Rule]") {
            script->value_818 = ScanInt(static_cast<bool*>(0));
            script->value_81c = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[usable period after unsealing]") {
            script->value_6fc = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[no random]") {
            script->value_730 = 1;
        } else if (tag == "[msg balloon on mucu skill]") {
            script->value_880 = ScanInt(static_cast<bool*>(0));
            ScanStr(&script->string_87c);
        } else if (tag == "[aura pos datas]") {
            if (!ValidateAuraPositionDataBlock()) {
                EQUIP_FAIL();
            }
        } else if (tag == "[aurora graphic effects]") {
            const int count = ScanInt(static_cast<bool*>(0));
            for (int i = 0; i < count; ++i) {
                script->values_868.push_back(
                    ScanInt(static_cast<bool*>(0)) == 1);
                std::string text;
                ScanStr(&text);
                script->strings_85c.push_back(text);
            }
        } else if (tag == "[random option]") {
            script->value_88c = 1;
            script->value_88d =
                static_cast<unsigned char>(ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[enable dye]") {
            script->value_88e =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->value_88f =
                ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[war room point bonus]") {
            std::string text;
            if (ScanStr(&text) != 1) {
                continue;
            }
            script->wp_bonus_820.type = getCalculationType(text.c_str());
            if (script->wp_bonus_820.type == 2) {
                EQUIP_FAIL();
            }
            bool success = false;
            script->wp_bonus_820.value = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[war room monster exp bonus]") {
            std::string text;
            if (ScanStr(&text) != 1) {
                continue;
            }
            script->exp_bonus_828.type = getCalculationType(text.c_str());
            if (script->exp_bonus_828.type == 2) {
                EQUIP_FAIL();
            }
            bool success = false;
            script->exp_bonus_828.value = ScanInt(&success);
            if (!success) {
                EQUIP_FAIL();
            }
        } else if (tag == "[expertjob only]") {
            if (GetExpertJobTypeList(&script->item) != 1) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof material variation]") {
            if (!GetExpertJobValueMaterialVariation(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof compound rate]") {
            if (!GetExpertJobValueCompoundRate(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof result variation]") {
            if (!GetExpertJobResultVariation(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof disjoint big win rate]") {
            if (!GetExpertJobDisjointBigWinRate(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof disjoint result variation]") {
            if (!GetExpertJobDisjointResultVariation(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[prof additional gain exp]") {
            if (!GetExpertJobAdditionalGainExp(&script->item)) {
                EQUIP_FAIL();
            }
        } else if (tag == "[character item check]") {
            std::vector<STEnchantSystemData>* values =
                &script->enchant_data_7d0;
            bool success = false;
            std::string equipment_type;
            while (1) {
                STEnchantSystemData value;
                value.value_00 = ScanInt(&success);
                if (!success) {
                    break;
                }
                value.value_08 = ScanInt(&success);
                if (!success) {
                    break;
                }
                if (ScanStr(&equipment_type) != 1) {
                    EQUIP_FAIL();
                }
                value.value_04 = static_cast<unsigned char>(
                    getEquipmentTypeToEnumValue(equipment_type));
                values->push_back(value);
            }
        } else if (tag == "[weapon overspec per item]") {
            if (active_parameter != &script->parameter_1c4 ||
                ImportWeaponOverspecPerItem(script) != 1) {
                EQUIP_FAIL();
            }
        } else if (tag == "[item category]") {
            if (ReadEquipmentItemCategoryList(script) != 1) {
                EQUIP_FAIL();
            }
        } else if (tag == "[colosseum disjoint info]") {
            if (ImportColosseumDisjointInfo(script) != 1) {
                EQUIP_FAIL();
            }
        } else if (tag == "[aura ability]") {
            GetAuraAvatarOption(script);
        } else if (tag == "[/aura ability]") {
            continue;
        } else if (tag == "[/skill data up]") {
            // DNF12 has one corpus-proven orphan closer in a part-set piece
            // after a complete conditional [if]/[then] program.  The client
            // treats this unregistered TYPE as a no-op and continues into a
            // second condition group and the following valid data-up block.
            // Keep the compatibility gate structural: never accept it on a
            // normal equipment script, outside a piece parameter, before a
            // complete condition/action pair has been parsed, or more than
            // once.
            if (stray_skill_data_up_closer_seen || module_type != 3 ||
                set_id < 0 ||
                active_parameter == &script->parameter_1c4 ||
                parameter_first <= 0 ||
                parameter_first != parameter_second) {
                EQUIP_FAIL();
            }
            stray_skill_data_up_closer_seen = true;
            continue;
        } else {
            int module_tag_index = -1;
            int parsed_module_type = -1;
            const int module_result = processModuleTagSet(module_tag_index,
                                                           parsed_module_type,
                                                           &tag,
                                                           module_type,
                                                           true);
            if (module_result < 0) {
                EQUIP_FAIL();
            }
            if (module_tag_index != -1) {
                if (parsed_module_type != -1 && module_result != 0) {
                    script->value_80c = parsed_module_type;
                }
                continue;
            }
            const int parameter_result = ImportEquipmentParameterInfoImpl(
                active_parameter,
                0,
                tag,
                filename,
                parameter_first,
                parameter_second);
            if (parameter_result > 0) {
                has_buffered_tag = parameter_result == 2;
                continue;
            }
            if (parameter_result < 0) {
                EQUIP_FAIL();
            }
            if (EquipmentScriptSpecialMonsterDrop(script, tag, filename) != 1) {
                EQUIP_FAIL();
            }
        }
    }

    if (normal_animation.layer != 0) {
        script->addAniInfo(static_cast<ENUM_CHARACTERJOB>(animation_job))
            ->base_ani.push_back(
            normal_animation);
    }
    if (expand_animation_script.layer != 0) {
        script->addAniInfo(static_cast<ENUM_CHARACTERJOB>(animation_job))
            ->layer_ani.push_back(
            expand_animation_script);
    }
    if (level_animation.layer != 0) {
        EquipmentAniInfoScript* ani_info =
            script->addAniInfo(
                static_cast<ENUM_CHARACTERJOB>(animation_job));
        if (!ani_info->layer_lists.empty()) {
            ani_info->layer_lists.back().push_back(level_animation);
        }
    }

    if (script->values_17c[0] == -1) {
        script->values_17c[0] = script->item.values_08[3];
        if (script->item.value_24 != -1) {
            script->values_17c[0] = script->item.value_24;
        }
    }
    if (script->item.value_24 == -1) {
        script->item.value_24 = script->item.values_08[3];
    }
    script->item.index = set_id == -1
        ? g_stEquipmentScriptFileList.FindIndexByFullScan(filename)
        : set_id;
    unloadRDARScriptFile();

#undef EQUIP_FAIL
    return 1;
}
