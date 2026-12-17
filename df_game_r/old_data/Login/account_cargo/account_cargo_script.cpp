#include "old_data/Login/account_cargo/account_cargo_script.h"
#include "old_data/Login/account_cargo/account_cargo_upgrade_policy.h"

#include "old_data/PVF/common/rdar_script.h"

#include <string>
#include <utility>
#include <vector>

namespace {

class AccountCargoScriptUnloadGuard {
public:
    ~AccountCargoScriptUnloadGuard() { unloadRDARScriptFile(); }
};

const int kNoAccountCargoItem = -1;

}  // namespace

// IDA_DATA: 0x8E09360 dir__10
// The original object is the empty directory string immediately preceding the
// importer tag strings.  It has exactly one xref: loadRDARScriptFile below.
extern "C" const char dir__10[] = "";

// IDA_EA: 0x8372442
// IDA_NAME: _ZN18AccountCargoScript5clearEv
// DEMANGLED: AccountCargoScript::clear(void)
int AccountCargoScript::clear() {
    required_level = 0;
    required_item = 0;
    upgrade_infos.clear();
    return 0;
}

// IDA_EA: 0x8372480
// IDA_NAME: _ZN18AccountCargoScriptC2Ev
// DEMANGLED: AccountCargoScript::AccountCargoScript(void)
AccountCargoScript::AccountCargoScript()
    : upgrade_infos() {
    clear();
}

// IDA_EA: 0x837D9EC
// IDA_NAME: _ZN18AccountCargoScriptD2Ev
// DEMANGLED: AccountCargoScript::~AccountCargoScript()
AccountCargoScript::~AccountCargoScript() {}

// IDA_EA: 0x88C8056
// IDA_NAME: _ZN18AccountCargoScript13GetCreateInfoEv
// DEMANGLED: AccountCargoScript::GetCreateInfo(void)
UpgradeInfo* AccountCargoScript::GetCreateInfo() {
    std::map<int, UpgradeInfo>::iterator it = upgrade_infos.begin();
    if (it != upgrade_infos.end()) {
        return &it->second;
    }
    return 0;
}

// IDA_EA: 0x88C80BA
// IDA_NAME: _ZN18AccountCargoScript18GetCurrUpgradeInfoEi
// DEMANGLED: AccountCargoScript::GetCurrUpgradeInfo(int)
UpgradeInfo* AccountCargoScript::GetCurrUpgradeInfo(int capacity) {
    std::map<int, UpgradeInfo>::iterator it = upgrade_infos.find(capacity);
    if (it != upgrade_infos.end()) {
        return &it->second;
    }
    return 0;
}

// IDA_EA: 0x88C8124
// IDA_NAME: _ZN18AccountCargoScript18GetNextUpgradeInfoEi
// DEMANGLED: AccountCargoScript::GetNextUpgradeInfo(int)
UpgradeInfo* AccountCargoScript::GetNextUpgradeInfo(int capacity) {
    std::map<int, UpgradeInfo>::iterator it = upgrade_infos.find(capacity);
    if (it == upgrade_infos.end()) {
        return 0;
    }

    std::map<int, UpgradeInfo>::iterator next = it;
    ++next;
    if (next != upgrade_infos.end()) {
        return &next->second;
    }
    return 0;
}

// IDA_EA: 0x88C7E80
// IDA_NAME: _Z24importAccountCargoScriptP18AccountCargoScriptPKc
// DEMANGLED: importAccountCargoScript(AccountCargoScript *,char const*)
int importAccountCargoScript(AccountCargoScript* script, const char* filename) {
    if (!script || !filename || !loadRDARScriptFile(dir__10, filename)) {
        return 0;
    }
    AccountCargoScriptUnloadGuard unload;

    AccountCargoScript candidate;

    std::string tag;
    bool success = false;
    bool saw_required_level = false;
    bool saw_legacy_required_item = false;
    bool saw_upgrade_info = false;
    bool saw_end = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[required level]") {
            if (saw_required_level || saw_legacy_required_item ||
                saw_upgrade_info) {
                return 0;
            }
            candidate.required_level = ScanInt(&success);
            if (!success || candidate.required_level < 0) {
                return 0;
            }
            saw_required_level = true;
        } else if (tag == "[required item]") {
            if (!saw_required_level || saw_legacy_required_item ||
                saw_upgrade_info) {
                return 0;
            }
            candidate.required_item = ScanInt(&success);
            if (!success) {
                return 0;
            }
            saw_legacy_required_item = true;
        } else if (tag == "[upgrade info]") {
            if (!saw_required_level || saw_upgrade_info) {
                return 0;
            }
            std::vector<int> values;
            while (1) {
                bool is_type = false;
                bool token_success = false;
                std::string token;
                const int value =
                    ScanTypeOrInt(is_type, token, token_success, true);
                if (!token_success) {
                    return 0;
                }
                if (is_type) {
                    if (token != "[/upgrade info]") {
                        return 0;
                    }
                    break;
                }
                values.push_back(value);
            }

            if (values.empty()) {
                return 0;
            }

            // DNF12 removed [required item] and made each row six columns.
            // A legacy file still owns that tag and can have either four or
            // five columns.  Never guess when a legacy payload is divisible
            // by both widths: accepting one interpretation would silently
            // assign another row's capacity as a cash-item id.
            const bool has_tier_required_item = !saw_legacy_required_item;
            bool has_cash_upgrade_item = false;
            if (has_tier_required_item) {
                if (values.size() % 6u != 0u) {
                    return 0;
                }
            } else {
                const bool is_legacy_four_column =
                    values.size() % 4u == 0u;
                const bool is_legacy_five_column =
                    values.size() % 5u == 0u;
                if (is_legacy_four_column == is_legacy_five_column) {
                    return 0;
                }
                has_cash_upgrade_item = is_legacy_five_column;
            }

            const std::vector<int>::size_type stride = has_tier_required_item
                ? 6u
                : (has_cash_upgrade_item ? 5u : 4u);
            for (std::vector<int>::size_type i = 0;
                 i < values.size(); i += stride) {
                UpgradeInfo info;
                info.capacity = values[i];
                info.money_limit = values[i + 1];
                info.required_item_id = has_tier_required_item
                    ? values[i + 2]
                    : candidate.required_item;
                info.required_item_count = values[
                    i + (has_tier_required_item ? 3u : 2u)];
                info.required_gold = values[
                    i + (has_tier_required_item ? 4u : 3u)];
                info.cash_upgrade_item_id = has_tier_required_item
                    ? values[i + 5]
                    : (has_cash_upgrade_item ? values[i + 4] : -1);
                const bool required_item_is_valid =
                    info.required_item_count > 0
                        ? info.required_item_id > 0
                        : (!has_tier_required_item ||
                           info.required_item_id == kNoAccountCargoItem);
                const bool cash_item_is_valid =
                    info.cash_upgrade_item_id == kNoAccountCargoItem ||
                    info.cash_upgrade_item_id > 0;
                account_cargo_upgrade::Cost cost = {
                    info.required_item_id, info.required_item_count,
                    info.required_gold, info.cash_upgrade_item_id};
                if (info.capacity <= 0 || info.money_limit < 0 ||
                    info.required_item_count < 0 || info.required_gold < 0 ||
                    !required_item_is_valid || !cash_item_is_valid ||
                    !account_cargo_upgrade::NormalizeCost(
                        info.capacity, cost, 0, 0, 0) ||
                    !candidate.upgrade_infos.insert(
                         std::make_pair(info.capacity, info)).second) {
                    return 0;
                }
            }
            saw_upgrade_info = true;
        } else if (tag == "[account cargo end]") {
            saw_end = true;
            break;
        } else {
            return 0;
        }
    }

    int trailing_integer = 0;
    float trailing_float = 0.0f;
    std::string trailing_text;
    if (!saw_required_level || !saw_upgrade_info || !saw_end ||
        candidate.upgrade_infos.empty() ||
        ScanAll(&trailing_integer, &trailing_float, &trailing_text) !=
            DNF_TOK_EOF) {
        return 0;
    }

    script->required_level = candidate.required_level;
    script->required_item = candidate.required_item;
    script->upgrade_infos.swap(candidate.upgrade_infos);
    return 1;
}
