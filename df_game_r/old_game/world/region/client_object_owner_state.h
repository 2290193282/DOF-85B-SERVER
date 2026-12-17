#ifndef OLDSRV_OLD_GAME_WORLD_REGION_CLIENT_OBJECT_OWNER_STATE_H_
#define OLDSRV_OLD_GAME_WORLD_REGION_CLIENT_OBJECT_OWNER_STATE_H_

#include <stddef.h>
#include <stdint.h>
#include <set>

class CUser;

namespace village_object {

// Recipient-local snapshot of client user objects established by delivered
// USERINFO mode-0 records.
//
// The target NOTI202 private-store row and NOTI84 row both stop before their
// trailing doll byte when the referenced owner object is missing.  The
// snapshot shared by both producers therefore has to come from the client
// user-object bootstrap, not from either village-object writer.  Registry
// lifetime is explicitly reset/forgotten at world-session boundaries; no
// cross-login client retention is assumed.
class ClientObjectOwnerState {
public:
    void Reset() { established_owners_.clear(); }

    void RecordDeliveredOwners(const uint16_t* owner_indices,
                               size_t owner_count,
                               int delivery_result) {
        if (delivery_result != 1 ||
            (!owner_indices && owner_count != 0u)) {
            return;
        }
        for (size_t index = 0; index < owner_count; ++index) {
            established_owners_.insert(owner_indices[index]);
        }
    }

    bool IsEstablished(uint16_t owner_index) const {
        return established_owners_.find(owner_index) !=
               established_owners_.end();
    }

    void RecordDeliveredRemoval(uint16_t owner_index,
                                int delivery_result) {
        if (delivery_result == 1) {
            established_owners_.erase(owner_index);
        }
    }

    size_t Size() const { return established_owners_.size(); }

private:
    std::set<uint16_t> established_owners_;
};

// Per-recipient registry operations.  The actual send result is part of the
// API, and the corresponding USERINFO mode-0 / USER_LEAVE transition mutates
// state only when that exact recipient delivery succeeded.
void ResetClientObjectOwnerState(CUser* recipient);
void ForgetClientObjectOwnerState(CUser* recipient);
void EstablishDeliveredClientObjectOwners(CUser* recipient,
                                           const uint16_t* owner_indices,
                                           size_t owner_count,
                                           int delivery_result);
void RemoveDeliveredClientObjectOwner(CUser* recipient,
                                      uint16_t owner_index,
                                      int delivery_result);
ClientObjectOwnerState SnapshotClientObjectOwnerState(CUser* recipient);

}  // namespace village_object

#endif  // OLDSRV_OLD_GAME_WORLD_REGION_CLIENT_OBJECT_OWNER_STATE_H_
