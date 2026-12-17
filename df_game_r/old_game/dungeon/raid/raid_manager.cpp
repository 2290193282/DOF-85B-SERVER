#include "old_game/dungeon/raid/raid_manager.h"

#include <limits.h>
#include <functional>
#include <new>
#include <set>
#include <time.h>
#include <utility>

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {
namespace {

const size_t kOrdinaryPartyMemberLimit = 4u;
const size_t kRaidPartyGroupLimit = 5u;
const size_t kRaidPartyMemberLimit = 4u;
const size_t kMaximumWireNameLength = 255u;

// Keep formation display order outside the fixed RaidManager/RaidRecord ABI.
// Access order is manager mutex -> this store mutex. Different manager test
// instances must not mutate the same STL container under independent locks.
typedef std::pair<const RaidManager*, int32_t> FormationOrderKey;
struct FormationOrderKeyLess {
    bool operator()(const FormationOrderKey& left,
                    const FormationOrderKey& right) const {
        if (left.first != right.first)
            return std::less<const RaidManager*>()(left.first, right.first);
        return left.second < right.second;
    }
};
typedef std::map<FormationOrderKey, std::vector<RaidUserIdentity>,
                 FormationOrderKeyLess> FormationOrderMap;
struct FormationOrderStore {
    Mutex mutex;
    FormationOrderMap orders;
};
FormationOrderStore& FormationOrders() {
    static FormationOrderStore store;
    return store;
}

bool SameMemberMetadata(const RaidMember& left, const RaidMember& right) {
    return left.identity == right.identity && left.user_id == right.user_id &&
        left.character_name_cp936 == right.character_name_cp936 &&
        left.job == right.job && left.grow_type == right.grow_type;
}

bool ValidatePartySyncRoster(
    const std::map<RaidUserIdentity, RaidMember>& current,
    const std::vector<RaidMember>& ordered, int32_t member_max) {
    if (member_max <= 0 || member_max > kMaximumMemberCount ||
        current.empty() || ordered.size() != current.size() ||
        ordered.size() > static_cast<size_t>(member_max)) return false;
    size_t counts[kRaidPartyGroupLimit + 1u] = {0u};
    for (size_t i = 0u; i < ordered.size(); ++i) {
        const RaidMember& member = ordered[i];
        const std::map<RaidUserIdentity, RaidMember>::const_iterator existing =
            current.find(member.identity);
        if (!member.IsValid() || member.party_group > kRaidPartyGroupLimit ||
            existing == current.end() ||
            !SameMemberMetadata(member, existing->second)) return false;
        if (member.party_group != 0u &&
            ++counts[member.party_group] > kRaidPartyMemberLimit) return false;
        for (size_t j = 0u; j < i; ++j) {
            if (ordered[j].identity == member.identity ||
                ordered[j].user_id == member.user_id) return false;
        }
    }
    return true;
}

uint64_t CurrentEpochSeconds() {
    const time_t now = time(0);
    return now < 0 ? 0u : static_cast<uint64_t>(now);
}

bool HasEmbeddedNull(const std::string& value) {
    return value.find('\0') != std::string::npos;
}

bool ValidateOrdinaryParty(const std::vector<RaidMember>& members,
                           const RaidUserIdentity* required_member,
                           int32_t raid_member_max) {
    if (members.empty() ||
        members.size() > kOrdinaryPartyMemberLimit ||
        raid_member_max <= 0 ||
        members.size() > static_cast<size_t>(raid_member_max)) {
        return false;
    }

    std::set<RaidUserIdentity> identities;
    std::set<uint16_t> user_ids;
    const uint16_t party_group = members.front().party_group;
    bool required_member_present = required_member == 0;
    try {
        for (size_t index = 0u; index < members.size(); ++index) {
            const RaidMember& member = members[index];
            if (!member.IsValid() || member.party_group != party_group ||
                !identities.insert(member.identity).second ||
                !user_ids.insert(member.user_id).second) {
                return false;
            }
            if (required_member && member.identity == *required_member) {
                required_member_present = true;
            }
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    return required_member_present;
}

bool IsSupportedPartyGroup(uint16_t party_group) {
    return party_group <= kRaidPartyGroupLimit;
}

size_t CountPartyGroupMembers(
    const std::map<RaidUserIdentity, RaidMember>& members,
    uint16_t party_group,
    const RaidUserIdentity* excluded_member) {
    size_t count = 0u;
    for (std::map<RaidUserIdentity, RaidMember>::const_iterator member =
             members.begin();
         member != members.end(); ++member) {
        if ((!excluded_member || !(member->first == *excluded_member)) &&
            member->second.party_group == party_group) {
            ++count;
        }
    }
    return count;
}

bool ValidateRaidFormation(
    const std::map<RaidUserIdentity, RaidMember>& members,
    int32_t raid_member_max) {
    if (raid_member_max <= 0 ||
        raid_member_max > kMaximumMemberCount ||
        members.empty() ||
        members.size() > static_cast<size_t>(raid_member_max)) {
        return false;
    }
    size_t party_counts[kRaidPartyGroupLimit + 1u] = {0u};
    for (std::map<RaidUserIdentity, RaidMember>::const_iterator member =
             members.begin();
         member != members.end(); ++member) {
        if (!member->second.IsValid() ||
            !IsSupportedPartyGroup(member->second.party_group)) {
            return false;
        }
        const uint16_t party_group = member->second.party_group;
        ++party_counts[party_group];
        if (party_group != 0u &&
            party_counts[party_group] > kRaidPartyMemberLimit) {
            return false;
        }
    }
    return true;
}

bool FindMemberByUserId(
    const std::map<RaidUserIdentity, RaidMember>& members,
    uint16_t user_id,
    RaidUserIdentity* identity,
    RaidMember* member) {
    if (user_id == 0u) {
        return false;
    }
    for (std::map<RaidUserIdentity, RaidMember>::const_iterator candidate =
             members.begin();
         candidate != members.end(); ++candidate) {
        if (candidate->second.user_id == user_id) {
            if (identity) {
                *identity = candidate->first;
            }
            if (member) {
                *member = candidate->second;
            }
            return true;
        }
    }
    return false;
}

}  // namespace

RaidUserIdentity::RaidUserIdentity() : account_id(0), character_id(0) {}

RaidUserIdentity::RaidUserIdentity(int32_t account_id_value,
                                   int32_t character_id_value)
    : account_id(account_id_value), character_id(character_id_value) {}

bool RaidUserIdentity::IsValid() const {
    return account_id > 0 && character_id > 0;
}

bool RaidUserIdentity::operator<(const RaidUserIdentity& other) const {
    if (account_id != other.account_id) {
        return account_id < other.account_id;
    }
    return character_id < other.character_id;
}

bool RaidUserIdentity::operator==(const RaidUserIdentity& other) const {
    return account_id == other.account_id &&
           character_id == other.character_id;
}

RaidDefinitionPolicy::RaidDefinitionPolicy()
    : raid_config_index(-1),
      member_max(0),
      start_minimum_member(0),
      disconnect_wait_seconds(0),
      start_delay_seconds(0),
      entry_cost_item_id(0u),
      entry_cost_item_count(0u) {}

bool RaidDefinitionPolicy::IsValid() const {
    const bool has_entry_item = entry_cost_item_id != 0u;
    const bool has_entry_count = entry_cost_item_count != 0u;
    return raid_config_index >= 0 && member_max > 0 &&
           member_max <= kMaximumMemberCount &&
           start_minimum_member > 0 &&
           start_minimum_member <= member_max &&
           disconnect_wait_seconds >= 0 && start_delay_seconds >= 0 &&
           has_entry_item == has_entry_count;
}

RaidMember::RaidMember()
    : identity(),
      user_id(0u),
      character_name_cp936(),
      job(0u),
      grow_type(0u),
      party_group(0u) {}

bool RaidMember::IsValid() const {
    return identity.IsValid() && user_id != 0u &&
           !character_name_cp936.empty() &&
           character_name_cp936.size() <= kMaximumWireNameLength &&
           !HasEmbeddedNull(character_name_cp936);
}

RaidCommandResult::RaidCommandResult()
    : success(false),
      error(static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED)),
      raid_id(0),
      failure_detail_ids() {}

void RaidCommandResult::SetSuccess(int32_t created_raid_id) {
    success = true;
    error = 0u;
    raid_id = created_raid_id;
    failure_detail_ids.clear();
}

void RaidCommandResult::SetFailure(uint8_t error_code) {
    success = false;
    error = error_code;
    raid_id = 0;
    failure_detail_ids.clear();
}

void RaidCommandResult::SetRequirementFailure(
    const std::vector<int32_t>& detail_ids) {
    std::vector<int32_t> copied_details;
    try {
        copied_details = detail_ids;
    } catch (const std::bad_alloc&) {
        SetFailure(static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return;
    }
    success = false;
    error = static_cast<uint8_t>(RAID_COMMAND_ERROR_REQUIREMENT_LIST);
    raid_id = 0;
    failure_detail_ids.swap(copied_details);
}

RaidRuntimeSnapshot::RaidRuntimeSnapshot()
    : raid_id(0),
      raid_config_index(-1),
      raid_name_cp936(),
      leader(),
      state(RAID_LIFECYCLE_CREATED),
      revision(0u),
      start_authorized(false),
      start_failure_detail_ids(),
      policy(),
      leader_member(),
      members(),
      disconnected_member_count(0u) {}

RaidTransition::RaidTransition()
    : kind_(TRANSITION_NONE),
      actor_(),
      raid_id_(0),
      raid_config_index_(-1),
      raid_name_cp936_(),
      members_(),
      expected_revision_(0u),
      expected_state_(RAID_LIFECYCLE_CREATED),
      next_state_(RAID_LIFECYCLE_CREATED),
      rejoin_candidate_value_(0),
      leave_disbands_(false),
      target_member_(),
      target_user_id_(0u),
      target_party_group_(0u) {}

RaidManager::RaidRecord::RaidRecord()
    : raid_id(0),
      raid_config_index(-1),
      raid_name_cp936(),
      leader(),
      state(RAID_LIFECYCLE_CREATED),
      revision(0u),
      start_authorized(false),
      start_failure_detail_ids(),
      policy(),
      members() {}

RaidManager::RejoinCandidate::RejoinCandidate()
    : raid_id(0),
      user(),
      candidate_value(0),
      expires_at_epoch_seconds(0u) {}

RaidManager::RaidManager()
    : mutex_(),
      raid_definition_policies_(),
      raid_definitions_replaced_(false),
      raids_(),
      user_raids_(),
      rejoin_candidates_(),
      next_raid_id_(1),
      start_cancellation_callback_(0),
      raid_destroyed_callback_(0) {
    FormationOrderStore& store = FormationOrders();
    MutexGuard order_guard(&store.mutex);
    // A temporary manager may reuse the address of a destroyed instance.
    for (FormationOrderMap::iterator it = store.orders.begin();
         it != store.orders.end();) {
        FormationOrderMap::iterator current = it++;
        if (current->first.first == this) store.orders.erase(current);
    }
}

int32_t RaidManager::FindAvailableRaidIdLocked() const {
    int32_t candidate = next_raid_id_;
    const size_t maximum_attempts = raids_.size() + 1u;
    for (size_t attempt = 0u; attempt < maximum_attempts; ++attempt) {
        if (candidate <= 0 || candidate == INT_MAX) {
            candidate = 1;
        }
        if (raids_.find(candidate) == raids_.end()) {
            return candidate;
        }
        ++candidate;
    }
    return 0;
}

bool RaidManager::FindActorRaidLocked(const RaidUserIdentity& actor,
                                      RaidMap::iterator* raid) {
    if (!raid) {
        return false;
    }
    const UserRaidMap::const_iterator user_raid = user_raids_.find(actor);
    if (user_raid == user_raids_.end()) {
        return false;
    }
    *raid = raids_.find(user_raid->second);
    return *raid != raids_.end();
}

bool RaidManager::FindActorRaidLocked(const RaidUserIdentity& actor,
                                      RaidMap::const_iterator* raid) const {
    if (!raid) {
        return false;
    }
    const UserRaidMap::const_iterator user_raid = user_raids_.find(actor);
    if (user_raid == user_raids_.end()) {
        return false;
    }
    *raid = raids_.find(user_raid->second);
    return *raid != raids_.end();
}

bool RaidManager::CopySnapshot(const RaidRecord& record,
                               size_t disconnected_member_count,
                               RaidRuntimeSnapshot* snapshot) const {
    if (!snapshot) {
        return false;
    }
    RaidRuntimeSnapshot copied;
    try {
        copied.raid_id = record.raid_id;
        copied.raid_config_index = record.raid_config_index;
        copied.raid_name_cp936 = record.raid_name_cp936;
        copied.leader = record.leader;
        copied.state = record.state;
        copied.revision = record.revision;
        copied.start_authorized = record.start_authorized;
        copied.start_failure_detail_ids = record.start_failure_detail_ids;
        copied.policy = record.policy;
        copied.disconnected_member_count = disconnected_member_count;

        const std::map<RaidUserIdentity, RaidMember>::const_iterator leader =
            record.members.find(record.leader);
        if (leader == record.members.end()) {
            return false;
        }
        copied.leader_member = leader->second;
        copied.members.reserve(record.members.size());
        FormationOrderStore& store = FormationOrders();
        MutexGuard order_guard(&store.mutex);
        const FormationOrderMap::const_iterator order =
            store.orders.find(FormationOrderKey(this, record.raid_id));
        if (order != store.orders.end() && !order->second.empty()) {
            for (size_t i = 0u; i < order->second.size(); ++i) {
                const std::map<RaidUserIdentity, RaidMember>::const_iterator member =
                    record.members.find(order->second[i]);
                if (member != record.members.end())
                    copied.members.push_back(member->second);
            }
        } else {
            // Preserve the historical layout until a real party mutation
            // publishes an authoritative manager-first squad order.
            copied.members.push_back(leader->second);
        }
        for (std::map<RaidUserIdentity, RaidMember>::const_iterator member =
                 record.members.begin();
             member != record.members.end(); ++member) {
            bool included = false;
            for (size_t i = 0u; i < copied.members.size(); ++i)
                if (copied.members[i].identity == member->first) included = true;
            // Attach/remove can change the roster after an order was saved.
            // Skip removed identities and append new ones without losing any.
            if (!included) copied.members.push_back(member->second);
        }
        *snapshot = copied;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return true;
}

size_t RaidManager::CountDisconnectedMembersLocked(int32_t raid_id) const {
    size_t count = 0u;
    for (RejoinCandidateMap::const_iterator candidate =
             rejoin_candidates_.begin();
         candidate != rejoin_candidates_.end(); ++candidate) {
        if (candidate->second.raid_id == raid_id) {
            ++count;
        }
    }
    return count;
}

bool RaidManager::StartTopologyReadyLocked(
    const RaidRecord& record) const {
    return ValidateRaidFormation(record.members,
                                 record.policy.member_max) &&
           record.members.size() >=
               static_cast<size_t>(record.policy.start_minimum_member) &&
           record.members.size() <=
               static_cast<size_t>(record.policy.member_max) &&
           CountDisconnectedMembersLocked(record.raid_id) == 0u;
}

void RaidManager::EraseRaidLocked(RaidMap::iterator raid) {
    if (raid == raids_.end()) {
        return;
    }
    const int32_t raid_id = raid->first;
    if (start_cancellation_callback_) {
        start_cancellation_callback_(raid_id);
    }
    for (std::map<RaidUserIdentity, RaidMember>::const_iterator member =
             raid->second.members.begin();
         member != raid->second.members.end(); ++member) {
        UserRaidMap::iterator user_raid = user_raids_.find(member->first);
        if (user_raid != user_raids_.end() && user_raid->second == raid_id) {
            user_raids_.erase(user_raid);
        }
    }
    for (RejoinCandidateMap::iterator candidate =
             rejoin_candidates_.begin();
         candidate != rejoin_candidates_.end();) {
        RejoinCandidateMap::iterator current = candidate++;
        if (current->second.raid_id == raid_id) {
            rejoin_candidates_.erase(current);
        }
    }
    if (raid_destroyed_callback_) {
        raid_destroyed_callback_(raid_id);
    }
    {
        FormationOrderStore& store = FormationOrders();
        MutexGuard order_guard(&store.mutex);
        store.orders.erase(FormationOrderKey(this, raid_id));
    }
    raids_.erase(raid);
}

bool RaidManager::PrepareCreate(
    const RaidUserIdentity& actor,
    const RaidCreateRequest& request,
    const std::vector<RaidMember>& initial_party,
    RaidTransition* transition,
    RaidCommandResult* result) {
    if (!transition || !result || !actor.IsValid() ||
        request.raid_config_index < 0 || request.raid_name_cp936.empty() ||
        request.raid_name_cp936.size() > kMaximumWireNameLength ||
        HasEmbeddedNull(request.raid_name_cp936)) {
        if (result) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    MutexGuard guard(&mutex_);
    const RaidDefinitionPolicyMap::const_iterator policy =
        raid_definition_policies_.find(request.raid_config_index);
    if (policy == raid_definition_policies_.end() ||
        !ValidateOrdinaryParty(initial_party,
                               &actor,
                               policy->second.member_max) ||
        user_raids_.find(actor) != user_raids_.end() ||
        rejoin_candidates_.find(actor) != rejoin_candidates_.end()) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }
    for (size_t index = 0u; index < initial_party.size(); ++index) {
        if (user_raids_.find(initial_party[index].identity) !=
                user_raids_.end() ||
            rejoin_candidates_.find(initial_party[index].identity) !=
                rejoin_candidates_.end()) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }
    }

    const int32_t raid_id = FindAvailableRaidIdLocked();
    if (raid_id <= 0) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }

    RaidTransition prepared;
    try {
        prepared.kind_ = RaidTransition::TRANSITION_CREATE;
        prepared.actor_ = actor;
        prepared.raid_id_ = raid_id;
        prepared.raid_config_index_ = request.raid_config_index;
        prepared.raid_name_cp936_ = request.raid_name_cp936;
        prepared.members_ = initial_party;
        // A normal CParty index is a process-local identity, not the Raid
        // formation number carried by NOTI589/590/591.  The creating party is
        // the first official four-member Raid group.
        for (size_t index = 0u; index < prepared.members_.size(); ++index) {
            prepared.members_[index].party_group = 1u;
        }
        *transition = prepared;
    } catch (const std::bad_alloc&) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }
    result->SetSuccess(raid_id);
    return true;
}

bool RaidManager::PrepareLeave(const RaidUserIdentity& actor,
                               RaidTransition* transition,
                               RaidCommandResult* result) {
    if (!transition || !result || !actor.IsValid()) {
        if (result) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        raid->second.members.find(actor) == raid->second.members.end()) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }

    RaidTransition prepared;
    prepared.kind_ = RaidTransition::TRANSITION_LEAVE;
    prepared.actor_ = actor;
    prepared.raid_id_ = raid->second.raid_id;
    prepared.expected_revision_ = raid->second.revision;
    prepared.expected_state_ = raid->second.state;
    prepared.leave_disbands_ = raid->second.leader == actor;
    *transition = prepared;
    result->SetSuccess(0);
    return true;
}

bool RaidManager::PrepareStart(const RaidUserIdentity& actor,
                               RaidTransition* transition,
                               RaidCommandResult* result) {
    if (!transition || !result || !actor.IsValid()) {
        if (result) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        !(raid->second.leader == actor) ||
        (raid->second.state != RAID_LIFECYCLE_CREATED &&
         raid->second.state != RAID_LIFECYCLE_WAITING) ||
        !StartTopologyReadyLocked(raid->second)) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }
    if (!raid->second.start_authorized) {
        if (!raid->second.start_failure_detail_ids.empty()) {
            result->SetRequirementFailure(
                raid->second.start_failure_detail_ids);
        } else {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    RaidTransition prepared;
    prepared.kind_ = RaidTransition::TRANSITION_START;
    prepared.actor_ = actor;
    prepared.raid_id_ = raid->second.raid_id;
    prepared.expected_revision_ = raid->second.revision;
    prepared.expected_state_ = raid->second.state;
    prepared.next_state_ = RAID_LIFECYCLE_STARTED;
    *transition = prepared;
    result->SetSuccess(0);
    return true;
}

bool RaidManager::PrepareSetWaiting(
    const RaidUserIdentity& actor,
    const RaidSetWaitingRequest& request,
    RaidTransition* transition,
    RaidCommandResult* result) {
    if (!transition || !result || !actor.IsValid() ||
        request.value_00 != 0u || request.value_01 != 0) {
        if (result) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        !(raid->second.leader == actor) ||
        raid->second.state != RAID_LIFECYCLE_CREATED) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }

    RaidTransition prepared;
    prepared.kind_ = RaidTransition::TRANSITION_SET_WAITING;
    prepared.actor_ = actor;
    prepared.raid_id_ = raid->second.raid_id;
    prepared.expected_revision_ = raid->second.revision;
    prepared.expected_state_ = raid->second.state;
    prepared.next_state_ = RAID_LIFECYCLE_WAITING;
    *transition = prepared;
    result->SetSuccess(0);
    return true;
}

bool RaidManager::PrepareRejoin(const RaidUserIdentity& actor,
                                const RaidRejoinRequest& request,
                                RaidTransition* transition,
                                RaidCommandResult* result) {
    if (!transition || !result || !actor.IsValid()) {
        if (result) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        }
        return false;
    }

    MutexGuard guard(&mutex_);
    if (user_raids_.find(actor) != user_raids_.end()) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }
    const RejoinCandidateMap::const_iterator candidate =
        rejoin_candidates_.find(actor);
    const uint64_t now = CurrentEpochSeconds();
    if (candidate == rejoin_candidates_.end() || now == 0u ||
        candidate->second.expires_at_epoch_seconds <= now ||
        candidate->second.candidate_value != request.value_00 ||
        candidate->second.raid_id != request.value_00) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }
    const RaidMap::const_iterator raid =
        raids_.find(candidate->second.raid_id);
    if (raid == raids_.end() ||
        raid->second.members.find(actor) == raid->second.members.end() ||
        raid->second.state != RAID_LIFECYCLE_STARTED) {
        result->SetFailure(
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
        return false;
    }

    RaidTransition prepared;
    prepared.kind_ = RaidTransition::TRANSITION_REJOIN;
    prepared.actor_ = actor;
    prepared.raid_id_ = raid->second.raid_id;
    prepared.expected_revision_ = raid->second.revision;
    prepared.expected_state_ = raid->second.state;
    prepared.next_state_ = raid->second.state;
    prepared.rejoin_candidate_value_ = request.value_00;
    *transition = prepared;
    result->SetSuccess(0);
    return true;
}

bool RaidManager::PrepareManagerWork(
    const RaidUserIdentity& actor,
    const RaidManagerWorkRequest& request,
    RaidTransition* transition,
    RaidCommandResult* result) {
    if (transition) {
        *transition = RaidTransition();
    }
    if (!result) {
        return false;
    }
    result->SetFailure(static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
    if (!actor.IsValid() ||
        !IsRaidManagerWorkTargetClientShape(request)) {
        return false;
    }

    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    RaidUserIdentity target_identity;
    RaidMember target_member;
    if (!FindActorRaidLocked(actor, &raid) ||
        !(raid->second.leader == actor) ||
        raid->second.state == RAID_LIFECYCLE_STARTED ||
        !FindMemberByUserId(raid->second.members,
                            request.target_user_id,
                            &target_identity,
                            &target_member)) {
        return false;
    }

    RaidTransition prepared;
    prepared.actor_ = actor;
    prepared.raid_id_ = raid->second.raid_id;
    prepared.expected_revision_ = raid->second.revision;
    prepared.expected_state_ = raid->second.state;
    prepared.next_state_ = raid->second.state;
    prepared.target_member_ = target_identity;
    prepared.target_user_id_ = request.target_user_id;
    prepared.target_party_group_ = request.party_group;

    if (request.operation == RAID_MANAGER_ASSIGN_PARTY_GROUP) {
        if (!IsSupportedPartyGroup(request.party_group) ||
            (request.party_group != 0u &&
             target_member.party_group != request.party_group &&
             CountPartyGroupMembers(raid->second.members,
                                    request.party_group,
                                    0) >= kRaidPartyMemberLimit)) {
            return false;
        }
        prepared.kind_ = RaidTransition::TRANSITION_ASSIGN_PARTY_GROUP;
    } else if (request.operation == RAID_MANAGER_REMOVE_MEMBER) {
        if (request.party_group != 0u || target_identity == actor) {
            return false;
        }
        prepared.kind_ = RaidTransition::TRANSITION_REMOVE_MEMBER;
    } else {
        return false;
    }

    *transition = prepared;
    result->SetSuccess(0);
    return true;
}

bool RaidManager::PreparePartyFormationSync(
    const RaidUserIdentity& actor,
    const std::vector<RaidMember>& ordered_members,
    RaidTransition* transition,
    RaidCommandResult* result) {
    if (transition) *transition = RaidTransition();
    if (!result) return false;
    result->SetFailure(static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
    if (!transition || !actor.IsValid()) return false;
    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        raid->second.members.find(actor) == raid->second.members.end() ||
        rejoin_candidates_.find(actor) != rejoin_candidates_.end() ||
        (raid->second.state != RAID_LIFECYCLE_CREATED &&
         raid->second.state != RAID_LIFECYCLE_WAITING &&
         raid->second.state != RAID_LIFECYCLE_STARTED) ||
        !ValidatePartySyncRoster(raid->second.members, ordered_members,
                                 raid->second.policy.member_max)) return false;
    try {
        // Reserve the only additional commit storage before the caller is
        // allowed to edit CParty. An empty slot is not a published order.
        // Capacity reservation does not change any roster or notification.
        {
            FormationOrderStore& store = FormationOrders();
            MutexGuard order_guard(&store.mutex);
            store.orders[FormationOrderKey(this, raid->second.raid_id)].reserve(
                ordered_members.size());
        }
        RaidTransition prepared;
        prepared.kind_ = RaidTransition::TRANSITION_SYNC_PARTY;
        prepared.actor_ = actor;
        prepared.raid_id_ = raid->second.raid_id;
        prepared.expected_revision_ = raid->second.revision;
        prepared.expected_state_ = raid->second.state;
        prepared.next_state_ = raid->second.state;
        prepared.members_ = ordered_members;
        *transition = prepared;
    } catch (const std::bad_alloc&) {
        // A partially copied opaque token must never remain committable.
        *transition = RaidTransition();
        return false;
    }
    result->SetSuccess(raid->second.raid_id);
    return true;
}

bool RaidManager::ProjectPreparedPartyFormation(
    const RaidTransition& transition, RaidRuntimeSnapshot* snapshot) const {
    if (!snapshot ||
        transition.kind_ != RaidTransition::TRANSITION_SYNC_PARTY) return false;
    MutexGuard guard(&mutex_);
    RaidMap::const_iterator raid = raids_.end();
    if (!FindActorRaidLocked(transition.actor_, &raid) ||
        raid->second.raid_id != transition.raid_id_ ||
        raid->second.revision != transition.expected_revision_ ||
        raid->second.state != transition.expected_state_ ||
        rejoin_candidates_.find(transition.actor_) != rejoin_candidates_.end() ||
        !ValidatePartySyncRoster(raid->second.members, transition.members_,
                                 raid->second.policy.member_max)) return false;
    RaidRuntimeSnapshot projected;
    if (!CopySnapshot(raid->second,
            CountDisconnectedMembersLocked(raid->second.raid_id), &projected))
        return false;
    try {
        projected.members = transition.members_;
        for (size_t i = 0u; i < projected.members.size(); ++i)
            if (projected.members[i].identity == projected.leader)
                projected.leader_member = projected.members[i];
        ++projected.revision;
        if (projected.state != RAID_LIFECYCLE_STARTED) {
            projected.start_authorized =
                projected.policy.entry_cost_item_id == 0u &&
                projected.policy.entry_cost_item_count == 0u;
            projected.start_failure_detail_ids.clear();
        }
        *snapshot = projected;
    } catch (const std::bad_alloc&) {
        return false;
    }
    return true;
}

bool RaidManager::Commit(const RaidTransition& transition) {
    MutexGuard guard(&mutex_);
    if (transition.kind_ == RaidTransition::TRANSITION_CREATE) {
        const RaidDefinitionPolicyMap::const_iterator policy =
            raid_definition_policies_.find(
                transition.raid_config_index_);
        if (!transition.actor_.IsValid() || transition.raid_id_ <= 0 ||
            policy == raid_definition_policies_.end() ||
            !ValidateOrdinaryParty(transition.members_,
                                   &transition.actor_,
                                   policy->second.member_max) ||
            raids_.find(transition.raid_id_) != raids_.end()) {
            return false;
        }

        RaidMap staged_raids;
        UserRaidMap staged_users;
        try {
            staged_raids = raids_;
            staged_users = user_raids_;
            RaidRecord record;
            record.raid_id = transition.raid_id_;
            record.raid_config_index = transition.raid_config_index_;
            record.raid_name_cp936 = transition.raid_name_cp936_;
            record.leader = transition.actor_;
            record.state = RAID_LIFECYCLE_CREATED;
            record.revision = 1u;
            record.policy = policy->second;
            record.start_authorized =
                policy->second.entry_cost_item_id == 0u &&
                policy->second.entry_cost_item_count == 0u;

            for (size_t index = 0u;
                 index < transition.members_.size(); ++index) {
                const RaidMember& member = transition.members_[index];
                if (staged_users.find(member.identity) !=
                        staged_users.end() ||
                    rejoin_candidates_.find(member.identity) !=
                        rejoin_candidates_.end() ||
                    !record.members.insert(
                         std::make_pair(member.identity, member)).second ||
                    !staged_users.insert(
                         std::make_pair(member.identity,
                                        record.raid_id)).second) {
                    return false;
                }
            }
            if (!ValidateRaidFormation(record.members,
                                       policy->second.member_max)) {
                return false;
            }
            if (!staged_raids.insert(
                     std::make_pair(record.raid_id, record)).second) {
                return false;
            }
        } catch (const std::bad_alloc&) {
            return false;
        }
        raids_.swap(staged_raids);
        user_raids_.swap(staged_users);
        next_raid_id_ = transition.raid_id_ == INT_MAX - 1
                            ? 1
                            : transition.raid_id_ + 1;
        return true;
    }

    UserRaidMap::const_iterator user_raid =
        user_raids_.find(transition.actor_);
    if (transition.kind_ != RaidTransition::TRANSITION_REJOIN &&
        (user_raid == user_raids_.end() ||
         user_raid->second != transition.raid_id_)) {
        return false;
    }
    RaidMap::iterator raid = raids_.find(transition.raid_id_);
    if (raid == raids_.end() ||
        raid->second.revision != transition.expected_revision_ ||
        raid->second.state != transition.expected_state_) {
        return false;
    }

    switch (transition.kind_) {
    case RaidTransition::TRANSITION_SYNC_PARTY: {
        if (rejoin_candidates_.find(transition.actor_) !=
                rejoin_candidates_.end() ||
            !ValidatePartySyncRoster(raid->second.members, transition.members_,
                                     raid->second.policy.member_max)) return false;
        {
            FormationOrderStore& store = FormationOrders();
            MutexGuard order_guard(&store.mutex);
            const FormationOrderMap::iterator slot =
                store.orders.find(FormationOrderKey(this, raid->second.raid_id));
            if (slot == store.orders.end() ||
                slot->second.capacity() < transition.members_.size()) return false;
            // Physical ordinary-party leave cannot be rolled back reliably.
            // Prepare reserved all storage; validation above used only map
            // lookup and bounded scans. From here publication is allocation-
            // free and consists solely of scalars and trivial identities.
            std::vector<RaidUserIdentity>& order = slot->second;
            order.clear();
            for (size_t i = 0u; i < transition.members_.size(); ++i) {
                const RaidMember& member = transition.members_[i];
                raid->second.members.find(member.identity)->second.party_group =
                    member.party_group;
                order.push_back(member.identity);
            }
        }
        if (raid->second.state != RAID_LIFECYCLE_STARTED) {
            raid->second.start_authorized =
                raid->second.policy.entry_cost_item_id == 0u &&
                raid->second.policy.entry_cost_item_count == 0u;
            raid->second.start_failure_detail_ids.clear();
        }
        ++raid->second.revision;
        if (start_cancellation_callback_)
            start_cancellation_callback_(raid->second.raid_id);
        return true;
    }

    case RaidTransition::TRANSITION_LEAVE:
        // STARTED is the Raid-instance lifetime, including break/terminal
        // phases. It must not permanently lock a member into that instance.
        // The dispatcher owns the town-state guard; revision/state checks
        // above still prevent stale pre-start leave transactions committing.
        if (raid->second.members.find(transition.actor_) ==
                raid->second.members.end()) {
            return false;
        }
        if (transition.leave_disbands_) {
            if (!(raid->second.leader == transition.actor_)) {
                return false;
            }
            EraseRaidLocked(raid);
            return true;
        }
        if (raid->second.leader == transition.actor_) {
            return false;
        }
        raid->second.members.erase(transition.actor_);
        user_raids_.erase(transition.actor_);
        rejoin_candidates_.erase(transition.actor_);
        raid->second.start_authorized =
            raid->second.policy.entry_cost_item_id == 0u &&
            raid->second.policy.entry_cost_item_count == 0u;
        raid->second.start_failure_detail_ids.clear();
        ++raid->second.revision;
        if (start_cancellation_callback_) {
            start_cancellation_callback_(raid->second.raid_id);
        }
        return true;

    case RaidTransition::TRANSITION_START:
        if (!(raid->second.leader == transition.actor_) ||
            !raid->second.start_authorized ||
            !StartTopologyReadyLocked(raid->second)) {
            return false;
        }
        raid->second.state = transition.next_state_;
        ++raid->second.revision;
        return true;

    case RaidTransition::TRANSITION_SET_WAITING:
        if (!(raid->second.leader == transition.actor_) ||
            raid->second.state != RAID_LIFECYCLE_CREATED) {
            return false;
        }
        raid->second.state = transition.next_state_;
        raid->second.start_authorized =
            raid->second.policy.entry_cost_item_id == 0u &&
            raid->second.policy.entry_cost_item_count == 0u;
        raid->second.start_failure_detail_ids.clear();
        ++raid->second.revision;
        if (start_cancellation_callback_) {
            start_cancellation_callback_(raid->second.raid_id);
        }
        return true;

    case RaidTransition::TRANSITION_ASSIGN_PARTY_GROUP: {
        if (!(raid->second.leader == transition.actor_) ||
            raid->second.state == RAID_LIFECYCLE_STARTED ||
            !IsSupportedPartyGroup(transition.target_party_group_)) {
            return false;
        }
        std::map<RaidUserIdentity, RaidMember>::const_iterator target =
            raid->second.members.find(transition.target_member_);
        if (target == raid->second.members.end() ||
            target->second.user_id != transition.target_user_id_ ||
            (transition.target_party_group_ != 0u &&
             target->second.party_group != transition.target_party_group_ &&
             CountPartyGroupMembers(raid->second.members,
                                    transition.target_party_group_,
                                    0) >= kRaidPartyMemberLimit)) {
            return false;
        }
        std::map<RaidUserIdentity, RaidMember> staged_members;
        try {
            staged_members = raid->second.members;
        } catch (const std::bad_alloc&) {
            return false;
        }
        staged_members.find(transition.target_member_)->second.party_group =
            transition.target_party_group_;
        if (!ValidateRaidFormation(staged_members,
                                   raid->second.policy.member_max)) {
            return false;
        }
        raid->second.members.swap(staged_members);
        raid->second.start_authorized =
            raid->second.policy.entry_cost_item_id == 0u &&
            raid->second.policy.entry_cost_item_count == 0u;
        raid->second.start_failure_detail_ids.clear();
        ++raid->second.revision;
        if (start_cancellation_callback_) {
            start_cancellation_callback_(raid->second.raid_id);
        }
        return true;
    }

    case RaidTransition::TRANSITION_REMOVE_MEMBER: {
        if (!(raid->second.leader == transition.actor_) ||
            raid->second.state == RAID_LIFECYCLE_STARTED ||
            transition.target_member_ == transition.actor_) {
            return false;
        }
        std::map<RaidUserIdentity, RaidMember>::const_iterator target =
            raid->second.members.find(transition.target_member_);
        if (target == raid->second.members.end() ||
            target->second.user_id != transition.target_user_id_) {
            return false;
        }
        const UserRaidMap::iterator target_raid =
            user_raids_.find(transition.target_member_);
        if (target_raid == user_raids_.end() ||
            target_raid->second != raid->second.raid_id) {
            return false;
        }
        std::map<RaidUserIdentity, RaidMember> staged_members;
        UserRaidMap staged_users;
        try {
            staged_members = raid->second.members;
            staged_users = user_raids_;
        } catch (const std::bad_alloc&) {
            return false;
        }
        staged_members.erase(transition.target_member_);
        staged_users.erase(transition.target_member_);
        if (!ValidateRaidFormation(staged_members,
                                   raid->second.policy.member_max)) {
            return false;
        }
        raid->second.members.swap(staged_members);
        user_raids_.swap(staged_users);
        raid->second.start_authorized =
            raid->second.policy.entry_cost_item_id == 0u &&
            raid->second.policy.entry_cost_item_count == 0u;
        raid->second.start_failure_detail_ids.clear();
        ++raid->second.revision;
        if (start_cancellation_callback_) {
            start_cancellation_callback_(raid->second.raid_id);
        }
        return true;
    }

    case RaidTransition::TRANSITION_REJOIN: {
        if (user_raid != user_raids_.end()) {
            return false;
        }
        RejoinCandidateMap::iterator candidate =
            rejoin_candidates_.find(transition.actor_);
        const uint64_t now = CurrentEpochSeconds();
        if (candidate == rejoin_candidates_.end() || now == 0u ||
            candidate->second.expires_at_epoch_seconds <= now ||
            candidate->second.candidate_value !=
                transition.rejoin_candidate_value_ ||
            candidate->second.raid_id != transition.raid_id_ ||
            !(candidate->second.user == transition.actor_) ||
            raid->second.members.find(transition.actor_) ==
                raid->second.members.end() ||
            raid->second.state != RAID_LIFECYCLE_STARTED) {
            return false;
        }
        try {
            if (!user_raids_.insert(
                     std::make_pair(transition.actor_,
                                    transition.raid_id_)).second) {
                return false;
            }
        } catch (const std::bad_alloc&) {
            return false;
        }
        rejoin_candidates_.erase(candidate);
        ++raid->second.revision;
        return true;
    }

    default:
        return false;
    }
}

bool RaidManager::RegisterRaidDefinition(int32_t raid_config_index) {
    if (raid_config_index < 0) {
        return false;
    }
    RaidDefinitionPolicy policy;
    policy.raid_config_index = raid_config_index;
    policy.member_max = kMaximumMemberCount;
    policy.start_minimum_member = 1;
    policy.disconnect_wait_seconds = 300;
    policy.start_delay_seconds = 0;

    MutexGuard guard(&mutex_);
    if (raid_definitions_replaced_) {
        return false;
    }
    const RaidDefinitionPolicyMap::const_iterator existing =
        raid_definition_policies_.find(raid_config_index);
    if (existing != raid_definition_policies_.end()) {
        return true;
    }
    try {
        return raid_definition_policies_.insert(
            std::make_pair(raid_config_index, policy)).second;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool RaidManager::ReplaceRaidDefinitions(
    const std::vector<RaidDefinitionPolicy>& policies) {
    if (policies.empty()) {
        return false;
    }

    RaidDefinitionPolicyMap staged_policies;
    try {
        for (std::vector<RaidDefinitionPolicy>::const_iterator policy =
                 policies.begin();
             policy != policies.end(); ++policy) {
            if (!policy->IsValid() ||
                !staged_policies.insert(
                    std::make_pair(policy->raid_config_index,
                                   *policy)).second) {
                return false;
            }
        }
    } catch (const std::bad_alloc&) {
        return false;
    }

    MutexGuard guard(&mutex_);
    if (raid_definitions_replaced_ || !raids_.empty() ||
        !user_raids_.empty() || !rejoin_candidates_.empty()) {
        return false;
    }
    raid_definition_policies_.swap(staged_policies);
    raid_definitions_replaced_ = true;
    return true;
}

bool RaidManager::ConfigureStartBarrier(
    const RaidUserIdentity& actor,
    bool authorized,
    const std::vector<int32_t>& failure_detail_ids) {
    if (!actor.IsValid() ||
        (authorized && !failure_detail_ids.empty())) {
        return false;
    }
    std::vector<int32_t> copied_failure_detail_ids;
    try {
        copied_failure_detail_ids = failure_detail_ids;
    } catch (const std::bad_alloc&) {
        return false;
    }

    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        !(raid->second.leader == actor) ||
        raid->second.state == RAID_LIFECYCLE_STARTED ||
        !StartTopologyReadyLocked(raid->second)) {
        return false;
    }
    raid->second.start_failure_detail_ids.swap(
        copied_failure_detail_ids);
    raid->second.start_authorized = authorized;
    ++raid->second.revision;
    return true;
}

bool RaidManager::InstallStartCancellationCallback(
    RaidStartCancellationCallback callback) {
    if (!callback) {
        return false;
    }
    MutexGuard guard(&mutex_);
    if (start_cancellation_callback_ &&
        start_cancellation_callback_ != callback) {
        return false;
    }
    start_cancellation_callback_ = callback;
    return true;
}

bool RaidManager::InstallRaidDestroyedCallback(
    RaidDestroyedCallback callback) {
    if (!callback) {
        return false;
    }
    MutexGuard guard(&mutex_);
    if (raid_destroyed_callback_ && raid_destroyed_callback_ != callback) {
        return false;
    }
    raid_destroyed_callback_ = callback;
    return true;
}

bool RaidManager::DetachForRejoin(const RaidUserIdentity& actor) {
    if (!actor.IsValid()) {
        return false;
    }
    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid) ||
        raid->second.state != RAID_LIFECYCLE_STARTED ||
        raid->second.policy.disconnect_wait_seconds <= 0 ||
        raid->second.members.find(actor) == raid->second.members.end() ||
        rejoin_candidates_.find(actor) != rejoin_candidates_.end()) {
        return false;
    }
    const uint64_t now = CurrentEpochSeconds();
    if (now == 0u) {
        return false;
    }
    const uint64_t maximum_epoch = ~static_cast<uint64_t>(0u);
    const uint64_t wait_seconds = static_cast<uint64_t>(
        raid->second.policy.disconnect_wait_seconds);

    RejoinCandidate candidate;
    candidate.raid_id = raid->second.raid_id;
    candidate.user = actor;
    candidate.candidate_value = raid->second.raid_id;
    candidate.expires_at_epoch_seconds =
        wait_seconds > maximum_epoch - now
            ? maximum_epoch
            : now + wait_seconds;
    try {
        if (!rejoin_candidates_.insert(
                 std::make_pair(actor, candidate)).second) {
            return false;
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    user_raids_.erase(actor);
    ++raid->second.revision;
    return true;
}

size_t RaidManager::ExpireRejoinCandidates(uint64_t now_epoch_seconds) {
    if (now_epoch_seconds == 0u) {
        return 0u;
    }
    MutexGuard guard(&mutex_);
    size_t expired_count = 0u;
    for (;;) {
        RejoinCandidateMap::iterator expired = rejoin_candidates_.end();
        for (RejoinCandidateMap::iterator candidate =
                 rejoin_candidates_.begin();
             candidate != rejoin_candidates_.end(); ++candidate) {
            if (candidate->second.expires_at_epoch_seconds <=
                now_epoch_seconds) {
                expired = candidate;
                break;
            }
        }
        if (expired == rejoin_candidates_.end()) {
            break;
        }

        RaidMap::iterator raid = raids_.find(expired->second.raid_id);
        if (raid == raids_.end() ||
            raid->second.members.find(expired->first) ==
                raid->second.members.end()) {
            rejoin_candidates_.erase(expired);
            ++expired_count;
            continue;
        }
        if (raid->second.leader == expired->first) {
            size_t raid_candidate_count = 0u;
            for (RejoinCandidateMap::const_iterator candidate =
                     rejoin_candidates_.begin();
                 candidate != rejoin_candidates_.end(); ++candidate) {
                if (candidate->second.raid_id == raid->second.raid_id) {
                    ++raid_candidate_count;
                }
            }
            EraseRaidLocked(raid);
            expired_count += raid_candidate_count;
            continue;
        }
        raid->second.members.erase(expired->first);
        rejoin_candidates_.erase(expired);
        raid->second.start_authorized =
            raid->second.policy.entry_cost_item_id == 0u &&
            raid->second.policy.entry_cost_item_count == 0u;
        raid->second.start_failure_detail_ids.clear();
        ++raid->second.revision;
        ++expired_count;
    }
    return expired_count;
}

size_t RaidManager::ExpireRejoinCandidatesNow() {
    const uint64_t now = CurrentEpochSeconds();
    return now == 0u ? 0u : ExpireRejoinCandidates(now);
}

bool RaidManager::AttachParty(
    const RaidUserIdentity& raid_leader,
    const std::vector<RaidMember>& party_members) {
    if (!raid_leader.IsValid()) {
        return false;
    }
    MutexGuard guard(&mutex_);
    RaidMap::iterator raid = raids_.end();
    if (!FindActorRaidLocked(raid_leader, &raid) ||
        !(raid->second.leader == raid_leader) ||
        raid->second.state == RAID_LIFECYCLE_STARTED ||
        !ValidateOrdinaryParty(party_members,
                               0,
                               raid->second.policy.member_max) ||
        raid->second.members.size() + party_members.size() >
            static_cast<size_t>(raid->second.policy.member_max)) {
        return false;
    }

    std::set<uint16_t> existing_user_ids;
    try {
        for (std::map<RaidUserIdentity, RaidMember>::const_iterator member =
                 raid->second.members.begin();
             member != raid->second.members.end(); ++member) {
            existing_user_ids.insert(member->second.user_id);
        }

        // Ordinary CParty indexes are not Raid formation numbers.  Preserve
        // the complete ordinary party as one unit and allocate the first free
        // official Raid group (1..5); group 0 remains the waiting/unassigned
        // destination used by CMD670.
        uint16_t destination_party_group = 0u;
        for (uint16_t candidate = 1u;
             candidate <= kRaidPartyGroupLimit; ++candidate) {
            if (CountPartyGroupMembers(raid->second.members,
                                       candidate,
                                       0) == 0u) {
                destination_party_group = candidate;
                break;
            }
        }
        if (destination_party_group == 0u ||
            party_members.size() > kRaidPartyMemberLimit) {
            return false;
        }
        for (size_t index = 0u; index < party_members.size(); ++index) {
            const RaidMember& member = party_members[index];
            if (raid->second.members.find(member.identity) !=
                    raid->second.members.end() ||
                user_raids_.find(member.identity) != user_raids_.end() ||
                rejoin_candidates_.find(member.identity) !=
                    rejoin_candidates_.end() ||
                !existing_user_ids.insert(member.user_id).second) {
                return false;
            }
        }

        const int32_t changed_raid_id = raid->second.raid_id;
        RaidMap staged_raids = raids_;
        UserRaidMap staged_users = user_raids_;
        RaidMap::iterator staged_raid =
            staged_raids.find(changed_raid_id);
        if (staged_raid == staged_raids.end()) {
            return false;
        }
        for (size_t index = 0u; index < party_members.size(); ++index) {
            RaidMember member = party_members[index];
            member.party_group = destination_party_group;
            if (!staged_raid->second.members.insert(
                     std::make_pair(member.identity, member)).second ||
                !staged_users.insert(
                     std::make_pair(member.identity,
                                    staged_raid->second.raid_id)).second) {
                return false;
            }
        }
        if (!ValidateRaidFormation(staged_raid->second.members,
                                   staged_raid->second.policy.member_max)) {
            return false;
        }
        staged_raid->second.start_authorized =
            staged_raid->second.policy.entry_cost_item_id == 0u &&
            staged_raid->second.policy.entry_cost_item_count == 0u;
        staged_raid->second.start_failure_detail_ids.clear();
        ++staged_raid->second.revision;
        raids_.swap(staged_raids);
        user_raids_.swap(staged_users);
        if (start_cancellation_callback_) {
            start_cancellation_callback_(changed_raid_id);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    return true;
}

bool RaidManager::GetRejoinCandidate(
    const RaidUserIdentity& actor,
    RaidRuntimeSnapshot* snapshot,
    int32_t* candidate_value) const {
    if (!actor.IsValid() || !snapshot || !candidate_value) {
        return false;
    }
    MutexGuard guard(&mutex_);
    const RejoinCandidateMap::const_iterator candidate =
        rejoin_candidates_.find(actor);
    const uint64_t now = CurrentEpochSeconds();
    if (candidate == rejoin_candidates_.end() || now == 0u ||
        candidate->second.expires_at_epoch_seconds <= now) {
        return false;
    }
    const RaidMap::const_iterator raid =
        raids_.find(candidate->second.raid_id);
    if (raid == raids_.end() ||
        raid->second.members.find(actor) == raid->second.members.end() ||
        !CopySnapshot(raid->second,
                      CountDisconnectedMembersLocked(raid->second.raid_id),
                      snapshot)) {
        return false;
    }
    *candidate_value = candidate->second.candidate_value;
    return true;
}

bool RaidManager::GetSnapshot(const RaidUserIdentity& actor,
                              RaidRuntimeSnapshot* snapshot) const {
    if (!snapshot || !actor.IsValid()) {
        return false;
    }
    MutexGuard guard(&mutex_);
    RaidMap::const_iterator raid = raids_.end();
    if (!FindActorRaidLocked(actor, &raid)) {
        return false;
    }
    return CopySnapshot(raid->second,
                        CountDisconnectedMembersLocked(raid->second.raid_id),
                        snapshot);
}

int32_t RaidManager::GetActiveRaidId(const RaidUserIdentity& actor) const {
    if (!actor.IsValid()) {
        return 0;
    }
    MutexGuard guard(&mutex_);
    const UserRaidMap::const_iterator user_raid = user_raids_.find(actor);
    return user_raid != user_raids_.end() && user_raid->second > 0
               ? user_raid->second
               : 0;
}

size_t RaidManager::GetRaidCount() const {
    MutexGuard guard(&mutex_);
    return raids_.size();
}

size_t RaidManager::GetAllSnapshots(
    std::vector<RaidRuntimeSnapshot>* snapshots) const {
    if (!snapshots) {
        return 0;
    }
    MutexGuard guard(&mutex_);
    std::vector<RaidRuntimeSnapshot> staged;
    try {
        staged.reserve(raids_.size());
        for (RaidMap::const_iterator raid = raids_.begin();
             raid != raids_.end(); ++raid) {
            RaidRuntimeSnapshot snapshot;
            if (!CopySnapshot(raid->second,
                              CountDisconnectedMembersLocked(
                                  raid->second.raid_id),
                              &snapshot)) {
                return 0;
            }
            staged.push_back(snapshot);
        }
    } catch (const std::bad_alloc&) {
        return 0;
    }
    snapshots->swap(staged);
    return snapshots->size();
}

namespace {

// Namespace-static construction avoids relying on C++11's thread-safe
// function-local static initialization in the target C++98 runtime.
RaidManager g_raid_manager;

}  // namespace

RaidManager& GetRaidManager() {
    return g_raid_manager;
}

}  // namespace raid
