#include "old_data/PVF/event/datamanager/npc_relation_event_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_game/economy/shop/npc_runtime.h"

#include <new>
#include <stdint.h>

#include <string>

namespace {

struct NPCRelationScriptToken {
    NPCRelationScriptToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

NPCRelationScriptToken ReadNPCRelationToken() {
    NPCRelationScriptToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsNPCRelationInteger(const NPCRelationScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsNPCRelationTag(const NPCRelationScriptToken& token,
                      const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadNPCRelationInteger(int* output) {
    const NPCRelationScriptToken token = ReadNPCRelationToken();
    if (output == 0 || !IsNPCRelationInteger(token)) {
        return false;
    }
    *output = token.int_value;
    return true;
}

bool ReadGiftNpcLog(CNPCRelationEventManager* manager) {
    while (1) {
        const NPCRelationScriptToken token = ReadNPCRelationToken();
        if (IsNPCRelationTag(token, "[/gift npc log]")) {
            return !manager->gift_log_npc_ids.empty();
        }
        if (!IsNPCRelationInteger(token) || token.int_value < 0 ||
            token.int_value > 0xffff) {
            return false;
        }
        manager->gift_log_npc_ids.push_back(
            static_cast<uint16_t>(token.int_value));
    }
}

bool ReadGiftItemLog(CNPCRelationEventManager* manager) {
    while (1) {
        const NPCRelationScriptToken token = ReadNPCRelationToken();
        if (IsNPCRelationTag(token, "[/gift item log]")) {
            return !manager->gift_log_item_ids.empty();
        }
        if (!IsNPCRelationInteger(token) || token.int_value <= 0) {
            return false;
        }
        manager->gift_log_item_ids.push_back(
            static_cast<uint32_t>(token.int_value));
    }
}

bool ReadFavorItemList(CNPCRelationEventManager* manager,
                       uint16_t npc_index,
                       ENUM_NPC_RELATION_EVENT_FAVOR_KIND favor_kind) {
    while (1) {
        const NPCRelationScriptToken item = ReadNPCRelationToken();
        if (IsNPCRelationTag(item, "[/item]")) {
            return true;
        }
        int count = 0;
        if (!IsNPCRelationInteger(item) || item.int_value <= 0 ||
            !ReadNPCRelationInteger(&count) || count <= 0 ||
            manager->AddFavorItemInfo(
                npc_index,
                favor_kind,
                static_cast<unsigned int>(item.int_value),
                static_cast<unsigned int>(count)) != 0) {
            return false;
        }
    }
}

bool ReadFavorSection(CNPCRelationEventManager* manager,
                      uint16_t npc_index,
                      ENUM_NPC_RELATION_EVENT_FAVOR_KIND favor_kind,
                      const char* close_tag) {
    bool saw_item = false;
    bool saw_reward = false;
    while (1) {
        const NPCRelationScriptToken tag = ReadNPCRelationToken();
        if (IsNPCRelationTag(tag, close_tag)) {
            return saw_item || saw_reward;
        }
        if (IsNPCRelationTag(tag, "[item]")) {
            if (!ReadFavorItemList(manager, npc_index, favor_kind)) {
                return false;
            }
            saw_item = true;
        } else if (IsNPCRelationTag(tag, "[reward]") && !saw_reward) {
            int item_id = 0;
            int item_count = 0;
            if (!ReadNPCRelationInteger(&item_id) || item_id <= 0 ||
                !ReadNPCRelationInteger(&item_count) || item_count <= 0 ||
                manager->AddRewardItemInfo(
                    npc_index,
                    favor_kind,
                    static_cast<unsigned int>(item_id),
                    static_cast<unsigned int>(item_count)) <= 0) {
                return false;
            }
            saw_reward = true;
        } else {
            return false;
        }
    }
}

bool ReadDislikeItems(CNPCRelationEventManager* manager,
                      uint16_t npc_index) {
    while (1) {
        const NPCRelationScriptToken item = ReadNPCRelationToken();
        if (IsNPCRelationTag(item, "[/can not give item]")) {
            return true;
        }
        if (!IsNPCRelationInteger(item) || item.int_value <= 0 ||
            manager->AddDislikeItemInfo(
                npc_index,
                static_cast<unsigned int>(item.int_value)) != 0) {
            return false;
        }
    }
}

}  // namespace


// IDA_EA: 0x890D44F
// IDA_NAME: _Z28importNPCRelationEventScriptPKcP24CNPCRelationEventManager
// DEMANGLED: importNPCRelationEventScript(char const*,CNPCRelationEventManager *)
int importNPCRelationEventScript(const char* filename,
                                 CNPCRelationEventManager* manager) {
    if (filename == 0 || manager == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    manager->Clear();
    bool saw_gift_npc_log = false;
    bool saw_gift_item_log = false;
    bool have_npc = false;
    uint16_t npc_index = 0;
    while (1) {
        const NPCRelationScriptToken tag = ReadNPCRelationToken();
        if (tag.type == DNF_TOK_EOF) {
            return saw_gift_npc_log && saw_gift_item_log && have_npc ? 1 : 0;
        }
        if (IsNPCRelationTag(tag, "[gift npc log]") &&
            !saw_gift_npc_log) {
            if (!ReadGiftNpcLog(manager)) {
                return 0;
            }
            saw_gift_npc_log = true;
        } else if (IsNPCRelationTag(tag, "[gift item log]") &&
                   !saw_gift_item_log) {
            if (!ReadGiftItemLog(manager)) {
                return 0;
            }
            saw_gift_item_log = true;
        } else if (IsNPCRelationTag(tag, "[index]")) {
            int scanned_index = 0;
            if (!ReadNPCRelationInteger(&scanned_index) ||
                scanned_index < 0 || scanned_index > 0xffff) {
                return 0;
            }
            npc_index = static_cast<uint16_t>(scanned_index);
            stNPCRelationEventInfo* const info =
                new stNPCRelationEventInfo();
            if (manager->AddNPCInfo(npc_index, info) != 1) {
                delete info;
                return 0;
            }
            have_npc = true;
        } else if (IsNPCRelationTag(tag, "[good]") && have_npc) {
            if (!ReadFavorSection(manager,
                                  npc_index,
                                  NPC_RELATION_EVENT_FAVOR_GOOD,
                                  "[/good]")) {
                return 0;
            }
        } else if (IsNPCRelationTag(tag, "[soso]") && have_npc) {
            if (!ReadFavorSection(manager,
                                  npc_index,
                                  NPC_RELATION_EVENT_FAVOR_SOSO,
                                  "[/soso]")) {
                return 0;
            }
        } else if (IsNPCRelationTag(tag, "[bad]") && have_npc) {
            if (!ReadFavorSection(manager,
                                  npc_index,
                                  NPC_RELATION_EVENT_FAVOR_BAD,
                                  "[/bad]")) {
                return 0;
            }
        } else if (IsNPCRelationTag(tag, "[can not give item]") &&
                   have_npc) {
            if (!ReadDislikeItems(manager, npc_index)) {
                return 0;
            }
        } else if (IsNPCRelationTag(tag, "[NPC]") ||
                   IsNPCRelationTag(tag, "[/NPC]")) {
            // Accepted only as an explicit legacy wrapper.  The DNF12 CN
            // file intentionally omits it; no payload is skipped here.
        } else {
            return 0;
        }
    }
}
