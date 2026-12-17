#ifndef OLDSRV_OLD_DATA_PVF_LOCALIZATION_CN_DEVIL_CONTRACT_CATALOG_H_
#define OLDSRV_OLD_DATA_PVF_LOCALIZATION_CN_DEVIL_CONTRACT_CATALOG_H_

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace cn_devil_contract_catalog {

enum {
    kServiceCount = 9,
    kDailyQuestServiceType = 8,
    kCeraShopGroup = 9,
    // The 60-day character-premium package grants services 0..7 at once.
    kPackServiceCount = 8,
};

enum UsageLimitScope {
    kNoUseLimit = 0,
    kDailyUseLimit = 1,
    kDungeonEntryUseLimit = 2,
    kClientAvailabilityOnly = 3,
};

struct ServiceRules {
    ServiceRules()
        : item_id(0u), max_remaining_days(0u), use_limit(0u),
          limit_scope(kNoUseLimit), fast_break_reduction_percent(0u),
          absolute_daily_limit(0u), raw_parameters() {}
    uint32_t item_id;
    uint32_t max_remaining_days;
    uint32_t use_limit;
    UsageLimitScope limit_scope;
    uint32_t fast_break_reduction_percent;
    uint32_t absolute_daily_limit;
    // Complete integer payload from the corresponding premium tag,
    // including the max_remaining_days prefix. Unknown fields stay raw.
    std::vector<uint32_t> raw_parameters;
};

// Loads all nine current CN DevilContract services. Publication is
// all-or-nothing: callers never observe a partially parsed catalog.
bool Load();
bool IsReady();

bool ResolveServicePurchase(uint32_t goods_no,
                            uint32_t item_id,
                            int group_index,
                            uint32_t quantity,
                            uint32_t* service_type,
                            uint32_t* duration_days);
// 60-day pack: one CeraShop row that activates services 0..7 together.
// Resolved against the [charac premium package] anchors and the pack
// item's [package data]; no client field is accepted as an entitlement.
bool ResolveServicePackPurchase(uint32_t goods_no,
                                uint32_t item_id,
                                int group_index,
                                uint32_t quantity,
                                uint32_t* duration_days);
bool GetServiceRules(uint32_t service_type, ServiceRules* rules);
uint32_t ServiceItemId(uint32_t service_type);
bool IsDoubleLotteryItem(uint32_t item_id);
// Raw [quest_helper] payload including 364,100,70,30 and the four IDs.
bool CopyQuestHelperParameters(std::vector<uint32_t>* parameters);

// Resolves a paid CeraShop row against both timelimiteditemslist_cn.etc and
// the already-loaded CeraShop goods catalog.  Duration is authoritative PVF
// data; no client field is accepted as a term or entitlement.
bool ResolveDailyQuestPurchase(uint32_t goods_no,
                               uint32_t item_id,
                               int group_index,
                               uint32_t* duration_days);

bool IsDevilDailyQuest(int quest_id);
bool IsOrdinaryDailyQuestPairedWithDevil(int quest_id);
bool FindOrdinaryDailyQuest(int devil_quest_id, int* ordinary_quest_id);
bool FindDevilDailyQuest(int ordinary_quest_id, int* devil_quest_id);

uint32_t DailyQuestItemId();
size_t DailyQuestPairCount();

}  // namespace cn_devil_contract_catalog

#endif  // OLDSRV_OLD_DATA_PVF_LOCALIZATION_CN_DEVIL_CONTRACT_CATALOG_H_
