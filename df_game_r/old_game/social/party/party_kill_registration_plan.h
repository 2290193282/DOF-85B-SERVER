#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_KILL_REGISTRATION_PLAN_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_KILL_REGISTRATION_PLAN_H_

#include <stddef.h>

// First-kill persistence treats the party manager as a role, not as seat 0.
// This small policy-free plan is shared by the production CParty path and the
// focused executable fixture so seat changes cannot silently reintroduce the
// old fixed-seat assumption.
template <typename UserType>
struct PartyKillRegistrationPlan {
    PartyKillRegistrationPlan()
        : manager(0), member_count(0u) {
        members[0] = 0;
        members[1] = 0;
        members[2] = 0;
    }

    UserType* manager;
    UserType* members[3];
    size_t member_count;
};

template <typename UserType>
bool BuildPartyKillRegistrationPlan(
    UserType* manager,
    UserType* const* seat_users,
    const bool* valid_seats,
    PartyKillRegistrationPlan<UserType>& plan) {
    plan = PartyKillRegistrationPlan<UserType>();
    if (!manager || !seat_users || !valid_seats) {
        return false;
    }

    size_t manager_occurrences = 0u;
    for (int seat = 0; seat <= 3; ++seat) {
        UserType* const user = seat_users[seat];
        if (valid_seats[seat] && !user) {
            return false;
        }
        if (!user) {
            continue;
        }

        // A repeated owner would make two pending records target the same
        // live map.  Reject the malformed roster instead of committing that
        // owner twice or silently omitting another seat.
        for (int earlier_seat = 0; earlier_seat < seat; ++earlier_seat) {
            if (seat_users[earlier_seat] == user) {
                return false;
            }
        }

        if (user == manager) {
            // The manager pointer must identify one live participant, not a
            // stale owner left behind in an invalid seat record.
            if (!valid_seats[seat]) {
                return false;
            }
            ++manager_occurrences;
            continue;
        }
        if (!valid_seats[seat]) {
            continue;
        }
        if (plan.member_count >= 3u) {
            return false;
        }
        plan.members[plan.member_count++] = user;
    }

    if (manager_occurrences != 1u) {
        return false;
    }
    plan.manager = manager;
    return true;
}

// PreparationPolicy must expose two non-mutating/fallible operations:
//   GetRegistrationNeed(user, required)
//   PrepareRegistration(user, pending)
// Pending records remain detached here.  The caller owns the single commit
// loop after NOTI38 has finalized successfully.
template <typename UserType, typename PendingType, typename PreparationPolicy>
bool PreparePartyKillRegistrationBatch(
    const PartyKillRegistrationPlan<UserType>& plan,
    PendingType* registrations,
    size_t registration_capacity,
    size_t& registration_count,
    bool& manager_registration_changed,
    const PreparationPolicy& policy) {
    registration_count = 0u;
    manager_registration_changed = false;
    if (!plan.manager || !registrations) {
        return false;
    }

    bool registration_required = false;
    if (!policy.GetRegistrationNeed(plan.manager, registration_required)) {
        return false;
    }
    if (registration_required) {
        if (registration_count >= registration_capacity ||
            !policy.PrepareRegistration(
                plan.manager, registrations[registration_count])) {
            return false;
        }
        ++registration_count;
        manager_registration_changed = true;
    }

    for (size_t member_index = 0u;
         member_index < plan.member_count;
         ++member_index) {
        UserType* const member = plan.members[member_index];
        registration_required = false;
        if (!policy.GetRegistrationNeed(member, registration_required)) {
            return false;
        }
        if (!registration_required) {
            continue;
        }
        if (registration_count >= registration_capacity ||
            !policy.PrepareRegistration(
                member, registrations[registration_count])) {
            return false;
        }
        ++registration_count;
    }
    return true;
}

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_KILL_REGISTRATION_PLAN_H_
