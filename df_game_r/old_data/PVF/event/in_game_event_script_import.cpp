#include "old_data/PVF/event/in_game_event_script_import.h"
#include "old_data/PVF/event/action_mail_script.h"

#include "old_game/activity/schedule/event_value_types.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string>
#include <utility>

namespace {

bool LastExchangeRewardTokenIs(const char* expected) {
    return g_dnfLex.getLastToken() == DNF_TOK_TYPE &&
           g_dnfLex.getLastTokenDataAsString() == expected;
}

bool ParseExchangeRewardMaterialList(
    ExchangeRandomItemRewardRule* rule) {
    if (!rule) {
        return false;
    }

    int item_id = 0;
    while (ScanInt(&item_id) == 1) {
        int quantity = 0;
        if (ScanInt(&quantity) != 1) {
            return false;
        }
        rule->material_items.push_back(std::make_pair(item_id, quantity));
    }
    return LastExchangeRewardTokenIs("[/material]") &&
           !rule->material_items.empty();
}

bool ParseExchangeRandomItemRewardBlock(
    std::map<int, ExchangeRandomItemRewardRule>* reward_rules) {
    if (!reward_rules) {
        return false;
    }

    int reward_item_id = 0;
    if (ScanInt(&reward_item_id) != 1) {
        return false;
    }

    std::string tag;
    if (ScanType(tag, true) != 1 || tag != "[exchange rule]") {
        return false;
    }

    ExchangeRandomItemRewardRule rule;
    if (ScanInt(&rule.exchange_rule) != 1 ||
        ScanType(tag, true) != 1 || tag != "[material]" ||
        !ParseExchangeRewardMaterialList(&rule) ||
        ScanType(tag, true) != 1 || tag != "[/random reward item]") {
        return false;
    }

    return reward_rules->insert(std::make_pair(reward_item_id, rule)).second;
}

}  // namespace

// IDA_EA: 0x8981539
// IDA_NAME: _Z22importAttendanceScriptP16AttendanceScriptPKc
// DEMANGLED: importAttendanceScript(AttendanceScript *,char const*)
int importAttendanceScript(AttendanceScript* script,
                           const char* filename) {
    if (!loadRDARScriptFile("Event/", filename)) {
        return 0;
    }

    std::string tag;
    bool success = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/event]") {
            return 1;
        }
        if (tag == "[title]") {
            ScanStr(&script->event_name);
        } else if (tag == "[explain]") {
            ScanStr(&script->script_file);
        } else if (tag == "[db table]") {
            ScanStr(&script->db_table_name);
        } else if (tag == "[fatigue]") {
            script->fatigue_condition = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[reward explain]") {
            ScanStr(&script->attend_mail_text);
        } else if (tag == "[final reward explain]") {
            ScanStr(&script->final_mail_text);
        } else if (tag == "[reward]") {
            while (true) {
                const int day = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_id = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->reward_items_by_day.push_back(
                    std::make_pair(day, item_id));
            }
        } else if (tag == "[final day condition]") {
            script->final_day_condition = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[final reward]") {
            script->final_reward_item.first = ScanInt(static_cast<bool*>(0));
            script->final_reward_item.second = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[send mail]") {
            (void)importActionMailScript(&script->mail_data);
        } else if (tag == "[msg overbtn]") {
            ScanStr(&script->mail_title);
        }
    }

    return success ? 1 : 0;
}

// CLIENT_IDA_EVIDENCE: ImportExchangeRandomItemRewardScript@0x0226EC40.
int importExchangeRandomItemRewardScript(
    ExchangeRandomItemRewardScript* script,
    const char* filename) {
    if (!script || !filename || !loadRDARScriptFile("Event/", filename)) {
        return 0;
    }

    ExchangeRandomItemRewardScript candidate;
    std::string tag;
    bool event_open = false;
    bool title_seen = false;
    bool explain_seen = false;
    bool send_mail_seen = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[event]") {
            if (event_open) {
                return 0;
            }
            event_open = true;
            continue;
        }
        if (tag == "[/event]") {
            if (!event_open || !title_seen || !explain_seen ||
                !send_mail_seen ||
                !candidate.validate() ||
                g_dnfLex.getToken() != DNF_TOK_EOF) {
                return 0;
            }
            script->swap(candidate);
            return 1;
        }
        if (!event_open) {
            return 0;
        }
        if (tag == "[title]") {
            if (title_seen || ScanStr(&candidate.event_name) != 1) {
                return 0;
            }
            title_seen = true;
        } else if (tag == "[explain]") {
            if (explain_seen || ScanStr(&candidate.script_file) != 1) {
                return 0;
            }
            explain_seen = true;
        } else if (tag == "[random reward item]") {
            if (!ParseExchangeRandomItemRewardBlock(
                    &candidate.reward_rules)) {
                return 0;
            }
        } else if (tag == "[send mail]") {
            if (send_mail_seen ||
                importExchangeRandomItemRewardMailScript(
                    &candidate.send_mail) != 1) {
                return 0;
            }
            send_mail_seen = true;
        } else {
            return 0;
        }
    }

    return 0;
}
