#include "old_data/PVF/event/object_bring_up_rule.h"

#include "old_data/PVF/event/action_mail_script.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string>
#include <utility>
#include <vector>


typedef char ObjectBringUpRule_Size_Must_Be_0x0c[
    (sizeof(ObjectBringUpScript::ObjectBringUpRule) == 0x0c) ? 1 : -1];

// IDA_EA: 0x8985DD4
// IDA_NAME: _ZN19ObjectBringUpScript17ObjectBringUpRuleC2Ev
// DEMANGLED: ObjectBringUpScript::ObjectBringUpRule::ObjectBringUpRule(void)
ObjectBringUpScript::ObjectBringUpRule::ObjectBringUpRule() {
    reset();
}

// IDA_EA: 0x8985DE8
// IDA_NAME: _ZN19ObjectBringUpScript17ObjectBringUpRule5resetEv
// DEMANGLED: ObjectBringUpScript::ObjectBringUpRule::reset(void)
ObjectBringUpScript::ObjectBringUpRule* ObjectBringUpScript::ObjectBringUpRule::reset() {
    value_00 = -1;
    value_04 = -1;
    value_08 = -1;
    return this;
}

// IDA_EA: 0x8983E48
// IDA_NAME: _Z30importObjectBringUpEventScriptP19ObjectBringUpScriptPKc
// DEMANGLED: importObjectBringUpEventScript(ObjectBringUpScript *,char const*)
int importObjectBringUpEventScript(ObjectBringUpScript* script,
                                   const char* filename) {
    if (!script || !filename || !loadRDARScriptFile("Event/", filename)) {
        return 0;
    }

    std::string tag;
    bool success = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[event]") {
            continue;
        } else if (tag == "[/event]") {
            return 1;
        } else if (tag == "[title]") {
            if (ScanStr(&script->event_name) != 1) {
                return 0;
            }
        } else if (tag == "[explain]") {
            if (ScanStr(&script->script_file) != 1) {
                return 0;
            }
        } else if (tag == "[db table]") {
            if (ScanStr(&script->value_08) != 1) {
                return 0;
            }
        } else if (tag == "[material item]") {
            if (ScanType(tag, true) != 1 || tag != "[exchange rule]") {
                return 0;
            }
            script->flag_0c = static_cast<uint8_t>(ScanInt(&success));
            if (!success) {
                return 0;
            }

            bool has_material_item = false;
            while (1) {
                bool is_type = false;
                std::string closing_tag;
                const int value = ScanTypeOrInt(
                    is_type, closing_tag, success, true);
                if (!success) {
                    return 0;
                }
                if (is_type) {
                    if (closing_tag != "[/material item]" ||
                        !has_material_item) {
                        return 0;
                    }
                    break;
                }
                script->values_10.push_back(value);
                has_material_item = true;
            }
        } else if (tag == "[eventitem send]") {
            std::vector<unsigned int> fatigues;
            bool fatigue_block_ready = false;
            bool eventitem_send_closed = false;
            while (ScanType(tag, true) == 1) {
                if (tag == "[get eventitem fatigue]") {
                    if (fatigue_block_ready) {
                        return 0;
                    }
                    while (1) {
                        bool is_type = false;
                        std::string closing_tag;
                        const int value = ScanTypeOrInt(
                            is_type, closing_tag, success, true);
                        if (!success) {
                            return 0;
                        }
                        if (is_type) {
                            if (closing_tag !=
                                "[/get eventitem fatigue]") {
                                return 0;
                            }
                            break;
                        }
                        fatigues.push_back(static_cast<unsigned int>(value));
                    }
                    fatigue_block_ready = true;
                } else if (tag == "[send mail]") {
                    if (!fatigue_block_ready) {
                        return 0;
                    }
                    Action_SendMail mail;
                    mail.reset();
                    if (importActionMailScript(&mail) != 1) {
                        return 0;
                    }
                    script->mail_rules_1c.push_back(
                        std::make_pair(fatigues, mail));
                    fatigues.clear();
                    fatigue_block_ready = false;
                } else if (tag == "[/eventitem send]") {
                    if (fatigue_block_ready) {
                        return 0;
                    }
                    eventitem_send_closed = true;
                    break;
                } else {
                    return 0;
                }
            }
            if (!eventitem_send_closed) {
                return 0;
            }
        } else if (tag == "[send]") {
            ObjectBringUpScript::ObjectBringUpRule rule;
            bool send_block_closed = false;
            while (ScanType(tag, true) == 1) {
                if (tag == "[reward start count]") {
                    rule.value_00 = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                } else if (tag == "[reward end count]") {
                    rule.value_04 = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                } else if (tag == "[reward mutiple number]") {
                    rule.value_08 = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                } else if (tag == "[send mail]") {
                    if (rule.value_00 == -1 || rule.value_04 == -1 ||
                        rule.value_08 == -1) {
                        return 0;
                    }
                    Action_SendMail mail;
                    mail.reset();
                    if (importActionMailScript(&mail) != 1) {
                        return 0;
                    }
                    script->bring_up_rules_28.push_back(
                        std::make_pair(rule, mail));
                    rule.reset();
                } else if (tag == "[/send]") {
                    if (rule.value_00 != -1 || rule.value_04 != -1 ||
                        rule.value_08 != -1) {
                        return 0;
                    }
                    // The published ObjectBringUpEvent.evt contains two
                    // adjacent send groups under the single opening [send].
                    // Each exact closer is a known group delimiter; the
                    // surrounding event remains owned by this dispatcher.
                    send_block_closed = true;
                } else if (tag == "[/event]") {
                    if (!send_block_closed || rule.value_00 != -1 ||
                        rule.value_04 != -1 || rule.value_08 != -1) {
                        return 0;
                    }
                    return 1;
                } else {
                    return 0;
                }
            }
            return 0;
        } else {
            return 0;
        }
    }

    return 0;
}
