#include "old_game/economy/equipment/old_equipment_stat_info.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_data/PVF/common/startup_schema_gate.h"
#include "infra/log/format/trace.h"

std::map<unsigned int, STEquipmentStatInfo> g_equipmentStatInfoMap;

typedef char g_equipmentStatInfoMap_Size_Must_Be_0x18[
    (sizeof(g_equipmentStatInfoMap) == 0x18) ? 1 : -1];

namespace {

class OldEquipmentRdarUnloadGuard {
public:
    OldEquipmentRdarUnloadGuard() {}
    ~OldEquipmentRdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    OldEquipmentRdarUnloadGuard(const OldEquipmentRdarUnloadGuard&);
    OldEquipmentRdarUnloadGuard& operator=(
        const OldEquipmentRdarUnloadGuard&);
};

bool ReadOldEquipmentValues(int* values) {
    if (values == 0) {
        return false;
    }
    for (int index = 0; index < 33; ++index) {
        if (!strict_rdar::ReadInteger(&values[index])) {
            return false;
        }
    }
    return true;
}

}  // namespace

// IDA_EA: 0x898D25E
// IDA_NAME: _ZN19STEquipmentStatInfoC2Ev
// DEMANGLED: STEquipmentStatInfo::STEquipmentStatInfo(void)
STEquipmentStatInfo::STEquipmentStatInfo() {
    clear();
}

// IDA_EA: 0x898D272
// IDA_NAME: _ZN19STEquipmentStatInfo5clearEv
// DEMANGLED: STEquipmentStatInfo::clear(void)
bool STEquipmentStatInfo::clear() {
    hp_max = 0;
    mp_max = 0;
    physical_attack = 0;
    physical_defense = 0;
    magical_attack = 0;
    magical_defense = 0;
    equipment_physical_attack = 0;
    equipment_physical_defense = 0;
    equipment_magical_attack = 0;
    equipment_magical_defense = 0;
    for (int index = 0; index <= 3; ++index) {
        element_tolerance[index] = 0;
    }
    all_element_tolerance = 0;
    for (int index = 0; index <= 16; ++index) {
        active_property[index] = 0;
    }
    all_active_status_tolerance = 0;
    reserved_84 = 0;
    reserved_88 = 0;
    reserved_8C = 0;
    reserved_90 = 0;
    reserved_94 = 0;
    return false;
}

// IDA_EA: 0x8A58174
// IDA_NAME: _Z26importOldEquipmentStatInfoPKc
// DEMANGLED: importOldEquipmentStatInfo(char const*)
int importOldEquipmentStatInfo(const char* dir) {
    if (!loadRDARScriptFile(
            dir, "equipment/OldEquipmentStatInfoList.dat")) {
        LogManager::logFormat(
            0,
            "../RDARScriptOldEquip.cpp",
            "importOldEquipmentStatInfo",
            0x12,
            "CRITICAL ERROR : ");
        return 0;
    }
    OldEquipmentRdarUnloadGuard unload_guard;
    std::map<unsigned int, STEquipmentStatInfo> parsed;

    while (1) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_EOF) {
            break;
        }
        if (!strict_rdar::IsInteger(first)) {
            return 0;
        }

        int values[33];
        if (!ReadOldEquipmentValues(values)) {
            return 0;
        }
        STEquipmentStatInfo stat_info;
        stat_info.hp_max = values[0];
        stat_info.mp_max = values[1];
        stat_info.physical_attack = values[2];
        stat_info.physical_defense = values[3];
        stat_info.magical_attack = values[4];
        stat_info.magical_defense = values[5];
        stat_info.equipment_physical_attack = values[6];
        stat_info.equipment_physical_defense = values[7];
        stat_info.equipment_magical_attack = values[8];
        stat_info.equipment_magical_defense = values[9];
        for (int index = 0; index < 4; ++index) {
            stat_info.element_tolerance[index] = values[10 + index];
        }
        stat_info.all_element_tolerance = values[14];
        for (int index = 0; index < 17; ++index) {
            stat_info.active_property[index] = values[15 + index];
        }
        stat_info.all_active_status_tolerance = values[32];

        if (!parsed.insert(std::make_pair(
                static_cast<unsigned int>(first.integer_value),
                stat_info)).second) {
            return 0;
        }
    }

    if (!startup_schema_gate::ValidateOldEquipment(parsed.size())) {
        return 0;
    }
    g_equipmentStatInfoMap.swap(parsed);
    return 1;
}
