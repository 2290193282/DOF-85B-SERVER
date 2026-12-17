#ifndef OLDSRV_OLD_DATA_DB_EVENT_DB_CN_DEVIL_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_EVENT_DB_CN_DEVIL_CONTRACT_H_

#include "old_data/db/core/db_dispatcher.h"
#include <stddef.h>
#include <stdint.h>

class Stream;
namespace cn_devil_contract_db {

enum {
    kDbSignal = 816,
    kServiceCount = 9,
    kServiceDailyQuest = 8,
    // Receipt-only pseudo service: one billing purchase grants services 0..7
    // for kPackDurationDays. Never appears in cn12_devil_state.
    kPackServiceType = 9,
    kPackDurationDays = 60,
    kResultSuccess = 0,
    kResultDatabaseFailure = 1,
    kResultRejected = 2,
    kResultInvalidRequest = kResultRejected,
    kResultNeedConfirm = 3,
    kResultPaymentPending = 4,
    kResultCancelled = 5,
    kResultRequest = 0xff
};
enum Operation {
    kOperationOpen = 1,
    kOperationRefresh = 2,
    kOperationPreparePurchase = 3,
    kOperationFinalizePurchase = 4,
    kOperationConsume = 5,
    kOperationRefundUse = 6,
    kOperationLoad = kOperationRefresh
};

// Pointer-free FEATURE_DB_Q/DISPATCH_Q message. Snapshot/time fields are
// output-only. Prepare accepts metadata previously resolved by the server
// catalog; the worker resolves it again and independently checks billing.
// Every response retains user_idx/account_id/charac_no/generation/token for
// main-thread fencing. Receipt origin charac_no is stored separately in SQL.
#pragma pack(push, 1)
struct Message {
    int32_t user_idx;
    union { uint32_t account_id; uint32_t m_id; };
    uint32_t charac_no;
    int32_t server_group;
    union { uint32_t generation; uint32_t session_token; };
    uint32_t request_token;
    uint64_t session_id;
    uint64_t action_id;
    uint64_t action_context;
    uint64_t billing_txn;
    uint32_t goods_no;
    uint32_t item_id;
    uint32_t duration_days;
    uint32_t price;
    uint32_t server_now;
    uint32_t service_start[kServiceCount];
    uint32_t service_end[kServiceCount];
    uint8_t used_count[kServiceCount];
    uint8_t service_type;
    uint8_t operation;
    uint8_t result;
    char order_id[21];
    uint8_t reserved[3];
};
#pragma pack(pop)

static_assert(sizeof(Message) == 184u &&
              offsetof(Message, session_id) == 24u &&
              offsetof(Message, service_start) == 76u &&
              offsetof(Message, order_id) == 160u,
              "CN DevilContract FEATURE_DB message ABI drift");

class DB_CnDevilContract : public DBDispatcher {
public:
    DB_CnDevilContract();
    virtual ~DB_CnDevilContract();
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
    static bool Queue(int user_idx, const Message& request);
};
}  // namespace cn_devil_contract_db
#endif
