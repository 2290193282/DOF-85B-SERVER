#include "old_data/PVF/etc/arad_title_change_script.h"

#include <map>
#include <string>
#include <utility>

#include "old_data/PVF/common/rdar_script.h"


namespace arad_title_change {
namespace {

typedef std::map<int32_t, MaterialRule> MaterialTable;
typedef std::map<int32_t, SourceRule> SourceTable;

MaterialTable& Materials() {
    static MaterialTable table;
    return table;
}

SourceTable& Sources() {
    static SourceTable table;
    return table;
}

bool& LoadedFlag() {
    static bool loaded = false;
    return loaded;
}

// Reads (item id, rate/weight) integer pairs until the closing tag.
bool ReadIntPairs(const char* closing_tag,
                  std::vector<std::pair<int32_t, int32_t> >* values) {
    while (1) {
        bool is_type = false;
        bool success = false;
        std::string token;
        const int key = ScanTypeOrInt(is_type, token, success, true);
        if (!success) return false;
        if (is_type) return token == closing_tag && !values->empty();

        const int value = ScanInt(&success);
        if (!success || key <= 0 || value < 0) return false;
        values->push_back(std::make_pair(key, value));
    }
}

// Reads bare positive integers until the closing tag.
bool ReadIntList(const char* closing_tag, std::vector<int32_t>* values) {
    while (1) {
        bool is_type = false;
        bool success = false;
        std::string token;
        const int value = ScanTypeOrInt(is_type, token, success, true);
        if (!success) return false;
        if (is_type) return token == closing_tag;
        if (value <= 0) return false;
        values->push_back(value);
    }
}

bool ParseMaterialGroup(MaterialRule* rule) {
    int seen_fields = 0;
    std::string tag;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/title change item id]") {
            return (seen_fields & 0x3) == 0x3;
        }
        if (tag == "[success rate]") {
            bool success = false;
            rule->success_rate = ScanInt(&success);
            if (!success || rule->success_rate < 0 ||
                rule->success_rate > 10000 || (seen_fields & 0x1) != 0) {
                return false;
            }
            seen_fields |= 0x1;
        } else if (tag == "[resource title item]") {
            std::vector<std::pair<int32_t, int32_t> > pairs;
            if ((seen_fields & 0x2) != 0 ||
                !ReadIntPairs("[/resource title item]", &pairs)) {
                return false;
            }
            for (std::vector<std::pair<int32_t, int32_t> >::const_iterator it =
                     pairs.begin();
                 it != pairs.end(); ++it) {
                if (it->second > 10000) return false;
                MaterialResource resource;
                resource.source_item_id = it->first;
                resource.rate_override = it->second;
                rule->resources.push_back(resource);
            }
            seen_fields |= 0x2;
        } else if (tag == "[final title item id]") {
            if ((seen_fields & 0x4) != 0 ||
                !ReadIntList("[/final title item id]",
                             &rule->final_item_ids)) {
                return false;
            }
            seen_fields |= 0x4;
        } else {
            return false;
        }
    }
    return false;
}

bool ParseSourceGroup(SourceRule* rule) {
    std::string tag;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/resource title item id]") {
            return !rule->success_items.empty() &&
                   !rule->failure_items.empty();
        }
        std::vector<Outcome>* target = 0;
        const char* closing_tag = 0;
        if (tag == "[success title item]") {
            target = &rule->success_items;
            closing_tag = "[/success title item]";
        } else if (tag == "[fail title item]") {
            target = &rule->failure_items;
            closing_tag = "[/fail title item]";
        } else {
            return false;
        }
        if (!target->empty()) return false;
        std::vector<std::pair<int32_t, int32_t> > pairs;
        if (!ReadIntPairs(closing_tag, &pairs)) return false;
        for (std::vector<std::pair<int32_t, int32_t> >::const_iterator it =
                 pairs.begin();
             it != pairs.end(); ++it) {
            if (it->second <= 0) return false;
            Outcome outcome;
            outcome.item_id = it->first;
            outcome.weight = it->second;
            target->push_back(outcome);
        }
    }
    return false;
}

bool ImportMainScript(const char* filename, MaterialTable* output) {
    if (!loadRDARScriptFile("", filename)) return false;

    MaterialTable parsed;
    bool valid = true;
    std::string tag;
    while (valid && ScanType(tag, true) == 1) {
        if (tag != "[title change item id]") {
            valid = false;
            break;
        }
        bool success = false;
        MaterialRule rule;
        rule.material_item_id = ScanInt(&success);
        if (!success || rule.material_item_id <= 0 ||
            !ParseMaterialGroup(&rule) ||
            !parsed.insert(
                 std::make_pair(rule.material_item_id, rule)).second) {
            valid = false;
        }
    }
    unloadRDARScriptFile();

    if (!valid || parsed.empty()) return false;
    output->swap(parsed);
    return true;
}

bool ImportSubScript(const char* filename, SourceTable* output) {
    if (!loadRDARScriptFile("", filename)) return false;

    SourceTable parsed;
    bool valid = true;
    std::string tag;
    while (valid && ScanType(tag, true) == 1) {
        if (tag != "[resource title item id]") {
            valid = false;
            break;
        }
        bool success = false;
        SourceRule rule;
        rule.source_item_id = ScanInt(&success);
        if (!success || rule.source_item_id <= 0 ||
            !ParseSourceGroup(&rule) ||
            !parsed.insert(
                 std::make_pair(rule.source_item_id, rule)).second) {
            valid = false;
        }
    }
    unloadRDARScriptFile();

    if (!valid || parsed.empty()) return false;
    output->swap(parsed);
    return true;
}

}  // namespace

bool ImportAradTitleChangeScripts(const char* main_filename,
                                  const char* sub_filename) {
    MaterialTable materials;
    SourceTable sources;
    if (!ImportMainScript(main_filename, &materials) ||
        !ImportSubScript(sub_filename, &sources)) {
        return false;
    }
    Materials().swap(materials);
    Sources().swap(sources);
    LoadedFlag() = true;
    return true;
}

bool IsLoaded() {
    return LoadedFlag();
}

const MaterialRule* FindMaterialRule(int32_t material_item_id) {
    if (!LoadedFlag()) return 0;
    MaterialTable::const_iterator found = Materials().find(material_item_id);
    return found == Materials().end() ? 0 : &found->second;
}

const SourceRule* FindSourceRule(int32_t source_item_id) {
    if (!LoadedFlag()) return 0;
    SourceTable::const_iterator found = Sources().find(source_item_id);
    return found == Sources().end() ? 0 : &found->second;
}

int32_t GetSuccessRate(const MaterialRule& material, int32_t source_item_id) {
    for (std::vector<MaterialResource>::const_iterator it =
             material.resources.begin();
         it != material.resources.end(); ++it) {
        if (it->source_item_id == source_item_id) {
            return it->rate_override != 0 ? it->rate_override
                                          : material.success_rate;
        }
    }
    return -1;
}

}  // namespace arad_title_change
