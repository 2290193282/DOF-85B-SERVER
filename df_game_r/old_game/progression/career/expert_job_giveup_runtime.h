#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_GIVEUP_RUNTIME_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_GIVEUP_RUNTIME_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"

class CUser;
struct MSG_CHARAC_SELECT;

namespace expert_job_giveup {

// Builds detached expected/desired quest, skill, money and expert-job state,
// then queues the signal-820 durable apply.  True means the request is owned
// by the pending sidecar; it does not mean the command has succeeded.
bool Begin(CUser* user);

// Queues recovery before character-selection chooses cache or DB loading.
// The copied request is resumed only by the matching Taiwan inner-36 ACK.
bool BeginSelectCharacterPreflight(CUser* user,
                                   const MSG_CHARAC_SELECT& message);

// All live pending records are keyed by CUser*, not by a recyclable UID.
bool HasPendingUser(const CUser* user);

// Called by the sole DispatchThread owner once per second so a silent client
// cannot suppress the ACK deadline merely by sending no further packets.
void TickPendingFailures();

// Inter signal 1 calls this only for a non-legacy payload.  True binds the
// delayed fail-stop continuation to the still-live sidecar and full session.
bool ShouldProcessFailStopDisconnect(CUser* user,
                                     const char* payload,
                                     int payload_size);

// Session teardown discards only process-local continuations.  The durable
// intent is intentionally retained for the next selection preflight.
void ClearLiveSidecar(CUser* user);

class InterExpertJobGiveupOutbox : public TaiwanInterfaceInterDispatcher {
public:
    InterExpertJobGiveupOutbox();
    virtual ~InterExpertJobGiveupOutbox();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace expert_job_giveup

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_GIVEUP_RUNTIME_H_
