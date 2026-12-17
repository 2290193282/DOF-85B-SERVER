#include "old_game/dungeon/tower/tower_of_despair_apc_mgr_runtime.h"

#include <cstring>
#include <new>
#include <set>

#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"

// IDA_EA: 0x86444E6
// IDA_NAME: _ZN22TowerOfDespair_APC_MgrC2Ev
// DEMANGLED: TowerOfDespair_APC_Mgr::TowerOfDespair_APC_Mgr(void)
TowerOfDespair_APC_Mgr::TowerOfDespair_APC_Mgr() {
    Reset_APC_Info();
}

// IDA_EA: 0x86444FA
// IDA_NAME: _ZN22TowerOfDespair_APC_MgrD2Ev
// DEMANGLED: TowerOfDespair_APC_Mgr::~TowerOfDespair_APC_Mgr()
TowerOfDespair_APC_Mgr::~TowerOfDespair_APC_Mgr() {}

// IDA_EA: 0x85FED2E
// IDA_NAME: _ZN22TowerOfDespair_APC_Mgr12Set_APC_InfoERK9TOD_LayerRK8_APCInfo
// DEMANGLED: TowerOfDespair_APC_Mgr::Set_APC_Info(TOD_Layer const&,_APCInfo const&)
void TowerOfDespair_APC_Mgr::Set_APC_Info(const TOD_Layer& layer,
                                          const _APCInfo& info) {
    apc_infos_[layer].set_data(info);
}

// IDA_EA: 0x85FEED0
// IDA_NAME: _ZN22TowerOfDespair_APC_Mgr14Reset_APC_InfoEv
// DEMANGLED: TowerOfDespair_APC_Mgr::Reset_APC_Info(void)
int TowerOfDespair_APC_Mgr::Reset_APC_Info() {
    apc_infos_.clear();
    // _Send_TOD_APCInfo deliberately sends layer zero before each tower
    // entry. Current NOTI347's zero branch resets the previous APC state;
    // zero is an explicit sentinel, not an invalid playable tower floor.
    _APCInfo empty;
    std::memset(&empty, 0, sizeof(empty));
    apc_infos_[TOD_Layer(0)].set_data(empty);
    return 0;
}

// IDA_EA: 0x85FEEE4
// IDA_NAME: _ZN22TowerOfDespair_APC_Mgr13Send_APC_InfoERK9TOD_LayerP5CUser
// DEMANGLED: TowerOfDespair_APC_Mgr::Send_APC_Info(TOD_Layer const&,CUser *)
void TowerOfDespair_APC_Mgr::Send_APC_Info(const TOD_Layer& layer,
                                           CUser* user) {
    (void)TrySend_APC_Info(layer, user);
}


bool TowerOfDespair_APC_Mgr::TrySend_APC_Info(const TOD_Layer& layer,
                                             CUser* user) {
    std::map<TOD_Layer, SendingAPC_Info>::iterator found =
        apc_infos_.find(layer);
    if (found == apc_infos_.end()) {
        cMyTrace trace(
            "void TowerOfDespair_APC_Mgr::Send_APC_Info(const TOD_Layer&, CUser*)",
            161, 5);
        trace("TOD:invalid layer %d", layer.GetLayer());
        return false;
    }
    return found->second.TrySend_APC_Info(layer, user);
}


bool TowerOfDespair_APC_Mgr::Replace_APC_Snapshot(
    const std::vector<unsigned int>& layers, const _APCInfo* entries,
    size_t entry_count) {
    if (!entries || entry_count != 10u || layers.size() != entry_count ||
        layers[0] != 0u) return false;
    try {
        std::map<TOD_Layer, SendingAPC_Info> candidate;
        std::set<uint32_t> characters;
        for (size_t index = 0; index < entry_count; ++index) {
            if (layers[index] > 100u ||
                (index && layers[index] <= layers[index - 1]) ||
                !tower_of_despair::IsValidAPCProfile(entries[index]) ||
                !characters.insert(entries[index].user_charac_no).second) {
                return false;
            }
            const TOD_Layer layer(static_cast<uint16_t>(layers[index]));
            SendingAPC_Info& target = candidate[layer];
            // Build in the final map node: PacketBuf owns an internal storage
            // pointer, so a finalized temporary must never be copied here.
            if (target.set_data(entries[index]) != 47 ||
                target.Set_APC_Info(layer, entries[index]) != 47) {
                return false;
            }
        }
        apc_infos_.swap(candidate);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}


bool TowerOfDespair_APC_Mgr::Is_APC_Ready(const TOD_Layer& layer) const {
    std::map<TOD_Layer, SendingAPC_Info>::const_iterator found =
        apc_infos_.find(layer);
    return found != apc_infos_.end() && found->second.HasValidProfile();
}


bool TowerOfDespair_APC_Mgr::HasCompleteSnapshot(
    const std::vector<unsigned int>& layers) const {
    if (layers.size() != 10u || layers[0] != 0u ||
        apc_infos_.size() != layers.size()) return false;
    for (size_t index = 0; index < layers.size(); ++index) {
        if (layers[index] > 100u ||
            (index && layers[index] <= layers[index - 1]) ||
            !Is_APC_Ready(TOD_Layer(static_cast<uint16_t>(layers[index])))) {
            return false;
        }
    }
    return true;
}


// IDA_EA: 0x85FF020
// IDA_NAME: _ZN22TowerOfDespair_APC_Mgr20Get_APC_Name_byIndexERK9TOD_Layer
// DEMANGLED: TowerOfDespair_APC_Mgr::Get_APC_Name_byIndex(TOD_Layer const&)
const char* TowerOfDespair_APC_Mgr::Get_APC_Name_byIndex(
    const TOD_Layer& layer) const {
    std::map<TOD_Layer, SendingAPC_Info>::const_iterator found =
        apc_infos_.find(layer);
    return found == apc_infos_.end() ? 0 : found->second.get_user_charac_name();
}
