#include "old_data/PVF/itemshop/datamanager/quest_shop_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <string.h>

#include <string>
#include <utility>

typedef char stQuestShop_Size_Must_Be_0x3b0[
    (sizeof(stQuestShop) == 0x3b0) ? 1 : -1];

namespace {

enum QuestShopTokenKind {
    QUEST_SHOP_TOKEN_INVALID = 0,
    QUEST_SHOP_TOKEN_INTEGER,
    QUEST_SHOP_TOKEN_NUMBER,
    QUEST_SHOP_TOKEN_STRING,
    QUEST_SHOP_TOKEN_TYPE,
    QUEST_SHOP_TOKEN_EOF
};

struct QuestShopToken {
    QuestShopToken()
        : kind(QUEST_SHOP_TOKEN_INVALID), integer(0), number(0.0f), text() {}

    QuestShopTokenKind kind;
    int integer;
    float number;
    std::string text;
};

QuestShopToken ReadQuestShopToken() {
    QuestShopToken result;
    DNFLEX_TOKEN token = g_dnfLex.getToken();
    switch (token) {
        case DNF_TOK_EOF:
            result.kind = QUEST_SHOP_TOKEN_EOF;
            break;
        case DNF_TOK_DECIMAL:
            result.kind = QUEST_SHOP_TOKEN_INTEGER;
            result.integer = g_dnfLex.getDecimal();
            result.number = static_cast<float>(result.integer);
            break;
        case DNF_TOK_HEXADECIMAL:
            result.kind = QUEST_SHOP_TOKEN_INTEGER;
            result.integer = g_dnfLex.getHexDecimal();
            result.number = static_cast<float>(result.integer);
            break;
        case DNF_TOK_FLOAT:
            result.kind = QUEST_SHOP_TOKEN_NUMBER;
            result.number = g_dnfLex.getFloat();
            break;
        case DNF_TOK_STRING:
            result.kind = QUEST_SHOP_TOKEN_STRING;
            result.text = g_dnfLex.getString();
            break;
        case DNF_TOK_TYPE:
            result.kind = QUEST_SHOP_TOKEN_TYPE;
            result.text = g_dnfLex.getType();
            break;
        case DNF_TOK_PAIR_INT: {
            const int file_index = g_dnfLex.getPairInt();
            if (g_dnfLex.getToken() == DNF_TOK_PAIR_STR) {
                result.kind = QUEST_SHOP_TOKEN_STRING;
                result.text = g_scriptStringManager_.findString(
                    file_index, g_dnfLex.getPairStr(), 0);
            }
            break;
        }
        default:
            break;
    }
    return result;
}

bool ReadInteger(int* value) {
    const QuestShopToken token = ReadQuestShopToken();
    if (token.kind != QUEST_SHOP_TOKEN_INTEGER) {
        return false;
    }
    if (value) {
        *value = token.integer;
    }
    return true;
}

bool ReadNumber(float* value) {
    const QuestShopToken token = ReadQuestShopToken();
    if (token.kind != QUEST_SHOP_TOKEN_INTEGER &&
        token.kind != QUEST_SHOP_TOKEN_NUMBER) {
        return false;
    }
    if (value) {
        *value = token.number;
    }
    return true;
}

bool ReadString(std::string* value) {
    const QuestShopToken token = ReadQuestShopToken();
    if (token.kind != QUEST_SHOP_TOKEN_STRING) {
        return false;
    }
    if (value) {
        *value = token.text;
    }
    return true;
}

bool ReadQuestStatus(stQuestShop* quest_shop, int status_id) {
    if (!quest_shop || status_id < 0 || status_id > 255 ||
        quest_shop->statuses.find(status_id) != quest_shop->statuses.end()) {
        return false;
    }

    stQuestShopStatus status;
    status.clear();
    bool saw_name = false;
    bool saw_explain = false;
    bool saw_icon = false;
    bool saw_status_info = false;
    bool saw_level_info = false;
    bool saw_quest_point = false;

    while (1) {
        const QuestShopToken token = ReadQuestShopToken();
        if (token.kind != QUEST_SHOP_TOKEN_TYPE) {
            return false;
        }
        if (token.text == "[/quest status]") {
            break;
        }

        if (token.text == "[name]" && !saw_name) {
            saw_name = ReadString(&status.name);
            if (!saw_name) {
                return false;
            }
        } else if (token.text == "[name2]" && status.name2.empty()) {
            if (!ReadString(&status.name2)) {
                return false;
            }
        } else if (token.text == "[explain]" && !saw_explain) {
            saw_explain = ReadString(&status.explain);
            if (!saw_explain) {
                return false;
            }
        } else if (token.text == "[icon]" && !saw_icon) {
            saw_icon = ReadString(&status.icon) &&
                       ReadInteger(&status.icon_frame);
            if (!saw_icon) {
                return false;
            }
        } else if (token.text == "[quest status info]" &&
                   !saw_status_info) {
            std::string appendage_name;
            std::string value_operator;
            if (!ReadString(&appendage_name) ||
                !ReadString(&value_operator) || !ReadNumber(&status.value)) {
                return false;
            }
            status.appendage_type = loadAppendageType(appendage_name);
            status.value_type = loadValueType(value_operator);
            if (status.appendage_type < 0 || status.appendage_type >= 77 ||
                status.value_type == 2) {
                return false;
            }
            quest_shop->appendage_status_map[status.appendage_type] =
                static_cast<uint8_t>(status_id);
            saw_status_info = true;
        } else if (token.text == "[level info]" && !saw_level_info) {
            while (1) {
                const QuestShopToken level_token = ReadQuestShopToken();
                if (level_token.kind == QUEST_SHOP_TOKEN_TYPE &&
                    level_token.text == "[/level info]") {
                    break;
                }
                if (level_token.kind != QUEST_SHOP_TOKEN_INTEGER ||
                    level_token.integer <= 0 || level_token.integer > 255) {
                    return false;
                }
                const QuestShopToken count_token = ReadQuestShopToken();
                if (count_token.kind != QUEST_SHOP_TOKEN_INTEGER ||
                    count_token.integer <= 0 || count_token.integer > 255) {
                    return false;
                }
                stStatusLevelInfo level_info;
                level_info.level = static_cast<uint8_t>(level_token.integer);
                level_info.count = static_cast<uint8_t>(count_token.integer);
                status.level_infos.push_back(level_info);
            }
            saw_level_info = !status.level_infos.empty();
            if (!saw_level_info) {
                return false;
            }
        } else if (token.text == "[quest point]" && !saw_quest_point) {
            int quest_point = 0;
            if (!ReadInteger(&quest_point) || quest_point <= 0 ||
                quest_point > 255) {
                return false;
            }
            status.quest_point = static_cast<uint8_t>(quest_point);
            saw_quest_point = true;
        } else {
            return false;
        }
    }

    if (!saw_name || !saw_explain || !saw_icon || !saw_status_info ||
        !saw_level_info || !saw_quest_point) {
        return false;
    }
    quest_shop->statuses.insert(std::make_pair(status_id, status));
    if (quest_shop->max_status_id < status_id) {
        quest_shop->max_status_id = status_id;
    }
    return true;
}

}  // namespace

// IDA_EA: 0x83710D4
// IDA_NAME: _ZN11stQuestShopC2Ev
// DEMANGLED: stQuestShop::stQuestShop(void)
stQuestShop::stQuestShop()
    : statuses(), init_cost(), cera_init_cost() {
    statuses.clear();
    max_status_id = -1;
    memset(appendage_status_map, 0, sizeof(appendage_status_map));
    memset(max_status_id_alignment, 0, sizeof(max_status_id_alignment));
    memset(money_limit_per_level, 0, sizeof(money_limit_per_level));
}

// IDA_EA: 0x837D07A
// IDA_NAME: _ZN11stQuestShopD2Ev
// DEMANGLED: stQuestShop::~stQuestShop()
stQuestShop::~stQuestShop() {}

// IDA_EA: 0x890FA3D
// IDA_NAME: _Z21importQuestShopScriptPKcR11stQuestShop
// DEMANGLED: importQuestShopScript(char const*,stQuestShop &)
int importQuestShopScript(const char* filename, stQuestShop& quest_shop) {
    if (!loadRDARScriptFile("", filename)) {
        return 10261;
    }

    stQuestShop parsed;
    bool saw_initialization_costs = false;
    bool saw_cera_initialization_costs = false;
    while (1) {
        const QuestShopToken token = ReadQuestShopToken();
        if (token.kind == QUEST_SHOP_TOKEN_EOF) {
            break;
        }
        if (token.kind != QUEST_SHOP_TOKEN_TYPE) {
            return 10281;
        }

        if (token.text == "[quest status]") {
            int status_id = -1;
            if (!ReadInteger(&status_id) ||
                !ReadQuestStatus(&parsed, status_id)) {
                return 10281;
            }
        } else if (token.text == "[initialization costs]" &&
                   !saw_initialization_costs) {
            saw_initialization_costs =
                ReadInteger(&parsed.init_cost.base_gold_cost) &&
                ReadInteger(&parsed.init_cost.incremental_gold_cost) &&
                ReadInteger(&parsed.init_cost.maximum_gold_cost);
            if (!saw_initialization_costs ||
                parsed.init_cost.base_gold_cost < 0 ||
                parsed.init_cost.incremental_gold_cost < 0 ||
                parsed.init_cost.maximum_gold_cost <
                    parsed.init_cost.base_gold_cost) {
                return 10349;
            }
        } else if (token.text == "[cera initialization costs]" &&
                   !saw_cera_initialization_costs) {
            saw_cera_initialization_costs =
                ReadInteger(&parsed.cera_init_cost.base_cera_cost) &&
                ReadInteger(&parsed.cera_init_cost.incremental_cera_cost) &&
                ReadInteger(&parsed.cera_init_cost.maximum_cera_cost) &&
                ReadInteger(&parsed.cera_init_cost.maximum_reset_count) &&
                ReadInteger(&parsed.cera_init_cost.reset_ticket_item_id);
            if (!saw_cera_initialization_costs ||
                parsed.cera_init_cost.base_cera_cost < 0 ||
                parsed.cera_init_cost.incremental_cera_cost < 0 ||
                parsed.cera_init_cost.maximum_cera_cost <
                    parsed.cera_init_cost.base_cera_cost ||
                parsed.cera_init_cost.maximum_reset_count < 0 ||
                parsed.cera_init_cost.reset_ticket_item_id <= 0) {
                return 10349;
            }
        } else {
            return 10349;
        }
    }

    if (parsed.statuses.empty() || !saw_initialization_costs ||
        !saw_cera_initialization_costs) {
        return 10349;
    }
    quest_shop = parsed;
    return 0;
}
