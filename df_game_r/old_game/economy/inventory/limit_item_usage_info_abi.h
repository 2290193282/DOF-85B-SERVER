#ifndef OLDSRV_GLOBAL_LIMIT_ITEM_USAGE_INFO_ABI_H_
#define OLDSRV_GLOBAL_LIMIT_ITEM_USAGE_INFO_ABI_H_

#include <stddef.h>
#include <stdint.h>

#include <vector>


// IDA unit: 99_misc_global/stLimitItemUsageInfo and nested row values.
// IDA_EA: stLimitItemUsageInfo @0x837C6BE/0x837C6D2; Add @0x891B4A8.
struct stLimitItemUsageInfo {
    struct LimitInfo {
        ~LimitInfo();

        uint8_t flag;
        uint8_t pad_01[3];
        int32_t item_id;
        int32_t usage_count;
    };

    stLimitItemUsageInfo();
    ~stLimitItemUsageInfo();

    void Add(char flag, int item_id, int usage_count);

    std::vector<LimitInfo> values;
};

static_assert(sizeof(stLimitItemUsageInfo::LimitInfo) == 0x0Cu,
              "LimitInfo IDA ABI size must stay 0x0C");
static_assert(sizeof(stLimitItemUsageInfo) == 0x0Cu,
              "stLimitItemUsageInfo IDA ABI size must stay 0x0C");

// IDA unit: 99_misc_global/stResetItemInfo and nested row values.
struct stResetItemInfo {
    struct ResetItem {
        ~ResetItem();

        int32_t item_id;
        int32_t reset_time;
    };

    stResetItemInfo();
    ~stResetItemInfo();

    void Add(int item_id, int reset_time);

    std::vector<ResetItem> values;
};

static_assert(sizeof(stResetItemInfo::ResetItem) == 0x08u,
              "ResetItem IDA ABI size must stay 0x08");
static_assert(sizeof(stResetItemInfo) == 0x0Cu,
              "stResetItemInfo IDA ABI size must stay 0x0C");

// IDA unit: 99_misc_global/stRefillItemInfo and nested row values.
struct stRefillItemInfo {
    struct RefillItem {
        ~RefillItem();

        int32_t item_id;
        int32_t refill_count;
        int32_t refill_time;
        int32_t refill_mode;
    };

    stRefillItemInfo();
    ~stRefillItemInfo();

    void Add(int item_id,
             int refill_count,
             int refill_time,
             int refill_mode);

    std::vector<RefillItem> values;
};

static_assert(sizeof(stRefillItemInfo::RefillItem) == 0x10u,
              "RefillItem DNF12 ABI size must stay 0x10");
static_assert(sizeof(stRefillItemInfo) == 0x0Cu,
              "stRefillItemInfo IDA ABI size must stay 0x0C");

// The current DNF12 CN script declares this section explicitly but contains
// zero rows.  Keep a formal owner in the aggregate ABI; the importer rejects
// non-empty content until a row schema is evidenced instead of guessing it.
struct stCharacDailyItemMailInfo {
    stCharacDailyItemMailInfo();
    ~stCharacDailyItemMailInfo();

    std::vector<uint8_t> rows;
};

static_assert(sizeof(stCharacDailyItemMailInfo) == 0x0Cu,
              "stCharacDailyItemMailInfo DNF12 ABI size must stay 0x0C");

struct stAccountRefillItemInfo {
    struct AccountRefillItem {
        ~AccountRefillItem();

        int32_t item_id;
        int32_t refill_count;
        int32_t start_time;
        int32_t end_time;
        int32_t refill_mode;
        uint32_t weekday;
    };

    stAccountRefillItemInfo();
    ~stAccountRefillItemInfo();

    void Add(int item_id,
             int refill_count,
             int start_time,
             int end_time,
             int refill_mode,
             unsigned int weekday);

    std::vector<AccountRefillItem> values;
};

static_assert(sizeof(stAccountRefillItemInfo::AccountRefillItem) == 0x18u,
              "AccountRefillItem DNF12 ABI size must stay 0x18");
static_assert(sizeof(stAccountRefillItemInfo) == 0x0Cu,
              "stAccountRefillItemInfo DNF12 ABI size must stay 0x0C");

// IDA unit: 99_misc_global/stLimitItemUsageInfoEx.
struct stLimitItemUsageInfoEx {
    stLimitItemUsageInfoEx();
    ~stLimitItemUsageInfoEx();

    stLimitItemUsageInfo limit_item_usage_info;
    stResetItemInfo reset_item_info;
    stRefillItemInfo refill_item_info;
    stCharacDailyItemMailInfo charac_daily_item_mail_info;
    stAccountRefillItemInfo account_refill_item_info;
};

static_assert(offsetof(stLimitItemUsageInfoEx,
                       charac_daily_item_mail_info) == 0x24u,
              "charac daily mail owner must follow legacy prefix");
static_assert(offsetof(stLimitItemUsageInfoEx,
                       account_refill_item_info) == 0x30u,
              "account refill owner offset drift");
static_assert(sizeof(stLimitItemUsageInfoEx) == 0x3Cu,
              "stLimitItemUsageInfoEx DNF12 ABI size must stay 0x3C");


#endif  // OLDSRV_GLOBAL_LIMIT_ITEM_USAGE_INFO_ABI_H_
