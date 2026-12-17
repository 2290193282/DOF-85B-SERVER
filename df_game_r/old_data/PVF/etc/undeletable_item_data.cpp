#include "old_data/PVF/etc/undeletable_item_data.h"

#include "old_data/PVF/common/dnf_lex.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_data/PVF/data/data_manager.h"

namespace {

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

}  // namespace

UndeletableItemScript::UndeletableItemScript()
    : item_ids_() {}

int UndeletableItemScript::loadScript(const CDataManager& data_manager) {
    if (loadRDARScriptFile("Etc/", "chn_undeletable_item.etc") != 1) {
        return 0;
    }
    RdarUnloadGuard unload_guard;

    if (!strict_rdar::ReadType("[undeletable item]")) {
        return 0;
    }

    std::set<int32_t> parsed;
    while (1) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            if (token.text != "[/undeletable item]") {
                return 0;
            }
            break;
        }
        if (!strict_rdar::IsInteger(token) || token.integer_value <= 0 ||
            !parsed.insert(token.integer_value).second) {
            return 0;
        }
    }
    if (parsed.empty() || !strict_rdar::ReadEndOfFile()) {
        return 0;
    }

    for (std::set<int32_t>::const_iterator it = parsed.begin();
         it != parsed.end(); ++it) {
        if (data_manager.find_item(*it) == 0) {
            return 0;
        }
    }

    item_ids_.swap(parsed);
    return 1;
}

void UndeletableItemScript::clear() {
    item_ids_.clear();
}

bool UndeletableItemScript::isUndeletable(int32_t item_id) const {
    return item_ids_.find(item_id) != item_ids_.end();
}
