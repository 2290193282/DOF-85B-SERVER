#include "old_game/economy/inventory/inventory.h"

#include "common/config.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <new>
#include <stdint.h>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/types/code_page.h"
#include "core/config/env/environment.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/economy/inventory/cn_legacy_lottery_policy.h"
#include "old_game/economy/inventory/lottery_diagnostics.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_game/economy/equipment/item_growth_state.h"
#include "common/manager/server_utility.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/creature/creature_script.h"
#include "old_data/PVF/equipment/equipment_script.h"
#include "old_data/PVF/etc/cargo_transport_stone_script.h"
#include "old_data/PVF/etc/compound_creature_script.h"
#include "old_data/PVF/etc/equipment_growth.h"
#include "old_data/PVF/stackable/stackable_script.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_game/economy/inventory/arad_item_info.h"
#include "old_game/economy/inventory/random_item_table.h"
#include "old_game/economy/inventory/recipe_info.h"
#include "common/manager/mt_rand.h"
#include "common/manager/system_time.h"

namespace {

template <typename T>
T& At(void* object, size_t offset) {
    return *reinterpret_cast<T*>(
        static_cast<unsigned char*>(object) + offset);
}

template <typename T>
const T& At(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(
        static_cast<const unsigned char*>(object) + offset);
}

int& IntAt(void* object, size_t offset) {
    return At<int>(object, offset);
}

int CountValidAvatarAbilityOptions(
    const std::vector<STAvatarAbilityVariation>& variations) {
    int count = 0;
    for (std::vector<STAvatarAbilityVariation>::const_iterator it =
             variations.begin();
         it != variations.end(); ++it) {
        if (it->ability_index >= 0) {
            ++count;
        }
    }
    return count;
}

// IDA_EA: 0x89BACC1.  The recovered format is two fallback scalars followed by
// (item, weight, count) triples.  Registered upgradable lotteries may instead
// provide only relative-weight triples; they have no implicit fallback.
bool CreateStackableLotteryInfo(LotteryInfo* info,
                                const std::vector<int>& values,
                                bool allow_relative_weight_table) {
    info->clear();
    const bool has_explicit_fallback =
        values.size() >= 2u && ((values.size() - 2u) % 3u) == 0u;
    const bool has_relative_weight_table =
        allow_relative_weight_table && values.size() >= 3u &&
        (values.size() % 3u) == 0u;
    if (!has_explicit_fallback && !has_relative_weight_table) {
        return false;
    }

    size_t first_row = 0u;
    if (has_explicit_fallback) {
        if (values[0] < 0 || values[1] <= 0) {
            return false;
        }
        info->first_dword = static_cast<uint32_t>(values[0]);
        info->second_dword = static_cast<uint32_t>(values[1]);
        first_row = 2u;
    }

    unsigned long total_probability = 0u;
    for (size_t index = first_row;
         index + 2u < values.size();
         index += 3u) {
        // Item zero is the official gold branch.  A small set of target PVF
        // rows also carries signed item-number bit patterns, so validity here
        // is the grammar, not an invented ID range.  Relative tables retain
        // registered zero-weight placeholders; explicit-fallback tables keep
        // the recovered strictly-positive rule.
        const int raw_weight = values[index + 1u];
        if ((has_explicit_fallback && raw_weight <= 0) ||
            (has_relative_weight_table && raw_weight < 0) ||
            values[index + 2u] <= 0 ||
            static_cast<unsigned long>(raw_weight) >
                std::numeric_limits<unsigned long>::max() -
                    total_probability) {
            info->clear();
            return false;
        }
        total_probability += static_cast<unsigned long>(raw_weight);
        info->pair_values.push_back(std::make_pair(values[index],
                                                   raw_weight));
        info->int_values.push_back(values[index + 2u]);
    }
    if (has_relative_weight_table && total_probability == 0u) {
        info->clear();
        return false;
    }
    return true;
}

// IDA_EA: 0x89BAE94.  The PVF vector is an exact sequence of
// (effect-type, effect-value-per-10000, duration-seconds) triples.
int CreateGlobalEffectInfo(std::vector<stGlobalEffect_t>* effects,
                           const std::vector<int>& values) {
    effects->clear();
    if ((values.size() % 3u) != 0u) return 0;
    for (size_t index = 0u; index < values.size(); index += 3u) {
        stGlobalEffect_t effect;
        effect.effect_type = static_cast<uint32_t>(values[index]);
        effect.effect_value = static_cast<float>(values[index + 1u]) / 10000.0f;
        effect.duration_seconds = static_cast<uint32_t>(values[index + 2u]);
        effects->push_back(effect);
    }
    return 1;
}

// IDA_EA: 0x89BAFD1.  This preserves the original nested-vector conversion
// and the non-obvious order of the four default-item fields.
bool ParseStackableMultiBoxRemovalRequirement(
    int box_item_id,
    const std::vector<int>& values,
    int* material_item_id,
    uint32_t* material_count) {
    if (!material_item_id || !material_count) return false;

    // The target client has one directly proven no-material box whose PVF
    // intentionally omits [sealing removal item].  Its list-type-4 request
    // writer emits material_slot 0xFFFF and finalizes CMD208 immediately.
    // Keep this compatibility item-specific so another malformed script with
    // a missing removal section cannot silently become an unlocked box.
    if (box_item_id == 10007451 && values.empty()) {
        *material_item_id = -1;
        *material_count = 0u;
        return true;
    }

    // 0828 stores the already-normalized (material item, count) pair.
    if (values.size() == 2u) {
        if (!((values[0] > 0 && values[1] > 0) ||
              (values[0] == -1 && values[1] == 0))) {
            return false;
        }
        *material_item_id = values[0];
        *material_count = static_cast<uint32_t>(values[1]);
        return true;
    }

    // The CN export keeps the original two removal records:
    //   record_count, material_item, material_count, box_item, box_count.
    // Validate the complete record before projecting the material pair used
    // by MultiBoxLotteryInfo.  Some target aliases deliberately reference
    // their base box in the second record, so that ID is validated as an item
    // ID rather than forced to equal the importing script's item ID.
    if (values.size() != 5u || values[0] != 2 ||
        values[1] <= 0 || values[2] < 0 ||
        values[3] <= 0 || values[4] != 1) {
        return false;
    }
    *material_item_id = values[1];
    *material_count = static_cast<uint32_t>(values[2]);
    return true;
}

bool CreateStackableMultiBoxLotteryInfo(
    MultiBoxLotteryInfo* info,
    int box_item_id,
    const std::vector<std::vector<int> >& groups,
    const std::vector<int>& extra_values,
    const std::vector<int>& defaults) {
    info->clear();
    int material_item_id = 0;
    uint32_t material_count = 0u;
    if (groups.empty() || !ParseStackableMultiBoxRemovalRequirement(
                              box_item_id, extra_values, &material_item_id,
                              &material_count)) {
        return false;
    }
    for (std::vector<std::vector<int> >::const_iterator group = groups.begin();
         group != groups.end();
         ++group) {
        if (group->size() < 4u || ((group->size() - 4u) % 4u) != 0u ||
            (*group)[0] <= 0 || (*group)[1] < 0 || (*group)[2] <= 0) {
            info->clear();
            return false;
        }
        MultiBoxLotteryInfo::LotteryUnit unit;
        unit.clear();
        unit.first_dword = static_cast<uint32_t>((*group)[0]);
        unit.second_dword = static_cast<uint32_t>((*group)[1]);
        unit.third_dword = static_cast<uint32_t>((*group)[2]);
        unit.flag = (*group)[3] != 0;
        for (size_t index = 4u; index + 3u < group->size(); index += 4u) {
            // Zero-rate entries exist in 0828 randomcerabox_1.stk and are
            // deliberately unreachable, not malformed.
            if ((*group)[index] <= 0 || (*group)[index + 1u] < 0 ||
                (*group)[index + 2u] <= 0) {
                info->clear();
                return false;
            }
            unit.first_pairs.push_back(
                std::make_pair((*group)[index], (*group)[index + 1u]));
            unit.second_pairs.push_back(
                std::make_pair((*group)[index + 2u], (*group)[index + 3u]));
        }
        info->lottery_units.push_back(unit);
    }
    info->third_dword = material_item_id;
    info->fourth_dword = material_count;
    if (defaults.empty()) return true;
    if (defaults.size() < 4u || defaults[0] <= 0 || defaults[1] < 0 ||
        defaults[2] <= 0) {
        info->clear();
        return false;
    }
    MultiBoxLotteryInfo::stDefaultItemInfo& default_info =
        info->default_item_info;
    default_info.first_dword = static_cast<uint32_t>(defaults[0]);
    default_info.second_dword = static_cast<uint32_t>(defaults[1]);
    default_info.third_dword = static_cast<uint32_t>(defaults[2]);
    default_info.flag = defaults[3] != 0;
    // 140109_rightnow_box has one trailing three-value default candidate.
    // The 0627 iterator stops before that incomplete record; preserve that
    // target-data behavior while still validating every complete record.
    for (size_t index = 4u; index + 3u < defaults.size(); index += 4u) {
        if (defaults[index] <= 0 || defaults[index + 1u] < 0 ||
            defaults[index + 2u] <= 0) {
            info->clear();
            return false;
        }
        MultiBoxLotteryInfo::stDefaultItem item;
        item.first_dword = static_cast<uint32_t>(defaults[index]);
        item.third_dword = static_cast<uint32_t>(defaults[index + 1u]);
        item.second_dword = static_cast<uint32_t>(defaults[index + 2u]);
        item.flag = defaults[index + 3u] != 0;
        default_info.default_items.push_back(item);
    }
    return true;
}

// DNF12 CN replaces the legacy [random]/[random list] envelope used by type
// 26 with [RANDOMBOX].  Each direct [int data] child omits the legacy leading
// draw-count field and contains:
//   fallback item, fallback count, fallback flag,
//   repeat(reward item, raw weight, reward count, reward flag).
// Preserve the registered raw weights and project one draw per child into the
// existing official MultiBoxLotteryInfo state machine.  Reward selection,
// material consumption, inventory commit, and packet emission therefore stay
// on the recovered server path rather than acquiring a parallel implementation.
bool CreateStackableMultiBoxLotteryInfoFromRandomBoxMetadata(
    MultiBoxLotteryInfo* info,
    int box_item_id,
    const StackableRandomBoxMetadata& metadata) {
    info->clear();
    int material_item_id = 0;
    uint32_t material_count = 0u;
    if (!metadata.configured || metadata.integer_blocks.empty() ||
        !ParseStackableMultiBoxRemovalRequirement(
            box_item_id, metadata.sealing_removal_values, &material_item_id,
            &material_count)) {
        return false;
    }

    for (std::vector<std::vector<int32_t> >::const_iterator block =
             metadata.integer_blocks.begin();
         block != metadata.integer_blocks.end(); ++block) {
        if (block->size() < 7u || ((block->size() - 3u) % 4u) != 0u ||
            (*block)[0] <= 0 || (*block)[1] <= 0) {
            info->clear();
            return false;
        }

        MultiBoxLotteryInfo::LotteryUnit unit;
        unit.clear();
        unit.first_dword = 1u;
        unit.second_dword = static_cast<uint32_t>((*block)[0]);
        unit.third_dword = static_cast<uint32_t>((*block)[1]);
        unit.flag = (*block)[2] != 0;
        for (size_t index = 3u; index + 3u < block->size(); index += 4u) {
            if ((*block)[index] <= 0 || (*block)[index + 1u] < 0 ||
                (*block)[index + 2u] <= 0) {
                info->clear();
                return false;
            }
            unit.first_pairs.push_back(
                std::make_pair((*block)[index], (*block)[index + 1u]));
            unit.second_pairs.push_back(
                std::make_pair((*block)[index + 2u],
                               (*block)[index + 3u]));
        }
        info->lottery_units.push_back(unit);
    }

    info->third_dword = material_item_id;
    info->fourth_dword = material_count;
    return true;
}

// IDA_EA: 0x8514218 / 0x8514B9A / 0x85146DE
// These concrete slot functions implement each old deleting destructor while
// preserving the manually recovered CItemVTable layout.
extern "C" void CItemDeletingDtor(CItem*);
extern "C" void CEquipItemDeletingDtor(CEquipItem*);
extern "C" void CStackableItemDeletingDtor(CStackableItem*);
extern "C" void __cxa_pure_virtual();

typedef CItemVTable::Entry VTableEntry;

#define OLDSRV_VTABLE_ENTRY(function) reinterpret_cast<VTableEntry>(function)

// IDA_EA: 0x85141EE
// The old vtable stores the complete-object D2 entry.  C++ does not permit
// taking a destructor address, so this typed slot invokes the real member
// destructor without performing the D0 delete operation.
void CItemBaseDtor(const CItem* item) {
    const_cast<CItem*>(item)->~CItem();
}

// IDA_EA: 0x8514B70
void CEquipItemBaseDtor(const CItem* item) {
    const_cast<CEquipItem*>(static_cast<const CEquipItem*>(item))
        ->~CEquipItem();
}

// IDA_EA: 0x85146B4
void CStackableItemBaseDtor(const CItem* item) {
    const_cast<CStackableItem*>(static_cast<const CStackableItem*>(item))
        ->~CStackableItem();
}

void PureVirtualMakeItem(const CItem*, Inven_Item&) { __cxa_pure_virtual(); }
int PureVirtualInt(const CItem*) {
    __cxa_pure_virtual();
    return 0;
}
bool PureVirtualBool(const CItem*) {
    __cxa_pure_virtual();
    return false;
}
CItem* PureVirtualSetParentBoosterItemId(CItem*, unsigned long) {
    __cxa_pure_virtual();
    return 0;
}

int CItemImpossibleUpgradeSlot(const CItem* item) {
    return item->IsImpossibleUpgrade();
}
int CItemImpossibleAmplifySlot(const CItem* item) {
    return item->IsImpossibleAmplify();
}
int CItemImpossibleDisjointSlot(const CItem* item) {
    return item->IsImpossibleDisjoint();
}
int CItemImpossibleGiftSlot(const CItem* item) { return item->IsImpossibleGift(); }
int CItemImpossibleCargoSlot(const CItem* item) {
    return item->IsImpossibleCharacCargo();
}
int CItemKiriProtectionSlot(const CItem* item) {
    return item->IsPossibleKiriProtection();
}
int CItemPeriodAfterUnsealingSlot(const CItem* item) {
    return item->PeriodAfterUnsealing();
}
int CItemRandomOptionSlot(const CItem* item) { return item->IsRandomOption(); }
int CItemRandomOptionGradeSlot(const CItem* item) {
    return item->GetRandomOptionGrade();
}
int CItemRandomOptionUnsealSlot(const CItem* item) {
    return item->IsRandomOptionUnseal();
}
int CItemAmplifyPollutionSlot(const CItem* item) {
    return item->isAmplifyPollutionItem();
}
int CItemCheckItemUpgradePossibleSlot(const CItem* item) {
    return item->checkItemUpgradePossible();
}

void CEquipItemMakeItemSlot(const CItem* item, Inven_Item& inventory_item) {
    static_cast<const CEquipItem*>(item)->make_item(inventory_item);
}
int CEquipItemTypeSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->GetItemType();
}
bool CEquipItemAvatarSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsAvatarItem() != 0;
}
bool CEquipItemCreatureSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsCreatureItem() != 0;
}
int CEquipItemClearAvatarSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsClearAvatar();
}
int CEquipItemEnchantableSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsEnchantalbe();
}
int CEquipItemUsableTypeSlot(const CItem* item, int item_type) {
    return static_cast<const CEquipItem*>(item)->getUsableItemType(item_type);
}
bool CEquipItemAvatarFuncSlot(const CItem* item, ENUM_AVATAR_FUNC_FILTER filter) {
    return static_cast<const CEquipItem*>(item)->isEnableAvatarFunc(filter);
}
int CEquipItemGuildPowerSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->GetGuildPowerWarPoint();
}
int CEquipItemUserPowerSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->GetUserPowerWarPoint();
}
int CEquipItemImpossibleUpgradeSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsImpossibleUpgrade();
}
int CEquipItemImpossibleAmplifySlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsImpossibleAmplify();
}
int CEquipItemImpossibleDisjointSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsImpossibleDisjoint();
}
int CEquipItemImpossibleGiftSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsImpossibleGift();
}
int CEquipItemRandomOptionSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->IsRandomOption();
}
int CEquipItemRandomOptionGradeSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->GetRandomOptionGrade();
}
int CEquipItemAmplifyPollutionSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->isAmplifyPollutionItem();
}
int CEquipItemCheckItemUpgradePossibleSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->checkItemUpgradePossible();
}
CItem* CEquipItemSetParentBoosterItemIdSlot(CItem* item,
                                            unsigned long item_id) {
    return static_cast<CEquipItem*>(item)->set_parent_booster_item_id(item_id);
}
int CEquipItemGetParentBoosterItemIdSlot(const CItem* item) {
    return static_cast<const CEquipItem*>(item)->get_parent_booster_item_id();
}

void CStackableItemMakeItemSlot(const CItem* item, Inven_Item& inventory_item) {
    static_cast<const CStackableItem*>(item)->make_item(inventory_item);
}
int CStackableItemTypeSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->GetItemType();
}
bool CStackableItemAvatarSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsAvatarItem() != 0;
}
bool CStackableItemCreatureSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsCreatureItem() != 0;
}
int CStackableItemClearAvatarSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsClearAvatar();
}
int CStackableItemEnchantableSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsEnchantalbe();
}
bool CStackableItemUsableTypeSlot(const CItem* item, int item_type) {
    return static_cast<const CStackableItem*>(item)->getUsableItemType(item_type);
}
bool CStackableItemAvatarFuncSlot(const CItem* item,
                                  ENUM_AVATAR_FUNC_FILTER filter) {
    return static_cast<const CStackableItem*>(item)->isEnableAvatarFunc(filter);
}
int CStackableItemGuildPowerSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->GetGuildPowerWarPoint();
}
int CStackableItemUserPowerSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->GetUserPowerWarPoint();
}
int CStackableItemImpossibleGiftSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsImpossibleGift();
}
int CStackableItemRandomOptionUnsealSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)->IsRandomOptionUnseal();
}
CItem* CStackableItemSetParentBoosterItemIdSlot(CItem* item,
                                                unsigned long item_id) {
    return static_cast<CStackableItem*>(item)->set_parent_booster_item_id(
        item_id);
}
int CStackableItemGetParentBoosterItemIdSlot(const CItem* item) {
    return static_cast<const CStackableItem*>(item)
        ->get_parent_booster_item_id();
}

const CItemVTable kCItemVTable = {
    OLDSRV_VTABLE_ENTRY(&CItemBaseDtor),
    OLDSRV_VTABLE_ENTRY(&CItemDeletingDtor),
    &PureVirtualMakeItem,
    &PureVirtualInt,
    &PureVirtualBool,
    &PureVirtualBool,
    {
        OLDSRV_VTABLE_ENTRY(&__cxa_pure_virtual),
        OLDSRV_VTABLE_ENTRY(&__cxa_pure_virtual),
        OLDSRV_VTABLE_ENTRY(&__cxa_pure_virtual),
        OLDSRV_VTABLE_ENTRY(&__cxa_pure_virtual),
    },
    &PureVirtualInt,
    &PureVirtualInt,
    &CItemImpossibleUpgradeSlot,
    &CItemImpossibleAmplifySlot,
    &CItemImpossibleDisjointSlot,
    &CItemImpossibleGiftSlot,
    &CItemImpossibleCargoSlot,
    &CItemKiriProtectionSlot,
    &CItemPeriodAfterUnsealingSlot,
    &CItemRandomOptionSlot,
    &CItemRandomOptionGradeSlot,
    &CItemRandomOptionUnsealSlot,
    &CItemAmplifyPollutionSlot,
    &CItemCheckItemUpgradePossibleSlot,
    &PureVirtualSetParentBoosterItemId,
    &PureVirtualInt,
};

const CItemVTable kCEquipItemVTable = {
    OLDSRV_VTABLE_ENTRY(&CEquipItemBaseDtor),
    OLDSRV_VTABLE_ENTRY(&CEquipItemDeletingDtor),
    &CEquipItemMakeItemSlot,
    &CEquipItemTypeSlot,
    &CEquipItemAvatarSlot,
    &CEquipItemCreatureSlot,
    {
        OLDSRV_VTABLE_ENTRY(&CEquipItemClearAvatarSlot),
        OLDSRV_VTABLE_ENTRY(&CEquipItemEnchantableSlot),
        OLDSRV_VTABLE_ENTRY(&CEquipItemUsableTypeSlot),
        OLDSRV_VTABLE_ENTRY(&CEquipItemAvatarFuncSlot),
    },
    &CEquipItemGuildPowerSlot,
    &CEquipItemUserPowerSlot,
    &CEquipItemImpossibleUpgradeSlot,
    &CEquipItemImpossibleAmplifySlot,
    &CEquipItemImpossibleDisjointSlot,
    &CEquipItemImpossibleGiftSlot,
    &CItemImpossibleCargoSlot,
    &CItemKiriProtectionSlot,
    &CItemPeriodAfterUnsealingSlot,
    &CEquipItemRandomOptionSlot,
    &CEquipItemRandomOptionGradeSlot,
    &CItemRandomOptionUnsealSlot,
    &CEquipItemAmplifyPollutionSlot,
    &CEquipItemCheckItemUpgradePossibleSlot,
    &CEquipItemSetParentBoosterItemIdSlot,
    &CEquipItemGetParentBoosterItemIdSlot,
};

const CItemVTable kCStackableItemVTable = {
    OLDSRV_VTABLE_ENTRY(&CStackableItemBaseDtor),
    OLDSRV_VTABLE_ENTRY(&CStackableItemDeletingDtor),
    &CStackableItemMakeItemSlot,
    &CStackableItemTypeSlot,
    &CStackableItemAvatarSlot,
    &CStackableItemCreatureSlot,
    {
        OLDSRV_VTABLE_ENTRY(&CStackableItemClearAvatarSlot),
        OLDSRV_VTABLE_ENTRY(&CStackableItemEnchantableSlot),
        OLDSRV_VTABLE_ENTRY(&CStackableItemUsableTypeSlot),
        OLDSRV_VTABLE_ENTRY(&CStackableItemAvatarFuncSlot),
    },
    &CStackableItemGuildPowerSlot,
    &CStackableItemUserPowerSlot,
    &CItemImpossibleUpgradeSlot,
    &CItemImpossibleAmplifySlot,
    &CItemImpossibleDisjointSlot,
    &CStackableItemImpossibleGiftSlot,
    &CItemImpossibleCargoSlot,
    &CItemKiriProtectionSlot,
    &CItemPeriodAfterUnsealingSlot,
    &CItemRandomOptionSlot,
    &CItemRandomOptionGradeSlot,
    &CStackableItemRandomOptionUnsealSlot,
    &CItemAmplifyPollutionSlot,
    &CItemCheckItemUpgradePossibleSlot,
    &CStackableItemSetParentBoosterItemIdSlot,
    &CStackableItemGetParentBoosterItemIdSlot,
};

#undef OLDSRV_VTABLE_ENTRY

}  // namespace

// IDA_EA: 0x88947D4 / 0x889246C / 0x88947E2.
CItemGloballyUniqueIdentifierGenerator
    g_ItemGloballyUniqueIdentifierGenerator;

CItemGloballyUniqueIdentifierGenerator::CItemGloballyUniqueIdentifierGenerator()
    : sequence_(0) {}

itemGloballyUniqueIdentifier_t*
CItemGloballyUniqueIdentifierGenerator::generate(
    itemGloballyUniqueIdentifier_t* identifier,
    int server_id) {
    identifier->SetServerId(server_id);
    identifier->SetDatetime(static_cast<int>(::time(0)));
    identifier->SetSequenceNo(static_cast<uint16_t>(getSeq()));
    return identifier;
}

int CItemGloballyUniqueIdentifierGenerator::getSeq() {
    ++sequence_;
    if (sequence_ > 0xEA5Fu) sequence_ = 0;
    return sequence_;
}

// IDA_EA: 0x85152D4
// IDA_NAME: _ZN5CItemC2Ev
// DEMANGLED: CItem::CItem(void)
CItem::CItem() {
    vtable_ = &kCItemVTable;
    rental_service_type_ = 0;
    reserved_14a_[0] = 0;
    reserved_14a_[1] = 0;
}

// IDA_EA: 0x85141EE
// IDA_NAME: _ZN5CItemD2Ev
// DEMANGLED: CItem::~CItem()
CItem::~CItem() {
    vtable_ = &kCItemVTable;
}

// IDA_EA: 0x822C86E
// IDA_NAME: _ZNK5CItem10GetDyeInfoEv
// DEMANGLED: CItem::GetDyeInfo(void)const
DyeInfo* CItem::GetDyeInfo() const {
    return const_cast<DyeInfo*>(&dye_info_);
}

// CLIENT_EA: 0x9607D0
// CLIENT_NAME: CItem_GetRentalServiceType
// The client reads the common item-script byte at +0x1EC. The upgraded server
// stores the same parsed category in the existing CItem ABI tail.
int CItem::GetRentalServiceType() const {
    return static_cast<int>(rental_service_type_);
}

extern "C" void CItemDeletingDtor(CItem* item) {
    item->~CItem();
    ::operator delete(item);
}

// IDA_EA: 0x851437E .. 0x8514412
int CItem::IsImpossibleUpgrade() const { return impossible_upgrade_; }
int CItem::IsImpossibleAmplify() const { return impossible_amplify_; }
int CItem::IsImpossibleDisjoint() const { return impossible_disjoint_; }
int CItem::IsImpossibleGift() const { return impossible_gift_; }
int CItem::IsImpossibleCharacCargo() const { return impossible_charac_cargo_; }
int CItem::IsPossibleKiriProtection() const { return possible_kiri_protection_; }
int CItem::PeriodAfterUnsealing() const { return period_after_unsealing_; }
// IDA_EA: 0x8514404
// IDA_NAME: _ZNK5CItem21GetQuestItemDropBounsEv
int CItem::GetQuestItemDropBouns() const { return quest_item_drop_bonus_; }
int CItem::IsRandomOption() const { return 0; }
// IDA_EA: 0x851441C
// IDA_NAME: _ZNK5CItem20GetRandomOptionGradeEv
int CItem::GetRandomOptionGrade() const { return 0; }
// IDA_EA: 0x8514426
// IDA_NAME: _ZNK5CItem20IsRandomOptionUnsealEv
int CItem::IsRandomOptionUnseal() const { return 0; }
// IDA_EA: 0x85136AC
// IDA_NAME: _ZNK5CItem22isAmplifyPollutionItemEv
int CItem::isAmplifyPollutionItem() const { return 1; }
// IDA_EA: 0x8513884
// IDA_NAME: _ZNK5CItem24checkItemUpgradePossibleEv
int CItem::checkItemUpgradePossible() const { return 0; }

// IDA_EA: 0x851547E
// IDA_NAME: _ZN10CEquipItemC2Ev
// DEMANGLED: CEquipItem::CEquipItem(void)
CEquipItem::CEquipItem() {
    vtable_ = &kCEquipItemVTable;
    full_avatar_flag_ = 0;
    skin_emblem_socket_enabled_ = 0;
    reserved_242_[0] = 0;
    reserved_242_[1] = 0;
    colosseum_disjoint_add_rate_ = 0;
    colosseum_disjoint_reward_items_.clear();
    required_job_skills_.clear();
    pvp_revision_grade_ = 0;
    special_equipment_type_ = 0;
    extended_equipment_type_.clear();
    emancipate_type_ = -1;
    for (int index = 0; index < 0x18; ++index) {
        reserved_impossible_equip_module_27c_[index] = 0;
    }
    physical_back_attack_critical_hit_ = 0.0f;
    exp_advantage_ = 0;
    upgrade_exclusive_materials_.clear();
    preload_appendages_.clear();
    name_tag_bar_height_rate_ = 0;
    name_tag_bar_alpha_ = 0;
    for (int index = 0; index < 3; ++index) {
        name_tag_bar_offset_[index] = 0;
        name_tag_offset_[index] = 0;
        name_tag_image_frames_[index] = 0;
    }
    name_tag_image_.clear();
    creature_food_consume_rate_ = 0;
    title_expiry_date_ = 0;
    icon_animation_.clear();
    icon_animation_index_ = 0;
    usable_creature_indexes_.clear();
    usable_creature_names_.clear();
    creature_costume_base_visible_ = 0;
    creature_costume_random_motions_.clear();
    creature_costume_additional_animations_.clear();
    zodiac_type_ = 0;
    charm_decrease_rate_ = 0;
    heraldry_item_ = 0;
    creature_costume_enabled_ = 0;
    reserved_33e_ = 0;
    custom_upgrade_type_ = 0;
    usable_expired_item_ = 0;
    reserved_345_[0] = 0;
    reserved_345_[1] = 0;
    reserved_345_[2] = 0;
}

// IDA_EA: 0x8514B70
// IDA_NAME: _ZN10CEquipItemD2Ev
// DEMANGLED: CEquipItem::~CEquipItem()
CEquipItem::~CEquipItem() {
    vtable_ = &kCEquipItemVTable;
}

extern "C" void CEquipItemDeletingDtor(CEquipItem* item) {
    item->~CEquipItem();
    ::operator delete(item);
}

// IDA_EA: 0x850FD84
// IDA_NAME: _ZN10CEquipItem8set_itemER17STEquipmentScript
// DEMANGLED: CEquipItem::set_item(STEquipmentScript &)
CEquipItem* CEquipItem::set_item(STEquipmentScript& script) {
    item_index = script.item.index;
    grade = script.item.grade;
    price = script.item.values_08[3];
    sell_price_ = script.item.value_24;
    cash_price = script.item.values_08[4];
    medal_price = script.item.values_08[5];
    rarity_ = script.item.values_08[2];
    packagable_ = script.item.value_100;
    script_value_pair_.first = script.item.value_28;
    script_value_pair_.second = script.item.value_2c;
    if (script.item.value_30 != 0u) {
        G_CDataManager()->set_AuctionRegFreeCeraItem(
            static_cast<unsigned int>(item_index));
    }

    char converted_name[500];
    ::memset(converted_name, 0, sizeof(converted_name));
    const std::string& script_name = script.item.strings_b0[0];
    ::strcpy(converted_name, script_name.c_str());
    CodePage::script2Database(
        const_cast<char*>(script_name.c_str()), converted_name);
    item_name_ = converted_name;

    attach_type_ = script.item.values_08[0];
    generation_rate_ = script.item.values_08[1];
    finish_point_price_ = script.item.values_08[6];
    advance_altar_need_gage_ = script.value_890;
    std::copy(script.item.usable_job_flags,
              script.item.usable_job_flags +
                  oldsrv::config::kCharacterJobCount,
              usable_job_flags_);
    usable_level_ = script.item.values_60[0];
    script_value_50_ = script.item.values_60[1];
    item_type_ = script.values_1b8[0];
    maximum_endurance_ = script.values_1b8[2];
    stackable_ = 0;
    ::memset(reserved_59_, 0, sizeof(reserved_59_));
    need_skill_ = script.values_17c[3];
    foot_control_rate_limit_ = script.values_17c[2];
    experience_amount_ = script.artifact_73c.magical_defense;
    creature_species_ = script.value_6c0;
    creature_minimum_level_ = script.artifact_73c.usable_type;

    if (script.values_1b8[0] == oldsrv::config::kEquipmentTypeCreature) {
        switch (script.values_1b8[1]) {
            case 1:
                hatch_item_id_ = script.value_768;
                break;
            case 2:
                random_item_table_.Set(&script.item.int_data);
                break;
            case 0:
                // IDA 0x8510065: creature equipment links the source
                // creature ID (+0x6BC, copied to item +0x15C) to the item
                // prototype index (+0x04) before Creature.lst is loaded.
                // LoadCreatureScriptFile relies on this exact map rather
                // than permitting map::operator[] to manufacture item 0.
                user_creature::GetInstanceCreatureScriptMgr()
                    ->RegisterCreatureIdAndItemId(creature_species_, item_index);
                break;
            default:
                break;
        }
    }
    sub_type_ = script.values_1b8[1];
    usable_period_ = script.item.values_f8[0];
    expiration_date_ = script.item.values_f8[1];
    clear_avatar_ = script.clear_avatar_7b0;
    avatar_type_selects_ = script.avatar_type_select_6c4;
    avatar_socket_types_ = script.avatar_emblems_6d0;
    avatar_function_mask_ = script.value_6dc;
    growth_repair_cost_ = script.values_17c[0];
    item_group_name_ = script.item.value_104;
    script_flag_7c_ = script.item.value_108;
    epic_routing_item_ = script.value_7c0;
    item_icon_name_ = script.item.icon;
    guild_power_war_point_ = script.item.values_c8[1];
    user_power_war_point_ = script.item.values_c8[2];
    impossible_upgrade_ = script.impossible_upgrade_6f8;
    impossible_amplify_ = script.impossible_amplify_6f9;
    impossible_disjoint_ = script.impossible_disjoint_6fa;
    impossible_gift_ = script.item.value_d4;
    impossible_charac_cargo_ = script.item.value_de;
    possible_kiri_protection_ = script.item.value_dd;
    period_after_unsealing_ = script.value_6fc;
    special_monster_drop_ = script.item.special_monster_drop;
    script.item.special_monster_drop.clear();
    emancipate_ = script.item.value_112;
    emancipate_materials_ = script.pairs_7dc;
    emancipate_results_ = script.pairs_7e8;
    enchant_system_data_ = script.enchant_data_7d0;

    usable_equipment_type_ = 0;
    if (IsAvatarItem()) {
        if (grade == 3 && script.value_79c == 3) {
            usable_equipment_type_ = 6;
        }
        setAvatarOptionSize(CountValidAvatarAbilityOptions(
            script.parameter_1c4.avatar_select_abilities_264));
    } else if (GetItemType() == oldsrv::config::kEquipmentTypeCreature) {
        if (script.item.values_08[2] == 2) usable_equipment_type_ = 10;
    } else {
        switch (script.item.values_08[2]) {
            case 0: usable_equipment_type_ = 7; break;
            case 1: usable_equipment_type_ = 8; break;
            case 2:
                usable_equipment_type_ = script.item.values_c8[0] == 5 ? 2 :
                    (script.item.values_c8[0] == 30 ? 1 : 9);
                break;
            case 3: usable_equipment_type_ = 3; break;
            case 4: usable_equipment_type_ = 5; break;
            case 5: usable_equipment_type_ = 4; break;
            default: break;
        }
    }
    routing_item_ = script.item.value_113;
    priority_jobs_ = script.item.special_drop_items;
    quest_item_drop_bonus_ = script.value_814;
    usable_max_level_ = script.values_17c[1];
    enabled_worlds_ = script.item.usable_worlds;
    usable_pvp_rank_ = script.item.values_60[2];
    default_avatar_period_ = script.value_6e4;
    random_option_ = script.value_88c;
    random_option_grade_ = static_cast<int8_t>(script.value_88d);
    expert_job_material_variation_ = script.item.expert_job.material_variation;
    expert_job_compound_rate_variation_ = script.item.expert_job.compound_rate;
    expert_job_usable_ = script.item.expert_job.usable;
    expert_job_result_variation_ = script.item.expert_job.result_variation;
    expert_job_disjoint_big_win_rate_ =
        script.item.expert_job.disjoint_big_win_rate;
    expert_job_disjoint_result_variation_ =
        script.item.expert_job.disjoint_result_variation;
    expert_job_additional_exp_ = script.item.expert_job.additional_exp;
    categories_.clear();
    for (std::set<int>::const_iterator category =
             script.item.item_categories.begin();
         category != script.item.item_categories.end(); ++category) {
        categories_.insert(
            static_cast<STItemScript::ENUM_ITEM_CATEGORY>(*category));
    }
    upgrade_cost_discount_ = script.parameter_1c4.values_444[0].real;
    upgrade_probability_increase_ =
        script.parameter_1c4.values_444[1].integer;
    script_value_1d8_ = script.parameter_1c4.values_444[2].integer;
    aura_avatar_option_type_ = script.value_884;
    aura_avatar_option_value_ = script.value_888;
    wp_bonus_point_ = script.wp_bonus_820;
    exp_bonus_point_ = script.exp_bonus_828;
    avatar_ability_variations_ =
        script.parameter_1c4.avatar_select_abilities_264;
    amplify_pollution_item_ = script.value_894 != 1;
    upgrade_level_limits_ = script.upgradable_levels_700;
    avatar_color_variations_[0] = script.value_88e;
    avatar_color_variations_[1] = script.value_88f;
    growth_type_ = script.value_6a0;
    growth_begin_level_ = script.parameter_1c4.values_000[10].integer;
    growth_end_level_ = script.parameter_1c4.values_000[11].integer;
    growth_begin_grade_ = script.parameter_1c4.values_280[88].integer;
    growth_end_grade_ = script.parameter_1c4.values_280[89].integer;
    growth_begin_repair_cost_ = script.parameter_1c4.values_280[98].integer;
    growth_end_repair_cost_ = script.parameter_1c4.values_280[99].integer;
    ban_redeem_item_ = script.item.value_dc;
    parent_booster_item_id_ = 0;
    rental_service_type_ = script.rental_service_type;
    full_avatar_flag_ = script.full_avatar_flag != 0 ? 1u : 0u;
    skin_emblem_socket_enabled_ =
        script.skin_emblem_socket_enabled != 0 ? 1u : 0u;
    reserved_242_[0] = 0;
    reserved_242_[1] = 0;
    colosseum_disjoint_add_rate_ =
        script.colosseum_disjoint_info.add_rate;
    colosseum_disjoint_reward_items_ =
        script.colosseum_disjoint_info.reward_items;
    required_job_skills_ = script.required_job_skills;
    pvp_revision_grade_ = script.pvp_revision_grade;
    special_equipment_type_ = script.special_equipment_type;
    extended_equipment_type_ = script.extended_equipment_type;
    emancipate_type_ = script.emancipate_type;
    for (int index = 0; index < 0x18; ++index) {
        reserved_impossible_equip_module_27c_[index] = 0;
    }
    physical_back_attack_critical_hit_ =
        script.physical_back_attack_critical_hit;
    exp_advantage_ = script.exp_advantage;
    upgrade_exclusive_materials_ = script.upgrade_exclusive_materials;
    preload_appendages_ = script.preload_appendages;
    name_tag_bar_height_rate_ = script.name_tag_bar_height_rate;
    name_tag_bar_alpha_ = script.name_tag_bar_alpha;
    for (int index = 0; index < 3; ++index) {
        name_tag_bar_offset_[index] = script.name_tag_bar_offset[index];
        name_tag_offset_[index] = script.name_tag_offset[index];
        name_tag_image_frames_[index] = script.name_tag_image_frames[index];
    }
    name_tag_image_ = script.name_tag_image;
    creature_food_consume_rate_ = script.creature_food_consume_rate;
    title_expiry_date_ = script.title_expiry_date;
    icon_animation_ = script.icon_animation;
    icon_animation_index_ = script.icon_animation_index;
    usable_creature_indexes_ = script.usable_creature_indexes;
    usable_creature_names_ = script.usable_creature_names;
    creature_costume_base_visible_ = script.creature_costume_base_visible;
    creature_costume_random_motions_ =
        script.creature_costume_random_motions;
    creature_costume_additional_animations_ =
        script.creature_costume_additional_animations;
    zodiac_type_ = script.zodiac_type;
    charm_decrease_rate_ = script.charm_decrease_rate;
    heraldry_item_ = script.heraldry_item;
    creature_costume_enabled_ = script.creature_costume_enabled;
    custom_upgrade_type_ = script.custom_upgrade_type;
    usable_expired_item_ = script.usable_expired_item != 0 ? 1u : 0u;
    reserved_345_[0] = 0;
    reserved_345_[1] = 0;
    reserved_345_[2] = 0;
    bool has_expand_path = false;
    for (std::map<ENUM_CHARACTERJOB, EquipmentAniInfoScript>::const_iterator it =
             script.animation_infos_644.begin();
         it != script.animation_infos_644.end(); ++it) {
        if (!it->second.unknown_string_4C.empty()) {
            has_expand_path = true;
            break;
        }
    }
    cargo_transport::RegisterEquipmentGrowthPrototype(
        item_index,
        script.equipment_growth_type,
        script.equipment_growth_stage,
        has_expand_path);
    equipment_growth::RegisterPrototype(
        item_index,
        script.equipment_growth_type,
        script.equipment_growth_stage);
    compound_creature::RegisterEquipmentPrototype(
        item_index, script.value_830 != 0);
    return this;
}

int CEquipItem::GetColosseumDisjointAddRate() const {
    return colosseum_disjoint_add_rate_;
}

const std::vector<std::pair<int, int> >&
CEquipItem::GetColosseumDisjointRewardItems() const {
    return colosseum_disjoint_reward_items_;
}

int CEquipItem::GetRequiredSkillForJob(int charac_job) const {
    const std::map<int, int>::const_iterator found =
        required_job_skills_.find(charac_job);
    if (found == required_job_skills_.end()) {
        return -1;
    }
    return found->second;
}

// CLIENT_EA: 0x00FF57E0
// CLIENT_NAME: CEquipItem_GetUsableExpiredItemFlag
int CEquipItem::GetUsableExpiredItemFlag() const {
    return usable_expired_item_;
}

int CEquipItem::GetPvpRevisionGrade() const {
    return pvp_revision_grade_;
}

int CEquipItem::GetSpecialEquipmentType() const {
    return special_equipment_type_;
}

const std::string& CEquipItem::GetExtendedEquipmentType() const {
    return extended_equipment_type_;
}

int CEquipItem::GetEmancipateType() const {
    return emancipate_type_;
}

float CEquipItem::GetPhysicalBackAttackCriticalHit() const {
    return physical_back_attack_critical_hit_;
}

int CEquipItem::GetExpAdvantage() const {
    return exp_advantage_;
}

bool CEquipItem::HasUpgradeExclusiveMaterial(int item_index) const {
    return std::find(upgrade_exclusive_materials_.begin(),
                     upgrade_exclusive_materials_.end(), item_index) !=
           upgrade_exclusive_materials_.end();
}

bool CEquipItem::IsPreloadAppendage(int appendage_id) const {
    return preload_appendages_.find(appendage_id) !=
           preload_appendages_.end();
}

int CEquipItem::GetNameTagBarHeightRate() const {
    return name_tag_bar_height_rate_;
}

int CEquipItem::GetNameTagBarAlpha() const { return name_tag_bar_alpha_; }

const int32_t* CEquipItem::GetNameTagBarOffset() const {
    return name_tag_bar_offset_;
}

const int32_t* CEquipItem::GetNameTagOffset() const {
    return name_tag_offset_;
}

const std::string& CEquipItem::GetNameTagImage() const {
    return name_tag_image_;
}

const int32_t* CEquipItem::GetNameTagImageFrames() const {
    return name_tag_image_frames_;
}

int CEquipItem::GetCreatureFoodConsumeRate() const {
    return creature_food_consume_rate_;
}

int CEquipItem::GetTitleExpiryDate() const { return title_expiry_date_; }

const std::string& CEquipItem::GetIconAnimation() const {
    return icon_animation_;
}

int CEquipItem::GetIconAnimationIndex() const {
    return icon_animation_index_;
}

const std::vector<int>& CEquipItem::GetUsableCreatureIndexes() const {
    return usable_creature_indexes_;
}

const std::vector<std::string>& CEquipItem::GetUsableCreatureNames() const {
    return usable_creature_names_;
}

int CEquipItem::GetCreatureCostumeBaseVisible() const {
    return creature_costume_base_visible_;
}

const std::vector<std::string>&
CEquipItem::GetCreatureCostumeRandomMotions() const {
    return creature_costume_random_motions_;
}

const std::vector<std::pair<int, std::string> >&
CEquipItem::GetCreatureCostumeAdditionalAnimations() const {
    return creature_costume_additional_animations_;
}

int CEquipItem::GetZodiacType() const { return zodiac_type_; }

int CEquipItem::GetCharmDecreaseRate() const {
    return charm_decrease_rate_;
}

bool CEquipItem::IsHeraldryItem() const { return heraldry_item_ != 0; }

bool CEquipItem::HasCreatureCostume() const {
    return creature_costume_enabled_ != 0;
}

int CEquipItem::GetCustomUpgradeType() const {
    return custom_upgrade_type_;
}

// The target PVF uses valueless [full avatar] only on skin avatars; the
// minimum USERINFO reader consumes the equipped Equipment.lst item ID.
bool CEquipItem::IsFullAvatar() const {
    return full_avatar_flag_ != 0;
}

bool CEquipItem::HasSkinEmblemSocket() const {
    return skin_emblem_socket_enabled_ != 0;
}

// IDA_EA: 0x851098A
// IDA_NAME: _ZNK10CEquipItem9make_itemER10Inven_Item
int CEquipItem::make_item(Inven_Item& item) const {
    if (IsAvatarItem()) {
        item.item_category_ = 8;
    } else {
        item.item_category_ = 1;
    }

    const int item_type = GetItemType();
    if (item_type == oldsrv::config::kEquipmentTypeCreature) {
        item.item_category_ = 5;
    } else if (item_type >= oldsrv::config::kEquipmentTypeArtifactRed &&
               item_type <= oldsrv::config::kEquipmentTypeArtifactGreen) {
        item.item_category_ = 6;
    }

    item.set_add_info(static_cast<int>(get_rand_int(0)));
    item.ResetItemAttr();
    item.avatar_select_ = static_cast<uint16_t>(maximum_endurance_);

    if (item.item_category_ == 8 && default_avatar_period_ > 0 &&
        default_avatar_period_ <
            static_cast<int>(avatar_type_selects_.size())) {
        item.avatar_select_ = static_cast<uint16_t>(default_avatar_period_);
    }

    if (attach_type_ == 3) item.seal_or_state_ = 1;
    if (PeriodAfterUnsealing() == 0) {
        int expiration_date = 0;
        if (getUsablePeriod()) {
            expiration_date = GlobalData::s_systemTime_.getCurSec() +
                              86400 * getUsablePeriod();
        } else if (getExpirationDate()) {
            expiration_date = getExpirationDate();
        }
        if (expiration_date != 0 &&
            item_type != oldsrv::config::kEquipmentTypeWeaponAvatar) {
            item.avatar_select_ = static_cast<uint16_t>(
                (expiration_date - 1151683200) / 86400);
        }
    }

    item.extend_info_ = 0;
    item.globally_unique_id_.reset();
    const unsigned int unique_id_item_type =
        static_cast<unsigned int>(GetItemType());
    if (oldsrv::config::IsEquipmentTypeInVocabulary(
            static_cast<int>(unique_id_item_type)) &&
        ((1u << unique_id_item_type) & 0x03BFFC00u) != 0u) {
        g_ItemGloballyUniqueIdentifierGenerator.generate(
            &item.globally_unique_id_,
            At<int>(G_CEnvironment(), 408u));
    }
    equipment_growth::PrototypeIdentity growth_identity;
    if (equipment_growth::FindPrototype(get_index(), &growth_identity) &&
        (!item_growth_state::IsValidGuid(&item.globally_unique_id_) ||
         !item_growth_state::InstallInitial(item.globally_unique_id_))) {
        // A growth item must never become visible without a unique durable
        // state identity.  The caller treats a zero result as construction
        // failure; no zero-state packet fallback is published.
        return 0;
    }
    return static_cast<int>(reinterpret_cast<uintptr_t>(
        item.amplify_option_.reset()));
}

// IDA_EA: 0x85141A8
// IDA_NAME: _ZN14StatChangeInfoC2Ev
// DEMANGLED: StatChangeInfo::StatChangeInfo(void)
StatChangeInfo::StatChangeInfo()
    : duration_ms(0), duration_tag(0), timer_enabled(0) {}

// IDA_EA: 0x8515762
// IDA_NAME: _ZN14CStackableItemC2Ev
// DEMANGLED: CStackableItem::CStackableItem(void)
CStackableItem::CStackableItem() {
    vtable_ = &kCStackableItemVTable;
    daily_purchase_limit_ = 0;
    daily_purchase_scope_ =
        STACKABLE_DAILY_PURCHASE_SCOPE_UNCONFIGURED;
    usable_expired_item_ = 0;
    hardcore_mode_enabled_ = 1;
    reserved_45a_45b_[0] = 0;
    reserved_45a_45b_[1] = 0;
    total_usable_count_ = -1;
    equipment_effect_id_ = 0;
    coupon_category_ = 0;
    upgrade_success_bonus_100000_ = 0;
    apc_legacy_candidates_.clear();
    client_unmapped_action_name_.clear();
    metadata_.clear();
}

// IDA_EA: 0x85146B4
// IDA_NAME: _ZN14CStackableItemD2Ev
// DEMANGLED: CStackableItem::~CStackableItem()
CStackableItem::~CStackableItem() {
    vtable_ = &kCStackableItemVTable;
}

extern "C" void CStackableItemDeletingDtor(CStackableItem* item) {
    item->~CStackableItem();
    ::operator delete(item);
}

// IDA_EA: 0x850EBFC
// IDA_NAME: _ZN14CStackableItem14get_lotto_itemEPc
// DEMANGLED: CStackableItem::get_lotto_item(char *)
Inven_Item* CStackableItem::get_lotto_item(char* output) {
    Inven_Item* const result = reinterpret_cast<Inven_Item*>(output);
    LotteryInfo& lottery_info = lottery_info_;
    const bool relative_weight_table =
        ((item_type_ == 6 &&
          cn_legacy_lottery::IsVerifiedPairCapsule(item_index)) ||
         item_type_ == 13) &&
        lottery_info.second_dword == 0u;
    unsigned long probability_limit = 100000u;
    if (relative_weight_table) {
        probability_limit = 0u;
        for (std::vector<std::pair<int, int> >::const_iterator item =
                 lottery_info.pair_values.begin();
             item != lottery_info.pair_values.end();
             ++item) {
            if (item->second < 0 ||
                static_cast<unsigned long>(item->second) >
                    std::numeric_limits<unsigned long>::max() -
                        probability_limit) {
                result->item_id_ = 0;
                result->set_add_info(0);
                return result;
            }
            probability_limit += static_cast<unsigned long>(item->second);
        }
        if (probability_limit == 0u) {
            result->item_id_ = 0;
            result->set_add_info(0);
            return result;
        }
        --probability_limit;
    }
    const unsigned long random_value =
        limit_cube_random_->randInt(probability_limit);

    int selected_item = -1;
    int selected_count = 1;
    unsigned long cumulative_probability = 0u;
    std::vector<int>::const_iterator count = lottery_info.int_values.begin();
    for (std::vector<std::pair<int, int> >::const_iterator item =
             lottery_info.pair_values.begin();
         item != lottery_info.pair_values.end();
         ++item, ++count) {
        cumulative_probability += static_cast<unsigned long>(item->second);
        if (cumulative_probability > random_value) {
            selected_item = item->first;
            selected_count = *count;
            break;
        }
    }

    // The original tests the item id before the count.  This preserves the
    // zero-id/count case as well as its ordinary default-item fallback.
    lottery_diagnostics::ObserveRoll(
        static_cast<uint32_t>(item_index),
        static_cast<unsigned>(lottery_info.pair_values.size()),
        lottery_info.first_dword, lottery_info.second_dword,
        probability_limit, random_value, relative_weight_table,
        selected_item, selected_count);
    if (selected_item != 0 || selected_count <= 0) {
        if (selected_item == -1) {
            selected_item = static_cast<int>(lottery_info.first_dword);
            selected_count = static_cast<int>(lottery_info.second_dword);
        }
        if (selected_item != 0) {
            result->item_id_ = selected_item;
            G_CDataManager()->get_item_list()->create_item(
                static_cast<ENUM_ITEM_CREATE_TYPE>(2), *result,
                selected_count);
            return result;
        }
    }

    result->item_id_ = 0;
    result->set_add_info(selected_count);
    return result;
}

// IDA_EA: 0x850EDDA
// IDA_NAME: _ZN14CStackableItem25get_multibox_lottery_itemEPSt6vectorISt4pairI10Inven_ItembESaIS3_EE
// DEMANGLED: CStackableItem::get_multibox_lottery_item(std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> *)
void CStackableItem::get_multibox_lottery_item(
    std::vector<std::pair<Inven_Item, bool> >* output) {
    if (!output) return;

    MultiBoxLotteryInfo& lottery_info = multibox_lottery_info_;
    for (std::vector<MultiBoxLotteryInfo::LotteryUnit>::const_iterator unit =
             lottery_info.lottery_units.begin();
         unit != lottery_info.lottery_units.end(); ++unit) {
        // The old body copies every unit before walking its two parallel
        // tables.  Keep that value lifetime so the source vectors cannot be
        // affected by any allocation performed while rewards are appended.
        const MultiBoxLotteryInfo::LotteryUnit current_unit(*unit);
        for (uint32_t index = 0u; index < current_unit.first_dword; ++index) {
            const int random_value = static_cast<int>(get_rand_int(1000000));
            int cumulative_probability = 0;
            int selected_item = 0;
            int selected_count = 0;
            bool selected_flag = false;

            std::vector<std::pair<int, int> >::const_iterator second =
                current_unit.second_pairs.begin();
            for (std::vector<std::pair<int, int> >::const_iterator first =
                     current_unit.first_pairs.begin();
                 first != current_unit.first_pairs.end(); ++first, ++second) {
                cumulative_probability += first->second;
                if (cumulative_probability > random_value) {
                    selected_item = first->first;
                    selected_count = second->first;
                    selected_flag = second->second != 0;
                    break;
                }
            }

            if (selected_item == 0) {
                selected_item = static_cast<int>(current_unit.second_dword);
                selected_count = static_cast<int>(current_unit.third_dword);
                selected_flag = current_unit.flag != 0;
            }

            Inven_Item reward;
            reward.item_id_ = selected_item;
            G_CDataManager()->get_item_list()->create_item(
                static_cast<ENUM_ITEM_CREATE_TYPE>(2), reward, selected_count);
            output->push_back(std::make_pair(reward, selected_flag));
        }
    }
}

// IDA_EA: 0x850F136
// IDA_NAME: _ZN14CStackableItem25get_multibox_default_itemEPSt6vectorISt4pairI10Inven_ItembESaIS3_EE
// DEMANGLED: CStackableItem::get_multibox_default_item(std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> *)
void CStackableItem::get_multibox_default_item(
    std::vector<std::pair<Inven_Item, bool> >* output) {
    if (!output) return;

    MultiBoxLotteryInfo::stDefaultItemInfo& default_info =
        multibox_lottery_info_.default_item_info;
    for (uint32_t index = 0u; index < default_info.first_dword; ++index) {
        const int random_value = static_cast<int>(get_rand_int(1000000));
        int cumulative_probability = 0;
        int selected_item = 0;
        int selected_count = 0;
        bool selected_flag = false;

        for (std::vector<MultiBoxLotteryInfo::stDefaultItem>::const_iterator
                 item = default_info.default_items.begin();
             item != default_info.default_items.end(); ++item) {
            cumulative_probability += static_cast<int>(item->third_dword);
            if (cumulative_probability > random_value) {
                selected_item = static_cast<int>(item->first_dword);
                selected_count = static_cast<int>(item->second_dword);
                selected_flag = item->flag != 0;
                break;
            }
        }

        if (selected_item == 0) {
            selected_item = static_cast<int>(default_info.second_dword);
            selected_count = static_cast<int>(default_info.third_dword);
            selected_flag = default_info.flag != 0;
        }

        Inven_Item reward;
        reward.item_id_ = selected_item;
        G_CDataManager()->get_item_list()->create_item(
            static_cast<ENUM_ITEM_CREATE_TYPE>(2), reward, selected_count);
        output->push_back(std::make_pair(reward, selected_flag));
    }
}

// IDA_EA: 0x850F38A
// IDA_NAME: _ZN14CStackableItem30get_multibox_default_item_aradEPSt6vectorISt4pairI10Inven_ItembESaIS3_EE
// DEMANGLED: CStackableItem::get_multibox_default_item_arad(std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> *)
void CStackableItem::get_multibox_default_item_arad(
    std::vector<std::pair<Inven_Item, bool> >* output) {
    if (!output) return;

    const MultiBoxLotteryInfo::LotteryDefaultArad default_item_list_arad[] = {
        MultiBoxLotteryInfo::LotteryDefaultArad(0x28BE16u, 10u, 0xC350u),
        MultiBoxLotteryInfo::LotteryDefaultArad(0x28BE16u, 50u, 0x61A8u),
        MultiBoxLotteryInfo::LotteryDefaultArad(0x28BE16u, 100u, 0x1388u),
        MultiBoxLotteryInfo::LotteryDefaultArad(0x28D150u, 1u, 0x2710u),
    };

    int selected_item = 0;
    int selected_count = 0;
    const int random_value = static_cast<int>(get_rand_int(100000));
    int cumulative_probability = 0;
    for (std::size_t i = 0;
         i < sizeof(default_item_list_arad) /
                 sizeof(default_item_list_arad[0]);
         ++i) {
        cumulative_probability +=
            static_cast<int>(default_item_list_arad[i].rate);
        if (cumulative_probability >= random_value) {
            selected_item =
                static_cast<int>(default_item_list_arad[i].item_id);
            selected_count =
                static_cast<int>(default_item_list_arad[i].count);
            break;
        }
    }

    Inven_Item reward;
    reward.item_id_ = selected_item;
    G_CDataManager()->get_item_list()->create_item(
        static_cast<ENUM_ITEM_CREATE_TYPE>(2), reward, selected_count);
    output->push_back(std::make_pair(reward, false));
}

// IDA_EA: 0x850D81E
// IDA_NAME: _ZN14CStackableItem8set_itemER17STStackableScript
// DEMANGLED: CStackableItem::set_item(STStackableScript &)
int CStackableItem::set_item(STStackableScript& script) {
    const unsigned long seed = static_cast<unsigned long>(
        script.item.index + static_cast<int>(::time(0)));
    limit_cube_random_ = new CMTRand(seed);

    item_index = script.item.index;
    grade = script.item.grade;
    price = script.item.values_08[3];
    cash_price = script.item.values_08[4];
    medal_price = script.item.values_08[5];
    sell_price_ = script.item.value_24;
    rarity_ = script.item.values_08[2];
    packagable_ = script.item.value_100;
    if (script.item.value_30 != 0u) {
        G_CDataManager()->set_AuctionRegFreeCeraItem(
            static_cast<unsigned int>(item_index));
    }

    char converted_name[500];
    ::memset(converted_name, 0, sizeof(converted_name));
    const std::string& script_name = script.item.strings_b0[0];
    ::strcpy(converted_name, script_name.c_str());
    CodePage::script2Database(
        const_cast<char*>(script_name.c_str()), converted_name);
    item_name_ = converted_name;

    usable_period_ = script.item.values_f8[0];
    expiration_date_ = script.item.values_f8[1];
    finish_point_price_ = script.item.values_08[6];
    advance_altar_need_gage_ = script.values_4f0[0];
    script_value_2d0_ = script.value_190;
    script_value_pair_.first = script.item.value_28;
    script_value_pair_.second = script.item.value_2c;
    generation_rate_ = script.item.values_08[1];
    attach_type_ = script.item.values_08[0];
    item_type_ = script.value_1e4;
    monster_card_id_ = script.value_3d0;
    monster_card_ids_ = script.monster_card_ids;
    equipment_effect_id_ =
        item_type_ == STACKABLE_SERVER_ITEM_TYPE_EQUIPMENT_EFFECT &&
                script.item.int_data.size() == 1u
            ? script.item.int_data[0]
            : 0;
    coupon_category_ =
        item_type_ == STACKABLE_SERVER_ITEM_TYPE_COUPON
            ? script.coupon_category
            : 0;

    switch (item_type_) {
        case 3:
            createRecipeInfo(&recipe_info_, &script.item.int_data, 0);
            recipe_info_.pairs_28 = script.pairs_3c4;
            recipe_info_.additionalInfo(script);
            break;
        case 6: {
            const bool nkpi = IsNkpiScriptPack();
            // The CN12 item's pair grammar is a content contract, not a
            // property of the PVF transport/container. Converted E1 data must
            // not silently fall back to the older fallback-id grammar.
            const bool capsule_adapter =
                cn_legacy_lottery::IsVerifiedPairCapsule(script.item.index) &&
                (script.item.int_data.size() & 1u) == 0u;
            bool valid = true;
            if (capsule_adapter) {
                valid = cn_legacy_lottery::BuildPairTable(
                    &lottery_info_, script.item.int_data);
            } else {
                // Preserve the odd fallback-id + (id, weight) grammar and
                // the shared helper's world/disjoint users unchanged.
                createLotteryInfo(&lottery_info_, &script.item.int_data);
            }
            if (script.item.index == cn_legacy_lottery::kVerifiedCapsuleItemId)
                lottery_diagnostics::Record7036Load(
                    nkpi, static_cast<unsigned>(script.item.int_data.size()),
                    static_cast<unsigned>(lottery_info_.pair_values.size()),
                    lottery_info_.first_dword, lottery_info_.second_dword,
                    capsule_adapter, valid);
            if (!valid) return 0;
            break;
        }
        case 7:
            // Target-client enum 8 accepts `[stackable]` as the action-only
            // spelling of `[stackable legacy]`.  Its unique registered owner
            // carries action 107 and no lottery table; do not fabricate the
            // fallback/weight rows required by ordinary type-7 lotteries.
            if (script.item.strings_b0[4] == "[stackable]") {
                if (script.item.values_a8[0] != 1 ||
                    script.value_1ec != 107 ||
                    !script.item.int_data.empty()) {
                    return 0;
                }
                break;
            }
            if (!CreateStackableLotteryInfo(
                    &lottery_info_, script.item.int_data, false)) {
                return 0;
            }
            break;
        case 13:
            if (!CreateStackableLotteryInfo(
                    &lottery_info_, script.item.int_data, true)) {
                return 0;
            }
            break;
        case 26: {
            const StackableRandomBoxMetadata* random_box_metadata = 0;
            if (script.metadata.random_box.configured) {
                if (script.item.strings_b0[4] !=
                    "[random upgradable legacy]") {
                    return 0;
                }
                random_box_metadata = &script.metadata.random_box;
            }
            if (script.metadata.goblin_random_box.configured) {
                if (random_box_metadata ||
                    script.item.strings_b0[4] !=
                        "[random goblin upgradable legacy]") {
                    return 0;
                }
                random_box_metadata = &script.metadata.goblin_random_box;
            }
            if (script.metadata.samsung_random_box.configured) {
                if (random_box_metadata ||
                    script.item.strings_b0[4] !=
                        "[random ss upgradable legacy]") {
                    return 0;
                }
                random_box_metadata = &script.metadata.samsung_random_box;
            }

            if (random_box_metadata) {
                if (!CreateStackableMultiBoxLotteryInfoFromRandomBoxMetadata(
                        &multibox_lottery_info_, item_index,
                        *random_box_metadata)) {
                    return 0;
                }
            } else if (!CreateStackableMultiBoxLotteryInfo(
                           &multibox_lottery_info_, item_index,
                           script.values_248, script.values_254,
                           script.values_260)) {
                return 0;
            }
            break;
        }
        case 27:
            if (!CreateStackableMultiBoxLotteryInfo(
                    &multibox_lottery_info_, item_index, script.values_248,
                    script.values_254, script.values_260)) {
                return 0;
            }
            break;
        case 14:
        case 38:
            package_data_ = script.package_data_26c;
            package_selection_data_ = script.package_data_278;
            if (!script.package_data_2a8.empty()) {
                alternate_package_data_ = script.package_data_2a8;
                script.package_data_2a8.clear();
            }
            break;
        case 15:
        case 16:
            booster_data_ = script.booster_284;
            break;
        case 17:
            booster_data_ = script.booster_284;
            item_type_ = 16;
            break;
        case 34:
            booster_data_ = script.booster_284;
            booster_select_info_ = script.booster_select_420;
            break;
        case 23:
            if (CreateGlobalEffectInfo(
                    &global_effect_data_, script.item.int_data) != 1) {
                return 0;
            }
            break;
        case 29:
            limit_cube_info_ = script.limit_cube_3d8;
            break;
        default:
            break;
    }

    std::copy(script.item.usable_job_flags,
              script.item.usable_job_flags +
                  oldsrv::config::kCharacterJobCount,
              usable_job_flags_);
    usable_level_ = script.item.values_60[0];
    script_value_50_ = script.item.values_60[1];
    stackable_ = 1;
    stackable_limit_ = script.value_368;
    sub_type_ = script.value_1e8;
    usable_equipment_types_.clear();
    if (item_type_ == 2 && sub_type_ == 1) {
        const std::vector<std::string>& type_names = script.item.string_data;
        for (size_t index = 1u; index < type_names.size(); ++index) {
            std::string type_name = type_names[index];
            const int type = GetEquipmentTypeStringToEnum(type_name);
            if (type != oldsrv::config::kEquipmentTypeInvalid) {
                usable_equipment_types_.push_back(type);
            }
        }
    }
    if (script.metadata.usable_equipment_types_configured != 0) {
        // The explicit DNF12 `[usable equip type]` owner supersedes the
        // legacy item-type/subtype string_data projection, including an
        // explicitly empty/all-unknown block.  Omitted fields retain the
        // official legacy path above.
        usable_equipment_types_ =
            script.metadata.usable_equipment_types;
    }
    continuous_item_state_.cool_time_ms = script.item.values_60[3];
    continuous_item_state_.cool_time_group = script.values_1ac[3];
    continuous_item_state_.cool_time_maintenance =
        script.continuous_option_1bd;
    continuous_item_state_.stat_change.duration_ms =
        script.stat_changes_350.value_0c;
    continuous_item_state_.stat_change.duration_tag =
        script.stat_changes_350.enabled;
    continuous_item_state_.stat_change.timer_enabled = script.value_1c3;
    continuous_item_state_.effect_maintenance =
        script.continuous_option_1c0;
    continuous_item_state_.exp_affect_enabled = script.exp_bonus_enabled_1c4;
    continuous_item_state_.exp_affect_ratio = script.exp_bonus_rate_1c8;
    continuous_item_state_.shared_effect_item = script.value_1d4;
    jewel_target_socket_ = script.value_384;
    item_group_name_ = script.item.value_104;
    script_flag_7c_ = script.item.value_108;
    need_skill_ = -1;
    epic_routing_item_ = 0;
    guild_power_war_point_ = script.item.values_c8[1];
    user_power_war_point_ = script.item.values_c8[2];
    impossible_gift_ = script.item.value_d4;
    item_icon_name_ = script.item.icon;
    special_monster_drop_ = script.item.special_monster_drop;
    script.item.special_monster_drop.clear();
    emancipate_ = script.item.value_112;
    continuous_item_state_.emancipation_value = script.value_398;
    third_chronicle_enchant_map_ = script.enchant_map_3f8;
    third_chronicle_enchant_group_ = script.value_410;
    third_chronicle_enchant_rates_[0] =
        static_cast<char>(script.value_411);
    third_chronicle_enchant_rates_[1] =
        static_cast<char>(script.value_412);
    reinforce_ticket_ = script.value_39a;
    reinforce_value_ = script.value_39c;
    reinforce_rate_ = script.value_39e;
    amplify_reinforce_ticket_ = script.value_39f;
    amplify_reinforce_value_ = static_cast<uint16_t>(script.value_3a0);
    amplify_reinforce_rate_ = script.values_3a4[0];
    has_usable_item_level_range_ = script.value_43c;
    if (has_usable_item_level_range_ != 0u) {
        usable_item_level_min_ = script.pair_440.first;
        usable_item_level_max_ = script.pair_440.second;
    }
    routing_item_ = script.item.value_113;
    priority_jobs_ = script.item.special_drop_items;
    quest_item_drop_bonus_ = 0;
    script_flag_d4_ = script.values_3d4[0];
    deletable_item_ = script.values_3d4[1];
    enabled_worlds_ = script.item.usable_worlds;
    usable_pvp_rank_ = script.item.values_60[2];
    up_skill_type_ = script.value_448;
    need_level_ = script.values_44c[0];
    expert_job_material_variation_ = script.item.expert_job.material_variation;
    expert_job_compound_rate_variation_ = script.item.expert_job.compound_rate;
    expert_job_usable_ = script.item.expert_job.usable;
    private_store_info_.expert_job_value_1 = script.values_44c[1];
    private_store_info_.expert_job_value_3 = script.values_44c[3];
    private_store_info_.shop_doll_item_index = script.values_44c[2];
    private_store_info_.expert_job_value_4 = script.values_44c[4];
    private_store_info_.expert_job_value_5 = script.values_44c[5];
    private_store_info_.expert_job_value_6 = script.values_44c[6];
    private_store_info_.expert_job_value_7 = script.values_44c[7];
    categories_.clear();
    for (std::set<int>::const_iterator category =
             script.item.item_categories.begin();
         category != script.item.item_categories.end(); ++category) {
        categories_.insert(
            static_cast<STItemScript::ENUM_ITEM_CATEGORY>(*category));
    }
    // STStackableScript::Clear uses -1 for an absent [lottery use cost].
    // Neither that sentinel nor explicit zero is a charge.  Keep other
    // negative values registered so the lottery owner rejects bad data.
    if (script.values_44c[11] != 0 && script.values_44c[11] != -1) {
        G_CDataManager()->set_lottery_use_cost(
            static_cast<unsigned int>(item_index),
            static_cast<unsigned int>(script.values_44c[11]));
    }
    lottery_gold_broadcast_minimum_ = script.value_47c;
    random_amplify_reinforce_ticket_ = script.values_3a4[1];
    amplify_reinforce_count_rates_ = script.map_3a8;
    arad_item_info_.values_00[0] = script.arad.value_00;
    arad_item_info_.values_00[1] = script.arad.value_04;
    arad_item_info_.string_08 = script.arad.value_08;
    arad_item_info_.string_0c = script.arad.value_0C;
    arad_item_info_.string_10 = script.arad.value_10;
    if (!script.rabbit_boxes_1a0.empty()) {
        arad_item_info_.rabbit_20.reserve(script.rabbit_boxes_1a0.size());
        std::copy(script.rabbit_boxes_1a0.begin(),
                  script.rabbit_boxes_1a0.end(),
                  std::back_inserter(arad_item_info_.rabbit_20));
    }
    if (!script.values_194.empty()) {
        arad_item_info_.values_14.reserve(script.values_194.size());
        std::copy(script.values_194.begin(), script.values_194.end(),
                  std::back_inserter(arad_item_info_.values_14));
    }
    evolution_creature_id_ = script.evolution_creature_id;
    summon_monster_enabled_ = script.summon_monster_318.enabled;
    avatar_option_change_type_ = script.avatar_option_change_480;
    usable_avatar_item_ids_ = script.set_484;
    prohibited_avatar_options_ = script.set_49c;
    avatar_option_change_item_ = script.value_4b4;
    stackable_action_type_ = script.value_1ec;
    action_values_ = script.values_1f0;
    usable_places_ = script.usable_places_1fc;
    usable_server_types_ = script.usable_server_types_218;
    // `[daily delete item]`: thirteen-job STStackableScript +0x209 ->
    // CStackableItem +0x3c9.  Keep this as a named ABI field for cleanup
    // path rather than carrying the old raw offset into its caller.
    daily_delete_item_ = script.daily_delete_item_;
    impossible_charac_cargo_ = script.item.value_de;
    increase_status_.type = script.value_224;
    increase_status_.values = script.values_228;
    dye_info_ = script.item.dye_info;
    random_option_unseal_ = script.value_4bc != 0;
    ban_redeem_item_ = script.item.value_dc;
    parent_booster_item_id_ = 0;
    script_value_3d4_ = script.values_44c[8];
    booster_data_mode_ = script.values_44c[9];
    if (booster_data_mode_ > 1) {
        booster_data_ = script.booster_284;
    }
    script_value_3d0_ = script.values_1ac[1];
    trade_limit_count_ = script.value_50c;
    bead_target_item_ids_ = script.set_510;
    limit_dungeon_ids_ = script.limit_dungeon_ids;
    add_socket_limited_avatar_ids_ =
        script.add_socket_limited_avatar_ids;
    resent_day_value_ = script.resent_day_value;
    cera_coupon_ = script.cera_coupon;
    exclusive_dungeon_tooltip_enabled_ =
        script.exclusive_dungeon_tooltip_enabled;
    reserved_42a_42b_[0] = 0;
    reserved_42a_42b_[1] = 0;
    exclusive_dungeon_ids_ = script.exclusive_dungeon_ids;
    avatar_booster_preview_item_ids_ =
        script.avatar_booster_preview_item_ids;
    daily_purchase_limit_ = script.daily_purchase_limit;
    daily_purchase_scope_ = script.daily_purchase_scope;
    usable_expired_item_ = script.usable_expired_item;
    hardcore_mode_enabled_ = script.hardcore_mode_enabled;
    reserved_45a_45b_[0] = 0;
    reserved_45a_45b_[1] = 0;
    total_usable_count_ = script.total_usable_count;
    monthly_item_metadata_ = script.monthly_item_metadata;
    metadata_ = script.metadata;
    upgrade_success_bonus_100000_ =
        script.upgrade_success_bonus_100000;
    apc_legacy_candidates_ = script.apc_legacy_candidates;
    client_unmapped_action_name_ =
        script.client_unmapped_action_name;
    if (item_type_ == STACKABLE_SERVER_ITEM_TYPE_AUTO_USE_SPECIAL_BUFF) {
        const appendage_stackable_buff::Script& buff_script =
            G_CDataManager()->get_appendage_stackable_buff_script();
        for (std::vector<int>::const_iterator index =
                 metadata_.appendage_stackable_buff_indexes.begin();
             index != metadata_.appendage_stackable_buff_indexes.end();
             ++index) {
            if (!buff_script.find(*index)) {
                return 0;
            }
        }
    }
    enchant_table_ = script.enchant_table;
    return 1;
}

// IDA_EA: 0x850F8B8
// IDA_NAME: _ZNK14CStackableItem9make_itemER10Inven_Item
int CStackableItem::make_item(Inven_Item& item) const {
    switch (GetItemType()) {
        case 1: item.item_category_ = 3; break;
        case 2: item.item_category_ = 10; break;
        case 8: item.item_category_ = 4; break;
        case 9:
        case 10: item.item_category_ = 7; break;
        case 20: item.item_category_ = 9; break;
        default: item.item_category_ = 2; break;
    }

    At<uint16_t>(&item, 11u) = 0;
    int expiration_date = 0;
    if (getUsablePeriod()) {
        expiration_date = GlobalData::s_systemTime_.getCurSec() +
                          86400 * getUsablePeriod();
    } else if (getExpirationDate()) {
        expiration_date = getExpirationDate();
    }
    if (expiration_date != 0) {
        At<uint16_t>(&item, 11u) = static_cast<uint16_t>(
            (expiration_date - 1151683200) / 86400);
    }

    item.ResetItemAttr();
    IntAt(&item, 13u) = 0;
    At<itemGloballyUniqueIdentifier_t>(&item, 21u).reset();
    At<stAmplifyOption_t>(&item, 17u).reset();
    if (GetAttachType() == 7) {
        item.SetTradeLimitCount(static_cast<uint8_t>(getTradeLimitCount()));
        return 1;
    }
    return 0;
}

// The corresponding df_game_r bodies are constant false.  They remain real
// prototype vtable entries instead of default/fallback callbacks.
int CStackableItem::IsEnchantalbe() const { return 0; }
int CStackableItem::IsAvatarItem() const { return 0; }
int CStackableItem::IsClearAvatar() const { return 0; }
bool CStackableItem::isEnableAvatarFunc(ENUM_AVATAR_FUNC_FILTER) const {
    return false;
}
