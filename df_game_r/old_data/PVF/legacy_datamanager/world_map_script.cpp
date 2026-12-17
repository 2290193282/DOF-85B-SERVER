#include "old_data/PVF/map/datamanager/world_map_script.h"

#include "old_game/world/region/world_value_types.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/script_initializers.h"
#include "old_data/PVF/data/datamanager/script_file_list.h"

#include <string.h>

#include <cctype>
#include <cstdio>
#include <string>
#include <utility>

extern STScriptFileList g_stDungeonScriptFileList;

namespace {

char g_worldMapScriptBaseDirectory[256] = {};

bool SameRegistryPath(const std::string& lhs, const char* rhs) {
    if (!rhs) {
        return false;
    }
    const std::string expected(rhs);
    if (lhs.size() != expected.size()) {
        return false;
    }
    for (std::string::size_type index = 0; index < lhs.size(); ++index) {
        unsigned char left = static_cast<unsigned char>(lhs[index]);
        unsigned char right = static_cast<unsigned char>(expected[index]);
        if (left == '\\') {
            left = '/';
        }
        if (right == '\\') {
            right = '/';
        }
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
}

bool HasOfficialSouthernDaleDungeonRegistry() {
    using namespace oldsrv::official_registry;

    const STScriptFileList::const_iterator entry =
        g_stDungeonScriptFileList.find(kSouthernDaleDungeonIndex);
    return entry != g_stDungeonScriptFileList.end() &&
           SameRegistryPath(entry->second,
                            SouthernDaleDungeonScriptPath());
}

const char* GetWorldMapClosingTag(const std::string& opening_tag) {
    if (opening_tag == "[dungeon]") return "[/dungeon]";
    if (opening_tag == "[hell quest]") return "[/hell quest]";
    if (opening_tag == "[hell freepass item]") {
        return "[/hell freepass item]";
    }
    if (opening_tag == "[item condition]") return "[/item condition]";
    if (opening_tag == "[minimap points]") return "[/minimap points]";
    return 0;
}

int ReportWorldMapTagFailure(const char* filename,
                             const char* actual_tag,
                             const char* expected_tag) {
    std::fprintf(stderr,
                 "[world-map-parser] unknown tag file=%s line=%d "
                 "tag=%s expected=%s token=%s\n",
                 filename ? filename : "<null>",
                 g_dnfLex.getLastLineNo(),
                 actual_tag ? actual_tag : "<eof>",
                 expected_tag ? expected_tag : "<none>",
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

void RestoreOfficialSouthernDaleWorldMap(WorldMapScript* script) {
    using namespace oldsrv::official_registry;

    if (!script || script->raw_00 != kSouthernDaleWorldMapIndex ||
        !HasOfficialSouthernDaleDungeonRegistry()) {
        return;
    }
    for (std::vector<WorldMapDungeon>::const_iterator dungeon =
             script->dungeons.begin();
         dungeon != script->dungeons.end(); ++dungeon) {
        if (dungeon->dungeon_index == kSouthernDaleDungeonIndex) {
            return;
        }
    }

    WorldMapDungeon dungeon;
    dungeon.dungeon_index = kSouthernDaleDungeonIndex;
    dungeon.area_index = -1;
    script->dungeons.push_back(dungeon);
    std::printf("SOUTHERN_DALE_WORLDMAP_FALLBACK: "
                "worldmap=%d dungeon=%d\n",
                kSouthernDaleWorldMapIndex,
                kSouthernDaleDungeonIndex);
}

}  // namespace

STScriptFileList g_worldMapScriptFileList;
STWorldmapPattern g_worldMapPatternTable[3][10];
STWorldmapPattern2ND g_worldMapPatternTable2ND[20];

// IDA_EA: 0x8AB000C
// IDA_NAME: _Z18initWorldMapScriptPcS_
// DEMANGLED: initWorldMapScript(char *,char *)
int initWorldMapScript(char* src, char* filename) {
    strncpy(g_worldMapScriptBaseDirectory, src, 0xFFu);
    g_worldMapScriptBaseDirectory[0xFF] = 0;
    const size_t length = strlen(g_worldMapScriptBaseDirectory);
    if (length != 0 &&
        g_worldMapScriptBaseDirectory[length - 1] != '\\' &&
        g_worldMapScriptBaseDirectory[length - 1] != '/') {
        memcpy(g_worldMapScriptBaseDirectory + length, "\\", 2u);
    }

    if (loadRDARScriptListFile(&g_worldMapScriptFileList,
                               g_worldMapScriptBaseDirectory,
                               filename) != 1) {
        return 0;
    }
    if (loadRDARScriptFile(g_worldMapScriptBaseDirectory,
                           "WorldMapPatternTable.tbl") != 1) {
        return 0;
    }

    std::string pattern;
    for (int map_type = 0;
         map_type <= 2 && ScanType(pattern, true) == 1;
         ++map_type) {
        for (int pattern_index = 0; pattern_index <= 9; ++pattern_index) {
            STWorldmapPattern& entry =
                g_worldMapPatternTable[map_type][pattern_index];
            entry.pattern = pattern;
            for (int coord = 0; coord <= 2; ++coord) {
                for (int axis = 0; axis <= 1; ++axis) {
                    const int value = ScanInt(static_cast<bool*>(0));
                    switch (coord * 2 + axis) {
                        case 0:
                            entry.raw_08 = value;
                            break;
                        case 1:
                            entry.raw_0c = value;
                            break;
                        case 2:
                            entry.raw_10 = value;
                            break;
                        case 3:
                            entry.raw_14 = value;
                            break;
                        case 4:
                            entry.raw_18 = value;
                            break;
                        case 5:
                            entry.raw_1c = value;
                            break;
                    }
                }
            }
        }
    }

    loadWorldMapCoordPattern();
    return 1;
}

// IDA_EA: 0x8AB0234
// IDA_NAME: _Z24loadWorldMapCoordPatternv
// DEMANGLED: loadWorldMapCoordPattern(void)
int loadWorldMapCoordPattern() {
    if (loadRDARScriptFile(g_worldMapScriptBaseDirectory,
                           "WorldMapPatternTable2ND.tbl") != 1) {
        return 0;
    }

    bool is_absolute = true;
    bool success = false;
    std::string text;
    for (int row = 0; row <= 19; ++row) {
        const int map_no =
            static_cast<int>(ScanAbsOrRel(is_absolute, text, success, true));
        if (!success) {
            break;
        }
        g_worldMapPatternTable2ND[row].map_no = map_no;
        for (int coord = 0; coord <= 2; ++coord) {
            for (int axis = 0; axis <= 1; ++axis) {
                const int value = ScanInt(static_cast<bool*>(0));
                memcpy(&g_worldMapPatternTable2ND[row]
                            .raw_04[(coord * 2 + axis) * sizeof(int)],
                       &value,
                       sizeof(value));
            }
        }
    }
    return success ? 1 : 0;
}

// IDA_EA: 0x8AB0388
// IDA_NAME: _Z20importWorldMapScriptP14WorldMapScriptPKc
// DEMANGLED: importWorldMapScript(WorldMapScript *,char const*)
int importWorldMapScript(WorldMapScript* script, const char* filename) {
    if (loadRDARScriptFile(g_worldMapScriptBaseDirectory, filename) != 1) {
        return 0;
    }

    script->clear();
    std::string tag;
    bool success = false;
    bool king_condition_seen = false;
    bool king_level_seen = false;
    bool tooltip_exception_seen = false;
    bool exercise_seen = false;
    bool quick_party_seen = false;
    bool festival_condition_seen = false;

    while (ScanType(tag, true) == 1) {
        const char* const closing_tag = GetWorldMapClosingTag(tag);
        if (tag == "[name]") {
            ScanStr(&script->name);
        } else if (tag == "[map image]") {
            ScanStr(&script->map_image);
            script->raw_10 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ui path]") {
            ScanStr(&script->ui_path);
        } else if (tag == "[dungeon]") {
            script->dungeons.clear();
            while (1) {
                const int dungeon_index = ScanInt(&success);
                if (!success) {
                    break;
                }

                WorldMapDungeon dungeon;
                dungeon.dungeon_index = dungeon_index;

                bool is_type = false;
                const int area_index =
                    ScanTypeOrInt(is_type, tag, success, true);
                if (!success) {
                    return 0;
                }
                if (is_type) {
                    if (tag != "[in progress]") return 0;
                    dungeon.map_index = 1;
                    dungeon.area_index = ScanInt(&success);
                    if (!success) return 0;
                } else {
                    dungeon.area_index = area_index;
                }
                script->dungeons.push_back(dungeon);
            }
        } else if (tag == "[hell dungeon]") {
            script->raw_20 =
                ScanInt(static_cast<bool*>(0)) != 0 ? 1 : 0;
        } else if (tag == "[hell quest]") {
            while (1) {
                const int quest = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->hell_dungeons.push_back(quest);
            }
        } else if (tag == "[hell freepass item]") {
            while (1) {
                const int item_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_count = ScanInt(&success);
                if (!success || item_index <= 0 || item_count <= 0) return 0;
                script->hell_quests.push_back(
                    std::make_pair(item_index, item_count));
            }
        } else if (tag == "[item condition]") {
            while (1) {
                const int item_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                if (item_index <= 0) return 0;
                script->freepass_items.push_back(item_index);
            }
        } else if (tag == "[minimap points]") {
            int value = ScanInt(&success);
            while (success) {
                int x = 0;
                int y = 0;
                for (int index = 0; index <= 1 && success; ++index) {
                    if (index != 0) {
                        y = value;
                    } else {
                        x = value;
                    }
                    value = ScanInt(&success);
                }
                script->item_conditions.push_back(std::make_pair(x, y));
            }
        } else if (tag == "[kinggoldenhorn kingsilverhorn condition]") {
            if (king_condition_seen) return 0;
            king_condition_seen = true;
            script->kinggoldenhorn_kingsilverhorn_condition = ScanInt(&success);
            if (!success) return 0;
            if (ScanType(tag, true) != 1 ||
                tag != "[/kinggoldenhorn kingsilverhorn condition]") return 0;
        } else if (tag == "[kinggoldenhorn kingsilverhorn allow level]") {
            if (king_level_seen) return 0;
            king_level_seen = true;
            script->kinggoldenhorn_kingsilverhorn_min_level = ScanInt(&success);
            if (!success) return 0;
            script->kinggoldenhorn_kingsilverhorn_max_level = ScanInt(&success);
            if (!success) return 0;
            if (script->kinggoldenhorn_kingsilverhorn_min_level < 0 ||
                script->kinggoldenhorn_kingsilverhorn_max_level <
                    script->kinggoldenhorn_kingsilverhorn_min_level) return 0;
            if (ScanType(tag, true) != 1 ||
                tag != "[/kinggoldenhorn kingsilverhorn allow level]") return 0;
        } else if (tag == "[tooltip exception list]") {
            if (tooltip_exception_seen) return 0;
            tooltip_exception_seen = true;
            int count = 0;
            while (true) {
                const int dungeon_index = ScanInt(&success);
                if (!success) break;
                script->tooltip_exception_dungeons.push_back(dungeon_index);
                ++count;
            }
            if (count == 0) return 0;
            if (g_dnfLex.getLastToken() != DNF_TOK_TYPE ||
                g_dnfLex.getLastTokenDataAsString() !=
                    "[/tooltip exception list]") return 0;
        } else if (tag == "[exercise]" || tag == "[quick party]") {
            bool& seen = tag == "[exercise]" ? exercise_seen : quick_party_seen;
            if (seen) return 0;
            seen = true;
            const int flag = ScanInt(&success);
            if (!success || (flag != 0 && flag != 1)) return 0;
            if (tag == "[exercise]") script->exercise = flag;
            else script->quick_party = flag;
            // These legacy client flags are scalar and have no closing token.
        } else if (tag == "[festival condition]") {
            if (festival_condition_seen) return 0;
            festival_condition_seen = true;
            int count = 0;
            while (true) {
                const int condition = ScanInt(&success);
                if (!success) break;
                script->festival_conditions.push_back(condition);
                ++count;
            }
            if (count == 0) return 0;
            if (g_dnfLex.getLastToken() != DNF_TOK_TYPE ||
                g_dnfLex.getLastTokenDataAsString() !=
                    "[/festival condition]") return 0;
        } else {
            return ReportWorldMapTagFailure(filename, tag.c_str(), 0);
        }
        if (closing_tag != 0 &&
            (g_dnfLex.getLastToken() != DNF_TOK_TYPE ||
             g_dnfLex.getLastTokenDataAsString() != closing_tag)) {
            return ReportWorldMapTagFailure(
                filename,
                g_dnfLex.getLastTokenDataAsString().c_str(),
                closing_tag);
        }
    }
    script->raw_00 = g_worldMapScriptFileList.FindIndexByFullScan(filename);
    RestoreOfficialSouthernDaleWorldMap(script);
    return 1;
}
