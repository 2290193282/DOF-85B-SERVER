#include "old_game/economy/mall/crane_minigame_runtime.h"

#include "infra/log/format/trace.h"
#include "old_data/PVF/npc/need_material_data_manager.h"
#include "old_game/activity/schedule/event_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"

#include <cmath>
#include <climits>
#include <chrono>
#include <map>
#include <vector>

// IDA_EA: 0x80CA15C
// IDA_NAME: _Z12get_rand_inti
// DEMANGLED: get_rand_int(int)
unsigned int get_rand_int(int limit);

namespace crane_minigame {
namespace {
struct Offer {
    int uid, character;
    int indices[kDisplayItemCount];
    std::chrono::steady_clock::time_point created;
};
std::map<CUser*, Offer> offers;
bool Fresh(const Offer& offer) {
    return std::chrono::steady_clock::now() - offer.created <
           std::chrono::seconds(60);
}
}

bool PrepareOffer(CUser* user, const int indices[kDisplayItemCount]) {
    if (!user || !indices || user->getCurCharacNo() <= 0) return false;
    for (std::map<CUser*, Offer>::iterator it = offers.begin(); it != offers.end();) {
        if (!Fresh(it->second)) offers.erase(it++);
        else ++it;
    }
    if (offers.size() >= 1024u && offers.find(user) == offers.end()) return false;
    Offer offer;
    offer.uid = user->GetUID();
    offer.character = user->getCurCharacNo();
    offer.created = std::chrono::steady_clock::now();
    for (int i = 0; i < kDisplayItemCount; ++i) offer.indices[i] = indices[i];
    try { offers[user] = offer; } catch (...) { return false; }
    return true;
}

void CancelOffer(CUser* user) { offers.erase(user); }

bool ConsumeOffer(CUser* user, int index, int /*item_id*/) {
    const std::map<CUser*, Offer>::iterator found = offers.find(user);
    if (!user || found == offers.end()) return false;
    const Offer offer = found->second;
    offers.erase(found);
    if (!Fresh(offer) || offer.uid != user->GetUID() ||
        offer.character != user->getCurCharacNo()) return false;
    for (int i = 0; i < kDisplayItemCount; ++i)
        if (offer.indices[i] == index) return true;
    return false;
}

bool BuildStartReply(PacketGuard& packet, int slot, int remaining,
                     const int indices[kDisplayItemCount]) {
    // Client sub_EA8460: u16 inventory slot, i32 remaining, then six i32
    // catalog indices. sub_D34680 resolves each index in its PVF item list.
    if (!indices || slot < 0 || slot > 32767 || remaining < 0 ||
        !packet.get() || packet.put_header(1, ENUM_CMDPACKET_CRANE_START_USE) != 1 ||
        packet.put_byte(1) != 1 || packet.put_short(slot) != 1 ||
        packet.put_int(remaining) != 1) return false;
    for (int i = 0; i < kDisplayItemCount; ++i)
        if (indices[i] < 0 || packet.put_int(indices[i]) != 1) return false;
    return packet.finalize(true) != 0;
}
}

bool CraneMinigameManager::SelectDisplayItems(
    int indices[crane_minigame::kDisplayItemCount]) const {
    if (!indices || view_count != crane_minigame::kDisplayItemCount ||
        items.size() < crane_minigame::kDisplayItemCount || items.size() > 32767u)
        return false;
    std::vector<int> weights(items.size(), 0);
    for (size_t i = 0; i < items.size(); ++i) {
        const CraneItemInfo* const item = items[i];
        if (!item || item->item_index != static_cast<int>(i) || item->item_id <= 0 ||
            item->item_count <= 0 || !std::isfinite(item->view_ratio) ||
            item->view_ratio < 0.0f || item->view_ratio > 10000.0f) return false;
        weights[i] = static_cast<int>(item->view_ratio * 10000.0 + 0.5);
    }
    for (int n = 0; n < crane_minigame::kDisplayItemCount; ++n) {
        int64_t total = 0;
        for (size_t i = 0; i < weights.size(); ++i) total += weights[i];
        if (total <= 0 || total > INT_MAX) return false;
        int roll = static_cast<int>(get_rand_int(static_cast<int>(total)));
        size_t chosen = weights.size();
        for (size_t i = 0; i < weights.size(); ++i) {
            if (roll < weights[i]) { chosen = i; break; }
            roll -= weights[i];
        }
        if (chosen == weights.size()) return false;
        indices[n] = static_cast<int>(chosen);
        weights[chosen] = 0;
    }
    return true;
}

// IDA_EA: 0x80EBC40
// IDA_NAME: _ZN20CraneMinigameManagerC2Ev
// DEMANGLED: CraneMinigameManager::CraneMinigameManager(void)
CraneMinigameManager::CraneMinigameManager()
    : CraneMinigameScript(), material_rotation_index_(0) {}

// IDA_EA: 0x80EBC5A
// IDA_NAME: _ZN20CraneMinigameManagerD2Ev
// DEMANGLED: CraneMinigameManager::~CraneMinigameManager()
CraneMinigameManager::~CraneMinigameManager() {}

// IDA_EA: 0x80EBC6E
// IDA_NAME: _ZN20CraneMinigameManager4initEv
// DEMANGLED: CraneMinigameManager::init(void)
int CraneMinigameManager::init() {
    send_mail.reset();
    if (importCraneMinigameScript(this, "Etc/craneMinigameItem.etc") == 1) {
        return 1;
    }
    cMyTrace trace("bool CraneMinigameManager::init()", 29, 0);
    trace("Error : craneMinigameItem.etc load failed!!");
    return 0;
}

// IDA_EA: 0x80EBCE0
// IDA_NAME: _ZN20CraneMinigameManager13isPickSuccessEsi
// DEMANGLED: CraneMinigameManager::isPickSuccess(short,int)
int CraneMinigameManager::isPickSuccess(int16_t item_index, int item_id) {
    CraneItemInfo* const item = getItem(item_index);
    if (!item || item->item_id != item_id) return 0;
    return item->pick_ratio >= static_cast<int>(get_rand_int(100));
}

// IDA_EA: 0x80EBD44
// IDA_NAME: _ZN20CraneMinigameManager10getItemCntEi
// DEMANGLED: CraneMinigameManager::getItemCnt(int)
int CraneMinigameManager::getItemCnt(int item_index) {
    CraneItemInfo* const item = getItem(static_cast<int16_t>(item_index));
    return item ? item->item_count : 0;
}

// IDA_EA: 0x80EBD7A
// IDA_NAME: _ZN20CraneMinigameManager8sendItemEP5CUseri
// DEMANGLED: CraneMinigameManager::sendItem(CUser *,int)
int CraneMinigameManager::sendItem(CUser* user, int item_index) {
    CraneItemInfo* const item = getItem(static_cast<int16_t>(item_index));
    if (!item || item->item_count == -1) return 21;

    send_mail.set_item(item->item_id, item->item_count);
    EventClassify::CEventActionMng action_manager;
    return action_manager.process_action_send_mail(user, send_mail, true);
}

// IDA_EA: 0x80EBE06
// IDA_NAME: _ZN20CraneMinigameManager16startUseMaterialEP5CUseri
// DEMANGLED: CraneMinigameManager::startUseMaterial(CUser *,int)
int CraneMinigameManager::startUseMaterial(CUser* user, int item_slot) {
    if (!user || item_slot < 0 || material_count <= 0 || material_item_id <= 0 ||
        !user->getCurCharacInvenR() || !user->getCurCharacInvenW()) return 17;
    const Inven_Item material =
        user->getCurCharacInvenR()->GetInvenSlot(1, item_slot);
    if (material.getKey() != material_item_id) return 17;
    if (material.get_add_info() < material_count) return 22;

    if (user->getCurCharacInvenW()->delete_item(
            static_cast<INVEN_TYPE>(1), item_slot, material_count,
            static_cast<eItemDelReason>(52), true) == 1) {
        return 0;
    }
    return 22;
}

// IDA_EA: 0x80EBEBC
// IDA_NAME: _ZN20CraneMinigameManager27updateCraneItemNeedMaterialEi
// DEMANGLED: CraneMinigameManager::updateCraneItemNeedMaterial(int)
int CraneMinigameManager::updateCraneItemNeedMaterial(int rotation_seed) {
    material_rotation_index_ = static_cast<uint8_t>(
        static_cast<unsigned int>(rotation_seed) % need_materials.size());
    const NeedMaterialDataManager::NeedMaterialPair& material =
        need_materials.at(material_rotation_index_);
    return NeedMaterialDataManager::getInstance()->setNeedMaterialInfo(
        material_item_id, material);
}

// IDA_EA: 0x80EBF2E
// IDA_NAME: _ZN20CraneMinigameManager25SendCraneItemNeedMaterialEP5CUser
// DEMANGLED: CraneMinigameManager::SendCraneItemNeedMaterial(CUser *)
void CraneMinigameManager::SendCraneItemNeedMaterial(CUser* user) {
    (void)user;
    // RESET_CRANE_NEED_MATERIAL has no current-CN client reader.  Rotation
    // and material state continue to be maintained by the server owner.
}
