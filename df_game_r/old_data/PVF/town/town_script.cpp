#include "old_data/PVF/town/town_script.h"

#include <cstdio>
#include <cstring>

#include "common/config.h"
#include "common/manager/global_tools.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

char g_townScriptBaseDirectory[256];
STScriptFileList g_townScriptFileList;

namespace {

typedef std::map<int, TownPermissionSet> TownPermissionTable;

TownPermissionTable g_townPermissionTable;
std::map<int, TownGateSpawn> g_townGateSpawns;

bool ScanTownPermissionQuestList(
    std::vector<int32_t>* required_quest_ids) {
    if (!required_quest_ids) {
        return false;
    }
    required_quest_ids->clear();

    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == "[/need quest]" &&
                   !required_quest_ids->empty();
        }
        if (!strict_rdar::IsInteger(token) || token.integer_value <= 0) {
            return false;
        }
        required_quest_ids->push_back(token.integer_value);
    }
}

bool ScanTownPermissionLevel(int32_t* required_level) {
    if (!required_level) {
        return false;
    }
    int level = 0;
    if (!strict_rdar::ReadInteger(&level) || level < 0) {
        return false;
    }

    *required_level = level;
    return true;
}

bool ScanTownPermissionRequirement(
    TownPermissionRequirement* requirement,
    const char* closing_tag) {
    if (!requirement || !closing_tag) {
        return false;
    }

    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type != DNF_TOK_TYPE) {
            return false;
        }
        const std::string& tag = token.text;
        if (tag == closing_tag) {
            return true;
        }
        if (tag == "[need quest]") {
            if (!ScanTownPermissionQuestList(
                    &requirement->required_quest_ids)) {
                return false;
            }
        } else if (tag == "[need level]") {
            if (!ScanTownPermissionLevel(&requirement->required_level)) {
                return false;
            }
        } else {
            return false;
        }
    }
}

bool ScanTownPermissionBlock(TownPermissionSet* permission_set) {
    if (!permission_set) {
        return false;
    }

    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type != DNF_TOK_TYPE) {
            return false;
        }
        const std::string& tag = token.text;
        if (tag == "[/permission]") {
            return true;
        }
        if (tag == "[need quest]") {
            if (!ScanTownPermissionQuestList(
                    &permission_set->default_requirement
                         .required_quest_ids)) {
                return false;
            }
        } else if (tag == "[need level]") {
            if (!ScanTownPermissionLevel(
                    &permission_set->default_requirement.required_level)) {
                return false;
            }
        } else if (tag == "[exceptional character]") {
            std::string job_name;
            if (!strict_rdar::ReadString(&job_name)) {
                return false;
            }
            // Values inside the official town `[exceptional character]`
            // block are bare PVF strings such as `at swordman`.  The legacy
            // getCharacterJob() helper accepts bracketed type names (for
            // example `[at swordman]`) and therefore maps every valid town
            // exception to the synthetic common-job slot.  Use the bare-name
            // resolver that matches the actual town grammar.
            const int character_job = getCharacterJobToEnumValue(job_name);
            if (character_job < 0 ||
                character_job >= oldsrv::config::kCharacterJobCount ||
                permission_set->exceptional_requirements.find(character_job) !=
                    permission_set->exceptional_requirements.end()) {
                return false;
            }

            TownPermissionRequirement exceptional_requirement;
            if (!ScanTownPermissionRequirement(
                    &exceptional_requirement,
                    "[/exceptional character]")) {
                return false;
            }
            permission_set->exceptional_requirements.insert(
                std::make_pair(character_job, exceptional_requirement));
        } else if (tag == "[/exceptional character]") {
            // The official 0828 chn_shonan_holy.twn contains one orphaned
            // closing tag after repeating its default level.  The client
            // accepts that asset; retain the already parsed default rule.
            continue;
        } else {
            return false;
        }
    }
}

enum TownAreaValueMode {
    TOWN_AREA_VALUE_NONE = 0,
    TOWN_AREA_VALUE_MINIMAP,
    TOWN_AREA_VALUE_PRIVATE_STORE,
    TOWN_AREA_VALUE_NEED_LEVEL,
    TOWN_AREA_VALUE_NEED_QUEST,
    TOWN_AREA_VALUE_EXCEPTION_JOB,
    TOWN_AREA_VALUE_ROLE_DATA
};

bool ApplyTownAreaRole(const std::string& tag,
                       TownAreaType* area_type) {
    if (!area_type) return false;
    if (tag == "[normal]") {
        *area_type = TOWN_AREA_NORMAL;
    } else if (tag == "[gate]") {
        *area_type = TOWN_AREA_GATE;
    } else if (tag == "[fishing place]") {
        *area_type = TOWN_AREA_FISHING_PLACE;
    } else if (tag == "[pub]") {
        *area_type = TOWN_AREA_PUB;
    } else if (tag == "[dungeon gate]") {
        *area_type = TOWN_AREA_DUNGEON_GATE;
    } else if (tag == "[safe zone against a]") {
        *area_type = TOWN_AREA_SAFE_ZONE_AGAINST_A;
    } else if (tag == "[safe zone against b]") {
        *area_type = TOWN_AREA_SAFE_ZONE_AGAINST_B;
    } else if (tag == "[safe zone]" || tag == "[couple room]" ||
               tag == "[housing]") {
        *area_type = TOWN_AREA_NORMAL;
    } else {
        return false;
    }
    return true;
}

bool ScanTownAreaBodyCn(TownAreaScript* area,
                        TownPermissionSet* town_permission,
                        bool* has_town_permission,
                        const char* filename) {
    if (!area || !town_permission || !has_town_permission) return false;

    TownPermissionSet area_permission;
    TownPermissionRequirement* active_requirement =
        &area_permission.default_requirement;
    bool has_area_permission = false;
    bool saw_area_role = false;
    bool need_quest_has_value = false;
    TownAreaValueMode mode = TOWN_AREA_VALUE_NONE;
    std::vector<int> minimap_values;

    for (;;) {
        int integer_value = 0;
        float float_value = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token =
            ScanAll(&integer_value, &float_value, &text);
        if (filename && std::strcmp(filename, "SilverCrown.twn") == 0) {
            std::fprintf(stderr,
                         "[PVF][TownToken] file=%s area=%d token=%d text=%s "
                         "integer=%d mode=%d role=%d\n",
                         filename,
                         area->area_index,
                         static_cast<int>(token),
                         text.empty() ? "<empty>" : text.c_str(),
                         integer_value,
                         static_cast<int>(mode),
                         saw_area_role ? 1 : 0);
        }

        if (token == DNF_TOK_TYPE) {
            if (text == "[/area]") {
                if (!saw_area_role || mode == TOWN_AREA_VALUE_NEED_LEVEL ||
                    mode == TOWN_AREA_VALUE_EXCEPTION_JOB ||
                    mode == TOWN_AREA_VALUE_PRIVATE_STORE ||
                    (mode == TOWN_AREA_VALUE_NEED_QUEST &&
                     !need_quest_has_value)) {
                    return false;
                }
                if (has_area_permission &&
                    (!*has_town_permission ||
                     area->area_type == TOWN_AREA_GATE)) {
                    *town_permission = area_permission;
                    *has_town_permission = true;
                }
                return true;
            }
            if (text == "[permission]") {
                has_area_permission = true;
                active_requirement = &area_permission.default_requirement;
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[/permission]") {
                active_requirement = &area_permission.default_requirement;
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[need level]") {
                mode = TOWN_AREA_VALUE_NEED_LEVEL;
                continue;
            }
            if (text == "[need quest]") {
                active_requirement->required_quest_ids.clear();
                need_quest_has_value = false;
                mode = TOWN_AREA_VALUE_NEED_QUEST;
                continue;
            }
            if (text == "[/need quest]") {
                if (mode != TOWN_AREA_VALUE_NEED_QUEST ||
                    !need_quest_has_value) {
                    return false;
                }
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[exceptional character]") {
                mode = TOWN_AREA_VALUE_EXCEPTION_JOB;
                continue;
            }
            if (text == "[/exceptional character]") {
                active_requirement = &area_permission.default_requirement;
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[minimap rect]") {
                minimap_values.clear();
                mode = TOWN_AREA_VALUE_MINIMAP;
                continue;
            }
            if (text == "[/minimap rect]") {
                if (mode != TOWN_AREA_VALUE_MINIMAP ||
                    minimap_values.empty() ||
                    minimap_values.size() % 4u != 0u) {
                    return false;
                }
                for (std::size_t offset = 0;
                     offset < minimap_values.size();
                     offset += 4u) {
                    T_Rect rect;
                    rect.left = minimap_values[offset];
                    rect.right = minimap_values[offset + 1u];
                    rect.top = minimap_values[offset + 2u];
                    rect.bottom = minimap_values[offset + 3u];
                    area->minimap_rects.push_back(rect);
                }
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[use private store]") {
                mode = TOWN_AREA_VALUE_PRIVATE_STORE;
                continue;
            }
            if (ApplyTownAreaRole(text, &area->area_type)) {
                if (saw_area_role) return false;
                saw_area_role = true;
                mode = TOWN_AREA_VALUE_ROLE_DATA;
                continue;
            }
            return false;
        }

        if (token == DNF_TOK_STRING) {
            if (mode == TOWN_AREA_VALUE_EXCEPTION_JOB) {
                const int character_job = getCharacterJobToEnumValue(text);
                if (character_job < 0 ||
                    character_job >= oldsrv::config::kCharacterJobCount ||
                    area_permission.exceptional_requirements.find(character_job) !=
                        area_permission.exceptional_requirements.end()) {
                    return false;
                }
                active_requirement =
                    &area_permission.exceptional_requirements.insert(
                        std::make_pair(character_job,
                                       TownPermissionRequirement())).first->second;
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[minimap rect]" &&
                mode == TOWN_AREA_VALUE_NONE && minimap_values.empty()) {
                mode = TOWN_AREA_VALUE_MINIMAP;
                continue;
            }
            if (text == "[/minimap rect]" &&
                mode == TOWN_AREA_VALUE_MINIMAP &&
                !minimap_values.empty() &&
                minimap_values.size() % 4u == 0u) {
                for (std::size_t offset = 0;
                     offset < minimap_values.size();
                     offset += 4u) {
                    T_Rect rect;
                    rect.left = minimap_values[offset];
                    rect.right = minimap_values[offset + 1u];
                    rect.top = minimap_values[offset + 2u];
                    rect.bottom = minimap_values[offset + 3u];
                    area->minimap_rects.push_back(rect);
                }
                minimap_values.clear();
                mode = TOWN_AREA_VALUE_NONE;
                continue;
            }
            if (text == "[use private store]" &&
                mode == TOWN_AREA_VALUE_NONE) {
                mode = TOWN_AREA_VALUE_PRIVATE_STORE;
                continue;
            }
            // In the target CN NKPI archive, structural section tags are
            // DNF_TOK_TYPE, while minimap/private-store controls and the known
            // area-role tags are DNF_TOK_STRING. Accept only this closed
            // vocabulary in its legal state; all other strings fail closed.
            if (mode == TOWN_AREA_VALUE_NONE && !saw_area_role &&
                ApplyTownAreaRole(text, &area->area_type)) {
                saw_area_role = true;
                mode = TOWN_AREA_VALUE_ROLE_DATA;
                continue;
            }
            return false;
        }

        if (token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL) {
            if (mode == TOWN_AREA_VALUE_MINIMAP) {
                minimap_values.push_back(integer_value);
            } else if (mode == TOWN_AREA_VALUE_PRIVATE_STORE) {
                area->private_store_enabled = integer_value != 0;
                mode = TOWN_AREA_VALUE_NONE;
            } else if (mode == TOWN_AREA_VALUE_NEED_LEVEL) {
                if (integer_value < 0) return false;
                active_requirement->required_level = integer_value;
                mode = TOWN_AREA_VALUE_NONE;
            } else if (mode == TOWN_AREA_VALUE_NEED_QUEST) {
                if (integer_value <= 0) return false;
                active_requirement->required_quest_ids.push_back(integer_value);
                need_quest_has_value = true;
            } else if (mode == TOWN_AREA_VALUE_ROLE_DATA) {
                area->linked_area_indices.push_back(integer_value);
            } else {
                return false;
            }
            continue;
        }
        return false;
    }
}

}  // namespace

// IDA_EA: 0x86D1D46
// IDA_NAME: _ZN14TownAreaScript5clearEv
// DEMANGLED: TownAreaScript::clear(void)
TownAreaScript* TownAreaScript::clear() {
    area_index = -1;
    area_name = "";
    area_type = TOWN_AREA_NORMAL;
    minimap_rects.clear();
    linked_area_indices.clear();
    private_store_enabled = 1;
    return this;
}

// IDA_EA: 0x86D1D9A
// IDA_NAME: _ZN14TownAreaScriptC2Ev
// DEMANGLED: TownAreaScript::TownAreaScript(void)
TownAreaScript::TownAreaScript()
    : area_name(), minimap_rects(), linked_area_indices() {
    clear();
}

// IDA_EA: 0x86D28F6
// IDA_NAME: _ZN14TownAreaScriptD2Ev
// DEMANGLED: TownAreaScript::~TownAreaScript()
TownAreaScript::~TownAreaScript() {}

// IDA_EA: 0x86D296A
// IDA_NAME: _ZN14TownAreaScriptC2ERKS_
// DEMANGLED: TownAreaScript::TownAreaScript(TownAreaScript const&)
TownAreaScript::TownAreaScript(const TownAreaScript& rhs)
    : area_index(rhs.area_index),
      area_name(rhs.area_name),
      area_type(rhs.area_type),
      minimap_rects(rhs.minimap_rects),
      linked_area_indices(rhs.linked_area_indices),
      private_store_enabled(rhs.private_store_enabled) {}

// IDA_EA: 0x86D2A1A
// IDA_NAME: _ZN14TownAreaScriptaSERKS_
// DEMANGLED: TownAreaScript::operator=(TownAreaScript const&)
TownAreaScript& TownAreaScript::operator=(const TownAreaScript& rhs) {
    area_index = rhs.area_index;
    area_name = rhs.area_name;
    area_type = rhs.area_type;
    minimap_rects = rhs.minimap_rects;
    linked_area_indices = rhs.linked_area_indices;
    private_store_enabled = rhs.private_store_enabled;
    return *this;
}

// IDA_EA: 0x86D1E2E
// IDA_NAME: _ZN10TownScript5clearEv
// DEMANGLED: TownScript::clear(void)
TownScript* TownScript::clear() {
    town_index = 0;
    town_name = "";
    entering_title = "";
    cutscene_image = "";
    entering_title_next = "";
    cutscene_image_value = 0;
    dungeon_what_must_be_cleared = -1;
    server_dungeon_what_must_be_cleared = -1;
    areas.clear();
    town_script_path = "";
    need_quest = 0;
    limit_level = need_quest;
    return this;
}

// IDA_EA: 0x86D1F04
// IDA_NAME: _ZN10TownScriptC2Ev
// DEMANGLED: TownScript::TownScript(void)
TownScript::TownScript()
    : town_name(),
      entering_title(),
      cutscene_image(),
      entering_title_next(),
      areas(),
      town_script_path() {
    clear();
}

// IDA_EA: 0x86D2AB8
// IDA_NAME: _ZN10TownScriptD2Ev
// DEMANGLED: TownScript::~TownScript()
TownScript::~TownScript() {}

// IDA_EA: 0x8AAD9EC
// IDA_NAME: _Z14initTownScriptPcS_
// DEMANGLED: initTownScript(char *,char *)
int initTownScript(char* src, char* filename) {
    g_townPermissionTable.clear();
    g_townGateSpawns.clear();
    std::strncpy(g_townScriptBaseDirectory, src, 0x100u);
    if (g_townScriptBaseDirectory[
            std::strlen(g_townScriptBaseDirectory) - 1] != '\\' &&
        g_townScriptBaseDirectory[
            std::strlen(g_townScriptBaseDirectory) - 1] != '/') {
        const std::size_t length = std::strlen(g_townScriptBaseDirectory);
        std::memcpy(g_townScriptBaseDirectory + length, "\\", 2u);
    }
    return loadRDARScriptListFile(&g_townScriptFileList,
                                  g_townScriptBaseDirectory,
                                  filename) == 1;
}

// IDA_EA: 0x8AADAA8
// IDA_NAME: _Z16importTownScriptP10TownScriptPKc
// DEMANGLED: importTownScript(TownScript *,char const*)
int importTownScript(TownScript* script, const char* filename) {
    if (loadRDARScriptFile(g_townScriptBaseDirectory, filename) != 1) {
        return 0;
    }

    script->clear();
    getDirectoryPath(script->town_script_path,
                     "%s%s",
                     g_townScriptBaseDirectory,
                     filename);

    std::string tag;
    TownAreaScript area;
    bool success = false;
    bool has_permission_block = false;
    TownPermissionSet permission_set;
    while (ScanType(tag, true) == 1) {
        if (tag == "[name]") {
            ScanStr(&script->town_name);
        } else if (tag == "[entering title]") {
            ScanStr(&script->entering_title);
        } else if (tag == "[entering title next]") {
            ScanStr(&script->entering_title_next);
        } else if (tag == "[cutscene image]") {
            ScanStr(&script->cutscene_image);
            script->cutscene_image_value = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[dungeon what must be cleared]") {
            script->dungeon_what_must_be_cleared =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[only server parsing dungeon what must be cleared]") {
            script->server_dungeon_what_must_be_cleared =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[area]") {
            area.clear();
            area.area_index = ScanInt(static_cast<bool*>(0));
            if (area.area_index < 0 || ScanStr(&area.area_name) != 1 ||
                area.area_name.empty() ||
                !ScanTownAreaBodyCn(&area,
                                    &permission_set,
                                    &has_permission_block,
                                    filename)) {
                std::fprintf(stderr,
                             "[PVF][Town] area body rejected file=%s area=%d\n",
                             filename ? filename : "<null>",
                             area.area_index);
                return 0;
            }
            script->areas[area.area_index] = area;
        } else if (tag == "[permission]") {
            TownPermissionSet top_level_permission;
            if (!ScanTownPermissionBlock(&top_level_permission)) {
                return 0;
            }
            if (!has_permission_block) {
                permission_set = top_level_permission;
                has_permission_block = true;
            }
        } else if (tag == "[limit level]") {
            script->limit_level = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[need quest]") {
            script->need_quest = ScanInt(&success);
            if (!success) {
                return 0;
            }
        }
    }

    script->town_index = g_townScriptFileList.FindIndexByFullScan(filename);
    if (filename && std::strcmp(filename, "SilverCrown.twn") == 0) {
        for (std::map<int, TownAreaScript>::const_iterator parsed_area =
                 script->areas.begin();
             parsed_area != script->areas.end();
             ++parsed_area) {
            std::fprintf(stderr,
                         "[PVF][Town] loaded file=%s area=%d type=%d path=%s\n",
                         filename,
                         parsed_area->first,
                         static_cast<int>(parsed_area->second.area_type),
                         parsed_area->second.area_name.c_str());
        }
    }
    if (has_permission_block) {
        script->limit_level =
            permission_set.default_requirement.required_level;
        script->need_quest =
            permission_set.default_requirement.required_quest_ids.empty()
                ? 0
                : permission_set.default_requirement.required_quest_ids[0];
        g_townPermissionTable[script->town_index] = permission_set;
    } else {
        g_townPermissionTable.erase(script->town_index);
    }
    TownGateSpawn gate_spawn = {0, 0, 0};
    if (ResolveTownGateSpawn(*script, &gate_spawn)) {
        g_townGateSpawns[script->town_index] = gate_spawn;
    } else {
        g_townGateSpawns.erase(script->town_index);
    }
    return 1;
}

bool GetTownGateSpawn(int town_index, TownGateSpawn* spawn) {
    if (!spawn) return false;
    const std::map<int, TownGateSpawn>::const_iterator found =
        g_townGateSpawns.find(town_index);
    if (found == g_townGateSpawns.end()) return false;
    *spawn = found->second;
    return true;
}

const TownPermissionRequirement* GetTownPermissionRequirement(
    int town_index,
    int character_job) {
    TownPermissionTable::const_iterator found =
        g_townPermissionTable.find(town_index);
    if (found == g_townPermissionTable.end()) {
        return 0;
    }
    return found->second.select(character_job);
}
