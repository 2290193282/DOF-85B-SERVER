#include "old_game/dungeon/raid/raid_party_formation_runtime.h"

#include <cstring>

#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"
#include "old_game/world/region/client_object_owner_state.h"

namespace raid {
namespace {
enum { kMaximumMembers = 20, kMaximumGroups = 5, kGroupSize = 4 };

struct Group {
    Group() : count(0), old_party(0), destination(0), changed(false) {
        std::memset(users, 0, sizeof(users));
    }
    CUser* users[kGroupSize];
    int count;
    CParty* old_party;
    CParty* destination;
    bool changed;
};

struct PreviousParty {
    PreviousParty() : party(0), fallback(0), index(-1), count(0), maximum(4),
        single(false), automatic(false), quick(false), title_index(0),
        dungeon(0xffff), difficulty(0xff) {
        std::memset(users, 0, sizeof(users));
        std::memset(title, 0, sizeof(title));
    }
    CParty* party;
    CParty* fallback;
    int index;
    CUser* users[kGroupSize];  // Original manager first, then original seats.
    int count;
    int maximum;
    bool single, automatic, quick;
    int title_index, dungeon, difficulty;
    char title[32];
};

struct Plan {
    Plan() : target_count(0), previous_count(0) {
        std::memset(targets, 0, sizeof(targets));
    }
    CUser* targets[kMaximumMembers];
    int target_count;
    Group groups[kMaximumGroups + 1];
    PreviousParty previous[kMaximumMembers];
    int previous_count;
};

struct OwnerSeeds {
    OwnerSeeds() : owner_count(0), delivery_count(0) {
        std::memset(owners, 0, sizeof(owners));
        std::memset(recipients, 0, sizeof(recipients));
        std::memset(owner_indices, 0, sizeof(owner_indices));
    }
    PacketGuard packets[kMaximumMembers];
    CUser* owners[kMaximumMembers];
    int owner_count;
    CUser* recipients[kMaximumMembers * kGroupSize];
    int owner_indices[kMaximumMembers * kGroupSize];
    int delivery_count;
};

void Trace(const char* operation, int raid_id) {
    LogManager::logFormat(1, "raid_party_formation_runtime.cpp",
        "RaidPartyFormation", __LINE__, "[RAID_PARTY_FORMATION] raid=%d %s",
        raid_id, operation);
}

bool ValidSnapshot(const RaidRuntimeSnapshot& snapshot) {
    if (snapshot.raid_id <= 0 || snapshot.members.empty() ||
        snapshot.members.size() > kMaximumMembers) return false;
    int counts[kMaximumGroups + 1] = {0};
    for (size_t i = 0; i < snapshot.members.size(); ++i) {
        const RaidMember& member = snapshot.members[i];
        if (!member.identity.IsValid() || member.user_id == 0 ||
            member.party_group > kMaximumGroups) return false;
        if (member.party_group != 0 &&
            ++counts[member.party_group] > kGroupSize) return false;
        for (size_t j = 0; j < i; ++j) {
            if (snapshot.members[j].identity.account_id ==
                    member.identity.account_id ||
                snapshot.members[j].identity.character_id ==
                    member.identity.character_id ||
                snapshot.members[j].user_id == member.user_id) return false;
        }
    }
    return true;
}

CUser* Resolve(const RaidMember& member) {
    GameWorld* world = G_GameWorld();
    CUser* user = world ? world->find_user_from_world_byaccid(
        static_cast<unsigned int>(member.identity.account_id)) : 0;
    return user && user->getCurCharacR() &&
        user->get_charac_no(-1) == member.identity.character_id &&
        static_cast<unsigned short>(user->GetUID()) == member.user_id
        ? user : 0;
}

bool TownReady(CUser* user) {
    return user && user->get_state() == 3 && !user->CheckInTrade() &&
        !user->IsBusyDisjointStore() && !user->isCompetitionMercenary();
}

bool Contains(CUser* const* users, int count, CUser* user) {
    for (int i = 0; i < count; ++i) if (users[i] == user) return true;
    return false;
}

bool ExactParty(CParty* party, const Group& group) {
    if (!party || group.count == 0 || party->get_state() != 1 ||
        party->get_member_count() != group.count ||
        party->getManager() != group.users[0] || party->getUserMax() != 4 ||
        party->IsSinglePlay() || party->IsAutoCreated() ||
        party->is_quick_party() || party->GetAssaultState() != 0 ||
        party->GetEPLPState() != 0 || party->get_quick_party_index() != -1)
        return false;
    for (int seat = 0; seat < kGroupSize; ++seat) {
        CUser* expected = seat < group.count ? group.users[seat] : 0;
        if (party->get_user(seat) != expected ||
            (expected && (party->checkValidUser(seat) != 1 ||
                          expected->GetParty() != party))) return false;
    }
    return true;
}

bool IdleParty(CParty* party) {
    return party && party->get_state() == 1 &&
        party->GetAssaultState() == 0 && party->GetEPLPState() == 0 &&
        party->get_quick_party_index() == -1 && !party->is_quick_party();
}

bool BuildPlan(const RaidRuntimeSnapshot& snapshot, int selected_group,
               Plan* plan) {
    if (!plan || !G_CGameManager() || !G_GameWorld() ||
        !ValidSnapshot(snapshot)) return false;
    // All-start validates standby players too; entry resolves only its own
    // group so another squad playing a dungeon is not disturbed.
    for (size_t i = 0; i < snapshot.members.size(); ++i) {
        const RaidMember& member = snapshot.members[i];
        if (selected_group != 0 && member.party_group != selected_group)
            continue;
        CUser* user = Resolve(member);
        if (!TownReady(user)) return false;
        if (user->CheckInParty() && !user->GetParty()) return false;
        plan->targets[plan->target_count++] = user;
        if (member.party_group == 0) continue;
        Group& group = plan->groups[member.party_group];
        if (group.count != 0 &&
            (group.users[0]->getCurCharacVill() != user->getCurCharacVill() ||
             group.users[0]->get_area(false) != user->get_area(false)))
            return false;
        group.users[group.count++] = user;
    }
    for (int n = 1; n <= kMaximumGroups; ++n) {
        Group& group = plan->groups[n];
        if (group.count == 0) continue;
        group.old_party = group.users[0]->GetParty();
        group.changed = !ExactParty(group.old_party, group);
        if (!group.changed) continue;
        for (int i = 0; i < group.count; ++i) {
            CParty* old = group.users[i]->GetParty();
            if (!old) continue;
            bool known = false;
            for (int j = 0; j < plan->previous_count; ++j)
                if (plan->previous[j].party == old) known = true;
            if (known) continue;
            if (!IdleParty(old)) return false;
            PreviousParty& previous = plan->previous[plan->previous_count];
            previous.party = old;
            previous.index = old->GetPartyIndex();
            CUser* manager = old->getManager();
            if (!manager || manager->GetParty() != old ||
                !Contains(plan->targets, plan->target_count, manager))
                return false;
            previous.users[previous.count++] = manager;
            bool manager_seen = false;
            for (int seat = 0; seat < kGroupSize; ++seat) {
                CUser* existing = old->get_user(seat);
                if (!existing) continue;
                if (old->checkValidUser(seat) != 1 ||
                    existing->GetParty() != old ||
                    !Contains(plan->targets, plan->target_count, existing) ||
                    !TownReady(existing)) return false;
                if (existing == manager) {
                    if (manager_seen) return false;
                    manager_seen = true;
                } else {
                    if (Contains(previous.users, previous.count, existing) ||
                        previous.count >= kGroupSize) return false;
                    previous.users[previous.count++] = existing;
                }
            }
            if (!manager_seen || previous.count != old->get_member_count())
                return false;
            previous.maximum = old->getUserMax();
            if (previous.maximum < previous.count || previous.maximum > 4)
                return false;
            previous.single = old->IsSinglePlay() != 0;
            previous.automatic = old->IsAutoCreated() != 0;
            previous.quick = old->is_quick_party() != 0;
            previous.title_index = old->getTitleIndex();
            previous.dungeon = old->getDungIndex();
            previous.difficulty = old->getDungDiffi();
            const char* title = old->getTitle();
            if (title) {
                size_t length = 0;
                while (length + 1 < sizeof(previous.title) && title[length]) {
                    previous.title[length] = title[length];
                    ++length;
                }
            }
            ++plan->previous_count;
        }
    }
    return true;
}

void ReleaseEmpty(CParty*& party) {
    if (!party) return;
    // No CUser has ever acquired this reservation (or all have left it).
    if (party->get_member_count() == 0) {
        party->init();
        G_CGameManager()->PutParty(party);
    }
    party = 0;
}

void ReleaseReservations(Plan& plan) {
    for (int group = 1; group <= kMaximumGroups; ++group)
        ReleaseEmpty(plan.groups[group].destination);
    for (int i = 0; i < plan.previous_count; ++i)
        ReleaseEmpty(plan.previous[i].fallback);
}

bool ReserveParties(Plan& plan) {
    for (int group = 1; group <= kMaximumGroups; ++group) {
        if (!plan.groups[group].changed) continue;
        plan.groups[group].destination = G_CGameManager()->GetParty();
        if (!plan.groups[group].destination) {
            ReleaseReservations(plan);
            return false;
        }
    }
    for (int i = 0; i < plan.previous_count; ++i) {
        plan.previous[i].fallback = G_CGameManager()->GetParty();
        if (!plan.previous[i].fallback) {
            ReleaseReservations(plan);
            return false;
        }
    }
    return true;
}

bool BuildOwnerSeeds(const Plan& plan, OwnerSeeds& seeds) {
    for (int n = 1; n <= kMaximumGroups; ++n) {
        const Group& group = plan.groups[n];
        if (!group.changed) continue;
        for (int receiver = 0; receiver < group.count; ++receiver) {
            const village_object::ClientObjectOwnerState known =
                village_object::SnapshotClientObjectOwnerState(
                    group.users[receiver]);
            for (int member = 0; member < group.count; ++member) {
                CUser* owner = group.users[member];
                const uint16_t uid = static_cast<uint16_t>(owner->GetUID());
                if (known.IsEstablished(uid)) continue;
                int owner_index = 0;
                while (owner_index < seeds.owner_count &&
                       seeds.owners[owner_index] != owner) ++owner_index;
                if (owner_index == seeds.owner_count) {
                    if (owner_index >= kMaximumMembers ||
                        !owner->IsCurCharacVisible()) return false;
                    PacketGuard& packet = seeds.packets[owner_index];
                    if (!packet.get() ||
                        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                          ENUM_NOTIPACKET_USERINFO) != 1 ||
                        packet.put_byte(0) != 1 || packet.put_short(1) != 1 ||
                        owner->make_basic_info(packet, 0) != 1 ||
                        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
                        packet.finalize(true) == 0 || !packet.is_finallized() ||
                        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE)
                        return false;
                    seeds.owners[seeds.owner_count++] = owner;
                }
                if (seeds.delivery_count >= kMaximumMembers * kGroupSize)
                    return false;
                seeds.recipients[seeds.delivery_count] = group.users[receiver];
                seeds.owner_indices[seeds.delivery_count++] = owner_index;
            }
        }
    }
    return true;
}

bool DeliverOwnerSeeds(OwnerSeeds& seeds) {
    // CN NOTI9 binds party membership only if every UID owner already
    // exists. Seed mode-0 character metadata to squad recipients only, never
    // actor positions or unrelated spectators. A partial metadata delivery
    // is harmless; do not detach any existing party unless all sends succeed.
    for (int i = 0; i < seeds.delivery_count; ++i) {
        const int owner_index = seeds.owner_indices[i];
        const uint16_t uid = static_cast<uint16_t>(
            seeds.owners[owner_index]->GetUID());
        const int sent = seeds.recipients[i]->Send(seeds.packets[owner_index]);
        village_object::EstablishDeliveredClientObjectOwners(
            seeds.recipients[i], &uid, 1u, sent);
        if (sent != 1) return false;
    }
    return true;
}

bool Detach(CParty* party, CUser* const* users, int count) {
    // Manager last: if an unexpected native leave veto occurs, the original
    // party still has its leader and can have the removed members rejoined.
    for (int i = count - 1; i >= 0; --i) {
        if (users[i]->GetParty() != party) continue;
        (void)party->leave_user(users[i], static_cast<ENUM_PARTY_INFO_TYPE>(2));
        if (users[i]->GetParty() == party) return false;
        if (users[i]->GetParty()) return false;
    }
    return true;
}

bool Populate(CParty* party, CUser* const* users, int count) {
    if (!party || count < 1 || count > kGroupSize) return false;
    for (int i = 0; i < count; ++i) if (users[i]->GetParty()) return false;
    if (party->create_party(users[0]) != 1) return false;
    party->setUserMax(4);
    party->SetSinglePlay(false);
    party->SetAutoCreated(false);
    party->set_quick_party(false);
    for (int i = 1; i < count; ++i)
        if (party->join_user(users[i]) != 1) return false;
    return party->get_member_count() == count;
}

void Publish(CParty* party, int type) {
    party->send_party_realtime_info();
    party->send_party_ipinfo();
    G_GameWorld()->send_party_info_to_all(party, type);
}

bool Restore(Plan& plan) {
    bool restored = true;
    for (int n = 1; n <= kMaximumGroups; ++n) {
        Group& group = plan.groups[n];
        if (!group.destination) continue;
        const int index = group.destination->GetPartyIndex();
        if (group.destination->get_member_count() != 0 &&
            !Detach(group.destination, group.users, group.count)) {
            restored = false;
        }
        if (G_CGameManager()->GetParty(index) != group.destination)
            group.destination = 0;  // Last leave already released the pool.
    }
    for (int i = 0; i < plan.previous_count; ++i) {
        PreviousParty& previous = plan.previous[i];
        CParty* party = G_CGameManager()->GetParty(previous.index);
        bool okay = true;
        int publish_type = 2;
        if (party == previous.party && party->get_member_count() != 0) {
            // An early native leave veto left the old manager in place.
            for (int j = 0; j < previous.count; ++j) {
                CUser* user = previous.users[j];
                if (user->GetParty() == party) continue;
                if (user->GetParty() || party->join_user(user) != 1)
                    okay = false;
            }
        } else {
            party = previous.fallback;
            okay = Populate(party, previous.users, previous.count);
            publish_type = 0;
            if (party && party->get_member_count() != 0)
                previous.fallback = 0;  // It is now an owned active party.
        }
        if (okay && party && party->get_member_count() == previous.count &&
            party->getManager() == previous.users[0]) {
            party->setUserMax(static_cast<unsigned char>(previous.maximum));
            party->SetSinglePlay(previous.single);
            party->SetAutoCreated(previous.automatic);
            party->set_quick_party(previous.quick);
            party->setTitle(previous.title);
            party->setTitleIndex(static_cast<unsigned char>(previous.title_index));
            party->setDungIndex(static_cast<unsigned short>(previous.dungeon));
            party->setDungDiffi(static_cast<unsigned char>(previous.difficulty));
            Publish(party, publish_type);
        } else {
            restored = false;
        }
    }
    ReleaseReservations(plan);
    return restored;
}

bool Apply(const RaidRuntimeSnapshot& snapshot, int selected_group) {
    Plan plan;
    if (!BuildPlan(snapshot, selected_group, &plan)) return false;
    bool changed = false;
    for (int n = 1; n <= kMaximumGroups; ++n)
        changed = changed || plan.groups[n].changed;
    if (!changed) return true;
    if (!ReserveParties(plan)) return false;
    bool owners_ready = false;
    try {
        OwnerSeeds seeds;
        owners_ready = BuildOwnerSeeds(plan, seeds) && DeliverOwnerSeeds(seeds);
    } catch (...) {
        owners_ready = false;
    }
    if (!owners_ready) {
        ReleaseReservations(plan);
        return false;
    }
    bool committed = true;
    for (int i = 0; i < plan.previous_count && committed; ++i)
        committed = Detach(plan.previous[i].party, plan.previous[i].users,
                           plan.previous[i].count);
    for (int n = 1; n <= kMaximumGroups && committed; ++n) {
        Group& group = plan.groups[n];
        if (!group.changed) continue;
        committed = Populate(group.destination, group.users, group.count) &&
                    ExactParty(group.destination, group);
    }
    if (!committed) {
        if (!Restore(plan)) Trace("rollback_failed", snapshot.raid_id);
        else Trace("rollback_restored", snapshot.raid_id);
        return false;
    }
    for (int n = 1; n <= kMaximumGroups; ++n) {
        Group& group = plan.groups[n];
        if (!group.changed) continue;
        Publish(group.destination, 0);
        LogManager::logFormat(1, "raid_party_formation_runtime.cpp",
            "RaidPartyFormation", __LINE__,
            "[RAID_PARTY_FORMATION] raid=%d group=%d party=%d leader_uid=%d members=%d",
            snapshot.raid_id, n, group.destination->GetPartyIndex(),
            group.users[0]->GetUID(), group.count);
        group.destination = 0;  // Successful physical party owns its pool slot.
    }
    ReleaseReservations(plan);
    return true;
}
}  // namespace

bool EnsureRaidPartyFormation(const RaidRuntimeSnapshot& snapshot) {
    if (snapshot.disconnected_member_count != 0) return false;
    return Apply(snapshot, 0);
}

bool ValidateRaidPartyFormation(const RaidRuntimeSnapshot& snapshot) {
    if (snapshot.disconnected_member_count != 0) return false;
    Plan plan;
    if (!BuildPlan(snapshot, 0, &plan)) return false;
    for (int n = 1; n <= kMaximumGroups; ++n)
        if (plan.groups[n].changed) return false;
    return true;
}

bool EnsureRaidPartyForEntry(CUser* user) {
    if (!user) return false;
    RaidRuntimeSnapshot snapshot;
    if (!GetRaidManager().GetSnapshot(
            RaidUserIdentity(user->get_acc_id(), user->get_charac_no(-1)),
            &snapshot)) return true;
    if (snapshot.state != RAID_LIFECYCLE_STARTED || !TownReady(user))
        return false;
    for (size_t i = 0; i < snapshot.members.size(); ++i) {
        const RaidMember& member = snapshot.members[i];
        if (member.identity.account_id == user->get_acc_id() &&
            member.identity.character_id == user->get_charac_no(-1)) {
            return member.party_group != 0 &&
                Apply(snapshot, member.party_group);
        }
    }
    return false;
}

bool IsRaidPartyFormationConsistent(CParty* party,
                                    const RaidRuntimeSnapshot& snapshot) {
    if (!party || !ValidSnapshot(snapshot)) return false;
    CUser* manager = party->getManager();
    int group_number = 0;
    for (size_t i = 0; i < snapshot.members.size(); ++i)
        if (Resolve(snapshot.members[i]) == manager)
            group_number = snapshot.members[i].party_group;
    if (group_number == 0 || party->getUserMax() != 4 ||
        party->IsSinglePlay() || party->IsAutoCreated()) return false;
    CUser* online[kGroupSize] = {0};
    int online_count = 0;
    bool all_in_town = true;
    for (size_t i = 0; i < snapshot.members.size(); ++i) {
        const RaidMember& member = snapshot.members[i];
        if (member.party_group != group_number) continue;
        CUser* user = Resolve(member);
        if (!user) continue;  // Native leave may retain holes after disconnect.
        online[online_count++] = user;
        if (user->get_state() != 3) all_in_town = false;
    }
    if (online_count == 0 || manager != online[0] ||
        party->get_member_count() != online_count) return false;
    int current = 0;
    for (int seat = 0; seat < kGroupSize; ++seat) {
        CUser* user = party->get_user(seat);
        if (!user) {
            if (all_in_town && seat < online_count) return false;
            continue;
        }
        if (current >= online_count || online[current++] != user ||
            party->checkValidUser(seat) != 1 || user->GetParty() != party)
            return false;
    }
    return current == online_count;
}
}  // namespace raid
