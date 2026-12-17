#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_STORE_NOTIFICATIONS_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_STORE_NOTIFICATIONS_H_

#include <stdint.h>

class InterfacePacketBuf;

namespace expert_job {

// Builds the complete NOTI217 disjoint-store close frame.  The client reads
// the owner/store unique ID as one little-endian u16 value.
bool BuildCloseDisjointStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_unique_id);

}  // namespace expert_job

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_STORE_NOTIFICATIONS_H_
