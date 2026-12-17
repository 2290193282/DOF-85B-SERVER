#ifndef CN12_DB_EVENT11_MAHJONG_H
#define CN12_DB_EVENT11_MAHJONG_H
#include "db_event11_mahjong_contract.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include <stdint.h>
namespace event11_mahjong_db {
bool QueueRead(const Message&);
bool QueueClearIntent(const Message&); // Immediate Q6 persistence, no inventory fence.
bool QueueAfterLegacy(const Message&);
bool ValidateFenceEnvelope(const uint8_t*,size_t);
class Database:public DBDispatcher {
public:virtual bool dispatch(int,int,Stream*);
};
class Reply:public ISigDispatcher {
public:virtual int dispatch_sig(CUser*,char*,int);
};
}
namespace event11_mahjong_runtime {
const event11_special::MahjongRules* ConfiguredRules(); // Immutable startup copy.
void OnDatabaseResult(CUser*,const event11_mahjong_db::Message&);
}
#endif
