#include "old_game/economy/inventory/item_list.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/config/pvf_region_profile.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/avatar_type_select_runtime.h"
#include "old_game/economy/mall/avatar_purchase_selection.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/data/sync_script.h"
#include "old_data/PVF/equipment/random_option_script.h"
#include "old_game/dungeon/instance/compound_extream_dun_item_runtime.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>


namespace {

typedef std::map<int, std::map<int, BaseItemValue> > RandomBaseItemMap;

typedef void (*VirtualDeleteFn)(CItem*);

void DeleteItemThroughOldVtable(CItem* item) {
    if (item != 0) {
        void** vtable = *reinterpret_cast<void***>(item);
        reinterpret_cast<VirtualDeleteFn>(vtable[1])(item);
    }
}

void LogItemInitFailure(int line, const char* text) {
    LogManager::logFormat(1, "item.cpp", "bool CItemList::init()", line,
                          "%s", text);
}

RandomBaseItemMap* RandomBaseItems() {
    return &G_CDataManager()->get_random_option_script()->base_items;
}

typedef std::map<int, std::vector<std::vector<int> > >
    RecommendedAvatarMap;

const char kChinaCashShopCatalog[] = "Etc/CeraShop.etc";

int ScanCashShopInt() {
    return ScanInt(static_cast<bool*>(0));
}

void ReadCashShopText() {
    std::string ignored;
    ScanStr(&ignored);
}

void ReadAvatarItems(std::vector<STCeraShopItem>& output,
                     int& sequence,
                     bool store) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.raw_04 = sequence++;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.expiry_date = static_cast<int16_t>(ScanCashShopInt());
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.featured_idx = ScanCashShopInt();
        item.raw_3c = static_cast<uint8_t>(ScanCashShopInt());
        item.group_idx = 0;
        item.stack_count = 1;
        item.item_type = 0;
        if (!store) {
            item.raw_7c = ScanCashShopInt();
        } else {
            output.push_back(item);
        }
    }
}

void ReadGenericCashShopItems(std::vector<STCeraShopItem>& output,
                              int group_index,
                              uint8_t item_type) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.item_type = item_type;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.stack_count = ScanCashShopInt();
        item.gold_price = ScanCashShopInt();
        item.win_point = ScanCashShopInt();
        item.cera_price = ScanCashShopInt();
        ReadCashShopText();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.featured_idx = ScanCashShopInt();
        item.raw_40 = "";
        item.group_idx = group_index;
        output.push_back(item);
    }
}

void ReadMileageCashShopItems(std::vector<STCeraShopItem>& output) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.group_idx = 11;
        item.compare_key = goods_no;
        item.item_type = static_cast<uint8_t>(ScanCashShopInt());
        item.item_idx = ScanCashShopInt();
        item.stack_count = ScanCashShopInt();
        item.mileage_price = ScanCashShopInt();
        ReadCashShopText();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.raw_40 = "";
        output.push_back(item);
    }
}

// Permissive readers retained only for the separately configured sudden-shop
// resources.  The main May-2015 CN catalog is routed to the strict parser
// below before this legacy auxiliary-resource path can run.
void ReadChinaVisualCashShopItems(std::vector<STCeraShopItem>& output) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.raw_24 = ScanCashShopInt();
        item.expiry_date = static_cast<int16_t>(ScanCashShopInt());
        item.win_point = ScanCashShopInt();
        item.cera_price = ScanCashShopInt();
        ReadCashShopText();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.group_idx = 2;
        item.stack_count = 1;
        item.item_type = 2;
        item.raw_40 = "";
        output.push_back(item);
    }
}

void ReadChinaPackageCashShopItems(std::vector<STCeraShopItem>& output) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.gold_price = ScanCashShopInt();
        item.win_point = ScanCashShopInt();
        item.cera_price = ScanCashShopInt();
        ReadCashShopText();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.featured_idx = ScanCashShopInt();
        item.expiry_date = static_cast<int16_t>(ScanCashShopInt());
        item.raw_3c = static_cast<uint8_t>(ScanCashShopInt());
        // CN adds one final package selector/job field after the two
        // 0xffffffff-compatible fields.  Failing to consume it shifts every
        // following row and turns that selector into a fake goods number.
        item.raw_7c = ScanCashShopInt();
        item.group_idx = 7;
        item.stack_count = 1;
        item.item_type = 7;
        item.raw_40 = "";
        output.push_back(item);
    }
}

void ReadChinaSelectablePremiumItems(
    std::vector<STCeraShopItem>& output) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.raw_24 = ScanCashShopInt();
        item.expiry_date = static_cast<int16_t>(ScanCashShopInt());
        item.win_point = ScanCashShopInt();
        item.cera_price = ScanCashShopInt();
        ReadCashShopText();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.featured_idx = ScanCashShopInt();
        item.group_idx = 9;
        item.stack_count = 1;
        item.item_type = 9;
        item.raw_40 = "";
        output.push_back(item);
    }
}

void ReadChinaCharacterPremiumPackages(
    std::vector<STCeraShopItem>& output) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }

        STCeraShopItem item;
        item.compare_key = goods_no;
        item.item_idx = ScanCashShopInt();
        item.cera_price = ScanCashShopInt();
        ReadCashShopText();
        item.raw_24 = ScanCashShopInt();
        item.raw_28 = ScanCashShopInt();
        item.sticker = static_cast<uint8_t>(ScanCashShopInt());
        item.expiry_date = static_cast<int16_t>(ScanCashShopInt());
        item.raw_7c = ScanCashShopInt();
        item.group_idx = 9;
        item.stack_count = 1;
        item.item_type = 9;
        item.raw_40 = "";
        output.push_back(item);
    }
}

void SetCashShopItemFlag(std::vector<STCeraShopItem>* groups,
                         int goods_no,
                         int flag_offset) {
    for (int group = 0; group <= 15; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (item->compare_key != goods_no) {
                continue;
            }
            if (flag_offset == 0x50) {
                item->gift_disallowance = 1;
            } else if (flag_offset == 0x51) {
                item->cera_point_disallowance = 1;
            } else {
                item->raw_52 = 1;
            }
            break;
        }
    }
}

void ReadCashShopDisallowance(std::vector<STCeraShopItem>* groups,
                              int flag_offset) {
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }
        SetCashShopItemFlag(groups, goods_no, flag_offset);
    }
}

void ReadChinaBuyOnlyCeraItems(std::vector<STCeraShopItem>* groups) {
    std::vector<int> item_indexes;
    bool success = false;
    for (;;) {
        const int item_index = ScanInt(&success);
        if (!success) {
            break;
        }
        item_indexes.push_back(item_index);
    }

    // CN [buy only cera] is keyed by item template, not goods number.  Its
    // meaning is exactly the existing cera-point-disallowance flag consumed
    // by ProcessBuyRequestEx when buy_type == 1.
    for (int group = 0; group != 16; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (std::find(item_indexes.begin(), item_indexes.end(),
                          item->item_idx) != item_indexes.end()) {
                item->cera_point_disallowance = 1;
            }
        }
    }
}

void ConsumeCashShopInts() {
    bool success = false;
    for (;;) {
        ScanInt(&success);
        if (!success) {
            break;
        }
    }
}

bool SkipChinaCashShopMetadataSection(const std::string& opening_tag) {
    if (opening_tag.size() < 3u || opening_tag[0] != '[' ||
        opening_tag[1] == '/') {
        return false;
    }
    const std::string expected_closing = "[/" + opening_tag.substr(1u);
    std::string closing_tag;
    return ScanType(closing_tag, false) == 1 &&
           closing_tag == expected_closing;
}

bool ReadCashShopBonusItems(
    std::vector<stCeraShopBonusInfo_t>& bonus_items) {
    bool success = false;
    for (;;) {
        stCeraShopBonusInfo_t bonus;
        bonus.raw_00 = ScanInt(&success);
        if (!success) {
            return true;
        }
        bonus.raw_04 = ScanInt(&success);
        if (!success) {
            return false;
        }
        const int item_count = ScanInt(&success);
        if (!success) {
            return false;
        }

        int rate_sum = 0;
        bonus.bonus_items.reserve(item_count);
        for (int index = 0; index < item_count; ++index) {
            stCeraShopBonusItemInfo_t item;
            item.item_index = ScanInt(&success);
            if (!success) {
                return false;
            }
            item.count = static_cast<uint16_t>(ScanInt(&success));
            if (!success) {
                return false;
            }
            item.reserved_06 = 0;
            item.rate = ScanInt(&success);
            if (!success) {
                return false;
            }
            rate_sum += item.rate;
            bonus.bonus_items.push_back(item);
        }

        if (rate_sum != 1000) {
            std::printf("bonus rate error %d", rate_sum);
            return false;
        }
        bonus_items.push_back(bonus);
    }
}

void ApplyNotStackableBuy(std::vector<STCeraShopItem>* groups) {
    std::vector<int> goods_numbers;
    bool success = false;
    for (;;) {
        const int goods_no = ScanInt(&success);
        if (!success) {
            break;
        }
        goods_numbers.push_back(goods_no);
    }

    for (int group = 0; group <= 15; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            for (std::vector<int>::const_iterator goods_no =
                     goods_numbers.begin();
                 goods_no != goods_numbers.end(); ++goods_no) {
                if (item->compare_key == *goods_no) {
                    item->stack_buyable = 0;
                }
            }
        }
    }
}

void ReadRecommendedAvatarList(RecommendedAvatarMap* recommendations) {
    bool success = false;
    for (;;) {
        const unsigned int key =
            static_cast<unsigned int>(ScanInt(&success));
        if (!success) {
            break;
        }
        std::vector<int> selection;
        for (int index = 0; index <= 9; ++index) {
            int value = ScanCashShopInt();
            if (!value) {
                value = -1;
            }
            selection.push_back(value);
        }
        if (key <= 10u && recommendations) {
            (*recommendations)[static_cast<int>(key)].push_back(selection);
        }
    }
}

void ConsumeCashShopIntPairs() {
    bool success = false;
    for (;;) {
        ScanInt(&success);
        if (!success) {
            break;
        }
        ScanInt(&success);
        if (!success) {
            break;
        }
    }
}

void MarkFeaturedGoodsGiftDisallowed(
    std::vector<STCeraShopItem>* groups) {
    for (int group = 0; group <= 15; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (item->featured_idx) {
                item->gift_disallowance = 1;
            }
        }
    }
}

bool IsChinaCashShopGoodsNumber(int value, bool allow_sentinel) {
    return value > 0 || (allow_sentinel && value == -1);
}

bool IsChinaCashShopByteOrSentinel(int value) {
    return value >= -1 && value <= 0xff;
}

bool ReadChinaIntegerListSection(const char* closing_tag,
                                 std::vector<int>* values) {
    if (closing_tag == 0 || values == 0) {
        return false;
    }
    values->clear();
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return !values->empty() && token.text == closing_tag;
        }
        if (!strict_rdar::IsInteger(token)) {
            return false;
        }
        values->push_back(token.integer_value);
    }
}

bool ReadChinaStringListSection(const char* closing_tag) {
    if (closing_tag == 0) {
        return false;
    }
    bool saw_value = false;
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return saw_value && token.text == closing_tag;
        }
        if (token.type != DNF_TOK_STRING || token.text.empty()) {
            return false;
        }
        saw_value = true;
    }
}

bool ReadChinaIntegerRowsSection(const char* closing_tag,
                                 int row_width) {
    if (closing_tag == 0 || row_width <= 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == closing_tag;
        }
        if (!strict_rdar::IsInteger(first)) {
            return false;
        }
        for (int column = 1; column != row_width; ++column) {
            int ignored = 0;
            if (!strict_rdar::ReadInteger(&ignored)) {
                return false;
            }
        }
        saw_row = true;
    }
}

bool ReadChinaEmptySection(const char* closing_tag) {
    return strict_rdar::ReadType(closing_tag);
}

bool ReadChinaAvatarSection(std::vector<STCeraShopItem>* output,
                            int* sequence) {
    if (output == 0 || sequence == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == "[/avatar]";
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, true)) {
            return false;
        }

        int item_index = 0;
        int expiry_date = 0;
        int sticker = 0;
        int featured_index = 0;
        int raw_flag = 0;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&expiry_date) ||
            expiry_date < -1 || expiry_date > 0x7fff ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff ||
            !strict_rdar::ReadInteger(&featured_index) ||
            featured_index < -1 ||
            !strict_rdar::ReadInteger(&raw_flag) ||
            !IsChinaCashShopByteOrSentinel(raw_flag)) {
            return false;
        }

        STCeraShopItem item;
        item.raw_04 = (*sequence)++;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.expiry_date = static_cast<int16_t>(expiry_date);
        item.sticker = static_cast<uint8_t>(sticker);
        item.featured_idx = featured_index;
        item.raw_3c = static_cast<uint8_t>(raw_flag);
        item.group_idx = 0;
        item.stack_count = 1;
        item.item_type = 0;
        output->push_back(item);
        saw_row = true;
    }
}

bool ReadChinaStandardProductSection(
    const char* closing_tag,
    std::vector<STCeraShopItem>* output,
    int group_index,
    uint8_t item_type) {
    if (closing_tag == 0 || output == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == closing_tag;
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, false)) {
            return false;
        }

        int item_index = 0;
        int stack_count = 0;
        int gold_price = 0;
        int win_point = 0;
        int cera_price = 0;
        int sticker = 0;
        int featured_index = 0;
        std::string display_name;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&stack_count) || stack_count <= 0 ||
            !strict_rdar::ReadInteger(&gold_price) || gold_price < 0 ||
            !strict_rdar::ReadInteger(&win_point) || win_point < 0 ||
            !strict_rdar::ReadInteger(&cera_price) || cera_price < 0 ||
            !strict_rdar::ReadString(&display_name) ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff ||
            !strict_rdar::ReadInteger(&featured_index) ||
            featured_index < -1) {
            return false;
        }

        STCeraShopItem item;
        item.item_type = item_type;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.stack_count = stack_count;
        item.gold_price = gold_price;
        item.win_point = win_point;
        item.cera_price = cera_price;
        item.sticker = static_cast<uint8_t>(sticker);
        item.featured_idx = featured_index;
        item.raw_40 = "";
        item.group_idx = group_index;
        output->push_back(item);
        saw_row = true;
    }
}

bool ReadChinaVisualSection(std::vector<STCeraShopItem>* output) {
    if (output == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == "[/visual]";
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, false)) {
            return false;
        }

        int item_index = 0;
        int raw_value = 0;
        int duration_days = 0;
        int win_point = 0;
        int cera_price = 0;
        int sticker = 0;
        std::string display_name;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&raw_value) || raw_value < -1 ||
            !strict_rdar::ReadInteger(&duration_days) ||
            duration_days < 0 || duration_days > 0x7fff ||
            !strict_rdar::ReadInteger(&win_point) || win_point < 0 ||
            !strict_rdar::ReadInteger(&cera_price) || cera_price < 0 ||
            !strict_rdar::ReadString(&display_name) ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff) {
            return false;
        }

        STCeraShopItem item;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.raw_24 = raw_value;
        item.expiry_date = static_cast<int16_t>(duration_days);
        item.win_point = win_point;
        item.cera_price = cera_price;
        item.sticker = static_cast<uint8_t>(sticker);
        item.group_idx = 2;
        item.stack_count = 1;
        // The CN client keeps [visual] in its dedicated display bucket 17.
        // Keep the server business group at 2 (normal item processing), but
        // preserve the client bucket in STCeraShopItem::item_type so CMD64
        // result packets can echo the group the client used to look up goods.
        item.item_type = 17;
        item.raw_40 = "";
        output->push_back(item);
        saw_row = true;
    }
}

bool ReadChinaPackageSection(const char* closing_tag,
                             std::vector<STCeraShopItem>* output,
                             uint8_t item_type) {
    if (closing_tag == 0 || output == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == closing_tag;
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, false)) {
            return false;
        }

        int item_index = 0;
        int gold_price = 0;
        int win_point = 0;
        int cera_price = 0;
        int sticker = 0;
        int featured_index = 0;
        int expiry_date = 0;
        int raw_flag = 0;
        int selector = 0;
        std::string display_name;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&gold_price) || gold_price < 0 ||
            !strict_rdar::ReadInteger(&win_point) || win_point < 0 ||
            !strict_rdar::ReadInteger(&cera_price) || cera_price < 0 ||
            !strict_rdar::ReadString(&display_name) ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff ||
            !strict_rdar::ReadInteger(&featured_index) ||
            featured_index < -1 ||
            !strict_rdar::ReadInteger(&expiry_date) ||
            expiry_date < -1 || expiry_date > 0x7fff ||
            !strict_rdar::ReadInteger(&raw_flag) ||
            !IsChinaCashShopByteOrSentinel(raw_flag) ||
            !strict_rdar::ReadInteger(&selector) ||
            !IsChinaCashShopByteOrSentinel(selector)) {
            return false;
        }

        STCeraShopItem item;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.gold_price = gold_price;
        item.win_point = win_point;
        item.cera_price = cera_price;
        item.sticker = static_cast<uint8_t>(sticker);
        item.featured_idx = featured_index;
        item.expiry_date = static_cast<int16_t>(expiry_date);
        item.raw_3c = static_cast<uint8_t>(raw_flag);
        item.raw_7c = selector;
        item.group_idx = 7;
        item.stack_count = 1;
        // Package-family rows are processed by the legacy server group 7,
        // while the CN client has distinct display buckets for ordinary
        // packages (8), regular packages (21), and community/marriage
        // packages (22).  Keep this byte as the client bucket; group_idx
        // remains the internal business route below.
        item.item_type = item_type;
        item.raw_40 = "";
        output->push_back(item);
        saw_row = true;
    }
}

bool ReadChinaSelectablePremiumSection(
    std::vector<STCeraShopItem>* output) {
    if (output == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row &&
                   first.text == "[/selectable character premium]";
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, true)) {
            return false;
        }

        int item_index = 0;
        int raw_value = 0;
        int duration_days = 0;
        int win_point = 0;
        int cera_price = 0;
        int sticker = 0;
        int featured_index = 0;
        std::string display_name;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&raw_value) || raw_value < -1 ||
            !strict_rdar::ReadInteger(&duration_days) ||
            duration_days < 0 || duration_days > 0x7fff ||
            !strict_rdar::ReadInteger(&win_point) || win_point < 0 ||
            !strict_rdar::ReadInteger(&cera_price) || cera_price < 0 ||
            !strict_rdar::ReadString(&display_name) ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff ||
            !strict_rdar::ReadInteger(&featured_index) ||
            featured_index < -1) {
            return false;
        }

        STCeraShopItem item;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.raw_24 = raw_value;
        item.expiry_date = static_cast<int16_t>(duration_days);
        item.win_point = win_point;
        item.cera_price = cera_price;
        item.sticker = static_cast<uint8_t>(sticker);
        item.featured_idx = featured_index;
        item.group_idx = 9;
        item.stack_count = 1;
        // [selectable character premium] is stored by the CN client in
        // display bucket 10 (the server business group remains 9).
        item.item_type = 10;
        item.raw_40 = "";
        output->push_back(item);
        saw_row = true;
    }
}

bool ReadChinaCharacterPremiumPackageSection(
    std::vector<STCeraShopItem>* output) {
    if (output == 0) {
        return false;
    }
    bool saw_row = false;
    for (;;) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            return saw_row && first.text == "[/charac premium package]";
        }
        if (!strict_rdar::IsInteger(first) ||
            !IsChinaCashShopGoodsNumber(first.integer_value, false)) {
            return false;
        }

        int item_index = 0;
        int cera_price = 0;
        int raw_value_1 = 0;
        int raw_value_2 = 0;
        int sticker = 0;
        int duration_days = 0;
        int linked_goods = 0;
        std::string display_name;
        if (!strict_rdar::ReadInteger(&item_index) || item_index <= 0 ||
            !strict_rdar::ReadInteger(&cera_price) || cera_price < 0 ||
            !strict_rdar::ReadString(&display_name) ||
            !strict_rdar::ReadInteger(&raw_value_1) ||
            !strict_rdar::ReadInteger(&raw_value_2) ||
            !strict_rdar::ReadInteger(&sticker) || sticker < 0 ||
            sticker > 0xff ||
            !strict_rdar::ReadInteger(&duration_days) ||
            duration_days < 0 || duration_days > 0x7fff ||
            !strict_rdar::ReadInteger(&linked_goods) ||
            linked_goods <= 0) {
            return false;
        }

        STCeraShopItem item;
        item.compare_key = first.integer_value;
        item.item_idx = item_index;
        item.cera_price = cera_price;
        item.raw_24 = raw_value_1;
        item.raw_28 = raw_value_2;
        item.sticker = static_cast<uint8_t>(sticker);
        item.expiry_date = static_cast<int16_t>(duration_days);
        item.raw_7c = linked_goods;
        item.group_idx = 9;
        item.stack_count = 1;
        // Character-premium packages share the CN client's ordinary package
        // display bucket 8; keep the server business group at 9.
        item.item_type = 8;
        item.raw_40 = "";
        output->push_back(item);
        saw_row = true;
    }
}

void ApplyChinaNotStackableGoods(
    std::vector<STCeraShopItem>* groups,
    const std::vector<int>& goods_numbers) {
    for (int group = 0; group != 16; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (std::find(goods_numbers.begin(), goods_numbers.end(),
                          item->compare_key) != goods_numbers.end()) {
                item->stack_buyable = 0;
            }
        }
    }
}

void ApplyChinaBuyOnlyCeraItems(
    std::vector<STCeraShopItem>* groups,
    const std::vector<int>& item_indexes) {
    for (int group = 0; group != 16; ++group) {
        for (std::vector<STCeraShopItem>::iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (std::find(item_indexes.begin(), item_indexes.end(),
                          item->item_idx) != item_indexes.end()) {
                item->cera_point_disallowance = 1;
            }
        }
    }
}

bool ReadChinaRecommendedAvatarSection(
    RecommendedAvatarMap* recommendations) {
    std::vector<int> values;
    if (!ReadChinaIntegerListSection("[/recommended avatar list]", &values) ||
        values.empty() || values.size() % 12u != 0u) {
        return false;
    }
    for (size_t offset = 0; offset != values.size(); offset += 12u) {
        const int key = values[offset];
        if (key < 0 || key > 12) {
            return false;
        }
        std::vector<int> selection;
        // The 2015 CN row is key + eleven job selections.  The 0828 reader's
        // key + ten loop would shift all 1,044 rows after the first one.
        for (size_t column = 1u; column != 12u; ++column) {
            const int value = values[offset + column];
            if (value < 0) {
                return false;
            }
            selection.push_back(value == 0 ? -1 : value);
        }
        if (recommendations != 0) {
            (*recommendations)[key].push_back(selection);
        }
    }
    return true;
}

bool ValidateChinaCashShopGoods(
    const std::vector<STCeraShopItem>* groups) {
    if (groups == 0 || groups[0].empty() || groups[1].empty() ||
        groups[2].empty() || groups[3].empty() || groups[7].empty() ||
        groups[9].empty()) {
        return false;
    }

    std::set<int> goods_numbers;
    for (int group = 0; group != 16; ++group) {
        for (std::vector<STCeraShopItem>::const_iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            if (item->item_idx <= 0 ||
                !IsChinaCashShopGoodsNumber(item->compare_key, true)) {
                return false;
            }
            if (item->compare_key != -1 &&
                !goods_numbers.insert(item->compare_key).second) {
                return false;
            }
        }
    }
    return !goods_numbers.empty();
}

bool ImportChinaCashShopCatalogStrict(
    std::vector<STCeraShopItem>* groups,
    RecommendedAvatarMap* recommendations,
    std::vector<int>* category_event_tags) {
    if (groups == 0) {
        return false;
    }
    for (int group = 0; group != 16; ++group) {
        groups[group].clear();
    }

    std::set<std::string> seen_sections;
    int avatar_sequence = 0;
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            break;
        }
        if (token.type != DNF_TOK_TYPE || token.text.size() < 3u ||
            token.text[0] != '[' || token.text[1] == '/' ||
            !seen_sections.insert(token.text).second) {
            return false;
        }

        const std::string& tag = token.text;
        bool parsed = false;
        if (tag == "[avatar]") {
            parsed = ReadChinaAvatarSection(&groups[0], &avatar_sequence);
        } else if (tag == "[coin]") {
            parsed = ReadChinaStandardProductSection(
                "[/coin]", &groups[1], 1, 2);
        } else if (tag == "[item]") {
            parsed = ReadChinaStandardProductSection(
                "[/item]", &groups[2], 2, 3);
        } else if (tag == "[material]") {
            parsed = ReadChinaStandardProductSection(
                "[/material]", &groups[2], 2, 18);
        } else if (tag == "[recoveryitem]") {
            parsed = ReadChinaStandardProductSection(
                "[/recoveryitem]", &groups[2], 2, 19);
        } else if (tag == "[community item]") {
            parsed = ReadChinaStandardProductSection(
                "[/community item]", &groups[2], 2, 23);
        } else if (tag == "[premium]") {
            parsed = ReadChinaStandardProductSection(
                "[/premium]", &groups[9], 9, 10);
        } else if (tag == "[selectable character premium]") {
            parsed = ReadChinaSelectablePremiumSection(&groups[9]);
        } else if (tag == "[visual]") {
            parsed = ReadChinaVisualSection(&groups[2]);
        } else if (tag == "[creature]") {
            parsed = ReadChinaStandardProductSection(
                "[/creature]", &groups[3], 3, 4);
        } else if (tag == "[community package]") {
            parsed = ReadChinaPackageSection(
                "[/community package]", &groups[7], 22);
        } else if (tag == "[regular package]") {
            parsed = ReadChinaPackageSection(
                "[/regular package]", &groups[7], 21);
        } else if (tag == "[package]") {
            parsed = ReadChinaPackageSection("[/package]", &groups[7], 8);
        } else if (tag == "[charac premium package]") {
            parsed = ReadChinaCharacterPremiumPackageSection(&groups[9]);
        } else if (tag == "[shop button list and sequence]") {
            parsed = ReadChinaStringListSection(
                "[/shop button list and sequence]");
        } else if (tag == "[category event tag]") {
            std::vector<int> values;
            parsed = ReadChinaIntegerListSection(
                "[/category event tag]", &values);
            if (parsed && category_event_tags != 0) {
                category_event_tags->insert(category_event_tags->end(),
                                            values.begin(), values.end());
            }
        } else if (tag == "[buy restrict item]") {
            parsed = ReadChinaIntegerRowsSection(
                "[/buy restrict item]", 4);
        } else if (tag == "[discount list]") {
            parsed = ReadChinaEmptySection("[/discount list]");
        } else if (tag == "[common character premium detail]") {
            parsed = ReadChinaIntegerRowsSection(
                "[/common character premium detail]", 8);
        } else if (tag == "[gift disallowance]") {
            std::vector<int> values;
            parsed = ReadChinaIntegerListSection(
                "[/gift disallowance]", &values);
            if (parsed) {
                for (std::vector<int>::const_iterator value = values.begin();
                     value != values.end(); ++value) {
                    if (*value <= 0) {
                        return false;
                    }
                    SetCashShopItemFlag(groups, *value, 0x50);
                }
            }
        } else if (tag == "[hotnew sell ipg]") {
            parsed = ReadChinaIntegerRowsSection(
                "[/hotnew sell ipg]", 2);
        } else if (tag == "[default promotion page]") {
            parsed = ReadChinaIntegerRowsSection(
                "[/default promotion page]", 2);
        } else if (tag == "[specific product mileage]") {
            parsed = ReadChinaEmptySection(
                "[/specific product mileage]");
        } else if (tag == "[buy only cera]") {
            std::vector<int> values;
            parsed = ReadChinaIntegerListSection(
                "[/buy only cera]", &values);
            if (parsed) {
                for (std::vector<int>::const_iterator value = values.begin();
                     value != values.end(); ++value) {
                    if (*value <= 0) {
                        return false;
                    }
                }
                ApplyChinaBuyOnlyCeraItems(groups, values);
            }
        } else if (tag == "[btn control]") {
            parsed = ReadChinaIntegerRowsSection("[/btn control]", 4);
        } else if (tag == "[buy only cera point]") {
            std::vector<int> values;
            parsed = ReadChinaIntegerListSection(
                "[/buy only cera point]", &values);
            if (parsed) {
                for (std::vector<int>::const_iterator value = values.begin();
                     value != values.end(); ++value) {
                    if (*value <= 0) {
                        return false;
                    }
                }
            }
        } else if (tag == "[not stackable buy]") {
            std::vector<int> values;
            parsed = ReadChinaIntegerListSection(
                "[/not stackable buy]", &values);
            if (parsed) {
                for (std::vector<int>::const_iterator value = values.begin();
                     value != values.end(); ++value) {
                    if (*value <= 0) {
                        return false;
                    }
                }
                ApplyChinaNotStackableGoods(groups, values);
            }
        } else if (tag == "[recommended avatar list]") {
            parsed = ReadChinaRecommendedAvatarSection(recommendations);
        } else {
            return false;
        }
        if (!parsed) {
            return false;
        }
    }

    static const char* const required_sections[] = {
        "[avatar]",
        "[coin]",
        "[item]",
        "[material]",
        "[recoveryitem]",
        "[premium]",
        "[selectable character premium]",
        "[visual]",
        "[creature]",
        "[community package]",
        "[community item]",
        "[regular package]",
        "[package]",
        "[charac premium package]",
        "[shop button list and sequence]",
        "[category event tag]",
        "[buy restrict item]",
        "[discount list]",
        "[common character premium detail]",
        "[gift disallowance]",
        "[hotnew sell ipg]",
        "[default promotion page]",
        "[specific product mileage]",
        "[buy only cera]",
        "[btn control]",
        "[buy only cera point]",
        "[not stackable buy]",
        "[recommended avatar list]",
    };
    if (seen_sections.size() !=
        sizeof(required_sections) / sizeof(required_sections[0])) {
        return false;
    }
    for (size_t index = 0;
         index != sizeof(required_sections) / sizeof(required_sections[0]);
         ++index) {
        if (seen_sections.find(required_sections[index]) ==
            seen_sections.end()) {
            return false;
        }
    }

    MarkFeaturedGoodsGiftDisallowed(groups);
    return ValidateChinaCashShopGoods(groups);
}

}  // namespace

// IDA_EA: 0x88FDCB5
// IDA_NAME: _Z22importCashShopItemListPcPSt6vectorI14STCeraShopItemSaIS1_EERS0_I21stCeraShopBonusInfo_tSaIS5_EEPvPiPSt3mapIiS0_IS0_IiSaIiEESaISD_EESt4lessIiESaISt4pairIKiSF_EEEPSD_
// DEMANGLED: importCashShopItemList(char *, vector<STCeraShopItem> *,
//             vector<stCeraShopBonusInfo_t> &, void *, int *,
//             map<int,vector<vector<int> > > *, vector<int> *)
bool importCashShopItemList(
    char* filename,
    std::vector<STCeraShopItem>* groups,
    std::vector<stCeraShopBonusInfo_t>& bonus_items,
    void* unused,
    int* max_gift_count,
    RecommendedAvatarMap* recommendations,
    std::vector<int>* category_event_tags) {
    (void)unused;
    if (!loadRDARScriptFile("", filename)) {
        return false;
    }

    // The matching May-2015 CN catalog has its own closed grammar.  A parse
    // failure is a startup failure; it must never fall through to the shorter
    // NewCashShop-era reader or silently accept a newly introduced TYPE.
    if (std::strcmp(filename, kChinaCashShopCatalog) == 0) {
        return ImportChinaCashShopCatalogStrict(
            groups, recommendations, category_event_tags);
    }

    // Every Load_Goods_File call owns a fresh catalog projection.  Clear once
    // up front and append all CN sibling sections; clearing again at
    // [package] would erase [community package] and [regular package], which
    // occur earlier in the May-2015 file.
    for (int group = 0; group != 16; ++group) {
        groups[group].clear();
    }
    std::string tag;
    std::string ignored;
    bool success = false;
    int avatar_sequence = 0;

    while (ScanType(tag, true) == 1) {
        if (tag == "[cerashop banner]") {
            ScanInt(&success);
        }
        if (tag == "[npc info]") {
            for (int index = 0; index <= 15; ++index) {
                ScanStr(&ignored);
                ScanCashShopInt();
            }
        }

        if (tag == "[category event tag]") {
            for (;;) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                if (category_event_tags) {
                    category_event_tags->push_back(value);
                }
            }
        } else if (tag == "[avatar]" || tag == "[national avatar]") {
            ReadAvatarItems(groups[0], avatar_sequence, true);
        } else if (tag == "[dont trade avatar]") {
            ReadAvatarItems(groups[0], avatar_sequence, false);
        } else if (tag == "[coin]" || tag == "[national coin]") {
            ReadGenericCashShopItems(groups[1], 1, 1);
        } else if (tag == "[avatar dye]") {
            ReadGenericCashShopItems(groups[15], 2, 2);
        } else if (tag == "[item]" || tag == "[national item]") {
            ReadGenericCashShopItems(groups[2], 2, 2);
        } else if (tag == "[material]" || tag == "[recoveryitem]" ||
                   tag == "[community item]") {
            // All three are ordinary nine-token stackable product rows in
            // the CN catalog (goods,item,count,gold,win,cera,name,flags...).
            ReadGenericCashShopItems(groups[2], 2, 2);
        } else if (tag == "[visual]") {
            ReadChinaVisualCashShopItems(groups[2]);
        } else if (tag == "[premium]" || tag == "[national premium]") {
            ReadGenericCashShopItems(groups[9], 9, 9);
        } else if (tag == "[selectable character premium]") {
            ReadChinaSelectablePremiumItems(groups[9]);
        } else if (tag == "[charac premium package]") {
            ReadChinaCharacterPremiumPackages(groups[9]);
        } else if (tag == "[creature]" || tag == "[national creature]") {
            ReadGenericCashShopItems(groups[3], 3, 3);
        } else if (tag == "[NPC]") {
            ScanInt(&success);
        } else if (tag == "[type]") {
            ScanStr(&ignored);
        } else if (tag == "[item group index]") {
            ScanCashShopInt();
        } else if (tag == "[mileage item]") {
            ReadMileageCashShopItems(groups[11]);
        } else if (tag == "[package]" || tag == "[regular package]" ||
                   tag == "[community package]") {
            ReadChinaPackageCashShopItems(groups[7]);
        } else if (tag == "[cart disallowance]") {
            ReadCashShopDisallowance(groups, 0x52);
        } else if (tag == "[gift disallowance]") {
            ReadCashShopDisallowance(groups, 0x50);
        } else if (tag == "[cerapoint disallowance]") {
            ReadCashShopDisallowance(groups, 0x51);
        } else if (tag == "[max gift count]") {
            const int value = ScanInt(&success);
            if (!success) {
                break;
            }
            if (max_gift_count) {
                *max_gift_count = value;
            }
        } else if (tag == "[bonus item info]") {
            if (!ReadCashShopBonusItems(bonus_items)) {
                return false;
            }
        } else if (tag == "[not stackable buy]") {
            ApplyNotStackableBuy(groups);
        } else if (tag == "[recommended avatar list]") {
            ReadRecommendedAvatarList(recommendations);
        } else if (tag == "[restricted premium map]") {
            ConsumeCashShopIntPairs();
        } else if (tag == "[immediately adaptive product]") {
            for (;;) {
                ScanInt(&success);
                if (!success) {
                    break;
                }
            }
        } else if (tag == "[avatar coin]") {
            ReadGenericCashShopItems(groups[0], 2, 2);
        } else if (tag == "[exceptional product price in first server]") {
            ConsumeCashShopIntPairs();
        } else if (tag == "[buy only cera]") {
            ReadChinaBuyOnlyCeraItems(groups);
        } else if (tag == "[buy only cera point]") {
            // The 2015 file currently contains one item-template id.  The
            // restored value object has no proven normal-Cera-disallow field,
            // so consume the official data without aliasing it onto an
            // unrelated legacy flag.
            ConsumeCashShopInts();
        } else if (tag == "[buy restrict item]" ||
                   tag == "[common character premium detail]" ||
                   tag == "[hotnew sell ipg]" ||
                   tag == "[default promotion page]" ||
                   tag == "[specific product mileage]" ||
                   tag == "[discount list]" || tag == "[btn control]" ||
                   tag == "[shop button list and sequence]") {
            // These are UI/service metadata, not commodity rows.  ScanType on
            // this branch advances silently across their scalar payload and
            // verifies the matching close token without manufacturing
            // CCeraShopGoods entries.
            if (!SkipChinaCashShopMetadataSection(tag)) {
                return false;
            }
        }
    }

    MarkFeaturedGoodsGiftDisallowed(groups);
    return true;
}

// IDA_EA: 0x8510D12
// IDA_NAME: _ZN9CItemListC2Ev
// DEMANGLED: CItemList::CItemList(void)
CItemList::CItemList() {}

// IDA_EA: 0x8510DF6
// IDA_NAME: _ZN9CItemListD2Ev
// DEMANGLED: CItemList::~CItemList()
CItemList::~CItemList() {
    destroy();
}

// IDA_EA: 0x8510F06
// IDA_NAME: _ZN9CItemList7destroyEv
// DEMANGLED: CItemList::destroy(void)
CItemList* CItemList::destroy() {
    for (CItemIndexList::iterator it = items_by_index_.begin();
         it != items_by_index_.end(); ++it) {
        DeleteItemThroughOldVtable(it->second);
    }
    items_by_index_.clear();

    if (item_grade_list_ != 0) {
        for (int grade = 200; grade >= 0; --grade) {
            item_grade_list_[grade].~CItemGradeList();
        }
        ::operator delete[](
            reinterpret_cast<unsigned char*>(item_grade_list_) - 4u);
        item_grade_list_ = 0;
    }
    return this;
}

// IDA_EA: 0x851129E
// IDA_NAME: _ZN9CItemList11insert_itemEiiP5CItem
// DEMANGLED: CItemList::insert_item(int, int, CItem *)
int CItemList::insert_item(int grade, int item_index, CItem* item) {
    if (items_by_index_.find(item_index) != items_by_index_.end()) {
        LogManager::logFormat(1, "item.cpp",
                              "bool CItemList::insert_item(int, int, CItem*)",
                              0x81F,
                              "Insert Fail Item Group[%d] Index: %d",
                              grade, item_index);
        return 0;
    }

    item_grade_list_[grade].insert(std::make_pair(item_index, item));
    items_by_index_.insert(std::make_pair(item_index, item));

    const unsigned long quest_drop_bonus =
        static_cast<unsigned long>(item->GetQuestItemDropBouns());
    if (quest_drop_bonus != 0) {
        quest_drop_bonus_items_.insert(
            std::make_pair(quest_drop_bonus, item_index));
    }

    if (item->vtable_->is_random_option(item) != 0) {
        const BaseItemKey key(static_cast<uint8_t>(item->get_rarity()),
                              static_cast<uint8_t>(item->getUsableLevel()),
                              static_cast<uint16_t>(item->getItemGroupName()));
        const int base_item_key = *reinterpret_cast<const int*>(&key);
        BaseItemValue value;
        value.grade = item->get_grade();
        value.item_index = static_cast<unsigned long>(item->get_index());
        (*RandomBaseItems())[base_item_key].insert(
            std::make_pair(value.grade, value));
    }
    return 1;
}

// IDA_EA: 0x869476E
// IDA_NAME: _ZNK9CItemList21GetQuestItemDropBounsERKm
// DEMANGLED: CItemList::GetQuestItemDropBouns(unsigned long const&)const
int CItemList::GetQuestItemDropBouns(
    const unsigned long& item_drop_bonus) const {
    std::map<unsigned long, int>::const_iterator it =
        quest_drop_bonus_items_.find(item_drop_bonus);
    return it == quest_drop_bonus_items_.end() ? 0 : it->second;
}

// IDA_EA: 0x8510FFA
// IDA_NAME: _ZN9CItemList4initEv
// DEMANGLED: CItemList::init(void)
int CItemList::init() {
    unsigned char* const allocation = static_cast<unsigned char*>(
        ::operator new[](4u + 201u * sizeof(CItemGradeList)));
    *reinterpret_cast<unsigned int*>(allocation) = 201u;
    CItemGradeList* const grades =
        reinterpret_cast<CItemGradeList*>(allocation + 4u);
    for (int grade = 0; grade <= 200; ++grade) {
        new (&grades[grade]) CItemGradeList();
    }
    item_grade_list_ = grades;

    if (load_item_files() != 1) {
        LogItemInitFailure(0x792, "load_item_files() fail");
        return 0;
    }

    GlobalData::s_pCompoundBindCube->after_addItem();

    if (Load_Goods_File(G_CDataManager()->GetCeraShopGoodsName()) != 1) {
        LogItemInitFailure(0x7A5,
                           "Load_Goods_File() of ItemVendingMachine fail ");
        return 0;
    }
    // The CN12 catalog owns its offers in Etc/CeraShop.etc. Its archive has
    // none of the Taiwan CashShop/Sudden_Shop_{1,2,3}.shp catalogs. Select the
    // region's startup graph explicitly after the strict main catalog load.
    if (PvfRegionProfile::current() == PvfRegionProfile::China) {
        return 1;
    }
    if (Load_Goods_File(G_CDataManager()->SuddenShopFileName1()) != 1) {
        LogItemInitFailure(
            0x7C8, "SuddenShopFileName1() of ItemVendingMachine fail ");
        return 0;
    }
    if (Load_Goods_File(G_CDataManager()->SuddenShopFileName2()) != 1) {
        LogItemInitFailure(
            0x7CE, "SuddenShopFileName2() of ItemVendingMachine fail ");
        return 0;
    }
    if (Load_Goods_File(G_CDataManager()->SuddenShopFileName3()) != 1) {
        LogItemInitFailure(
            0x7D4, "SuddenShopFileName3() of ItemVendingMachine fail ");
        return 0;
    }

    return 1;
}

// IDA_EA: 0x85123DA
// IDA_NAME: _ZN9CItemList15Load_Goods_FileEPKc
// DEMANGLED: CItemList::Load_Goods_File(char const*)
bool CItemList::Load_Goods_File(const char* filename) {
    std::vector<STCeraShopItem> groups[16];
    if (importCashShopItemList(
            const_cast<char*>(filename), groups, cera_shop_bonus_items_, 0,
            0, 0, 0) != 1) {
        LogManager::logFormat(
            1, "item.cpp", "bool CItemList::Load_Goods_File(const char*)",
            0xA76, "importCashShopItemList() fail file - %s", filename);
        return false;
    }

    sync_script::GetInstanceSyncScript()->truncateCeraShopItemTable();
    for (int group = 0; group <= 15; ++group) {
        for (std::vector<STCeraShopItem>::const_iterator item =
                 groups[group].begin();
             item != groups[group].end(); ++item) {
            CCeraShopGoods* const goods = new CCeraShopGoods(*item);
            goods_by_index_[item->compare_key] = goods;

            int effective_cera_price = 0;
            if (item->item_idx == 1) {
                effective_cera_price = item->cera_price;
            } else {
                effective_cera_price = item->cera_price;
                if (item->group_idx == 0 &&
                    static_cast<uint32_t>(item->compare_key) <
                        static_cast<uint32_t>(-1)) {
                    CItem* const related_item = reinterpret_cast<CItem*>(
                        static_cast<uintptr_t>(goods->GetRelatedItem()));
                    if (!related_item || !related_item->vtable_ ||
                        !related_item->vtable_->is_avatar_item ||
                        !related_item->vtable_->is_avatar_item(related_item))
                        return false;
                    const std::vector<stAvatarTypeSelect_t>& selections =
                        static_cast<const CEquipItem*>(related_item)->avatar_type_selects_;
                    // DNF12 importer prepends row 0; catalog row 1 is already
                    // vector index 1, exactly as in the purchase owner.
                    unsigned char selection_index = 0;
                    if (!avatar_purchase_selection::Resolve(item->expiry_date,
                            item->expiry_date, selections.size(), selection_index))
                        return false;
                    effective_cera_price = selections[selection_index].cera_price;
                }
            }

            if (effective_cera_price != 0 &&
                static_cast<uint16_t>(item->expiry_date) <= 1u) {
                CItem* const related_item =
                    G_CDataManager()->find_item(item->item_idx);
                if (related_item && item->compare_key != -1) {
                    if (sync_script::GetInstanceSyncScript()
                            ->insertCeraShopItemIntoDB(
                                static_cast<unsigned int>(item->compare_key),
                                static_cast<unsigned int>(item->item_idx),
                                item->stack_count, effective_cera_price,
                                item->expiry_date,
                                related_item->GetItemName(),
                                related_item->GetItemIconName()) != 1) {
                        LogManager::logFormat(
                            1, "item.cpp",
                            "bool CItemList::Load_Goods_File(const char*)",
                            0xB01,
                            "insertCeraShopItemIntoDB() fail IPG - %d",
                            item->compare_key);
                        return false;
                    }
                }
            }

            if (item->featured_idx) {
                restrict_codes_by_item_.insert(std::make_pair(
                    static_cast<unsigned int>(item->item_idx),
                    item->featured_idx));
            }
        }
    }
    return true;
}
