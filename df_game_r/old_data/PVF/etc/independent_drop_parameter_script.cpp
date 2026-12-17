#include "old_data/PVF/etc/independent_drop_parameter_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "infra/log/format/trace.h"

#include <stdio.h>
#include <string.h>
#include <limits.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

char g_independentDropScriptBaseDirectory[256] = {};
STScriptFileList g_independentDropScriptFileList;

namespace {

const char kChronicleDropJobMappingFile[] =
    "IndependentDrop/0_job_mapping_table.etc";
const char kChronicleDropJobMappingOpenTag[] =
    "[chronicle drop job mapping table]";
const char kChronicleDropJobMappingCloseTag[] =
    "[/chronicle drop job mapping table]";

bool IsKnownChronicleDropJobGroup(
    const std::vector<ChronicleDropJobMapping>& mappings,
    int chronicle_job_group) {
    for (std::vector<ChronicleDropJobMapping>::const_iterator mapping =
             mappings.begin();
         mapping != mappings.end(); ++mapping) {
        if (mapping->chronicle_job_group == chronicle_job_group) {
            return true;
        }
    }
    return false;
}

// Return 0 when the optional mapping file is absent (legacy two-column PVF),
// 1 after complete parsing, and -1 for a present but malformed file.
int LoadChronicleDropJobMappings(
    std::vector<ChronicleDropJobMapping>* mappings) {
    if (mappings == 0) {
        return -1;
    }
    mappings->clear();

    if (!loadRDARScriptFile(g_independentDropScriptBaseDirectory,
                            kChronicleDropJobMappingFile)) {
        return 0;
    }

    std::string tag;
    if (ScanType(tag, true) != 1 ||
        tag != kChronicleDropJobMappingOpenTag) {
        return -1;
    }

    int field_index = 0;
    ChronicleDropJobMapping mapping = {};
    while (1) {
        bool is_type = false;
        bool success = false;
        std::string token_tag;
        const int value =
            ScanTypeOrInt(is_type, token_tag, success, true);
        if (!success) {
            // EOF before the explicit closing tag is a hard format error.
            return -1;
        }
        if (is_type) {
            if (token_tag != kChronicleDropJobMappingCloseTag ||
                field_index != 0) {
                return -1;
            }
            break;
        }

        if (field_index == 0) {
            mapping.character_job = value;
        } else if (field_index == 1) {
            mapping.first_grow_type = value;
        } else {
            mapping.chronicle_job_group = value;
            if (mapping.character_job < 0 ||
                mapping.first_grow_type < 0 ||
                mapping.chronicle_job_group <= 0) {
                return -1;
            }
            for (std::vector<ChronicleDropJobMapping>::const_iterator existing =
                     mappings->begin();
                 existing != mappings->end(); ++existing) {
                if (existing->character_job == mapping.character_job &&
                    existing->first_grow_type == mapping.first_grow_type) {
                    return -1;
                }
            }
            mappings->push_back(mapping);
        }
        field_index = (field_index + 1) % 3;
    }

    // No token may follow the closing tag.  This distinguishes a completely
    // consumed compiled stream from a parser that stopped at a new field.
    bool is_type = false;
    bool success = false;
    std::string trailing_tag;
    (void)ScanTypeOrInt(is_type, trailing_tag, success, false);
    if (success || mappings->empty()) {
        return -1;
    }
    return 1;
}

}  // namespace

typedef char IndependentDropListInfo_Size_Must_Be_0x10[
    (sizeof(IndependentDropListInfo) == 0x10) ? 1 : -1];
typedef char stMonsterIndependentDrop_t_Size_Must_Be_0x48[
    (sizeof(stMonsterIndependentDrop_t) == 0x48) ? 1 : -1];
typedef char stIndependentDropInfo_Size_Must_Be_0x50[
    (sizeof(stIndependentDropInfo) == 0x50) ? 1 : -1];
typedef char stIndependentDropRateControl_Size_Must_Be_0x54[
    (sizeof(stIndependentDropRateControl) == 0x54) ? 1 : -1];
typedef char IndependentDropParameterScript_Size_Must_Be_0x48[
    (sizeof(IndependentDropParameterScript) == 0x48) ? 1 : -1];

// IDA_EA: 0x83DD4B4
// IDA_NAME: _ZN23IndependentDropListInfoD2Ev
// DEMANGLED: IndependentDropListInfo::~IndependentDropListInfo()
IndependentDropListInfo::~IndependentDropListInfo() {}

// IDA_EA: 0x897CBAE
// IDA_NAME: _ZN23IndependentDropListInfoC2Ev
// DEMANGLED: IndependentDropListInfo::IndependentDropListInfo(void)
IndependentDropListInfo::IndependentDropListInfo() {}

// IDA_EA: 0x897CE1E
// IDA_NAME: _ZN23IndependentDropListInfoC2ERKS_
// DEMANGLED: IndependentDropListInfo::IndependentDropListInfo(IndependentDropListInfo const&)
IndependentDropListInfo::IndependentDropListInfo(
    const IndependentDropListInfo& other)
    : file_index(other.file_index), drops(other.drops) {}

// IDA_EA: 0x897CECC
// IDA_NAME: _ZN23IndependentDropListInfoaSERKS_
// DEMANGLED: IndependentDropListInfo::operator=(IndependentDropListInfo const&)
IndependentDropListInfo& IndependentDropListInfo::operator=(
    const IndependentDropListInfo& other) {
    file_index = other.file_index;
    drops = other.drops;
    return *this;
}

// IDA_EA: 0x8376BB2
// IDA_NAME: _ZN26stMonsterIndependentDrop_tC2ERKS_
// DEMANGLED: stMonsterIndependentDrop_t::stMonsterIndependentDrop_t(stMonsterIndependentDrop_t const&)
stMonsterIndependentDrop_t::stMonsterIndependentDrop_t(
    const stMonsterIndependentDrop_t& other)
    : value_00(other.value_00),
      value_04(other.value_04),
      total_rate(other.total_rate),
      drops(other.drops),
      min_count(other.min_count),
      max_count(other.max_count),
      rate(other.rate) {
    memcpy(values, other.values, sizeof(values));
}

// IDA_EA: 0x8376C5A
// IDA_NAME: _ZN26stMonsterIndependentDrop_tD2Ev
// DEMANGLED: stMonsterIndependentDrop_t::~stMonsterIndependentDrop_t()
stMonsterIndependentDrop_t::~stMonsterIndependentDrop_t() {}

// IDA_EA: 0x83A3942
// IDA_NAME: _ZN26stMonsterIndependentDrop_taSERKS_
// DEMANGLED: stMonsterIndependentDrop_t::operator=(stMonsterIndependentDrop_t const&)
stMonsterIndependentDrop_t& stMonsterIndependentDrop_t::operator=(
    const stMonsterIndependentDrop_t& other) {
    value_00 = other.value_00;
    value_04 = other.value_04;
    memcpy(values, other.values, sizeof(values));
    total_rate = other.total_rate;
    drops = other.drops;
    min_count = other.min_count;
    max_count = other.max_count;
    rate = other.rate;
    return *this;
}

// IDA_EA: 0x897CBC4
// IDA_NAME: _ZN26stMonsterIndependentDrop_tC2Ev
// DEMANGLED: stMonsterIndependentDrop_t::stMonsterIndependentDrop_t(void)
stMonsterIndependentDrop_t::stMonsterIndependentDrop_t() {}

// IDA_EA: 0x83DD4E4
// IDA_NAME: _ZN21stIndependentDropInfoD2Ev
// DEMANGLED: stIndependentDropInfo::~stIndependentDropInfo()
stIndependentDropInfo::~stIndependentDropInfo() {}

// IDA_EA: 0x897CBDA
// IDA_NAME: _ZN21stIndependentDropInfoC2Ev
// DEMANGLED: stIndependentDropInfo::stIndependentDropInfo(void)
stIndependentDropInfo::stIndependentDropInfo() {}

// IDA_EA: 0x897D1EC
// IDA_NAME: _ZN21stIndependentDropInfoC2ERKS_
// DEMANGLED: stIndependentDropInfo::stIndependentDropInfo(stIndependentDropInfo const&)
stIndependentDropInfo::stIndependentDropInfo(
    const stIndependentDropInfo& other)
    : dungeon_index(other.dungeon_index),
      start_level(other.start_level),
      drop(other.drop) {}

// IDA_EA: 0x897D2A6
// IDA_NAME: _ZN21stIndependentDropInfoaSERKS_
// DEMANGLED: stIndependentDropInfo::operator=(stIndependentDropInfo const&)
stIndependentDropInfo& stIndependentDropInfo::operator=(
    const stIndependentDropInfo& other) {
    dungeon_index = other.dungeon_index;
    start_level = other.start_level;
    drop = other.drop;
    return *this;
}

// IDA_EA: 0x83DD514
// IDA_NAME: _ZN28stIndependentDropRateControlD2Ev
// DEMANGLED: stIndependentDropRateControl::~stIndependentDropRateControl()
stIndependentDropRateControl::~stIndependentDropRateControl() {}

// IDA_EA: 0x897CBF0
// IDA_NAME: _ZN28stIndependentDropRateControlC2Ev
// DEMANGLED: stIndependentDropRateControl::stIndependentDropRateControl(void)
stIndependentDropRateControl::stIndependentDropRateControl() {}

// IDA_EA: 0x897D5F4
// IDA_NAME: _ZN28stIndependentDropRateControlC2ERKS_
// DEMANGLED: stIndependentDropRateControl::stIndependentDropRateControl(stIndependentDropRateControl const&)
stIndependentDropRateControl::stIndependentDropRateControl(
    const stIndependentDropRateControl& other)
    : dungeon_index(other.dungeon_index),
      rate_min(other.rate_min),
      rate_max(other.rate_max),
      drop(other.drop) {}

// IDA_EA: 0x897D694
// IDA_NAME: _ZN28stIndependentDropRateControlaSERKS_
// DEMANGLED: stIndependentDropRateControl::operator=(stIndependentDropRateControl const&)
stIndependentDropRateControl& stIndependentDropRateControl::operator=(
    const stIndependentDropRateControl& other) {
    dungeon_index = other.dungeon_index;
    rate_min = other.rate_min;
    rate_max = other.rate_max;
    drop = other.drop;
    return *this;
}

// IDA_EA: 0x8372D46
// IDA_NAME: _ZN30IndependentDropParameterScriptC2Ev
// DEMANGLED: IndependentDropParameterScript::IndependentDropParameterScript(void)
IndependentDropParameterScript::IndependentDropParameterScript()
    : independent_drop_list_(),
      independent_drop_info_(),
      rate_control_(),
      file_index_range_(),
      chronicle_drop_job_mappings_() {
    clear();
}

// IDA_EA: 0x8372DFA
// IDA_NAME: _ZN30IndependentDropParameterScript5clearEv
// DEMANGLED: IndependentDropParameterScript::clear(void)
void IndependentDropParameterScript::clear() {
    independent_drop_list_.clear();
    independent_drop_info_.clear();
    rate_control_.clear();
    file_index_range_.clear();
    chronicle_drop_job_mappings_.clear();
}

int IndependentDropParameterScript::resolveChronicleDropJobGroup(
    int character_job, int grow_type) const {
    const int first_grow_type = grow_type & 0x0F;
    for (std::vector<ChronicleDropJobMapping>::const_iterator mapping =
             chronicle_drop_job_mappings_.begin();
         mapping != chronicle_drop_job_mappings_.end(); ++mapping) {
        if (mapping->character_job == character_job &&
            mapping->first_grow_type == first_grow_type) {
            return mapping->chronicle_job_group;
        }
    }
    return -1;
}

const std::vector<IndependentDropListEntry>*
IndependentDropParameterScript::findIndependentDropListEntries(
    int file_index) const {
    for (std::vector<IndependentDropListInfo>::const_iterator list =
             independent_drop_list_.begin();
         list != independent_drop_list_.end(); ++list) {
        if (list->file_index == file_index) {
            return &list->drops;
        }
    }
    return 0;
}

// IDA_EA: 0x837DAAC
// IDA_NAME: _ZN30IndependentDropParameterScriptD2Ev
// DEMANGLED: IndependentDropParameterScript::~IndependentDropParameterScript()
IndependentDropParameterScript::~IndependentDropParameterScript() {}

// IDA_EA: 0x897C01C
// IDA_NAME: _Z25initIndependentDropScriptPcS_
// DEMANGLED: initIndependentDropScript(char *,char *)
int initIndependentDropScript(char* src, char* filename) {
    strncpy(g_independentDropScriptBaseDirectory, src, 0xFFu);
    const size_t length = strlen(g_independentDropScriptBaseDirectory);
    if (g_independentDropScriptBaseDirectory[length - 1] != '\\' &&
        g_independentDropScriptBaseDirectory[length - 1] != '/') {
        memcpy(g_independentDropScriptBaseDirectory + length, "/", 2u);
    }
    return loadRDARScriptListFile(&g_independentDropScriptFileList,
                                  g_independentDropScriptBaseDirectory,
                                  filename) == 1;
}

// IDA_EA: 0x897C0D8
// IDA_NAME: _ZN30IndependentDropParameterScript26load_independent_drop_listEv
// DEMANGLED: IndependentDropParameterScript::load_independent_drop_list(void)
int IndependentDropParameterScript::load_independent_drop_list() {
    independent_drop_list_.clear();
    file_index_range_.clear();

    const int mapping_result =
        LoadChronicleDropJobMappings(&chronicle_drop_job_mappings_);
    if (mapping_result < 0) {
        LogManager::logFormat(
            1,
            "../RDARScriptIndependentDrop.cpp",
            "load_independent_drop_list",
            0x30,
            "ChronicleDropJobMapping File Script Error: %s\n",
            kChronicleDropJobMappingFile);
        return 0;
    }

    for (STScriptFileList::const_iterator it =
             g_independentDropScriptFileList.begin();
         it != g_independentDropScriptFileList.end(); ++it) {
        const char* filename = it->second.c_str();
        if (!filename) {
            break;
        }
        if (importIndependentDropParameterScript(filename) != 1) {
            LogManager::logFormat(
                1,
                "../RDARScriptIndependentDrop.cpp",
                "load_independent_drop_list",
                0x30,
                "IndependentDropParameterScript File Script Error: %s\n",
                filename);
            return 0;
        }
    }
    return 1;
}

// IDA_EA: 0x897C1C6
// IDA_NAME: _ZN30IndependentDropParameterScript36importIndependentDropParameterScriptEPKc
// DEMANGLED: IndependentDropParameterScript::importIndependentDropParameterScript(char const*)
int IndependentDropParameterScript::importIndependentDropParameterScript(
    const char* filename) {
    if (filename == 0 ||
        !loadRDARScriptFile(g_independentDropScriptBaseDirectory, filename)) {
        return 0;
    }

    std::string tag;
    IndependentDropListInfo list_info;
    list_info.file_index =
        g_independentDropScriptFileList.FindIndexByFullScan(filename);
    if (list_info.file_index < 0 ||
        file_index_range_.find(list_info.file_index) !=
            file_index_range_.end()) {
        return 0;
    }

    if (ScanType(tag, true) != 1 || tag != "[list]") {
        return 0;
    }

    const bool has_job_groups = !chronicle_drop_job_mappings_.empty();
    const int column_count = has_job_groups ? 3 : 2;
    int field_index = 0;
    int total_rate = 0;
    IndependentDropListEntry entry = {};

    while (1) {
        bool is_type = false;
        bool success = false;
        std::string token_tag;
        const int value =
            ScanTypeOrInt(is_type, token_tag, success, true);
        if (!success) {
            // EOF before [/list] is not a valid complete pool.
            return 0;
        }
        if (is_type) {
            if (token_tag != "[/list]" || field_index != 0) {
                return 0;
            }
            break;
        }

        if (field_index == 0) {
            entry.item_id = value;
        } else if (field_index == 1) {
            entry.weight = value;
        } else {
            entry.chronicle_job_group = value;
        }

        ++field_index;
        if (field_index == column_count) {
            if (!has_job_groups) {
                entry.chronicle_job_group = 0;
            }
            if (entry.item_id <= 0 || entry.weight <= 0 ||
                (has_job_groups &&
                 !IsKnownChronicleDropJobGroup(
                     chronicle_drop_job_mappings_,
                     entry.chronicle_job_group)) ||
                total_rate > INT_MAX - entry.weight) {
                return 0;
            }
            total_rate += entry.weight;
            list_info.drops.push_back(entry);
            entry = IndependentDropListEntry();
            field_index = 0;
        }
    }

    // Require exact end-of-stream after the explicit closing tag.  A new
    // column or section can therefore never be silently ignored.
    bool trailing_is_type = false;
    bool trailing_success = false;
    std::string trailing_tag;
    (void)ScanTypeOrInt(trailing_is_type,
                        trailing_tag,
                        trailing_success,
                        false);
    if (trailing_success || list_info.drops.empty()) {
        return 0;
    }

    const unsigned int list_index =
        static_cast<unsigned int>(independent_drop_list_.size());
    file_index_range_[list_info.file_index] =
        std::make_pair(static_cast<int>(list_index), total_rate);
    independent_drop_list_.push_back(list_info);
    return 1;
}

// IDA_EA: 0x897C398
// IDA_NAME: _ZN30IndependentDropParameterScript21ImportIndependentDropEPKc
// DEMANGLED: IndependentDropParameterScript::ImportIndependentDrop(char const*)
int IndependentDropParameterScript::ImportIndependentDrop(const char* filename) {
    int result_line = 171;
    if (!loadRDARScriptFile("", filename)) {
        return 102;
    }

    std::string tag;
    bool success = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[independent drop]") {
            while (1) {
                int unused = 0;
                stIndependentDropInfo drop_info;
                drop_info.dungeon_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                drop_info.start_level = ScanInt(&success);
                if (!success) {
                    return 125;
                }
                drop_info.drop.value_00 = ScanInt(&success);
                if (!success) {
                    return 129;
                }
                drop_info.drop.value_04 = ScanInt(&success);
                if (!success) {
                    return 137;
                }
                drop_info.drop.values[0] = ScanInt(&success);
                if (!success) {
                    return 145;
                }
                drop_info.drop.values[1] = ScanInt(&success);
                if (!success) {
                    return 153;
                }
                drop_info.drop.values[2] = ScanInt(&success);
                if (!success) {
                    return 161;
                }
                drop_info.drop.values[3] = ScanInt(&success);
                if (!success) {
                    return 165;
                }
                for (int index = 0; index <= 3; ++index) {
                    drop_info.drop.values[index + 4] = ScanInt(&success);
                    if (!success) {
                        return 171;
                    }
                }
                drop_info.drop.values[8] = ScanInt(&success);
                if (!success) {
                    return 176;
                }

                drop_info.drop.total_rate = 0;
                drop_info.drop.drops.clear();
                drop_info.drop.min_count = ScanInt(&success);
                if (!success) {
                    return 183;
                }
                drop_info.drop.max_count = ScanInt(&success);
                if (!success) {
                    return 187;
                }
                if (drop_info.drop.min_count > drop_info.drop.max_count) {
                    return 190;
                }
                drop_info.drop.rate = ScanInt(&success);
                if (!success) {
                    return 195;
                }
                const int flag = ScanInt(&success);
                if (static_cast<unsigned int>(flag) > 2u) {
                    LogManager::logFormat(1,
                                          "../RDARScriptIndependentDrop.cpp",
                                          "ImportIndependentDrop",
                                          0xCA,
                                          "flag wrong number(%d)",
                                          flag);
                    return 203;
                }
                if (!success) {
                    return 207;
                }

                std::string list_tag;
                if (flag == 1) {
                    if (ScanType(list_tag, true) == 1 && list_tag == "[list]") {
                        while (1) {
                            unused = ScanInt(&success);
                            if (!success) {
                                break;
                            }
                            const int rate = ScanInt(&success);
                            if (!success) {
                                return 225;
                            }
                            drop_info.drop.total_rate += rate;
                            drop_info.drop.drops.push_back(std::make_pair(
                                unused, drop_info.drop.total_rate));
                        }
                    }
                } else if (flag == 2) {
                    if (ScanType(list_tag, true) == 1 && list_tag == "[list]") {
                        while (1) {
                            const int list_index = ScanInt(&success);
                            if (!success) {
                                break;
                            }
                            const std::vector<IndependentDropListEntry>*
                                external_entries =
                                    findIndependentDropListEntries(list_index);
                            if (external_entries == 0) {
                                return 225;
                            }
                            // stMonsterIndependentDrop_t is the legacy
                            // generator projection.  The authoritative pool
                            // above retains every job group; this projection
                            // remains flattened until a proven normal-dungeon
                            // character-job context is wired into that ABI.
                            for (std::vector<IndependentDropListEntry>::
                                     const_iterator entry =
                                         external_entries->begin();
                                 entry != external_entries->end(); ++entry) {
                                unused = entry->item_id;
                                drop_info.drop.total_rate += entry->weight;
                                drop_info.drop.drops.push_back(std::make_pair(
                                    unused,
                                    drop_info.drop.total_rate));
                            }
                        }
                    }
                }

                independent_drop_info_.push_back(drop_info);
            }
        }

        if (tag == "[dungeon drop rate balance]") {
            while (1) {
                stIndependentDropRateControl rate_control;
                rate_control.dungeon_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                rate_control.rate_min = ScanInt(&success);
                if (!success) {
                    break;
                }
                rate_control.rate_max = ScanInt(&success);
                if (!success) {
                    break;
                }
                rate_control_.push_back(rate_control);
            }
        }
    }

    result_line = 0;
    return result_line;
}
