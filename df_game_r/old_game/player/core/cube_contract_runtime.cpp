#include "old_game/player/core/cube_contract_runtime.h"

#include <cstring>
#include <map>

#include "common/config.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/contract_of_cube_notification_protocol.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"
#include "old_data/PVF/common/dnf_lex.h"
#include "old_data/PVF/common/rdar_script.h"

#include <string>
#include <vector>

namespace cube_contract {
namespace {

// Fallback matches the currently packed Script.pvf's premiumserviceeffect.etc
// type 97 [add selectAble equipment list].  LoadCatalog() replaces it with
// the parsed PVF order at startup.  The CN12 client contract window prepends
// a "none" slot to that list (client sub_C412D0 sends the zero-based window
// index as the wire type), so wire type T selects entry T-1 here.
const int kFallbackMaterials[] = {3033, 3034, 3035, 3036, 3037, 3262};

std::vector<int>& Materials() {
    static std::vector<int> materials(
        kFallbackMaterials,
        kFallbackMaterials +
            sizeof(kFallbackMaterials) / sizeof(kFallbackMaterials[0]));
    return materials;
}

class ScriptUnloadGuard {
public:
    ScriptUnloadGuard() {}
    ~ScriptUnloadGuard() { unloadRDARScriptFile(); }
private:
    ScriptUnloadGuard(const ScriptUnloadGuard&);
    ScriptUnloadGuard& operator=(const ScriptUnloadGuard&);
};

void LowerAscii(std::string* value) {
    for (size_t index = 0u; index < value->size(); ++index) {
        char& ch = (*value)[index];
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
}

bool ParseSelectableMaterials(std::vector<int>* output) {
    if (!output || !loadRDARScriptFile("", "etc/premiumserviceeffect.etc"))
        return false;
    ScriptUnloadGuard unload;
    struct Token {
        Token() : kind(0), integer(0), text() {}
        int kind;  // 0 = integer, 1 = [type], 2 = string
        int integer;
        std::string text;
    };
    std::vector<Token> tokens;
    for (;;) {
        int integer = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN scanned = ScanAll(&integer, &real, &text);
        if (scanned == DNF_TOK_EOF) break;
        if (scanned == DNF_TOK_ERROR) return false;
        Token token;
        if (scanned == DNF_TOK_DECIMAL || scanned == DNF_TOK_HEXADECIMAL) {
            token.kind = 0;
            token.integer = integer;
        } else if (scanned == DNF_TOK_TYPE || scanned == DNF_TOK_STRING) {
            token.kind = scanned == DNF_TOK_TYPE ? 1 : 2;
            token.text = text;
            LowerAscii(&token.text);
        } else {
            continue;
        }
        tokens.push_back(token);
    }
    for (size_t index = 0u; index < tokens.size(); ++index) {
        if (tokens[index].kind != 1 || tokens[index].text != "[type]" ||
            index + 1u >= tokens.size() || tokens[index + 1u].kind != 0 ||
            tokens[index + 1u].integer != kPremiumType) continue;
        size_t cursor = index + 2u;
        while (cursor < tokens.size() &&
               !(tokens[cursor].kind == 1 &&
                 (tokens[cursor].text == "[add selectable equipment list]" ||
                  tokens[cursor].text == "[/premium service]"))) {
            ++cursor;
        }
        if (cursor >= tokens.size() ||
            tokens[cursor].text != "[add selectable equipment list]")
            return false;
        ++cursor;
        std::vector<int> materials;
        int pending = -1;
        for (; cursor < tokens.size() && tokens[cursor].kind == 0;
             ++cursor) {
            if (pending < 0) {
                pending = tokens[cursor].integer;
            } else {
                if (pending <= 0 || tokens[cursor].integer <= 0)
                    return false;
                materials.push_back(pending);
                pending = -1;
            }
        }
        if (pending >= 0 || materials.empty() || cursor >= tokens.size() ||
            tokens[cursor].text != "[/add selectable equipment list]")
            return false;
        for (size_t first = 0u; first < materials.size(); ++first) {
            for (size_t second = first + 1u; second < materials.size();
                 ++second) {
                if (materials[first] == materials[second]) return false;
            }
        }
        output->swap(materials);
        return true;
    }
    return false;
}

struct Session {
    CUser* owner;
    int uid, unique_id, account_id, charac_no, server_group;
    uint64_t run_token;
    uint32_t next_due, generation;
    uint8_t selected_type;
    bool ready, timer_armed, suppressed, was_dead;
    Session() : owner(0), uid(-1), unique_id(0), account_id(0),
                charac_no(0), server_group(-1), run_token(0), next_due(0),
                generation(0), selected_type(0xffu), ready(false), timer_armed(false),
                suppressed(false), was_dead(false) {}
};

std::map<int, Session> sessions;

uint32_t NowMs() {
    return static_cast<uint32_t>(GlobalData::s_systemTime_.getCurTickCount());
}

bool IsDue(uint32_t now, uint32_t due) {
    return static_cast<int32_t>(now - due) >= 0;
}

bool Identity(CUser* user, const Session& state) {
    return user && state.owner == user && user->GetUID() == state.uid &&
           user->get_unique_id() == state.unique_id &&
           user->get_acc_id() == state.account_id &&
           user->getCurCharacNo() == state.charac_no &&
           user->GetServerGroup() == state.server_group;
}

bool Selected(CUser* user, uint8_t* type) {
    if (!user || !user->getCurCharacR() || !type ||
        !user->isAffectedPremium(
            static_cast<ENUM_PREMIUM_TYPE>(kPremiumType))) return false;
    uint8_t enabled = 0, selected_type = 0;
    if (user->getContractOfCubePremiumInfo(enabled, selected_type) != 1 ||
        enabled != 1u || MaterialForWireType(selected_type) == 0)
        return false;
    *type = selected_type;
    return true;
}

Session& Bind(CUser* user) {
    Session& state = sessions[user->GetUID()];
    if (!Identity(user, state)) {
        state = Session();
        state.owner = user;
        state.uid = user->GetUID();
        state.unique_id = user->get_unique_id();
        state.account_id = user->get_acc_id();
        state.charac_no = user->getCurCharacNo();
        state.server_group = user->GetServerGroup();
    }
    return state;
}

void Trace(const char* stage, const Session& state, int item_id,
           int value) {
    LogManager::logFormat(1, __FILE__, "CubeContract", __LINE__,
                          "[CUBE_CONTRACT] stage=%s char=%d item=%d "
                          "run=%llu type=%u value=%d",
                          stage, state.charac_no, item_id,
                          static_cast<unsigned long long>(state.run_token),
                          state.selected_type, value);
}

bool NotifySelected(CUser* user, uint8_t enabled, uint8_t type) {
    PacketGuard packet;
    return contract_of_cube_protocol::BuildContractOfCubeInfoNotification(
               packet, enabled, type) && user->Send(packet) != 0;
}

void Suppress(CUser* user, Session& state, const char* reason) {
    if (state.suppressed) return;
    state.suppressed = true;
    (void)NotifySelected(user, 0u, state.selected_type);
    Trace(reason, state, MaterialForWireType(state.selected_type), 0);
}

bool Arm(CUser* user, Session& state) {
    if (!Identity(user, state) ||
        (!state.ready && !state.suppressed) || state.timer_armed ||
        !G_TimerQueue()) return false;
    // TimerQueue::InsertTimer returns 0 on successful enqueue.
    if (G_TimerQueue()->InsertTimer(
            0, state.uid, kTimerMessage, 1,
            static_cast<unsigned int>(state.unique_id),
            static_cast<int>(state.generation)) != 0) return false;
    state.timer_armed = true;
    return true;
}

int MaterialSlot(CUser* user, int item_id, Inven_Item* item) {
    if (!user || !item || !user->getCurCharacInvenR()) return -1;
    const int slot = user->getCurCharacInvenR()->GetInvenData(item_id, *item);
    return slot >= oldsrv::config::kMainInventoryQuickSlotFirst &&
           item->item_id_ == item_id && item->add_info_ >= 1
        ? slot : -1;
}

enum CombatState { kCombatReady, kCombatDead, kCombatFinished };

CombatState ResolveCombatState(CUser* user) {
    CParty* const party = user ? user->GetParty() : 0;
    if (!party || party->get_dungeon_clear_state() != 0 ||
        party->battle_field().IsClearDungeon() != 0) return kCombatFinished;
    for (int seat = 0; seat <= 3; ++seat) {
        if (party->checkValidUser(seat) == 1 &&
            party->get_user(seat) == user) {
            return party->battle_data().member_live(seat) == 1
                ? kCombatReady : kCombatDead;
        }
    }
    return kCombatFinished;
}

void Tick(CUser* user, Session& state, uint32_t now) {
    uint8_t type = 0;
    if (!Selected(user, &type) || type != state.selected_type) return;
    if (!state.suppressed && !IsDue(now, state.next_due)) return;
    const int material_id = MaterialForWireType(type);
    if (!material_id) return;
    Inven_Item material;
    const int slot = MaterialSlot(user, material_id, &material);
    if (slot < 0) {
        const bool already_suppressed = state.suppressed;
        Suppress(user, state, "material-empty");
        // No catch-up: a failed or absent effect never accumulates charges.
        if (!already_suppressed) state.next_due = now + kPeriodMs;
        return;
    }
    if (state.suppressed) {
        // Do not re-enable a client-side effect while the native inventory
        // snapshot owner still rejects writes (trade/raid/rental fences).
        if (user->SaveInventoryOnly() != 1) return;
        state.suppressed = false;
        (void)NotifySelected(user, 1u, type);
        state.next_due = now + kFirstDelayMs;
        return;
    }
    // SaveInventoryOnly owns all existing inventory transaction fences.
    // Queue an unchanged pre-image before deleting the crystal; both frames
    // enter the native DB_Q in causal order, without a new DB/socket worker.
    if (user->SaveInventoryOnly() != 1) {
        Suppress(user, state, "inventory-preflight-rejected");
        return;
    }
    const Inven_Item before =
        user->getCurCharacInvenR()->GetInvenSlot(1, slot);
    if (before.item_id_ != material_id || before.add_info_ < 1 ||
        user->delete_item(0, slot, material_id, 1,
                          static_cast<eItemDelReason>(3)) != 0) {
        Suppress(user, state, "consume-rejected");
        return;
    }
    const Inven_Item after =
        user->getCurCharacInvenR()->GetInvenSlot(1, slot);
    user->enableSaveInven();
    if (user->SaveInventoryOnly() != 1) {
        // The post-image was not queued.  Restore only if this exact slot
        // still has our just-consumed image, and read back the restoration;
        // update_item's return value alone is not an adequate proof.
        const Inven_Item current =
            user->getCurCharacInvenR()->GetInvenSlot(1, slot);
        bool restored = false;
        if (std::memcmp(&current, &after, sizeof(current)) == 0 &&
            user->getCurCharacInvenW()->update_item(
                static_cast<INVEN_TYPE>(1), slot, before) == 1) {
            const Inven_Item readback =
                user->getCurCharacInvenR()->GetInvenSlot(1, slot);
            restored = std::memcmp(&readback, &before, sizeof(readback)) == 0;
        }
        if (restored) {
            user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                     static_cast<ENUM_ITEMSPACE>(0), slot);
        }
        Suppress(user, state, restored
            ? "inventory-postsave-rolled-back"
            : "inventory-postsave-uncertain");
        if (!restored) state.ready = false;
        return;
    }
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(0), slot);
    state.next_due = now + kPeriodMs;
    Trace("consumed", state, material_id, 1);
}

}  // namespace

void LoadCatalog() {
    std::vector<int> parsed;
    if (ParseSelectableMaterials(&parsed)) {
        Materials().swap(parsed);
        LogManager::logFormat(1, __FILE__, "CubeContract", __LINE__,
                              "[CUBE_CONTRACT] stage=catalog-loaded count=%d",
                              static_cast<int>(Materials().size()));
        return;
    }
    LogManager::logFormat(
        1, __FILE__, "CubeContract", __LINE__,
        "[CUBE_CONTRACT] stage=catalog-parse-failed fallback=%d",
        static_cast<int>(Materials().size()));
}

int MaterialCount() {
    return static_cast<int>(Materials().size());
}

int MaterialForWireType(int wire_type) {
    if (wire_type < 1 || wire_type > MaterialCount()) return 0;
    return Materials()[static_cast<size_t>(wire_type - 1)];
}

void OnRunStarting(CUser* user, uint64_t run_token) {
    if (!user || user->GetUID() < 0 || user->get_unique_id() <= 0 ||
        user->getCurCharacNo() <= 0 || !run_token) return;
    Session& state = Bind(user);
    state.run_token = run_token;
    state.ready = false;
    state.timer_armed = false;
    state.suppressed = false;
    state.selected_type = 0xffu;
    state.was_dead = false;
    ++state.generation;  // old-run timer callbacks become inert
    Trace("run-starting", state, 0, 0);
}

void OnFirstMapReady(CUser* user, uint64_t run_token) {
    if (!user || user->GetUID() < 0 || user->get_unique_id() <= 0 ||
        user->getCurCharacNo() <= 0 || !G_GameWorld() ||
        G_GameWorld()->IsPVPChannel() || user->get_state() != 5) return;
    Session& state = Bind(user);
    if (!run_token || state.run_token != run_token || state.ready) return;
    // Even an unselected contract needs a first-room-ready marker: buying
    // or selecting a crystal inside this dungeon can then arm its first tick.
    state.ready = true;
    uint8_t type = 0;
    if (!Selected(user, &type)) {
        Trace("first-map-ready-unselected", state, 0, 0);
        return;
    }
    state.selected_type = type;
    state.next_due = NowMs() + kFirstDelayMs;
    state.suppressed = false;
    state.was_dead = false;
    (void)NotifySelected(user, 1u, type);
    (void)Arm(user, state);
    Trace("first-map-ready", state, MaterialForWireType(type), 0);
}

void OnSelectionChanged(CUser* user, bool enabled, uint8_t type) {
    if (!user || user->GetUID() < 0) return;
    Session& state = Bind(user);
    if (!enabled || MaterialForWireType(type) == 0) {
        state.selected_type = 0xffu;
        state.suppressed = false;
        return;
    }
    if (!state.ready || user->get_state() != 5) {
        state.selected_type = type;
        return;
    }
    if (state.selected_type == type) return;
    state.selected_type = type;
    state.suppressed = false;
    state.was_dead = false;
    state.next_due = NowMs() + kFirstDelayMs;
    (void)NotifySelected(user, 1u, type);
    (void)Arm(user, state);
    Trace("selection-changed", state, MaterialForWireType(type), 0);
}

Timer_CubeContractTick::Timer_CubeContractTick() : TimerSig() {}
Timer_CubeContractTick::~Timer_CubeContractTick() {}

int Timer_CubeContractTick::dispatch_sig(int user_uid, int unique_id,
                                         unsigned int generation) {
    std::map<int, Session>::iterator found = sessions.find(user_uid);
    if (found == sessions.end()) return 1;
    Session& state = found->second;
    if (state.unique_id != unique_id ||
        state.generation != generation) return 1;
    state.timer_armed = false;
    CUser* const user = G_CGameManager()->getUser(user_uid, 0);
    if (!Identity(user, state) || (!state.ready && !state.suppressed) ||
        user->get_state() != 5 || !G_GameWorld() ||
        G_GameWorld()->IsPVPChannel()) {
        if (Identity(user, state) && state.suppressed &&
            user->isAffectedPremium(
                static_cast<ENUM_PREMIUM_TYPE>(kPremiumType))) {
            (void)NotifySelected(user, 1u, state.selected_type);
        }
        sessions.erase(found);
        return 1;
    }
    const CombatState combat = ResolveCombatState(user);
    if (combat == kCombatFinished) {
        // SET_PLAY_RESULT/card screens may still have user state 5.  An
        // already-cleared instance is not a continuing 30-second buff owner.
        if (state.suppressed) {
            (void)NotifySelected(user, 1u, state.selected_type);
            state.suppressed = false;
        }
        state.ready = false;
        Trace("combat-finished", state, 0, 0);
        return 1;
    }
    if (combat == kCombatDead) {
        state.was_dead = true;
        (void)Arm(user, state);
        return 1;
    }
    if (state.was_dead) {
        // No catch-up for missed death-time periods.  The client's actor
        // condition is rebuilt on revive, so start a fresh one-second delay.
        state.was_dead = false;
        state.next_due = NowMs() + kFirstDelayMs;
        (void)Arm(user, state);
        return 1;
    }
    uint8_t type = 0;
    if (Selected(user, &type) && type == state.selected_type) {
        if (state.ready) Tick(user, state, NowMs());
        if (state.ready || state.suppressed) (void)Arm(user, state);
    } else if (state.suppressed) {
        // After an uncertain post-image save, remain disabled in this run
        // but keep a lightweight callback until leaving the dungeon so the
        // persisted color can be restored on the client's town UI.
        (void)Arm(user, state);
    }
    return 1;  // TimerSig success; unlike Inter return 1, this never kicks.
}

}  // namespace cube_contract
