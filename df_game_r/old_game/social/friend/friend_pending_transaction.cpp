#include "old_game/social/friend/friend_pending_transaction.h"

#include <cstring>
#include <map>

#include "infra/concurrent/thread/mutex.h"
#include "infra/network/packet/server_dispatch_packets.h"
#include "old_data/db/legacy_dispatch/db_check_add_friend.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/friend/friend_wire.h"

namespace {

struct PendingFriendOperation {
    PendingFriendOperation()
        : account_id(0),
          character_no(0),
          stage(oldsrv::friend_transaction::PENDING_ADD_DATABASE),
          candidate_length(0) {
        std::memset(candidate, 0, sizeof(candidate));
    }

    uint32_t account_id;
    uint32_t character_no;
    oldsrv::friend_transaction::PendingStage stage;
    size_t candidate_length;
    char candidate[friend_wire::kCharacterNameCapacity];
};

Mutex& FriendTransactionMutex() {
    static Mutex mutex;
    return mutex;
}

std::map<int, PendingFriendOperation>& PendingFriendOperations() {
    static std::map<int, PendingFriendOperation> pending;
    return pending;
}

bool IsStageValid(oldsrv::friend_transaction::PendingStage stage) {
    return stage == oldsrv::friend_transaction::PENDING_ADD_DATABASE ||
           stage == oldsrv::friend_transaction::PENDING_ADD_MONITOR ||
           stage == oldsrv::friend_transaction::PENDING_REMOVE_MONITOR;
}

bool IsBeginStage(oldsrv::friend_transaction::PendingStage stage) {
    return stage == oldsrv::friend_transaction::PENDING_ADD_DATABASE ||
           stage == oldsrv::friend_transaction::PENDING_REMOVE_MONITOR;
}

bool IsCandidateValid(const char* candidate, size_t candidate_length) {
    return candidate && candidate_length > 0u &&
           candidate_length < friend_wire::kCharacterNameCapacity &&
           std::memchr(candidate, 0, candidate_length) == 0;
}

bool IsCandidateMatch(const PendingFriendOperation& pending,
                      const char* candidate,
                      size_t candidate_length) {
    return IsCandidateValid(candidate, candidate_length) &&
           pending.candidate_length == candidate_length &&
           std::memcmp(pending.candidate, candidate, candidate_length) == 0;
}

bool IsOwner(const PendingFriendOperation& pending, CUser* user) {
    return user &&
           pending.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
           pending.character_no ==
               static_cast<uint32_t>(user->getCurCharacNo());
}

}  // namespace

namespace oldsrv {
namespace friend_transaction {

bool Begin(CUser* user,
           PendingStage stage,
           const char* candidate,
           size_t candidate_length) {
    if (!user || !IsBeginStage(stage) ||
        !IsCandidateValid(candidate, candidate_length)) {
        return false;
    }

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    const int route_uid = user->GetUID();
    if (pending.find(route_uid) != pending.end()) {
        // Never overwrite an occupied recyclable UID lane.  Its old reply
        // must drain before another character may submit a friend mutation.
        return false;
    }

    PendingFriendOperation& operation = pending[route_uid];
    operation.account_id = static_cast<uint32_t>(user->get_acc_id());
    operation.character_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    operation.stage = stage;
    operation.candidate_length = candidate_length;
    std::memcpy(operation.candidate, candidate, candidate_length);
    return true;
}

void Cancel(CUser* user,
            PendingStage stage,
            const char* candidate,
            size_t candidate_length) {
    if (!user || !IsStageValid(stage))
        return;

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(user->GetUID());
    if (found != pending.end() && found->second.stage == stage &&
        IsOwner(found->second, user) &&
        IsCandidateMatch(found->second, candidate, candidate_length)) {
        pending.erase(found);
    }
}

bool CancelOwnedStage(CUser* user, PendingStage stage) {
    if (!user || !IsStageValid(stage))
        return false;

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(user->GetUID());
    if (found != pending.end() && found->second.stage == stage &&
        IsOwner(found->second, user)) {
        pending.erase(found);
        return true;
    }
    return false;
}

Resolution ResolveAddDatabase(CUser* user,
                              const char* candidate,
                              size_t candidate_length,
                              bool advance_to_monitor) {
    if (!user)
        return RESOLUTION_NO_MATCH;

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() ||
        found->second.stage != PENDING_ADD_DATABASE ||
        !IsCandidateMatch(found->second, candidate, candidate_length)) {
        return RESOLUTION_NO_MATCH;
    }

    const bool owner_matches = IsOwner(found->second, user);
    if (advance_to_monitor && owner_matches) {
        found->second.stage = PENDING_ADD_MONITOR;
    } else {
        pending.erase(found);
    }
    return owner_matches ? RESOLUTION_MATCHED_OWNER
                         : RESOLUTION_MATCHED_OTHER_OWNER;
}

Resolution ResolveMonitor(CUser* user,
                          PendingStage stage,
                          uint32_t requester_charac_no,
                          const char* candidate,
                          size_t candidate_length) {
    if (!user ||
        (stage != PENDING_ADD_MONITOR &&
         stage != PENDING_REMOVE_MONITOR)) {
        return RESOLUTION_NO_MATCH;
    }

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() || found->second.stage != stage ||
        found->second.character_no != requester_charac_no ||
        !IsCandidateMatch(found->second, candidate, candidate_length)) {
        return RESOLUTION_NO_MATCH;
    }

    const bool owner_matches = IsOwner(found->second, user);
    pending.erase(found);
    return owner_matches ? RESOLUTION_MATCHED_OWNER
                         : RESOLUTION_MATCHED_OTHER_OWNER;
}

Resolution ResolveMonitorError(CUser* user,
                               PendingStage stage,
                               uint32_t requester_charac_no) {
    if (!user ||
        (stage != PENDING_ADD_MONITOR &&
         stage != PENDING_REMOVE_MONITOR)) {
        return RESOLUTION_NO_MATCH;
    }

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() || found->second.stage != stage ||
        found->second.character_no != requester_charac_no) {
        return RESOLUTION_NO_MATCH;
    }

    const bool owner_matches = IsOwner(found->second, user);
    pending.erase(found);
    return owner_matches ? RESOLUTION_MATCHED_OWNER
                         : RESOLUTION_MATCHED_OTHER_OWNER;
}

bool DrainUndeliverableReply(int inter_signal,
                             int route_uid,
                             const char* payload,
                             int payload_size) {
    PendingStage expected_stage = PENDING_ADD_DATABASE;
    const char* candidate = 0;
    size_t candidate_length = 0u;
    uint32_t requester_charac_no = 0u;
    bool monitor_error = false;

    if (inter_signal == 830 && payload &&
        payload_size == static_cast<int>(sizeof(SIG_CHECK_ADD_FRIEND))) {
        expected_stage = PENDING_ADD_DATABASE;
        const SIG_CHECK_ADD_FRIEND& reply =
            *reinterpret_cast<const SIG_CHECK_ADD_FRIEND*>(payload);
        const int length = friend_wire::BoundedTerminatedStringLength(
            reply.character_name, sizeof(reply.character_name));
        if (!friend_wire::IsCharacterNameLengthValid(reply.character_name,
                                                     length)) {
            return false;
        }
        candidate = reply.character_name;
        candidate_length = static_cast<size_t>(length);
    } else if (inter_signal == 188 && payload &&
               payload_size ==
                   static_cast<int>(sizeof(Packet_Monitor_Add_Buddy_Reply))) {
        expected_stage = PENDING_ADD_MONITOR;
        const Packet_Monitor_Add_Buddy_Reply& reply =
            *reinterpret_cast<const Packet_Monitor_Add_Buddy_Reply*>(payload);
        if (reply.header.type != 0x0672u ||
            reply.header.size != sizeof(reply)) {
            return false;
        }
        requester_charac_no = reply.requester_charac_no;
        monitor_error = reply.error_code != 0;
        if (!monitor_error) {
            const int length = friend_wire::BoundedTerminatedStringLength(
                reply.buddy_snapshot.character_name,
                sizeof(reply.buddy_snapshot.character_name));
            if (!friend_wire::IsCharacterNameLengthValid(
                    reply.buddy_snapshot.character_name, length)) {
                return false;
            }
            candidate = reply.buddy_snapshot.character_name;
            candidate_length = static_cast<size_t>(length);
        }
    } else if (inter_signal == 189 && payload &&
               payload_size ==
                   static_cast<int>(sizeof(Packet_Monitor_Del_Buddy_Reply))) {
        expected_stage = PENDING_REMOVE_MONITOR;
        const Packet_Monitor_Del_Buddy_Reply& reply =
            *reinterpret_cast<const Packet_Monitor_Del_Buddy_Reply*>(payload);
        if (reply.header.type != 0x0674u ||
            reply.header.size != sizeof(reply)) {
            return false;
        }
        requester_charac_no = reply.requester_charac_no;
        monitor_error = reply.error_code != 0;
        if (!monitor_error) {
            const int length = friend_wire::BoundedTerminatedStringLength(
                reply.character_name, sizeof(reply.character_name));
            if (!friend_wire::IsCharacterNameLengthValid(
                    reply.character_name, length)) {
                return false;
            }
            candidate = reply.character_name;
            candidate_length = static_cast<size_t>(length);
        }
    } else {
        return false;
    }

    MutexGuard lock(&FriendTransactionMutex());
    std::map<int, PendingFriendOperation>& pending = PendingFriendOperations();
    std::map<int, PendingFriendOperation>::iterator found =
        pending.find(route_uid);
    if (found == pending.end() || found->second.stage != expected_stage ||
        (!monitor_error &&
         !IsCandidateMatch(found->second, candidate, candidate_length)) ||
        ((expected_stage == PENDING_ADD_MONITOR ||
          expected_stage == PENDING_REMOVE_MONITOR) &&
         found->second.character_no != requester_charac_no)) {
        return false;
    }

    pending.erase(found);
    return true;
}

bool DrainMissingUserReply(int inter_signal,
                           int route_uid,
                           const char* payload,
                           int payload_size) {
    return DrainUndeliverableReply(
        inter_signal, route_uid, payload, payload_size);
}

}  // namespace friend_transaction
}  // namespace oldsrv
