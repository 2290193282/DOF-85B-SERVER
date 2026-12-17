#ifndef OLDSRV_PARTY_PEER_RESPONSE_POLICY_H_
#define OLDSRV_PARTY_PEER_RESPONSE_POLICY_H_

#include <stdint.h>
#include <stddef.h>
#include <map>

namespace party_peer_response_policy {

enum { kPartySubtype = 0, kDeclined = 133, kInvitationLifetimeSeconds = 30,
       kMaximumPendingInvitations = 4096 };

struct Response {
    uint16_t target_unique_id;
    uint8_t response_type;
    int32_t input_value;
    bool declined;
    Response() : target_unique_id(0), response_type(0), input_value(0),
                 declined(false) {}
};

// The common MSG_RES_TO_PEER ABI stays unchanged. The optional native
// decline tail is reader-local, so two rebuilt callers do not require any
// CUser/MSG_BASE layout change. Native accept: 0x12C88F8..0x12C8926 (7 bytes).
// Native party-decline button: 0x1C999E0..0x1C99A8D (7 bytes + u16 0x85).
// The Raid invite/apply subtype (10) accepts the same decline tail with a
// free input echo; other subtypes and truncated tails remain rejected.
template <typename PacketReader>
bool ReadResponse(PacketReader& packet, Response& output) {
    const int begin = packet.get_index();
    Response candidate;
    if (packet.get_short(candidate.target_unique_id) != 1 ||
        packet.get_byte(candidate.response_type) != 1 ||
        packet.get_int(candidate.input_value) != 1) {
        packet.set_index(begin);
        return false;
    }
    if (!packet.is_business_read_complete()) {
        uint16_t reason = 0;
        // The Raid invite/apply dialog (subtype 10) declines with the same
        // u16 0x85 tail as the native party dialog; its input echo is not
        // constrained to zero.
        const bool decline_capable =
            candidate.response_type == kPartySubtype ||
            candidate.response_type == 10;
        if (!decline_capable ||
            (candidate.response_type == kPartySubtype &&
             candidate.input_value != 0) ||
            packet.get_short(reason) != 1 || reason != kDeclined ||
            !packet.is_business_read_complete()) {
            packet.set_index(begin);
            return false;
        }
        candidate.declined = true;
    }
    output = candidate;
    return true;
}

struct SessionIdentity {
    uintptr_t object;
    uint32_t account_id;
    uint32_t character_no;
    uint16_t unique_id;
    int socket_fd;
    uint64_t socket_device;
    uint64_t socket_inode;
    uint32_t login_time;
    SessionIdentity() : object(0), account_id(0), character_no(0),
        unique_id(0xffffu), socket_fd(-1), socket_device(0), socket_inode(0),
        login_time(0) {}
    bool valid() const {
        return object != 0 && account_id != 0 && character_no != 0 &&
               unique_id != 0xffffu && socket_fd >= 0 && socket_inode != 0;
    }
    bool operator==(const SessionIdentity& other) const {
        return object == other.object && account_id == other.account_id &&
               character_no == other.character_no && unique_id == other.unique_id &&
               socket_fd == other.socket_fd && socket_device == other.socket_device &&
               socket_inode == other.socket_inode && login_time == other.login_time;
    }
};

struct Invitation {
    SessionIdentity sender;
    SessionIdentity receiver;
    uint32_t created_at;
};

// Synchronized by the production adapter. Pure storage is shared with the
// offline test, avoiding ABI or database additions. Socket inode prevents an
// old invitation from targeting a new TCP session that reused a world ID.
class PendingInvitations {
public:
    bool CanRecord(const SessionIdentity& receiver, uint32_t now) {
        Prune(now);
        return receiver.valid() &&
               (entries_.find(receiver.object) != entries_.end() ||
                entries_.size() < kMaximumPendingInvitations);
    }
    bool RecordSent(const SessionIdentity& sender,
                    const SessionIdentity& receiver, uint32_t now) {
        if (!sender.valid() || sender.object == receiver.object ||
            !CanRecord(receiver, now)) return false;
        Invitation value = {sender, receiver, now};
        entries_[receiver.object] = value;
        return true;
    }
    bool ConsumeDecline(const SessionIdentity& receiver,
                        uint16_t target_unique_id, uint32_t now,
                        SessionIdentity* sender) {
        Prune(now);
        if (!sender || !receiver.valid()) return false;
        Map::iterator entry = entries_.find(receiver.object);
        if (entry == entries_.end()) return false;
        if (!(entry->second.receiver == receiver)) {
            entries_.erase(entry);
            return false;
        }
        // A forged target must not consume the real outstanding invitation.
        if (entry->second.sender.unique_id != target_unique_id) return false;
        *sender = entry->second.sender;
        entries_.erase(entry);
        return true;
    }
    void ForgetReceiver(const SessionIdentity& receiver) {
        Map::iterator entry = entries_.find(receiver.object);
        if (entry != entries_.end() && entry->second.receiver == receiver)
            entries_.erase(entry);
    }
    void Prune(uint32_t now) {
        for (Map::iterator entry = entries_.begin(); entry != entries_.end();) {
            const uint32_t created = entry->second.created_at;
            if (now < created || now - created >= kInvitationLifetimeSeconds)
                entries_.erase(entry++);
            else ++entry;
        }
    }
    size_t size() const { return entries_.size(); }
private:
    typedef std::map<uintptr_t, Invitation> Map;
    Map entries_;
};

}  // namespace party_peer_response_policy
#endif
