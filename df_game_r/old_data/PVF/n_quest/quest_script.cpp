#include "old_data/PVF/n_quest/quest_skill_script.h"
#include "old_game/progression/quest/special_quest_status.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "common/config.h"
#include "common/manager/global_data.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

extern char g_questScriptBaseDirectory[256];

namespace {

const int kQuestRewardTypeEventSkill = 26;

bool ScanRequiredInt(int& value) {
    bool success = false;
    value = ScanInt(&success);
    return success;
}

bool IsQuestSymbolToken(const strict_rdar::Token& token) {
    return token.type == DNF_TOK_TYPE || token.type == DNF_TOK_STRING;
}

bool ReadResolvedQuestString(std::string* output) {
    return output != 0 && ScanStr(output) == 1;
}

bool ParseJobDependentMessage(QuestScript& script,
                              std::string** messages) {
    const strict_rdar::Token job_token = strict_rdar::ReadToken();
    if (!IsQuestSymbolToken(job_token) ||
        checkValiedJobName(job_token.text.c_str()) != 1) {
        return false;
    }

    const int job = getCharacterJob(job_token.text.c_str());
    if (job < 0 || job >= oldsrv::config::kCharacterJobCount) {
        return false;
    }

    std::string resolved_message;
    if (!ReadResolvedQuestString(&resolved_message)) {
        return false;
    }

    std::string* const replacement = new std::string(resolved_message);
    delete messages[job];
    messages[job] = replacement;

    // DNF direct per-job tags replace the legacy [job message] declaration.
    // Publishing this gate is required by all four QuestScript getters.
    script.job_message_enabled = 1;
    return true;
}

bool ParseAccountCollisionQuest(QuestScript& script) {
    std::set<int> quest_indices;
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            if (token.text != "[/account collision quest]") {
                return false;
            }
            script.account_collision_quest_indices.swap(quest_indices);
            return true;
        }
        if (!strict_rdar::IsInteger(token)) {
            return false;
        }
        quest_indices.insert(token.integer_value);
    }
}

bool ParseNpcVisibility(QuestScript& script) {
    QuestNpcVisibility rule;
    bool has_npc_list = false;
    bool has_condition = false;
    bool has_visibility = false;

    while (true) {
        const strict_rdar::Token tag = strict_rdar::ReadToken();
        if (tag.type != DNF_TOK_TYPE) {
            return false;
        }

        if (tag.text == "[/npc visibility]") {
            if (!has_npc_list || rule.npc_indices.empty() ||
                !has_condition || !has_visibility) {
                return false;
            }
            script.npc_visibility_rules.push_back(rule);
            return true;
        }

        if (tag.text == "[npc]") {
            while (true) {
                const strict_rdar::Token npc = strict_rdar::ReadToken();
                if (npc.type == DNF_TOK_TYPE) {
                    if (npc.text != "[/npc]") {
                        return false;
                    }
                    break;
                }
                if (!strict_rdar::IsInteger(npc)) {
                    return false;
                }
                rule.npc_indices.insert(npc.integer_value);
            }
            has_npc_list = true;
        } else if (tag.text == "[condition]") {
            const strict_rdar::Token condition = strict_rdar::ReadToken();
            if (!IsQuestSymbolToken(condition)) {
                return false;
            }
            if (condition.text == "[accept]") {
                rule.condition = QUEST_NPC_VISIBILITY_ON_ACCEPT;
            } else if (condition.text == "[clear]") {
                rule.condition = QUEST_NPC_VISIBILITY_ON_CLEAR;
            } else {
                return false;
            }
            has_condition = true;
        } else if (tag.text == "[visibility]") {
            const strict_rdar::Token visibility = strict_rdar::ReadToken();
            if (!IsQuestSymbolToken(visibility)) {
                return false;
            }
            if (visibility.text == "[show]") {
                rule.visible = true;
            } else if (visibility.text == "[hide]") {
                rule.visible = false;
            } else {
                return false;
            }
            has_visibility = true;
        } else {
            return false;
        }
    }
}

bool ParseAdditionalAcceptConditions(QuestScript& script) {
    std::set<ENUM_QUEST_ADDITIONAL_ACCEPT_CONDITION> conditions;
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE &&
            token.text == "[/additional accept condition]") {
            script.additional_accept_conditions.swap(conditions);
            return true;
        }
        if (!IsQuestSymbolToken(token) ||
            token.text != "[decide level event]") {
            return false;
        }
        conditions.insert(QUEST_ADDITIONAL_ACCEPT_DECIDE_LEVEL_EVENT);
    }
}

int QuestConditionType(const std::string& tag) {
    static const struct {
        const char* tag;
        int value;
    } kTypes[] = {
        {"[seeking]", QUEST_CONDITION_SEEKING},
        {"[condition under clear]", QUEST_CONDITION_UNDER_CLEAR},
        {"[hunt monster]", QUEST_CONDITION_HUNT_MONSTER},
        {"[clear map]", QUEST_CONDITION_CLEAR_MAP},
        {"[meet npc]", QUEST_CONDITION_MEET_NPC},
        {"[pvp rank]", QUEST_CONDITION_PVP_RANK},
        {"[hunt enemy]", QUEST_CONDITION_HUNT_ENEMY},
        {"[powerwar win]", QUEST_CONDITION_POWERWAR_WIN},
        {"[powerwar point]", QUEST_CONDITION_POWERWAR_POINT},
        {"[mobile]", QUEST_CONDITION_MOBILE},
        {"[use item]", QUEST_CONDITION_USE_ITEM},
        {"[get score]", QUEST_CONDITION_GET_SCORE},
        {"[clear quest]", QUEST_CONDITION_CLEAR_QUEST},
        {"[check time]", QUEST_CONDITION_CHECK_TIME},
        {"[check life]", QUEST_CONDITION_CHECK_LIFE},
        {"[amplify item]", QUEST_CONDITION_AMPLIFY_ITEM},
        {"[disjoint item]", QUEST_CONDITION_DISJOINT_ITEM},
        {"[equipped item]", QUEST_CONDITION_EQUIPPED_ITEM},
        {"[get item]", QUEST_CONDITION_GET_ITEM},
        {"[get item check index]", QUEST_CONDITION_GET_ITEM},
        {"[custom quest]", QUEST_CONDITION_CUSTOM_QUEST},
        {"[send chatting]", QUEST_CONDITION_SEND_CHATTING},
        {"[turn gold card]", QUEST_CONDITION_TURN_GOLD_CARD},
        {"[use fortune coin]", QUEST_CONDITION_USE_FORTUNE_COIN},
        {"[meet secret npc]", QUEST_CONDITION_MEET_SECRET_NPC},
        {"[ui click]", QUEST_CONDITION_UI_EVENT},
        {"[pvp quest]", QUEST_CONDITION_UI_EVENT},
        {"[pvp match]", QUEST_CONDITION_UI_EVENT},
        {"[pvp win]", QUEST_CONDITION_UI_EVENT},
        {"[pvp lose]", QUEST_CONDITION_UI_EVENT},
        {"[combo success]", QUEST_CONDITION_UI_EVENT},
        {"[seek n meet npc]", QUEST_CONDITION_SEEK_AND_MEET_NPC},
        {"[assault count]", QUEST_CONDITION_ASSAULT_COUNT},
        {"[level up]", QUEST_CONDITION_LEVEL_UP},
        {"[meet apc]", QUEST_CONDITION_MEET_APC},
        {"[quest accept]", QUEST_CONDITION_QUEST_ACCEPT},
        {"[first grow]", QUEST_CONDITION_FIRST_GROW},
        {"[awakening]", QUEST_CONDITION_AWAKENING},
        {"[raid phase clear]", QUEST_CONDITION_RAID_PHASE_CLEAR},
    };

    for (size_t index = 0; index != sizeof(kTypes) / sizeof(kTypes[0]);
         ++index) {
        if (tag == kTypes[index].tag) {
            return kTypes[index].value;
        }
    }
    return -1;
}

bool ParseQuestSchedule(QuestScript& script, const char* filename) {
    const int quest_index = g_questScriptFileList.FindIndexByFullScan(filename);
    std::string start_date;
    std::string end_date;
    std::string weekday_text;
    std::string start_time_text;
    std::string end_time_text;

    while (true) {
        _DailySchedule schedule;
        std::memset(&schedule, 0, sizeof(schedule));
        bool success = false;
        schedule.dword_00 = ScanInt(&success);
        if (!success) {
            return true;
        }
        schedule.schedule_type = DAILY_SCHEDULE_QUEST;
        schedule.schedule_id = static_cast<unsigned int>(quest_index);

        // The old function treats the first missing date string as the normal
        // end of this optional row list, while later missing fields fail the
        // complete quest import.
        if (ScanStr(&start_date) != 1) {
            return true;
        }
        if (ScanStr(&end_date) != 1 || ScanStr(&weekday_text) != 1 ||
            ScanStr(&start_time_text) != 1 || ScanStr(&end_time_text) != 1) {
            return false;
        }

        long start_date_value = 0;
        long end_date_value = 0;
        unsigned int weekday = 0;
        unsigned char start_hour = 0;
        unsigned char start_minute = 0;
        unsigned char start_second = 0;
        unsigned char end_hour = 0;
        unsigned char end_minute = 0;
        unsigned char end_second = 0;
        if (ConvertStringToTime(start_date, start_date_value) != 1 ||
            ConvertStringToTime(end_date, end_date_value) != 1 ||
            ConvertWeekdayStringToInt(weekday_text, weekday) != 1 ||
            ConvertHHMMSSStringToInt(start_time_text,
                                     start_hour,
                                     start_minute,
                                     start_second) != 1 ||
            ConvertHHMMSSStringToInt(end_time_text,
                                     end_hour,
                                     end_minute,
                                     end_second) != 1) {
            return false;
        }

        // _DailySchedule's timing subfields are an already-established ABI
        // region used by importDailyScheduleEtcScript.  The original quest
        // importer writes the same fields and keeps state zeroed.
        const int32_t start_value = static_cast<int32_t>(start_date_value);
        const int32_t end_value = static_cast<int32_t>(end_date_value);
        std::memcpy(&schedule.reserved_0c[0], &start_value, sizeof(start_value));
        std::memcpy(&schedule.reserved_0c[4], &end_value, sizeof(end_value));
        std::memcpy(&schedule.reserved_0c[8], &weekday, sizeof(weekday));
        schedule.reserved_0c[12] = start_hour;
        schedule.reserved_0c[13] = start_minute;
        schedule.reserved_0c[14] = start_second;
        schedule.reserved_0c[15] = end_hour;
        schedule.reserved_0c[16] = end_minute;
        schedule.reserved_0c[17] = end_second;
        script.schedules.push_back(schedule);
    }
}

void ParseMonsterRewardItems(std::vector<MonsterKillItem>& output,
                             bool enemy_reward) {
    output.clear();
    while (true) {
        MonsterKillItem item;
        bool success = false;
        item.monster_index = ScanInt(&success);
        if (!success) {
            break;
        }
        if (enemy_reward) {
            item.target_type = ScanInt(&success);
        }
        item.required_count = ScanInt(static_cast<bool*>(0));
        item.current_count = ScanInt(static_cast<bool*>(0));
        item.map_index = ScanInt(static_cast<bool*>(0));
        item.difficulty = ScanInt(static_cast<bool*>(0));
        item.value_18 = ScanInt(static_cast<bool*>(0));
        item.value_1c = ScanInt(static_cast<bool*>(0));
        output.push_back(item);
    }
}

bool ParseQuestException(QuestScript& script) {
    while (true) {
        bool is_type = false;
        std::string token;
        if (ScanTypeOrStr(is_type, token, true) != 1) {
            return false;
        }
        if (is_type && token == "[/exception quest]") {
            return true;
        }
        if (token != "[urgent]") {
            return false;
        }
        script.exception_quest_types.push_back(QUEST_EXCEPTION_URGENT);
    }
}

bool ParseQuestClientAttributes() {
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == "[/attribute]";
        }
        if (token.type != DNF_TOK_STRING ||
            token.text != "experience grow quest") {
            return false;
        }
    }
}

bool ParseQuestClientFakeDieMaps() {
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == "[/character fake die map]";
        }
        if (!strict_rdar::IsInteger(token) ||
            token.integer_value <= 0 || token.integer_value > 65535) {
            return false;
        }
    }
}

void ParseQuestDialog(QuestScript& script) {
    dungeonEventHanaseStruct dialog;
    dialog.raw_00 = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    dialog.raw_04 = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    dialog.raw_08 = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    dialog.raw_0c = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    dialog.raw_10 = static_cast<uint8_t>(ScanInt(static_cast<bool*>(0)) != 0);
    dialog.raw_14 = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    dialog.raw_18 = static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
    if (script.job_message_enabled != 0) {
        ScanJobStr(&dialog.default_dialog, dialog.job_dialogs);
    } else {
        ScanStr(&dialog.default_dialog);
    }
    bool is_type = false;
    std::string ignored;
    ScanTypeOrStr(is_type, ignored, true);
    script.dungeon_event_dialogs.push_back(dialog);
}

}  // namespace

QuestNpcVisibility::QuestNpcVisibility()
    : visible(false),
      condition(QUEST_NPC_VISIBILITY_ON_ACCEPT),
      npc_indices() {}

// IDA_EA: 0x83C5A34
// IDA_NAME: _ZN15MonsterKillItemD2Ev
// DEMANGLED: MonsterKillItem::~MonsterKillItem()
MonsterKillItem::~MonsterKillItem() {}

// IDA_EA: 0x869383A
// IDA_NAME: _ZN15MonsterKillItem5clearEv
// DEMANGLED: MonsterKillItem::clear(void)
MonsterKillItem* MonsterKillItem::clear() {
    target_type = 1;
    monster_index = 0;
    required_count = -1;
    current_count = -1;
    map_index = 0;
    difficulty = 0;
    value_18 = 0;
    value_1c = -1;
    return this;
}

// IDA_EA: 0x869388E
// IDA_NAME: _ZN15MonsterKillItemC2Ev
// DEMANGLED: MonsterKillItem::MonsterKillItem(void)
MonsterKillItem::MonsterKillItem() { clear(); }

// IDA_EA: 0x836DEBA
// IDA_NAME: _ZN11QuestScript5clearEv
// DEMANGLED: QuestScript::clear(void)
QuestScript* QuestScript::clear() {
    int i;

    quest_index = -1;
    name.clear();
    request_message.clear();
    condition_message.clear();
    solve_message.clear();
    substitutive_names.clear();
    value_308.clear();
    show_click_on_complete_npc = false;

    quest_grade = 4;
    quest_type = 3;
    value_0fc = 0;
    value_100 = -1;
    value_104 = 0;
    value_108 = -1;
    value_10c = 11;
    value_110 = -1;
    value_120 = 0;
    value_124 = 0;
    value_128 = false;
    conditions.clear();
    condition_values.clear();
    value_144 = 0;
    value_148 = 0;
    value_14c = 0;
    value_150 = false;
    value_154 = -1;
    dungeon_clear_items.clear();
    monster_kill_items.clear();
    appear_map.clear();
    depend_give_items.clear();
    additional_dungeon_info.clear();
    value_198 = 0;
    value_19c = 0;
    limit_dungeon_indices.clear();
    value_1ac.clear();
    value_1b8.clear();
    value_1d0.clear();
    value_1dc = false;
    value_1e0 = -1;
    value_1e4 = 4;
    target_characters.clear();
    value_1e8.clear();
    value_1f4 = 0;
    reward_items.clear();
    value_204 = -1;
    value_238 = 0;
    clear_reward_items.clear();
    relation_quest_indices.clear();
    light_reward_items.clear();
    interactive_dialogs.clear();
    dungeon_event_dialogs.clear();

    value_248 = -1;
    value_24c = false;
    exposed_by_npc = true;
    event = false;
    for (i = 0; i != 3; ++i) {
        auto_display[i] = -1;
    }
    has_substitutive_names = false;
    difficulty = 0;
    gold_multiple = 100;
    mail_sender.clear();
    mail_value_268 = -1;
    mail_value_26c = -1;
    mail_value_270 = -1;
    mail_value_274 = -1;
    mail_time = -1;
    mail_title.clear();
    mail_contents.clear();
    mail_enclose.clear();
    cant_giveup = false;
    searching_information = true;
    belong_to_winning_power = 0xFFu;
    grow_number = -1;
    value_298 = false;
    online = 0;
    job_message_enabled = 0;
    for (i = 0; i != oldsrv::config::kCharacterJobCount; ++i) {
        job_names[i] = 0;
        job_request_messages[i] = 0;
        job_condition_messages[i] = 0;
        job_solve_messages[i] = 0;
    }
    quest_point = 0;
    quest_piece = 0;
    for (i = 0; i != 4; ++i) {
        go_guide[i] = -1;
    }
    go_guide_message.clear();
    postal_reward.clear();
    expert_job_level = 0;
    expert_job_level_max = -1;
    change_dungeon_info.clear();
    has_change_dungeon_info_message = false;
    change_dungeon_info_message.clear();
    exception_quest_types.clear();
    schedules.clear();
    value_30c = false;
    hide_npc_on_clear.clear();
    show_npc_on_clear.clear();
    std::memset(reserved_329, 0, sizeof(reserved_329));
    account_quest = false;
    account_collision_quest_indices.clear();
    npc_visibility_rules.clear();
    additional_accept_conditions.clear();
    is_not_clear_level_up_system = false;
    no_dungeon_name = 0;
    before_request_message.clear();
    show_quest_on_event = -1;
    return this;
}

// IDA_EA: 0x836E4E2
// IDA_NAME: _ZN11QuestScriptC2Ev
// DEMANGLED: QuestScript::QuestScript(void)
QuestScript::QuestScript()
    : name(),
      request_message(),
      condition_message(),
      solve_message(),
      substitutive_names(),
      target_characters(),
      conditions(),
      condition_values(),
      dungeon_clear_items(),
      monster_kill_items(),
      appear_map(),
      depend_give_items(),
      additional_dungeon_info(),
      limit_dungeon_indices(),
      value_1ac(),
      value_1b8(),
      value_1d0(),
      value_1e8(),
      reward_items(),
      light_reward_items(),
      interactive_dialogs(),
      dungeon_event_dialogs(),
      clear_reward_items(),
      relation_quest_indices(),
      mail_sender(),
      mail_title(),
      mail_contents(),
      mail_enclose(),
      go_guide_message(),
      postal_reward(),
      change_dungeon_info(),
      change_dungeon_info_message(),
      exception_quest_types(),
      schedules(),
      value_308(),
      hide_npc_on_clear(),
      show_npc_on_clear(),
      account_collision_quest_indices(),
      npc_visibility_rules(),
      additional_accept_conditions(),
      before_request_message() {
    clear();
}

// IDA_EA: 0x836EAF0
// IDA_NAME: _ZN11QuestScriptD2Ev
// DEMANGLED: QuestScript::~QuestScript()
QuestScript::~QuestScript() { destroy(); }

// IDA_EA: 0x837ADC8
// IDA_NAME: _ZN11QuestScriptC2ERKS_
// DEMANGLED: QuestScript::QuestScript(QuestScript const&)
QuestScript::QuestScript(const QuestScript& other)
    : quest_index(other.quest_index),
      name(other.name),
      request_message(other.request_message),
      condition_message(other.condition_message),
      solve_message(other.solve_message),
      job_message_enabled(other.job_message_enabled),
      substitutive_names(other.substitutive_names),
      quest_grade(other.quest_grade),
      quest_type(other.quest_type),
      value_0fc(other.value_0fc),
      value_100(other.value_100),
      value_104(other.value_104),
      value_108(other.value_108),
      value_10c(other.value_10c),
      value_110(other.value_110),
      target_characters(other.target_characters),
      value_120(other.value_120),
      value_124(other.value_124),
      value_128(other.value_128),
      conditions(other.conditions),
      condition_values(other.condition_values),
      value_144(other.value_144),
      value_148(other.value_148),
      value_14c(other.value_14c),
      value_150(other.value_150),
      value_154(other.value_154),
      dungeon_clear_items(other.dungeon_clear_items),
      monster_kill_items(other.monster_kill_items),
      appear_map(other.appear_map),
      depend_give_items(other.depend_give_items),
      additional_dungeon_info(other.additional_dungeon_info),
      value_198(other.value_198),
      value_19c(other.value_19c),
      limit_dungeon_indices(other.limit_dungeon_indices),
      value_1ac(other.value_1ac),
      value_1b8(other.value_1b8),
      value_1d0(other.value_1d0),
      value_1dc(other.value_1dc),
      value_1e0(other.value_1e0),
      value_1e4(other.value_1e4),
      value_1e8(other.value_1e8),
      value_1f4(other.value_1f4),
      reward_items(other.reward_items),
      value_204(other.value_204),
      light_reward_items(other.light_reward_items),
      interactive_dialogs(other.interactive_dialogs),
      dungeon_event_dialogs(other.dungeon_event_dialogs),
      clear_reward_items(other.clear_reward_items),
      value_238(other.value_238),
      relation_quest_indices(other.relation_quest_indices),
      value_248(other.value_248),
      value_24c(other.value_24c),
      exposed_by_npc(other.exposed_by_npc),
      event(other.event),
      has_substitutive_names(other.has_substitutive_names),
      difficulty(other.difficulty),
      gold_multiple(other.gold_multiple),
      mail_sender(other.mail_sender),
      mail_value_268(other.mail_value_268),
      mail_value_26c(other.mail_value_26c),
      mail_value_270(other.mail_value_270),
      mail_value_274(other.mail_value_274),
      mail_time(other.mail_time),
      mail_title(other.mail_title),
      mail_contents(other.mail_contents),
      mail_enclose(other.mail_enclose),
      cant_giveup(other.cant_giveup),
      searching_information(other.searching_information),
      belong_to_winning_power(other.belong_to_winning_power),
      grow_number(other.grow_number),
      value_298(other.value_298),
      online(other.online),
      quest_point(other.quest_point),
      quest_piece(other.quest_piece),
      go_guide_message(other.go_guide_message),
      postal_reward(other.postal_reward),
      expert_job_level(other.expert_job_level),
      expert_job_level_max(other.expert_job_level_max),
      change_dungeon_info(other.change_dungeon_info),
      has_change_dungeon_info_message(other.has_change_dungeon_info_message),
      change_dungeon_info_message(other.change_dungeon_info_message),
      exception_quest_types(other.exception_quest_types),
      schedules(other.schedules),
      value_308(other.value_308),
      value_30c(other.value_30c),
      hide_npc_on_clear(other.hide_npc_on_clear),
      show_npc_on_clear(other.show_npc_on_clear),
      show_click_on_complete_npc(other.show_click_on_complete_npc),
      account_quest(other.account_quest),
      account_collision_quest_indices(
          other.account_collision_quest_indices),
      npc_visibility_rules(other.npc_visibility_rules),
      additional_accept_conditions(other.additional_accept_conditions),
      is_not_clear_level_up_system(other.is_not_clear_level_up_system),
      no_dungeon_name(other.no_dungeon_name),
      before_request_message(other.before_request_message),
      show_quest_on_event(other.show_quest_on_event) {
    int i;
    for (i = 0; i != oldsrv::config::kCharacterJobCount; ++i) {
        job_names[i] = other.job_names[i]
                           ? new std::string(*other.job_names[i])
                           : 0;
        job_request_messages[i] =
            other.job_request_messages[i]
                ? new std::string(*other.job_request_messages[i])
                : 0;
        job_condition_messages[i] =
            other.job_condition_messages[i]
                ? new std::string(*other.job_condition_messages[i])
                : 0;
        job_solve_messages[i] =
            other.job_solve_messages[i]
                ? new std::string(*other.job_solve_messages[i])
                : 0;
    }
    for (i = 0; i != 3; ++i) {
        auto_display[i] = other.auto_display[i];
    }
    for (i = 0; i != 4; ++i) {
        go_guide[i] = other.go_guide[i];
    }
    std::memcpy(reserved_329, other.reserved_329, sizeof(reserved_329));
}

// IDA_EA: 0x8A611FC
// IDA_NAME: _ZN11QuestScript7getNameE17ENUM_CHARACTERJOB
// DEMANGLED: QuestScript::getName(ENUM_CHARACTERJOB)
std::string* QuestScript::getName(ENUM_CHARACTERJOB job) {
    const unsigned int index = static_cast<unsigned int>(job);
    if (job_message_enabled != 0 &&
        index < static_cast<unsigned int>(oldsrv::config::kCharacterJobCount) &&
        job_names[index] != 0) {
        return job_names[index];
    }
    return &name;
}

// IDA_EA: 0x8A61240
// IDA_NAME: _ZN11QuestScript17getRequestMessageE17ENUM_CHARACTERJOB
// DEMANGLED: QuestScript::getRequestMessage(ENUM_CHARACTERJOB)
std::string* QuestScript::getRequestMessage(ENUM_CHARACTERJOB job) {
    const unsigned int index = static_cast<unsigned int>(job);
    if (job_message_enabled != 0 &&
        index < static_cast<unsigned int>(oldsrv::config::kCharacterJobCount) &&
        job_request_messages[index] != 0) {
        return job_request_messages[index];
    }
    return &request_message;
}

// IDA_EA: 0x8A61284
// IDA_NAME: _ZN11QuestScript19getConditionMessageE17ENUM_CHARACTERJOB
// DEMANGLED: QuestScript::getConditionMessage(ENUM_CHARACTERJOB)
std::string* QuestScript::getConditionMessage(ENUM_CHARACTERJOB job) {
    const unsigned int index = static_cast<unsigned int>(job);
    if (job_message_enabled != 0 &&
        index < static_cast<unsigned int>(oldsrv::config::kCharacterJobCount) &&
        job_condition_messages[index] != 0) {
        return job_condition_messages[index];
    }
    return &condition_message;
}

// IDA_EA: 0x8A612C6
// IDA_NAME: _ZN11QuestScript15getSolveMessageE17ENUM_CHARACTERJOB
// DEMANGLED: QuestScript::getSolveMessage(ENUM_CHARACTERJOB)
std::string* QuestScript::getSolveMessage(ENUM_CHARACTERJOB job) {
    const unsigned int index = static_cast<unsigned int>(job);
    if (job_message_enabled != 0 &&
        index < static_cast<unsigned int>(oldsrv::config::kCharacterJobCount) &&
        job_solve_messages[index] != 0) {
        return job_solve_messages[index];
    }
    return &solve_message;
}

// IDA_EA: 0x8A6130A
// IDA_NAME: _ZN11QuestScript7destroyEv
// DEMANGLED: QuestScript::destroy(void)
bool QuestScript::destroy() {
    int i;
    for (i = 0; i != oldsrv::config::kCharacterJobCount; ++i) {
        delete job_names[i];
        job_names[i] = 0;
        delete job_request_messages[i];
        job_request_messages[i] = 0;
        delete job_condition_messages[i];
        job_condition_messages[i] = 0;
        delete job_solve_messages[i];
        job_solve_messages[i] = 0;
    }
    return true;
}

// IDA_EA: 0x8A6143F
// IDA_NAME: _Z10ScanJobStrPSsPS_
// DEMANGLED: ScanJobStr(std::string *,std::string **)
int ScanJobStr(std::string* output, std::string** job_strings) {
    bool found = false;
    const DNFLEX_TOKEN token = g_dnfLex.getToken();
    if (token == DNF_TOK_STRING) {
        *output = g_dnfLex.getString();
        return 1;
    }
    if (token != DNF_TOK_PAIR_INT) {
        return 0;
    }

    const int file_index = g_dnfLex.getPairInt();
    if (g_dnfLex.getToken() == DNF_TOK_PAIR_STR) {
        *output = g_scriptStringManager_.findString(
            file_index, g_dnfLex.getPairStr(), 0);
        found = true;
    }

    if (job_strings != 0) {
        char string_key[1024];
        for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
            std::snprintf(string_key,
                          sizeof(string_key),
                          "%s_%d",
                          g_dnfLex.getPairStr(),
                          job);
            bool job_found = false;
            const char* text = g_scriptStringManager_.findString(
                file_index, string_key, &job_found);
            if (text != 0 && job_found) {
                job_strings[job] = new std::string;
                *job_strings[job] = text;
            }
        }
    }
    return found ? 1 : 0;
}

// IDA_EA: 0x8A65DA5
// IDA_NAME: _Z15ScanRewardItemsRSt6vectorI14RewardItemInfoSaIS0_EESs
// DEMANGLED: ScanRewardItems(std::vector<RewardItemInfo,...> &,std::string)
bool ScanRewardItems(std::vector<RewardItemInfo>& output,
                     std::string closing_tag) {
    bool is_type = false;
    bool is_string = false;
    bool success = false;
    std::string text;

    while (true) {
        const int item_id = ScanTypeOrInt(is_type, text, success, true);
        if (is_type) {
            return text == closing_tag;
        }
        if (!success) {
            return false;
        }

        RewardItemInfo item;
        item.item_id = item_id;
        item.item_type = oldsrv::config::kCharacterJobCommon;
        item.period = -1;
        item.item_count = ScanStrOrInt(is_string, text, success, true);
        if (!success) {
            return false;
        }
        if (is_string) {
            if (text == "[job]") {
                if (ScanInt(&item.item_type) != 1 ||
                    ScanInt(&item.period) != 1) {
                    return false;
                }
            }
            if (ScanInt(&item.item_count) != 1) {
                return false;
            }
        }
        output.push_back(item);
    }
}

// IDA_EA: 0x8A61813
// IDA_NAME: _Z17importQuestScriptP11QuestScriptPKc
// DEMANGLED: importQuestScript(QuestScript *,char const*)
int importQuestScript(QuestScript* script, const char* filename) {
    // These two function-local values deliberately retain their old local
    // class identity.  Their C2/D2 symbols are part of the old df_game_r
    // import closure and their data members reproduce 0x8A616FE/0x8A617A6.
    struct QuestData {
        std::string condition_message;                 // +0x00
        std::vector<int> int_data;                     // +0x04
        int level_min;                                 // +0x10
        int level_max;                                 // +0x14
        bool exposed_by_npc;                           // +0x18
        uint8_t reserved_19[3];                        // +0x19
        bool first_exposed_by_npc;                     // +0x1c
        uint8_t reserved_1d[3];                        // +0x1d, uninitialised
        std::vector<MonsterKillItem> monster_items;    // +0x20
        bool has_monster_items;                        // +0x2c
        uint8_t reserved_2d[3];                        // +0x2d, uninitialised

        // IDA_EA: 0x8A616FE
        // IDA_NAME: _ZZ17importQuestScriptP11QuestScriptPKcEN9QuestDataC2Ev
        // DEMANGLED: importQuestScript(QuestScript *,char const*)::QuestData::QuestData(void)
        __attribute__((noinline)) QuestData()
            : condition_message(),
              int_data(),
              level_min(0),
              level_max(0),
              exposed_by_npc(false),
              reserved_19(),
              first_exposed_by_npc(false),
              monster_items(),
              has_monster_items(false) {}

        // IDA_EA: 0x8A617A6
        // IDA_NAME: _ZZ17importQuestScriptP11QuestScriptPKcEN9QuestDataD2Ev
        // DEMANGLED: importQuestScript(QuestScript *,char const*)::QuestData::~QuestData(void)
        __attribute__((noinline)) ~QuestData() {}
    };

    QuestData light_data;
    QuestData first_data;
    static_assert(sizeof(QuestData) == 0x30u,
                  "local QuestData must retain the old 0x30-byte ABI");

    if (!loadRDARScriptFile(g_questScriptBaseDirectory, filename)) {
        return 0;
    }

    // QuestList reuses one importer object for every registered quest.  Drop
    // the previous per-job owned strings before clear resets their slots.
    script->destroy();
    script->clear();
    bool has_light_condition_message = false;
    bool has_light_int_data = false;
    bool has_light_level = false;
    bool has_light_exposed_by_npc = false;
    bool has_light_monster_items = false;

    std::string tag;
    std::string value;
    std::vector<special_quest_status::RewardRow> special_status_rows;
    bool special_status_seen = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[name]") {
            if (script->job_message_enabled != 0) {
                ScanJobStr(&script->name, script->job_names);
            } else {
                ScanStr(&script->name);
            }
        } else if (tag == "[name depend on job]") {
            if (!ParseJobDependentMessage(*script, script->job_names)) {
                return 0;
            }
        } else if (tag == "[depend message]") {
            if (script->job_message_enabled != 0) {
                ScanJobStr(&script->request_message,
                           script->job_request_messages);
            } else {
                ScanStr(&script->request_message);
            }
        } else if (tag == "[depend message depend on job]") {
            if (!ParseJobDependentMessage(
                    *script, script->job_request_messages)) {
                return 0;
            }
        } else if (tag == "[light condition message]") {
            ScanStr(&light_data.condition_message);
            has_light_condition_message = true;
        } else if (tag == "[first condition message]") {
            ScanStr(&first_data.condition_message);
        } else if (tag == "[condition message]") {
            if (script->job_message_enabled != 0) {
                ScanJobStr(&script->condition_message,
                           script->job_condition_messages);
            } else {
                ScanStr(&script->condition_message);
            }
            if (script->quest_grade == 7) {
                script->name = script->condition_message;
                std::remove(script->name.begin(), script->name.end(), '\'');
                std::remove(script->name.begin(), script->name.end(), '`');
                script->name.resize(0x1d);
            }
        } else if (tag == "[condition message depend on job]") {
            if (!ParseJobDependentMessage(
                    *script, script->job_condition_messages)) {
                return 0;
            }
        } else if (tag == "[solve message]") {
            if (script->job_message_enabled != 0) {
                ScanJobStr(&script->solve_message, script->job_solve_messages);
            } else {
                ScanStr(&script->solve_message);
            }
        } else if (tag == "[solve message depend on job]") {
            if (!ParseJobDependentMessage(
                    *script, script->job_solve_messages)) {
                return 0;
            }
        } else if (tag == "[grade]") {
            ScanStr(&value);
            if (value == "[normaly repeat]") {
                script->quest_grade = 4;
            } else if (value == "[common unique]") {
                script->quest_grade = 5;
            } else if (value == "[epic]") {
                script->quest_grade = 0;
            } else if (value == "[achievement]") {
                script->quest_grade = 2;
            } else if (value == "[training]") {
                script->quest_grade = 1;
            } else if (value == "[special]") {
                script->quest_grade = 6;
            } else if (value == "[urgent]") {
                script->quest_grade = 8;
            } else if (value == "[daily]") {
                script->quest_grade = 3;
                script->value_100 = 0;
            } else if (value == "[special daily]") {
                script->quest_grade = 3;
                ScanStr(&value);
                if (value == "[village attack revenge]") {
                    script->value_100 = 1;
                } else if (value == "[schedule]") {
                    script->value_100 = 2;
                } else {
                    script->value_100 = 0;
                }
            } else if (value == "[title]") {
                script->quest_grade = 7;
            }
        } else if (tag == "[schedule]") {
            if (!ParseQuestSchedule(*script, filename)) {
                return 0;
            }
        } else if (tag == "[job change quest]") {
            script->value_0fc = ScanInt(static_cast<bool*>(0));
            if (script->value_0fc == 1 && script->value_110 != -1) {
                std::printf("questScript->classChangeQuestType_(%d) > 0  and "
                            "questScript->growType_(%d) != -1",
                            script->value_0fc,
                            script->value_110);
                return 0;
            }
        } else if (tag == "[npc index]") {
            script->value_104 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[complete npc index]") {
            script->value_108 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[job]") {
            ScanStr(&value);
            script->value_10c = getCharacterJob(value.c_str());
        } else if (tag == "[grow type]") {
            script->value_110 = ScanInt(static_cast<bool*>(0));
            if (script->value_0fc == 1 && script->value_110 != -1) {
                std::printf("questScript->classChangeQuestType_(%d) > 0  and "
                            "questScript->growType_(%d) != -1",
                            script->value_0fc,
                            script->value_110);
                return 0;
            }
        } else if (tag == "[awakening type]") {
            script->value_100 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[target character]") {
            while (ScanStr(&value) == 1) {
                if (checkValiedJobName(value.c_str()) != 1) {
                    return 0;
                }
                int grow_type = 0;
                int awakening_type = 0;
                if (!ScanRequiredInt(grow_type) || !ScanRequiredInt(awakening_type)) {
                    return 0;
                }
                script->target_characters.push_back(stQuestTargetCharacter_t(
                    getCharacterJob(value.c_str()), grow_type, awakening_type));
            }
        } else if (tag == "[reward one more check]") {
            ScanStr(&script->value_308);
        } else if (tag == "[quest window extension]") {
            bool success = false;
            script->value_30c = ScanInt(&success) > 0;
        } else if (tag == "[light level]") {
            light_data.level_min = ScanInt(static_cast<bool*>(0));
            light_data.level_max = ScanInt(static_cast<bool*>(0));
            has_light_level = true;
        } else if (tag == "[level]") {
            script->value_120 = ScanInt(static_cast<bool*>(0));
            script->value_124 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ignore quest level 4 exp]") {
            script->value_128 = ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[pre required quest]") {
            std::vector<int> condition;
            while (true) {
                int quest = 0;
                if (!ScanRequiredInt(quest)) {
                    break;
                }
                condition.push_back(quest);
            }
            if (!condition.empty()) {
                script->conditions.push_back(condition);
            }
        } else if (tag == "[collision quest]") {
            script->condition_values.clear();
            while (true) {
                int quest = 0;
                if (!ScanRequiredInt(quest)) {
                    break;
                }
                script->condition_values.push_back(quest);
            }
        } else if (tag == "[account quest]" ||
                   tag == "[isAccountQuest]") {
            int account_quest = 0;
            if (!ScanRequiredInt(account_quest)) {
                return 0;
            }
            script->account_quest = account_quest != 0;
        } else if (tag == "[account collision quest]") {
            if (!ParseAccountCollisionQuest(*script)) {
                return 0;
            }
        } else if (tag == "[npc visibility]") {
            if (!ParseNpcVisibility(*script)) {
                return 0;
            }
        } else if (tag == "[PVP RANK]") {
            script->value_144 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature kind]") {
            script->value_148 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature level]") {
            script->value_14c = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[effect after clear quest]") {
            script->value_150 = ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[delete npc index]") {
            script->value_154 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[clear reward item]") {
            script->dungeon_clear_items.clear();
            while (true) {
                DungeonClearItem item;
                bool success = false;
                item.reward_type = ScanInt(&success);
                if (!success) {
                    break;
                }
                item.dungeon_index = ScanInt(static_cast<bool*>(0));
                item.item_id = ScanInt(static_cast<bool*>(0));
                item.item_count = ScanInt(static_cast<bool*>(0));
                item.difficulty = ScanInt(static_cast<bool*>(0));
                item.raw_14 = ScanInt(static_cast<bool*>(0));
                script->dungeon_clear_items.push_back(item);
            }
        } else if (tag == "[light monster reward item]" ||
                   tag == "[light enemy reward item]") {
            ParseMonsterRewardItems(light_data.monster_items,
                                    tag == "[light enemy reward item]");
            light_data.has_monster_items = true;
            has_light_monster_items = true;
        } else if (tag == "[monster reward item]" ||
                   tag == "[enemy reward item]") {
            ParseMonsterRewardItems(script->monster_kill_items,
                                    tag == "[enemy reward item]");
        } else if (tag == "[appear map]") {
            script->appear_map.map_id = ScanInt(static_cast<bool*>(0));
            script->appear_map.x = ScanInt(static_cast<bool*>(0));
            script->appear_map.y = ScanInt(static_cast<bool*>(0));
            script->appear_map.area_id = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[depend give item]") {
            script->depend_give_items.clear();
            while (true) {
                int item_id = 0;
                if (!ScanRequiredInt(item_id)) {
                    break;
                }
                script->depend_give_items.push_back(std::make_pair(
                    item_id, ScanInt(static_cast<bool*>(0))));
            }
        } else if (tag == "[limit dungeon index]") {
            while (true) {
                int dungeon_index = 0;
                if (!ScanRequiredInt(dungeon_index)) {
                    break;
                }
                script->value_1e8.push_back(dungeon_index);
            }
        } else if (tag == "[type]") {
            if (ScanStr(&value) != 1) {
                return 0;
            }
            const int type = QuestConditionType(value);
            if (type < 0) {
                return 0;
            }
            script->value_198 = type;
        } else if (tag == "[additional accept condition]") {
            if (!ParseAdditionalAcceptConditions(*script)) {
                return 0;
            }
        } else if (tag == "[dungeon info]") {
            while (true) {
                AdditionalDungeonInfo info;
                if (!ScanRequiredInt(info.dungeon_index)) {
                    break;
                }
                info.value = ScanInt(static_cast<bool*>(0));
                script->additional_dungeon_info.push_back(info);
            }
        } else if (tag == "[sub type]") {
            script->value_19c = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[light int data]") {
            light_data.int_data.clear();
            while (true) {
                int data = 0;
                if (!ScanRequiredInt(data)) {
                    break;
                }
                light_data.int_data.push_back(data);
            }
            has_light_int_data = true;
        } else if (tag == "[first int data]") {
            first_data.int_data.clear();
            while (true) {
                int data = 0;
                if (!ScanRequiredInt(data)) {
                    break;
                }
                first_data.int_data.push_back(data);
            }
        } else if (tag == "[int data]") {
            script->limit_dungeon_indices.clear();
            while (true) {
                int data = 0;
                if (!ScanRequiredInt(data)) {
                    break;
                }
                script->limit_dungeon_indices.push_back(data);
            }
        } else if (tag == "[string data]") {
            script->value_1ac.clear();
            std::string data;
            while (ScanStr(&data) == 1) {
                script->value_1ac.push_back(data);
            }
        } else if (tag == "[send postal]") {
            script->postal_reward.first_dword =
                static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
            script->postal_reward.second_dword =
                static_cast<uint32_t>(ScanInt(static_cast<bool*>(0)));
            ScanStr(&script->postal_reward.first_string);
            ScanStr(&script->postal_reward.second_string);
        } else if (tag == "[condition data]") {
            script->value_1b8.clear();
            while (true) {
                int index = 0;
                if (!ScanRequiredInt(index)) {
                    break;
                }
                std::string text;
                ScanStr(&text);
                script->value_1b8[index] = std::make_pair(text, std::string());
            }
        } else if (tag == "[check count]") {
            script->value_1d0.clear();
            while (true) {
                int count = 0;
                if (!ScanRequiredInt(count)) {
                    break;
                }
                script->value_1d0.push_back(count);
            }
        } else if (tag == "[limit showing msg]") {
            script->value_1e0 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[reward type]") {
            ScanStr(&value);
            if (value == "[item]") {
                script->value_1f4 = 0;
            } else if (value == "[grow type]") {
                script->value_1f4 = 1;
            } else if (value == "[awakening type]") {
                script->value_1f4 = 2;
            } else if (value == "[hell challenge]") {
                script->value_1f4 = 3;
            } else if (value == "[creature evolution]") {
                script->value_1f4 = 10;
            } else if (value == "[expert job]") {
                script->value_1f4 = 20;
            } else if (value == "[hero]") {
                script->value_1f4 = 21;
            } else if (value == "[slot expansion]") {
                script->value_1f4 = 22;
            } else if (value == "[ridable]") {
                script->value_1f4 = 23;
            } else if (value == "[title]") {
                script->value_1f4 = 24;
            } else if (value == "[event creature evolution]") {
                script->value_1f4 = 25;
            } else if (value == "[event skill]") {
                script->value_1f4 = kQuestRewardTypeEventSkill;
            }
        } else if (tag == "[reward selection int data]") {
            script->light_reward_items.clear();
            if (script->value_1f4 == 0 || script->value_1f4 == 25) {
                if (!ScanRewardItems(script->light_reward_items,
                                     "[/reward selection int data]")) {
                    return 0;
                }
            } else if (script->value_1f4 == kQuestRewardTypeEventSkill) {
                if (ScanType(value, true) != 1 ||
                    value != "[/reward selection int data]") {
                    return 0;
                }
            } else {
                ScanType(value, true);
            }
        } else if (tag == "[dialog]") {
            ParseQuestDialog(*script);
        } else if (tag == "[reward int data]") {
            script->reward_items.clear();
            if (script->value_1f4 == 0 || script->value_1f4 == 24 ||
                script->value_1f4 == 25) {
                if (!ScanRewardItems(script->reward_items,
                                     "[/reward int data]")) {
                    return 0;
                }
            } else if (script->value_1f4 == kQuestRewardTypeEventSkill) {
                if (!ScanRequiredInt(script->value_204) ||
                    script->value_204 < 0 || script->value_204 > 2 ||
                    ScanType(value, true) != 1 ||
                    value != "[/reward int data]") {
                    return 0;
                }
            } else {
                script->value_204 = ScanInt(static_cast<bool*>(0));
                ScanType(value, true);
            }
        } else if (tag == "[collision reward int data]") {
            script->clear_reward_items.clear();
            while (true) {
                int value_int = 0;
                if (!ScanRequiredInt(value_int)) {
                    return 0;
                }
                if (value_int == -1) {
                    break;
                }
                script->clear_reward_items.push_back(value_int);
            }
            if (ScanStr(&value) != 1) {
                return 0;
            }
            if (value == "[and]") {
                script->value_238 = 0;
            } else if (value == "[or]") {
                script->value_238 = 1;
            } else {
                return 0;
            }
            script->relation_quest_indices.clear();
            while (true) {
                int quest = 0;
                if (!ScanRequiredInt(quest)) {
                    break;
                }
                script->relation_quest_indices.push_back(quest);
            }
        } else if (tag == "[relation quest]") {
            script->value_248 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[light exposed by npc]") {
            bool success = false;
            light_data.exposed_by_npc = ScanInt(&success) == 1;
            if (!success) {
                return 0;
            }
            has_light_exposed_by_npc = true;
        } else if (tag == "[first exposed by npc]") {
            bool success = false;
            first_data.first_exposed_by_npc = ScanInt(&success) == 1;
            if (!success) {
                return 0;
            }
        } else if (tag == "[exposed by npc]") {
            bool success = false;
            script->exposed_by_npc = ScanInt(&success) == 1;
            if (!success) {
                return 0;
            }
        } else if (tag == "[event]") {
            bool success = false;
            script->event = ScanInt(&success) == 1;
            if (!success) {
                return 0;
            }
        } else if (tag == "[auto display]") {
            for (int index = 0; index != 3; ++index) {
                if (!ScanRequiredInt(script->auto_display[index])) {
                    return 0;
                }
            }
            script->has_substitutive_names = true;
        } else if (tag == "[substitutive names]") {
            while (true) {
                bool is_type = false;
                if (ScanTypeOrStr(is_type, value, true) != 1) {
                    OutputErrorMessage(filename);
                    break;
                }
                if (is_type) {
                    break;
                }
                script->substitutive_names.push_back(value);
            }
            if (value != "[/substitutive names]") {
                OutputErrorMessage(filename);
            }
        } else if (tag == "[difficulty]") {
            ScanStr(&value);
            if (!value.empty()) {
                unsigned char difficulty = static_cast<unsigned char>(value[0]);
                if (std::islower(difficulty)) {
                    difficulty = static_cast<unsigned char>(std::toupper(difficulty));
                }
                script->difficulty = difficulty;
            }
        } else if (tag == "[gold multiple]") {
            bool success = false;
            script->gold_multiple = ScanInt(&success);
            if (!success) {
                break;
            }
        } else if (tag == "[mail time]") {
            bool success = false;
            script->mail_time = static_cast<int8_t>(ScanInt(&success));
            if (!success) {
                break;
            }
        } else if (tag == "[mail title]") {
            ScanStr(&script->mail_title);
        } else if (tag == "[mail contents]") {
            ScanStr(&script->mail_contents);
        } else if (tag == "[mail enclose]") {
            script->mail_enclose.clear();
            while (true) {
                int item = 0;
                if (!ScanRequiredInt(item)) {
                    break;
                }
                script->mail_enclose.push_back(item);
            }
        } else if (tag == "[cant giveup]") {
            bool success = false;
            script->cant_giveup = ScanInt(&success) != 0;
            if (!success) {
                break;
            }
        } else if (tag == "[searching information]") {
            bool success = false;
            script->searching_information = ScanInt(&success) != 0;
            if (!success) {
                break;
            }
        } else if (tag == "[grow number]") {
            bool success = false;
            script->grow_number = ScanInt(&success);
            if (!success) {
                break;
            }
        } else if (tag == "[belong to winning power]") {
            bool success = false;
            script->belong_to_winning_power =
                static_cast<uint8_t>(ScanInt(&success));
            if (!success) {
                break;
            }
        } else if (tag == "[online]") {
            bool success = false;
            script->online = ScanInt(&success);
            if (!success) {
                break;
            }
        } else if (tag == "[job message]") {
            script->job_message_enabled = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[quest point]") {
            int quest_point = 0;
            if (!ScanRequiredInt(quest_point)) {
                return 0;
            }
            script->quest_point = static_cast<uint16_t>(quest_point);
        } else if (tag == "[quest piece]") {
            int quest_piece = 0;
            if (!ScanRequiredInt(quest_piece)) {
                return 0;
            }
            script->quest_piece = static_cast<uint16_t>(quest_piece);
        } else if (tag == "[go guide]") {
            for (int index = 0; index != 4; ++index) {
                script->go_guide[index] = ScanInt(static_cast<bool*>(0));
            }
            ScanStr(&script->go_guide_message);
        } else if (tag == "[expertjob level]") {
            script->expert_job_level = ScanInt(static_cast<bool*>(0));
            script->expert_job_level_max = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[change dungeon info message]") {
            script->has_change_dungeon_info_message = true;
            ScanStr(&script->change_dungeon_info_message);
        } else if (tag == "[exception quest]") {
            if (!ParseQuestException(*script)) {
                return 0;
            }
        } else if (tag == "[hide npc on clear]") {
            int npc_index = 0;
            if (!ScanRequiredInt(npc_index)) {
                return 0;
            }
            script->hide_npc_on_clear.push_back(npc_index);
        } else if (tag == "[show npc on clear]") {
            int npc_index = 0;
            if (!ScanRequiredInt(npc_index)) {
                return 0;
            }
            script->show_npc_on_clear.push_back(npc_index);
        } else if (tag == "[show click on complete npc]") {
            int enabled = 0;
            if (ScanInt(&enabled) != 1) {
                return 0;
            }
            script->show_click_on_complete_npc = enabled != 0;
        } else if (tag == "[isNotClear LevelUp System]") {
            int disabled_clear = 0;
            if (!ScanRequiredInt(disabled_clear)) {
                return 0;
            }
            script->is_not_clear_level_up_system = disabled_clear != 0;
        } else if (tag == "[no dungeon name]") {
            if (!ScanRequiredInt(script->no_dungeon_name)) {
                return 0;
            }
        } else if (tag == "[before request message]") {
            if (!ReadResolvedQuestString(
                    &script->before_request_message)) {
                return 0;
            }
        } else if (tag == "[special reward status]") {
            if (special_status_seen || !special_quest_status::ParseBlock(&special_status_rows)) return 0;
            special_status_seen = true;
        } else if (tag == "[attribute]") {
            // CN12 quest 12781 places client-side experience-grow metadata
            // before its map dialogues.  ScanType returns 0 after skipping
            // even one non-type token: leaving the attribute value unread
            // silently ended this importer before either [dialog] record.
            // The client owns the temporary job presentation; retain the
            // server's existing quest/character ABI and consume its exact
            // known syntax so the authoritative dialogue whitelist survives.
            if (!ParseQuestClientAttributes()) {
                return 0;
            }
        } else if (tag == "[character fake die map]") {
            // These map ids select client-scripted fake death/revival; they
            // are not permission to grant a revive or finish the quest here.
            // Consume the full bounded integer list, including its terminator,
            // rather than losing the following real dialogue records.
            if (!ParseQuestClientFakeDieMaps()) {
                return 0;
            }
        } else if (tag == "[show quest on event]") {
            if (!ScanRequiredInt(script->show_quest_on_event)) {
                return 0;
            }
        }
    }

    if (IsLightServer()) {
        if (has_light_exposed_by_npc) {
            script->exposed_by_npc = light_data.exposed_by_npc;
        }
        if (has_light_int_data) {
            script->limit_dungeon_indices = light_data.int_data;
        }
        if (has_light_level) {
            script->value_120 = light_data.level_min;
            script->value_124 = light_data.level_max;
        }
        if (has_light_condition_message) {
            script->condition_message = light_data.condition_message;
        }
        if (has_light_monster_items) {
            script->monster_kill_items = light_data.monster_items;
        }
    }

    script->quest_index = g_questScriptFileList.FindIndexByFullScan(filename);
    if (script->value_108 == -1) {
        script->value_108 = script->value_104;
    }
    if (script->target_characters.empty() || script->value_10c != 11 ||
        script->value_110 != -1) {
        const stQuestTargetCharacter_t target(script->value_10c,
                                              script->value_110,
                                              script->value_100);
        if (std::find(script->target_characters.begin(),
                      script->target_characters.end(),
                      target) == script->target_characters.end()) {
            script->target_characters.push_back(target);
        }
    }
    if (!special_quest_status::CommitParsedQuest(script->quest_index, script->quest_grade,
                                                special_status_rows)) return 0;
    return 1;
}
