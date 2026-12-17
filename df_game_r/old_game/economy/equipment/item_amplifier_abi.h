#include "common/types/compiler_symbol.h"
#ifndef OLDSRV_GLOBAL_ITEM_AMPLIFIER_ABI_H_
#define OLDSRV_GLOBAL_ITEM_AMPLIFIER_ABI_H_

#include <stddef.h>
#include <stdint.h>

#include <ext/hash_map>
#include <map>
#include <string>
#include <vector>

#include "common/config.h"
#include "old_data/PVF/equipment/upgrade_table.h"
#include "old_game/economy/inventory/inventory.h"


class CItem;
struct stAmplifyOption_t;


enum ENUM_AMPLIFY_TYPE {
    ENUM_AMPLIFY_TYPE_NONE = 0,
};

// IDA keeps this named enum in the old CMD208 material-map API (CMD205 in
// the 0828 client).  Only values
// 0..2 are consumed by the original dispatcher; retain the ABI identity
// without creating a separate policy table here.
enum ENUM_ITEM_AMPLIFY_INVEST_TYPE : int;

struct stAmplifyOptionInfo_t {
    int ability_type;
    uint16_t rate;
    uint16_t value;
};

struct stInvestAmplifyOption_t {
    int ability_type;
    uint16_t value;
    uint16_t reserved;
};

struct stAmplifyItemScript_t {
    stAmplifyItemScript_t();
    ~stAmplifyItemScript_t();

    std::map<std::string, ENUM_AMPLIFY_TYPE> amplify_types;
    std::vector<stAmplifyOptionInfo_t> option_infos;
    // CN AmplifyItem.etc provides common..legendary for both arrays.
    float invest_rates[oldsrv::config::kEquipmentRarityCount];
    int invest_min_grade;
    float amplification_weight_by_level;              // +0x44
    int purify_only_alias_item_index;                  // +0x48
    int purify_only_alias_item_count;                  // +0x4c
    int cera_purify_item_index;                        // +0x50
    int cera_purify_item_count;                        // +0x54
    uint8_t reserved_58[0x18];                         // +0x58
    float bonus_weights_by_equipment_type
        [oldsrv::config::kOrdinaryEquipmentTypeCount]; // +0x70
    int purify_material_item_idx[2];
    int purify_material_item_count[2];
    __gnu_cxx::hash_map<unsigned long, stInvestAmplifyOption_t>
        invest_materials[3];
    int random_option_rates[oldsrv::config::kEquipmentRarityCount];
};

class CItemAmplifier : public stAmplifyItemScript_t {
public:
    CItemAmplifier();

    bool checkInvestableItem(const CItem* item,
                             const Inven_Item& inven_item,
                             int charac_level) const;
    char investAmplifyOption(const CItem* item,
                             Inven_Item& inven_item,
                             const stInvestAmplifyOption_t& option) const;
    int enableInvestAmplifyOption(
        const Inven_Item& inven_item,
        ENUM_ITEM_AMPLIFY_INVEST_TYPE invest_type) const;
    int getInvestMaterialInfo(
        ENUM_ITEM_AMPLIFY_INVEST_TYPE invest_type,
        unsigned long material_item_id,
        stInvestAmplifyOption_t& option) const;
    stAmplifyOption_t* generateAmplifyItem(
        const CItem* item,
        Inven_Item& inven_item) const;
    int loadScript(const char* item_filename, const char* upgrade_filename);
    // Runtime publication gate for the two scripts used by CMD205.  This is
    // computed from existing fields and therefore does not change the ABI.
    bool isScriptReady() const;
    char _generateOption(const CItem* item,
                         ENUM_AMPLIFY_TYPE& ability_type,
                         uint16_t& ability_value) const;
    // IDA_EA: 0x8234CD4 / 0x8234CFA / 0x8234D20.  CMD204 uses these
    // script-owned material mappings before it mutates the inventory.
    // These legacy ABI methods expose a unique lookup slot, not the script's
    // operation category. DNF12 categories for slots 0..3 are 0,1,1,2.
    int getPurifyMaterialItemIdx(int material_lookup_slot) const;
    int getPurifyMaterialItemCount(int material_lookup_slot) const;
    // Returns the unique lookup slot for an item id.
    int getPurifyMaterialType(int item_index) const;
    upgrade_table_t* getUpgradeInfoTable() const;

private:
    upgrade_table_t upgrade_table_;

    void swapLoadedState(CItemAmplifier& other);

    CItemAmplifier(const CItemAmplifier&);
    CItemAmplifier& operator=(const CItemAmplifier&);
};

int importAmplifyItem(const char* filename, stAmplifyItemScript_t& script)
    __asm__(DNF_COMPILER_SYMBOL("_Z17importAmplifyItemPKcR21stAmplifyItemScript_t"));
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(stAmplifyOptionInfo_t) == 0x08u,
              "stAmplifyOptionInfo_t IDA ABI size must stay 0x08");
static_assert(sizeof(stInvestAmplifyOption_t) == 0x08u,
              "stInvestAmplifyOption_t IDA ABI size must stay 0x08");
static_assert(sizeof(stAmplifyItemScript_t) == 0x108u,
              "CN stAmplifyItemScript_t size must stay 0x108");
static_assert(offsetof(stAmplifyItemScript_t, option_infos) == 0x18u,
              "stAmplifyItemScript_t option vector offset must stay 0x18");
static_assert(offsetof(stAmplifyItemScript_t, invest_rates) == 0x24u,
              "stAmplifyItemScript_t invest rates offset must stay 0x24");
static_assert(offsetof(stAmplifyItemScript_t, invest_min_grade) == 0x40u,
              "CN amplify invest minimum grade offset must stay 0x40");
static_assert(
    offsetof(stAmplifyItemScript_t, amplification_weight_by_level) == 0x44u &&
        offsetof(stAmplifyItemScript_t, purify_only_alias_item_index) ==
            0x48u &&
        offsetof(stAmplifyItemScript_t, cera_purify_item_index) == 0x50u &&
        offsetof(stAmplifyItemScript_t, bonus_weights_by_equipment_type) ==
            0x70u,
    "CN amplify material and equipment-weight layout mismatch");
static_assert(offsetof(stAmplifyItemScript_t, purify_material_item_idx) ==
                  0xA0u,
              "CN amplify purify item idx offset must stay 0xA0");
static_assert(offsetof(stAmplifyItemScript_t, invest_materials) == 0xB0u,
              "CN amplify invest hash offset must stay 0xB0");
static_assert(offsetof(stAmplifyItemScript_t, random_option_rates) == 0xECu,
              "CN amplify random option rates offset must stay 0xEC");
static_assert(sizeof(CItemAmplifier) == 0x654u,
              "CN typed-table CItemAmplifier size must stay 0x654");
#endif

#endif  // OLDSRV_GLOBAL_ITEM_AMPLIFIER_ABI_H_
