#include "old_game/player/core/dimension_reset_ticket_runtime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <vector>

#include "common/manager/common_time_game_option_abi.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/cn_only_part3_wire.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/inventory/db_dimension_reset_ticket.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/stackable_action_runtime.h"

namespace dimension_reset_ticket {
namespace {

namespace db = dimension_reset_ticket_db;

struct Pending {
    CUser* owner;
    db::Request request;
    int release_error;
    Pending() : owner(0), request(), release_error(17) {}
};

std::map<int, Pending> pending;
struct UiState {
    CUser* owner;
    uint32_t unique_id, account_id, charac_no, game_day, used_mask;
    int server_group;
    uint32_t generation, load_generation;
    uint64_t load_token;
    UiState() : owner(0), unique_id(0), account_id(0), charac_no(0),
                game_day(0), used_mask(0), server_group(-1),
                generation(0), load_generation(0), load_token(0) {}
};
std::map<int, UiState> ui_states;
std::atomic<uint32_t> sequence(1u);
const uint32_t nonce = static_cast<uint32_t>(
    std::chrono::high_resolution_clock::now().time_since_epoch().count()) ^
    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&sequence));

uint64_t NewToken() {
    uint32_t next = sequence.fetch_add(1u);
    if (!next) next = sequence.fetch_add(1u);
    return (static_cast<uint64_t>(std::time(0)) << 32) |
           static_cast<uint64_t>(next * 0x9e3779b9u ^ nonce);
}

uint32_t CurrentGameDay() {
    tm game_date = {};
    if (!__GetCurrentDNFDate(game_date)) return 0;
    const int year = game_date.tm_year + 1900;
    if (year < 2000 || year > 2100 || game_date.tm_yday < 0 ||
        game_date.tm_yday > 365) return 0;
    return static_cast<uint32_t>(year * 1000 + game_date.tm_yday + 1);
}

bool Identity(CUser* user, const db::Request& request) {
    return user && user->GetUID() == request.user_idx &&
           user->get_unique_id() > 0 &&
           static_cast<uint32_t>(user->get_unique_id()) == request.unique_id &&
           static_cast<uint32_t>(user->get_acc_id()) == request.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) == request.charac_no &&
           user->GetServerGroup() == request.server_group;
}

UiState& BindUiState(CUser* user, const db::Request& request) {
    UiState& state = ui_states[request.user_idx];
    if (state.owner != user || state.unique_id != request.unique_id ||
        state.account_id != request.account_id ||
        state.charac_no != request.charac_no ||
        state.server_group != request.server_group ||
        state.game_day != request.game_day) {
        state = UiState();
        state.owner = user;
        state.unique_id = request.unique_id;
        state.account_id = request.account_id;
        state.charac_no = request.charac_no;
        state.server_group = request.server_group;
        state.game_day = request.game_day;
    }
    return state;
}

void RememberUsed(CUser* user, const db::Request& request, bool used) {
    UiState& state = BindUiState(user, request);
    const uint32_t bit = request.item_id == db::kBasicItem ? 1u : 2u;
    if (used) state.used_mask |= bit;
    else state.used_mask &= ~bit;
    ++state.generation;
}

bool ExactPvfAction(CStackableItem* item) {
    if (!item || !db::IsVoucher(static_cast<uint32_t>(item->get_index())) ||
        !item->verifyStackableAction(static_cast<StackableAction::Type>(59)) ||
        item->total_usable_count() != 1 ||
        item->getUsableLevel() != 70) return false;
    const std::vector<int>& values = item->action_values();
    const int basic[] = {6, 62, 63, 64, 183, 184, 185};
    const int advanced[] = {6, 65, 66, 67, 180, 181, 182};
    const int* const expected = item->get_index() == db::kBasicItem
        ? basic : advanced;
    return values.size() == 7u &&
           std::equal(values.begin(), values.end(), expected);
}

int ValidateUse(CUser* user, int slot, uint8_t item_space,
                CStackableItem* item, int* maxima) {
    if (!user || !item || !maxima || item_space != 0u ||
        !user->getCurCharacR() || !user->getCurCharacInvenR() ||
        user->get_state() != 3 || user->CheckInTrade() ||
        user->isLocked4DataLoad() || !ExactPvfAction(item)) return 23;
    if (user->get_charac_level() < item->getUsableLevel()) return 14;
    if (slot < oldsrv::config::kMainInventoryQuickSlotFirst ||
        slot >= oldsrv::config::kMainInventoryItemCount) return 4;
    const Inven_Item source = user->getCurCharacInvenR()->GetInvenSlot(1, slot);
    if (source.getKey() != item->get_index() ||
        source.item_category_ != 2 || source.get_add_info() < 1) return 23;
    if (!user->verifyStackableItemProcess(
            static_cast<StackableAction::Type>(59), item)) return 23;
    if (user->CheckCoolTimeItem(item->get_index())) return 19;
    const int inventory_result =
        user->getCurCharacInvenR()->try_use_item(slot, 1, item_space);
    if (inventory_result != 0) return inventory_result;

    StackableAction::input_param action = {};
    action.user = user;
    action.stackable_item = item;
    const int action_result = GlobalData::g_Actions->check(59, action);
    if (action_result != 0) return action_result;

    // The six PVF IDs are exactly three ordinary/tutorial pairs.  The
    // resolver above validates every dungeon and requires all three quotas
    // to have been spent.  Snapshot the resulting maxima before consumption
    // so there is no fallible action after one inventory unit is removed.
    CDataManager* const data = G_CDataManager();
    const int first = item->get_index() == db::kBasicItem ? 0 : 3;
    for (int offset = 0; offset < 3; ++offset) {
        const int maximum = data->get_dimensionInout(first + offset);
        if (maximum <= 0 || maximum > 127 ||
            user->getDemensionInoutValue(
                static_cast<char>(first + offset)) >= maximum) return 19;
        maxima[offset] = maximum;
    }
    return 0;
}

bool SendReply(CUser* user, const db::Request& request, int error) {
    if (!user) return false;
    const bool success = error == 0;
    uint8_t wire_error = 0u;
    if (!success &&
        !cn_only_part3_wire::MapPositiveCommandError(error, wire_error))
        return false;
    PacketGuard packet;
    if (packet.put_header(1, ENUM_CMDPACKET_USE_STACKABLE_ACTION) != 1 ||
        !cn_only_part3_wire::PutStackableActionResult(
            packet, success, wire_error,
            static_cast<int16_t>(request.source_slot),
            request.item_space, 59u) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    return user->Send(packet) != 0;
}

void PublishQuotaSnapshot(CUser* user) {
    // Mode 1 contains private self state, including all six Otherverse
    // counters.  Never broadcast it to area peers.
    PacketGuard packet;
    if (packet.put_header(0, ENUM_NOTIPACKET_USERINFO) == 1 &&
        packet.put_byte(1) == 1 &&
        user->make_basic_info(packet, 1) == 1 &&
        packet.finalize(true) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        (void)user->Send(packet);
    }
}

void Trace(const char* stage, const db::Request& request, int code) {
    LogManager::logFormat(1, __FILE__, "DimensionResetTicket", __LINE__,
                          "[DIM_RESET] stage=%s char=%u item=%u group=%d "
                          "day=%u phase=%u token=%llu result=%d",
                          stage, request.charac_no, request.item_id,
                          request.server_group, request.game_day,
                          request.operation,
                          static_cast<unsigned long long>(request.token), code);
}

bool QueueFollowup(Pending& entry, db::Operation operation) {
    db::Request request = entry.request;
    request.operation = operation;
    if (!db::Queue(request)) {
        Trace("queue-followup-failed", request, 17);
        return false;
    }
    entry.request.operation = operation;
    return true;
}

}  // namespace

int Begin(CUser* user, int slot, uint8_t item_space,
          CStackableItem* item) {
    int maxima[3] = {};
    const int validation = ValidateUse(user, slot, item_space, item, maxima);
    if (validation != 0) return validation;
    const int group = user->GetServerGroup();
    const uint32_t day = CurrentGameDay();
    if (group < 0 || group >= 18 || !day || user->GetUID() < 0 ||
        user->get_unique_id() <= 0 || user->get_acc_id() <= 0 ||
        user->getCurCharacNo() <= 0) return 17;
    std::map<int, Pending>::iterator old = pending.find(user->GetUID());
    if (old != pending.end()) {
        if (Identity(user, old->second.request) &&
            old->second.owner == user) return 17;
        // A recycled UID cannot adopt an old claim.  Any already committed
        // DB reservation stays fail-closed until explicit operator review.
        pending.erase(old);
    }

    db::Request request = {};
    request.magic = db::kMagic;
    request.version = db::kVersion;
    request.operation = db::kClaim;
    request.token = NewToken();
    request.user_idx = user->GetUID();
    request.server_group = group;
    request.account_id = static_cast<uint32_t>(user->get_acc_id());
    request.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    request.unique_id = static_cast<uint32_t>(user->get_unique_id());
    request.item_id = static_cast<uint32_t>(item->get_index());
    request.game_day = day;
    request.source_slot = slot;
    request.item_space = item_space;
    if (!db::ValidRequest(request)) return 17;

    Pending entry;
    entry.owner = user;
    entry.request = request;
    pending.insert(std::make_pair(user->GetUID(), entry));
    if (!db::Queue(request)) {
        pending.erase(user->GetUID());
        Trace("claim-queue-failed", request, 17);
        return 17;
    }
    Trace("claim-queued", request, 0);
    return 0;
}

bool LoadState(CUser* user) {
    if (!user || user->GetUID() < 0 || user->get_unique_id() <= 0 ||
        user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0 ||
        user->isLocked4DataLoad()) return false;
    db::Request request = {};
    request.magic = db::kMagic;
    request.version = db::kVersion;
    request.operation = db::kLoad;
    request.token = NewToken();
    request.user_idx = user->GetUID();
    request.server_group = user->GetServerGroup();
    request.account_id = static_cast<uint32_t>(user->get_acc_id());
    request.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    request.unique_id = static_cast<uint32_t>(user->get_unique_id());
    request.game_day = CurrentGameDay();
    request.source_slot = -1;
    if (!db::ValidRequest(request)) return false;
    UiState& state = BindUiState(user, request);
    state.load_token = request.token;
    state.load_generation = state.generation;
    if (db::Queue(request)) return true;
    state.load_token = 0;
    Trace("load-queue-failed", request, 17);
    return false;
}

void OnDatabaseResult(CUser* user, const db::Result& result) {
    if (!db::ValidResult(result)) return;
    const db::Request& request = result.request;
    if (request.operation == db::kLoad) {
        if (result.code != db::kSuccess) {
            Trace("load-failed", request, result.code);
            return;
        }
        if (!Identity(user, request) ||
            CurrentGameDay() != request.game_day ||
            user->isLocked4DataLoad()) return;
        std::map<int, UiState>::iterator tracked =
            ui_states.find(request.user_idx);
        if (tracked == ui_states.end() || tracked->second.owner != user ||
            tracked->second.load_token != request.token ||
            tracked->second.load_generation != tracked->second.generation ||
            tracked->second.game_day != request.game_day) return;
        const uint32_t mask = result.used_mask | tracked->second.used_mask;
        tracked->second.load_token = 0;
        tracked->second.used_mask = mask;
        user->SendLimitItemUsageNotiInfo(db::kBasicItem, 1,
                                          (mask & 1u) ? 1 : 0);
        user->SendLimitItemUsageNotiInfo(db::kAdvancedItem, 1,
                                          (mask & 2u) ? 1 : 0);
        return;
    }

    std::map<int, Pending>::iterator found = pending.find(request.user_idx);
    if (found == pending.end() ||
        found->second.request.token != request.token ||
        found->second.request.operation != request.operation) {
        // A duplicate claim ACK may arrive after consumption while its
        // finalize is still queued.  Releasing that reservation would grant
        // a second daily use.  Unknown/old ACKs therefore remain fail-closed.
        Trace("unmatched-ack", request, result.code);
        return;
    }
    Pending& entry = found->second;
    const bool live = user == entry.owner && Identity(user, request);
    if (request.operation == db::kRelease) {
        Trace(result.code == db::kSuccess ? "released" : "release-failed",
              request, result.code);
        if (live) {
            if (CurrentGameDay() == request.game_day) {
                RememberUsed(user, request, result.code != db::kSuccess);
                user->SendLimitItemUsageNotiInfo(
                    request.item_id, 1,
                    result.code == db::kSuccess ? 0 : 1);
            }
            (void)SendReply(user, request, entry.release_error);
        }
        pending.erase(found);
        return;
    }
    if (request.operation == db::kFinalize) {
        Trace(result.code == db::kSuccess ? "finalized" : "finalize-failed",
              request, result.code);
        pending.erase(found);
        return;
    }
    if (request.operation != db::kClaim) return;
    if (result.code != db::kSuccess) {
        Trace("claim-denied", request, result.code);
        if (live) {
            if (result.code == db::kDailyUsed &&
                CurrentGameDay() == request.game_day) {
                RememberUsed(user, request, true);
                user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
            }
            (void)SendReply(user, request,
                result.code == db::kDailyUsed ? 19 : 17);
        }
        pending.erase(found);
        return;
    }
    if (!live || CurrentGameDay() != request.game_day) {
        entry.release_error = 17;
        if (!QueueFollowup(entry, db::kRelease)) pending.erase(found);
        return;
    }

    CItem* const candidate = G_CDataManager()->find_item(request.item_id);
    CStackableItem* const item = candidate && candidate->is_stackable()
        ? static_cast<CStackableItem*>(candidate) : 0;
    int maxima[3] = {};
    const int validation = ValidateUse(user, request.source_slot,
                                       request.item_space, item, maxima);
    if (validation != 0) {
        entry.release_error = validation;
        if (!QueueFollowup(entry, db::kRelease)) {
            RememberUsed(user, request, true);
            user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
            (void)SendReply(user, request, validation);
            pending.erase(found);
        }
        return;
    }
    // SaveInventory owns the exact set of live inventory fences and channel
    // rules.  Queueing the unchanged pre-image first is an intentional
    // readiness check; both this frame and the post-image use DB_Q FIFO.
    if (user->SaveInventory() != 1) {
        entry.release_error = 17;
        if (!QueueFollowup(entry, db::kRelease)) {
            RememberUsed(user, request, true);
            user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
            (void)SendReply(user, request, 17);
            pending.erase(found);
        }
        return;
    }
    const Inven_Item before_use =
        user->getCurCharacInvenR()->GetInvenSlot(1, request.source_slot);
    const int consume = user->getCurCharacInvenW()->use_item(
        request.source_slot, 1, request.item_space);
    if (consume != 0) {
        entry.release_error = consume;
        if (!QueueFollowup(entry, db::kRelease)) {
            RememberUsed(user, request, true);
            user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
            (void)SendReply(user, request, consume);
            pending.erase(found);
        }
        return;
    }
    const Inven_Item after_use =
        user->getCurCharacInvenR()->GetInvenSlot(1, request.source_slot);

    user->enableSaveInven();
    if (user->SaveInventory() != 1) {
        // SaveInventory returns zero before queuing task35.  The exact
        // pre-image was queued above.  Restore only when this slot still has
        // our just-consumed post-image; never overwrite an unrelated item.
        const Inven_Item now =
            user->getCurCharacInvenR()->GetInvenSlot(1, request.source_slot);
        bool rolled_back = false;
        if (std::memcmp(&now, &after_use, sizeof(now)) == 0 &&
            user->getCurCharacInvenW()->update_item(
                static_cast<INVEN_TYPE>(1), request.source_slot,
                before_use) == 1) {
            const Inven_Item restored =
                user->getCurCharacInvenR()->GetInvenSlot(
                    1, request.source_slot);
            rolled_back =
                std::memcmp(&restored, &before_use, sizeof(restored)) == 0;
        }
        if (rolled_back) {
            Trace("inventory-save-rolled-back", request, 17);
            user->SendUpdateItemList(
                static_cast<CUser::eSendTarget>(1),
                static_cast<ENUM_ITEMSPACE>(0), request.source_slot);
            entry.release_error = 17;
            if (QueueFollowup(entry, db::kRelease)) return;
        } else {
            Trace("inventory-save-uncertain", request, 17);
        }
        // Unknown/failed rollback or release queue failure remains reserved.
        RememberUsed(user, request, true);
        user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
        (void)SendReply(user, request, 17);
        pending.erase(found);
        return;
    }

    const int first = request.item_id == db::kBasicItem ? 0 : 3;
    for (int offset = 0; offset < 3; ++offset) {
        user->setDemensionInoutValue(static_cast<char>(first + offset),
                                     static_cast<char>(maxima[offset]));
    }
    user->UpdateDimensionInout();
    user->_processContinuousItem(request.item_id, item);
    // The one-per-day reservation remains blocking even if this follow-up
    // queue fails; never release a claim after consumption has succeeded.
    if (!QueueFollowup(entry, db::kFinalize)) pending.erase(found);
    RememberUsed(user, request, true);
    (void)SendReply(user, request, 0);
    PublishQuotaSnapshot(user);
    user->SendLimitItemUsageNotiInfo(request.item_id, 1, 1);
    Trace("consumed-and-reset", request, 0);
}

}  // namespace dimension_reset_ticket
