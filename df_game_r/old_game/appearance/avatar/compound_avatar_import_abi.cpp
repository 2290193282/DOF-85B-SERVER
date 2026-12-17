#include "old_game/appearance/avatar/compound_avatar_value_types.h"

#include <limits.h>
#include <stdio.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/config.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/script_file_list.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "common/manager/global_tools.h"
#include "old_data/PVF/equipment/upgrade_table.h"

int setCompoundRareAvatarData(tagCompoundAvatar* avatar,
                              ENUM_EQUIPMENTTYPE equipment_type);

namespace {

enum {
    kCompoundAvatarPartCount = 8
};

const char* const kAvatarOpeningTags[kCompoundAvatarPartCount] = {
    "[hat avatar]", "[hair avatar]", "[face avatar]", "[coat avatar]",
    "[pants avatar]", "[shoes avatar]", "[neck avatar]", "[belt avatar]"};
const char* const kAvatarClosingTags[kCompoundAvatarPartCount] = {
    "[/hat avatar]", "[/hair avatar]", "[/face avatar]", "[/coat avatar]",
    "[/pants avatar]", "[/shoes avatar]", "[/neck avatar]", "[/belt avatar]"};
const char* const kRareAvatarOpeningTags[kCompoundAvatarPartCount] = {
    "[hat rare avatar]", "[hair rare avatar]", "[face rare avatar]",
    "[coat rare avatar]", "[pants rare avatar]", "[shoes rare avatar]",
    "[neck rare avatar]", "[belt rare avatar]"};
const char* const kRareAvatarClosingTags[kCompoundAvatarPartCount] = {
    "[/hat rare avatar]", "[/hair rare avatar]", "[/face rare avatar]",
    "[/coat rare avatar]", "[/pants rare avatar]", "[/shoes rare avatar]",
    "[/neck rare avatar]", "[/belt rare avatar]"};

class CompoundAvatarRdarUnloadGuard {
public:
    CompoundAvatarRdarUnloadGuard() {}
    ~CompoundAvatarRdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    CompoundAvatarRdarUnloadGuard(const CompoundAvatarRdarUnloadGuard&);
    CompoundAvatarRdarUnloadGuard& operator=(
        const CompoundAvatarRdarUnloadGuard&);
};

int FailCompoundAvatar(const char* filename,
                       const char* reason,
                       const std::string& field,
                       int error_code) {
    fprintf(stderr,
            "[PVF][CompoundAvatar] schema invalid: file=%s field=%s "
            "reason=%s code=%d\n",
            filename != 0 ? filename : "<null>",
            field.empty() ? "<none>" : field.c_str(),
            reason != 0 ? reason : "unknown",
            error_code);
    return error_code;
}

int GetCompoundAvatarPartType(const std::string& type) {
    if (type == "hat") return 0;
    if (type == "hair") return 1;
    if (type == "face") return 2;
    if (type == "neck") return 6;
    if (type == "coat") return 3;
    if (type == "pants") return 4;
    if (type == "belt") return 7;
    if (type == "shoes") return 5;
    if (type == "skin") return 8;
    if (type == "aurora") return 9;
    return 22;
}

int GetCompoundRareAvatarType(const std::string& type) {
    if (type == "[hat rare avatar]") return 0;
    if (type == "[hair rare avatar]") return 1;
    if (type == "[face rare avatar]") return 2;
    if (type == "[neck rare avatar]") return 6;
    if (type == "[coat rare avatar]") return 3;
    if (type == "[pants rare avatar]") return 4;
    if (type == "[belt rare avatar]") return 7;
    if (type == "[shoes rare avatar]") return 5;
    if (type == "[skin rare avatar]") return 8;
    if (type == "[aurora rare avatar]") return 9;
    return 22;
}

int GetAvatarBlockPart(const std::string& type) {
    for (int part = 0; part < kCompoundAvatarPartCount; ++part) {
        if (type == kAvatarOpeningTags[part]) {
            return part;
        }
    }
    return -1;
}

unsigned int& AncientRareTotal(STAncientRareAvatarCube& cube, int part) {
    switch (part) {
    case 0: return cube.grade0_count;
    case 1: return cube.grade1_count;
    case 2: return cube.grade2_count;
    case 3: return cube.grade3_count;
    case 4: return cube.grade4_count;
    case 5: return cube.grade5_count;
    case 6: return cube.grade6_count;
    case 7: return cube.grade7_count;
    case 8: return cube.grade8_count;
    default: return cube.grade9_count;
    }
}

CompoundAvatarItemList& AncientRareItems(STAncientRareAvatarCube& cube,
                                         int part) {
    switch (part) {
    case 0: return cube.grade0_items;
    case 1: return cube.grade1_items;
    case 2: return cube.grade2_items;
    case 3: return cube.grade3_items;
    case 4: return cube.grade4_items;
    case 5: return cube.grade5_items;
    case 6: return cube.grade6_items;
    case 7: return cube.grade7_items;
    case 8: return cube.grade8_items;
    default: return cube.grade9_items;
    }
}

bool IsAncientRareAvatarTag(const std::string& type) {
    return GetCompoundRareAvatarType(type) >= 0 &&
           GetCompoundRareAvatarType(type) < kCompoundAvatarPartCount;
}

bool ReadIntegerBlock(const char* closing_tag,
                      std::vector<int>* values) {
    if (closing_tag == 0 || values == 0) {
        return false;
    }
    while (1) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == closing_tag ||
                   (std::string(closing_tag) == "[/material_ancient]" &&
                    token.text == "[/material_ancuebt]");
        }
        if (!strict_rdar::IsInteger(token)) {
            return false;
        }
        values->push_back(token.integer_value);
    }
}

bool AppendWeightedPairs(const std::vector<int>& values,
                         size_t begin,
                         size_t end,
                         int* total_rate,
                         CompoundAvatarItemList* items) {
    if (total_rate == 0 || items == 0 || begin > end ||
        (end - begin) % 2u != 0u) {
        return false;
    }
    for (size_t index = begin; index < end; index += 2u) {
        const int item_id = values[index];
        const int rate = values[index + 1u];
        if (item_id <= 0 || rate < 0 || *total_rate > INT_MAX - rate) {
            return false;
        }
        *total_rate += rate;
        // CompoundAvatar rows carry per-item weights (for example
        // 300/500/200), while getItemIndex consumes cumulative boundaries.
        items->push_back(std::make_pair(item_id, *total_rate));
    }
    return true;
}

bool LegacyAvatarMiddleCountFits(const std::vector<int>& values,
                                 size_t position) {
    if (position >= values.size()) {
        return false;
    }
    const int count = values[position];
    if (count < 0) {
        return false;
    }
    const size_t count_as_size = static_cast<size_t>(count);
    const size_t remaining = values.size() - position - 1u;
    return count_as_size <= remaining / 2u &&
           (remaining - 2u * count_as_size) % 2u == 0u;
}

bool ParseRateSection(const char* closing_tag,
                      std::array<int, 10>* rates) {
    if (closing_tag == 0 || rates == 0) {
        return false;
    }
    bool seen[kCompoundAvatarPartCount] = {false};
    int count = 0;
    while (1) {
        const strict_rdar::Token part_token = strict_rdar::ReadToken();
        if (part_token.type == DNF_TOK_TYPE) {
            if (part_token.text != closing_tag) {
                return false;
            }
            break;
        }
        if (part_token.type != DNF_TOK_STRING) {
            return false;
        }
        const int part = GetCompoundAvatarPartType(part_token.text);
        int rate = 0;
        if (part < 0 || part >= kCompoundAvatarPartCount || seen[part] ||
            !strict_rdar::ReadInteger(&rate) || rate < 0) {
            return false;
        }
        (*rates)[part] = rate;
        seen[part] = true;
        ++count;
    }
    if (count != kCompoundAvatarPartCount) {
        return false;
    }
    for (int part = 0; part < kCompoundAvatarPartCount; ++part) {
        if (!seen[part]) {
            return false;
        }
    }
    return true;
}

bool ParseMaterialSection(const char* closing_tag,
                          CompoundAvatarItemList* output) {
    std::vector<int> values;
    if (output == 0 || !ReadIntegerBlock(closing_tag, &values) ||
        values.empty() || values[0] < 0) {
        return false;
    }
    const size_t count = static_cast<size_t>(values[0]);
    if (values.size() != 1u + 2u * count) {
        return false;
    }
    CompoundAvatarItemList parsed;
    for (size_t row = 0; row < count; ++row) {
        const int item_id = values[1u + 2u * row];
        const int item_count = values[2u + 2u * row];
        if (item_id <= 0 || item_count != 1) {
            return false;
        }
        parsed.push_back(std::make_pair(item_id, item_count));
    }
    output->swap(parsed);
    return true;
}

bool ParseAncientBindCube(tagCompoundAvatar* avatar) {
    if (avatar == 0) {
        return false;
    }
    bool seen[kCompoundAvatarPartCount] = {false};
    int count = 0;
    while (1) {
        const strict_rdar::Token section = strict_rdar::ReadToken();
        if (section.type != DNF_TOK_TYPE) {
            return false;
        }
        if (section.text == "[/ancient bind cube]") {
            break;
        }
        if (!IsAncientRareAvatarTag(section.text)) {
            return false;
        }
        const int part = GetCompoundRareAvatarType(section.text);
        if (seen[part] ||
            setCompoundRareAvatarData(
                avatar, static_cast<ENUM_EQUIPMENTTYPE>(part)) != 1) {
            return false;
        }
        seen[part] = true;
        ++count;
    }
    if (count != kCompoundAvatarPartCount) {
        return false;
    }
    for (int part = 0; part < kCompoundAvatarPartCount; ++part) {
        if (!seen[part]) {
            return false;
        }
    }
    return true;
}

bool LoadCompoundAvatarScriptListStrict(const char* directory,
                                        const char* filename,
                                        STScriptFileList* files) {
    if (directory == 0 || filename == 0 || files == 0 ||
        !loadRDARScriptFile(directory, filename)) {
        return false;
    }
    CompoundAvatarRdarUnloadGuard unload_guard;

    STScriptFileList parsed;
    std::set<std::string> script_names;
    while (1) {
        const strict_rdar::Token index = strict_rdar::ReadToken();
        if (index.type == DNF_TOK_EOF) {
            break;
        }
        std::string script_name;
        if (!strict_rdar::IsInteger(index) || index.integer_value <= 0 ||
            index.integer_value > oldsrv::config::kCharacterJobCount ||
            !strict_rdar::ReadString(&script_name) || script_name.empty() ||
            !script_names.insert(script_name).second ||
            !parsed.insert(std::make_pair(index.integer_value, script_name))
                 .second) {
            return false;
        }
    }
    if (parsed.size() !=
        static_cast<size_t>(oldsrv::config::kCharacterJobCount)) {
        return false;
    }
    for (int index = 1; index <= oldsrv::config::kCharacterJobCount;
         ++index) {
        if (parsed.find(index) == parsed.end()) {
            return false;
        }
    }
    files->swap(parsed);
    return true;
}

}  // namespace

// IDA_EA: 0x8902B8E
// IDA_NAME: _Z21setCompoundAvatarDataP17tagCompoundAvatar18ENUM_EQUIPMENTTYPE
// DEMANGLED: setCompoundAvatarData(tagCompoundAvatar *,ENUM_EQUIPMENTTYPE)
int setCompoundAvatarData(tagCompoundAvatar* avatar,
                          ENUM_EQUIPMENTTYPE equipment_type) {
    const int part = static_cast<int>(equipment_type);
    if (avatar == 0 || part < 0 || part >= kCompoundAvatarPartCount) {
        return 0;
    }

    std::vector<int> values;
    if (!ReadIntegerBlock(kAvatarClosingTags[part], &values) ||
        values.empty() || values[0] < 0) {
        return 0;
    }
    // The first counted list is the rare (grade-3) result catalog. DNF12 CN
    // then puts every grade-2 selectable result directly in the tail. The
    // older 0828 form inserts one counted grade-1 catalog between them.
    const size_t rare_count = static_cast<size_t>(values[0]);
    size_t position = 1u;
    if (rare_count > (values.size() - position) / 2u) {
        return 0;
    }
    const size_t rare_end = position + 2u * rare_count;
    if (!AppendWeightedPairs(
            values,
            position,
            rare_end,
            &avatar->rare_avatar_total_rate_by_part[part],
            &avatar->rare_avatar_items[part])) {
        return 0;
    }
    position = rare_end;

    // Proven compatibility split:
    // - 0828 has a second count followed by that many grade-1 pairs, then the
    //   grade-2 result pairs until the explicit close.
    // - DNF12 CN removes that middle count/list; every remaining pair is a
    //   selectable grade-2 result. A value is accepted as the legacy count only when the
    //   declared number of pairs physically fits the complete closed block.
    if (LegacyAvatarMiddleCountFits(values, position)) {
        const size_t legacy_count = static_cast<size_t>(values[position++]);
        const size_t legacy_end = position + 2u * legacy_count;
        if (!AppendWeightedPairs(
            values,
            position,
            legacy_end,
            &avatar->upper_rare_avatar_total_rate_by_part[part],
            &avatar->upper_rare_avatar_items[part])) {
            return 0;
        }
        position = legacy_end;
    }

    if (position >= values.size() ||
        !AppendWeightedPairs(
            values,
            position,
            values.size(),
            &avatar->normal_avatar_total_rate_by_part[part],
            &avatar->normal_avatar_items[part])) {
        return 0;
    }
    return 1;
}

// IDA_EA: 0x8902E78
// IDA_NAME: _Z25setCompoundRareAvatarDataP17tagCompoundAvatar18ENUM_EQUIPMENTTYPE
// DEMANGLED: setCompoundRareAvatarData(tagCompoundAvatar *,ENUM_EQUIPMENTTYPE)
int setCompoundRareAvatarData(tagCompoundAvatar* avatar,
                              ENUM_EQUIPMENTTYPE equipment_type) {
    const int part = static_cast<int>(equipment_type);
    if (avatar == 0 || part < 0 || part >= kCompoundAvatarPartCount) {
        return 0;
    }

    std::vector<int> values;
    if (!ReadIntegerBlock(kRareAvatarClosingTags[part], &values) ||
        values.size() % 2u != 0u) {
        return 0;
    }
    unsigned int& total = AncientRareTotal(avatar->ancient_rare_cube, part);
    CompoundAvatarItemList& items =
        AncientRareItems(avatar->ancient_rare_cube, part);
    for (size_t index = 0; index < values.size(); index += 2u) {
        const int item_id = values[index];
        const int rate = values[index + 1u];
        if (item_id <= 0 || rate < 0 ||
            total > static_cast<unsigned int>(INT_MAX - rate)) {
            return 0;
        }
        total += static_cast<unsigned int>(rate);
        items.push_back(std::make_pair(item_id,
                                       static_cast<int>(total)));
    }
    return 1;
}

// IDA_EA: 0x8902F42
// IDA_NAME: _Z25getCompoundRareAvatarTypeRKSs
// DEMANGLED: getCompoundRareAvatarType(std::string const&)
int getCompoundRareAvatarType(const std::string& type) {
    return GetCompoundRareAvatarType(type);
}

// IDA_EA: 0x890308A
// IDA_NAME: _Z26getCompoundAvatarPartsTypeRKSs
// DEMANGLED: getCompoundAvatarPartsType(std::string const&)
int getCompoundAvatarPartsType(const std::string& type) {
    return GetCompoundAvatarPartType(type);
}

// IDA_EA: 0x89031D2
// IDA_NAME: _Z29importCompoundAvatarTableCorePKcS0_P22tagCompoundAvatarTable
// DEMANGLED: importCompoundAvatarTableCore(char const*,char const*,tagCompoundAvatarTable *)
int importCompoundAvatarTableCore(const char* directory,
                                  const char* filename,
                                  tagCompoundAvatarTable* table) {
    if (directory == 0 || filename == 0 || table == 0 ||
        !loadRDARScriptFile(directory, filename)) {
        return 3870;
    }
    CompoundAvatarRdarUnloadGuard unload_guard;

    tagCompoundAvatar parsed_avatar;
    parsed_avatar.Clean();
    int job = oldsrv::config::kCharacterJobInvalid;
    bool saw_character_type = false;
    bool saw_grade = false;
    bool saw_rare_rate = false;
    bool saw_upper_grade = false;
    bool saw_upper_rare_rate = false;
    bool saw_avatar[kCompoundAvatarPartCount] = {false};
    bool saw_material = false;
    bool saw_material_upper = false;
    bool saw_material_lower = false;
    bool saw_material_ancient = false;
    bool saw_material_master = false;
    bool saw_ancient_cube = false;

    while (1) {
        const strict_rdar::Token field = strict_rdar::ReadToken();
        if (field.type == DNF_TOK_EOF) {
            break;
        }
        if (field.type != DNF_TOK_TYPE) {
            return FailCompoundAvatar(
                filename, "expected top-level tag", field.text, 4200);
        }

        if (field.text == "[character type]") {
            std::string job_name;
            if (saw_character_type ||
                !strict_rdar::ReadString(&job_name)) {
                return FailCompoundAvatar(
                    filename, "invalid character type", field.text, 3885);
            }
            job = getCharacterJob(job_name.c_str());
            if (job < 0 || job >= oldsrv::config::kCharacterJobCount) {
                return FailCompoundAvatar(
                    filename, "character job out of range", field.text, 3890);
            }
            saw_character_type = true;
        } else if (field.text == "[grade]") {
            if (saw_grade ||
                !strict_rdar::ReadInteger(&parsed_avatar.grade) ||
                parsed_avatar.grade <= 0 || parsed_avatar.grade > 100) {
                return FailCompoundAvatar(
                    filename, "invalid grade", field.text, 3895);
            }
            saw_grade = true;
        } else if (field.text == "[rare rate]") {
            if (saw_rare_rate ||
                !ParseRateSection("[/rare rate]",
                                  &parsed_avatar.rare_rate_by_part)) {
                return FailCompoundAvatar(
                    filename, "invalid rare-rate table", field.text, 3912);
            }
            saw_rare_rate = true;
        } else if (field.text == "[upper grade]") {
            if (saw_upper_grade ||
                !strict_rdar::ReadInteger(&parsed_avatar.upper_grade) ||
                parsed_avatar.upper_grade <= parsed_avatar.grade) {
                return FailCompoundAvatar(
                    filename, "invalid upper grade", field.text, 3926);
            }
            saw_upper_grade = true;
        } else if (field.text == "[upper rare rate]") {
            if (saw_upper_rare_rate ||
                !ParseRateSection(
                    "[/upper rare rate]",
                    &parsed_avatar.upper_rare_rate_by_part)) {
                return FailCompoundAvatar(
                    filename, "invalid upper rare-rate table", field.text,
                    3939);
            }
            saw_upper_rare_rate = true;
        } else {
            const int part = GetAvatarBlockPart(field.text);
            if (part >= 0) {
                if (saw_avatar[part] ||
                    setCompoundAvatarData(
                        &parsed_avatar,
                        static_cast<ENUM_EQUIPMENTTYPE>(part)) != 1) {
                    return FailCompoundAvatar(
                        filename, "invalid avatar item block", field.text,
                        3953 + 8 * part);
                }
                saw_avatar[part] = true;
            } else if (field.text == "[ancient bind cube]") {
                if (saw_ancient_cube ||
                    !ParseAncientBindCube(&parsed_avatar)) {
                    return FailCompoundAvatar(
                        filename, "invalid ancient bind cube", field.text,
                        4189);
                }
                saw_ancient_cube = true;
            } else if (field.text == "[material]") {
                if (saw_material ||
                    !ParseMaterialSection(
                        "[/material]", &parsed_avatar.material_items)) {
                    return FailCompoundAvatar(
                        filename, "invalid material table", field.text, 4052);
                }
                saw_material = true;
            } else if (field.text == "[material_upper]") {
                if (saw_material_upper ||
                    !ParseMaterialSection(
                        "[/material_upper]",
                        &parsed_avatar.material_upper_items)) {
                    return FailCompoundAvatar(
                        filename, "invalid upper-material table", field.text,
                        4118);
                }
                saw_material_upper = true;
            } else if (field.text == "[material_lower]") {
                if (saw_material_lower ||
                    !ParseMaterialSection(
                        "[/material_lower]",
                        &parsed_avatar.material_lower_items)) {
                    return FailCompoundAvatar(
                        filename, "invalid lower-material table", field.text,
                        4141);
                }
                saw_material_lower = true;
            } else if (field.text == "[material_ancient]") {
                if (saw_material_ancient ||
                    !ParseMaterialSection(
                        "[/material_ancient]",
                        &parsed_avatar.ancient_rare_cube.common_items)) {
                    return FailCompoundAvatar(
                        filename, "invalid ancient-material table", field.text,
                        4164);
                }
                saw_material_ancient = true;
            } else if (field.text == "[material_master]") {
                if (saw_material_master ||
                    !ParseMaterialSection(
                        "[/material_master]",
                        &parsed_avatar.material_master_items)) {
                    return FailCompoundAvatar(
                        filename, "invalid master-material table", field.text,
                        4182);
                }
                saw_material_master = true;
            } else {
                return FailCompoundAvatar(
                    filename, "unknown top-level tag", field.text, 4201);
            }
        }
    }

    bool all_avatar_parts = true;
    for (int part = 0; part < kCompoundAvatarPartCount; ++part) {
        all_avatar_parts = all_avatar_parts && saw_avatar[part];
    }
    if (!saw_character_type || !saw_grade || !saw_rare_rate ||
        !saw_upper_grade || !saw_upper_rare_rate || !all_avatar_parts ||
        !saw_material || !saw_material_upper || !saw_material_master ||
        saw_material_lower != saw_material_ancient ||
        saw_material_ancient != saw_ancient_cube) {
        return FailCompoundAvatar(
            filename, "required block set is incomplete", std::string(),
            4202);
    }

    tagCompoundAvatarTable parsed_table;
    parsed_table.entries.resize(
        static_cast<size_t>(parsed_avatar.grade + 1));
    parsed_table.entries[static_cast<size_t>(parsed_avatar.grade)] =
        parsed_avatar;
    table[job].entries.swap(parsed_table.entries);
    return 0;
}

// IDA_EA: 0x8903EA7
// IDA_NAME: _Z25importCompoundAvatarTablePKcS0_P22tagCompoundAvatarTable
// DEMANGLED: importCompoundAvatarTable(char const*,char const*,tagCompoundAvatarTable *)
int importCompoundAvatarTable(const char* directory,
                              const char* filename,
                              tagCompoundAvatarTable* table) {
    if (directory == 0 || filename == 0 || table == 0) {
        return 4219;
    }

    STScriptFileList script_files;
    if (!LoadCompoundAvatarScriptListStrict(
            directory, filename, &script_files)) {
        return 4206;
    }
    const bool has_complete_job_list =
        script_files.size() ==
        static_cast<size_t>(oldsrv::config::kCharacterJobCount);
    if (!has_complete_job_list) {
        return 4206;
    }

    std::vector<tagCompoundAvatarTable> parsed(
        static_cast<size_t>(oldsrv::config::kCharacterJobCount));
    for (STScriptFileList::const_iterator it = script_files.begin();
         it != script_files.end(); ++it) {
        const int result = importCompoundAvatarTableCore(
            directory, it->second.c_str(), &parsed[0]);
        if (result != 0) {
            return result;
        }
    }

    for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
        if (parsed[static_cast<size_t>(job)].entries.empty() ||
            parsed[static_cast<size_t>(job)].getCompoundAvatarInfo(1) == 0) {
            return 4213;
        }
    }
    for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
        table[job].entries.swap(
            parsed[static_cast<size_t>(job)].entries);
    }
    return 0;
}
