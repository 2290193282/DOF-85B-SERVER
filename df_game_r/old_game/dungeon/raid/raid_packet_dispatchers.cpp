#include "old_game/dungeon/raid/raid_packet_dispatchers.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_command_response.h"
#include "old_game/dungeon/raid/raid_create_request.h"
#include "old_game/dungeon/raid/raid_leave_request.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_open_schedule_runtime.h"
#include "old_game/dungeon/raid/raid_manager_work_request.h"
#include "old_game/dungeon/raid/raid_phase_runtime_store.h"
#include "old_game/dungeon/raid/raid_phase_result_service.h"
#include "old_game/dungeon/raid/raid_rejoin_request.h"
#include "old_game/dungeon/raid/raid_set_waiting_request.h"
#include "old_game/dungeon/raid/raid_start_request.h"
#include "old_game/dungeon/raid/raid_start_coordinator.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"
#include "old_game/dungeon/raid/raid_state_sync_notification.h"
#include "old_game/dungeon/raid/raid_timer_notification_lifecycle.h"
#include "old_game/dungeon/raid/raid_topology_notification_protocol.h"
#include "old_game/dungeon/raid/raid_town_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "infra/log/format/trace.h"

#include <limits.h>
#include <new>
#include <set>
#include <stdint.h>
#include <time.h>
#include <vector>

namespace {

raid::RaidUserIdentity MakeRaidUserIdentity(CUser* user) {
    if (!user) {
        return raid::RaidUserIdentity();
    }
    return raid::RaidUserIdentity(user->get_acc_id(),
                                  user->get_charac_no(-1));
}

bool MakeRaidMember(CUser* user,
                    uint16_t party_group,
                    raid::RaidMember* member) {
    if (!user || !member) {
        return false;
    }
    const int user_id = user->GetUID();
    const int character_id = user->get_charac_no(-1);
    const char* const character_name = user->getCurCharacName();
    const int job = user->get_charac_job();
    const int grow_type = user->getCurCharFirstGrowType();
    // GetUID packs (slot_index << 16) | increment_id; the wire identity used
    // by find_from_world, REQUEST_PEER targeting and every Raid member list
    // is the low 16 bits only.  Gating on the packed value wrongly rejects
    // every player once the session slot counter passes one wrap.
    const uint16_t wire_user_id = static_cast<uint16_t>(user_id);
    if (wire_user_id == 0 || character_id <= 0 ||
        !character_name || character_name[0] == '\0' || job < 0 ||
        grow_type < 0 || grow_type > UCHAR_MAX) {
        return false;
    }

    raid::RaidMember staged;
    try {
        staged.identity = MakeRaidUserIdentity(user);
        staged.user_id = wire_user_id;
        staged.character_name_cp936 = character_name;
        staged.job = static_cast<uint32_t>(job);
        staged.grow_type = static_cast<uint8_t>(grow_type);
        staged.party_group = party_group;
    } catch (const std::bad_alloc&) {
        return false;
    }
    if (!staged.IsValid()) {
        return false;
    }
    *member = staged;
    return true;
}

bool SnapshotCreatingParty(CUser* actor,
                           std::vector<raid::RaidMember>* members) {
    if (!actor || !members) {
        return false;
    }
    std::vector<raid::RaidMember> staged;
    CParty* const party = actor->GetParty();
    if (!party) {
        raid::RaidMember member;
        if (!MakeRaidMember(actor, 1u, &member)) {
            return false;
        }
        try {
            staged.push_back(member);
        } catch (const std::bad_alloc&) {
            return false;
        }
        members->swap(staged);
        return true;
    }

    const int member_count = party->get_member_count();
    if (party->getManager() != actor || member_count <= 0 ||
        member_count > 4) {
        return false;
    }
    try {
        staged.reserve(static_cast<size_t>(member_count));
        for (int seat = 0; seat < 4; ++seat) {
            CUser* const party_member = party->get_user(seat);
            if (!party_member) {
                continue;
            }
            raid::RaidMember member;
            if (!MakeRaidMember(
                    party_member,
                    1u,
                    &member)) {
                return false;
            }
            staged.push_back(member);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    if (staged.size() != static_cast<size_t>(member_count)) {
        return false;
    }
    members->swap(staged);
    return true;
}

bool ProjectTopology(const raid::RaidRuntimeSnapshot& source,
                     raid::RaidTopologySnapshot* destination) {
    if (!destination || source.raid_id <= 0 || source.members.empty()) {
        return false;
    }
    raid::RaidTopologySnapshot staged;
    try {
        staged.raid_id = source.raid_id;
        staged.raid_name_cp936 = source.raid_name_cp936;
        staged.raid_state =
            source.state == raid::RAID_LIFECYCLE_STARTED ? 2 : 0;
        staged.state_argument = 0;
        for (size_t index = 0u; index < source.members.size(); ++index) {
            const raid::RaidMember& member = source.members[index];
            raid::RaidTopologyMember projected;
            projected.user_id = member.user_id;
            projected.character_id =
                static_cast<uint32_t>(member.identity.character_id);
            projected.character_name_cp936 = member.character_name_cp936;
            projected.job = member.job;
            projected.grow_type = member.grow_type;
            projected.party_group = member.party_group;
            staged.members.push_back(projected);
            if (member.identity == source.leader) {
                staged.leader = projected;
            }
        }
        *destination = staged;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return destination->leader.user_id != 0u;
}

bool ProjectWaitingMembers(
    const raid::RaidRuntimeSnapshot& source,
    std::vector<raid::RaidWaitingMember>* destination) {
    if (!destination || source.members.empty()) {
        return false;
    }
    std::vector<raid::RaidWaitingMember> staged;
    try {
        staged.reserve(source.members.size());
        for (size_t index = 0u; index < source.members.size(); ++index) {
            raid::RaidWaitingMember member;
            member.user_id = source.members[index].user_id;
            member.party_group =
                static_cast<int32_t>(source.members[index].party_group);
            staged.push_back(member);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    destination->swap(staged);
    return true;
}

bool RemoveRuntimeMember(const raid::RaidRuntimeSnapshot& before,
                         const raid::RaidUserIdentity& removed,
                         raid::RaidRuntimeSnapshot* after) {
    if (!after || removed == before.leader) {
        return false;
    }
    raid::RaidRuntimeSnapshot staged;
    try {
        staged = before;
        staged.members.clear();
        for (size_t index = 0u; index < before.members.size(); ++index) {
            if (!(before.members[index].identity == removed)) {
                staged.members.push_back(before.members[index]);
            }
        }
        *after = staged;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return after->members.size() + 1u == before.members.size();
}

bool ProjectManagerWorkResult(
    const raid::RaidRuntimeSnapshot& before,
    const raid::RaidManagerWorkRequest& request,
    raid::RaidRuntimeSnapshot* after,
    raid::RaidMember* target_member) {
    if (!after || !target_member || before.members.empty()) {
        return false;
    }
    raid::RaidRuntimeSnapshot staged;
    raid::RaidMember target;
    bool target_found = false;
    try {
        staged = before;
        staged.members.clear();
        for (size_t index = 0u; index < before.members.size(); ++index) {
            raid::RaidMember member = before.members[index];
            if (member.user_id == request.target_user_id) {
                if (target_found) {
                    return false;
                }
                target = member;
                target_found = true;
                if (request.operation ==
                    raid::RAID_MANAGER_ASSIGN_PARTY_GROUP) {
                    member.party_group = request.party_group;
                } else if (request.operation ==
                           raid::RAID_MANAGER_REMOVE_MEMBER) {
                    continue;
                } else {
                    return false;
                }
            }
            staged.members.push_back(member);
            if (member.identity == staged.leader) {
                staged.leader_member = member;
            }
        }
        *after = staged;
        *target_member = target;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return target_found && after->leader_member.IsValid() &&
           (request.operation != raid::RAID_MANAGER_REMOVE_MEMBER ||
            after->members.size() + 1u == before.members.size());
}

bool MakeCreatedSnapshot(
    int32_t raid_id,
    const raid::RaidCreateRequest& request,
    const raid::RaidUserIdentity& leader,
    const std::vector<raid::RaidMember>& members,
    raid::RaidRuntimeSnapshot* snapshot) {
    if (!snapshot || raid_id <= 0 || members.empty()) {
        return false;
    }
    raid::RaidRuntimeSnapshot staged;
    try {
        staged.raid_id = raid_id;
        staged.raid_config_index = request.raid_config_index;
        staged.raid_name_cp936 = request.raid_name_cp936;
        staged.leader = leader;
        staged.state = raid::RAID_LIFECYCLE_CREATED;
        staged.members = members;
        for (size_t index = 0u; index < members.size(); ++index) {
            if (members[index].identity == leader) {
                staged.leader_member = members[index];
                break;
            }
        }
        *snapshot = staged;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return snapshot->leader_member.IsValid();
}

CUser* ResolveActiveRaidMember(const raid::RaidMember& member) {
    GameWorld* const world = G_GameWorld();
    if (!world || member.identity.account_id <= 0) {
        return 0;
    }
    CUser* const user = world->find_user_from_world_byaccid(
        static_cast<unsigned int>(member.identity.account_id));
    return user && user->get_charac_no(-1) == member.identity.character_id
               ? user
               : 0;
}

void SendToRaidMembers(const raid::RaidRuntimeSnapshot& snapshot,
                       PacketGuard& packet) {
    for (size_t index = 0u; index < snapshot.members.size(); ++index) {
        CUser* const user = ResolveActiveRaidMember(snapshot.members[index]);
        if (user) {
            (void)user->Send(packet);
        }
    }
}

void ReturnDisbandedRaidParties(const raid::RaidRuntimeSnapshot& before) {
    // Called only AFTER the leader's successful disband commit. Returning
    // now lets the normal town admission owner select the public deck; it
    // must never abort unrelated dungeons or touch a later character session.
    std::set<CParty*> returned;
    for (size_t index = 0; index < before.members.size(); ++index) {
        CUser* const member = ResolveActiveRaidMember(before.members[index]);
        if (!member || member->get_state() != 5) continue;
        CParty* const party = member->GetParty();
        const CDungeon* const dungeon = party ? party->battle_field().get_dungeon() : 0;
        if (!dungeon || !dungeon->isRaidDungeon() || !returned.insert(party).second) continue;
        if (party->GetEPLPState() == 2) party->ReturnToVillage();
        else party->giveup_game(member, false, false, true);
    }
}

void SendToRaidMembersExcept(const raid::RaidRuntimeSnapshot& snapshot,
                             const raid::RaidUserIdentity& excluded,
                             PacketGuard& packet) {
    for (size_t index = 0u; index < snapshot.members.size(); ++index) {
        if (snapshot.members[index].identity == excluded) {
            continue;
        }
        CUser* const user = ResolveActiveRaidMember(snapshot.members[index]);
        if (user) {
            (void)user->Send(packet);
        }
    }
}

// Raid topology changes are channel-visible state: every player in this
// channel process must see creations, membership changes and removals in the
// find-team window, not just the Raid members themselves.
void BroadcastToChannelUsers(PacketGuard& packet) {
    GameWorld* const world = G_GameWorld();
    if (!world || !packet.get()) {
        return;
    }
    world->ProcessAllUsers([&packet](CUser* user) {
        if (user) {
            (void)user->Send(packet);
        }
    });
}

bool BuildCommandPacket(PacketGuard* packet,
                        ENUM_CMDPACKET command,
                        const raid::RaidCommandResult& result) {
    return packet && raid::BuildRaidCommandResponse(*packet,
                                                     command,
                                                     result);
}

bool BuildRaidModifyPacket(PacketGuard* packet,
                           int32_t raid_id,
                           raid::RaidTopologyModifyOperation operation,
                           const raid::RaidTopologySnapshot* topology) {
    return packet && packet->get() &&
           raid::BuildRaidModifyNotification(*packet->get(),
                                             raid_id,
                                             operation,
                                             topology);
}

bool BuildWaitingListPacket(
    PacketGuard* packet,
    const std::vector<raid::RaidWaitingMember>& members) {
    return packet && packet->get() && !members.empty() &&
           raid::BuildRaidWaitingListNotification(*packet->get(),
                                                  &members[0],
                                                  members.size());
}

bool BuildPrepareStartPacket(PacketGuard* packet) {
    return packet && packet->get() &&
           raid::BuildPrepareStartRaidNotification(*packet->get());
}

bool BuildStartedStatePacket(PacketGuard* packet) {
    return packet && packet->get() &&
           raid::BuildRaidStateNotification(*packet->get(), 2, 0);
}

bool SendRaidCommandResult(CUser* user,
                           ENUM_CMDPACKET command,
                           const raid::RaidCommandResult& result) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!raid::BuildRaidCommandResponse(response, command, result)) {
        return false;
    }
    return user->Send(response) != 0;
}

void SendRaidCommandFailure(CUser* user,
                            ENUM_CMDPACKET command,
                            uint8_t error) {
    raid::RaidCommandResult result;
    result.SetFailure(error);
    (void)SendRaidCommandResult(user, command, result);
}

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

}  // namespace

namespace raid {

bool DetachRaidMemberForReconnect(CUser* user) {
    if (!user) {
        return false;
    }
    const RaidUserIdentity actor = MakeRaidUserIdentity(user);
    RaidRuntimeSnapshot before;
    if (!GetRaidManager().GetSnapshot(actor, &before)) {
        return false;
    }
    if (before.state == RAID_LIFECYCLE_STARTED) {
        uint16_t disconnected_user_id = 0u;
        for (size_t index = 0u; index < before.members.size(); ++index) {
            if (before.members[index].identity == actor) {
                disconnected_user_id = before.members[index].user_id;
                break;
            }
        }
        PacketGuard disconnected_state;
        if (disconnected_user_id == 0u || !disconnected_state.get() ||
            !BuildRaidMemberStateNotification(
                *disconnected_state.get(), disconnected_user_id, 0u)) {
            return false;
        }
        if (!GetRaidManager().DetachForRejoin(actor)) {
            return false;
        }
        // NOTI588 state zero is the only target-proven member-state meaning:
        // remove the disconnected member's live presentation while the
        // authoritative reconnect reservation remains in RaidManager.
        SendToRaidMembersExcept(before, actor, disconnected_state);
        raid_town::Reconcile(user);
        return true;
    }

    // A pre-start disconnect is a topology change.  Release the optimistic
    // inventory reservation and invalidate its queued generation before the
    // ordinary leave/disband transition is prepared.
    AbortRaidStart(before.raid_id);

    RaidTransition transition;
    RaidCommandResult result;
    if (!GetRaidManager().PrepareLeave(actor, &transition, &result)) {
        return false;
    }
    const bool disbands = before.leader == actor;
    PacketGuard remove_raid;
    if (!BuildRaidModifyPacket(&remove_raid,
                               before.raid_id,
                               RAID_TOPOLOGY_REMOVE,
                               0)) {
        return false;
    }
    RaidRuntimeSnapshot after;
    RaidTopologySnapshot topology;
    PacketGuard member_update;
    PacketGuard waiting_remove;
    RaidWaitingMember removed_waiting_member;
    if (!disbands) {
        for (size_t index = 0u; index < before.members.size(); ++index) {
            if (before.members[index].identity == actor) {
                removed_waiting_member.user_id =
                    before.members[index].user_id;
                removed_waiting_member.party_group = static_cast<int32_t>(
                    before.members[index].party_group);
                break;
            }
        }
        if (removed_waiting_member.user_id == 0u ||
            !RemoveRuntimeMember(before, actor, &after) ||
            !ProjectTopology(after, &topology) ||
            !BuildRaidModifyPacket(&member_update,
                                   after.raid_id,
                                   RAID_TOPOLOGY_UPDATE_MEMBERS,
                                   &topology) ||
            !waiting_remove.get() ||
            !BuildRaidWaitingModifyNotification(
                *waiting_remove.get(),
                RAID_WAITING_REMOVE,
                removed_waiting_member)) {
            return false;
        }
    }
    if (!GetRaidManager().Commit(transition)) {
        return false;
    }
    if (disbands) {
        BroadcastToChannelUsers(remove_raid);
    } else {
        BroadcastToChannelUsers(member_update);
        SendToRaidMembers(after, waiting_remove);
    }
    // The disconnected session is still present in GameWorld at this point.
    // Reconcile surviving members (including a disbanded leader's members),
    // but never move the session that is being torn down.
    raid_town::Reconcile(user);
    return true;
}

bool SendRaidRejoinCandidateList(CUser* user) {
    if (!user) {
        return false;
    }
    // Character-ready is also the deterministic lazy-expiry boundary for a
    // reconnecting user.  An expired member/leader is removed before a new
    // Raid candidate can be published or the user starts normal town play.
    (void)GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    RaidRuntimeSnapshot snapshot;
    int32_t candidate_value = 0;
    if (!GetRaidManager().GetRejoinCandidate(
            MakeRaidUserIdentity(user),
            &snapshot,
            &candidate_value) ||
        candidate_value != snapshot.raid_id) {
        return false;
    }
    RaidTopologySnapshot topology;
    PacketGuard notification;
    if (!ProjectTopology(snapshot, &topology) || !notification.get() ||
        !BuildRaidListNotification(*notification.get(), &topology, 1u)) {
        return false;
    }
    return user->Send(notification) != 0;
}

bool SendRaidListToUser(CUser* user) {
    if (!user) {
        return false;
    }
    std::vector<raid::RaidRuntimeSnapshot> snapshots;
    (void)raid::GetRaidManager().GetAllSnapshots(&snapshots);
    std::vector<raid::RaidTopologySnapshot> topologies;
    try {
        topologies.reserve(snapshots.size());
        for (size_t index = 0u; index < snapshots.size(); ++index) {
            raid::RaidTopologySnapshot topology;
            if (!ProjectTopology(snapshots[index], &topology)) {
                return false;
            }
            topologies.push_back(topology);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    PacketGuard notification;
    if (!notification.get() ||
        !BuildRaidListNotification(*notification.get(),
                                   topologies.empty() ? 0 : &topologies[0],
                                   topologies.size())) {
        return false;
    }
    return user->Send(notification) != 0;
}

bool CanLinkRaidPeer(CUser* requester, CUser* target) {
    if (!requester || !target || requester == target) {
        return false;
    }
    RaidRuntimeSnapshot unused;
    const bool requester_in_raid = GetRaidManager().GetSnapshot(
        MakeRaidUserIdentity(requester), &unused);
    const bool target_in_raid = GetRaidManager().GetSnapshot(
        MakeRaidUserIdentity(target), &unused);
    // The invite (Raid side is the requester) and the join application
    // (Raid side is the target) share one peer subtype; both are only
    // meaningful while exactly one side owns a formation.
    return requester_in_raid != target_in_raid;
}

int AcceptRaidPeerLink(CUser* responder, CUser* original_sender) {
    if (!responder || !original_sender || responder == original_sender) {
        return 19;
    }
    const RaidUserIdentity responder_identity =
        MakeRaidUserIdentity(responder);
    const RaidUserIdentity sender_identity =
        MakeRaidUserIdentity(original_sender);
    RaidRuntimeSnapshot responder_snapshot;
    RaidRuntimeSnapshot sender_snapshot;
    const bool responder_in_raid = GetRaidManager().GetSnapshot(
        responder_identity, &responder_snapshot);
    const bool sender_in_raid = GetRaidManager().GetSnapshot(
        sender_identity, &sender_snapshot);
    if (responder_in_raid == sender_in_raid) {
        return 19;
    }

    // Whichever side accepted, only the formation the Raid leader owns can
    // absorb new members.
    const RaidUserIdentity& leader_identity =
        responder_in_raid ? responder_identity : sender_identity;
    const RaidRuntimeSnapshot& before =
        responder_in_raid ? responder_snapshot : sender_snapshot;
    CUser* const joiner = responder_in_raid ? original_sender : responder;
    if (!(before.leader == leader_identity) ||
        before.state == RAID_LIFECYCLE_STARTED) {
        return 19;
    }

    std::vector<RaidMember> members;
    if (!SnapshotCreatingParty(joiner, &members) ||
        !GetRaidManager().AttachParty(leader_identity, members)) {
        return 19;
    }
    raid_town::Reconcile();

    RaidRuntimeSnapshot after;
    RaidTopologySnapshot topology;
    PacketGuard member_update;
    if (GetRaidManager().GetSnapshot(leader_identity, &after) &&
        ProjectTopology(after, &topology) &&
        BuildRaidModifyPacket(&member_update,
                              after.raid_id,
                              RAID_TOPOLOGY_UPDATE_MEMBERS,
                              &topology)) {
        BroadcastToChannelUsers(member_update);
    }
    return 0;
}

}  // namespace raid

Dispatcher_CreateRaid::Dispatcher_CreateRaid()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_CreateRaid::~Dispatcher_CreateRaid() {}

int Dispatcher_CreateRaid::dispatch_sig(CUser* user, PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    raid::RaidCreateRequest request;
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    std::vector<raid::RaidMember> initial_party;
    if (!actor.IsValid() || !raid::ReadRaidCreateRequest(packet, &request) ||
        !SnapshotCreatingParty(user, &initial_party)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_CREATE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidTransition transition;
    raid::RaidCommandResult result;
    // Enforce the same schedule on the server before allocating a new raid.
    // Existing raids, leave/rejoin and reward paths remain untouched.
    if (!raid_open_runtime::IsOpenNow()) {
        SendRaidCommandFailure(user, ENUM_CMDPACKET_CREATE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    const bool prepared = raid::GetRaidManager().PrepareCreate(
        actor, request, initial_party, &transition, &result);
    if (!prepared) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_CREATE_RAID,
                                    result);
        return 0;
    }

    raid::RaidRuntimeSnapshot created;
    raid::RaidTopologySnapshot topology;
    std::vector<raid::RaidWaitingMember> waiting_members;
    PacketGuard response;
    PacketGuard modify;
    PacketGuard waiting;
    raid::RaidPhaseRuntimeReservation phase_runtime;
    if (!MakeCreatedSnapshot(result.raid_id,
                             request,
                             actor,
                             initial_party,
                             &created) ||
        !ProjectTopology(created, &topology) ||
        !ProjectWaitingMembers(created, &waiting_members) ||
        !BuildCommandPacket(&response,
                            ENUM_CMDPACKET_CREATE_RAID,
                            result) ||
        !BuildRaidModifyPacket(
            &modify,
            created.raid_id,
            raid::RAID_TOPOLOGY_CREATE_OR_REFRESH,
            &topology) ||
        !BuildWaitingListPacket(&waiting, waiting_members) ||
        !raid::ReserveRaidPhaseRuntime(result.raid_id,
                                       request.raid_config_index,
                                       &phase_runtime)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_CREATE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    // Activation is allocation-free and precedes manager publication.  The
    // active entry cannot accept dungeon events until RaidManager exposes the
    // matching instance; a failed manager commit removes it immediately.
    if (!raid::ActivateReservedRaidPhaseRuntime(phase_runtime) ||
        !raid::GetRaidManager().Commit(transition)) {
        raid::AbortReservedRaidPhaseRuntime(phase_runtime);
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_CREATE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    (void)user->Send(response);
    BroadcastToChannelUsers(modify);
    SendToRaidMembers(created, waiting);
    raid_town::Reconcile();
    return 0;
}

int Dispatcher_CreateRaid::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_CreateRaid::process(CUser* user,
                                   MSG_BASE& message,
                                   ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_LeaveRaid::Dispatcher_LeaveRaid()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_LeaveRaid::~Dispatcher_LeaveRaid() {}

int Dispatcher_LeaveRaid::dispatch_sig(CUser* user, PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    // A live dungeon needs its normal return/party bookkeeping first. This
    // fixes the town leave boundary without detaching an active dungeon host.
    if (!actor.IsValid() || (user->get_state() != 3 && user->get_state() != 4) ||
        !raid::ReadRaidLeaveRequest(packet)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_LEAVE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidRuntimeSnapshot before;
    if (!raid::GetRaidManager().GetSnapshot(actor, &before)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_LEAVE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    raid::AbortRaidStart(before.raid_id);
    raid::RaidTransition transition;
    raid::RaidCommandResult result;
    const bool prepared = raid::GetRaidManager().PrepareLeave(
        actor, &transition, &result);
    if (!prepared) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_LEAVE_RAID,
                                    result);
        return 0;
    }

    PacketGuard response;
    PacketGuard remove_raid;
    if (!BuildCommandPacket(&response,
                            ENUM_CMDPACKET_LEAVE_RAID,
                            result) ||
        !BuildRaidModifyPacket(&remove_raid,
                               before.raid_id,
                               raid::RAID_TOPOLOGY_REMOVE,
                               0)) {
        return 0;
    }

    const bool disbands = before.leader == actor;
    raid::RaidRuntimeSnapshot after;
    raid::RaidTopologySnapshot topology;
    PacketGuard member_update;
    PacketGuard waiting_remove;
    raid::RaidWaitingMember removed_waiting_member;
    if (!disbands) {
        for (size_t index = 0u; index < before.members.size(); ++index) {
            if (before.members[index].identity == actor) {
                removed_waiting_member.user_id = before.members[index].user_id;
                removed_waiting_member.party_group = static_cast<int32_t>(
                    before.members[index].party_group);
                break;
            }
        }
        if (removed_waiting_member.user_id == 0u ||
            !RemoveRuntimeMember(before, actor, &after) ||
            !ProjectTopology(after, &topology) ||
            !BuildRaidModifyPacket(
                &member_update,
                after.raid_id,
                raid::RAID_TOPOLOGY_UPDATE_MEMBERS,
                &topology) ||
            !waiting_remove.get() ||
            !raid::BuildRaidWaitingModifyNotification(
                *waiting_remove.get(),
                raid::RAID_WAITING_REMOVE,
                removed_waiting_member)) {
            return 0;
        }
    }

    if (!raid::GetRaidManager().Commit(transition)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_LEAVE_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    if (disbands) {
        ReturnDisbandedRaidParties(before);
        // NOTI590 removes the directory object but does not perform the full
        // current-Raid/timer/drawer cleanup. Native CMD666 success does
        // (0xB06100 -> 0x694CC0), so notify every actually removed member.
        SendToRaidMembers(before, response);
        BroadcastToChannelUsers(remove_raid);
    } else {
        (void)user->Send(response);
        (void)user->Send(remove_raid);
        BroadcastToChannelUsers(member_update);
        SendToRaidMembers(after, waiting_remove);
    }
    raid_town::Reconcile();
    LogManager::logFormat(1, "raid_leave", "Dispatcher_LeaveRaid", 0,
        "[RAID_LEAVE] raid=%d uid=%d previous_state=%d disband=%d committed=1",
        before.raid_id, user->GetUID(), static_cast<int>(before.state), disbands ? 1 : 0);
    return 0;
}

int Dispatcher_LeaveRaid::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_LeaveRaid::process(CUser* user,
                                  MSG_BASE& message,
                                  ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_StartRaid::Dispatcher_StartRaid()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_StartRaid::~Dispatcher_StartRaid() {}

int Dispatcher_StartRaid::dispatch_sig(CUser* user, PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    if (!actor.IsValid() || !raid::ReadRaidStartRequest(packet)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_START_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidRuntimeSnapshot snapshot;
    raid::RaidCommandResult result;
    raid::RaidRuntimeSnapshot current;
    if (raid::GetRaidManager().GetSnapshot(actor, &current) && current.state == raid::RAID_LIFECYCLE_STARTED) {
        raid::RaidPhaseRuntimeSnapshot before;
        raid::RaidPhaseRuntimeSnapshot started;
        PacketGuard response;
        PacketGuard state;
        const time_t now = time(0);
        result.SetSuccess(0);
        if (!(current.leader == actor) || user->get_state() != 3 || now < 0 ||
            !raid::GetRaidPhaseRuntimeSnapshot(current.raid_id, &before) ||
            before.lifecycle != raid::RAID_PHASE_BREAK ||
            !raid::IsRaidPhaseResultComplete(current.raid_id, before.phase_index) ||
            !BuildCommandPacket(&response, ENUM_CMDPACKET_START_RAID, result) ||
            !state.get() || !raid::BuildRaidStateNotification(*state.get(), 2, before.phase_index + 1) ||
            !raid::StartNextRaidPhase(current.raid_id, static_cast<uint64_t>(now), &started)) {
            SendRaidCommandFailure(user, ENUM_CMDPACKET_START_RAID,
                static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
            return 0;
        }
        (void)user->Send(response);
        SendToRaidMembers(current, state);
        raid::RaidStateSyncNotificationBatch sync;
        raid::RaidTimerNotificationBatch timers;
        if (raid::BuildRaidStateSyncNotificationBatch(started, &sync))
            for (size_t i = 0; i < sync.size(); ++i) SendToRaidMembers(current, *sync.packet(i));
        if (raid::BuildRaidTimerNotificationBatch(started, static_cast<uint64_t>(now), &timers))
            for (size_t i = 0; i < timers.size(); ++i) SendToRaidMembers(current, *timers.packet(i));
        return 0;
    }
    if (!raid_open_runtime::IsOpenNow()) {
        SendRaidCommandFailure(user, ENUM_CMDPACKET_START_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    const bool reserved = raid::ReserveAndScheduleRaidStart(
        user, &snapshot, &result);
    if (!reserved) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_START_RAID,
                                    result);
        return 0;
    }

    PacketGuard response;
    PacketGuard prepare_start;
    if (!BuildCommandPacket(&response,
                            ENUM_CMDPACKET_START_RAID,
                            result) ||
        !BuildPrepareStartPacket(&prepare_start)) {
        raid::AbortRaidStart(snapshot.raid_id);
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_START_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    if (user->Send(response) == 0) {
        raid::AbortRaidStart(snapshot.raid_id);
        return 0;
    }
    // NOTI593 marks the proven prepare boundary.  NOTI586 state=2 is emitted
    // only by TimerRaidStart after the PVF delay and the all-member inventory
    // transaction have both committed.
    SendToRaidMembers(snapshot, prepare_start);
    return 0;
}

int Dispatcher_StartRaid::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_StartRaid::process(CUser* user,
                                  MSG_BASE& message,
                                  ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_SetRaidWaiting::Dispatcher_SetRaidWaiting()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_SetRaidWaiting::~Dispatcher_SetRaidWaiting() {}

int Dispatcher_SetRaidWaiting::dispatch_sig(CUser* user,
                                             PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    raid::RaidSetWaitingRequest request;
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    if (!actor.IsValid() ||
        !raid::ReadRaidSetWaitingRequest(packet, &request)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_SET_RAID_WAITING,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidRuntimeSnapshot snapshot;
    if (!raid::GetRaidManager().GetSnapshot(actor, &snapshot)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_SET_RAID_WAITING,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    raid::AbortRaidStart(snapshot.raid_id);
    raid::RaidTransition transition;
    raid::RaidCommandResult result;
    const bool prepared = raid::GetRaidManager().PrepareSetWaiting(
        actor, request, &transition, &result);
    if (!prepared) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_SET_RAID_WAITING,
                                    result);
        return 0;
    }
    std::vector<raid::RaidWaitingMember> waiting_members;
    PacketGuard response;
    PacketGuard waiting;
    if (!ProjectWaitingMembers(snapshot, &waiting_members) ||
        !BuildCommandPacket(&response,
                            ENUM_CMDPACKET_SET_RAID_WAITING,
                            result) ||
        !BuildWaitingListPacket(&waiting, waiting_members)) {
        return 0;
    }
    if (!raid::GetRaidManager().Commit(transition)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_SET_RAID_WAITING,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    (void)user->Send(response);
    SendToRaidMembers(snapshot, waiting);
    raid_town::Reconcile();
    return 0;
}

int Dispatcher_SetRaidWaiting::read(PacketBuf& packet,
                                    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_SetRaidWaiting::process(CUser* user,
                                       MSG_BASE& message,
                                       ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_RejoinRaid::Dispatcher_RejoinRaid()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RejoinRaid::~Dispatcher_RejoinRaid() {}

int Dispatcher_RejoinRaid::dispatch_sig(CUser* user, PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    raid::RaidRejoinRequest request;
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    if (!actor.IsValid() || !raid::ReadRaidRejoinRequest(packet, &request)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_REJOIN_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidRuntimeSnapshot snapshot;
    int32_t candidate_value = 0;
    if (!raid::GetRaidManager().GetRejoinCandidate(
            actor, &snapshot, &candidate_value) ||
        candidate_value != request.value_00) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_REJOIN_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    raid::RaidTransition transition;
    raid::RaidCommandResult result;
    const bool prepared = raid::GetRaidManager().PrepareRejoin(
        actor, request, &transition, &result);
    if (!prepared) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_REJOIN_RAID,
                                    result);
        return 0;
    }
    raid::RaidTopologySnapshot topology;
    raid::RaidPhaseRuntimeSnapshot phase_snapshot;
    raid::RaidTimerNotificationBatch timer_notifications;
    raid::RaidStateSyncNotificationBatch state_sync_notifications;
    PacketGuard response;
    PacketGuard refresh;
    PacketGuard prepare_start;
    PacketGuard started_state;
    const time_t replay_time = time(0);
    if (snapshot.state != raid::RAID_LIFECYCLE_STARTED ||
        replay_time < 0 ||
        !raid::AdvanceRaidPhaseRuntimeAndGetSnapshot(
            snapshot.raid_id,
            static_cast<uint64_t>(replay_time),
            &phase_snapshot) ||
        !raid::BuildRaidTimerNotificationBatch(
            phase_snapshot,
            static_cast<uint64_t>(replay_time),
            &timer_notifications) ||
        ((phase_snapshot.lifecycle == raid::RAID_PHASE_RUNNING || phase_snapshot.lifecycle == raid::RAID_PHASE_BREAK) &&
         !raid::BuildRaidStateSyncNotificationBatch(phase_snapshot, &state_sync_notifications)) ||
        !ProjectTopology(snapshot, &topology) ||
        !BuildCommandPacket(&response,
                            ENUM_CMDPACKET_REJOIN_RAID,
                            result) ||
        !BuildRaidModifyPacket(
            &refresh,
            snapshot.raid_id,
            raid::RAID_TOPOLOGY_CREATE_OR_REFRESH,
            &topology) ||
        !BuildPrepareStartPacket(&prepare_start) ||
        !started_state.get() || !raid::BuildRaidStateNotification(*started_state.get(),
            phase_snapshot.lifecycle == raid::RAID_PHASE_RUNNING ? 2 :
            (phase_snapshot.lifecycle != raid::RAID_PHASE_BREAK ? 6 :
             (raid::IsRaidPhaseResultComplete(snapshot.raid_id, phase_snapshot.phase_index) ? 5 : 3)),
            phase_snapshot.phase_index)) {
        return 0;
    }
    if (!raid::GetRaidManager().Commit(transition)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_REJOIN_RAID,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }
    (void)user->Send(response);
    BroadcastToChannelUsers(refresh);
    (void)user->Send(prepare_start);
    (void)user->Send(started_state);
    for (size_t packet_index = 0u;
         packet_index < state_sync_notifications.size();
         ++packet_index) {
        PacketGuard* const sync_packet =
            state_sync_notifications.packet(packet_index);
        if (sync_packet) {
            (void)user->Send(*sync_packet);
        }
    }
    for (size_t packet_index = 0u;
         packet_index < timer_notifications.size();
         ++packet_index) {
        PacketGuard* const timer_packet =
            timer_notifications.packet(packet_index);
        if (timer_packet) {
            (void)user->Send(*timer_packet);
        }
    }
    raid_town::Reconcile();
    raid::ReplayRaidPhaseResult(user);
    return 0;
}

int Dispatcher_RejoinRaid::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RejoinRaid::process(CUser* user,
                                   MSG_BASE& message,
                                   ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_RaidManagerWork::Dispatcher_RaidManagerWork()
    : IPacketDispatcher<MSG_BASE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RaidManagerWork::~Dispatcher_RaidManagerWork() {}

int Dispatcher_RaidManagerWork::dispatch_sig(CUser* user,
                                              PacketBuf& packet) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    raid::RaidManagerWorkRequest request;
    const raid::RaidUserIdentity actor = MakeRaidUserIdentity(user);
    if (!actor.IsValid() ||
        !raid::ReadRaidManagerWorkRequest(packet, &request)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_RAID_MANAGER_WORK,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidRuntimeSnapshot before;
    if (!raid::GetRaidManager().GetSnapshot(actor, &before)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_RAID_MANAGER_WORK,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    raid::RaidTransition transition;
    raid::RaidCommandResult result;
    const bool prepared = raid::GetRaidManager().PrepareManagerWork(
        actor, request, &transition, &result);
    if (!prepared) {
        (void)SendRaidCommandResult(user,
                                    ENUM_CMDPACKET_RAID_MANAGER_WORK,
                                    result);
        return 0;
    }

    raid::RaidRuntimeSnapshot after;
    raid::RaidMember target_member;
    raid::RaidTopologySnapshot topology;
    std::vector<raid::RaidWaitingMember> waiting_members;
    if (!ProjectManagerWorkResult(before,
                                  request,
                                  &after,
                                  &target_member) ||
        !ProjectTopology(after, &topology)) {
        return 0;
    }

    // Build the complete response/notification set before committing the
    // revision-bound mutation.  A PacketPool or serialization failure leaves
    // the authoritative Raid topology unchanged.
    PacketGuard response;
    PacketGuard member_update;
    if (!BuildCommandPacket(&response,
                            ENUM_CMDPACKET_RAID_MANAGER_WORK,
                            result) ||
        !BuildRaidModifyPacket(&member_update,
                               after.raid_id,
                               raid::RAID_TOPOLOGY_UPDATE_MEMBERS,
                               &topology)) {
        return 0;
    }

    PacketGuard waiting_projection;
    PacketGuard waiting_remove;
    PacketGuard removed_member_raid;
    if (request.operation == raid::RAID_MANAGER_ASSIGN_PARTY_GROUP) {
        if (!ProjectWaitingMembers(after, &waiting_members) ||
            !BuildWaitingListPacket(&waiting_projection,
                                    waiting_members)) {
            return 0;
        }
    } else if (request.operation == raid::RAID_MANAGER_REMOVE_MEMBER) {
        raid::RaidWaitingMember removed_waiting_member;
        removed_waiting_member.user_id = target_member.user_id;
        removed_waiting_member.party_group =
            static_cast<int32_t>(target_member.party_group);
        if (!waiting_remove.get() ||
            !raid::BuildRaidWaitingModifyNotification(
                *waiting_remove.get(),
                raid::RAID_WAITING_REMOVE,
                removed_waiting_member) ||
            !BuildRaidModifyPacket(&removed_member_raid,
                                   before.raid_id,
                                   raid::RAID_TOPOLOGY_REMOVE,
                                   0)) {
            return 0;
        }
    } else {
        return 0;
    }

    if (!raid::GetRaidManager().Commit(transition)) {
        SendRaidCommandFailure(
            user,
            ENUM_CMDPACKET_RAID_MANAGER_WORK,
            static_cast<uint8_t>(raid::RAID_COMMAND_ERROR_REJECTED));
        return 0;
    }

    (void)user->Send(response);
    BroadcastToChannelUsers(member_update);
    if (request.operation == raid::RAID_MANAGER_ASSIGN_PARTY_GROUP) {
        SendToRaidMembers(after, waiting_projection);
    } else {
        SendToRaidMembers(after, waiting_remove);
        CUser* const removed_user = ResolveActiveRaidMember(target_member);
        if (removed_user) {
            (void)removed_user->Send(removed_member_raid);
        }
    }
    raid_town::Reconcile();
    return 0;
}

int Dispatcher_RaidManagerWork::read(PacketBuf& packet,
                                     MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RaidManagerWork::process(CUser* user,
                                        MSG_BASE& message,
                                        ParamBase& param) {
    return ProcessUnused(user, message, param);
}
