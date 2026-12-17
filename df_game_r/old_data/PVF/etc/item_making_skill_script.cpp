#include "old_data/PVF/etc/item_making_skill_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

#include <limits.h>
#include <string>
#include <utility>


// IDA_EA: 0x891B84C
// IDA_NAME: _ZN21stUpgradeWithCompoundC2Ev
// DEMANGLED: stUpgradeWithCompound::stUpgradeWithCompound(void)
stUpgradeWithCompound::stUpgradeWithCompound() {
    clear();
}

// IDA_EA: 0x891B860
// IDA_NAME: _ZN21stUpgradeWithCompound5clearEv
// DEMANGLED: stUpgradeWithCompound::clear(void)
stUpgradeWithCompound* stUpgradeWithCompound::clear() {
    min_compound_value = 0;
    max_compound_value = 0;
    compound_exp = 0;
    compound_range = 0;
    min_upgrade_value = 0;
    max_upgrade_value = 0;
    upgrade_exp = 0;
    upgrade_range = 0;
    return this;
}

// IDA_EA: 0x8370FF2
// IDA_NAME: _ZN17stItemMakingSkillC2Ev
// DEMANGLED: stItemMakingSkill::stItemMakingSkill(void)
stItemMakingSkill::stItemMakingSkill()
    : upgrade_with_compound(),
      exp_limits() {
    clear();
}

// IDA_EA: 0x837105A
// IDA_NAME: _ZN17stItemMakingSkill5clearEv
// DEMANGLED: stItemMakingSkill::clear(void)
stItemMakingSkill* stItemMakingSkill::clear() {
    upgrade_with_compound.clear();
    exp_limits.clear();
    itemmaking_exp_min = 0;
    itemmaking_exp_max = 0;
    itemmaking_level_limit = 0;
    return this;
}

// IDA_EA: 0x837DCE2
// IDA_NAME: _ZN17stItemMakingSkillD2Ev
// DEMANGLED: stItemMakingSkill::~stItemMakingSkill()
stItemMakingSkill::~stItemMakingSkill() {}

// IDA_EA: 0x890F564
// IDA_NAME: _Z21ImportItemMakingSkillPKcR17stItemMakingSkill
// DEMANGLED: ImportItemMakingSkill(char const*,stItemMakingSkill &)
int ImportItemMakingSkill(const char* filename, stItemMakingSkill& script) {
    if (!filename || !loadRDARScriptFile("", filename)) {
        return 10142;
    }

    stItemMakingSkill parsed;
    if (!strict_rdar::ReadType("[itemmaking exp limit]")) {
        return 10143;
    }

    while (1) {
        const strict_rdar::Token exp_token = strict_rdar::ReadToken();
        if (exp_token.type == DNF_TOK_TYPE) {
            if (exp_token.text != "[/itemmaking exp limit]") {
                return 10144;
            }
            break;
        }
        if (!strict_rdar::IsInteger(exp_token)) {
            return 10145;
        }

        int level_limit = 0;
        if (!strict_rdar::ReadInteger(&level_limit)) {
            return 10162;
        }
        parsed.exp_limits.push_back(
            std::make_pair(exp_token.integer_value, level_limit));
    }

    if (!strict_rdar::ReadType("[itemmaking exp]") ||
        !strict_rdar::ReadInteger(&parsed.itemmaking_exp_min)) {
        return 10171;
    }
    if (!strict_rdar::ReadInteger(&parsed.itemmaking_exp_max)) {
        return 10175;
    }
    if (!strict_rdar::ReadType("[itemmaking level limit]") ||
        !strict_rdar::ReadInteger(&parsed.itemmaking_level_limit)) {
        return 10181;
    }
    if (!strict_rdar::ReadType("[upgrade with compound]")) {
        return 10182;
    }

    while (1) {
        const strict_rdar::Token compound_type = strict_rdar::ReadToken();
        if (compound_type.type == DNF_TOK_TYPE) {
            if (compound_type.text != "[/upgrade with compound]") {
                return 10183;
            }
            break;
        }
        if (!strict_rdar::IsInteger(compound_type) ||
            parsed.upgrade_with_compound.find(compound_type.integer_value) !=
                parsed.upgrade_with_compound.end()) {
            return 10184;
        }

        stUpgradeWithCompound row;
        if (!strict_rdar::ReadInteger(&row.min_compound_value)) {
            return 10195;
        }
        if (!strict_rdar::ReadInteger(&row.max_compound_value)) {
            return 10199;
        }
        if (!strict_rdar::ReadInteger(&row.compound_exp)) {
            return 10203;
        }
        if (!strict_rdar::ReadInteger(&row.min_upgrade_value)) {
            return 10209;
        }
        if (!strict_rdar::ReadInteger(&row.max_upgrade_value)) {
            return 10213;
        }
        if (!strict_rdar::ReadInteger(&row.upgrade_exp)) {
            return 10217;
        }

        const long long compound_range =
            1000LL * (static_cast<long long>(row.max_compound_value) -
                      row.min_compound_value) +
            999LL;
        const long long upgrade_range =
            1000LL * (static_cast<long long>(row.max_upgrade_value) -
                      row.min_upgrade_value) +
            999LL;
        if (compound_range < INT_MIN || compound_range > INT_MAX ||
            upgrade_range < INT_MIN || upgrade_range > INT_MAX) {
            return 10218;
        }
        row.compound_range = static_cast<int32_t>(compound_range);
        row.upgrade_range = static_cast<int32_t>(upgrade_range);
        parsed.upgrade_with_compound.insert(
            std::make_pair(compound_type.integer_value, row));
    }

    if (!strict_rdar::ReadEndOfFile()) {
        return 10219;
    }

    script.upgrade_with_compound.swap(parsed.upgrade_with_compound);
    script.exp_limits.swap(parsed.exp_limits);
    script.itemmaking_exp_min = parsed.itemmaking_exp_min;
    script.itemmaking_exp_max = parsed.itemmaking_exp_max;
    script.itemmaking_level_limit = parsed.itemmaking_level_limit;
    return 0;
}
