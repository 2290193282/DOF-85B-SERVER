#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PARTY_MEMBERSHIP_SYNC_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PARTY_MEMBERSHIP_SYNC_H_
class CParty;
class CUser;
namespace raid {
// Only explicit native party commands use this scope. Never hook low-level
// leave_user: disconnect, dungeon return and formation rollback share it.
class RaidPartyMembershipSync {
public:
    struct State;
    RaidPartyMembershipSync();
    ~RaidPartyMembershipSync();
    bool PrepareJoin(CUser* joining, CUser* actual_leader);
    bool CommitJoin(CParty* party);
    bool PrepareLeave(CUser* leaving);
    bool CommitLeave(CUser* leaving);
    bool PrepareLeaderChange(CParty* party, CUser* next_leader);
    bool CommitLeaderChange(CParty* party);
private:
    State* state_;
    bool Commit(CParty* party, CUser* leaving, int operation);
    RaidPartyMembershipSync(const RaidPartyMembershipSync&);
    RaidPartyMembershipSync& operator=(const RaidPartyMembershipSync&);
};
}  // namespace raid
#endif
