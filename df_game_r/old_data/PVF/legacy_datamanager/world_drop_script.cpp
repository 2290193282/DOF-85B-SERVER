#include "old_data/PVF/map/datamanager/world_drop_script.h"

#include "old_game/world/region/world_value_types.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "infra/log/format/trace.h"

#include <limits.h>
#include <stdio.h>

#include <string>
#include <algorithm>
#include <set>


namespace {

enum {
    kWorldDropMaximumIndex = 200,
    kWorldDropMaximumChunkCount = 256
};

struct WorldDropScriptToken {
    WorldDropScriptToken() : type(DNF_TOK_ERROR), integer(0), text() {}

    DNFLEX_TOKEN type;
    int integer;
    std::string text;
};

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

WorldDropScriptToken ReadToken() {
    WorldDropScriptToken token;
    float floating = 0.0f;
    token.type = ScanAll(&token.integer, &floating, &token.text);
    return token;
}

bool IsInteger(const WorldDropScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsTag(const WorldDropScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadInteger(int* output) {
    const WorldDropScriptToken token = ReadToken();
    if (output == 0 || !IsInteger(token)) {
        return false;
    }
    *output = token.integer;
    return true;
}

bool FailWorldDrop(const char* filename,
                   const char* reason,
                   int row_index,
                   int chunk_index) {
    fprintf(stderr,
            "[PVF][WorldDrop] schema invalid: file=%s reason=%s "
            "row=%d chunk=%d\n",
            filename != 0 ? filename : "<null>",
            reason != 0 ? reason : "unknown",
            row_index,
            chunk_index);
    return false;
}

bool ParseWorldDrop(WorldDropInfo* parsed, const char* filename) {
    if (!IsTag(ReadToken(), "[world drop]")) {
        return FailWorldDrop(filename, "missing [world drop]", -1, -1);
    }

    bool seen[kWorldDropMaximumIndex + 1] = {false};
    int row_count = 0;
    while (1) {
        const WorldDropScriptToken first = ReadToken();
        if (IsTag(first, "[/world drop]")) {
            break;
        }
        if (!IsInteger(first)) {
            return FailWorldDrop(filename,
                                 "expected world index or closing tag",
                                 -1,
                                 -1);
        }

        const int world_index = first.integer;
        if (world_index < 1 || world_index > kWorldDropMaximumIndex ||
            seen[world_index]) {
            return FailWorldDrop(filename,
                                 "world index is out of range or duplicated",
                                 world_index,
                                 -1);
        }

        // The legacy field immediately after the level is present in all CN
        // rows and is zero in the DNF12 release.  The official generator
        // consumes it, then projects the sum of the following weights into
        // WorldDropInfo::drop_rate_or_total_weight.  Parse and validate the
        // field instead of silently stepping over it; it is not a new ABI
        // member because its official runtime projection is the weight sum.
        int legacy_script_value = 0;
        if (!ReadInteger(&legacy_script_value) || legacy_script_value < 0) {
            return FailWorldDrop(filename,
                                 "invalid legacy row value",
                                 world_index,
                                 -1);
        }

        WorldDropInfo& info = parsed[world_index];
        info.item_chunks.clear();
        info.total_weight = 0;
        int chunk_count = 0;
        while (1) {
            int item_id = 0;
            if (!ReadInteger(&item_id)) {
                return FailWorldDrop(filename,
                                     "expected item id or -1 sentinel",
                                     world_index,
                                     chunk_count);
            }
            if (item_id == -1) {
                break;
            }
            if (item_id < 0 || chunk_count >= kWorldDropMaximumChunkCount) {
                return FailWorldDrop(filename,
                                     "invalid item id or too many chunks",
                                     world_index,
                                     chunk_count);
            }

            int weight = 0;
            if (!ReadInteger(&weight) || weight < 0 ||
                info.total_weight > INT_MAX - weight) {
                return FailWorldDrop(filename,
                                     "invalid or overflowing item weight",
                                     world_index,
                                     chunk_count);
            }

            WorldDropItemChunck chunk;
            chunk.item_id = item_id;
            chunk.weight = weight;
            info.item_chunks.push_back(chunk);
            info.total_weight += weight;
            ++chunk_count;
        }

        info.drop_rate_or_total_weight = info.total_weight;
        seen[world_index] = true;
        ++row_count;
    }

    if (row_count != kWorldDropMaximumIndex) {
        return FailWorldDrop(filename,
                             "world table must contain indexes 1 through 200",
                             row_count,
                             -1);
    }
    for (int index = 1; index <= kWorldDropMaximumIndex; ++index) {
        if (!seen[index]) {
            return FailWorldDrop(filename,
                                 "world table has a missing index",
                                 index,
                                 -1);
        }
    }
    if (ReadToken().type != DNF_TOK_EOF) {
        return FailWorldDrop(filename,
                             "trailing token after [/world drop]",
                             -1,
                             -1);
    }
    return true;
}

}  // namespace


// IDA_EA: 0x89022BE
// IDA_NAME: _Z15ImportWorldDropP13WorldDropInfoPKc
// DEMANGLED: ImportWorldDrop(WorldDropInfo *,char const*)
int ImportWorldDrop(WorldDropInfo* world_drop_info, const char* filename) {
    if (world_drop_info == 0 || filename == 0 ||
        !loadRDARScriptFile("", filename)) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "ImportWorldDrop",
                              0xD36,
                              "ERROR : %s ",
                              filename != 0 ? filename : "<null>");
        return 0;
    }
    RdarUnloadGuard unload_guard;

    WorldDropInfo parsed[kWorldDropMaximumIndex + 1];
    for (int index = 0; index <= kWorldDropMaximumIndex; ++index) {
        parsed[index].drop_rate_or_total_weight = 0;
        parsed[index].total_weight = 0;
    }
    if (!ParseWorldDrop(parsed, filename)) {
        return 0;
    }

    // Commit only after the complete section and physical EOF have validated.
    // A malformed reload therefore cannot leave a half-written live table.
    for (int index = 0; index <= kWorldDropMaximumIndex; ++index) {
        world_drop_info[index].drop_rate_or_total_weight =
            parsed[index].drop_rate_or_total_weight;
        world_drop_info[index].total_weight = parsed[index].total_weight;
        world_drop_info[index].item_chunks.swap(parsed[index].item_chunks);
    }
    return 1;
}

int ImportWorldDropDungeonMaterials(WorldDropDungeonMaterialTable* table,
                                   const char* filename) {
    if (!table || !filename || !loadRDARScriptFile("", filename)) {
        return 0;
    }
    RdarUnloadGuard unload_guard;
    WorldDropDungeonMaterialTable parsed;
    int version = 0;
    if (!IsTag(ReadToken(), "[cn12 regional materials]") ||
        !ReadInteger(&version) || version != 1 ||
        !IsTag(ReadToken(), "[legacy materials]")) {
        return FailWorldDrop(filename, "invalid CN12 material header", -1, -1);
    }
    while (true) {
        const WorldDropScriptToken token = ReadToken();
        if (IsTag(token, "[/legacy materials]")) break;
        if (!IsInteger(token) || token.integer <= 0 ||
            parsed.legacy_item_ids.size() >= 32u ||
            std::find(parsed.legacy_item_ids.begin(), parsed.legacy_item_ids.end(),
                      token.integer) != parsed.legacy_item_ids.end()) {
            return FailWorldDrop(filename, "invalid legacy material ID", -1, -1);
        }
        parsed.legacy_item_ids.push_back(token.integer);
    }
    if (parsed.legacy_item_ids.empty()) return 0;
    std::set<int> seen_regions;
    while (true) {
        const WorldDropScriptToken token = ReadToken();
        if (IsTag(token, "[/cn12 regional materials]")) break;
        WorldDropDungeonMaterialRule rule = {};
        int dungeon_count = 0;
        if (!IsTag(token, "[region]") ||
            !ReadInteger(&rule.region_index) || rule.region_index <= 0 ||
            rule.region_index > 65535 || !seen_regions.insert(rule.region_index).second ||
            !ReadInteger(&rule.item_id) || rule.item_id <= 0 ||
            std::find(parsed.legacy_item_ids.begin(), parsed.legacy_item_ids.end(),
                      rule.item_id) != parsed.legacy_item_ids.end() ||
            !ReadInteger(&rule.missing_slot_weight) || rule.missing_slot_weight <= 0 ||
            rule.missing_slot_weight > 100000 ||
            !ReadInteger(&dungeon_count) || dungeon_count <= 0 || dungeon_count > 256 ||
            parsed.dungeons.size() + static_cast<unsigned>(dungeon_count) > 1024u) {
            return FailWorldDrop(filename, "invalid CN12 region rule", -1, -1);
        }
        for (int index = 0; index < dungeon_count; ++index) {
            int dungeon = 0;
            if (!ReadInteger(&dungeon) || dungeon <= 0 || dungeon > 65535 ||
                !parsed.dungeons.insert(std::make_pair(dungeon, rule)).second) {
                return FailWorldDrop(filename, "invalid or duplicate CN12 dungeon", dungeon, index);
            }
        }
        if (!IsTag(ReadToken(), "[/region]")) return 0;
    }
    if (parsed.dungeons.empty() || ReadToken().type != DNF_TOK_EOF) return 0;
    table->legacy_item_ids.swap(parsed.legacy_item_ids);
    table->dungeons.swap(parsed.dungeons);
    return 1;
}
