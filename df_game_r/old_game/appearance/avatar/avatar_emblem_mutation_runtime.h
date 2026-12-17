#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_MUTATION_RUNTIME_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_MUTATION_RUNTIME_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"

#include <stdint.h>

class CInventory;
class CUser;
class PacketBuf;

namespace avatar_emblem_mutation {

enum DatabaseMutationKind {
    kDatabaseMutationJewelSocket = 1,
    kDatabaseMutationDisjointHistory = 2,
};

typedef void (*AcceptedCompletion)(CUser* user, void* context);
typedef void (*DestroyCompletionContext)(void* context);

struct DatabaseProjection {
    DatabaseProjection();

    uint8_t avatar_mutation_kind;
    uint32_t avatar_ui_id;
    stAvatarEmblemInfo_t expected_emblem;
    stAvatarEmblemInfo_t desired_emblem;
    char expected_ipg_agency_no[0x18];
    char desired_ipg_agency_no[0x18];
    uint16_t expected_avatar_slot;
    uint16_t desired_avatar_slot;
    uint8_t expected_avatar_stat;
    uint8_t desired_avatar_stat;
};

// Takes ownership of prepared_response and completion_context only on true.
// The detached expected/desired states are deep-copied into independently
// bound storage before the durable request is queued.
bool QueuePreparedMutation(
    CUser* user,
    uint16_t command_id,
    uint8_t error_code,
    const CInventory& expected,
    const CInventory& desired,
    PacketBuf* prepared_response,
    const DatabaseProjection& projection,
    AcceptedCompletion accepted_completion,
    DestroyCompletionContext destroy_context,
    void* completion_context);

bool HasPendingUser(int user_idx);

class InterAvatarEmblemMutationOutbox
    : public TaiwanInterfaceInterDispatcher {
public:
    InterAvatarEmblemMutationOutbox();
    virtual ~InterAvatarEmblemMutationOutbox();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace avatar_emblem_mutation

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_EMBLEM_MUTATION_RUNTIME_H_
