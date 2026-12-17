#include "old_data/PVF/itemshop/item_shop_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/script_file_list.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "common/manager/global_data.h"
#include "infra/log/format/trace.h"
#include "common/manager/system_time.h"

#include <string.h>
#include <stdio.h>
#include <time.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace {

char g_itemShopScriptBaseDirectory[0x101] = {};
STScriptFileList g_itemShopScriptFileList;

class ItemShopParseDiagnostic {
public:
    explicit ItemShopParseDiagnostic(const char* filename)
        : filename_(filename ? filename : "<null>"),
          stage_("load"),
          accepted_(false) {}

    ~ItemShopParseDiagnostic() {
        if (!accepted_) {
            ::fprintf(stderr,
                      "[PVF][ItemShop] rejected file=%s stage=%s\n",
                      filename_,
                      stage_);
        }
    }

    void stage(const char* value) { stage_ = value ? value : "unknown"; }
    void accept() { accepted_ = true; }

private:
    const char* filename_;
    const char* stage_;
    bool accepted_;
};

enum SellInfoLayout {
    SELL_INFO_LAYOUT_NONE = 0,
    SELL_INFO_LAYOUT_ITEM_LIST,
    SELL_INFO_LAYOUT_CATEGORY,
    SELL_INFO_LAYOUT_TAB
};

bool IsItemShopFile(const char* filename, const char* expected) {
    return filename != 0 && expected != 0 &&
           ::strcmp(filename, expected) == 0;
}

bool ReadItemList(std::vector<int>* destination, const char* filename) {
    if (destination == 0) {
        return false;
    }

    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            if (token.text == "[/item list]") {
                return true;
            }
            // The registered CN BossTower asset terminates its sole list with
            // a second opener immediately before [/sell info].  This is a
            // fixed client-PVF spelling, not a general mismatched-tag rule.
            return token.text == "[item list]" &&
                   IsItemShopFile(filename,
                                  "EquipmentShop_Bosstower.shp");
        }
        if (!strict_rdar::IsInteger(token)) {
            return false;
        }
        destination->push_back(token.integer_value);
    }
}

bool ReadUseCategory() {
    std::string category;
    return strict_rdar::ReadString(&category) && !category.empty();
}

bool ReadUseToggle() {
    const strict_rdar::Token field = strict_rdar::ReadToken();
    int expert_job_level = 0;
    return field.type == DNF_TOK_TYPE &&
           field.text == "[expert job level]" &&
           strict_rdar::ReadInteger(&expert_job_level) &&
           strict_rdar::ReadType("[/use toggle]");
}

bool ReadCategoryEntry(std::vector<int>* destination,
                       const char* filename) {
    int category_id = 0;
    return strict_rdar::ReadType("[id]") &&
           strict_rdar::ReadInteger(&category_id) &&
           strict_rdar::ReadType("[item list]") &&
           ReadItemList(destination, filename) &&
           strict_rdar::ReadType("[/category entry]");
}

bool ReadTab(ItemShopScript* script, const char* filename) {
    if (script == 0) {
        return false;
    }

    std::string tab_name;
    if (!strict_rdar::ReadString(&tab_name)) {
        return false;
    }

    bool saw_use_category = false;
    bool saw_use_toggle = false;
    bool saw_item_source = false;
    bool accepted_haru_orphan_close = false;
    SellInfoLayout layout = SELL_INFO_LAYOUT_NONE;
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type != DNF_TOK_TYPE) {
            return false;
        }
        if (token.text == "[/tab]") {
            if (!saw_item_source) {
                return false;
            }
            script->tab_names.push_back(tab_name);
            return true;
        }
        if (token.text == "[use category]") {
            if (saw_use_category || saw_item_source ||
                !ReadUseCategory()) {
                return false;
            }
            saw_use_category = true;
        } else if (token.text == "[use toggle]") {
            if (saw_use_toggle || saw_item_source || !ReadUseToggle()) {
                return false;
            }
            saw_use_toggle = true;
        } else if (token.text == "[item list]") {
            if (layout == SELL_INFO_LAYOUT_ITEM_LIST ||
                layout == SELL_INFO_LAYOUT_CATEGORY ||
                !ReadItemList(&script->sell_items, filename)) {
                return false;
            }
            layout = SELL_INFO_LAYOUT_ITEM_LIST;
            saw_item_source = true;
        } else if (token.text == "[category entry]") {
            if (!ReadCategoryEntry(&script->sell_items, filename)) {
                return false;
            }
            layout = SELL_INFO_LAYOUT_CATEGORY;
            saw_item_source = true;
        } else if (token.text == "[/category entry]" &&
                   layout == SELL_INFO_LAYOUT_CATEGORY &&
                   !accepted_haru_orphan_close &&
                   IsItemShopFile(filename, "haru.shp")) {
            // Haru has one duplicated category closer between ids 9 and 12.
            accepted_haru_orphan_close = true;
        } else {
            return false;
        }
    }
}

bool ReadSellInfo(ItemShopScript* script,
                  const char* filename,
                  const strict_rdar::Token* first_token,
                  bool* implicit_message) {
    if (script == 0 || implicit_message == 0) {
        return false;
    }
    *implicit_message = false;

    bool saw_use_category = false;
    bool saw_use_toggle = false;
    SellInfoLayout layout = SELL_INFO_LAYOUT_NONE;
    bool use_first_token = first_token != 0;
    for (;;) {
        const strict_rdar::Token token =
            use_first_token ? *first_token : strict_rdar::ReadToken();
        use_first_token = false;
        if (token.type != DNF_TOK_TYPE) {
            return false;
        }
        if (token.text == "[/sell info]") {
            return true;
        }
        if (token.text == "[message]" && layout == SELL_INFO_LAYOUT_TAB &&
            (IsItemShopFile(filename, "chn_magi_bankman.shp") ||
             IsItemShopFile(filename, "chn_apri_fools_day.shp") ||
             IsItemShopFile(filename, "chn_son_is_where.shp"))) {
            *implicit_message = true;
            return true;
        }
        if (token.text == "[use category]") {
            if (saw_use_category || layout != SELL_INFO_LAYOUT_NONE ||
                !ReadUseCategory()) {
                return false;
            }
            saw_use_category = true;
        } else if (token.text == "[use toggle]") {
            if (saw_use_toggle || layout != SELL_INFO_LAYOUT_NONE ||
                !ReadUseToggle()) {
                return false;
            }
            saw_use_toggle = true;
        } else if (token.text == "[item list]") {
            if (layout != SELL_INFO_LAYOUT_NONE ||
                !ReadItemList(&script->sell_items, filename)) {
                return false;
            }
            layout = SELL_INFO_LAYOUT_ITEM_LIST;
        } else if (token.text == "[category entry]") {
            if (layout == SELL_INFO_LAYOUT_ITEM_LIST ||
                layout == SELL_INFO_LAYOUT_TAB ||
                !ReadCategoryEntry(&script->sell_items, filename)) {
                return false;
            }
            layout = SELL_INFO_LAYOUT_CATEGORY;
        } else if (token.text == "[tab]") {
            if (layout == SELL_INFO_LAYOUT_ITEM_LIST ||
                layout == SELL_INFO_LAYOUT_CATEGORY ||
                !ReadTab(script, filename)) {
                return false;
            }
            layout = SELL_INFO_LAYOUT_TAB;
        } else if (token.text == "[/tab]" &&
                   layout == SELL_INFO_LAYOUT_CATEGORY &&
                   IsItemShopFile(filename, "EquipmentShop16.shp")) {
            // EquipmentShop16 encodes a category-filtered implicit tab and
            // retains only its closer.  The following sell closer is still
            // mandatory and exact.
            return strict_rdar::ReadType("[/sell info]");
        } else {
            return false;
        }
    }
}

bool ReadTabNameList(ItemShopScript* script) {
    if (script == 0) {
        return false;
    }
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == "[/tab name]";
        }
        if (token.type != DNF_TOK_STRING) {
            return false;
        }
        script->tab_names.push_back(token.text);
    }
}

bool ReadOneADayStartTime(ItemShopScript* script) {
    if (script == 0) {
        return false;
    }

    int values[4] = {0, 0, 0, 0};
    for (int index = 0; index != 4; ++index) {
        if (!strict_rdar::ReadInteger(&values[index])) {
            return false;
        }
    }
    if (!strict_rdar::ReadType("[/one a day start time]")) {
        return false;
    }

    time_t timer = ::time(0);
    tm local_tm;
    tm* time_value = ::localtime_r(&timer, &local_tm);
    if (time_value == 0) {
        return false;
    }
    time_value->tm_year = values[0] - 1900;
    time_value->tm_mon = values[1] - 1;
    time_value->tm_mday = values[2];
    time_value->tm_hour = values[3];
    time_value->tm_min = 0;
    time_value->tm_sec = 0;
    script->one_a_day_start_time = static_cast<int>(::mktime(time_value));
    return true;
}

bool ReadOneADayItemList(ItemShopScript* script) {
    if (script == 0) {
        return false;
    }
    std::vector<int> items;
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            if (token.text != "[/one a day item]" || items.empty()) {
                return false;
            }
            script->one_a_day_item_lists.push_back(items);
            return true;
        }
        if (!strict_rdar::IsInteger(token)) {
            return false;
        }
        items.push_back(token.integer_value);
    }
}

}  // namespace

typedef char ItemShopScript_Size_Must_Be_0x50[
    (sizeof(ItemShopScript) == 0x50) ? 1 : -1];
typedef char CItemShop_Size_Must_Be_0x24[
    (sizeof(CItemShop) == 0x24) ? 1 : -1];

// IDA_EA: 0x83D076A
// IDA_NAME: _ZN14ItemShopScriptD2Ev
// DEMANGLED: ItemShopScript::~ItemShopScript()
ItemShopScript::~ItemShopScript() {}

// IDA_EA: 0x8514046
// IDA_NAME: _ZN14ItemShopScript5clearEv
// DEMANGLED: ItemShopScript::clear(void)
ItemShopScript* ItemShopScript::clear() {
    script_index = 0;
    shop_type = 0;
    npc_index = 0;
    only_buy = false;
    message.clear();
    sell_items.clear();
    tab_names.clear();
    sell_limit_items.clear();
    one_a_day_item_lists.clear();
    one_a_day_enabled = false;
    one_a_day_start_time = 0;
    reserved_4c = 0;
    return this;
}

// IDA_EA: 0x85140C8
// IDA_NAME: _ZN14ItemShopScriptC2Ev
// DEMANGLED: ItemShopScript::ItemShopScript(void)
ItemShopScript::ItemShopScript()
    : script_index(0),
      shop_type(0),
      npc_index(0),
      only_buy(false),
      pad_0d(),
      message(),
      sell_items(),
      tab_names(),
      sell_limit_items(),
      one_a_day_item_lists(),
      one_a_day_enabled(false),
      pad_45(),
      one_a_day_start_time(0),
      reserved_4c(0) {
    clear();
}

// IDA_EA: 0x8518E32
// IDA_NAME: _ZN14ItemShopScriptC2ERKS_
// DEMANGLED: ItemShopScript::ItemShopScript(ItemShopScript const&)
ItemShopScript::ItemShopScript(const ItemShopScript& other)
    : script_index(other.script_index),
      shop_type(other.shop_type),
      npc_index(other.npc_index),
      only_buy(other.only_buy),
      pad_0d(),
      message(other.message),
      sell_items(other.sell_items),
      tab_names(other.tab_names),
      sell_limit_items(other.sell_limit_items),
      one_a_day_item_lists(other.one_a_day_item_lists),
      one_a_day_enabled(other.one_a_day_enabled),
      pad_45(),
      one_a_day_start_time(other.one_a_day_start_time),
      reserved_4c(other.reserved_4c) {}

// IDA_EA: 0x8374E76
// IDA_NAME: _ZN9CItemShopC2Ev
// DEMANGLED: CItemShop::CItemShop(void)
CItemShop::CItemShop() : scripts_(), one_a_day_selected_() {}

// IDA_EA: 0x8512AA0
// IDA_NAME: _ZN9CItemShop17loadItemShopFilesEv
// DEMANGLED: CItemShop::loadItemShopFiles(void)
int CItemShop::loadItemShopFiles() {
    ItemShopScript script;

    for (STScriptFileList::iterator it =
             g_itemShopScriptFileList.begin();
         it != g_itemShopScriptFileList.end(); ++it) {
        const char* filename = it->second.c_str();
        if (filename == 0) {
            break;
        }
        if (importItemShopScript(&script, filename) != 1) {
            LogManager::logFormat(
                1,
                "item.cpp",
                "bool CItemShop::loadItemShopFiles()",
                0x0C26,
                "ImportEquipmentScript() fail file - %s",
                filename);
            return 0;
        }

        script.script_index =
            g_itemShopScriptFileList.FindIndexByFullScan(filename);
        if (script.one_a_day_enabled) {
            setOneADayItemListNo(script);
        }

        scripts_.insert(std::make_pair(script.script_index, script));
    }

    return 1;
}

// IDA_EA: 0x8512CDA
// IDA_NAME: _ZN9CItemShop18checkValidShopItemEjm
// DEMANGLED: CItemShop::checkValidShopItem(unsigned int,unsigned long)
int CItemShop::checkValidShopItem(unsigned int shop_id,
                                  unsigned long item_id) {
    ScriptMap::iterator it = scripts_.find(static_cast<int>(shop_id));
    if (it == scripts_.end()) {
        return 0;
    }

    const std::vector<int>& items = it->second.sell_items;
    return std::find(items.begin(), items.end(), static_cast<int>(item_id)) !=
                   items.end()
               ? 1
               : 0;
}

// IDA_EA: 0x8512E98
// IDA_NAME: _ZN9CItemShop21updateOneADayItemListEv
// DEMANGLED: CItemShop::updateOneADayItemList(void)
int CItemShop::updateOneADayItemList() {
    one_a_day_selected_.clear();
    for (ScriptMap::iterator it = scripts_.begin(); it != scripts_.end();
         ++it) {
        if (!it->second.one_a_day_enabled) {
            continue;
        }

        const int list_no = setOneADayItemListNo(it->second);
        cMyTrace trace("void CItemShop::updateOneADayItemList()",
                               3177,
                               0);
        trace("updateOneADayItemList shop_id:%d list_no:%d",
              it->first,
              list_no);
    }
    return 0;
}

// IDA_EA: 0x8512F88
// IDA_NAME: _ZN9CItemShop25testupdateOneADayItemListEv
// DEMANGLED: CItemShop::testupdateOneADayItemList(void)
int CItemShop::testupdateOneADayItemList() {
    return updateOneADayItemList();
}

// IDA_EA: 0x8512F9C
// IDA_NAME: _ZN9CItemShop20setOneADayItemListNoER14ItemShopScript
// DEMANGLED: CItemShop::setOneADayItemListNo(ItemShopScript &)
int CItemShop::setOneADayItemListNo(ItemShopScript& script) {
    std::pair<int, int> selected(script.script_index, 0);
    CSystemTime* system_time = GlobalData::system_time();
    const int current_second = system_time != 0
                                   ? system_time->getCurSec()
                                   : static_cast<int>(::time(0));
    const int delta = current_second - script.one_a_day_start_time;
    if (delta > 0) {
        const int day_offset = delta / 86400;
        if (day_offset >= 0 &&
            day_offset < static_cast<int>(script.one_a_day_item_lists.size())) {
            selected.second = day_offset;
        }
    }

    one_a_day_selected_.push_back(selected);
    if (!script.one_a_day_item_lists.empty()) {
        script.sell_items =
            script.one_a_day_item_lists.at(selected.second);
    }
    return selected.second;
}

// IDA_EA: 0x8513076
// IDA_NAME: _ZNK9CItemShop18GetOneADayItemListEv
// DEMANGLED: CItemShop::GetOneADayItemList(void)const
const CItemShop::OneADaySelectionList& CItemShop::GetOneADayItemList() const {
    return one_a_day_selected_;
}

// IDA_EA: 0x8513082
// IDA_NAME: _ZNK9CItemShop13IsOneADayShopEi
// DEMANGLED: CItemShop::IsOneADayShop(int)const
int CItemShop::IsOneADayShop(int shop_id) const {
    ScriptMap::const_iterator it = scripts_.find(shop_id);
    if (it == scripts_.end()) {
        return 0;
    }
    return it->second.one_a_day_enabled ? 1 : 0;
}

// IDA_EA: 0x8513580
// IDA_NAME: _ZN9CItemShop24checkLimitNpcBuyItemListEjm
// DEMANGLED: CItemShop::checkLimitNpcBuyItemList(unsigned int,unsigned long)
int CItemShop::checkLimitNpcBuyItemList(unsigned int shop_id,
                                        unsigned long item_id) {
    ScriptMap::iterator it = scripts_.find(static_cast<int>(shop_id));
    if (it == scripts_.end()) {
        return 0;
    }

    const std::vector<int>& items = it->second.sell_limit_items;
    return std::find(items.begin(), items.end(), static_cast<int>(item_id)) !=
                   items.end()
               ? 1
               : 0;
}

// IDA_EA: 0x89DC4F8
// IDA_NAME: _Z18initItemShopScriptPcS_
// DEMANGLED: initItemShopScript(char *,char *)
int initItemShopScript(char* src, char* filename) {
    ::strncpy(g_itemShopScriptBaseDirectory, src, 0x100u);
    g_itemShopScriptBaseDirectory[0x100] = 0;
    const size_t length = ::strlen(g_itemShopScriptBaseDirectory);
    if (length != 0 &&
        g_itemShopScriptBaseDirectory[length - 1] != '\\' &&
        g_itemShopScriptBaseDirectory[length - 1] != '/') {
        ::memcpy(g_itemShopScriptBaseDirectory + length, "\\", 2u);
    }
    return loadRDARScriptListFile(&g_itemShopScriptFileList,
                                          g_itemShopScriptBaseDirectory,
                                          filename) == 1;
}

// IDA_EA: 0x89DC5B4
// IDA_NAME: _Z20importItemShopScriptP14ItemShopScriptPKc
// DEMANGLED: importItemShopScript(ItemShopScript *,char const*)
int importItemShopScript(ItemShopScript* script, const char* filename) {
    ItemShopParseDiagnostic diagnostic(filename);
    if (script == 0 || filename == 0 ||
        loadRDARScriptFile(g_itemShopScriptBaseDirectory, filename) != 1) {
        return 0;
    }

    diagnostic.stage("header");
    ItemShopScript parsed;
    if (!strict_rdar::ReadType("[NPC]") ||
        !strict_rdar::ReadInteger(&parsed.npc_index) ||
        !strict_rdar::ReadType("[type]")) {
        return 0;
    }

    diagnostic.stage("shop-type");
    const strict_rdar::Token shop_type = strict_rdar::ReadToken();
    if (shop_type.type != DNF_TOK_STRING) {
        return 0;
    }
    if (shop_type.text == "[etc shop]") {
        parsed.shop_type = 0;
    } else if (shop_type.text == "[weapon shop]") {
        parsed.shop_type = 1;
    } else if (shop_type.text == "[expert shop]") {
        parsed.shop_type = 2;
    } else {
        return 0;
    }

    diagnostic.stage("npc-role");
    strict_rdar::Token token = strict_rdar::ReadToken();
    if (token.type == DNF_TOK_TYPE && token.text == "[npc role name]") {
        std::string ignored_role_name;
        if (!strict_rdar::ReadString(&ignored_role_name)) {
            return 0;
        }
        token = strict_rdar::ReadToken();
    }
    diagnostic.stage("sell-info");
    bool implicit_message = false;
    if (token.type == DNF_TOK_TYPE && token.text == "[sell info]") {
        if (!ReadSellInfo(&parsed, filename, 0, &implicit_message)) {
            return 0;
        }
    } else if (token.type == DNF_TOK_TYPE && token.text == "[tab]" &&
               IsItemShopFile(filename, "EquipmentShop5.shp")) {
        // The registered EquipmentShop5 stream begins its three tabs directly
        // after [type] but retains the exact [/sell info] terminator.
        if (!ReadSellInfo(&parsed,
                          filename,
                          &token,
                          &implicit_message)) {
            return 0;
        }
    } else {
        return 0;
    }

    if (!implicit_message) {
        token = strict_rdar::ReadToken();
    }
    diagnostic.stage("map-index");
    if (token.type == DNF_TOK_TYPE && token.text == "[map index]") {
        int ignored_map_index = 0;
        if (!strict_rdar::ReadInteger(&ignored_map_index)) {
            return 0;
        }
        token = strict_rdar::ReadToken();
    }
    diagnostic.stage("tab-name-list");
    if (token.type == DNF_TOK_TYPE && token.text == "[tab name]") {
        if (!parsed.tab_names.empty() || !ReadTabNameList(&parsed)) {
            return 0;
        }
        token = strict_rdar::ReadToken();
    }
    diagnostic.stage("message");
    if (implicit_message ||
        (token.type == DNF_TOK_TYPE && token.text == "[message]")) {
        token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_STRING) {
            parsed.message = token.text;
            token = strict_rdar::ReadToken();
        } else if (token.type != DNF_TOK_EOF ||
                   (!IsItemShopFile(filename, "Ria_chn.shp") &&
                    !IsItemShopFile(filename,
                                    "chn_todayslucky_shop.shp"))) {
            return 0;
        }
    }
    diagnostic.stage("one-a-day");
    if (token.type == DNF_TOK_TYPE &&
        token.text == "[one a day start time]") {
        if (!ReadOneADayStartTime(&parsed)) {
            return 0;
        }
        token = strict_rdar::ReadToken();
        while (token.type == DNF_TOK_TYPE &&
               token.text == "[one a day item]") {
            if (!ReadOneADayItemList(&parsed)) {
                return 0;
            }
            token = strict_rdar::ReadToken();
        }
        if (parsed.one_a_day_item_lists.empty()) {
            return 0;
        }
        parsed.one_a_day_enabled = true;
    }
    diagnostic.stage("document-tail");
    if (token.type != DNF_TOK_EOF) {
        return 0;
    }

    diagnostic.stage("publish");
    parsed.script_index =
        g_itemShopScriptFileList.FindIndexByFullScan(filename);
    *script = parsed;
    diagnostic.accept();
    return 1;
}
