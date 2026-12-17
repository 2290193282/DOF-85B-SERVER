#include "old_game/dungeon/raid/raid_manager_work_request.h"

#include "infra/network/packet/packet_buf.h"

namespace raid {
namespace {

const int32_t kMaximumRaidPartyGroup = 5;

}  // namespace

// CLIENT_IDA_EVIDENCE:
//   0x009BB7B9..0x009BB7F6: {0, zext16(member.user_id), 0}
//   0x009BF016..0x009BF05E: {0, zext16(member.user_id),
//                            RaidManager.selected_party_group}
//   0x01CF3848..0x01CF388C: {1, zext16(target.user_id), 0}
// CharacterInteraction_BuildRaidMemberActions @0x01CF91B4..0x01CF9279
// proves that action 145 is exposed only when the target belongs to the
// actor's current Raid and the actor is the Raid leader.
bool ReadRaidManagerWorkRequest(PacketBuf& packet,
                                RaidManagerWorkRequest* request) {
    if (!request) {
        return false;
    }

    int operation = -1;
    int target_user_id = 0;
    int party_group = -1;
    if (packet.get_int(operation) != 1 ||
        packet.get_int(target_user_id) != 1 ||
        packet.get_int(party_group) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    if (target_user_id <= 0 || target_user_id > 0xFFFF) {
        return false;
    }

    RaidManagerWorkRequest decoded;
    decoded.operation = static_cast<int32_t>(operation);
    decoded.target_user_id = static_cast<uint16_t>(target_user_id);
    if (party_group < 0 || party_group > 0xFFFF) {
        return false;
    }
    decoded.party_group = static_cast<uint16_t>(party_group);
    if (!IsRaidManagerWorkTargetClientShape(decoded)) {
        return false;
    }
    *request = decoded;
    return true;
}

bool IsRaidManagerWorkTargetClientShape(
    const RaidManagerWorkRequest& request) {
    if (request.target_user_id == 0u) {
        return false;
    }
    if (request.operation == RAID_MANAGER_ASSIGN_PARTY_GROUP) {
        return request.party_group <= kMaximumRaidPartyGroup;
    }
    return request.operation == RAID_MANAGER_REMOVE_MEMBER &&
           request.party_group == 0u;
}

}  // namespace raid
