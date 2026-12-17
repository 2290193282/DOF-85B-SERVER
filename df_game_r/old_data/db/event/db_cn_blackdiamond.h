#ifndef OLDSRV_DB_CN_BLACKDIAMOND_H_
#define OLDSRV_DB_CN_BLACKDIAMOND_H_
#include "old_data/db/core/db_dispatcher.h"
#include <stdint.h>
class Stream;
namespace cn_blackdiamond_db {
// A currently unbound SERVER-INTERNAL slot; not a client opcode and not a
// separate socket/thread. FEATURE_DB_Q owns SQL; IPG still returns on slot72.
enum { kDbSignal=803,kMagic=0x444b4c42u,kVersion=1,
       kOpen=1,kPrepare=2,kFinalize=3,
       kOk=0,kDatabaseFailure=1,kRejected=2,kNeedConfirm=3,kPaymentPending=4,
       kCancelled=5,kBusy=6,kRequest=255 };
#pragma pack(push,1)
struct Message {
    uint32_t magic,version;
    int32_t user_idx;
    uint32_t account_id,charac_no;
    int32_t server_group;
    uint32_t generation,token;
    uint64_t billing_txn;
    uint32_t goods,days,price;
    uint32_t now,start,end;
    uint8_t operation,result,reserved[2];
    char order_id[21];
    uint8_t padding[3];
};
#pragma pack(pop)
static_assert(sizeof(Message)==92,"black-diamond private DB/context record ABI");
class Database : public DBDispatcher {
public:
    Database();virtual ~Database();
    virtual bool dispatch(int signal,int user_idx,Stream* stream);
    static bool Queue(const Message& request);
};
}
#endif
