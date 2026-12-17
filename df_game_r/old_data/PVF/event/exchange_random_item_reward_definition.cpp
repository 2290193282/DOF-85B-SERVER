#include "old_data/PVF/event/exchange_random_item_reward_definition.h"

#include <set>

ExchangeRandomItemRewardRule::ExchangeRandomItemRewardRule()
    : exchange_rule(0), material_items() {}

void ExchangeRandomItemRewardScript::reset() {
    event_name.clear();
    script_file.clear();
    reward_rules.clear();
    send_mail.reset();
}

bool ExchangeRandomItemRewardScript::validate() const {
    if (event_name.empty() || script_file.empty() || reward_rules.empty()) {
        return false;
    }

    for (std::map<int, ExchangeRandomItemRewardRule>::const_iterator reward =
             reward_rules.begin();
         reward != reward_rules.end();
         ++reward) {
        if (reward->first <= 0 || reward->second.exchange_rule < 0 ||
            reward->second.material_items.empty()) {
            return false;
        }

        std::set<int> material_ids;
        for (std::vector<std::pair<int, int> >::const_iterator material =
                 reward->second.material_items.begin();
             material != reward->second.material_items.end();
             ++material) {
            if (material->first <= 0 || material->second <= 0 ||
                !material_ids.insert(material->first).second) {
                return false;
            }
        }
    }
    return true;
}

void ExchangeRandomItemRewardScript::swap(
    ExchangeRandomItemRewardScript& other) {
    event_name.swap(other.event_name);
    script_file.swap(other.script_file);
    reward_rules.swap(other.reward_rules);
    send_mail.swap(other.send_mail);
}

// CLIENT_IDA_EVIDENCE: ExchangeRandomItemRewardScript_Construct@0x02270000.
ExchangeRandomItemRewardScript::ExchangeRandomItemRewardScript()
    : InGameEventScript(), reward_rules(), send_mail() {
    reset();
}
