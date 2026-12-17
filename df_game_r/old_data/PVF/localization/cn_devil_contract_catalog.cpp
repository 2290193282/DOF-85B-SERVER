#include "old_data/PVF/localization/cn_devil_contract_catalog.h"

#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"

#include <atomic>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cn_devil_contract_catalog {
namespace {

enum TokenKind { kTokenInteger, kTokenString, kTokenType };
struct Token {
    Token() : kind(kTokenString), integer(0), text() {}
    TokenKind kind;
    int integer;
    std::string text;
};
struct Purchase {
    Purchase() : service(0u), days(0u) {}
    Purchase(uint32_t service_value, uint32_t days_value)
        : service(service_value), days(days_value) {}
    uint32_t service;
    uint32_t days;
};
struct Catalog {
    Catalog() : rules(), goods(), purchases(), double_lottery_items(),
                devil_to_ordinary(), ordinary_to_devil(),
                pack_goods_no(0u), pack_item_id(0u), pack_days(0u),
                pack_price(0u) {}
    ServiceRules rules[kServiceCount];
    std::set<uint32_t> goods[kServiceCount];
    std::map<uint32_t, Purchase> purchases;
    std::set<uint32_t> double_lottery_items;
    std::map<int, int> devil_to_ordinary;
    std::map<int, int> ordinary_to_devil;
    uint32_t pack_goods_no;
    uint32_t pack_item_id;
    uint32_t pack_days;
    uint32_t pack_price;
};

// Current CN12 anchors verified against installed Script.pvf SHA256
// 86aa0175b270a923b4cf0205df93e43bda800fdc889a727d27b5df6815d492fa.
const uint32_t kExpectedItems[kServiceCount] = {
    2681934u, 2681931u, 2681932u, 2681933u, 2681929u,
    2681930u, 2682205u, 2682206u, 2682377u
};
const uint32_t kExpectedGoods[kServiceCount][2] = {
    {100542u, 100550u}, {100539u, 100547u}, {100540u, 100548u},
    {100541u, 100549u}, {100537u, 100545u}, {100538u, 100546u},
    {100817u, 100818u}, {100882u, 100883u}, {100983u, 100984u}
};
const char* const kServiceNames[kServiceCount] = {
    "plus_goldcard", "lottery_onemore", "quest_helper", "buff_service",
    "auto_recovery_hpmp", "recovery_stamina", "auto_repair",
    "lottery_fast_break", "daily_quest"
};
const char* const kRuleTags[kServiceCount] = {
    "[plus_goldcard]", "[lottery_onemore]", "[quest_helper]",
    "[buff_service]", "[recovery_hp_mp]", "[free_stamina]",
    "[auto_repair]", "[lottery_fastbreak]", "[limited_quest]"
};
// 60-day character-premium package anchors from the same installed
// Script.pvf: one [charac premium package] row selling item 2682006 whose
// [package data] holds exactly services 0..7 (daily_quest excluded).
const uint32_t kExpectedPackGoods = 100625u;
const uint32_t kExpectedPackItem = 2682006u;
const uint32_t kExpectedPackDays = 60u;
const uint32_t kExpectedPackPrice = 3880u;
Catalog& Published() { static Catalog catalog; return catalog; }
std::atomic<bool>& ReadyFlag() {
    static std::atomic<bool> ready(false);
    return ready;
}
void LowerAscii(std::string* value) {
    for (size_t index = 0u; index < value->size(); ++index) {
        char& ch = (*value)[index];
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
}
class ScriptUnloadGuard {
public:
    ScriptUnloadGuard() {}
    ~ScriptUnloadGuard() { unloadRDARScriptFile(); }
private:
    ScriptUnloadGuard(const ScriptUnloadGuard&);
    ScriptUnloadGuard& operator=(const ScriptUnloadGuard&);
};
bool ReadTokens(const char* filename, std::vector<Token>* tokens) {
    if (!filename || !tokens || !loadRDARScriptFile("", filename)) return false;
    ScriptUnloadGuard unload;
    tokens->clear();
    for (;;) {
        int integer = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN scanned = ScanAll(&integer, &real, &text);
        if (scanned == DNF_TOK_EOF) return true;
        Token token;
        if (scanned == DNF_TOK_DECIMAL || scanned == DNF_TOK_HEXADECIMAL) {
            if (integer < 0) return false;
            token.kind = kTokenInteger;
            token.integer = integer;
        } else if (scanned == DNF_TOK_STRING || scanned == DNF_TOK_TYPE) {
            token.kind = scanned == DNF_TOK_TYPE ? kTokenType : kTokenString;
            token.text = text;
            LowerAscii(&token.text);
        } else {
            return false;
        }
        tokens->push_back(token);
    }
}
bool TakeType(const std::vector<Token>& tokens, size_t* cursor,
              const char* expected) {
    if (*cursor >= tokens.size() || tokens[*cursor].kind != kTokenType ||
        tokens[*cursor].text != expected) return false;
    ++*cursor;
    return true;
}
bool TakeInteger(const std::vector<Token>& tokens, size_t* cursor,
                 uint32_t* value) {
    if (*cursor >= tokens.size() || tokens[*cursor].kind != kTokenInteger)
        return false;
    *value = static_cast<uint32_t>(tokens[*cursor].integer);
    ++*cursor;
    return true;
}
int FindServiceName(const std::string& name) {
    for (int service = 0; service < kServiceCount; ++service) {
        if (name == kServiceNames[service]) return service;
    }
    return -1;
}
int FindServiceItem(const Catalog& catalog, uint32_t item_id) {
    for (int service = 0; service < kServiceCount; ++service) {
        if (catalog.rules[service].item_id == item_id) return service;
    }
    return -1;
}
bool ParseTimeLimitedTab(const std::vector<Token>& tokens, size_t* cursor,
                         Catalog* output) {
    uint32_t tab_index = 0u;
    if (!TakeType(tokens, cursor, "[index]") ||
        !TakeInteger(tokens, cursor, &tab_index) ||
        !TakeType(tokens, cursor, "[entry]")) return false;
    std::set<uint32_t> items;
    while (*cursor < tokens.size() &&
           !(tokens[*cursor].kind == kTokenType &&
             tokens[*cursor].text == "[/entry]")) {
        uint32_t item_id = 0u;
        if (!TakeInteger(tokens, cursor, &item_id) || item_id == 0u ||
            *cursor >= tokens.size() ||
            tokens[*cursor].kind != kTokenString) return false;
        const std::string service_name = tokens[(*cursor)++].text;
        if (tab_index == 0u) {
            const int service = FindServiceName(service_name);
            if (service < 0 || output->rules[service].item_id != 0u ||
                !items.insert(item_id).second) return false;
            output->rules[service].item_id = item_id;
        }
    }
    if (!TakeType(tokens, cursor, "[/entry]") ||
        !TakeType(tokens, cursor, "[rebuyipg]")) return false;
    while (*cursor < tokens.size() &&
           !(tokens[*cursor].kind == kTokenType &&
             tokens[*cursor].text == "[/rebuyipg]")) {
        uint32_t item_id = 0u, primary = 0u, count = 0u;
        if (!TakeInteger(tokens, cursor, &item_id) ||
            !TakeInteger(tokens, cursor, &primary) ||
            !TakeInteger(tokens, cursor, &count) || count == 0u || count > 8u)
            return false;
        std::set<uint32_t> choices;
        for (uint32_t option = 0u; option < count; ++option) {
            uint32_t goods_no = 0u;
            if (!TakeInteger(tokens, cursor, &goods_no) || goods_no == 0u ||
                !choices.insert(goods_no).second) return false;
        }
        if (primary != 0u && choices.count(primary) != 1u) return false;
        if (tab_index == 0u) {
            const int service = FindServiceItem(*output, item_id);
            if (service < 0 || !output->goods[service].empty()) return false;
            output->goods[service].swap(choices);
        }
    }
    return TakeType(tokens, cursor, "[/rebuyipg]") &&
           TakeType(tokens, cursor, "[/tab]");
}
bool ParseTimeLimitedCatalog(Catalog* output) {
    std::vector<Token> tokens;
    if (!ReadTokens("etc/timelimiteditemslist_cn.etc", &tokens)) return false;
    size_t cursor = 0u;
    while (cursor < tokens.size()) {
        if (!TakeType(tokens, &cursor, "[tab]") ||
            !ParseTimeLimitedTab(tokens, &cursor, output)) return false;
    }
    for (int service = 0; service < kServiceCount; ++service) {
        if (output->rules[service].item_id != kExpectedItems[service] ||
            output->goods[service].size() != 2u) return false;
    }
    return true;
}
bool ApplyRules(uint32_t service, Catalog* output) {
    ServiceRules& rules = output->rules[service];
    const std::vector<uint32_t>& raw = rules.raw_parameters;
    if (raw.size() < 2u || raw[0] != 364u) return false;
    rules.max_remaining_days = raw[0];
    if (service == 2u) {
        // Preserve 100/70/30 and summon IDs without inventing their formula.
        if (raw.size() != 8u || raw[1] > 255u ||
            raw[2] > 255u || raw[3] > 255u) return false;
        std::set<uint32_t> helper_items;
        for (size_t index = 4u; index < raw.size(); ++index) {
            if (raw[index] == 0u || !helper_items.insert(raw[index]).second)
                return false;
        }
        return true;
    }
    if (service == 8u) {
        if (raw[1] != 0u || raw.size() <= 2u || (raw.size() - 2u) % 2u)
            return false;
        for (size_t index = 2u; index < raw.size(); index += 2u) {
            const uint32_t devil = raw[index], ordinary = raw[index + 1u];
            if (devil == 0u || ordinary == 0u || devil > 0xffffu ||
                ordinary > 0xffffu || devil == ordinary ||
                !output->devil_to_ordinary.insert(
                    std::make_pair(static_cast<int>(devil),
                                   static_cast<int>(ordinary))).second ||
                !output->ordinary_to_devil.insert(
                    std::make_pair(static_cast<int>(ordinary),
                                   static_cast<int>(devil))).second)
                return false;
        }
        return output->devil_to_ordinary.size() == 55u;
    }
    if (service == 7u) {
        if (raw.size() != 2u || raw[1] == 0u || raw[1] >= 100u) return false;
        rules.use_limit = 1u;  // DCEC10 availability gate, not a use count.
        rules.limit_scope = kClientAvailabilityOnly;
        rules.fast_break_reduction_percent = raw[1];
        return true;
    }
    if (raw[1] == 0u || raw[1] > 255u) return false;
    rules.use_limit = raw[1];
    rules.limit_scope = service == 4u ? kDungeonEntryUseLimit : kDailyUseLimit;
    if (rules.limit_scope == kDailyUseLimit)
        rules.absolute_daily_limit = rules.use_limit;
    if (service == 1u) {
        if (raw.size() <= 2u) return false;
        // Absolute cap30 is explicit in current item2681931 [explain].
        rules.absolute_daily_limit = 30u;
        for (size_t index = 2u; index < raw.size(); ++index) {
            if (raw[index] == 0u ||
                !output->double_lottery_items.insert(raw[index]).second)
                return false;
        }
        return true;
    }
    if (service == 3u) return raw.size() == 2u + 7u * 3u;
    if (service == 4u && raw[1] != 1u) return false;
    return raw.size() == 2u;
}
bool ParsePremiumRules(Catalog* output) {
    std::vector<Token> tokens;
    if (!ReadTokens("etc/chn_characpremium.etc", &tokens)) return false;
    size_t cursor = 0u;
    bool seen[kServiceCount] = {};
    while (cursor < tokens.size()) {
        if (tokens[cursor].kind != kTokenType) return false;
        int service = -1;
        for (int candidate = 0; candidate < kServiceCount; ++candidate) {
            if (tokens[cursor].text == kRuleTags[candidate]) service = candidate;
        }
        if (service < 0 || seen[service]) return false;
        seen[service] = true;
        ++cursor;
        std::vector<uint32_t>& values = output->rules[service].raw_parameters;
        while (cursor < tokens.size() && tokens[cursor].kind == kTokenInteger) {
            values.push_back(static_cast<uint32_t>(tokens[cursor++].integer));
        }
        std::string closing = kRuleTags[service];
        closing.insert(1u, "/");
        if (!TakeType(tokens, &cursor, closing.c_str()) ||
            !ApplyRules(static_cast<uint32_t>(service), output)) return false;
    }
    for (int service = 0; service < kServiceCount; ++service) {
        if (!seen[service]) return false;
    }
    return true;
}
bool ReadRawInteger(int* value) {
    float real = 0.0f;
    std::string text;
    const DNFLEX_TOKEN token = ScanAll(value, &real, &text);
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}
bool ParseServicePurchases(Catalog* output) {
    if (!loadRDARScriptFile("", "etc/cerashop.etc")) return false;
    ScriptUnloadGuard unload;
    bool in_section = false;
    for (;;) {
        int first = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(&first, &real, &text);
        if (token == DNF_TOK_EOF || token == DNF_TOK_ERROR) return false;
        if (!in_section) {
            LowerAscii(&text);
            if (token == DNF_TOK_TYPE &&
                text == "[selectable character premium]") in_section = true;
            continue;
        }
        if (token == DNF_TOK_TYPE) {
            LowerAscii(&text);
            return text == "[/selectable character premium]" &&
                   output->purchases.size() == 18u;
        }
        if (token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL)
            return false;
        int item = 0, service = 0, days = 0, win_point = 0, price = 0;
        int sticker = 0, featured = 0, unused = 0;
        if (!ReadRawInteger(&item) || !ReadRawInteger(&service) ||
            !ReadRawInteger(&days) || !ReadRawInteger(&win_point) ||
            !ReadRawInteger(&price) ||
            ScanAll(&unused, &real, &text) != DNF_TOK_STRING ||
            !ReadRawInteger(&sticker) || !ReadRawInteger(&featured) ||
            item <= 0 || days <= 0 || win_point < 0 || price < 0 ||
            sticker < 0 || sticker > 255 || featured < -1) return false;
        // The package display row is not a purchasable SKU.
        if (first == -1 && item == 2681927 && service == -1) continue;
        if (first <= 0 || service < 0 || service >= kServiceCount ||
            output->rules[service].item_id != static_cast<uint32_t>(item) ||
            output->goods[service].count(static_cast<uint32_t>(first)) != 1u ||
            (days != 7 && days != 30) ||
            kExpectedGoods[service][days == 7 ? 0 : 1] !=
                static_cast<uint32_t>(first) ||
            !output->purchases.insert(std::make_pair(
                static_cast<uint32_t>(first),
                Purchase(static_cast<uint32_t>(service),
                         static_cast<uint32_t>(days)))).second) return false;
    }
}
bool ParseServicePack(Catalog* output) {
    if (!loadRDARScriptFile("", "etc/cerashop.etc")) return false;
    ScriptUnloadGuard unload;
    bool in_section = false;
    uint32_t rows = 0u;
    for (;;) {
        int first = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(&first, &real, &text);
        if (token == DNF_TOK_EOF || token == DNF_TOK_ERROR) return false;
        if (!in_section) {
            LowerAscii(&text);
            if (token == DNF_TOK_TYPE &&
                text == "[charac premium package]") in_section = true;
            continue;
        }
        if (token == DNF_TOK_TYPE) {
            LowerAscii(&text);
            return text == "[/charac premium package]" && rows == 1u &&
                   output->pack_goods_no == kExpectedPackGoods;
        }
        if (token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL)
            return false;
        int item = 0, price = 0, raw_a = 0, raw_b = 0, sticker = 0;
        int days = 0, linked = 0;
        std::string display_name;
        if (first <= 0 || !ReadRawInteger(&item) || item <= 0 ||
            !ReadRawInteger(&price) || price <= 0 ||
            ScanAll(&raw_a, &real, &display_name) != DNF_TOK_STRING ||
            display_name.empty() ||
            !ReadRawInteger(&raw_a) || raw_a != 0 ||
            !ReadRawInteger(&raw_b) || raw_b != 0 ||
            !ReadRawInteger(&sticker) || sticker < 0 || sticker > 255 ||
            !ReadRawInteger(&days) || days <= 0 ||
            !ReadRawInteger(&linked) || linked <= 0) return false;
        if (static_cast<uint32_t>(first) != kExpectedPackGoods ||
            static_cast<uint32_t>(item) != kExpectedPackItem ||
            static_cast<uint32_t>(price) != kExpectedPackPrice ||
            static_cast<uint32_t>(days) != kExpectedPackDays) return false;
        output->pack_goods_no = static_cast<uint32_t>(first);
        output->pack_item_id = static_cast<uint32_t>(item);
        output->pack_days = static_cast<uint32_t>(days);
        output->pack_price = static_cast<uint32_t>(price);
        ++rows;
    }
}
// The pack item's [package data] is the authoritative grant list: exactly
// the eight service items, one each, and nothing else.
bool ParseServicePackContents() {
    std::vector<Token> tokens;
    if (!ReadTokens("stackable/cash/chn_contract_devil/chn_60days_pack.stk",
                    &tokens)) return false;
    size_t cursor = 0u;
    while (cursor < tokens.size() &&
           !(tokens[cursor].kind == kTokenType &&
             tokens[cursor].text == "[package data]")) ++cursor;
    if (cursor >= tokens.size()) return false;
    ++cursor;
    bool seen[kPackServiceCount] = {};
    uint32_t count = 0u;
    while (cursor < tokens.size() &&
           !(tokens[cursor].kind == kTokenType &&
             tokens[cursor].text == "[/package data]")) {
        uint32_t item = 0u, stack = 0u;
        if (!TakeInteger(tokens, &cursor, &item) ||
            !TakeInteger(tokens, &cursor, &stack) || stack != 1u)
            return false;
        int service = -1;
        for (int candidate = 0; candidate < kPackServiceCount; ++candidate) {
            if (kExpectedItems[candidate] == item) service = candidate;
        }
        if (service < 0 || seen[service]) return false;
        seen[service] = true;
        ++count;
    }
    return cursor < tokens.size() && count ==
        static_cast<uint32_t>(kPackServiceCount);
}
bool ValidateGoods(const CCeraShopGoods* goods,
                   uint32_t item_id, uint32_t days) {
    return goods && goods->GetGroupIdx() == kCeraShopGroup &&
           // CN display bucket10 is not the DevilContract service enum.
           goods->GetSubGroupIndex() == 10 &&
           goods->GetItemIdx() == static_cast<int>(item_id) &&
           goods->GetStackCount() == 1 &&
           goods->GetExpiryDate() == static_cast<int>(days);
}
bool ValidatePackGoods(const CCeraShopGoods* goods, uint32_t item_id,
                       uint32_t days, uint32_t price) {
    return goods && goods->GetGroupIdx() == kCeraShopGroup &&
           // CN display bucket8 holds character-premium packages.
           goods->GetSubGroupIndex() == 8 &&
           goods->GetItemIdx() == static_cast<int>(item_id) &&
           goods->GetStackCount() == 1 &&
           goods->GetExpiryDate() == static_cast<int>(days) &&
           goods->GetCeraPrice() == static_cast<int>(price);
}
bool ValidateLoadedOwners(Catalog* catalog) {
    CDataManager* const manager = G_CDataManager();
    if (!manager) return false;
    for (uint32_t service = 0u; service < kServiceCount; ++service) {
        const ServiceRules& rules = catalog->rules[service];
        if (!manager->find_item(static_cast<int>(rules.item_id))) return false;
        for (uint32_t option = 0u; option < 2u; ++option) {
            const uint32_t goods_no = kExpectedGoods[service][option];
            const uint32_t days = option == 0u ? 7u : 30u;
            if (catalog->goods[service].count(goods_no) != 1u ||
                catalog->purchases.count(goods_no) != 1u ||
                catalog->purchases.find(goods_no)->second.service != service ||
                catalog->purchases.find(goods_no)->second.days != days ||
                !ValidateGoods(manager->FindGoods(static_cast<int>(goods_no)),
                               rules.item_id, days))
                return false;
        }
    }
    for (std::set<uint32_t>::const_iterator item =
             catalog->double_lottery_items.begin();
         item != catalog->double_lottery_items.end(); ++item) {
        if (!manager->find_item(static_cast<int>(*item))) return false;
    }
    const std::vector<uint32_t>& helper = catalog->rules[2].raw_parameters;
    for (size_t index = 4u; index < helper.size(); ++index) {
        if (!manager->find_item(static_cast<int>(helper[index]))) return false;
    }
    for (std::map<int, int>::const_iterator pair =
             catalog->devil_to_ordinary.begin();
         pair != catalog->devil_to_ordinary.end(); ++pair) {
        if (!manager->find_quest(pair->first) ||
            !manager->find_quest(pair->second)) return false;
    }
    return catalog->purchases.size() == 18u &&
        catalog->pack_goods_no == kExpectedPackGoods &&
        manager->find_item(static_cast<int>(catalog->pack_item_id)) &&
        ValidatePackGoods(
            manager->FindGoods(static_cast<int>(catalog->pack_goods_no)),
            catalog->pack_item_id, catalog->pack_days, catalog->pack_price);
}
}  // namespace

bool Load() {
    ReadyFlag().store(false);
    Catalog parsed;
    if (!ParseTimeLimitedCatalog(&parsed) || !ParsePremiumRules(&parsed) ||
        !ParseServicePurchases(&parsed) || !ParseServicePack(&parsed) ||
        !ParseServicePackContents() || !ValidateLoadedOwners(&parsed))
        return false;
    Published() = parsed;
    ReadyFlag().store(true);
    return true;
}
bool IsReady() { return ReadyFlag().load(); }

bool ResolveServicePurchase(uint32_t goods_no, uint32_t item_id,
                            int group_index, uint32_t quantity,
                            uint32_t* service_type, uint32_t* duration_days) {
    if (!service_type || !duration_days || !IsReady() || quantity != 1u ||
        group_index != kCeraShopGroup || item_id == 0u || !G_CDataManager())
        return false;
    const std::map<uint32_t, Purchase>::const_iterator found =
        Published().purchases.find(goods_no);
    if (found == Published().purchases.end()) return false;
    const Purchase& purchase = found->second;
    if (Published().rules[purchase.service].item_id != item_id ||
        !ValidateGoods(G_CDataManager()->FindGoods(static_cast<int>(goods_no)),
                       item_id, purchase.days)) return false;
    *service_type = purchase.service;
    *duration_days = purchase.days;
    return true;
}
bool ResolveServicePackPurchase(uint32_t goods_no, uint32_t item_id,
                                int group_index, uint32_t quantity,
                                uint32_t* duration_days) {
    if (!duration_days || !IsReady() || quantity != 1u ||
        group_index != kCeraShopGroup || item_id == 0u || !G_CDataManager())
        return false;
    const Catalog& catalog = Published();
    if (catalog.pack_goods_no != goods_no ||
        catalog.pack_item_id != item_id ||
        !ValidatePackGoods(G_CDataManager()->FindGoods(
                               static_cast<int>(goods_no)),
                           item_id, catalog.pack_days, catalog.pack_price))
        return false;
    *duration_days = catalog.pack_days;
    return true;
}
bool GetServiceRules(uint32_t service_type, ServiceRules* rules) {
    if (!rules || !IsReady() || service_type >= kServiceCount) return false;
    *rules = Published().rules[service_type];
    return true;
}
uint32_t ServiceItemId(uint32_t service_type) {
    return IsReady() && service_type < kServiceCount ?
        Published().rules[service_type].item_id : 0u;
}
bool IsDoubleLotteryItem(uint32_t item_id) {
    return IsReady() && Published().double_lottery_items.count(item_id) == 1u;
}
bool CopyQuestHelperParameters(std::vector<uint32_t>* parameters) {
    if (!parameters || !IsReady()) return false;
    *parameters = Published().rules[2].raw_parameters;
    return true;
}
bool ResolveDailyQuestPurchase(uint32_t goods_no, uint32_t item_id,
                               int group_index, uint32_t* duration_days) {
    if (!duration_days) return false;
    uint32_t service = 0u, days = 0u;
    if (!ResolveServicePurchase(goods_no, item_id, group_index, 1u,
                                &service, &days) ||
        service != kDailyQuestServiceType) return false;
    *duration_days = days;
    return true;
}
bool IsDevilDailyQuest(int quest_id) {
    return IsReady() && Published().devil_to_ordinary.count(quest_id) == 1u;
}
bool IsOrdinaryDailyQuestPairedWithDevil(int quest_id) {
    return IsReady() && Published().ordinary_to_devil.count(quest_id) == 1u;
}
bool FindOrdinaryDailyQuest(int devil_quest_id, int* ordinary_quest_id) {
    if (!ordinary_quest_id || !IsReady()) return false;
    const std::map<int, int>::const_iterator found =
        Published().devil_to_ordinary.find(devil_quest_id);
    if (found == Published().devil_to_ordinary.end()) return false;
    *ordinary_quest_id = found->second;
    return true;
}
bool FindDevilDailyQuest(int ordinary_quest_id, int* devil_quest_id) {
    if (!devil_quest_id || !IsReady()) return false;
    const std::map<int, int>::const_iterator found =
        Published().ordinary_to_devil.find(ordinary_quest_id);
    if (found == Published().ordinary_to_devil.end()) return false;
    *devil_quest_id = found->second;
    return true;
}
uint32_t DailyQuestItemId() { return ServiceItemId(kDailyQuestServiceType); }
size_t DailyQuestPairCount() {
    return IsReady() ? Published().devil_to_ordinary.size() : 0u;
}

}  // namespace cn_devil_contract_catalog
