#ifndef OLDSRV_PARTY_PEER_PENDING_RUNTIME_H_
#define OLDSRV_PARTY_PEER_PENDING_RUNTIME_H_

#include "old_game/dungeon/instance/party_peer_response_policy.h"
#include "old_game/player/core/cuser.h"
#include "infra/concurrent/thread/mutex.h"

#include <sys/stat.h>
#include <ctime>
#include <cstring>
#ifdef _WIN32
extern "C" int dnf_socket_identity(int,uint64_t*,uint64_t*);
#endif

namespace party_peer_pending_runtime {

inline Mutex& Lock() {
    static Mutex mutex;
    return mutex;
}
inline party_peer_response_policy::PendingInvitations& Store() {
    // An inline function's static local is one ODR-shared object across the
    // request and response TUs, not two translation-unit-private registries.
    static party_peer_response_policy::PendingInvitations store;
    return store;
}
inline uint32_t Now() { return static_cast<uint32_t>(std::time(0)); }

inline bool Snapshot(CUser* user,
                      party_peer_response_policy::SessionIdentity* output) {
    if (!user || !output || !user->getCurCharacR() ||
        user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0) return false;
    party_peer_response_policy::SessionIdentity candidate;
    candidate.object = reinterpret_cast<uintptr_t>(user);
    candidate.account_id = static_cast<uint32_t>(user->get_acc_id());
    candidate.character_no = static_cast<uint32_t>(user->getCurCharacNo());
    candidate.unique_id = static_cast<uint16_t>(user->get_unique_id());
    candidate.login_time = static_cast<uint32_t>(user->GetLoginTime());
    candidate.socket_fd = user->GetSocketForPeerIdentity();
#ifdef _WIN32
    // A Windows SOCKET has no POSIX inode. Bind the invitation to the actual
    // descriptor allocation generation so a reused number cannot inherit it.
    if(candidate.socket_fd<0||dnf_socket_identity(candidate.socket_fd,&candidate.socket_device,&candidate.socket_inode))return false;
#else
    struct stat socket_stat;
    std::memset(&socket_stat, 0, sizeof(socket_stat));
    if (candidate.socket_fd < 0 || fstat(candidate.socket_fd, &socket_stat) != 0 ||
        !S_ISSOCK(socket_stat.st_mode)) return false;
    candidate.socket_device = static_cast<uint64_t>(socket_stat.st_dev);
    candidate.socket_inode = static_cast<uint64_t>(socket_stat.st_ino);
#endif
    if (!candidate.valid()) return false;
    *output = candidate;
    return true;
}

}  // namespace party_peer_pending_runtime
#endif
