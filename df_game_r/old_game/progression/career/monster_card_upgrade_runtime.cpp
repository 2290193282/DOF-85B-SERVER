#include "old_game/progression/career/monster_card_upgrade_runtime.h"

#include <algorithm>
#include <stdint.h>
#include <vector>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/mt_rand.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/progression/career/monster_card_upgrade_command_protocol.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace monster_card_upgrade_runtime {
namespace {
enum {
    kMainInventory = 1,
    kErrorMissing = 4,
    kErrorGold = 10,
    kErrorMaximum = 13,
    kErrorInvalid = 17,
    kErrorUnsupported = 19,
    kErrorLocked = 23,
    kMaterialDeleteReason = 8,
    kMoneySubReason = 23,
};

CMTRand& Dice() {
    static thread_local CMTRand dice;
    return dice;
}

int FindEmptyCardSlot(CInventory& desired, uint8_t category,
                      int excluded_slot) {
    int first = 0;
    int last = 0;
    desired.StartEndPos(static_cast<Inven_Item::ITEM_TYPE>(category),
                        first, last);
    for (int slot = std::max(3, first); slot <= last; ++slot) {
        if (slot == excluded_slot ||
            desired.CheckValidSlot(static_cast<INVEN_TYPE>(kMainInventory),
                                   slot) != 1) continue;
        const Inven_Item* const item = desired.GetInvenRef(kMainInventory, slot);
        if (item && !item->item_id_) return slot;
    }
    for (int slot = 3; slot <= 8; ++slot) {
        if (slot == excluded_slot ||
            desired.CheckValidSlot(static_cast<INVEN_TYPE>(kMainInventory),
                                   slot) != 1) continue;
        const Inven_Item* const item = desired.GetInvenRef(kMainInventory, slot);
        if (item && !item->item_id_) return slot;
    }
    return -1;
}

void ConsumeOne(Inven_Item& item) {
    if (item.get_add_info() == 1) {
        item.reset();
        item.globally_unique_id_.reset();
    } else {
        item.set_add_info(item.get_add_info() - 1);
    }
}

bool BuildUpdate(PacketGuard& packet, const CInventory& inventory, int slot) {
    return packet.get() &&
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_UPDATE_ITEM_LIST) == 1 &&
        packet.put_byte(0) == 1 && packet.put_short(1) == 1 &&
        inventory.MakeItemPacket(static_cast<INVEN_TYPE>(kMainInventory),
                                 slot, packet) == 1 &&
        packet.finalize(true) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

void AddChangedSlot(std::vector<int>& slots, int slot) {
    if (std::find(slots.begin(), slots.end(), slot) == slots.end())
        slots.push_back(slot);
}
}

int Execute(CUser* user,
            const monster_card_upgrade_protocol::UpgradeCardRequest& request) {
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->CheckInTrade()) return kErrorInvalid;
    if (request.target_space != 0u || request.material_count != 1u ||
        request.materials[0].item_space != 0u) return kErrorUnsupported;
    const int target_slot = request.target_inventory_slot;
    const int material_slot = request.materials[0].inventory_slot;
    CInventory* const live = user->getCurCharacInvenW();
    if (!live || target_slot < 3 || material_slot < 3 ||
        live->CheckValidSlot(static_cast<INVEN_TYPE>(kMainInventory),
                             target_slot) != 1 ||
        live->CheckValidSlot(static_cast<INVEN_TYPE>(kMainInventory),
                             material_slot) != 1) return kErrorMissing;
    if (user->CheckItemLock(kMainInventory, target_slot) ||
        user->CheckItemLock(kMainInventory, material_slot)) return kErrorLocked;

    const Inven_Item target_before =
        live->GetInvenSlot(kMainInventory, target_slot);
    const Inven_Item material_before =
        live->GetInvenSlot(kMainInventory, material_slot);
    if (!target_before.item_id_ || !material_before.item_id_ ||
        target_before.item_category_ == 1 ||
        material_before.item_category_ == 1 ||
        target_before.get_add_info() < 1 ||
        material_before.get_add_info() < 1 ||
        (target_slot == material_slot && target_before.get_add_info() < 2) ||
        !monster_card_upgrade_state::IsMonsterCard(target_before.item_id_) ||
        !monster_card_upgrade_state::CanUseAsUpgradeMaterial(
            material_before.item_id_))
        return kErrorInvalid;
    const uint8_t grade = target_before.GetMonsterCardUpgradeCount();
    if (!monster_card_upgrade_state::IsUpgradeableMonsterCard(
            target_before.item_id_, grade)) return kErrorMaximum;
    CDataManager* const data = G_CDataManager();
    CItem* const target_prototype = data->find_item(target_before.item_id_);
    CItem* const material_prototype = data->find_item(material_before.item_id_);
    STExpertJobScript* const enchanter = data->GetExpertJobScript(1);
    if (!target_prototype || !material_prototype || !enchanter ||
        target_prototype->get_rarity() != material_prototype->get_rarity())
        return kErrorUnsupported;
    const STExpertJobScript::stSupplementalData& config =
        enchanter->GetSupplementalData();
    const int success_percent = monster_card_upgrade_protocol::
        PublishedSingleCardSuccessPercent(target_prototype->get_rarity());
    if (success_percent < 0 || config.card_upgrade_cost < 0 ||
        config.monster_card_upgrade_calculate_const <= 0)
        return kErrorUnsupported;
    const int gold_before = live->get_money();
    if (gold_before < config.card_upgrade_cost) return kErrorGold;

    InventoryMemory before_memory;
    InventoryMemory desired_memory;
    CInventory before;
    CInventory desired;
    if (!before.SetInventoryMemory(&before_memory) ||
        !desired.SetInventoryMemory(&desired_memory) ||
        !before.copy_transaction_state(*live) ||
        !desired.copy_transaction_state(before)) return kErrorInvalid;
    Inven_Item* const desired_target =
        desired.GetInvenRef(kMainInventory, target_slot);
    Inven_Item* const desired_material =
        desired.GetInvenRef(kMainInventory, material_slot);
    if (!desired_target || !desired_material ||
        desired_target->item_id_ != target_before.item_id_ ||
        desired_material->item_id_ != material_before.item_id_) return kErrorInvalid;

    // Reserve the successful split before drawing random; a full bag must
    // not provide a free reroll. A distinct one-count material slot becomes
    // empty after consumption and can hold the upgraded card.
    // Same-slot count 2 leaves exactly one target card after consuming the
    // material; promote it in place. Count >=3 retains at least one base
    // copy and therefore needs a distinct result slot on success.
    const bool split = target_slot == material_slot
        ? target_before.get_add_info() > 2
        : target_before.get_add_info() > 1;
    if (split && (target_before.globally_unique_id_.server_id_ != 0 ||
                  target_before.globally_unique_id_.datetime_ != 0 ||
                  target_before.globally_unique_id_.sequence_no_ != 0)) {
        // Native stackable-card prototypes have an all-zero GUID. Never
        // duplicate a nonzero instance identity when converting one unit
        // out of a stack; such a record needs separate recovery handling.
        return kErrorInvalid;
    }
    int result_slot = target_slot;
    if (split) {
        if (target_slot != material_slot &&
            material_before.get_add_info() == 1 &&
            desired.CheckValidSlot(static_cast<INVEN_TYPE>(kMainInventory),
                                   material_slot) == 1) {
            result_slot = material_slot;
        } else {
            result_slot = FindEmptyCardSlot(desired,
                                            target_before.item_category_,
                                            target_slot);
        }
        if (result_slot < 0) return kErrorMissing;
    }

    // Neople's published one-card same-tier rate. The PVF supplies fee and
    // per-grade effects but no probability curve; no same-name bonus exists.
    const unsigned long max_roll = 99u;
    const bool upgraded = success_percent == 100 ||
        static_cast<int>(Dice().randInt(max_roll)) < success_percent;
    const uint8_t resulting_grade = upgraded
        ? static_cast<uint8_t>(grade + 1u) : grade;

    lottery_transaction::InventoryEffectJournal effects;
    effects.RecordMoneySubtract(
        static_cast<unsigned int>(gold_before - config.card_upgrade_cost),
        static_cast<unsigned int>(config.card_upgrade_cost),
        static_cast<unsigned int>(config.card_upgrade_cost),
        kMoneySubReason);
    desired.set_money(static_cast<unsigned int>(
        gold_before - config.card_upgrade_cost));
    if (target_slot == material_slot) {
        ConsumeOne(*desired_target);
        effects.RecordItemDelete(kMainInventory,
                                 desired_target->get_add_info(), 1,
                                 material_before, kMaterialDeleteReason);
    } else {
        ConsumeOne(*desired_material);
        effects.RecordItemDelete(kMainInventory,
                                 desired_material->get_add_info(), 1,
                                 material_before, kMaterialDeleteReason);
    }
    if (upgraded) {
        Inven_Item promoted = target_before;
        promoted.set_add_info(1);
        if (!promoted.SetMonsterCardUpgradeCount(resulting_grade))
            return kErrorInvalid;
        if (split) {
            ConsumeOne(*desired_target);
            effects.RecordItemDelete(kMainInventory,
                                     desired_target->get_add_info(), 1,
                                     target_before, kMaterialDeleteReason);
            Inven_Item* const result =
                desired.GetInvenRef(kMainInventory, result_slot);
            if (!result || result->item_id_) return kErrorMissing;
            *result = promoted;
            effects.RecordItemAdd(kMainInventory, 1, 1, promoted, 2);
        } else {
            *desired_target = promoted;
        }
    }

    PacketGuard response;
    if (!response.get() ||
        !monster_card_upgrade_protocol::BuildUpgradeCardResultResponse(
            *response.get(), upgraded, target_before.item_id_,
            resulting_grade)) return kErrorInvalid;
    std::vector<int> changed;
    AddChangedSlot(changed, 0);
    AddChangedSlot(changed, target_slot);
    AddChangedSlot(changed, material_slot);
    if (upgraded && split) AddChangedSlot(changed, result_slot);
    if (changed.size() > 4u) return kErrorInvalid;
    PacketGuard updates[4];
    for (size_t i = 0; i < changed.size(); ++i)
        if (!BuildUpdate(updates[i], desired, changed[i]))
            return kErrorInvalid;
    if (!effects.Prepare(*user)) return kErrorInvalid;

    WongWork::CAvatarItemMgr committed_avatar_token;
    WongWork::CAvatarItemMgr replaced_avatar_manager;
    if (!live->prepare_avatar_transaction_token(committed_avatar_token) ||
        !live->commit_prepared_transaction_state(
            before, desired, committed_avatar_token,
            replaced_avatar_manager)) return kErrorInvalid;
    // SaveInventory queues one canonical snapshot containing both gold and
    // the complete 61-byte stackable records. It is not a DB ACK; this is the
    // same persistence boundary used by the current official architecture.
    if (user->SaveInventory() != 1) {
        if (!live->rollback_prepared_transaction_state(
                desired, before, committed_avatar_token,
                replaced_avatar_manager)) {
            LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
                "[CARD604][ROLLBACK_FAILED] char=%d",
                user->getCurCharacNo());
        }
        return kErrorInvalid;
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[CARD604][SAVE_QUEUED] char=%d target=%d material=%d result=%d success=%d grade=%d",
        user->getCurCharacNo(), target_slot, material_slot, result_slot,
        upgraded ? 1 : 0, static_cast<int>(resulting_grade));
    effects.Publish(*user);
    user->Send(response);
    for (size_t i = 0; i < changed.size(); ++i)
        user->Send(updates[i]);
    return 0;
}
}  // namespace monster_card_upgrade_runtime
