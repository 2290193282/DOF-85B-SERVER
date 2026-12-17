#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PENDING_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PENDING_H_

#include <map>

#include "old_data/db/event/minority_event_db_contract.h"

namespace activity {
namespace minority {

enum PendingRegistrationResult {
    PENDING_REGISTRATION_ACCEPTED = 0,
    PENDING_REGISTRATION_CONFLICT = 1,
    PENDING_REGISTRATION_INVALID = 2,
};

// DispatchThread-only request owner.  It stores no CUser pointer.  A retry of
// the same client request supersedes its previous token so a lost DB result is
// recoverable; a different in-flight operation for the same live session is
// rejected until its result arrives.
class MinorityEventPendingRegistry {
public:
    PendingRegistrationResult Register(
        const minority_event_db::Request& request);
    bool Cancel(int owner_user_idx, uint64_t operation_token);
    bool Consume(const minority_event_db::Result& result,
                 minority_event_db::Request* request);
    bool Has(int owner_user_idx) const;
    void Clear();

private:
    typedef std::map<int, minority_event_db::Request> PendingMap;
    PendingMap pending_;
};

}  // namespace minority
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_PENDING_H_
