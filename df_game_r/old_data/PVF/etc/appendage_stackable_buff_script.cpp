#include "old_data/PVF/etc/appendage_stackable_buff_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <utility>

namespace appendage_stackable_buff {
namespace {

enum ParsedTokenType {
    kParsedString = 0,
    kParsedInteger = 1,
    kParsedTag = 2,
};

const char* const kAllowedStatusNames[] = {
    "physical attack",
    "physical defense",
    "magical attack",
    "magical defense",
    "fire attack",
    "stuck resistance",
    "jump power",
    "attack speed",
    "move speed",
    "all activestatus resistance",
    "stuck",
    "physical critical hit",
    "magical critical hit",
    "water attack",
    "all elemental resistance",
    "equipment physical defense",
    "equipment magical defense",
    "cast speed",
    "dark attack",
    "light attack",
    "equipment physical attack",
    "equipment magical attack",
};

bool IsAllowedStatusName(const std::string& status_name) {
    for (size_t index = 0u;
         index < sizeof(kAllowedStatusNames) / sizeof(kAllowedStatusNames[0]);
         ++index) {
        if (status_name == kAllowedStatusNames[index]) {
            return true;
        }
    }
    return false;
}

bool ReadStatChanges(std::vector<StatChange>* output) {
    if (!output) {
        return false;
    }
    std::vector<StatChange> parsed;
    while (true) {
        int token_type = -1;
        int unused_value = 0;
        std::string token_text;
        if (!ScanAnyData(token_type, token_text, unused_value, true)) {
            return false;
        }
        if (token_type == kParsedTag) {
            if (token_text != "[/stat change]" || parsed.empty()) {
                return false;
            }
            output->swap(parsed);
            return true;
        }
        if (token_type != kParsedString ||
            (token_text != "+" && token_text != "-")) {
            return false;
        }

        bool success = false;
        StatChange change;
        change.sign = token_text == "+" ? 1 : -1;
        change.value = ScanInt(&success);
        if (!success || ScanStr(&change.status_name) != 1 ||
            !IsAllowedStatusName(change.status_name)) {
            return false;
        }
        parsed.push_back(change);
    }
}

}  // namespace

StatChange::StatChange() : sign(0), value(0), status_name() {}

BuffDefinition::BuffDefinition() : index(-1), stat_changes() {}

Script::Script() : buffs_() {}

void Script::clear() {
    buffs_.clear();
}

int Script::loadScript(const char* filename) {
    if (!filename || !loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::map<int32_t, BuffDefinition> parsed;
    std::string tag;
    while (ScanType(tag, true) == 1) {
        if (tag != "[buff]") {
            return 0;
        }

        BuffDefinition buff;
        if (ScanType(tag, true) != 1 || tag != "[index]") {
            return 0;
        }
        bool success = false;
        buff.index = ScanInt(&success);
        if (!success || buff.index < 0 ||
            buff.index != static_cast<int32_t>(parsed.size()) ||
            ScanType(tag, true) != 1 || tag != "[stat change]" ||
            !ReadStatChanges(&buff.stat_changes) ||
            ScanType(tag, true) != 1 || tag != "[/buff]" ||
            !parsed.insert(std::make_pair(buff.index, buff)).second) {
            return 0;
        }
    }
    if (parsed.size() != 28u) {
        return 0;
    }
    buffs_.swap(parsed);
    return 1;
}

const BuffDefinition* Script::find(int index) const {
    const std::map<int32_t, BuffDefinition>::const_iterator found =
        buffs_.find(index);
    return found == buffs_.end() ? 0 : &found->second;
}

size_t Script::size() const {
    return buffs_.size();
}

}  // namespace appendage_stackable_buff
