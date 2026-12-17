#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_LOGIN_SIGNAL_GATE_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_LOGIN_SIGNAL_GATE_H_

#include <stdint.h>

#include <map>
#include <mutex>

namespace return_user_reward {

// Exact character-login identity used to make NOTI445 an idempotent
// once-per-session signal.  It contains no CUser pointer, so a routed UID can
// be safely reused after disconnect without retaining the old player object.
struct ReturnUserLoginSignalSession {
    ReturnUserLoginSignalSession();

    int owner_user_idx;
    int server_group;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t login_time;
    uint32_t login_tick;
    int unique_id;
};

class ReturnUserLoginSignalGate {
public:
    // Reserves the exact session before sending.  False means that the same
    // session already owns the signal; a new session on the same routed UID
    // replaces the old generation and can send normally.
    bool TryReserve(const ReturnUserLoginSignalSession& session);

    // A failed socket send releases only its exact reservation.  A late
    // failure from an old generation cannot erase a newer UID owner.
    bool Cancel(const ReturnUserLoginSignalSession& session);
    bool Has(const ReturnUserLoginSignalSession& session) const;
    void Clear();

private:
    typedef std::map<int, ReturnUserLoginSignalSession> SessionMap;
    mutable std::mutex mutex_;
    SessionMap sessions_;
};

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_LOGIN_SIGNAL_GATE_H_
