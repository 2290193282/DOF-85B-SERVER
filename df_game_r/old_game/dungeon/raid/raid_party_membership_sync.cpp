#include "old_game/dungeon/raid/raid_party_membership_sync.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_party_formation_runtime.h"
#include "old_game/dungeon/raid/raid_start_coordinator.h"
#include "old_game/dungeon/raid/raid_topology_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"
#include "common/manager/global_lifecycle.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"
#include <new>
#include <vector>

namespace raid {
namespace {
enum { kJoin = 1, kLeave = 2, kLeader = 3 };
RaidUserIdentity Identity(CUser* u) {
    return u ? RaidUserIdentity(u->get_acc_id(),u->get_charac_no(-1)) : RaidUserIdentity();
}
const RaidMember* Find(const RaidRuntimeSnapshot& s,CUser* u) {
    for(size_t i=0;i<s.members.size();++i)
        if(s.members[i].identity==Identity(u) &&
           s.members[i].user_id==static_cast<uint16_t>(u->GetUID()))return &s.members[i];
    return 0;
}
bool Ready(CUser* u) {
    return u && u->getCurCharacR() && u->get_state()==3 && !u->CheckInTrade() &&
        !HasPendingRaidStart(Identity(u));
}
bool In(const std::vector<CUser*>& users,CUser* u) {
    for(size_t i=0;i<users.size();++i)if(users[i]==u)return true;
    return false;
}
bool ReadParty(CParty* party,CUser* leader,std::vector<CUser*>* out) {
    if(!party || !leader || party->getManager()!=leader ||
       party->get_state()!=1 || party->get_member_count()<1 || party->get_member_count()>4)
        return false;
    out->clear();out->push_back(leader);bool found_leader=false;
    for(int seat=0;seat<4;++seat) {
        CUser* u=party->get_user(seat);if(!u)continue;
        if(party->checkValidUser(seat)!=1 || u->GetParty()!=party || !Ready(u))return false;
        if(u==leader){if(found_leader)return false;found_leader=true;}
        else {if(In(*out,u))return false;out->push_back(u);}
    }
    return found_leader && out->size()==static_cast<size_t>(party->get_member_count());
}
bool ContainsIdentity(const std::vector<CUser*>& users,const RaidUserIdentity& id) {
    for(size_t i=0;i<users.size();++i)if(Identity(users[i])==id)return true;
    return false;
}
}

struct RaidPartyMembershipSync::State {
    struct Fence {
        CUser* user;int uid;RaidUserIdentity identity;
        explicit Fence(CUser* u):user(u),uid(u->GetUID()),identity(Identity(u)){}
    };
    State():operation(0),prepared(false),done(false),old_party(0),departing(0),leader(0),group(0){}
    int operation;bool prepared,done;
    CParty* old_party;CUser* departing;CUser* leader;uint16_t group;
    RaidRuntimeSnapshot before,after;
    RaidTransition transition;
    std::vector<CUser*> expected;
    std::vector<Fence> fences;
    PacketGuard topology_packet,waiting_packet;
};

namespace {
bool Current(const RaidPartyMembershipSync::State& s) {
    GameWorld* world=G_GameWorld();if(!world)return false;
    for(size_t i=0;i<s.fences.size();++i) {
        const RaidPartyMembershipSync::State::Fence& f=s.fences[i];
        CUser* u=world->find_user_from_world_byaccid(f.identity.account_id);
        if(u!=f.user || u->GetUID()!=f.uid || u->get_state()!=3 || !(Identity(u)==f.identity) ||
           GetRaidManager().GetActiveRaidId(f.identity)!=s.before.raid_id)return false;
    }
    return true;
}
bool BuildNotifications(RaidPartyMembershipSync::State& s) {
    RaidTopologySnapshot topology;topology.raid_id=s.after.raid_id;
    topology.raid_name_cp936=s.after.raid_name_cp936;
    topology.raid_state=s.after.state==RAID_LIFECYCLE_STARTED?2:0;
    std::vector<RaidWaitingMember> waiting;
    for(size_t i=0;i<s.after.members.size();++i) {
        const RaidMember& member=s.after.members[i];RaidTopologyMember row;
        row.user_id=member.user_id;row.character_id=member.identity.character_id;
        row.character_name_cp936=member.character_name_cp936;row.job=member.job;
        row.grow_type=member.grow_type;row.party_group=member.party_group;
        topology.members.push_back(row);if(member.identity==s.after.leader)topology.leader=row;
        RaidWaitingMember w;w.user_id=member.user_id;w.party_group=member.party_group;waiting.push_back(w);
    }
    return s.topology_packet.get() && s.waiting_packet.get() &&
        BuildRaidModifyNotification(*s.topology_packet.get(),s.after.raid_id,
            RAID_TOPOLOGY_UPDATE_MEMBERS,&topology) &&
        BuildRaidWaitingListNotification(*s.waiting_packet.get(),waiting.empty()?0:&waiting[0],waiting.size());
}
bool Stage(RaidPartyMembershipSync::State& s,CUser* actor) {
    std::vector<RaidMember> rows;
    // First publish the actual target leader and its seat order. In particular
    // joining a squad must not promote the overall Raid leader to squad leader.
    for(size_t i=0;i<s.expected.size();++i) {
        const RaidMember* old=Find(s.before,s.expected[i]);if(!old)return false;
        RaidMember row=*old;row.party_group=s.group;rows.push_back(row);
        s.fences.push_back(RaidPartyMembershipSync::State::Fence(s.expected[i]));
    }
    for(size_t i=0;i<s.before.members.size();++i) {
        if(ContainsIdentity(s.expected,s.before.members[i].identity))continue;
        RaidMember row=s.before.members[i];
        if(s.departing && row.identity==Identity(s.departing))row.party_group=0;
        rows.push_back(row);
    }
    if(s.departing)s.fences.push_back(RaidPartyMembershipSync::State::Fence(s.departing));
    RaidCommandResult result;
    s.prepared=GetRaidManager().PreparePartyFormationSync(Identity(actor),rows,&s.transition,&result) &&
        GetRaidManager().ProjectPreparedPartyFormation(s.transition,&s.after) && BuildNotifications(s);
    return s.prepared;
}
void Publish(RaidPartyMembershipSync::State& s) {
    GameWorld* world=G_GameWorld();if(!world)return;
    world->ProcessAllUsers([&s](CUser* user){if(user)(void)user->Send(s.topology_packet);});
    for(size_t i=0;i<s.after.members.size();++i) {
        const RaidMember& m=s.after.members[i];
        CUser* u=world->find_user_from_world_byaccid(m.identity.account_id);
        if(u && Identity(u)==m.identity && static_cast<uint16_t>(u->GetUID())==m.user_id)
            (void)u->Send(s.waiting_packet);
    }
    LogManager::logFormat(1,"raid_party_membership_sync.cpp","PartySync",0,
        "[RAID_PARTY_SYNC] raid=%d operation=%d group=%u members=%u departed=%d",
        s.after.raid_id,s.operation,unsigned(s.group),unsigned(s.expected.size()),
        s.departing?s.departing->get_charac_no(-1):0);
}
}

RaidPartyMembershipSync::RaidPartyMembershipSync():state_(0){}
RaidPartyMembershipSync::~RaidPartyMembershipSync(){delete state_;}
bool RaidPartyMembershipSync::PrepareJoin(CUser* joining,CUser* leader) {
    delete state_;state_=0;
    if(!joining || !leader || joining==leader)return false;
    const int join_raid=GetRaidManager().GetActiveRaidId(Identity(joining));
    const int target_raid=GetRaidManager().GetActiveRaidId(Identity(leader));
    if(!join_raid && !target_raid)return true;
    if(join_raid<=0 || join_raid!=target_raid || !Ready(joining) || !Ready(leader) || joining->GetParty())return false;
    try {
        state_=new State();State& s=*state_;s.operation=kJoin;s.leader=leader;s.old_party=leader->GetParty();
        if(!GetRaidManager().GetSnapshot(Identity(leader),&s.before))return false;
        const RaidMember* captain=Find(s.before,leader);
        if(!captain || !Find(s.before,joining) || captain->party_group==0)return false;
        s.group=captain->party_group;
        if(s.old_party) {
            if(!ReadParty(s.old_party,leader,&s.expected) || s.expected.size()>=4)return false;
            // Native join fills the first vacant seat, not necessarily the
            // end after an old leader left a hole. Keep leader explicitly first.
            s.expected.clear();s.expected.push_back(leader);bool inserted=false;
            for(int seat=0;seat<4;++seat) {
                CUser* u=s.old_party->get_user(seat);
                if(!u && !inserted){s.expected.push_back(joining);inserted=true;}
                else if(u && u!=leader)s.expected.push_back(u);
            }
            if(!inserted)return false;
        } else {s.expected.push_back(leader);s.expected.push_back(joining);}
        return Stage(s,leader);
    }catch(...){return false;}
}
bool RaidPartyMembershipSync::PrepareLeave(CUser* leaving) {
    delete state_;state_=0;if(!leaving)return false;
    if(!GetRaidManager().GetActiveRaidId(Identity(leaving)))return true;
    if(!Ready(leaving) || !leaving->GetParty())return false;
    try {
        state_=new State();State& s=*state_;s.operation=kLeave;s.departing=leaving;s.old_party=leaving->GetParty();
        CUser* captain=s.old_party->getManager();std::vector<CUser*> old;
        if(!ReadParty(s.old_party,captain,&old) || !In(old,leaving) ||
           !GetRaidManager().GetSnapshot(Identity(leaving),&s.before))return false;
        const RaidMember* record=Find(s.before,captain);if(!record || !Find(s.before,leaving))return false;
        s.group=record->party_group;
        for(size_t i=0;i<old.size();++i)if(old[i]!=leaving)s.expected.push_back(old[i]);
        s.leader=s.expected.empty()?0:s.expected[0];
        return Stage(s,leaving);
    }catch(...){return false;}
}
bool RaidPartyMembershipSync::PrepareLeaderChange(CParty* party,CUser* next) {
    delete state_;state_=0;if(!party || !next || !party->getManager())return false;
    CUser* old=party->getManager();
    if(!GetRaidManager().GetActiveRaidId(Identity(old)))return true;
    try {
        state_=new State();State& s=*state_;s.operation=kLeader;s.old_party=party;s.leader=next;
        std::vector<CUser*> users;
        if(!ReadParty(party,old,&users) || !In(users,next) ||
           !GetRaidManager().GetSnapshot(Identity(old),&s.before))return false;
        const RaidMember* captain=Find(s.before,old);if(!captain)return false;s.group=captain->party_group;
        s.expected.push_back(next);
        for(int seat=0;seat<4;++seat){CUser* u=party->get_user(seat);if(u && u!=next)s.expected.push_back(u);}
        return Stage(s,old);
    }catch(...){return false;}
}
bool RaidPartyMembershipSync::Commit(CParty* party,CUser* leaving,int operation) {
    if(!state_)return true;
    State& s=*state_;
    if(!s.prepared || s.done || s.operation!=operation || !Current(s))return false;
    if(operation==kLeave) {
        if(leaving!=s.departing || leaving->GetParty()!=0)return false;
        // Never dereference the old party after a one-member leave: the pool
        // already owns it. Only remaining live members can supply a valid party.
        party=s.expected.empty()?0:s.expected[0]->GetParty();
    }
    if(!s.expected.empty()) {
        // The bounded verification deliberately allocates nothing at commit.
        if(!party || party->getManager()!=s.leader || party->get_member_count()!=int(s.expected.size()))return false;
        size_t count=0,ordered=1;
        for(int seat=0;seat<4;++seat) {
            CUser* u=party->get_user(seat);if(!u)continue;
            if(party->checkValidUser(seat)!=1 || u->GetParty()!=party || !In(s.expected,u))return false;
            if(u!=s.leader && (ordered>=s.expected.size() || s.expected[ordered++]!=u))return false;
            ++count;
        }
        if(count!=s.expected.size() || ordered!=s.expected.size())return false;
    }else if(party)return false;
    if(!GetRaidManager().Commit(s.transition)) {
        LogManager::logFormat(1,"raid_party_membership_sync.cpp","PartySync",0,
            "[RAID_PARTY_SYNC] commit_rejected raid=%d operation=%d",s.before.raid_id,operation);
        return false;
    }
    s.done=true;
    // Native leave/leader transfer can leave seat0 vacant or retain the old
    // leader there. Reuse the existing safe formation normalizer AFTER both
    // states agree; failure never rolls back a successfully committed action.
    try {
        Publish(s);
        if(s.leader && s.group && s.after.state==RAID_LIFECYCLE_STARTED &&
           !EnsureRaidPartyForEntry(s.leader))
            LogManager::logFormat(1,"raid_party_membership_sync.cpp","PartySync",0,
                "[RAID_PARTY_SYNC] normalize_deferred raid=%d group=%u",s.after.raid_id,unsigned(s.group));
    }catch(...) {
        // The physical operation AND Raid commit have succeeded. Returning
        // false now would tell the ordinary caller to undo only one side.
        LogManager::logFormat(1,"raid_party_membership_sync.cpp","PartySync",0,
            "[RAID_PARTY_SYNC] publish_deferred raid=%d group=%u",s.after.raid_id,unsigned(s.group));
    }
    return true;
}
bool RaidPartyMembershipSync::CommitJoin(CParty* party){return Commit(party,0,kJoin);}
bool RaidPartyMembershipSync::CommitLeave(CUser* leaving){return Commit(0,leaving,kLeave);}
bool RaidPartyMembershipSync::CommitLeaderChange(CParty* party){return Commit(party,0,kLeader);}
}  // namespace raid
