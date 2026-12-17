#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_H_

#include <stdint.h>
#include <stddef.h>

#include <map>
#include <string>
#include <vector>

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {

// Server-owned lifecycle for one immutable RaidDefinition instance.  The
// numeric values are not claimed to be client wire states.
enum RaidPhaseLifecycle {
    RAID_PHASE_CREATED = 0,
    RAID_PHASE_RUNNING = 1,
    RAID_PHASE_BREAK = 2,
    RAID_PHASE_CLEARED = 3,
    RAID_PHASE_TIMED_OUT = 4,
};

enum RaidPhaseEventResult {
    RAID_PHASE_EVENT_APPLIED = 0,
    RAID_PHASE_EVENT_REJECTED = 1,
    RAID_PHASE_EVENT_UNSUPPORTED = 2,
};

struct RaidDungeonRuntimeSnapshot {
    RaidDungeonRuntimeSnapshot();

    int32_t dungeon_index;
    int32_t phase_index;
    std::string state;
    std::string hp_symbol;
    // Completed clears, not remaining HP. The PVF dungeon hp_value is the
    // required maximum; the client draws its gauge from (completed, maximum).
    int32_t hp_value;
    int32_t party_max;
};

struct RaidSymbolRuntimeSnapshot {
    RaidSymbolRuntimeSnapshot();

    std::string symbol;
    int32_t value;
    // Wire id resolved through the definition's PVF symbol table; zero when
    // the symbol is absent from the table (notification builders reject it).
    int32_t symbol_id;
};

struct RaidTimerRuntimeSnapshot {
    RaidTimerRuntimeSnapshot();

    int32_t timer_type;
    int32_t dungeon_index;
    uint64_t deadline_seconds;
};

struct RaidReservedDungeonStateSnapshot {
    RaidReservedDungeonStateSnapshot();

    int32_t dungeon_index;
    std::string state;
    uint64_t deadline_seconds;
};

struct RaidPhaseRuntimeSnapshot {
    RaidPhaseRuntimeSnapshot();

    int32_t raid_id;
    int32_t raid_config_index;
    RaidPhaseLifecycle lifecycle;
    int32_t phase_index;
    uint32_t phase_sequence;
    uint64_t instance_revision;
    uint64_t current_time_seconds;
    uint64_t phase_deadline_seconds;
    uint64_t break_deadline_seconds;
    std::vector<RaidDungeonRuntimeSnapshot> dungeons;
    std::vector<RaidSymbolRuntimeSnapshot> symbols;
    std::vector<RaidTimerRuntimeSnapshot> timers;
    std::vector<RaidReservedDungeonStateSnapshot> reserved_states;

    void Swap(RaidPhaseRuntimeSnapshot* other);
};

// Pure, packet-independent interpreter for the operation grammar contained in
// the target Anton.etc.  Initialize() owns a complete RaidDefinition copy;
// all public mutations stage a full runtime copy and publish only on success.
class RaidPhaseRuntime {
public:
    RaidPhaseRuntime();

    bool Initialize(int32_t raid_id, const RaidDefinition& definition);
    bool Start(uint64_t now_seconds);
    // Explicit next-phase start during the PVF break window. The deadline is
    // exclusive; expiration is a raid timeout, never an automatic start.
    bool StartNextPhase(uint64_t now_seconds);
    // Settlement owns this internal pause. The 600-second PVF rest window
    // starts when durable rewards/visual settlement complete, not while the
    // DB is still processing them. Never exposed as a client command.
    bool ResetBreakDeadline(uint64_t now_seconds);
    bool AdvanceTo(uint64_t now_seconds);

    // This is the phase/state eligibility boundary only.  Party identity and
    // occupancy remain owned by the authoritative dungeon-admission service.
    RaidPhaseEventResult OnDungeonEnter(int32_t dungeon_index);
    RaidPhaseEventResult OnDungeonClear(int32_t dungeon_index);
    // EnergyCut PVF: five small devices x100 + large device 2000, /10000.
    // Small credits are reported once per run/room by the battlefield owner.
    RaidPhaseEventResult OnEnergyDeviceDestroyed();
    RaidPhaseEventResult OnEnergyDungeonClear(int32_t credited_small_devices);
    // The current Anton grammar has no independent dungeon-failure trigger.
    // This explicit entry therefore reports UNSUPPORTED without mutation.
    RaidPhaseEventResult OnDungeonFailure(int32_t dungeon_index);
    RaidPhaseEventResult OnDungeonHitPoint(int32_t dungeon_index,
                                           int32_t hit_point);

    bool GetSnapshot(RaidPhaseRuntimeSnapshot* snapshot) const;
    const RaidDefinition& definition() const;
    int32_t raid_id() const;
    uint64_t instance_revision() const;
    RaidPhaseLifecycle lifecycle() const;

    void Swap(RaidPhaseRuntime* other);

private:
    struct DungeonState {
        DungeonState();

        int32_t phase_index;
        std::string initial_state;
        std::string state;
        std::string hp_symbol;
        int32_t hp_value;
        int32_t party_max;
    };

    struct TimerKey {
        TimerKey();
        TimerKey(int32_t timer_type_value, int32_t dungeon_index_value);

        bool operator<(const TimerKey& other) const;

        int32_t timer_type;
        int32_t dungeon_index;
    };

    struct ReservedDungeonState {
        ReservedDungeonState();

        std::string state;
        uint64_t deadline_seconds;
    };

    enum RuntimeEventKind {
        RUNTIME_EVENT_EVALUATE = 0,
        RUNTIME_EVENT_DUNGEON_STATE_CHANGED,
        RUNTIME_EVENT_SYMBOL_CHANGED,
        RUNTIME_EVENT_TIMER_ENDED,
    };

    struct RuntimeEvent {
        RuntimeEvent();

        RuntimeEventKind kind;
        int32_t dungeon_index;
        int32_t timer_type;
        std::string symbol;
        uint64_t event_time_seconds;
    };

    typedef std::map<int32_t, DungeonState> DungeonStateMap;
    typedef std::map<std::string, int32_t> SymbolMap;
    typedef std::map<TimerKey, uint64_t> TimerMap;
    typedef std::map<int32_t, ReservedDungeonState> ReservedStateMap;

    bool InitializeOwnedDefinition(RaidDefinition* owned_definition);
    bool ValidateRuntimeGrammar(const RaidDefinition& definition) const;
    bool ValidateTriggerBlock(const std::vector<RaidOperation>& operations,
                              size_t begin,
                              size_t end,
                              const SymbolMap& symbols) const;
    bool ValidateBehaviorBlock(const std::vector<RaidOperation>& operations,
                               size_t begin,
                               size_t end,
                               const SymbolMap& symbols,
                               const DungeonStateMap& dungeons) const;
    bool ValidatePhaseDungeonReferences(const RaidPhase& phase,
                                        int32_t phase_index) const;

    bool StartInPlace(uint64_t now_seconds);
    bool AdvanceInPlace(uint64_t now_seconds);
    RaidPhaseEventResult OnDungeonClearInPlace(int32_t dungeon_index);
    RaidPhaseEventResult OnDungeonHitPointInPlace(int32_t dungeon_index,
                                                  int32_t hit_point);

    bool ProcessEvents(std::vector<RuntimeEvent>* events);
    bool EvaluateEvent(const RuntimeEvent& event,
                       std::vector<RuntimeEvent>* events,
                       size_t* operation_budget);
    bool MatchTriggerBlock(const std::vector<RaidOperation>& operations,
                           size_t begin,
                           size_t end,
                           const RuntimeEvent& event) const;
    bool ExecuteBehaviorBlock(const std::vector<RaidOperation>& operations,
                              size_t begin,
                              size_t end,
                              const RuntimeEvent& event,
                              std::vector<RuntimeEvent>* events,
                              size_t* operation_budget);

    bool SetDungeonState(int32_t dungeon_index,
                         const std::string& state,
                         uint64_t event_time_seconds,
                         std::vector<RuntimeEvent>* events);
    bool SetSymbol(const std::string& symbol,
                   int32_t value,
                   uint64_t event_time_seconds,
                   std::vector<RuntimeEvent>* events);
    bool ClearCurrentPhase(uint64_t event_time_seconds);
    bool BeginPhase(int32_t phase_index, uint64_t event_time_seconds);
    bool IsCurrentPhaseDungeon(int32_t dungeon_index) const;
    int32_t RequiredDungeonClears(int32_t dungeon_index) const;
    void BumpRevision();

    static bool ParseInt32(const std::string& text, int32_t* value);
    static bool IsDungeonState(const std::string& state);
    static bool CheckedAddSeconds(uint64_t base,
                                  int32_t seconds,
                                  uint64_t* result);
    static bool FindBlockRange(const std::vector<RaidOperation>& operations,
                               size_t begin,
                               size_t* end);
    static void InitializeDefinitionScalars(RaidDefinition* definition);
    static void PublishDefinition(RaidDefinition* destination,
                                  RaidDefinition* staged);
    static void SwapDefinition(RaidDefinition* left,
                               RaidDefinition* right);

    RaidDefinition definition_;
    int32_t raid_id_;
    RaidPhaseLifecycle lifecycle_;
    int32_t phase_index_;
    uint32_t phase_sequence_;
    uint64_t instance_revision_;
    uint64_t current_time_seconds_;
    uint64_t phase_deadline_seconds_;
    uint64_t break_deadline_seconds_;
    DungeonStateMap dungeons_;
    SymbolMap symbols_;
    TimerMap timers_;
    ReservedStateMap reserved_states_;
};

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_H_
