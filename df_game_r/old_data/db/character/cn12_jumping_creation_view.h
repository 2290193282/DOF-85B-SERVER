#ifndef CN12_JUMPING_CREATION_VIEW_H
#define CN12_JUMPING_CREATION_VIEW_H
#include "old_data/db/character/cn12_jumping_creation_store.h"
namespace cn12_jumping_creation_store {
enum { kViewEntryBytes=156,kViewSlots=36,kViewBytes=kViewEntryBytes*kViewSlots };
bool DecodeView(const std::string& compressed,Bytes* native);
bool EncodeView(const Bytes& native,std::string* compressed);
// All writers, deletion and creation share the account lease. Core identity
// and membership always come from current ready DB rows, never a stale list.
// Optional incoming view may refresh appearance but cannot remove newer roles,
// reintroduce deleted/pending ones or roll back DB level/name/grow type.
bool MergeReadyView(Database&,const Routes&,uint32_t account,
                    AccountCreationLease&,const Bytes* incoming,Bytes* merged);
class PersistentViewPublisher:public Publisher {
    Database& db_;Routes routes_;
public:
    PersistentViewPublisher(Database&db,const Routes&r):db_(db),routes_(r){}
    bool PublishReady(const Plan&,uint32_t charac_no,AccountCreationLease&);
};
}
#endif
