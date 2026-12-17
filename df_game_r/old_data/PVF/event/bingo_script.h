#ifndef OLDSRV_OLD_DATA_PVF_EVENT_BINGO_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_BINGO_SCRIPT_H_

#include <map>
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include <vector>


// DNF12 CN Event/BingoEvent.evt [control panel] row.
struct ControlPanelEntry {
    int32_t panel_index;
    int32_t reward_index;
    int32_t weight;
};

// DNF12 CN Event/BingoEvent.evt [bingo_reward] value.  The row's first
// integer remains the map key; the value owns the item/count pair explicitly.
struct BingoRewardEntry {
    int32_t item_id;
    int32_t item_count;
};

// IDA boundary: CDataManager embedded Bingo script table at +0xB568.
// Runtime BingoEvent/CBingo consumers remain 11_event_runtime-owned.
// IDA_EA: 0x83715B6, 0x837DDFC. DNF12 i386 size: 0x78.
class stBingoScript {
public:
    stBingoScript();
    ~stBingoScript();

    std::map<int, int> quiz_values;
    std::map<int, std::vector<int> > boards;
    std::map<int, std::pair<int, int> > rewards;
    std::vector<int> use_items;
    std::vector<ControlPanelEntry> control_panel_entries;
    std::map<int, BingoRewardEntry> bingo_rewards;
};

int ImportBingoScript(const char* filename, stBingoScript& script);

#if defined(__i386__)
static_assert(sizeof(ControlPanelEntry) == 0x0cu,
              "DNF12 Bingo control-panel row must own three dwords");
static_assert(sizeof(BingoRewardEntry) == 0x08u,
              "DNF12 Bingo reward value must own item and count");
static_assert(offsetof(stBingoScript, quiz_values) == 0x00u,
              "Bingo quiz map offset drift");
static_assert(offsetof(stBingoScript, boards) == 0x18u,
              "Bingo board map offset drift");
static_assert(offsetof(stBingoScript, rewards) == 0x30u,
              "Bingo line-reward map offset drift");
static_assert(offsetof(stBingoScript, use_items) == 0x48u,
              "Bingo use-item vector offset drift");
static_assert(offsetof(stBingoScript, control_panel_entries) == 0x54u,
              "DNF12 Bingo control-panel vector offset drift");
static_assert(offsetof(stBingoScript, bingo_rewards) == 0x60u,
              "DNF12 Bingo final-reward map offset drift");
static_assert(sizeof(stBingoScript) == 0x78u,
              "stBingoScript DNF12 i386 ABI size must stay 0x78");
#endif

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_BINGO_SCRIPT_H_
