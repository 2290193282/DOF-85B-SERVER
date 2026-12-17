#ifndef OLDSRV_GLOBAL_LEVEL_REWARD_SCRIPT_ABI_H_
#define OLDSRV_GLOBAL_LEVEL_REWARD_SCRIPT_ABI_H_


// Declaration-only A/public bridge for B/C-owned reward script values embedded
// in CDataManager. B owns the importers; C/11 owns shared event value bodies.
struct stLevelUpRewardItemScript;
struct stGrowthCapsuleScript;
struct stReturnUserRewardScript;
struct stNewAccountLevelUpToJobScript;

// IDA_EA: 0x8371194 / 0x8371530
// Old offset +0x50AC; cumulative DNF12 offset +0x50F0.
// IDA_EA: 0x837114A
// Old offset +0x50C4; cumulative DNF12 offset +0x5108.
// IDA_EA: 0x8371544 / 0x837DDE6
// Old offset +0xB548; cumulative DNF12 offset +0xB59C.
// IDA_EA: 0x837DED8 / 0x837DF44
// Old offset +0xB5E0; cumulative DNF12 offset +0xB658.

#endif  // OLDSRV_GLOBAL_LEVEL_REWARD_SCRIPT_ABI_H_
