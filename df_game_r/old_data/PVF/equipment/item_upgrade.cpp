#include "old_data/PVF/equipment/item_upgrade.h"

#include <time.h>
#include <cstdio>

#include "old_game/economy/equipment/item_amplifier_abi.h"
#include "old_game/economy/equipment/cn_lucky_upgrade_policy.h"
#include "old_data/PVF/common/rdar_script.h"
#include "common/manager/global_data.h"
#include "common/manager/mt_rand.h"

namespace cn_lucky_upgrade {
namespace {
Table& LoadedPolicy() {
    static Table table;
    return table;
}

struct ReadPolicyToken {
    bool operator()(Token& token) const {
        int integer = 0;
        float floating = 0.0f;
        std::string text;
        const DNFLEX_TOKEN type = ScanAll(&integer, &floating, &text);
        token = Token();
        token.value = integer;
        token.text = text;
        switch (type) {
        case DNF_TOK_EOF: token.kind = END; break;
        case DNF_TOK_DECIMAL: token.kind = INTEGER; break;
        case DNF_TOK_TYPE: token.kind = TAG; break;
        case DNF_TOK_STRING: token.kind = STRING; break;
        default: return false;
        }
        return true;
    }
};
}

bool ReloadPolicy() {
    // Called only by the existing startup script loader, never from a
    // gameplay packet. Missing/invalid data disables only lucky tickets.
    LoadedPolicy() = Table();
    if (!loadRDARScriptFile("", "etc/chn_lucky_enchant_deed.etc")) return false;
    Table parsed;
    const bool valid = Parse(ReadPolicyToken(), &parsed);
    unloadRDARScriptFile();
    if (valid) LoadedPolicy() = parsed;
    std::fprintf(stderr, "[CN_LUCKY_UPGRADE] policy=%s file=etc/chn_lucky_enchant_deed.etc\n",
                 valid ? "ready" : "invalid");
    return valid;
}

bool ResolveLoaded(int kind, int level, unsigned roll, int* new_level) {
    return Resolve(LoadedPolicy(), kind, level, roll, new_level);
}

bool DrawLoaded(int kind, int level, int* new_level) {
    static CMTRand random(static_cast<unsigned long>(::time(0)));
    const unsigned long inclusive_limit = 99u;
    return ResolveLoaded(kind, level, random.randInt(inclusive_limit), new_level);
}
bool ResolveSeparateLoaded(int level, unsigned roll, int* new_level) {
    return ResolveSeparate(LoadedPolicy(), level, roll, new_level);
}
bool DrawSeparateLoaded(int level, int* new_level) {
    static CMTRand random(static_cast<unsigned long>(::time(0)));
    return ResolveSeparateLoaded(level, random.randInt(99u), new_level);
}
}

// A-owned GlobalData storage, defined under the old data symbol.  B consumes
// it here but does not duplicate its provider.

namespace WongWork {

// IDA_EA: 0x85461C8
// IDA_NAME: _ZN8WongWork12CItemUpgradeC2Ev
// DEMANGLED: WongWork::CItemUpgrade::CItemUpgrade(void)
CItemUpgrade::CItemUpgrade()
    : CItemUpgradeTable(),
      IItemUpgrade(),
      random_limit_(100000u) {
    const unsigned long seed = static_cast<unsigned long>(::time(0));
    random_ = new CMTRand(seed);
    for (int index = 0; index <= 99; ++index) {
        random_->randInt(random_limit_);
    }
}

// IDA_EA: 0x85462C6
// IDA_NAME: _ZN8WongWork12CItemUpgradeD2Ev
// DEMANGLED: WongWork::CItemUpgrade::~CItemUpgrade()
CItemUpgrade::~CItemUpgrade() {
    delete random_;
    random_ = 0;
}

// IDA_EA: 0x8549148
// IDA_NAME: _ZNK8WongWork12CItemUpgrade28getUpgradeItemRepairCostRateEib
// DEMANGLED: WongWork::CItemUpgrade::getUpgradeItemRepairCostRate(int,bool)const
float CItemUpgrade::getUpgradeItemRepairCostRate(int upgrade,
                                                 bool has_ability) const {
    const upgrade_table_t* table = has_ability
        ? GlobalData::s_itemAmplifier_->getUpgradeInfoTable()
        : CItemUpgradeTable::getUpgradeInfoTable();
    return table->repair_cost_rates[upgrade];
}

// IDA_EA: 0x854919A
// IDA_NAME: _ZN8WongWork12CItemUpgrade17LoadUpgradeScriptEPKc
// DEMANGLED: WongWork::CItemUpgrade::LoadUpgradeScript(char const*)
int CItemUpgrade::LoadUpgradeScript(const char* filename) {
    const int result = CItemUpgradeTable::loadUpgradeScript(filename);
    if (result == 1 && !upgrade_infos.empty()) {
        cn_lucky_upgrade::ReloadPolicy();
    }
    return result == 1 && !upgrade_infos.empty() ? 1 : 0;
}

// IDA_EA: 0x85491B8
// IDA_NAME: _ZN8WongWork12CItemUpgrade29Load3rdChronicleUpgradeScriptEPKc
// DEMANGLED: WongWork::CItemUpgrade::Load3rdChronicleUpgradeScript(char const*)
int CItemUpgrade::Load3rdChronicleUpgradeScript(const char* filename) {
    if (upgrade_infos.empty()) {
        return 0;
    }

    const int result = CItemUpgradeTable::loadUpgradeScript(filename);
    return result == 1 && !upgrade_infos.empty() ? 1 : 0;
}

}  // namespace WongWork
