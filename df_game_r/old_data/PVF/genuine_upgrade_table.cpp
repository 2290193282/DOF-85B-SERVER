#include "common/types/compiler_symbol.h"
#include "old_data/PVF/genuine_upgrade_table.h"

#include "common/config.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "infra/log/format/trace.h"

#include <cstring>
#include <new>
#include <string>

namespace {

const int kGenuineUpgradeRarityCount = 7;
const int kGenuineUpgradeWeaponTypeCount = 13;
const int kGenuineUpgradeStatTypeCount = 6;
const int kGenuineUpgradeActiveStatusLevelCount = 7;

struct GenuineUpgradeToken {
    GenuineUpgradeToken()
        : type(DNF_TOK_ERROR), int_value(0), float_value(0.0f), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    float float_value;
    std::string text;
};

GenuineUpgradeToken ReadGenuineUpgradeToken() {
    GenuineUpgradeToken token;
    token.type = ScanAll(&token.int_value, &token.float_value, &token.text);
    return token;
}

bool IsGenuineUpgradeInteger(const GenuineUpgradeToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsGenuineUpgradeTag(const GenuineUpgradeToken& token,
                         const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadGenuineUpgradeInteger(int* output) {
    const GenuineUpgradeToken token = ReadGenuineUpgradeToken();
    if (output == 0 || !IsGenuineUpgradeInteger(token)) {
        return false;
    }
    *output = token.int_value;
    return true;
}

bool ReadGenuineUpgradeNumber(float* output) {
    const GenuineUpgradeToken token = ReadGenuineUpgradeToken();
    if (output == 0) {
        return false;
    }
    if (token.type == DNF_TOK_FLOAT) {
        *output = token.float_value;
        return true;
    }
    if (IsGenuineUpgradeInteger(token)) {
        *output = static_cast<float>(token.int_value);
        return true;
    }
    return false;
}

bool ReadGenuineUpgradeTableRows(GenuineDamageUpgradeTable* table) {
    int index = 1;
    while (1) {
        const GenuineUpgradeToken first = ReadGenuineUpgradeToken();
        if (IsGenuineUpgradeTag(first, "[/table]")) {
            return index > 1;
        }
        if (!IsGenuineUpgradeInteger(first)) {
            return false;
        }

        GenuineDamageUpgradeInfo info;
        info.normal_damage = first.int_value;
        int material_rate = 0;
        if (!ReadGenuineUpgradeInteger(&info.reinforced_damage) ||
            !ReadGenuineUpgradeInteger(&material_rate) ||
            material_rate < 0 ||
            !ReadGenuineUpgradeNumber(&info.grade_rate) ||
            info.grade_rate < 0.0f) {
            return false;
        }
        info.material_rate = static_cast<float>(material_rate) / 10000.0f;
        table->info_by_upgrade.insert(std::make_pair(index++, info));
    }
}

bool ReadGenuineUpgradeMaterials(GenuineDamageUpgradeTable* table) {
    while (1) {
        const GenuineUpgradeToken first = ReadGenuineUpgradeToken();
        if (IsGenuineUpgradeTag(first, "[/item weights by grade]")) {
            return !table->material_by_grade.empty();
        }
        if (!IsGenuineUpgradeInteger(first) || first.int_value < 0) {
            return false;
        }

        GenuineDamageUpgradeMaterialInfo info;
        if (!ReadGenuineUpgradeInteger(&info.item_index) ||
            info.item_index <= 0 ||
            !ReadGenuineUpgradeInteger(&info.item_count) ||
            info.item_count <= 0 ||
            !table->material_by_grade.insert(
                std::make_pair(first.int_value, info)).second) {
            return false;
        }
    }
}

bool ReadGenuineUpgradeFloatArray(float* values,
                                  int count,
                                  const char* close_tag) {
    if (values == 0 || count <= 0) {
        return false;
    }
    for (int index = 0; index < count; ++index) {
        if (!ReadGenuineUpgradeNumber(&values[index]) || values[index] < 0.0f) {
            return false;
        }
    }
    return IsGenuineUpgradeTag(ReadGenuineUpgradeToken(), close_tag);
}

bool ReadGenuineUpgradeEffects(GenuineDamageUpgradeTable* table) {
    int index = 1;
    while (1) {
        const GenuineUpgradeToken first = ReadGenuineUpgradeToken();
        if (IsGenuineUpgradeTag(first, "[/separate upgrade effect]")) {
            return !table->effect_by_upgrade.empty();
        }
        if (!IsGenuineUpgradeInteger(first) || first.int_value < 0 ||
            first.int_value > 255) {
            return false;
        }

        int green = 0;
        int blue = 0;
        OutLineEFFECTInfoTemp info;
        if (!ReadGenuineUpgradeInteger(&green) || green < 0 || green > 255 ||
            !ReadGenuineUpgradeInteger(&blue) || blue < 0 || blue > 255 ||
            !ReadGenuineUpgradeInteger(&info.outline_width) ||
            info.outline_width < 0 ||
            !ReadGenuineUpgradeInteger(&info.effect_type) ||
            info.effect_type < 0 ||
            !ReadGenuineUpgradeInteger(&info.effect_index) ||
            info.effect_index < 0) {
            return false;
        }
        info.color = 0xFF000000u |
                     (static_cast<unsigned int>(blue) & 0xFFu) << 16 |
                     (static_cast<unsigned int>(green) & 0xFFu) << 8 |
                     (static_cast<unsigned int>(first.int_value) & 0xFFu);
        table->effect_by_upgrade.insert(std::make_pair(index++, info));
    }
}

bool ReadGenuineUpgradeActiveStatus(int* values, const char* close_tag) {
    for (int index = 0; index < kGenuineUpgradeActiveStatusLevelCount;
         ++index) {
        if (!ReadGenuineUpgradeInteger(&values[index]) || values[index] < 0) {
            return false;
        }
    }
    return IsGenuineUpgradeTag(ReadGenuineUpgradeToken(), close_tag);
}

}  // namespace

int importGenuineUpgradeTable(const char* filename,
                              GenuineDamageUpgradeTable* table)
    __asm__(DNF_COMPILER_SYMBOL("_Z25importGenuineUpgradeTablePKcP25GenuineDamageUpgradeTable"));

// IDA_EA: 0x891BAF0
// IDA_NAME: _ZN24GenuineDamageUpgradeInfoC2Ev
// DEMANGLED: GenuineDamageUpgradeInfo::GenuineDamageUpgradeInfo(void)
GenuineDamageUpgradeInfo::GenuineDamageUpgradeInfo()
    : normal_damage(0),
      reinforced_damage(0),
      material_rate(0.0f),
      grade_rate(0.0f) {}

// IDA_EA: 0x891BB1E
// IDA_NAME: _ZN21OutLineEFFECTInfoTempC2Ev
// DEMANGLED: OutLineEFFECTInfoTemp::OutLineEFFECTInfoTemp(void)
OutLineEFFECTInfoTemp::OutLineEFFECTInfoTemp()
    : effect_index(0), color(0), effect_type(0), outline_width(0) {}

// IDA_EA: 0x811EE5E
// IDA_NAME: _ZN25GenuineDamageUpgradeTableC2Ev
// DEMANGLED: GenuineDamageUpgradeTable::GenuineDamageUpgradeTable(void)
GenuineDamageUpgradeTable::GenuineDamageUpgradeTable()
    : material_by_grade(), info_by_upgrade(), effect_by_upgrade() {
    level = 0;
    separate_upgrade_max = 0;
    std::memset(item_weights_by_rarity, 0, sizeof(item_weights_by_rarity));
    std::memset(stat_weights_by_rarity, 0, sizeof(stat_weights_by_rarity));
    std::memset(weapon_weights, 0, sizeof(weapon_weights));
    std::memset(active_status_upgrade_dungeon,
                0,
                sizeof(active_status_upgrade_dungeon));
    std::memset(active_status_upgrade_pvp,
                0,
                sizeof(active_status_upgrade_pvp));
}

// IDA_EA: 0x811EEDA
// IDA_NAME: _ZN25GenuineDamageUpgradeTableD2Ev
// DEMANGLED: GenuineDamageUpgradeTable::~GenuineDamageUpgradeTable()
GenuineDamageUpgradeTable::~GenuineDamageUpgradeTable() {}

// IDA_EA: 0x8912A54
// IDA_NAME: _ZN25GenuineDamageUpgradeTable23getGenuineUpgradeDamageE11ENUM_RARITYiiiib
// DEMANGLED: GenuineDamageUpgradeTable::getGenuineUpgradeDamage(ENUM_RARITY,int,int,int,int,bool)
int GenuineDamageUpgradeTable::getGenuineUpgradeDamage(
    ENUM_RARITY rarity,
    int weapon_type,
    int stat_type,
    int separate_upgrade,
    int growth_grade,
    bool reinforced) {
    const int rarity_index = static_cast<int>(rarity);
    if (separate_upgrade <= 0 || level <= 0 || rarity_index < 0 ||
        rarity_index >= kGenuineUpgradeRarityCount || weapon_type < 0 ||
        weapon_type >= kGenuineUpgradeWeaponTypeCount || stat_type < 0 ||
        stat_type >= kGenuineUpgradeStatTypeCount) {
        return 0;
    }

    GenuineDamageUpgradeInfo& info = info_by_upgrade[separate_upgrade];
    const int base_damage =
        reinforced ? info.reinforced_damage : info.normal_damage;
    const float damage =
        static_cast<float>(base_damage) *
        (static_cast<float>(growth_grade) / static_cast<float>(level) + 1.0f) *
        weapon_weights[weapon_type][stat_type] *
        stat_weights_by_rarity[rarity_index];
    return static_cast<int>(damage + 0.5f);
}

// IDA_EA: 0x8912B88
// IDA_NAME: _ZNK25GenuineDamageUpgradeTable28getGenuineUpgradeMaterialCntEhi18ENUM_EQUIPMENTTYPE11ENUM_RARITY
// DEMANGLED: GenuineDamageUpgradeTable::getGenuineUpgradeMaterialCnt(unsigned char,int,ENUM_EQUIPMENTTYPE,ENUM_RARITY)const
int GenuineDamageUpgradeTable::getGenuineUpgradeMaterialCnt(
    unsigned char growth_grade,
    int upgrade_level,
    ENUM_EQUIPMENTTYPE equipment_type,
    ENUM_RARITY rarity) const {
    const int rarity_index = static_cast<int>(rarity);
    if (equipment_type != static_cast<ENUM_EQUIPMENTTYPE>(
                              oldsrv::config::kEquipmentTypeWeapon) ||
        growth_grade > 99 || rarity_index < 0 ||
        rarity_index >= kGenuineUpgradeRarityCount) {
        return -1;
    }

    float rate = item_weights_by_rarity[rarity_index];
    std::map<int, GenuineDamageUpgradeInfo>::const_iterator info_it =
        info_by_upgrade.find(upgrade_level + 1);
    if (info_it == info_by_upgrade.end()) {
        return -1;
    }
    rate *= info_it->second.grade_rate;
    rate += 0.0000001f;

    std::map<int, GenuineDamageUpgradeMaterialInfo>::const_iterator material_it =
        material_by_grade.find(static_cast<int>(growth_grade));
    if (material_it == material_by_grade.end()) {
        return -1;
    }

    const int count =
        static_cast<int>(static_cast<long double>(material_it->second.item_count) *
                         static_cast<long double>(rate));
    return count != 0 ? count : 1;
}

// IDA_EA: 0x8912D10
// IDA_NAME: _ZN25GenuineDamageUpgradeTable13getEffectInfoEi
// DEMANGLED: GenuineDamageUpgradeTable::getEffectInfo(int)
OutLineEFFECTInfoTemp GenuineDamageUpgradeTable::getEffectInfo(
    int separate_upgrade) {
    static OutLineEFFECTInfoTemp temp;
    if (separate_upgrade_max >= separate_upgrade) {
        std::map<int, OutLineEFFECTInfoTemp>::const_iterator it =
            effect_by_upgrade.find(separate_upgrade);
        if (it != effect_by_upgrade.end()) {
            return it->second;
        }
    }
    return temp;
}

int GenuineDamageUpgradeTable::getActiveStatusUpgrade(
    int separate_upgrade, bool pvp) const {
    if (separate_upgrade <= 0 ||
        separate_upgrade > kGenuineUpgradeActiveStatusLevelCount) {
        return 0;
    }
    return pvp ? active_status_upgrade_pvp[separate_upgrade - 1]
               : active_status_upgrade_dungeon[separate_upgrade - 1];
}

// IDA_EA: 0x891229D
// IDA_NAME: _Z22getGenuineUpgradeTablev
// DEMANGLED: getGenuineUpgradeTable(void)
GenuineDamageUpgradeTable* getGenuineUpgradeTable()
    __asm__(DNF_COMPILER_SYMBOL("_Z22getGenuineUpgradeTablev"));
GenuineDamageUpgradeTable* getGenuineUpgradeTable() {
    static GenuineDamageUpgradeTable* genuine_damage_upgrade_table = 0;
    if (genuine_damage_upgrade_table != 0) {
        return genuine_damage_upgrade_table;
    }

    void* storage = ::operator new(sizeof(GenuineDamageUpgradeTable));
    std::memset(storage, 0, sizeof(GenuineDamageUpgradeTable));
    genuine_damage_upgrade_table =
        new (storage) GenuineDamageUpgradeTable();
    if (importGenuineUpgradeTable("Etc/Upgrade_Separate.etc",
                                  genuine_damage_upgrade_table) == 1) {
        return genuine_damage_upgrade_table;
    }
    return 0;
}

// IDA_EA: 0x8912336
// IDA_NAME: _Z25importGenuineUpgradeTablePKcP25GenuineDamageUpgradeTable
// DEMANGLED: importGenuineUpgradeTable(char const*,GenuineDamageUpgradeTable *)
int importGenuineUpgradeTable(const char* filename,
                              GenuineDamageUpgradeTable* table) {
    if (filename == 0 || table == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    table->material_by_grade.clear();
    table->info_by_upgrade.clear();
    table->effect_by_upgrade.clear();
    if (!IsGenuineUpgradeTag(ReadGenuineUpgradeToken(), "[table]") ||
        !ReadGenuineUpgradeTableRows(table) ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[separate upgrade max]") ||
        !ReadGenuineUpgradeInteger(&table->separate_upgrade_max) ||
        table->separate_upgrade_max !=
            kGenuineUpgradeActiveStatusLevelCount ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(), "[level]") ||
        !ReadGenuineUpgradeInteger(&table->level) || table->level <= 0 ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[item weights by grade]") ||
        !ReadGenuineUpgradeMaterials(table) ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[item weights by rarity]") ||
        !ReadGenuineUpgradeFloatArray(table->item_weights_by_rarity,
                                      kGenuineUpgradeRarityCount,
                                      "[/item weights by rarity]") ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[stat weights by rarity]") ||
        !ReadGenuineUpgradeFloatArray(table->stat_weights_by_rarity,
                                      kGenuineUpgradeRarityCount,
                                      "[/stat weights by rarity]") ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(), "[weapon weights]") ||
        !ReadGenuineUpgradeFloatArray(&table->weapon_weights[0][0],
                                      kGenuineUpgradeWeaponTypeCount *
                                          kGenuineUpgradeStatTypeCount,
                                      "[/weapon weights]") ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[separate upgrade effect]") ||
        !ReadGenuineUpgradeEffects(table) ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[activestatus upgrade dungeon]") ||
        !ReadGenuineUpgradeActiveStatus(
            table->active_status_upgrade_dungeon,
            "[/activestatus upgrade dungeon]") ||
        !IsGenuineUpgradeTag(ReadGenuineUpgradeToken(),
                             "[activestatus upgrade pvp]") ||
        !ReadGenuineUpgradeActiveStatus(
            table->active_status_upgrade_pvp,
            "[/activestatus upgrade pvp]") ||
        ReadGenuineUpgradeToken().type != DNF_TOK_EOF) {
        return 0;
    }
    return 1;
}

// IDA_EA: 0x811ECA8
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate17LoadUpgradeScriptEPKc
// DEMANGLED: WongWork::CItemUpgrade_Separate::LoadUpgradeScript(char const*)
int WongWork::CItemUpgrade_Separate::LoadUpgradeScript(
    const char* filename) {
    return importGenuineUpgradeTable(filename, &genuine_upgrade_table_);
}

// IDA_EA: 0x811EE16
// IDA_NAME: _ZNK8WongWork21CItemUpgrade_Separate19getUpgradeInfoTableEv
// DEMANGLED: WongWork::CItemUpgrade_Separate::getUpgradeInfoTable(void)const
GenuineDamageUpgradeTable*
WongWork::CItemUpgrade_Separate::getUpgradeInfoTable() const {
    return const_cast<GenuineDamageUpgradeTable*>(&genuine_upgrade_table_);
}
