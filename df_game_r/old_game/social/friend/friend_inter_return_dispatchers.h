#ifndef OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_INTER_RETURN_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_INTER_RETURN_DISPATCHERS_H_

#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

class CUser;

// Monitor authoritative results for CMD60/CMD61.  These providers belong to
// the friend subsystem; Login only delivers the generic Inter envelope.
class Inter_MonitorAddBuddy : public ISigDispatcher {
public:
    Inter_MonitorAddBuddy();
    virtual ~Inter_MonitorAddBuddy();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

class Inter_MonitorDelBuddy : public ISigDispatcher {
public:
    Inter_MonitorDelBuddy();
    virtual ~Inter_MonitorDelBuddy();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(Inter_MonitorAddBuddy) == 0x04u,
              "Inter_MonitorAddBuddy must retain the original base-only ABI");
static_assert(sizeof(Inter_MonitorDelBuddy) == 0x04u,
              "Inter_MonitorDelBuddy must retain the original base-only ABI");
#endif

#endif  // OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_INTER_RETURN_DISPATCHERS_H_
