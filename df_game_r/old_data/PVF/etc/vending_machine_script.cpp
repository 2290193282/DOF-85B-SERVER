#include "old_data/PVF/etc/vending_machine_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/script_file_list.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "infra/log/format/trace.h"

#include <limits.h>

#include <set>
#include <string>
#include <utility>
#include <vector>


namespace {

class VendingRdarUnloadGuard {
public:
    VendingRdarUnloadGuard() {}
    ~VendingRdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    VendingRdarUnloadGuard(const VendingRdarUnloadGuard&);
    VendingRdarUnloadGuard& operator=(const VendingRdarUnloadGuard&);
};

int ParseVendingOutputList(stVendingMachineInfo_t* info, bool bonus) {
    if (info == 0) {
        return bonus ? 7761 : 7737;
    }

    const char* closing = bonus ? "[/bonus output]" : "[/output]";
    std::vector<stVendingMachineOutput_t>* outputs =
        bonus ? &info->bonus_outputs : &info->normal_outputs;
    int32_t* total_rate =
        bonus ? &info->bonus_total_rate : &info->normal_total_rate;
    bool saw_output = false;

    while (1) {
        const strict_rdar::Token item = strict_rdar::ReadToken();
        if (item.type == DNF_TOK_TYPE) {
            if (item.text != closing || !saw_output) {
                return bonus ? 7773 : 7749;
            }
            return 0;
        }
        if (!strict_rdar::IsInteger(item) || item.integer_value <= 0) {
            return bonus ? 7762 : 7738;
        }

        int rate = 0;
        int item_count = 0;
        int dictionary_item = 0;
        if (!strict_rdar::ReadInteger(&rate) || rate < 0) {
            return bonus ? 7765 : 7741;
        }
        if (!strict_rdar::ReadInteger(&item_count) || item_count <= 0) {
            return bonus ? 7768 : 7744;
        }
        if (!strict_rdar::ReadInteger(&dictionary_item) ||
            (dictionary_item != 0 && dictionary_item != 1)) {
            return bonus ? 7772 : 7748;
        }
        if (*total_rate > INT_MAX - rate) {
            return bonus ? 7774 : 7750;
        }

        *total_rate += rate;
        stVendingMachineOutput_t output;
        output.item_index = static_cast<uint32_t>(item.integer_value);
        output.cumulative_rate = static_cast<uint32_t>(*total_rate);
        output.item_count = static_cast<uint32_t>(item_count);
        outputs->push_back(output);
        if (dictionary_item == 1) {
            info->dictionary_items.push_back(
                std::make_pair(item.integer_value, item_count));
        }
        saw_output = true;
    }
}

int ParseVendingGroup(stVendingMachineInfo_t* info) {
    if (info == 0) {
        return 7705;
    }

    bool saw_group_num = false;
    bool saw_material = false;
    bool saw_normal_output = false;
    bool saw_bonus_output = false;
    while (1) {
        const strict_rdar::Token field = strict_rdar::ReadToken();
        if (field.type != DNF_TOK_TYPE) {
            return 7706;
        }
        if (field.text == "[/item group]") {
            return saw_group_num && saw_material && saw_normal_output
                       ? 0
                       : 7781;
        }
        if (field.text == "[group num]") {
            if (saw_group_num ||
                !strict_rdar::ReadInteger(&info->group_num) ||
                info->group_num <= 0) {
                return 7719;
            }
            saw_group_num = true;
        } else if (field.text == "[material]") {
            if (saw_material ||
                !strict_rdar::ReadInteger(&info->material_item) ||
                info->material_item <= 0) {
                return 7725;
            }
            if (!strict_rdar::ReadInteger(&info->material_count) ||
                info->material_count <= 0) {
                return 7728;
            }
            saw_material = true;
        } else if (field.text == "[output]") {
            if (saw_normal_output) {
                return 7736;
            }
            const int result = ParseVendingOutputList(info, false);
            if (result != 0) {
                return result;
            }
            saw_normal_output = true;
        } else if (field.text == "[bonus output]") {
            if (saw_bonus_output) {
                return 7760;
            }
            const int result = ParseVendingOutputList(info, true);
            if (result != 0) {
                return result;
            }
            saw_bonus_output = true;
        } else {
            return 7780;
        }
    }
}

int LoadVendingMachineScriptList(const char* dir,
                                 const char* filename,
                                 STScriptFileList* file_list) {
    if (filename == 0 || file_list == 0 ||
        !loadRDARScriptFile(dir, filename)) {
        return 7811;
    }
    VendingRdarUnloadGuard unload_guard;

    STScriptFileList parsed;
    std::set<std::string> script_names;
    while (1) {
        const strict_rdar::Token index = strict_rdar::ReadToken();
        if (index.type == DNF_TOK_EOF) {
            break;
        }
        std::string script_name;
        if (!strict_rdar::IsInteger(index) || index.integer_value <= 0 ||
            !strict_rdar::ReadString(&script_name) || script_name.empty() ||
            !script_names.insert(script_name).second ||
            !parsed.insert(std::make_pair(index.integer_value, script_name))
                 .second) {
            return 7812;
        }
    }
    if (parsed.empty()) {
        return 7795;
    }
    file_list->swap(parsed);
    return 0;
}

}  // namespace


// IDA_EA: 0x890B2A3
// IDA_NAME: _Z28importVendingMachineInfoCorePKcS0_R18stVendingMachine_t
// DEMANGLED: importVendingMachineInfoCore(char const*,char const*,stVendingMachine_t&)
int importVendingMachineInfoCore(const char* dir,
                                 const char* filename,
                                 stVendingMachine_t& script) {
    if (filename == 0 || !loadRDARScriptFile(dir, filename)) {
        return 7691;
    }
    VendingRdarUnloadGuard unload_guard;

    stVendingMachine_t parsed;
    parsed.script_index = script.script_index;
    std::set<int> group_numbers;
    while (1) {
        const strict_rdar::Token section = strict_rdar::ReadToken();
        if (section.type == DNF_TOK_EOF) {
            break;
        }
        if (section.type != DNF_TOK_TYPE ||
            section.text != "[item group]") {
            LogManager::logFormat(
                0,
                "../RDARScriptEtcParameter.cpp",
                "importVendingMachineInfoCore",
                0x1E66,
                "ERROR : Unknown tag error. %s",
                section.text.c_str());
            return 7780;
        }

        stVendingMachineInfo_t info;
        const int result = ParseVendingGroup(&info);
        if (result != 0) {
            return result;
        }
        if (!group_numbers.insert(info.group_num).second) {
            return 7783;
        }
        parsed.groups.push_back(info);
    }

    if (parsed.groups.empty()) {
        return 7784;
    }
    script = parsed;
    return 0;
}

// IDA_EA: 0x890B74E
// IDA_NAME: _Z24importVendingMachineInfoPKcS0_RSt6vectorI18stVendingMachine_tSaIS2_EE
// DEMANGLED: importVendingMachineInfo(char const*,char const*,std::vector<stVendingMachine_t>&)
int importVendingMachineInfo(
    const char* dir,
    const char* filename,
    std::vector<stVendingMachine_t>& table) {
    STScriptFileList file_list;
    const int list_result =
        LoadVendingMachineScriptList(dir, filename, &file_list);
    if (list_result != 0) {
        return list_result;
    }

    std::vector<stVendingMachine_t> parsed;
    parsed.reserve(file_list.size());
    for (STScriptFileList::const_iterator it = file_list.begin();
         it != file_list.end(); ++it) {
        stVendingMachine_t script;
        script.script_index = it->first;
        const int result =
            importVendingMachineInfoCore(dir, it->second.c_str(), script);
        if (result != 0) {
            return result;
        }
        parsed.push_back(script);
    }

    table.swap(parsed);
    return 0;
}
