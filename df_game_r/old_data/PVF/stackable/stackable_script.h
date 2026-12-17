#ifndef OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "old_data/PVF/stackable/arad_st_stackable_script.h"
#include "old_data/PVF/equipment/datamanager/equipment_script.h"
#include "old_data/PVF/data/datamanager/script_file_list.h"
#include "old_data/PVF/stackable/stackable_script_types.h"
#include "old_data/PVF/stackable/stackable_enchant_table.h"
#include "common/types/stackable_value_types.h"

namespace StackableAction {
enum UsablePlace : int {
    USABLE_PLACE_NONE = 0,
};

enum UsableServerType : int {
    USABLE_SERVER_TYPE_NONE = 0,
};
}  // namespace StackableAction

// IDA unit: 12_pvf_datamanager_scripts/STStackableScript.
struct STStackableScript {
    STStackableScript();
    STStackableScript(STStackableScript& other);
    ~STStackableScript();
    STStackableScript& operator=(const STStackableScript& other);
    STStackableScript* Clear();

    // IDA data 0x94FAC20 / _ZN17STStackableScript11priceTable_E.
    // This is static storage, so it is not part of the script object.  The
    // numeric member suffixes below are the physical offsets in the direct
    // thirteen-job layout.
    static int priceTable_[3000];

    STItemScript item;
    Arad_STStackableScript arad;
    int32_t value_190;
    std::vector<int> values_194;
    std::vector<CRabbitBox> rabbit_boxes_1a0;
    int32_t values_1ac[4];
    uint8_t value_1bc;
    CountinuousItemOption continuous_option_1bd;
    CountinuousItemOption continuous_option_1c0;
    uint8_t value_1c3;
    uint8_t exp_bonus_enabled_1c4;
    uint8_t reserved_1c5[3];
    float exp_bonus_rate_1c8;
    uint8_t value_1cc;
    uint8_t reserved_1cd[3];
    float pc_exp_bonus_rate_1d0;
    uint8_t value_1d4;
    uint8_t reserved_1d5[3];
    int32_t value_1d8;
    std::string string_1dc;
    int32_t value_1e0;
    int32_t value_1e4;
    int32_t value_1e8;
    // [action type]; the target client maps [change creature] and
    // [change creature list] to 61.
    int32_t value_1ec;
    // Action payload values.  For action 61, values are ordered
    // (source_creature_item_id, destination_creature_item_id) pairs.
    std::vector<int> values_1f0;
    std::vector<StackableAction::UsablePlace> usable_places_1fc;
    // `[use action packet]` / `[daily delete item]` parser bytes.  Their
    // exact offsets are copied by CStackableItem::set_item.
    uint8_t use_action_packet_;  // thirteen-job ABI +0x208
    uint8_t daily_delete_item_;  // thirteen-job ABI +0x209
    uint8_t reserved_20a[2];
    std::vector<STPassiveObjectInStackable> passive_objects_20c;
    std::vector<StackableAction::UsableServerType> usable_server_types_218;
    int32_t value_224;
    std::vector<int> values_228;
    std::string strings_234[3];
    int32_t values_240[2];
    std::vector<std::vector<int> > values_248;
    std::vector<int> values_254;
    std::vector<int> values_260;
    std::vector<STStackablePackageData> package_data_26c;
    std::vector<std::vector<STStackablePackageData> > package_data_278;
    stStackableBooster_t booster_284;
    std::vector<STStackablePackageData> package_data_2a8;
    STRecovery recovery_2b4;
    STRecovery recovery_2c8;
    STStatusRecovery status_recovery_2dc;
    STStatusGenerate status_generate_2f0;
    STBuff buff_308;
    STSummonMonster summon_monster_318;
    STSummonApc summon_apc_334;
    int32_t value_34c;
    STStatChangeVector stat_changes_350;
    int32_t value_368;
    std::string string_36c;
    int32_t value_370;
    int32_t value_374;
    std::vector<std::pair<int, int> > pairs_378;
    uint16_t value_384;
    uint16_t reserved_386;
    int32_t value_388;
    uint8_t value_38c;
    uint8_t reserved_38d[3];
    int32_t value_390;
    int32_t value_394;
    uint16_t value_398;
    uint8_t value_39a;
    uint8_t reserved_39b;
    uint16_t value_39c;
    uint8_t value_39e;
    uint8_t value_39f;
    int32_t value_3a0;
    uint8_t values_3a4[2];
    uint8_t reserved_3a6[2];
    std::map<int, int> map_3a8;
    int32_t value_3c0;
    std::vector<std::pair<int, int> > pairs_3c4;
    int32_t value_3d0;
    uint8_t values_3d4[2];
    uint8_t reserved_3d6[2];
    stLimitCubeInfo limit_cube_3d8;
    std::map<STEnchantSystemMapKey, STEnchantSystemMapData> enchant_map_3f8;
    uint8_t value_410;
    uint8_t value_411;
    uint8_t value_412;
    uint8_t reserved_413;
    std::string string_414;
    uint8_t value_418;
    uint8_t reserved_419[3];
    // [evolution creature].  CStackableItem::set_item copies this into its
    // +0x364 evolution_creature_id_ member; CMD 324 verifies that it matches
    // the currently equipped creature before ItemEvolute is permitted.
    int32_t evolution_creature_id;
    BoosterSelectInfo booster_select_420;
    uint8_t value_43c;
    uint8_t reserved_43d[3];
    std::pair<int, int> pair_440;
    int32_t value_448;
    int32_t values_44c[12];
    int32_t value_47c;
    AvatarOptionChangeType avatar_option_change_480;
    uint8_t reserved_483;
    std::set<int> set_484;
    std::set<int> set_49c;
    uint8_t value_4b4;
    uint8_t reserved_4b5[3];
    std::string string_4b8;
    int32_t value_4bc;
    std::map<int, EquipmentParameterInfo*> module_parameters_4c0;
    std::set<int> set_4d8;
    int32_t values_4f0[4];
    std::vector<int> values_500;
    int32_t value_50c;
    std::set<int> set_510;
    // CLIENT_EA: ImportStackableScript_ParseLimitDungeonIds @ 0x0156D215.
    std::set<int> limit_dungeon_ids;
    // CLIENT_EA: ImportStackableScript_ParseAddSocketLimitedAvatarIds
    // @ 0x0156D47E.
    std::set<int> add_socket_limited_avatar_ids;
    // CLIENT_EA: ImportStackableScript_ReadResentDayValueClampedNonnegative
    // @ 0x0156EDAE.
    int32_t resent_day_value;
    // CLIENT_EA: ImportStackableScript_ReadCeraCouponFlag @ 0x0156EDDC.
    uint8_t cera_coupon;
    // CLIENT_EA: ImportStackableScript_ParseExclusiveDungeonTooltipAndIds
    // @ 0x0156EE2B.
    uint8_t exclusive_dungeon_tooltip_enabled;
    uint8_t reserved_55e[2];
    std::set<int> exclusive_dungeon_ids;
    // CLIENT_EA: ImportStackableScript_ParseAvatarBoosterPreviewItemIds
    // @ 0x0156EF4A.
    std::vector<int> avatar_booster_preview_item_ids;
    // CLIENT_EA: ImportStackableScript_ParseDailyPurchaseLimit @ 0x02051593.
    int32_t daily_purchase_limit;
    int32_t daily_purchase_scope;
    // CLIENT_EA: ImportStackableScript_MarkUsableExpiredItem @ 0x02051631.
    uint8_t usable_expired_item;
    // CLIENT_EA: ImportStackableScript_DisableInHardcoreMode @ 0x0205B622.
    // This is the positive runtime policy; the explicit PVF marker clears it.
    uint8_t hardcore_mode_enabled;
    uint8_t reserved_58e[2];
    // CLIENT_EA: ImportStackableScript_ParseTotalUsableCount @ 0x02056FB9.
    int32_t total_usable_count;
    // Server-only `[random]` child.  Stored independently so it cannot alter
    // the ordinary random-list reward table.
    std::vector<StackableMonthlyItemMetadata> monthly_item_metadata;
    StackableScriptMetadata metadata;
    // CLIENT_EA: ImportStackableScript [enchant table] handler @0x0205A901.
    // Modules 22/21 hold indexed normal/PvP parameter rows respectively.
    StackableEnchantTable enchant_table;
    // CLIENT_EA: ImportStackableScript_MonsterCardIds @0x0205B930.
    // Preserve order and duplicates because random enchant beads use repeated
    // card ids as weighted candidate slots.
    std::vector<int32_t> monster_card_ids;
    // CLIENT_EA: ImportStackableScript coupon branch stores the first
    // type-local i32 separately before the common stackable payload i32.
    int32_t coupon_category;
    // Named DNF12 type projections.  Keep the recovered 0x930-byte prefix
    // stable and append only the target-version ABI tail.
    int32_t upgrade_success_bonus_100000;
    std::vector<StackableApcLegacyCandidate> apc_legacy_candidates;
    // Registered PVF labels absent from the target client's complete action
    // mapper.  Preserve the producer spelling while retaining client enum 0.
    std::string client_unmapped_action_name;
};

static_assert(offsetof(STStackableScript, limit_dungeon_ids) == 0x528u,
              "STStackableScript thirteen-job prefix must end at +0x528");
static_assert(
    offsetof(STStackableScript, add_socket_limited_avatar_ids) == 0x540u &&
        offsetof(STStackableScript, resent_day_value) == 0x558u &&
        offsetof(STStackableScript, cera_coupon) == 0x55Cu &&
        offsetof(STStackableScript, exclusive_dungeon_tooltip_enabled) ==
            0x55Du &&
        offsetof(STStackableScript, exclusive_dungeon_ids) == 0x560u &&
        offsetof(STStackableScript, avatar_booster_preview_item_ids) ==
            0x578u &&
        offsetof(STStackableScript, daily_purchase_limit) == 0x584u &&
        offsetof(STStackableScript, daily_purchase_scope) == 0x588u &&
        offsetof(STStackableScript, usable_expired_item) == 0x58Cu &&
        offsetof(STStackableScript, hardcore_mode_enabled) == 0x58Du &&
        offsetof(STStackableScript, total_usable_count) == 0x590u &&
        offsetof(STStackableScript, monthly_item_metadata) == 0x594u &&
        offsetof(STStackableScript, metadata) == 0x5A0u &&
        offsetof(STStackableScript, enchant_table) == 0x908u &&
        offsetof(STStackableScript, monster_card_ids) == 0x920u &&
        offsetof(STStackableScript, coupon_category) == 0x92Cu &&
        offsetof(STStackableScript, upgrade_success_bonus_100000) == 0x930u &&
        offsetof(STStackableScript, apc_legacy_candidates) == 0x934u &&
        offsetof(STStackableScript, client_unmapped_action_name) == 0x940u &&
        sizeof(STStackableScript) == 0x944u,
    "STStackableScript thirteen-job extension layout drifted");
static_assert(offsetof(STStackableScript, use_action_packet_) == 0x208u &&
                  offsetof(STStackableScript, daily_delete_item_) == 0x209u,
              "STStackableScript daily-delete parser bytes must retain thirteen-job offsets");
static_assert(offsetof(STStackableScript, summon_apc_334) == 0x334u &&
                  offsetof(STStackableScript, value_34c) == 0x34Cu &&
                  offsetof(STStackableScript, value_410) == 0x410u &&
                  offsetof(STStackableScript, value_411) == 0x411u &&
                  offsetof(STStackableScript, value_412) == 0x412u &&
                  offsetof(STStackableScript, string_414) == 0x414u &&
                  offsetof(STStackableScript, value_418) == 0x418u &&
                  offsetof(STStackableScript, evolution_creature_id) == 0x41Cu &&
                  offsetof(STStackableScript, booster_select_420) == 0x420u &&
                  offsetof(STStackableScript, pair_440) == 0x440u &&
                  offsetof(STStackableScript, value_47c) == 0x47Cu &&
                  offsetof(STStackableScript, avatar_option_change_480) ==
                      0x480u,
              "STStackableScript corrected thirteen-job offsets must stay exact");

// IDA data 0x94FDB00 / 0x94FDC00; populated by InitStackableScript @0x89AE72E.
// The list storage is shared with the app runtime and has one definition.
extern char g_szStackableScriptBaseDirectory[256];
extern STScriptFileList g_stStackableScriptFileList;

// IDA_EA: 0x89AE72E.
// IDA_NAME: _Z19InitStackableScriptPKcS0_S0_
// DEMANGLED: InitStackableScript(char const*,char const*,char const*)
int InitStackableScript(const char* src,
                        const char* list_file,
                        const char* price_table);

// IDA_EA: 0x89AE906
// IDA_NAME: _Z33StackableScriptSpecialMonsterDropP17STStackableScriptSsPKc
// DEMANGLED: StackableScriptSpecialMonsterDrop(STStackableScript *,std::string,char const*)
int StackableScriptSpecialMonsterDrop(STStackableScript* script,
                                      std::string tag,
                                      const char* filename);

// IDA_EA: 0x89AEB9B, 0x89AED67, 0x89AEE0A, 0x89AEE71.
int getStackableActionType(std::string& tag);
int getStackableActionUsablePlace(std::string& tag);
int getStackableActionUsableServerType(std::string& tag);
bool getStackableIncreaseStatusType(std::string& tag);

// IDA_EA: 0x89AEEC8
// IDA_NAME: _Z21ImportStackableScriptP17STStackableScriptPKcbi
// DEMANGLED: ImportStackableScript(STStackableScript *,char const*,bool,int)
int ImportStackableScript(STStackableScript* script,
                          const char* filename,
                          bool unknown,
                          int item_id);

#endif  // OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_H_
