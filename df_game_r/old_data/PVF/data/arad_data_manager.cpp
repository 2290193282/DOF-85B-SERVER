#include "old_data/PVF/data/arad_data_manager.h"

#include "common/config/pvf_region_profile.h"
#include "old_data/PVF/arad/datamanager/arad_event_period_data_manager.h"
#include "old_data/PVF/common/rdar_script.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/arad_statistics_event_item_list.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ARAD {

namespace {

bool ResolveLegacyAradOwner(PvfRegionProfile::Value profile,
                            const char* logical_path,
                            bool* should_load) {
    if (!logical_path || !should_load) {
        return false;
    }
    if (profile == PvfRegionProfile::Taiwan) {
        *should_load = true;
        return true;
    }
    if (profile != PvfRegionProfile::China) {
        return false;
    }
    const int probe = ProbeOptionalRDARScriptFile("", logical_path);
    if (probe == RDAR_OPTIONAL_SCRIPT_INVALID) {
        return false;
    }
    *should_load = probe == RDAR_OPTIONAL_SCRIPT_PRESENT;
    if (!*should_load) {
        std::fprintf(stderr,
                     "[PVF][ARAD] retired CN compatibility owner absent: %s\n",
                     logical_path);
    }
    return true;
}

}  // namespace

// IDA_EA: 0x80E2454
// IDA_NAME: _ZN4ARAD15ScriptInterfaceC2Ev
// DEMANGLED: ARAD::ScriptInterface::ScriptInterface(void)
ScriptInterface::ScriptInterface() {}

// IDA_EA: 0x8188B18
// IDA_NAME: _ZNK4ARAD24Arad_InterfaceGameScript14scriptDataNameEv
// DEMANGLED: ARAD::Arad_InterfaceGameScript::scriptDataName(void)const
std::string Arad_InterfaceGameScript::scriptDataName() const {
    return script_name_;
}

// IDA_EA: 0x8195C5C
// IDA_NAME: _ZN4ARAD24Arad_InterfaceGameScriptC2ESs
// DEMANGLED: ARAD::Arad_InterfaceGameScript::Arad_InterfaceGameScript(std::string)
Arad_InterfaceGameScript::Arad_InterfaceGameScript(std::string script_name)
    : script_name_(script_name) {}

// IDA_EA: 0x8195C82
// IDA_NAME: _ZN4ARAD24Arad_InterfaceGameScriptD2Ev
// DEMANGLED: ARAD::Arad_InterfaceGameScript::~Arad_InterfaceGameScript()
Arad_InterfaceGameScript::~Arad_InterfaceGameScript() {}

// IDA_EA: 0x8195CB6
// IDA_NAME: _ZN4ARAD24Arad_InterfaceGameScriptD0Ev
// DEMANGLED: ARAD::Arad_InterfaceGameScript::~Arad_InterfaceGameScript()
// The virtual destructor above emits this deleting-destructor entry.

// IDA_EA: 0x8188C56
// IDA_NAME: _ZN4ARAD19FN_DeleteGameScriptclERSt4pairIKSsPNS_24Arad_InterfaceGameScriptEE
// DEMANGLED: ARAD::FN_DeleteGameScript::operator()(std::pair<std::string const,ARAD::Arad_InterfaceGameScript *> &)
void FN_DeleteGameScript::operator()(
    std::pair<const std::string, Arad_InterfaceGameScript*>& value) {
    if (value.second) {
        value.second->clearScriptData();
        delete value.second;
        value.second = 0;
    }
}

// IDA_EA: 0x8188F66
// IDA_NAME: _ZN4ARAD9SingletonINS_16Arad_DataManagerEEC2Ev
// DEMANGLED: ARAD::Singleton<ARAD::Arad_DataManager>::Singleton(void)
template <>
Singleton<Arad_DataManager>::Singleton() {}

// IDA_EA: 0x8197EFA
// IDA_NAME: _ZN4ARAD9SingletonINS_16Arad_DataManagerEE3GetEv
// DEMANGLED: ARAD::Singleton<ARAD::Arad_DataManager>::Get(void)
template <>
Arad_DataManager* Singleton<Arad_DataManager>::Get() {
    static Arad_DataManager obj;
    return &obj;
}

// IDA_EA: 0x8188030
// IDA_NAME: _ZN4ARAD16Arad_DataManagerC2Ev
// DEMANGLED: ARAD::Arad_DataManager::Arad_DataManager(void)
Arad_DataManager::Arad_DataManager()
    : Singleton<Arad_DataManager>(),
      ScriptInterface(),
      game_scripts_(),
      exception_item_(),
      purchase_limit_item_(),
      bonus_item_(),
      mileage_data_(),
      one_plus_card_event_item_list_(),
      village_attack_reward_item_() {}

// IDA_EA: 0x8188162
// IDA_NAME: _ZN4ARAD16Arad_DataManagerD2Ev
// DEMANGLED: ARAD::Arad_DataManager::~Arad_DataManager()
Arad_DataManager::~Arad_DataManager() {
    Destroy();
}

// IDA_EA: 0x81882AC
// IDA_NAME: _ZN4ARAD16Arad_DataManager14findGameScriptESs
// DEMANGLED: ARAD::Arad_DataManager::findGameScript(std::string)
Arad_InterfaceGameScript* Arad_DataManager::findGameScript(std::string name) {
    return game_scripts_[name];
}

// IDA_EA: 0x81882CC
// IDA_NAME: _ZN4ARAD16Arad_DataManager4LoadEv
// DEMANGLED: ARAD::Arad_DataManager::Load(void)
bool Arad_DataManager::Load() {
    return initAradData();
}

// IDA_EA: 0x81882E0
// IDA_NAME: _ZN4ARAD16Arad_DataManager7DestroyEv
// DEMANGLED: ARAD::Arad_DataManager::Destroy(void)
int Arad_DataManager::Destroy() {
    destroyAradData();
    return 1;
}

// IDA_EA: 0x81882F8
// IDA_NAME: _ZN4ARAD16Arad_DataManager12initAradDataEv
// DEMANGLED: ARAD::Arad_DataManager::initAradData(void)
bool Arad_DataManager::initAradData() {
    const PvfRegionProfile::Value profile = PvfRegionProfile::current();
    bool load_event_period = false;
    if (!ResolveLegacyAradOwner(
            profile, "Etc/AradEventPeroid.etc", &load_event_period)) {
        return false;
    }
    cMyTrace loading_event_period("initAradData", 72, 9, true, false);
    loading_event_period("\t- Loading Event Period Script - ");

    Arad_InterfaceGameScript* game_script =
        new Arad_EventPeriodDataManager();
    if (!game_script ||
        (load_event_period && game_script->loadScriptData() != true)) {
        cMyTrace fail("initAradData", 76, 9, true, true);
        fail("Fail");
        return false;
    }
    if (__insertGameScript(game_script) != true) {
        cMyTrace fail("initAradData", 82, 9, true, true);
        fail("Fail");
        return false;
    }
    cMyTrace event_period_success("initAradData", 85, 9, false, true);
    event_period_success("Success");

    cMyTrace loading_statistics("initAradData", 89, 9, true, false);
    loading_statistics("\t- Loading Statistics Item List - ");
    bool load_statistics = false;
    if (!ResolveLegacyAradOwner(
            profile,
            "Etc/AradItemRewardProcessList.etc",
            &load_statistics)) {
        return false;
    }
    game_script = new Arad_StatisticsEventItemList();
    if (!game_script ||
        (load_statistics && game_script->loadScriptData() != true)) {
        cMyTrace fail("initAradData", 93, 9, true, true);
        fail("Fail");
        return false;
    }
    if (__insertGameScript(game_script) != true) {
        cMyTrace fail("initAradData", 99, 9, true, true);
        fail("Fail");
        return false;
    }
    cMyTrace statistics_success("initAradData", 102, 9, false, true);
    statistics_success("Success");

    cMyTrace loading_nexon("initAradData", 148, 9, true, false);
    loading_nexon("\t- Loading NexonFolder Script - ");
    bool load_special_use_items = false;
    if (!ResolveLegacyAradOwner(
            profile,
            "Nexon/AradSpecialUseItems.txt",
            &load_special_use_items)) {
        return false;
    }
    int line = 0;
    if (load_special_use_items) {
        line = exception_item_.open("Nexon/AradSpecialUseItems.txt");
        if (line != 0) {
            cMyTrace fail("initAradData", 151, 9, true, true);
            fail("\t- AradSpecialUseItems script load fail. (line:%d)", line);
            return false;
        }
        line = purchase_limit_item_.open("Nexon/AradSpecialUseItems.txt");
        if (line != 0) {
            cMyTrace fail("initAradData", 157, 9, true, true);
            fail("\t- AradSpecialUseItems script load fail. (line:%d)", line);
            return false;
        }
        line = bonus_item_.open("Nexon/AradSpecialUseItems.txt");
        if (line != 0) {
            cMyTrace fail("initAradData", 163, 9, true, true);
            fail("\t- AradSpecialUseItems script load fail. (line:%d)", line);
            return false;
        }
    }

    bool load_mileage = false;
    if (!ResolveLegacyAradOwner(
            profile, "Nexon/CeraShopMileage.txt", &load_mileage)) {
        return false;
    }
    if (load_mileage) {
        line = mileage_data_.open("Nexon/CeraShopMileage.txt");
        if (line != 0) {
            cMyTrace fail("initAradData", 178, 9, true, true);
            fail("\t- CeraShopMileage script load fail. (line:%d)", line);
            return false;
        }
    }

    bool load_village_attack_reward = false;
    if (!ResolveLegacyAradOwner(
            profile,
            "Nexon/VillageAttackRewardItem.txt",
            &load_village_attack_reward)) {
        return false;
    }
    if (load_village_attack_reward) {
        line = village_attack_reward_item_.open(
            "Nexon/VillageAttackRewardItem.txt");
        if (line != 0) {
            cMyTrace fail("initAradData", 187, 9, true, true);
            fail("\t- VillageAttackRewardItem script load fail. (line:%d)", line);
            return false;
        }
    }
    return true;
}

// IDA_EA: 0x8188952
// IDA_NAME: _ZN4ARAD16Arad_DataManager15destroyAradDataEv
// DEMANGLED: ARAD::Arad_DataManager::destroyAradData(void)
void Arad_DataManager::destroyAradData() {
    std::for_each(game_scripts_.begin(), game_scripts_.end(),
                  FN_DeleteGameScript());
    game_scripts_.clear();
}

// IDA_EA: 0x81889BC
// IDA_NAME: _ZN4ARAD16Arad_DataManager18__insertGameScriptEPNS_24Arad_InterfaceGameScriptE
// DEMANGLED: ARAD::Arad_DataManager::__insertGameScript(ARAD::Arad_InterfaceGameScript *)
bool Arad_DataManager::__insertGameScript(
    Arad_InterfaceGameScript* script) {
    if (game_scripts_.find(script->scriptDataName()) != game_scripts_.end()) {
        return false;
    }

    game_scripts_[script->scriptDataName()] = script;
    return true;
}

// IDA_EA: 0x8197EB6
// IDA_NAME: _ZN4ARAD16Arad_DataManager20getPurchaseLimitItemEv
// DEMANGLED: ARAD::Arad_DataManager::getPurchaseLimitItem(void)
PurchaseLimitItem* Arad_DataManager::getPurchaseLimitItem() {
    return &purchase_limit_item_;
}

// IDA_EA: 0x8196AC8
// IDA_NAME: _ZN4ARAD16CheckAccountItemEP5CUserjRN17PurchaseLimitItem4InfoE
// DEMANGLED: ARAD::CheckAccountItem(CUser *,unsigned int,PurchaseLimitItem::Info &)
bool CheckAccountItem(CUser*,
                      uint32_t item_index,
                      PurchaseLimitItem::Info& info) {
    Arad_DataManager* const manager = Singleton<Arad_DataManager>::Get();
    PurchaseLimitItem* const purchase_limit = manager->getPurchaseLimitItem();
    return purchase_limit->find(item_index, info) == 0;
}

// IDA_EA: 0x819E6A6
// IDA_NAME: _ZN4ARAD16Arad_DataManager18getAradMileageDataEv
// DEMANGLED: ARAD::Arad_DataManager::getAradMileageData(void)
Arad_Mileage_Data* Arad_DataManager::getAradMileageData() {
    return &mileage_data_;
}

// IDA_EA: 0x84ED168
// IDA_NAME: _ZN4ARAD16Arad_DataManager16getExceptionItemEv
// DEMANGLED: ARAD::Arad_DataManager::getExceptionItem(void)
ExceptionItem* Arad_DataManager::getExceptionItem() {
    return &exception_item_;
}

// IDA_EA: 0x84ED174
// IDA_NAME: _ZN4ARAD16Arad_DataManager26getAradVillageAttackRewardEv
// DEMANGLED: ARAD::Arad_DataManager::getAradVillageAttackReward(void)
Arad_VillageAttackRewardItem*
Arad_DataManager::getAradVillageAttackReward() {
    return &village_attack_reward_item_;
}

}  // namespace ARAD
