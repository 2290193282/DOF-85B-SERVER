#include "old_data/PVF/genuine_upgrade_table.h"

#include "common/config.h"
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/equipment/cn_lucky_upgrade_policy.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_game/economy/equipment/item_upgrade_protocol.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/packet_buf.h"
#include "common/manager/mt_rand.h"

namespace {

UpgradeSeparateInfo& SeparateUpgrade(Inven_Item* item) {
    return item->upgrade_separate_;
}

const UpgradeSeparateInfo& SeparateUpgrade(const Inven_Item& item) {
    return item.upgrade_separate_;
}

uint16_t InvenItemEndurance(const Inven_Item& item) {
    return item.avatar_select_;
}

int ItemType(const CItem* item) {
    return item->vtable_->get_item_type(item);
}

bool IsRandomOptionItem(const CItem* item) {
    return item->vtable_->is_random_option(item) != 0;
}

int CheckLuckySeparate(CUser* user, const Inven_Item& target,
                       CItem* item, const Inven_Item& coupon,
                       uint16_t target_slot, uint16_t material_slot,
                       const GenuineDamageUpgradeTable& table) {
    if (!user || target.item_category_ != 1u || !item || item->is_stackable() != 0 ||
        ItemType(item) != oldsrv::config::kEquipmentTypeWeapon ||
        item->get_rarity() < 0 || item->get_rarity() > 6 ||
        !target_slot || !material_slot || target_slot == material_slot) return 19;
    if (user->CheckItemLock(1, material_slot)) return 213;
    if (coupon.item_category_ == 1u || coupon.add_info_ < 1) return 22;
    CItem* const source = G_CDataManager()->find_item(coupon.item_id_);
    if (!source || source->is_stackable() != 1) return 22;
    const CStackableItem* const ticket = static_cast<CStackableItem*>(source);
    const std::vector<int>& values = ticket->action_values();
    if (!ticket->verifyStackableAction(static_cast<StackableAction::Type>(115)) ||
        values.size() != 1u || values[0] != 2) return 22;
    CEquipItem* const equipment_item = static_cast<CEquipItem*>(item);
    if (InvenItemEndurance(target) != static_cast<unsigned>(equipment_item->get_endurance()))
        return 7;
    if (!equipment_item->isUpgradableLevel(static_cast<ItemUpgradeType::T>(3),
                                           user->get_charac_level())) return 19;
    if (ticket->has_usable_item_level_range() &&
        (item->getUsableLevel() < ticket->usable_item_level_min() ||
         item->getUsableLevel() > ticket->usable_item_level_max())) return 19;
    const int level = SeparateUpgrade(target).GetUpgradeSeparate();
    int probe = 0;
    if (level >= table.separate_upgrade_max) return 95;
    return cn_lucky_upgrade::ResolveSeparateLoaded(level, 0u, &probe) ? 0 : 13;
}

}  // namespace

namespace WongWork {

// IDA_EA: 0x80FC834
// IDA_NAME: _ZN8WongWork12IItemUpgradeC2Ev
// DEMANGLED: WongWork::IItemUpgrade::IItemUpgrade(void)
IItemUpgrade::IItemUpgrade() {}

// IDA_EA: 0x80FC842
// IDA_NAME: _ZN8WongWork12IItemUpgradeD2Ev
// DEMANGLED: WongWork::IItemUpgrade::~IItemUpgrade()
IItemUpgrade::~IItemUpgrade() {}

// IDA_EA: 0x80FC850
// IDA_NAME: _ZN8WongWork12IItemUpgrade19item_upgrade_systemEP5CUserP16MSG_ITEM_UPGRADEi
// DEMANGLED: WongWork::IItemUpgrade::item_upgrade_system(CUser *,MSG_ITEM_UPGRADE *,int)
void IItemUpgrade::item_upgrade_system(CUser* user,
                                       MSG_ITEM_UPGRADE* message,
                                       int packet_id) {
    PacketGuard response;
    response.put_header(1, packet_id);
    const int error = ProcUpgrade(user, message, &response);
    if (error != 0) {
        user->SendCmdErrorPacket(
            static_cast<ENUM_CMDPACKET>(packet_id),
            equipment::EncodeCommandErrorByte(error));
        return;
    }
    if (!response.is_finallized()) {
        response.finalize(true);
    }
    user->Send(response);
    if (packet_id == ENUM_CMDPACKET_UPGRADE_ITEM ||
        (packet_id == ENUM_CMDPACKET_UPGRADE_ITEM_SEPARATE && message->body_.upgrade_rate == 2u)) {
        // Let CN12 read the coupon type/name and apply its one-slot debit
        // before replacing the inventory mirror with authoritative state.
        // Refreshing before CMD80 caused a second visible debit (or lost the
        // last coupon's name). Lucky CMD439 needs this same response-first
        // ordering, including the last coupon. Ordinary forge is unchanged.
        user->SendUpdateItemList(
            static_cast<CUser::eSendTarget>(1),
            static_cast<ENUM_ITEMSPACE>(0),
            0);
    }
}

// IDA_EA: 0x811DFC0
// IDA_NAME: _ZN8WongWork21CItemUpgrade_SeparateC2Ev
// DEMANGLED: WongWork::CItemUpgrade_Separate::CItemUpgrade_Separate(void)
CItemUpgrade_Separate::CItemUpgrade_Separate()
    : IItemUpgrade(),
      genuine_upgrade_table_(),
      random_(0),
      random_limit_(100000u) {
    const unsigned long seed = static_cast<unsigned long>(::time(0));
    random_ = new CMTRand(seed);
    for (int index = 0; index <= 99; ++index) {
        random_->randInt(random_limit_);
    }
}

// IDA_EA: 0x811E0BE
// IDA_NAME: _ZN8WongWork21CItemUpgrade_SeparateD2Ev
// DEMANGLED: WongWork::CItemUpgrade_Separate::~CItemUpgrade_Separate()
CItemUpgrade_Separate::~CItemUpgrade_Separate() {
    // The old D2 directly releases the CMTRand allocation before destroying
    // the embedded GenuineDamageUpgradeTable and its non-virtual base.
    ::operator delete(random_);
    random_ = 0;
}

// IDA_EA: 0x811E138
// IDA_NAME: _ZNK8WongWork21CItemUpgrade_Separate15_CheckConditionEPK5CUserRK10Inven_ItemPK5CItemS6_RK25GenuineDamageUpgradeTablei
int CItemUpgrade_Separate::_CheckCondition(
    const CUser* user,
    const Inven_Item& target,
    const CItem* item,
    const Inven_Item& material,
    const GenuineDamageUpgradeTable& table,
    int charac_level) const {
    (void)user;
    const int growth_grade =
        static_cast<const CEquipItem*>(item)->getGrowthGrade(charac_level);
    const std::map<int, GenuineDamageUpgradeMaterialInfo>::const_iterator
        material_info = table.material_by_grade.find(growth_grade);
    if (material_info == table.material_by_grade.end()) {
        return 1;
    }
    if (material.item_id_ != material_info->second.item_index) {
        return 22;
    }

    const int required_material_count = table.getGenuineUpgradeMaterialCnt(
        static_cast<unsigned char>(growth_grade),
        SeparateUpgrade(target).GetUpgradeSeparate(),
        static_cast<ENUM_EQUIPMENTTYPE>(ItemType(item)),
        static_cast<ENUM_RARITY>(item->get_rarity()));
    if (material.add_info_ < required_material_count) {
        return 22;
    }
    if (ItemType(item) != oldsrv::config::kEquipmentTypeWeapon) {
        return 19;
    }
    if (InvenItemEndurance(target) !=
        static_cast<unsigned int>(
            static_cast<const CEquipItem*>(item)->get_endurance())) {
        return 7;
    }
    return SeparateUpgrade(target).GetUpgradeSeparate() + 1 <=
                   table.separate_upgrade_max
               ? 0
               : 95;
}

// IDA_EA: 0x811E2CE
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate15_GetPenaltyTypeEh11ENUM_RARITYRK25GenuineDamageUpgradeTablePK24GenuineDamageUpgradeInfo
int CItemUpgrade_Separate::_GetPenaltyType(
    unsigned char separate_upgrade,
    ENUM_RARITY rarity,
    const GenuineDamageUpgradeTable& table,
    const GenuineDamageUpgradeInfo* upgrade_info) {
    (void)separate_upgrade;
    (void)rarity;
    (void)table;
    (void)upgrade_info;
    return 1;
}

// IDA_EA: 0x811E2E2
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate15_GetUpgradeInfoEPK10Inven_ItemPK5CItemRK25GenuineDamageUpgradeTablePNS_13STUpgradeInfoEi
int CItemUpgrade_Separate::_GetUpgradeInfo(
    const Inven_Item& target,
    const CItem* item,
    const GenuineDamageUpgradeTable& table,
    STUpgradeInfo* result,
    int charac_level) {
    const int separate_upgrade =
        SeparateUpgrade(target).GetUpgradeSeparate();
    if (separate_upgrade > table.separate_upgrade_max) {
        return 0;
    }

    const int material_count = table.getGenuineUpgradeMaterialCnt(
        static_cast<unsigned char>(
            static_cast<const CEquipItem*>(item)->getGrowthGrade(charac_level)),
        separate_upgrade,
        static_cast<ENUM_EQUIPMENTTYPE>(ItemType(item)),
        static_cast<ENUM_RARITY>(item->get_rarity()));
    if (material_count < 0) {
        return 0;
    }

    const std::map<int, GenuineDamageUpgradeInfo>::const_iterator info =
        table.info_by_upgrade.find(separate_upgrade + 1);
    if (info == table.info_by_upgrade.end()) {
        return 0;
    }
    result->material_count = material_count;
    result->success_rate_10000 =
        static_cast<int>(info->second.material_rate * 10000.0f);
    return 1;
}

// IDA_EA: 0x811E468
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate14_DoProcUpgradeEP5CUserP10Inven_ItemPKNS_13STUpgradeInfoE
int CItemUpgrade_Separate::_DoProcUpgrade(CUser* user,
                                          Inven_Item* target,
                                          const STUpgradeInfo& info) {
    if (user->IsGameMasterMode()) {
        if (user->getUpgradeSeparateTrueFlag() == 1) {
            SeparateUpgrade(target).IncUpgradeSeparate();
            return 1;
        }
        if (user->getUpgradeSeparateFlaseFlag() == 1) {
            return 0;
        }
    }

    if (info.success_rate_10000 != 0 &&
        static_cast<unsigned int>(10 * info.success_rate_10000) <
            random_->randInt(random_limit_)) {
        return 0;
    }
    SeparateUpgrade(target).IncUpgradeSeparate();
    return 1;
}

// IDA_EA: 0x811E53A
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate14_NoticeUpgradeEPK5CUserRK10Inven_Itemb
void CItemUpgrade_Separate::_NoticeUpgrade(const CUser* user,
                                           const Inven_Item& target,
                                           bool succeeded) {
    PacketGuard packet;
    packet.put_header(0, 86);
    // Target CN client maps the separate/forge showcase to subtype 14.  The
    // Taiwan 0828 subtype 10 is no longer consumed by this client.
    packet.put_byte(14);
    packet.put_byte(succeeded);
    packet.put_short(user->get_unique_id());
    packet.put_int(target.item_id_);
    packet.put_byte(target.GetUpgrade());
    packet.put_byte(SeparateUpgrade(target).GetUpgradeSeparate());
    target.chronicle_random_option_.random_option().put_packet_random_option(
        packet);
    packet.finalize(true);
    G_GameWorld()->send_all(packet);
}

// IDA_EA: 0x811E66E
// IDA_NAME: _ZN8WongWork21CItemUpgrade_Separate11ProcUpgradeEP5CUserP16MSG_ITEM_UPGRADEP11PacketGuard
int CItemUpgrade_Separate::ProcUpgrade(CUser* user,
                                       MSG_ITEM_UPGRADE* message,
                                       PacketGuard* packet) {
    if (!user || !message || !packet) return 17;
    // CN client 0x1B78613 sends lucky action115/parameter2 as CMD439 mode2.
    // Keep it on the original forge owner, not the ordinary material table.
    const bool lucky = message->body_.upgrade_rate == 2u;
    CInventory* const read_inventory = user->getCurCharacInvenR();
    if (!read_inventory) {
        return 17;
    }
    const uint16_t target_slot = message->body_.target_slot;
    if (lucky && (message->body_.mode != 0u ||
        read_inventory->CheckValidSlot(1, target_slot) != 1 ||
        read_inventory->CheckValidSlot(1, message->body_.material_slot) != 1)) return 4;
    Inven_Item target = read_inventory->GetInvenSlot(1, target_slot);
    if (target.isEmpty() ||
        target.item_id_ !=
            static_cast<int>(message->body_.target_item_id)) {
        return 4;
    }
    const Inven_Item target_before = target;

    const uint16_t material_slot =
        message->body_.material_slot;
    const Inven_Item material =
        read_inventory->GetInvenSlot(1, material_slot);
    if (material.isEmpty()) {
        return 22;
    }

    CItem* const item = G_CDataManager()->find_item(target.item_id_);
    if (!item || (lucky && item->is_stackable() != 0)) {
        return 4;
    }

    STUpgradeInfo upgrade_info;
    const GenuineDamageUpgradeTable* const table = getUpgradeInfoTable();
    const int old_separate_upgrade =
        SeparateUpgrade(target).GetUpgradeSeparate();
    bool succeeded = false;
    if (lucky) {
        if (!table) return 13;
        const int error = CheckLuckySeparate(user, target, item, material,
                                             target_slot, material_slot, *table);
        if (error) return error;
        int new_level = old_separate_upgrade;
        if (!cn_lucky_upgrade::DrawSeparateLoaded(old_separate_upgrade, &new_level) ||
            new_level > table->separate_upgrade_max) return 13;
        SeparateUpgrade(&target).SetUpgradeSeparate(static_cast<uint8_t>(new_level));
        upgrade_info.material_count = 1;
        succeeded = new_level > old_separate_upgrade;
    } else {
        if (_GetUpgradeInfo(target, item, *table, &upgrade_info,
                            user->get_charac_level()) != 1) return 13;
        const int condition = _CheckCondition(user, target, item, material, *table,
                                              user->get_charac_level());
        if (condition != 0) return condition;
        succeeded = _DoProcUpgrade(user, &target, upgrade_info) != 0;
    }
    uint32_t material_remaining_stack_count = 0u;
    if (!equipment::PredictMaterialRemainingStackCount(
            material,
            upgrade_info.material_count,
            &material_remaining_stack_count)) {
        return 17;
    }

    packet->put_byte(1);
    equipment::UpgradeItemSeparateResultBody result_body = {};
    result_body.material_item_index = material_slot;
    result_body.material_remaining_stack_count =
        material_remaining_stack_count;
    result_body.old_separate_upgrade_level = old_separate_upgrade;
    result_body.result_code = succeeded ? 0u : 1u;
    result_body.new_separate_upgrade_level =
        SeparateUpgrade(target).GetUpgradeSeparate();
    result_body.target_item_space = message->body_.mode;
    result_body.target_item_index = target_slot;
    if (!equipment::AppendUpgradeItemSeparateResultBody(
            *packet, result_body)) {
        return 17;
    }
    if (packet->finalize(true) == 0 || !packet->is_finallized() ||
        packet->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 17;
    }

    CInventory* const write_inventory = user->getCurCharacInvenW();
    if (!write_inventory ||
        equipment::CommitEquipmentTransformWithMaterial(
            write_inventory,
            target_slot,
            target_before,
            target,
            material_slot,
            material,
            upgrade_info.material_count,
            static_cast<eItemDelReason>(12),
            true,
            0) != equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
        return 17;
    }

    if (SeparateUpgrade(target).GetUpgradeSeparate() > 5) {
        _NoticeUpgrade(user, target, succeeded);
    }

    if (lucky) user->history_log().apply_Item(material.item_id_, target.item_id_,
                                             static_cast<eApplyItemReason>(1));

    user->history_log().SeparateUpgradeItem(
        item->get_index(), old_separate_upgrade,
        SeparateUpgrade(target).GetUpgradeSeparate(), succeeded);
    const char* const item_name = IsRandomOptionItem(item)
        ? message->body_.guild_item_name
        : item->GetItemName();
    user->makeGuildItemSeparateUpgradMessage(
        item_name, old_separate_upgrade,
        SeparateUpgrade(target).GetUpgradeSeparate(), succeeded,
        target.GetUpgrade());
    return 0;
}

}  // namespace WongWork
