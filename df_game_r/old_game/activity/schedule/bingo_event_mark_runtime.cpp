#include "old_game/activity/schedule/bingo_runtime.h"

#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x80C9FF6
// IDA_NAME: _ZN10BingoEvent12reqBingoMarkERN15StackableAction11input_paramE
// DEMANGLED: BingoEvent::reqBingoMark(StackableAction::input_param &)
int BingoEvent::reqBingoMark(StackableAction::input_param& param) {
    CUser* const user = param.user;
    CStackableItem* const item = param.stackable_item;
    if (!user || !item) {
        return 19;
    }

    BingoData* const data = user->getBingoData();
    if (data->line_count > 2) {
        return 7;
    }

    const std::vector<int>& action_values = item->action_values();
    if (action_values.empty()) {
        return 23;
    }
    const int center_value = action_values[0];
    if (center_value <= 0 || center_value > 50) {
        return 23;
    }

    const int random_value = bingo_->getBingoRandomVaule(center_value);
    if (random_value == 0) {
        return 19;
    }

    const BingoData old_data = *data;
    const int line_count = bingo_->calNewValue(*data, random_value);
    if (!data->boardEquals(old_data)) {
        data->reward_state = 1;
        int added_lines = line_count - data->line_count;
        if (added_lines > 0) {
            if (added_lines > 3) {
                added_lines = 3;
            }
            data->line_count = static_cast<uint8_t>(line_count);
            for (int count = 0; count < added_lines; ++count) {
                sendOneMatchLineReward(*user);
            }
        }
    }

    // DNF12 retains Bingo enum names but registers no Bingo client command
    // or notification handlers.  Persist the complete 81-bit state; never
    // project it back onto the retired 32-bit NOTI payload.
    return 0;
}
