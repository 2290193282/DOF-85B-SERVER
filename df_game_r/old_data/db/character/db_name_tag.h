#ifndef OLDSRV_DB_NAME_TAG_H_
#define OLDSRV_DB_NAME_TAG_H_
#include "old_data/db/core/db_dispatcher.h"
#include <stdint.h>
namespace name_tag_db {
// Queue-local unused slot; no registry array or CUser ABI expansion.
enum { kDbSignal = 806, kLoad = 1, kPurchase = 2,
       kOk = 0, kFailed = 1, kReplay = 2 };
struct Message {
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t token;
    int32_t server_group;
    uint32_t operation;
    uint32_t result;
    uint32_t item_id;
    uint32_t days;
    uint32_t expires_at;
    uint32_t reserved;
    char order_id[24];
};
static_assert(sizeof(Message) == 64u, "name tag DB message ABI changed");
class DB_NameTag : public DBDispatcher {
public:
    DB_NameTag();
    virtual ~DB_NameTag();
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
    static bool Queue(int user_idx, const Message& request);
};
}  // namespace name_tag_db
#endif
