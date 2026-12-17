#include "old_data/PVF/map/datamanager/stage_map_script.h"

#include "old_game/world/region/world_stage_map_scripts.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_data/PVF/data/datamanager/script_file_list.h"

#include <string.h>
#include <stdio.h>

#include <set>
#include <string>

namespace {

char g_stageMapScriptBaseDirectory[256] = {};

int RejectStageMapScript(const char* filename,
                         const std::string& tag,
                         const char* reason) {
    std::fprintf(stderr,
                 "[PVF][AdvanceAltarStageMap] import rejected file=%s "
                 "tag=%s reason=%s\n",
                 filename ? filename : "<null>",
                 tag.empty() ? "<none>" : tag.c_str(),
                 reason ? reason : "invalid-script");
    return 0;
}

}  // namespace

STScriptFileList g_stageMapScriptFileList;

// IDA_EA: 0x88A9E6C
// IDA_NAME: _Z18initStageMapScriptPcS_
// DEMANGLED: initStageMapScript(char *,char *)
int initStageMapScript(char* src, char* filename) {
    strncpy(g_stageMapScriptBaseDirectory, src, 0xFFu);
    g_stageMapScriptBaseDirectory[0xFF] = 0;
    const size_t length = strlen(g_stageMapScriptBaseDirectory);
    if (length != 0 &&
        g_stageMapScriptBaseDirectory[length - 1] != '\\' &&
        g_stageMapScriptBaseDirectory[length - 1] != '/') {
        memcpy(g_stageMapScriptBaseDirectory + length, "\\", 2u);
    }
    return loadRDARScriptListFile(&g_stageMapScriptFileList,
                                  g_stageMapScriptBaseDirectory,
                                  filename) == 1;
}

// IDA_EA: 0x88A9F28
// IDA_NAME: _Z20importStageMapScriptPN8stagemap14StageMapScriptEPKc
// DEMANGLED: importStageMapScript(stagemap::StageMapScript *,char const*)
int importStageMapScript(stagemap::StageMapScript* script,
                         const char* filename) {
    if (!script || !filename ||
        loadRDARScriptFile(g_stageMapScriptBaseDirectory, filename) != 1) {
        return 0;
    }

    script->clear();
    std::set<int> area_indexes;
    std::set<int> stage_indexes;
    bool saw_name = false;
    bool saw_map_image = false;
    bool saw_dungeon = false;

    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            break;
        }
        if (token.type != DNF_TOK_TYPE) {
            return RejectStageMapScript(filename, token.text,
                                        "expected-top-level-tag");
        }
        const std::string& tag = token.text;
        if (tag == "[name]") {
            if (saw_name || !strict_rdar::ReadString(&script->name) ||
                script->name.empty()) {
                return RejectStageMapScript(filename, tag,
                                            "invalid-or-duplicate-name");
            }
            saw_name = true;
        } else if (tag == "[map image]") {
            if (saw_map_image ||
                !strict_rdar::ReadString(&script->map_image) ||
                script->map_image.empty() ||
                !strict_rdar::ReadInteger(&script->map_image_index)) {
                return RejectStageMapScript(filename, tag,
                                            "invalid-or-duplicate-map-image");
            }
            saw_map_image = true;
        } else if (tag == "[dungeon]") {
            if (saw_dungeon ||
                !strict_rdar::ReadInteger(&script->dungeon_index)) {
                return RejectStageMapScript(filename, tag,
                                            "invalid-or-duplicate-dungeon");
            }
            saw_dungeon = true;
        } else if (tag == "[area]") {
            stagemap::AreaData area;
            area.clear();
            if (!strict_rdar::ReadInteger(&area.area_index) ||
                !area_indexes.insert(area.area_index).second) {
                return RejectStageMapScript(filename, tag,
                                            "invalid-or-duplicate-area");
            }
            std::set<int> district_indexes;
            bool saw_slot_image = false;
            bool saw_slot_type = false;
            bool saw_survival = false;
            bool district_open = false;
            bool district_has_image = false;
            stagemap::DistrictData district;
            district.clear();
            while (true) {
                const strict_rdar::Token area_token = strict_rdar::ReadToken();
                if (area_token.type != DNF_TOK_TYPE) {
                    return RejectStageMapScript(filename, area_token.text,
                                                "expected-area-tag");
                }
                const std::string& area_tag = area_token.text;
                if (area_tag == "[/area]") {
                    if (district_open || !saw_slot_image || !saw_slot_type ||
                        area.districts.empty()) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "incomplete-area");
                    }
                    script->areas.push_back(area);
                    break;
                } else if (area_tag == "[slot image]") {
                    if (saw_slot_image ||
                        !strict_rdar::ReadString(&area.area_name) ||
                        area.area_name.empty()) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "invalid-slot-image");
                    }
                    saw_slot_image = true;
                } else if (area_tag == "[slot type]") {
                    if (saw_slot_type) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "duplicate-slot-type");
                    }
                    saw_slot_type = true;
                    while (true) {
                        const strict_rdar::Token value = strict_rdar::ReadToken();
                        if (value.type == DNF_TOK_TYPE) {
                            if (value.text != "[/slot type]" ||
                                area.slot_types.empty()) {
                                return RejectStageMapScript(filename, value.text,
                                                            "invalid-slot-type-close");
                            }
                            break;
                        }
                        if (!strict_rdar::IsInteger(value)) {
                            return RejectStageMapScript(filename, area_tag,
                                                        "slot-type-needs-integer");
                        }
                        stagemap::SlotType slot_type;
                        slot_type.clear();
                        slot_type.slots[0] = value.integer_value;
                        for (int index = 1; index < 5; ++index) {
                            if (!strict_rdar::ReadInteger(&slot_type.slots[index])) {
                                return RejectStageMapScript(filename, area_tag,
                                                            "truncated-slot-type-row");
                            }
                        }
                        if (!area.slot_types.insert(std::make_pair(
                                slot_type.slots[0], slot_type)).second) {
                            return RejectStageMapScript(filename, area_tag,
                                                        "duplicate-slot-key");
                        }
                    }
                } else if (area_tag == "[district]") {
                    if (district_open) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "district-missing-stage");
                    }
                    district.clear();
                    if (!strict_rdar::ReadInteger(&district.district_index) ||
                        !district_indexes.insert(district.district_index).second) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "invalid-or-duplicate-district");
                    }
                    district_open = true;
                    district_has_image = false;
                } else if (area_tag == "[append image]") {
                    if (!district_open || district_has_image ||
                        !strict_rdar::ReadString(&district.slot_image) ||
                        district.slot_image.empty() ||
                        !strict_rdar::ReadInteger(&district.raw_14)) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "invalid-append-image");
                    }
                    district_has_image = true;
                } else if (area_tag == "[stage]") {
                    if (!district_open || !district_has_image) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "stage-without-district");
                    }
                    bool saw_stage = false;
                    while (true) {
                        const strict_rdar::Token value = strict_rdar::ReadToken();
                        if (value.type == DNF_TOK_TYPE) {
                            if (value.text != "[/stage]" || !saw_stage) {
                                return RejectStageMapScript(filename, value.text,
                                                            "invalid-stage-close");
                            }
                            break;
                        }
                        if (!strict_rdar::IsInteger(value)) {
                            return RejectStageMapScript(filename, area_tag,
                                                        "stage-needs-integer");
                        }
                        stagemap::StageData stage;
                        stage.clear();
                        stage.stage_index = value.integer_value;
                        if (!stage_indexes.insert(stage.stage_index).second ||
                            !strict_rdar::ReadInteger(&stage.raw_04) ||
                            !strict_rdar::ReadInteger(&stage.raw_08) ||
                            !strict_rdar::ReadInteger(&stage.raw_0c)) {
                            return RejectStageMapScript(filename, area_tag,
                                                        "invalid-or-truncated-stage");
                        }
                        district.stages.push_back(stage);
                        saw_stage = true;
                    }
                    area.districts.push_back(district);
                    district_open = false;
                } else if (area_tag == "[survival]") {
                    if (district_open || saw_survival ||
                        !strict_rdar::ReadInteger(&area.survival_stage_index) ||
                        !stage_indexes.insert(area.survival_stage_index).second ||
                        !strict_rdar::ReadType("[/survival]")) {
                        return RejectStageMapScript(filename, area_tag,
                                                    "invalid-survival-stage");
                    }
                    saw_survival = true;
                } else {
                    return RejectStageMapScript(filename, area_tag,
                                                "unknown-area-tag");
                }
            }
        } else {
            return RejectStageMapScript(filename, tag,
                                        "unknown-top-level-tag");
        }
    }
    if (!saw_name || !saw_map_image || script->areas.empty()) {
        return RejectStageMapScript(filename, "<eof>",
                                    "missing-required-section");
    }
    script->script_index = g_stageMapScriptFileList.GetIndex(filename);
    if (script->script_index < 0) {
        return RejectStageMapScript(filename, "<registry>",
                                    "unregistered-script");
    }
    return 1;
}
