#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/player/core/cuser.h"

#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/os_api.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "common/manager/history_log_abi.h"
#include "common/manager/user_history_log_abi.h"
#include "common/manager/server_utility.h"
#include "common/manager/statistics_runtime.h"
#include "infra/log/format/trace.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/item_making_skill_script.h"
#include "old_data/db/avatar_aura/avatar_item_payload.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/gen_unique_no.h"
#include "old_game/economy/inventory/item_command_protocol.h"
#include "old_game/economy/inventory/recipe_info.h"
#include "old_game/economy/inventory/recipe_progression_policy.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "old_game/progression/career/expert_job_runtime.h"
#include "old_game/progression/career/expert_job_statistic.h"
#include "old_game/progression/skill/item_making_skill.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits.h>
#include <map>
#include <new>
#include <stdint.h>
#include <vector>

namespace {

enum {
    kCompoundDeleteReason = 8,
    kCompoundMoneySubReason = 12,
    kCompoundMoneyAddReason = 7,
    kCompoundItemAddReason = 9,
    kAvatarDeleteReason = 3,
    kCompoundBroadcastPacket = 86,
    kMaximumEnchanterCardExperienceOutcomes = 16,
    kEnchanterCardInventoryCandidateCount = 2
};

const size_t kNoItemAddOrdinal = static_cast<size_t>(-1);

// Once an ordinary expert-job compound starts consuming outcome randomness,
// every later failure is non-retryable.  Retrying after a partially consumed
// RNG sequence would let the client obtain a different result from identical
// inputs.  Keep this guard monotonic: Arm exactly before the first outcome
// draw, and Complete only after the entire successful command path finishes.
class ExpertCompoundRandomPhaseGuard {
public:
    explicit ExpertCompoundRandomPhaseGuard(CUser& user)
        : user_(&user), armed_(false), completed_(false) {}

    ~ExpertCompoundRandomPhaseGuard() {
        if (!armed_ || completed_ || !user_ || user_->IsProgLogout()) {
            return;
        }
        cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
        trace("expert compound failed after outcome RNG; disconnecting "
              "account=%d character=%d",
              user_->get_acc_id(), user_->getCurCharacNo());
        user_->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
    }

    void Arm() {
        armed_ = true;
    }

    void Complete() {
        completed_ = true;
    }

private:
    ExpertCompoundRandomPhaseGuard(
        const ExpertCompoundRandomPhaseGuard&);
    ExpertCompoundRandomPhaseGuard& operator=(
        const ExpertCompoundRandomPhaseGuard&);

    CUser* user_;
    bool armed_;
    bool completed_;
};

bool CanMultiplyItemCounts(
    const std::vector<std::pair<int, int> >& items,
    unsigned short multiplier) {
    if (multiplier == 0u) {
        return false;
    }
    for (std::vector<std::pair<int, int> >::const_iterator item =
             items.begin();
         item != items.end();
         ++item) {
        if (item->first < 0 || item->second <= 0 ||
            item->second > INT_MAX / static_cast<int>(multiplier)) {
            return false;
        }
    }
    return true;
}

bool PutDeletedItems(PacketGuard& packet, const std::vector<int>& items) {
    if (items.size() % 3u != 0u) {
        return false;
    }
    for (std::vector<int>::const_iterator it = items.begin();
         it != items.end();) {
        const int item_space = *it++;
        const int slot = *it++;
        const int count = *it++;
        if (packet.put_byte(item_space) != 1 ||
            packet.put_short(slot) != 1 ||
            packet.put_int(count) != 1) {
            return false;
        }
    }
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsOrdinaryCompoundResponse(const PacketGuard& packet) {
    PacketBuf* const storage = packet.get();
    return storage && storage->at(1) == ENUM_CMDPACKET_COMPOUND_ITEM &&
           storage->at(2) == 0;
}

bool PutCompoundResultItem(PacketGuard& packet,
                           int item_space,
                           int slot,
                           int item_id,
                           int add_info,
                           const Inven_Item& item) {
    if (packet.put_byte(item_space) != 1 ||
        packet.put_short(slot) != 1 ||
        packet.put_int(item_id) != 1 ||
        packet.put_int(add_info) != 1 ||
        packet.put_byte(item.GetUpgrade()) != 1 ||
        packet.put_short(item.avatar_select_) != 1 ||
        packet.put_byte(item.amplify_option_.getAbilityType()) != 1 ||
        packet.put_byte(item.amplify_option_.GetLock()) != 1 ||
        packet.put_short(item.amplify_option_.getAbilityValue()) != 1 ||
        packet.put_byte(item.seal_or_state_ != 0) != 1) {
        return false;
    }
    if (!IsOrdinaryCompoundResponse(packet)) {
        return false;
    }
    const int tail_result = packet.get()->put_compound_item_result_tail(item);
    return tail_result == 1 &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

struct EnchanterCardCompoundRule {
    EnchanterCardCompoundRule()
        : qualification(-1), expert_job_level(0), card_item_id(0),
          bead_item_id(0), success_rate(0), minimum_exp(0), maximum_exp(0) {}

    int qualification;
    int expert_job_level;
    int card_item_id;
    int bead_item_id;
    int success_rate;
    int minimum_exp;
    int maximum_exp;
    std::vector<std::pair<int, int> > materials;
};

// DNF12 card composition selects a rarity recipe by item id and a concrete
// monster-card stack by main-inventory slot.  Keep every cross-reference check
// ahead of both the random draws and the PreparedCompoundInventory mutation so
// a malformed PVF row cannot consume a card or material.
int PrepareEnchanterCardCompoundRule(CUser& user,
                                     CStackableItem& recipe,
                                     int recipe_item_id,
                                     short card_slot,
                                     EnchanterCardCompoundRule& output) {
    if (user.GetCurCharacExpertJobType() != 1 || recipe_item_id <= 0 ||
        recipe.get_index() != recipe_item_id || recipe.GetItemType() != 3 ||
        !recipe.recipe_info().flag_25 ||
        !recipe.recipe_info().pairs_0c.empty() || card_slot < 0) {
        return 19;
    }

    STExpertJobScript* const script =
        G_CDataManager()->GetExpertJobScript(1);
    const int current_exp = user.GetCurCharacExpertJobExp();
    if (!script || current_exp < 0) {
        return 19;
    }
    const int expert_job_level = static_cast<int>(
        script->GetLevel(static_cast<uint32_t>(current_exp)));
    if (expert_job_level <= 0) {
        return 19;
    }

    const STExpertJobScript::stSupplementalData& supplemental =
        static_cast<const STExpertJobScript&>(*script).GetSupplementalData();
    const STExpertJobScript::stRarityRecipeInfo* rarity_recipe = 0;
    int qualification = -1;
    for (std::map<int, STExpertJobScript::stRarityRecipeInfo>::const_iterator
             candidate = supplemental.rarity_recipes.begin();
         candidate != supplemental.rarity_recipes.end();
         ++candidate) {
        if (candidate->second.recipe_item_index != recipe_item_id) {
            continue;
        }
        if (rarity_recipe) {
            return 19;
        }
        qualification = candidate->first;
        rarity_recipe = &candidate->second;
    }
    if (!rarity_recipe || qualification < 0 || qualification >= 5 ||
        rarity_recipe->required_level <= 0) {
        return 19;
    }
    if (expert_job_level < rarity_recipe->required_level) {
        return 22;
    }

    const ENUM_EXPERT_JOB_TYPE enchanter_type =
        static_cast<ENUM_EXPERT_JOB_TYPE>(1);
    if (!recipe.isExpertJobUsable(enchanter_type,
                                  rarity_recipe->required_level) ||
        recipe.isExpertJobUsable(
            enchanter_type, rarity_recipe->required_level - 1) ||
        recipe.isExpertJobUsable(static_cast<ENUM_EXPERT_JOB_TYPE>(2),
                                 rarity_recipe->required_level) ||
        recipe.isExpertJobUsable(static_cast<ENUM_EXPERT_JOB_TYPE>(3),
                                 rarity_recipe->required_level) ||
        recipe.isExpertJobUsable(static_cast<ENUM_EXPERT_JOB_TYPE>(4),
                                 rarity_recipe->required_level)) {
        return 19;
    }
    if (recipe.recipe_info().pairs_18.empty() ||
        !user.getCurCharacSkillR() ||
        user.getCurCharacSkillR()->check_skill_list(
            user.get_charac_job(), recipe.recipe_info().pairs_18, 2) == 0) {
        return 22;
    }

    output.materials = recipe.recipe_info().pairs_00;
    if (output.materials.empty()) {
        return 19;
    }
    for (std::vector<std::pair<int, int> >::const_iterator material =
             output.materials.begin();
         material != output.materials.end();
         ++material) {
        CItem* const prototype = G_CDataManager()->find_item(material->first);
        if (material->first <= 0 || material->second <= 0 || !prototype ||
            !prototype->is_stackable() ||
            static_cast<CStackableItem*>(prototype)->get_sub_type() == 1) {
            return 19;
        }
    }

    CInventory* const inventory = user.getCurCharacInvenW();
    if (!inventory ||
        inventory->CheckValidSlot(static_cast<INVEN_TYPE>(1), card_slot) != 1) {
        return 19;
    }
    const Inven_Item selected_card = inventory->GetInvenSlot(1, card_slot);
    CItem* const card_item =
        G_CDataManager()->find_item(selected_card.item_id_);
    if (!selected_card.item_id_ || selected_card.item_category_ == 1 ||
        selected_card.get_add_info() < 1 || !card_item ||
        !card_item->is_stackable()) {
        return 19;
    }
    CStackableItem* const card = static_cast<CStackableItem*>(card_item);
    if (card->get_sub_type() != 1 || card->get_rarity() != qualification) {
        return 19;
    }
    const std::map<int, int>::const_iterator bead_mapping =
        rarity_recipe->bead_item_by_card_item.find(selected_card.item_id_);
    if (bead_mapping == rarity_recipe->bead_item_by_card_item.end() ||
        bead_mapping->second <= 0) {
        return 19;
    }
    CItem* const bead_item = G_CDataManager()->find_item(bead_mapping->second);
    if (!bead_item || !bead_item->is_stackable()) {
        return 19;
    }
    CStackableItem* const bead = static_cast<CStackableItem*>(bead_item);
    if (!bead->ContainsMonsterCardId(selected_card.item_id_)) {
        return 19;
    }

    const std::map<int,
                   STExpertJobScript::stMonsterCardExperienceRule>::const_iterator
        experience = supplemental.monster_card_exp_rules.find(expert_job_level);
    if (experience == supplemental.monster_card_exp_rules.end()) {
        return 19;
    }
    for (int rate_index = 0; rate_index < 5; ++rate_index) {
        if (experience->second.success_rates[rate_index] < 0 ||
            experience->second.success_rates[rate_index] > 100) {
            return 19;
        }
    }
    if (experience->second.extra_rate < 0 ||
        experience->second.extra_rate > 100 ||
        experience->second.minimum_exp < 0 ||
        experience->second.maximum_exp < experience->second.minimum_exp ||
        experience->second.maximum_exp - experience->second.minimum_exp ==
            INT_MAX) {
        return 19;
    }

    output.qualification = qualification;
    output.expert_job_level = expert_job_level;
    output.card_item_id = selected_card.item_id_;
    output.bead_item_id = bead_mapping->second;
    output.success_rate = experience->second.success_rates[qualification];
    output.minimum_exp = experience->second.minimum_exp;
    output.maximum_exp = experience->second.maximum_exp;
    return 0;
}

struct PreparedAvatarRemoval {
    PreparedAvatarRemoval()
        : slot(-1), key(0), delete_stream(0) {
        ipg_no[0] = 0;
    }

    Inven_Item item;
    int slot;
    int key;
    char ipg_no[24];
    Stream* delete_stream;
};

// The avatar-output form of CMD25 owns both inventory bytes and avatar-manager
// records.  Every DB stream and the new temporary key is prepared before the
// response is finalized; old manager rows are not removed until after the
// full-byte inventory compare-and-swap succeeds.
class PreparedAvatarComposition {
public:
    PreparedAvatarComposition()
        : user_(0), live_(0), manager_(0), output_stream_(0),
          output_temporary_key_(0), output_slot_(-1), ready_(false),
          committed_(false), published_(false) {
        expected_.SetInventoryMemory(&expected_memory_);
        desired_.SetInventoryMemory(&desired_memory_);
        output_ipg_no_[0] = 0;
        output_emblem_.init();
        output_expansion_.init();
    }

    ~PreparedAvatarComposition() {
        for (std::vector<PreparedAvatarRemoval>::iterator removal =
                 removals_.begin();
             removal != removals_.end();
             ++removal) {
            if (removal->delete_stream) {
                GlobalData::stream_pool()->Free(removal->delete_stream);
                removal->delete_stream = 0;
            }
        }
        if (output_stream_) {
            GlobalData::stream_pool()->Free(output_stream_);
            output_stream_ = 0;
        }
        if (!committed_ && output_temporary_key_ && manager_) {
            manager_->UnRegistNotAssignedAvatarItem(output_temporary_key_);
        }
    }

    int Prepare(CUser& user,
                int recipe_slot,
                unsigned short compound_count,
                const std::vector<std::pair<int, int> >& materials,
                const CItem& output) {
        user_ = &user;
        live_ = user.getCurCharacInvenW();
        manager_ = live_ ? live_->GetAvatarItemMgrW() : 0;
        if (!live_ || !manager_ ||
            !expected_.copy_transaction_state(*live_) ||
            !desired_.copy_transaction_state(expected_)) {
            return 17;
        }
        desired_.set_parent(0);
        effect_journal_.Clear();

        if (!DeleteInventorySlot(recipe_slot,
                                 compound_count,
                                 static_cast<eItemDelReason>(
                                     kCompoundDeleteReason))) {
            return 17;
        }
        for (std::vector<std::pair<int, int> >::const_iterator material =
                 materials.begin();
             material != materials.end();
             ++material) {
            CItem* const prototype =
                G_CDataManager()->find_item(material->first);
            if (!prototype) {
                continue;
            }
            if (prototype->vtable_->is_avatar_item(prototype)) {
                const int error = DeleteAvatarItem(material->first);
                if (error != 0) {
                    return error;
                }
            } else {
                const int slot = desired_.get_inven_slot_no(material->first);
                if (slot < 0 || !DeleteInventorySlot(
                                    slot,
                                    material->second,
                                    static_cast<eItemDelReason>(
                                        kCompoundDeleteReason))) {
                    return 17;
                }
            }
        }
        if (!PrepareOutputAvatar(output) ||
            !effect_journal_.Prepare(user)) {
            return 17;
        }
        ready_ = true;
        return 0;
    }

    const std::vector<item_command_protocol::CompoundDeletedItem>&
    deleted_items() const {
        return deleted_items_;
    }
    int output_slot() const { return output_slot_; }
    const Inven_Item& output_item() const { return output_item_; }

    bool Commit() {
        if (!ready_ || committed_ || published_ || !live_ || !manager_) {
            return false;
        }
        // RegistNotAssignedAvatarItem is the reservation half of this
        // transaction.  A competing owner may invalidate it while the
        // response is being built, so require the exact output key to remain
        // registered before publishing the desired inventory image.
        if (!output_temporary_key_ ||
            !manager_->GetIPGAgencyNo(output_temporary_key_)) {
            return false;
        }
        for (std::vector<PreparedAvatarRemoval>::const_iterator removal =
                 removals_.begin();
             removal != removals_.end();
             ++removal) {
            if (!manager_->GetIPGAgencyNo(removal->key)) {
                return false;
            }
        }
        if (!live_->commit_transaction_state(expected_, desired_)) {
            return false;
        }
        committed_ = true;
        return true;
    }

    void Publish() {
        if (!committed_ || published_ || !user_ || !manager_) {
            return;
        }
        effect_journal_.Publish(*user_);
        for (std::vector<PreparedAvatarRemoval>::iterator removal =
                 removals_.begin();
             removal != removals_.end();
             ++removal) {
            CUser_history_log(user_)->AvatarItemDel(
                removal->item.item_id_,
                removal->key,
                removal->ipg_no,
                static_cast<eAvatarItemDelReason>(kAvatarDeleteReason));
            (void)manager_->UnRegistItem(removal->key);
            if (removal->delete_stream) {
                GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q,
                                            removal->delete_stream);
                removal->delete_stream = 0;
            }
        }
        if (output_stream_) {
            GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, output_stream_);
            output_stream_ = 0;
        }
        CUser_history_log(user_)->AvatarItemAdd(
            output_item_.item_id_,
            -1,
            output_ipg_no_,
            static_cast<eAvatarItemAddReason>(2));
        published_ = true;
    }

private:
    bool DeleteInventorySlot(int slot,
                             int count,
                             eItemDelReason reason) {
        const Inven_Item before = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(1), slot);
        if (!before.item_id_ ||
            !lottery_transaction::PreviewDeleteInventoryItem(
                desired_,
                static_cast<INVEN_TYPE>(1),
                slot,
                count,
                reason,
                effect_journal_)) {
            return false;
        }
        item_command_protocol::CompoundDeletedItem row = {};
        row.item_space = 0u;
        row.slot = static_cast<uint16_t>(slot);
        row.deleted_count = static_cast<uint32_t>(
            before.item_category_ == 1 ? before.get_add_info() : count);
        deleted_items_.push_back(row);
        return true;
    }

    int DeleteAvatarItem(int item_id) {
        const int slot = desired_.get_avatar_slot_no(item_id);
        if (slot < 0 || user_->CheckItemLock(2, slot)) {
            return 213;
        }
        const Inven_Item before = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(2), slot);
        const char* const ipg_no = manager_->GetIPGAgencyNo(
            before.get_add_info());
        Inven_Item* const desired_row = desired_.GetInvenRef(2, slot);
        if (!before.item_id_ || !ipg_no || !desired_row) {
            return 22;
        }
        // This is a detached transaction image.  Do not call delete_item:
        // even with history disabled that owner may publish avatar/equipment
        // callbacks.  Reset only the shadow row and defer every external
        // avatar-manager/DB/history effect to Publish.
        Inven_Item empty;
        empty.reset();
        std::memcpy(desired_row, &empty, sizeof(*desired_row));

        PreparedAvatarRemoval removal;
        std::memcpy(&removal.item, &before, sizeof(removal.item));
        removal.slot = slot;
        removal.key = before.get_add_info();
        std::strncpy(removal.ipg_no, ipg_no, sizeof(removal.ipg_no) - 1u);
        removal.ipg_no[sizeof(removal.ipg_no) - 1u] = 0;
        removal.delete_stream =
            GlobalData::stream_pool()->Acquire("inventory.cpp", 8495);
        if (!removal.delete_stream) {
            return 17;
        }
        CStreamGuard guard(removal.delete_stream, false);
        *guard << 54;
        *guard << user_->GetUID();
        SIG_AVATAR_CHANGE_STAT* const payload =
            guard.GetInBuffer<SIG_AVATAR_CHANGE_STAT>();
        if (!payload) {
            GlobalData::stream_pool()->Free(removal.delete_stream);
            removal.delete_stream = 0;
            return 17;
        }
        payload->ui_id = static_cast<uint32_t>(removal.key);
        payload->stat_or_item_id.stat = 1;
        payload->slot = static_cast<uint8_t>(
            slot + oldsrv::config::kAvatarInventorySlotBase);
        payload->charac_or_loaded.charac_no = static_cast<uint32_t>(
            user_->get_charac_no(-1));
        removals_.push_back(removal);

        item_command_protocol::CompoundDeletedItem row = {};
        row.item_space = 1u;
        row.slot = static_cast<uint16_t>(slot);
        row.deleted_count = 1u;
        deleted_items_.push_back(row);
        return 0;
    }

    bool PrepareOutputAvatar(const CItem& output) {
        output_slot_ = -1;
        const int open_slots = desired_.get_avatar_inventory_open_slot_count();
        for (int slot = 0; slot < open_slots; ++slot) {
            const Inven_Item* const item = desired_.GetInvenRef(2, slot);
            if (item && !item->item_id_) {
                output_slot_ = slot;
                break;
            }
        }
        if (output_slot_ < 0) {
            return false;
        }

        output_emblem_.init();
        static_cast<const CEquipItem&>(output).getAvatarSocket(
            static_cast<char>(-1), output_emblem_);
        WongWork::CGenUniqueNo::genIPGNo(
            static_cast<WongWork::CGenUniqueNo::ENUM_IPGNO_TYPE>(7),
            static_cast<unsigned int>(user_->getCurCharacNo()),
            output_ipg_no_);
        output_temporary_key_ = manager_->RegistNotAssignedAvatarItem(
            output.getUsablePeriod(),
            OS_API::GetDateTimeTick(),
            output_ipg_no_,
            false,
            output_emblem_);
        if (!output_temporary_key_) {
            return false;
        }

        output_item_.reset();
        output_item_.item_id_ = output.get_index();
        output_item_.add_info_ = output_temporary_key_;
        output_item_.item_category_ = 8;
        output_item_.avatar_select_ = 0;
        output_item_.seal_or_state_ = 0;
        output_item_.extend_info_ = 0;
        output_item_.ResetItemAttr();
        if (desired_.insertAvatarIntoSpecificSlot(
                output_item_,
                output_slot_,
                static_cast<eAvatarItemAddReason>(2),
                false) != output_slot_) {
            return false;
        }
        output_item_ = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(2), output_slot_);

        output_expansion_.init();
        output_stream_ =
            GlobalData::stream_pool()->Acquire("inventory.cpp", 9056);
        if (!output_stream_) {
            return false;
        }
        CStreamGuard guard(output_stream_, false);
        *guard << 49;
        *guard << user_->GetUID();
        SIG_AVATAR_INSERT* const payload =
            guard.GetInBuffer<SIG_AVATAR_INSERT>();
        if (!payload) {
            return false;
        }
        payload->set(user_->get_charac_no(-1),
                     static_cast<uint32_t>(output_item_.item_id_),
                     output_slot_ + oldsrv::config::kAvatarInventorySlotBase,
                     manager_->GetExpireDate(output_temporary_key_),
                     false,
                     0,
                     output_ipg_no_,
                     0,
                     0);
        payload->setJewelSocket(output_emblem_);
        payload->expansion_info = output_expansion_;
        return true;
    }

    PreparedAvatarComposition(const PreparedAvatarComposition&);
    PreparedAvatarComposition& operator=(const PreparedAvatarComposition&);

    CUser* user_;
    CInventory* live_;
    WongWork::CAvatarItemMgr* manager_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    CInventory expected_;
    CInventory desired_;
    lottery_transaction::InventoryEffectJournal effect_journal_;
    std::vector<PreparedAvatarRemoval> removals_;
    std::vector<item_command_protocol::CompoundDeletedItem> deleted_items_;
    Stream* output_stream_;
    Inven_Item output_item_;
    stAvatarEmblemInfo_t output_emblem_;
    stAvatarExpansionInfo_t output_expansion_;
    char output_ipg_no_[24];
    int output_temporary_key_;
    int output_slot_;
    bool ready_;
    bool committed_;
    bool published_;
};

// Ordinary CMD25 recipes use the same full-byte expected/desired boundary,
// but do not own avatar-manager rows.  All history, money security logging and
// win-point mutation is journaled until the caller has finalized the complete
// variable-length response.
class PreparedCompoundInventory {
public:
    PreparedCompoundInventory()
        : user_(0), live_(0), expected_account_id_(0),
          expected_character_number_(0), expected_unique_id_(0),
          expected_user_state_(0), expected_expert_job_type_(0),
          expected_expert_job_exp_(0), initial_win_points_(0),
          projected_win_points_(0), ready_(false), committed_(false),
          published_(false) {
        expected_.SetInventoryMemory(&expected_memory_);
        desired_.SetInventoryMemory(&desired_memory_);
    }

    bool Begin(CUser& user) {
        user_ = &user;
        live_ = user.getCurCharacInvenW();
        if (!live_ || !expected_.copy_transaction_state(*live_) ||
            !desired_.copy_transaction_state(expected_)) {
            return false;
        }
        desired_.set_parent(0);
        expected_account_id_ = user.get_acc_id();
        expected_character_number_ = user.getCurCharacNo();
        expected_unique_id_ = user.get_unique_id();
        expected_user_state_ = user.GetUserState();
        expected_expert_job_type_ = user.GetCurCharacExpertJobType();
        expected_expert_job_exp_ = user.GetCurCharacExpertJobExp();
        initial_win_points_ = user.GetWinPoint();
        projected_win_points_ = initial_win_points_;
        effect_journal_.Clear();
        return true;
    }

    int DeleteEventItems(
        const std::vector<std::pair<int, int> >& items,
        bool& equipment_changed) {
        int row_count = 0;
        for (std::vector<std::pair<int, int> >::const_iterator requested =
                 items.begin();
             requested != items.end();
             ++requested) {
            const int item_id = requested->first;
            int remaining = requested->second;
            if (remaining <= 0) {
                return 0;
            }
            if (item_id == 0) {
                const unsigned int money = desired_.get_money();
                if (money < static_cast<unsigned int>(remaining)) {
                    return 0;
                }
                const unsigned int final_money =
                    money - static_cast<unsigned int>(remaining);
                desired_.set_money(final_money);
                effect_journal_.RecordMoneySubtract(
                    final_money,
                    static_cast<unsigned int>(remaining),
                    static_cast<unsigned int>(remaining),
                    kCompoundMoneySubReason);
                PushDeletedRow(0, 0, remaining);
                ++row_count;
                continue;
            }
            if (item_id == 2) {
                if (projected_win_points_ < remaining) {
                    return 0;
                }
                projected_win_points_ -= remaining;
                win_point_deletions_.push_back(remaining);
                PushDeletedRow(0, 2, remaining);
                ++row_count;
                continue;
            }

            const int item_type = desired_.GetItemType(item_id);
            if (!item_type) {
                return 0;
            }
            int start = 0;
            int end = 0;
            desired_.StartEndPos(
                static_cast<Inven_Item::ITEM_TYPE>(item_type), start, end);
            bool found = false;
            if (item_type == 1) {
                for (int slot = start; slot <= end && remaining > 0; ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(1, slot);
                    if (item && item->item_id_ == item_id) {
                        const int wire_value = item->get_add_info();
                        if (!DeleteInventoryItem(
                                static_cast<INVEN_TYPE>(1), slot, 1)) {
                            return 0;
                        }
                        PushDeletedRow(0, slot, wire_value);
                        ++row_count;
                        --remaining;
                    }
                }
                for (int slot = 3; slot <= 8 && remaining > 0; ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(1, slot);
                    if (item && item->item_id_ == item_id) {
                        const int wire_value = item->get_add_info();
                        if (!DeleteInventoryItem(
                                static_cast<INVEN_TYPE>(1), slot, 1)) {
                            return 0;
                        }
                        PushDeletedRow(0, slot, wire_value);
                        ++row_count;
                        --remaining;
                    }
                }
                for (int slot = 0;
                     slot <
                             oldsrv::config::kGenericMutableEquipmentSlotCount &&
                         remaining > 0;
                     ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(0, slot);
                    if (item && item->item_id_ == item_id) {
                        const int wire_value = item->get_add_info();
                        if (!DeleteInventoryItem(
                                static_cast<INVEN_TYPE>(0), slot, 1)) {
                            return 0;
                        }
                        if (slot <= 11) {
                            equipment_changed = true;
                        }
                        PushDeletedRow(3, slot, wire_value);
                        ++row_count;
                        --remaining;
                    }
                }
                found = remaining == 0;
            } else {
                for (int pass = 0; pass != 2 && !found; ++pass) {
                    const int first_slot = pass == 0 ? 3 : start;
                    const int last_slot = pass == 0 ? 8 : end;
                    for (int slot = first_slot; slot <= last_slot; ++slot) {
                        const Inven_Item* const item =
                            desired_.GetInvenRef(1, slot);
                        if (!item || item->item_id_ != item_id ||
                            item->get_add_info() < remaining) {
                            continue;
                        }
                        if (!DeleteInventoryItem(
                                static_cast<INVEN_TYPE>(1), slot, remaining)) {
                            return 0;
                        }
                        PushDeletedRow(0, slot, remaining);
                        ++row_count;
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                return 0;
            }
        }
        return row_count;
    }

    // Enchanter card recipes only consume ordinary stackable materials.  The
    // inventory preflight accepts a total spread across multiple stacks, so
    // the prepared image must consume that same total instead of requiring a
    // single slot to contain the complete recipe quantity.
    int DeleteStackableMaterials(
        const std::vector<std::pair<int, int> >& items) {
        int row_count = 0;
        for (std::vector<std::pair<int, int> >::const_iterator requested =
                 items.begin();
             requested != items.end();
             ++requested) {
            const int item_id = requested->first;
            int remaining = requested->second;
            const int item_type = desired_.GetItemType(item_id);
            if (item_id <= 0 || remaining <= 0 || item_type <= 1) {
                return 0;
            }

            int start = 0;
            int end = 0;
            desired_.StartEndPos(
                static_cast<Inven_Item::ITEM_TYPE>(item_type), start, end);
            for (int pass = 0; pass != 2 && remaining > 0; ++pass) {
                const int first_slot = pass == 0 ? 3 : start;
                const int last_slot = pass == 0 ? 8 : end;
                for (int slot = first_slot;
                     slot <= last_slot && remaining > 0;
                     ++slot) {
                    if (pass == 1 && slot >= 3 && slot <= 8) {
                        continue;
                    }
                    const Inven_Item* const item =
                        desired_.GetInvenRef(1, slot);
                    if (!item || item->item_id_ != item_id ||
                        item->item_category_ == 1 ||
                        item->get_add_info() <= 0) {
                        continue;
                    }
                    const int deleted_count = std::min(
                        remaining, item->get_add_info());
                    if (!DeleteInventoryItem(
                            static_cast<INVEN_TYPE>(1),
                            slot,
                            deleted_count)) {
                        return 0;
                    }
                    PushDeletedRow(0, slot, deleted_count);
                    ++row_count;
                    remaining -= deleted_count;
                }
            }
            if (remaining != 0) {
                return 0;
            }
        }
        return row_count;
    }

    bool DeleteRecipeSlot(int slot, unsigned short count) {
        const Inven_Item before = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(1), slot);
        if (!before.item_id_ ||
            !DeleteInventoryItem(static_cast<INVEN_TYPE>(1), slot, count)) {
            return false;
        }
        PushDeletedRow(0, slot, count);
        return true;
    }

    bool DeleteMainStackableSlot(int slot,
                                 int expected_item_id,
                                 int count) {
        const Inven_Item before = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(1), slot);
        if (expected_item_id <= 0 || count <= 0 ||
            before.item_id_ != expected_item_id ||
            before.item_category_ == 1 || before.get_add_info() < count ||
            !DeleteInventoryItem(static_cast<INVEN_TYPE>(1), slot, count)) {
            return false;
        }
        PushDeletedRow(0, slot, count);
        return true;
    }

    


int InsertEventItems(const std::vector<std::pair<int, int>>& items,
                     std::vector<int>& inserted_slots,
                     std::vector<size_t>& item_add_ordinals) {
  int inserted_count = 0;
  size_t next_item_add_ordinal = 0u;
  for (std::vector<std::pair<int, int>>::const_iterator requested = items.begin();
       requested != items.end();
       ++requested) {
    const int item_id = requested->first;
    const int requested_count = requested->second;
    if (requested_count < 0) {
      return -1;
    }
    if (item_id == 0) {
      if (requested_count > 0 && !carry_gold::CanMutateWallet(user_)) {
        return -1;
      }
      const unsigned int before = desired_.get_money();
      const int money_limit =
          carry_gold::LimitForUser(user_,
                                   G_CDataManager()->GetMoneyLimitPerLevel(
                                       user_->get_charac_level(), user_->get_acc_name()));
      const unsigned int available = before >= static_cast<unsigned int>(money_limit)
                                         ? 0u
                                         : static_cast<unsigned int>(money_limit) - before;
      const unsigned int actual = std::min(available, static_cast<unsigned int>(requested_count));
      const unsigned int final_money = before + actual;
      desired_.set_money(final_money);
      effect_journal_.RecordMoneyAdd(final_money, actual, kCompoundMoneyAddReason);
      PushInsertedRow(inserted_slots, 0, 0, static_cast<int>(actual));
      item_add_ordinals.push_back(kNoItemAddOrdinal);
      ++inserted_count;
      continue;
    }

    CItem* const prototype = G_CDataManager()->find_item(item_id);
    if (!prototype) {
      return -1;
    }
    if (prototype->is_stackable()) {
      if (requested_count <= 0) {
        return -1;
      }
      Inven_Item item;
      item.reset();
      item.item_id_ = item_id;
      item.set_add_info(requested_count);
      prototype->vtable_->make_item(prototype, item);
      const int slot = lottery_transaction::PreviewInsertInventoryItem(
          desired_, item, static_cast<eItemAddReason>(kCompoundItemAddReason), effect_journal_);
      if (slot < 0) {
        return -1;
      }
      PushInsertedRow(inserted_slots, slot, item.item_id_, item.get_add_info());
      item_add_ordinals.push_back(next_item_add_ordinal++);
      ++inserted_count;
      continue;
    }
    // Avatar outputs are owned by PreparedAvatarComposition.  The
    // DNF12 CN recipe-domain validator proves that neither the normal
    // nor fail-output tables contain a non-stackable creature result;
    // keep that unsupported domain closed rather than performing a
    // post-commit DB insertion.  Stackable creature/feed items were
    // already handled by the ordinary stackable branch above.
    if (prototype->vtable_->is_avatar_item(prototype) ||
        prototype->vtable_->is_creature_item(prototype)) {
      return -1;
    }

    for (int index = 0; index < requested_count; ++index) {
      Inven_Item item;
      item.reset();
      item.item_id_ = item_id;
      prototype->vtable_->make_item(prototype, item);
      const int slot = lottery_transaction::PreviewInsertInventoryItem(
          desired_, item, static_cast<eItemAddReason>(kCompoundItemAddReason), effect_journal_);
      if (slot < 0) {
        return -1;
      }
      PushInsertedRow(inserted_slots, slot, item.item_id_, item.get_add_info());
      item_add_ordinals.push_back(next_item_add_ordinal++);
      ++inserted_count;
    }
  }
  return inserted_count;
}


    const CInventory& desired_inventory() const { return desired_; }
    CInventory& mutable_desired_inventory() { return desired_; }
    bool UpdateItemAddSnapshot(size_t item_add_ordinal,
                               const Inven_Item& item) {
        return effect_journal_.UpdateItemAddSnapshot(item_add_ordinal, item);
    }
    const std::vector<item_command_protocol::CompoundDeletedItem>&
    deleted_items() const {
        return deleted_items_;
    }

    bool Prepare() {
        if (ready_ || !user_ || !live_ ||
            !effect_journal_.Prepare(*user_) ||
            !desired_.prepare_avatar_transaction_token(
                committed_avatar_token_)) {
            return false;
        }
        ready_ = true;
        return true;
    }

    // Allocation-free exact-live gate.  Card composition calls this for both
    // possible inventory images immediately before consuming its first RNG
    // sample, and Commit repeats the same gate for the selected image.
    bool MatchesLive() const {
        return ready_ && !committed_ && !published_ && user_ && live_ &&
               user_->getCurCharacInvenW() == live_ &&
               user_->get_acc_id() == expected_account_id_ &&
               user_->getCurCharacNo() == expected_character_number_ &&
               user_->get_unique_id() == expected_unique_id_ &&
               user_->GetUserState() == expected_user_state_ &&
               user_->GetCurCharacExpertJobType() ==
                   expected_expert_job_type_ &&
               user_->GetCurCharacExpertJobExp() ==
                   expected_expert_job_exp_ &&
               user_->GetWinPoint() == initial_win_points_ &&
               live_->transaction_state_equals(expected_);
    }

    bool Commit() {
        if (!MatchesLive() ||
            !live_->commit_prepared_transaction_state(
                expected_,
                desired_,
                committed_avatar_token_,
                replaced_avatar_manager_)) {
            return false;
        }
        committed_ = true;
        return true;
    }

    void Publish() {
        if (!committed_ || published_) {
            return;
        }
        effect_journal_.Publish(*user_);
        for (std::vector<int>::const_iterator value =
                 win_point_deletions_.begin();
             value != win_point_deletions_.end();
             ++value) {
            user_->UseWinPoint(*value, static_cast<eWPSubReason>(3));
        }
        published_ = true;
    }

private:
    bool DeleteInventoryItem(INVEN_TYPE inventory_type,
                             int slot,
                             int count) {
        if (count <= 0 ||
            desired_.CheckValidSlot(inventory_type, slot) != 1) {
            return false;
        }
        const Inven_Item before = desired_.GetInvenSlot(inventory_type, slot);
        Inven_Item* const desired_row = desired_.GetInvenRef(
            static_cast<int>(inventory_type), slot);
        if (!before.item_id_ || !desired_row ||
            (before.item_category_ != 1 && before.get_add_info() < count)) {
            return false;
        }
        Inven_Item after;
        std::memcpy(&after, &before, sizeof(after));
        if (before.item_category_ == 1 || before.get_add_info() == count) {
            after.reset();
        } else {
            after.set_add_info(before.get_add_info() - count);
        }
        // Pure shadow mutation: delete_item has owner callbacks even when its
        // history flag is false, so it is not a transaction planning API.
        std::memcpy(desired_row, &after, sizeof(*desired_row));
        if (before.item_category_ == 1) {
            effect_journal_.RecordItemDelete(
                inventory_type, 0, 1, before, kCompoundDeleteReason);
        } else if (before.get_add_info() == count) {
            effect_journal_.RecordItemDelete(
                inventory_type, 0, count, before, kCompoundDeleteReason);
        } else {
            effect_journal_.RecordItemDelete(
                inventory_type,
                after.get_add_info(),
                count,
                after,
                kCompoundDeleteReason);
        }
        if (after.item_id_ != before.item_id_) {
            effect_journal_.RecordEventWeaponRemoved(
                static_cast<unsigned int>(before.item_id_));
        }
        return true;
    }

    void PushDeletedRow(int item_space, int slot, int count) {
        item_command_protocol::CompoundDeletedItem row = {};
        row.item_space = static_cast<uint8_t>(item_space);
        row.slot = static_cast<uint16_t>(slot);
        row.deleted_count = static_cast<uint32_t>(count);
        deleted_items_.push_back(row);
    }

    static void PushInsertedRow(std::vector<int>& rows,
                                int slot,
                                int item_id,
                                int count) {
        rows.push_back(slot);
        rows.push_back(item_id);
        rows.push_back(count);
    }

    PreparedCompoundInventory(const PreparedCompoundInventory&);
    PreparedCompoundInventory& operator=(const PreparedCompoundInventory&);

    CUser* user_;
    CInventory* live_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    CInventory expected_;
    CInventory desired_;
    WongWork::CAvatarItemMgr committed_avatar_token_;
    WongWork::CAvatarItemMgr replaced_avatar_manager_;
    lottery_transaction::InventoryEffectJournal effect_journal_;
    std::vector<int> win_point_deletions_;
    std::vector<item_command_protocol::CompoundDeletedItem> deleted_items_;
    int expected_account_id_;
    int expected_character_number_;
    int expected_unique_id_;
    int expected_user_state_;
    int expected_expert_job_type_;
    int expected_expert_job_exp_;
    int initial_win_points_;
    int projected_win_points_;
    bool ready_;
    bool committed_;
    bool published_;
};

// Card composition has only two inventory/wire outcomes, but every possible
// expert-experience projection must own a stable address because the prepared
// plans are deliberately non-copyable.  Heap-own the large inventory images
// as well, so the fixed candidate set does not expand CUser's command stack.
class PreparedEnchanterCardCompoundCandidates {
public:
    PreparedEnchanterCardCompoundCandidates()
        : expert_plan_count_(0) {
        for (int index = 0;
             index < kEnchanterCardInventoryCandidateCount;
             ++index) {
            inventories_[index] = 0;
            responses_[index] = 0;
        }
        for (int index = 0;
             index <= kMaximumEnchanterCardExperienceOutcomes;
             ++index) {
            expert_plans_[index] = 0;
        }
    }

    ~PreparedEnchanterCardCompoundCandidates() {
        for (int index = 0;
             index <= kMaximumEnchanterCardExperienceOutcomes;
             ++index) {
            delete expert_plans_[index];
        }
        for (int index = 0;
             index < kEnchanterCardInventoryCandidateCount;
             ++index) {
            delete responses_[index];
            delete inventories_[index];
        }
    }

    bool Allocate(int success_experience_outcome_count) {
        if (success_experience_outcome_count <= 0 ||
            success_experience_outcome_count >
                kMaximumEnchanterCardExperienceOutcomes) {
            return false;
        }
        for (int index = 0;
             index < kEnchanterCardInventoryCandidateCount;
             ++index) {
            inventories_[index] =
                new (std::nothrow) PreparedCompoundInventory;
            responses_[index] = new (std::nothrow) PacketGuard;
            if (!inventories_[index] || !responses_[index] ||
                !responses_[index]->get()) {
                return false;
            }
        }

        expert_plan_count_ = success_experience_outcome_count + 1;
        for (int index = 0; index < expert_plan_count_; ++index) {
            expert_plans_[index] =
                new (std::nothrow) expert_job::PreparedExpertJobExpChange;
            if (!expert_plans_[index]) {
                return false;
            }
        }
        return true;
    }

    PreparedCompoundInventory* inventory(bool success) {
        return inventories_[success ? 1 : 0];
    }

    PacketGuard* response(bool success) {
        return responses_[success ? 1 : 0];
    }

    expert_job::PreparedExpertJobExpChange* expert_plan(int index) {
        return index >= 0 && index < expert_plan_count_
            ? expert_plans_[index] : 0;
    }

    int expert_plan_count() const { return expert_plan_count_; }

private:
    PreparedEnchanterCardCompoundCandidates(
        const PreparedEnchanterCardCompoundCandidates&);
    PreparedEnchanterCardCompoundCandidates& operator=(
        const PreparedEnchanterCardCompoundCandidates&);

    PreparedCompoundInventory*
        inventories_[kEnchanterCardInventoryCandidateCount];
    PacketGuard* responses_[kEnchanterCardInventoryCandidateCount];
    expert_job::PreparedExpertJobExpChange*
        expert_plans_[kMaximumEnchanterCardExperienceOutcomes + 1];
    int expert_plan_count_;
};

bool HaveSameCompoundDeletedRows(
    const std::vector<item_command_protocol::CompoundDeletedItem>& left,
    const std::vector<item_command_protocol::CompoundDeletedItem>& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (size_t index = 0u; index < left.size(); ++index) {
        if (left[index].item_space != right[index].item_space ||
            left[index].slot != right[index].slot ||
            left[index].deleted_count != right[index].deleted_count) {
            return false;
        }
    }
    return true;
}

int FailStopEnchanterCardCompound(CUser& user, const char* stage) {
    cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
    trace("enchanter card compound invariant failed after RNG; "
          "disconnecting stage=%s account=%d character=%d",
          stage ? stage : "unknown",
          user.get_acc_id(),
          user.getCurCharacNo());
    user.DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
    return 17;
}

int ProcessEnchanterCardCompound(
    CUser& user,
    CStackableItem& recipe,
    short card_slot,
    const EnchanterCardCompoundRule& rule,
    const std::vector<std::pair<int, int> >& materials) {
    const int initial_expert_exp = user.GetCurCharacExpertJobExp();
    const int64_t minimum_exp = static_cast<int64_t>(rule.minimum_exp);
    const int64_t maximum_exp = static_cast<int64_t>(rule.maximum_exp);
    const int64_t outcome_count_64 = maximum_exp - minimum_exp + 1;
    if (initial_expert_exp < 0 || minimum_exp < 0 ||
        maximum_exp < minimum_exp ||
        maximum_exp > static_cast<int64_t>(INT_MAX) - initial_expert_exp ||
        outcome_count_64 <= 0 ||
        outcome_count_64 > kMaximumEnchanterCardExperienceOutcomes) {
        return 19;
    }
    const int outcome_count = static_cast<int>(outcome_count_64);

    PreparedEnchanterCardCompoundCandidates candidates;
    if (!candidates.Allocate(outcome_count)) {
        return 17;
    }

    std::vector<std::pair<int, int> > bead_items;
    std::vector<int> success_inserted_slots;
    std::vector<size_t> success_item_add_ordinals;
    bead_items.reserve(1u);
    success_inserted_slots.reserve(3u);
    success_item_add_ordinals.reserve(1u);
    bead_items.push_back(std::make_pair(rule.bead_item_id, 1));

    PreparedCompoundInventory* const failure_inventory =
        candidates.inventory(false);
    PreparedCompoundInventory* const success_inventory =
        candidates.inventory(true);
    if (!failure_inventory || !success_inventory ||
        !failure_inventory->Begin(user) ||
        !success_inventory->Begin(user)) {
        return 17;
    }

    const int failure_material_rows =
        failure_inventory->DeleteStackableMaterials(materials);
    const int success_material_rows =
        success_inventory->DeleteStackableMaterials(materials);
    if ((!materials.empty() &&
         (failure_material_rows <= 0 || success_material_rows <= 0)) ||
        !failure_inventory->DeleteMainStackableSlot(
            card_slot, rule.card_item_id, 1) ||
        !success_inventory->DeleteMainStackableSlot(
            card_slot, rule.card_item_id, 1) ||
        !HaveSameCompoundDeletedRows(failure_inventory->deleted_items(),
                                     success_inventory->deleted_items())) {
        return 17;
    }

    // The success image is always previewed, even if the eventual roll fails.
    // Thus a full bag cannot consume a random sample and cannot turn a failed
    // roll into a material-consuming operation that had no viable success path.
    const int inserted = success_inventory->InsertEventItems(
        bead_items, success_inserted_slots, success_item_add_ordinals);
    if (inserted < 0) {
        return 4;
    }
    if (inserted != 1 || success_inserted_slots.size() != 3u ||
        success_item_add_ordinals.size() != 1u) {
        return 17;
    }

    const int success_slot = success_inserted_slots[0];
    const Inven_Item success_output =
        success_inventory->desired_inventory().GetInvenSlot(
            static_cast<INVEN_TYPE>(1), success_slot);
    if (success_output.item_id_ != rule.bead_item_id ||
        success_output.item_category_ == 1 ||
        success_output.get_add_info() < 1 ||
        success_inserted_slots[1] != rule.bead_item_id ||
        success_inserted_slots[2] != 1) {
        return 17;
    }

    if (!failure_inventory->Prepare() || !success_inventory->Prepare()) {
        return 17;
    }

    item_command_protocol::ExpertJobCompoundAttemptedItem attempted_row = {};
    attempted_row.item_id = static_cast<uint32_t>(rule.bead_item_id);
    attempted_row.base_count = 1u;

    item_command_protocol::CompoundAddedItem added_row = {};
    added_row.item_space = 0u;
    added_row.slot = static_cast<uint16_t>(success_slot);
    added_row.item_id = static_cast<uint32_t>(rule.bead_item_id);
    added_row.add_info = 1u;
    added_row.upgrade = static_cast<uint8_t>(success_output.GetUpgrade());
    added_row.avatar_select = success_output.avatar_select_;
    added_row.amplify_type = static_cast<uint8_t>(
        success_output.amplify_option_.getAbilityType());
    added_row.amplify_lock = static_cast<uint8_t>(
        success_output.amplify_option_.GetLock());
    added_row.amplify_value = static_cast<uint16_t>(
        success_output.amplify_option_.getAbilityValue());
    added_row.seal_state = success_output.seal_or_state_ != 0 ? 1u : 0u;
    added_row.item_tail = &success_output;

    PacketGuard* const failure_response = candidates.response(false);
    PacketGuard* const success_response = candidates.response(true);
    const std::vector<item_command_protocol::CompoundDeletedItem>&
        failure_deleted_rows = failure_inventory->deleted_items();
    const std::vector<item_command_protocol::CompoundDeletedItem>&
        success_deleted_rows = success_inventory->deleted_items();
    if (!failure_response || !success_response ||
        !item_command_protocol::BuildExpertJobCompoundSuccess(
            *failure_response->get(),
            &attempted_row,
            1u,
            0u,
            1u,
            0u,
            failure_deleted_rows.empty() ? 0 : &failure_deleted_rows[0],
            failure_deleted_rows.size(),
            0,
            0u) ||
        !item_command_protocol::BuildExpertJobCompoundSuccess(
            *success_response->get(),
            &attempted_row,
            1u,
            1u,
            0u,
            0u,
            success_deleted_rows.empty() ? 0 : &success_deleted_rows[0],
            success_deleted_rows.size(),
            &added_row,
            1u) ||
        !failure_response->get()->is_finallized() ||
        !success_response->get()->is_finallized()) {
        return 17;
    }

    // Candidate zero is the consumed-but-failed outcome.  The remaining
    // stable-address plans enumerate the complete inclusive experience range.
    for (int index = 0; index < candidates.expert_plan_count(); ++index) {
        expert_job::PreparedExpertJobExpChange* const plan =
            candidates.expert_plan(index);
        const int requested_exp = index == 0
            ? initial_expert_exp
            : initial_expert_exp + rule.minimum_exp + index - 1;
        if (!plan ||
            !expert_job::PrepareExpertJobExpChange(
                &user, requested_exp, true, *plan) ||
            !expert_job::VerifyExpertJobExpChange(&user, *plan)) {
            return 19;
        }
    }

    // Final allocation-free gate: both inventory outcomes and every forced
    // NOTI205/recipe projection still match the same live command owner.
    if (!failure_inventory->MatchesLive() ||
        !success_inventory->MatchesLive()) {
        return 17;
    }
    for (int index = 0; index < candidates.expert_plan_count(); ++index) {
        if (!expert_job::CanCommitExpertJobExpChange(
                &user, *candidates.expert_plan(index))) {
            return 17;
        }
    }

    // Exactly one success roll.  Experience consumes exactly one further RNG
    // sample only on success; modulo contains the legacy helper's rare
    // inclusive-limit return without rerolling or leaving the candidate set.
    const unsigned int success_roll = get_rand_int(100);
    const bool succeeded =
        static_cast<int>(success_roll % 100u) < rule.success_rate;
    int selected_expert_plan_index = 0;
    if (succeeded) {
        const unsigned int experience_roll = get_rand_int(outcome_count);
        selected_expert_plan_index = 1 + static_cast<int>(
            experience_roll % static_cast<unsigned int>(outcome_count));
    }

    PreparedCompoundInventory* const selected_inventory =
        candidates.inventory(succeeded);
    PacketGuard* const selected_response = candidates.response(succeeded);
    expert_job::PreparedExpertJobExpChange* const selected_expert_plan =
        candidates.expert_plan(selected_expert_plan_index);
    if (!selected_inventory || !selected_response || !selected_expert_plan ||
        !selected_inventory->MatchesLive() ||
        !expert_job::CanCommitExpertJobExpChange(
            &user, *selected_expert_plan)) {
        return FailStopEnchanterCardCompound(user, "selected-live-cas");
    }
    if (!selected_inventory->Commit()) {
        return FailStopEnchanterCardCompound(user, "inventory-commit");
    }
    if (!expert_job::CommitExpertJobExpChange(
            &user, *selected_expert_plan)) {
        return FailStopEnchanterCardCompound(user, "expert-commit");
    }

    selected_inventory->Publish();
    if (succeeded) {
        GetInstanceExpertJobStatistic()->increaseItemCount(
            static_cast<ENUM_EXPERT_JOB_TYPE>(
                user.GetCurCharacExpertJobType()),
            rule.bead_item_id,
            1);
        GetInstanceCubeStatistic()->collectCubeStatistics(
            rule.bead_item_id,
            1,
            &user,
            static_cast<CUBE_STATISTIC_FIELD>(3));
    }
    user._onCompoundItem(recipe.get_index());
    HistoryLog::WriteComposition(user.history_stream(), recipe.get_index());

    if (!user.Send(*selected_response)) {
        return FailStopEnchanterCardCompound(user, "cmd238-response");
    }
    if (!expert_job::PublishPreparedExpertJobInfo(
            &user, *selected_expert_plan)) {
        return FailStopEnchanterCardCompound(user, "noti205");
    }
    if (!expert_job::PublishPreparedExpertJobNotifications(
            &user, *selected_expert_plan)) {
        return FailStopEnchanterCardCompound(
            user, "expert-notifications");
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x8670E38
// IDA_NAME: _ZN5CUser14_GetRecipeItemEmbRi
// DEMANGLED: CUser::_GetRecipeItem(unsigned long,bool,int &)
CStackableItem* CUser::_GetRecipeItem(unsigned long recipe_slot,
                                      bool avatar_recipe,
                                      int& recipe_add_info) {
    CItem* item = 0;
    if (avatar_recipe) {
        item = G_CDataManager()->find_item(static_cast<int>(recipe_slot));
    } else {
        const Inven_Item recipe = getCurCharacInvenR()->GetInvenSlot(
            1, static_cast<int>(recipe_slot));
        if (!recipe.item_id_) {
            return 0;
        }
        recipe_add_info = recipe.get_add_info();
        item = G_CDataManager()->find_item(recipe.item_id_);
    }
    if (!item || !item->is_stackable()) {
        return 0;
    }
    CStackableItem* const recipe = static_cast<CStackableItem*>(item);
    return recipe->GetItemType() == 3 ? recipe : 0;
}

// IDA_EA: 0x8670F1E
// IDA_NAME: _ZN5CUser19_CheckCompoundSkillEPK14CStackableItemb
// DEMANGLED: CUser::_CheckCompoundSkill(CStackableItem const*,bool)
bool CUser::_CheckCompoundSkill(const CStackableItem* recipe,
                                bool avatar_recipe) {
    const RecipeInfo& info = recipe->recipe_info();
    if (info.flag_24 && !isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(7))) {
        return false;
    }

    // IDA 0x8670F1E stores `check_skill_list(...) ^ 1` and then negates that
    // byte for the ordinary-recipe return, so the original success contract
    // is a non-zero check_skill_list result.
    const bool has_required_skill =
        getCurCharacSkillR()->check_skill_list(get_charac_job(),
                                                info.pairs_18,
                                                2) != 0;
    if (!info.flag_25) {
        return avatar_recipe || has_required_skill;
    }
    if (!has_required_skill) {
        return false;
    }
    return expert_job::CExpertJob::IsLearnRecipe(this, recipe);
}

// IDA_EA: 0x8671EB2
// IDA_NAME: _ZN5CUser14copyItemOptionER10Inven_ItemS1_
// DEMANGLED: CUser::copyItemOption(Inven_Item &,Inven_Item &)
int CUser::copyItemOption(Inven_Item& output, Inven_Item& material) {
    output.SetUpgrade(static_cast<uint8_t>(material.GetUpgrade()));
    output.set_add_info(material.get_add_info());
    output.upgrade_separate_.bits_ =
        static_cast<uint8_t>((material.upgrade_separate_.bits_ & 0x1fu) |
                             (output.upgrade_separate_.bits_ & 0xe0u));
    output.amplify_option_ = material.amplify_option_;
    output.extend_info_ = material.extend_info_;
    return LogHistory("Compound+,%u,%d,%d,%d,%d,%d,%d,%d,",
                      static_cast<unsigned int>(output.item_id_),
                      output.GetUpgrade(),
                      output.get_add_info(),
                      output.upgrade_separate_.bits_ & 0x1f,
                      output.extend_info_,
                      output.amplify_option_.getAbilityType(),
                      output.amplify_option_.getAbilityValue(),
                      output.amplify_option_.GetLock());
}

// IDA_EA: 0x8682082
// IDA_NAME: _ZNK5CUser18getCompoundUpgradeEPK14CStackableItem16stEquipCondition
// DEMANGLED: CUser::getCompoundUpgrade(CStackableItem const*,stEquipCondition)const
int CUser::getCompoundUpgrade(const CStackableItem* recipe,
                              stEquipCondition condition) const {
    const ServerParameterScript* const server_parameter =
        G_CDataManager()->get_server_parameter_script();
    const bool use_second_table = recipe->IsUse2ndUpgradeTableRecipe();
    const bool amplified_material = condition.has_amplify_option != 0;
    const CompoundUpgradeRateRow& rates =
        server_parameter->get_recipe_compound_upgrade_rates(
            use_second_table,
            amplified_material,
            condition.equipment_upgrade);
    if (use_second_table) {
        if (amplified_material) {
            cMyTrace trace(
                "int CUser::getCompoundUpgrade(const CStackableItem*, stEquipCondition) const",
                34539, 0);
            trace("RECIPE LOG : (Item:%u)AmplifyTable2nd", recipe->get_index());
        } else {
            cMyTrace trace(
                "int CUser::getCompoundUpgrade(const CStackableItem*, stEquipCondition) const",
                34533, 0);
            trace("RECIPE LOG : (Item:%u)UpgradeTable2nd", recipe->get_index());
        }
    } else if (amplified_material) {
        cMyTrace trace(
            "int CUser::getCompoundUpgrade(const CStackableItem*, stEquipCondition) const",
            34554, 0);
        trace("RECIPE LOG : (Item:%u)AmplifyTable", recipe->get_index());
    } else {
        cMyTrace trace(
            "int CUser::getCompoundUpgrade(const CStackableItem*, stEquipCondition) const",
            34548, 0);
        trace("RECIPE LOG : (Item:%u)UpgradeTable", recipe->get_index());
    }

    const unsigned int raw_random_value = get_rand_int(10000);
    const int random_value = static_cast<int>(raw_random_value % 10000u);
    int cumulative_rate = 0;
    for (int upgrade = 0; upgrade <= 31; ++upgrade) {
        cumulative_rate += rates.rates[upgrade];
        if (cumulative_rate > random_value) {
            return upgrade;
        }
    }
    return 0;
}

// IDA_EA: 0x867306E
// IDA_NAME: _ZN5CUser24setRecipeEqiupmentOptionER10Inven_Item16stEquipConditioniPK14CStackableItemi
// DEMANGLED: CUser::setRecipeEqiupmentOption(Inven_Item &,stEquipCondition,int,CStackableItem const*,int)
void CUser::setRecipeEqiupmentOption(Inven_Item& output,
                                     stEquipCondition condition,
                                     int output_slot,
                                     const CStackableItem* recipe,
                                     int output_type) {
    CItem* const item = G_CDataManager()->find_item(output.item_id_);
    if (!item || output.item_category_ != 1 ||
        condition.equipment_upgrade > 31) {
        return;
    }

    const int upgrade = output_type == 11 ? 0 :
        getCompoundUpgrade(recipe, condition);
    if (condition.has_amplify_option) {
        output.amplify_option_.assign(condition.amplify_ability_type,
                                      condition.amplify_ability_value);
        output.amplify_option_.identify();
    }
    output.SetUpgrade(static_cast<uint8_t>(upgrade));
    output.seal_or_state_ =
        condition.sealed == 1 &&
        (item->GetAttachType() == 3 || item->GetAttachType() == 4);
    if (item->GetAttachType() == 3) {
        output.SetReSealCount(condition.reseal_count);
    }
    getCurCharacInvenW()->update_item(static_cast<INVEN_TYPE>(1),
                                      output_slot,
                                      output);
}

// IDA_EA: 0x8692F62
// IDA_NAME: _ZN5CUser21compoundSystemMessageERK10Inven_Item
// DEMANGLED: CUser::compoundSystemMessage(Inven_Item const&)
void CUser::compoundSystemMessage(const Inven_Item& item) {
    PacketGuard packet;
    packet.put_header(0, kCompoundBroadcastPacket);
    packet.put_byte(12);
    packet.put_short(get_unique_id());
    packet.put_int(item.getKey());
    packet.put_byte(item.GetUpgrade());
    packet.finalize(true);
    G_GameWorld()->send_all(packet);
}

// IDA_EA: 0x869304E
// IDA_NAME: _ZN5CUser20compoundGuildMessageERK10Inven_Item
// DEMANGLED: CUser::compoundGuildMessage(Inven_Item const&)
char CUser::compoundGuildMessage(const Inven_Item& item) {
    CItem* const prototype = G_CDataManager()->find_item(item.getKey());
    if (!prototype) {
        return 0;
    }

    char message[120] = {};
    std::strcpy(message, getCurCharacName());
    // IDA rodata aS_58 is exactly "%s".  The old body still evaluates the
    // item name and upgrade arguments before passing them to sprintf.
    const char* const item_name = prototype->GetItemName();
    const int upgrade = item.GetUpgrade();
    (void)item_name;
    (void)upgrade;
    std::sprintf(message, "%s", getCurCharacName(), upgrade, item_name);

    CGuildServerProxy* const proxy =
        GlobalData::s_guild_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(GetServerGroup()));
    return static_cast<char>(proxy->SendGuildBoardWrite(
        message,
        0,
        getCurCharacNo(),
        -1,
        -1,
        get_charac_guildkey()));
}

// IDA_EA: 0x8671102
// IDA_NAME: _ZN5CUser17_ProcCompoundCoreERKSt6vectorISt4pairIiiESaIS2_EERS4_RS0_IiSaIiEEibP11PacketGuardRbt16stEquipConditionP14CStackableItemR10Inven_Item
// DEMANGLED: CUser::_ProcCompoundCore(std::vector<std::pair<int,int> > const&,std::vector<std::pair<int,int> >&,std::vector<int>&,int,bool,PacketGuard*,bool&,unsigned short,stEquipCondition,CStackableItem*,Inven_Item&)
int CUser::_ProcCompoundCore(
    const std::vector<std::pair<int, int> >& materials,
    std::vector<std::pair<int, int> >& results,
    std::vector<int>& changed_slots,
    int recipe_slot,
    bool avatar_recipe,
    PacketGuard* packet,
    bool& equipment_changed,
    unsigned short compound_count,
    stEquipCondition condition,
    CStackableItem* recipe,
    Inven_Item& material) {
    if (!packet || !packet->get()) {
        return 0;
    }
    std::vector<int> deleted_slots;
    std::vector<int> inserted_slots;
    const int deleted = getCurCharacInvenW()->delete_event_items(
        materials,
        deleted_slots,
        equipment_changed,
        static_cast<eMoneySubReason>(kCompoundMoneySubReason),
        static_cast<eItemDelReason>(kCompoundDeleteReason),
        avatar_recipe);
    if (!deleted) {
        return 0;
    }

    if (avatar_recipe) {
        if (packet->put_byte(deleted) != 1) {
            return 0;
        }
    } else {
        // The target byte is a row count, not the recipe stack quantity.
        // One recipe row follows, regardless of compound_count.
        if (deleted >= UCHAR_MAX || packet->put_byte(deleted + 1) != 1) {
            return 0;
        }
        if (getCurCharacInvenW()->delete_item(
                static_cast<INVEN_TYPE>(1), recipe_slot, compound_count,
                static_cast<eItemDelReason>(kCompoundDeleteReason), true) != 1) {
            return 0;
        }
        if (packet->put_byte(0) != 1 ||
            packet->put_short(recipe_slot) != 1 ||
            packet->put_int(compound_count) != 1) {
            return 0;
        }
    }
    if (!PutDeletedItems(*packet, deleted_slots)) {
        return 0;
    }

    const bool succeeded = isSuccessCompound(recipe->recipe_info().value_34);
    if (!succeeded) {
        const_cast<RecipeInfo&>(recipe->recipe_info()).changeOutput(results);
    }
    if (succeeded || !results.empty()) {
        const int inserted = getCurCharacInvenW()->insert_event_items(
            results,
            inserted_slots,
            static_cast<eMoneyAddReason>(kCompoundMoneyAddReason),
            static_cast<eItemAddReason>(kCompoundItemAddReason),
            false,
            "",
            "");
        if (inserted < 0 || inserted > UCHAR_MAX ||
            packet->put_byte(inserted) != 1) {
            return 0;
        }
        if (inserted != static_cast<int>(results.size())) {
            return 0;
        }

        for (std::vector<int>::const_iterator it = inserted_slots.begin();
             it != inserted_slots.end();) {
            const int slot = *it++;
            const int item_id = *it++;
            const int item_count = *it++;
            Inven_Item output = getCurCharacInvenR()->GetInvenSlot(1, slot);
            CItem* const output_item = G_CDataManager()->find_item(output.item_id_);
            if (output.item_category_ == 1 && output_item) {
                if (condition.has_equipment_material) {
                    if (succeeded) {
                        if (recipe->recipe_info().value_3c == 1) {
                            copyItemOption(output, material);
                        } else {
                            setRecipeEqiupmentOption(
                                output,
                                condition,
                                slot,
                                recipe,
                                output_item->vtable_->get_item_type(output_item));
                        }
                        if (recipe->recipe_info().value_38) {
                            compoundSystemMessage(output);
                            compoundGuildMessage(output);
                        }
                    } else if (recipe->recipe_info().value_3c == 1) {
                        copyItemOption(output, material);
                    }
                    getCurCharacInvenW()->update_item(
                        static_cast<INVEN_TYPE>(1), slot, output);
                } else if (output_item->get_rarity() != 5 &&
                           output_item->vtable_->get_item_type(output_item) != 11 &&
                           recipe_progression::HasConfiguredMinimum(recipe->GetNeedLevel())) {
                    CItemMakingSkill* const skill =
                        static_cast<CItemMakingSkill*>(GetCharacExpandData(
                            static_cast<ENUM_CHARAC_EXPAND_TYPE>(10)));
                    const int skill_level =
                        skill->GetItemMakingSkillLevel(recipe, this);
                    stItemMakingSkill* const table =
                        G_CDataManager()->GetItemMakingSkill();
                    const std::map<int, stUpgradeWithCompound>::const_iterator
                        rule = table->upgrade_with_compound.find(skill_level);
                    if (rule == table->upgrade_with_compound.end()) {
                        return 0;
                    }
                    int upgrade = 0;
                    if (!recipe->recipe_info().flag_25) {
                        if (get_rand_int(10000) >= rule->second.compound_exp) {
                            upgrade = rule->second.min_upgrade_value +
                                get_rand_int(rule->second.upgrade_range) / 1000;
                        } else {
                            upgrade = rule->second.min_compound_value +
                                get_rand_int(rule->second.compound_range) / 1000;
                        }
                    }
                    if (upgrade >= 32) {
                        upgrade = 0;
                    }
                    output.SetUpgrade(static_cast<uint8_t>(upgrade));
                    if (output.GetUpgrade()) {
                        getCurCharacInvenW()->update_item(
                            static_cast<INVEN_TYPE>(1), slot, output);
                    }
                }
            }
            changed_slots.push_back(slot);
            if (!PutCompoundResultItem(*packet,
                                       0,
                                       slot,
                                       item_id,
                                       item_count,
                                       output)) {
                return 0;
            }
            if (avatar_recipe) {
                GetInstanceCubeStatistic()->collectCubeStatistics(
                    item_id, item_count, this,
                    static_cast<CUBE_STATISTIC_FIELD>(3));
            }
        }
    } else {
        if (packet->put_byte(0) != 1) {
            return 0;
        }
    }
    return packet->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE ? 1 : 0;
}

// IDA_EA: 0x868C45E
// IDA_NAME: _ZN5CUser27is_recipe_items_avatar_typeERKSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: CUser::is_recipe_items_avatar_type(std::vector<std::pair<int,int> > const&)
int CUser::is_recipe_items_avatar_type(
    const std::vector<std::pair<int, int> >& items) {
    for (std::vector<std::pair<int, int> >::const_iterator it = items.begin();
         it != items.end();
         ++it) {
        CItem* const item = G_CDataManager()->find_item(it->first);
        if (item && item->vtable_->is_avatar_item(item)) {
            return 1;
        }
    }
    return 0;
}

// IDA_EA: 0x868C4F4
// IDA_NAME: _ZN5CUser27process_recipe_avatar_itemsEibtiPK14CStackableItem
// DEMANGLED: CUser::process_recipe_avatar_items(int,bool,unsigned short,int,CStackableItem const*)
int CUser::process_recipe_avatar_items(int recipe_slot,
                                       bool avatar_recipe,
                                       unsigned short compound_count,
                                       int command_id,
                                       const CStackableItem* recipe) {
    if (!recipe || avatar_recipe || recipe->recipe_info().pairs_0c.size() > 1) {
        return avatar_recipe ? 19 : 17;
    }

    std::vector<std::pair<int, int> > materials(recipe->recipe_info().pairs_00);
    std::vector<std::pair<int, int> > outputs(recipe->recipe_info().pairs_0c);
    std::vector<int> changes;
    CInventory preview;
    InventoryMemory preview_memory;
    preview.SetInventoryMemory(&preview_memory);
    preview.setCopy(*getCurCharacInvenRefR());
    if (preview.delete_item(static_cast<INVEN_TYPE>(1), recipe_slot,
                            compound_count,
                            static_cast<eItemDelReason>(kCompoundDeleteReason),
                            false) != 1) {
        return 17;
    }
    changes.push_back(0);
    changes.push_back(recipe_slot);
    changes.push_back(compound_count);

    for (std::vector<std::pair<int, int> >::const_iterator it = materials.begin();
         it != materials.end();
         ++it) {
        CItem* const material = G_CDataManager()->find_item(it->first);
        if (!material) {
            continue;
        }
        if (material->vtable_->is_avatar_item(material)) {
            const int slot = preview.get_avatar_slot_no(it->first);
            if (slot == -1 || CheckItemLock(2, slot)) {
                return 213;
            }
            changes.push_back(1);
            changes.push_back(slot);
            changes.push_back(1);
        } else {
            const int slot = preview.get_inven_slot_no(it->first);
            if (slot == -1) {
                return 213;
            }
            std::vector<std::pair<int, int> > one_item(1, *it);
            if (!preview.tryDeleteEventItems(one_item)) {
                return 17;
            }
            changes.push_back(0);
            changes.push_back(slot);
            changes.push_back(it->second);
        }
    }

    CItem* const output = G_CDataManager()->find_item(outputs[0].first);
    if (!output) {
        return 17;
    }

    if (command_id == ENUM_CMDPACKET_COMPOUND_ITEM) {
        PreparedAvatarComposition transaction;
        const int prepare_error = transaction.Prepare(
            *this, recipe_slot, compound_count, materials, *output);
        if (prepare_error != 0) {
            return prepare_error;
        }

        const Inven_Item& added = transaction.output_item();
        item_command_protocol::CompoundAddedItem added_row = {};
        added_row.item_space = 1u;
        added_row.slot = static_cast<uint16_t>(transaction.output_slot());
        added_row.item_id = static_cast<uint32_t>(added.item_id_);
        added_row.add_info = static_cast<uint32_t>(added.get_add_info());
        added_row.upgrade = static_cast<uint8_t>(added.GetUpgrade());
        added_row.avatar_select = added.avatar_select_;
        added_row.amplify_type = static_cast<uint8_t>(
            added.amplify_option_.getAbilityType());
        added_row.amplify_lock = static_cast<uint8_t>(
            added.amplify_option_.GetLock());
        added_row.amplify_value = static_cast<uint16_t>(
            added.amplify_option_.getAbilityValue());
        added_row.seal_state = added.seal_or_state_ != 0 ? 1u : 0u;
        added_row.item_tail = &added;

        const std::vector<item_command_protocol::CompoundDeletedItem>&
            deleted = transaction.deleted_items();
        PacketGuard response;
        PacketBuf* const response_packet = response.get();
        if (!response_packet ||
            !item_command_protocol::BuildCompoundItemSuccess(
                *response_packet,
                deleted.empty() ? 0 : &deleted[0],
                deleted.size(),
                &added_row,
                1u)) {
            return 17;
        }
        if (!transaction.Commit()) {
            return 17;
        }
        transaction.Publish();
        Send(response);
        SendUpdateItemList(static_cast<eSendTarget>(1),
                           static_cast<ENUM_ITEMSPACE>(1),
                           transaction.output_slot());
        HistoryLog::WriteComposition(history_stream(), recipe->get_index());
        return 0;
    }

    CInventory* const inventory = getCurCharacInvenW();
    for (std::vector<int>::const_iterator it = changes.begin();
         it != changes.end();) {
        const int kind = *it++;
        const int slot = *it++;
        const int count = *it++;
        if (kind == 1) {
            const Inven_Item avatar = getCurCharacInvenR()->GetInvenSlot(2, slot);
            if (inventory->delete_item(static_cast<INVEN_TYPE>(2), slot, 1,
                                       static_cast<eItemDelReason>(kAvatarDeleteReason),
                                       true) != 1) {
                return 22;
            }
            inventory->GetAvatarItemMgrW()->UnRegistItem(avatar.add_info_);
            inventory->SendAvatarEvent(
                54,
                avatar.add_info_,
                1,
                slot + oldsrv::config::kAvatarInventorySlotBase,
                0);
        } else if (inventory->delete_item(static_cast<INVEN_TYPE>(1), slot,
                                          count,
                                          static_cast<eItemDelReason>(kCompoundDeleteReason),
                                          true) != 1) {
            return 17;
        }
    }

    char ipg_no[24] = {};
    const char* const unique_no = WongWork::CGenUniqueNo::genIPGNo(
        static_cast<WongWork::CGenUniqueNo::ENUM_IPGNO_TYPE>(7),
        getCurCharacNo(),
        ipg_no);
    const int output_slot = inventory->AddAvatarItem(
        output->get_index(), output->getUsablePeriod(), false, 0, -1, unique_no,
        static_cast<eAvatarItemAddReason>(2), false, 0);
    if (output_slot == -1) {
        return 4;
    }

    const Inven_Item added = getCurCharacInvenR()->GetInvenSlot(2, output_slot);
    PacketGuard packet;
    if (changes.size() / 3u > UCHAR_MAX ||
        packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        packet.put_byte(1) != 1 ||
        packet.put_byte(static_cast<int>(changes.size() / 3u)) != 1 ||
        !PutDeletedItems(packet, changes) || packet.put_byte(1) != 1 ||
        !PutCompoundResultItem(packet,
                               1,
                               output_slot,
                               added.item_id_,
                               added.add_info_,
                               added) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 17;
    }
    Send(packet);
    SendUpdateItemList(static_cast<eSendTarget>(1),
                       static_cast<ENUM_ITEMSPACE>(1), output_slot);
    HistoryLog::WriteComposition(history_stream(), recipe->get_index());
    return 0;
}

// IDA_EA: 0x867218C
// IDA_NAME: _ZN5CUser13compound_itemEibti
// DEMANGLED: CUser::compound_item(int,bool,unsigned short,int)
int CUser::compound_item(int recipe_slot,
                         bool avatar_recipe,
                         unsigned short compound_count,
                         int command_id) {
    return compound_item(recipe_slot,
                         avatar_recipe,
                         compound_count,
                         command_id,
                         static_cast<short>(-1));
}

int CUser::compound_item(int recipe_slot,
                         bool avatar_recipe,
                         unsigned short compound_count,
                         int command_id,
                         short card_slot) {
    const bool expert_job_command =
        command_id == ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB;
    const bool enchanter_card_command = expert_job_command && card_slot >= 0;
    if ((!expert_job_command && card_slot != -1) || card_slot < -1) {
        return 19;
    }
    if (enchanter_card_command && (!avatar_recipe || compound_count != 1u)) {
        return 19;
    }
    int recipe_add_info = 0;
    CStackableItem* const recipe = _GetRecipeItem(
        static_cast<unsigned long>(recipe_slot), avatar_recipe, recipe_add_info);
    if (!recipe) {
        return 17;
    }
    EnchanterCardCompoundRule card_rule;
    if (enchanter_card_command) {
        const int card_rule_result = PrepareEnchanterCardCompoundRule(
            *this, *recipe, recipe_slot, card_slot, card_rule);
        if (card_rule_result != 0) {
            return card_rule_result;
        }
    } else if (is_recipe_items_avatar_type(recipe->recipe_info().pairs_0c)) {
        return process_recipe_avatar_items(recipe_slot, avatar_recipe,
                                            compound_count, command_id, recipe);
    } else if (!_CheckCompoundSkill(recipe, avatar_recipe)) {
        return 22;
    }
    CItemMakingSkill* item_making_skill = 0;
    stItemMakingSkill* item_making_table = 0;
    if (recipe->GetNeedLevel() < -1) return 17;
    if (!enchanter_card_command &&
        recipe_progression::HasConfiguredMinimum(recipe->GetNeedLevel())) {
        item_making_skill = static_cast<CItemMakingSkill*>(
            GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(10)));
        item_making_table = G_CDataManager()->GetItemMakingSkill();
        const int item_making_type = recipe->GetUpSkillType();
        if (!item_making_skill || !item_making_table ||
            item_making_type < 0 || item_making_type > 10 ||
            item_making_table->itemmaking_exp_min < 0 ||
            item_making_table->itemmaking_exp_max <= 0 ||
            item_making_table->itemmaking_exp_min >
                INT_MAX - item_making_table->itemmaking_exp_max ||
            item_making_table->exp_limits.empty()) {
            return 17;
        }
    }

    std::vector<std::pair<int, int> > original_materials;
    if (enchanter_card_command) {
        original_materials = card_rule.materials;
    } else {
        original_materials = recipe->recipe_info().pairs_00;
        if (!recipe->recipe_info().pairs_28.empty()) {
            original_materials.insert(original_materials.end(),
                                      recipe->recipe_info().pairs_28.begin(),
                                      recipe->recipe_info().pairs_28.end());
        }
    }
    std::vector<std::pair<int, int> > materials(original_materials);
    if (expert_job_command && !enchanter_card_command) {
        CalculateExpertJobMaterials(materials);
    }
    std::vector<std::pair<int, int> > results;
    if (enchanter_card_command) {
        results.push_back(std::make_pair(card_rule.bead_item_id, 1));
    } else {
        results = recipe->recipe_info().pairs_0c;
    }
    if (!CanMultiplyItemCounts(materials, compound_count) ||
        !CanMultiplyItemCounts(results, compound_count)) {
        return 19;
    }
    _CalcItemVectorMultiply(materials, compound_count);
    _CalcItemVectorMultiply(results, compound_count);
    if (_IsCompoundResult2MoreEquip(results)) {
        return 23;
    }
    if (!getCurCharacInvenR()->CheckNeedItemList(materials)) {
        return 21;
    }

    stEquipCondition condition;
    Inven_Item material;
    int result = getCurCharacInvenR()->CheckEquipmentItemCondition(
        materials, condition, material);
    if (result) {
        return result;
    }

    const int initial_expert_exp = GetCurCharacExpertJobExp();
    if (enchanter_card_command) {
        return ProcessEnchanterCardCompound(
            *this, *recipe, card_slot, card_rule, materials);
    }

    ExpertCompoundRandomPhaseGuard expert_random_phase(*this);

    int blank_slots[11] = {};
    int needed_slots[11] = {};
    int present_slots[11] = {};
    int empty_slots = getCurCharacInvenR()->QuickEmptyCount();
    getCurCharacInvenR()->CalBlankSlot(blank_slots, materials);
    if (!avatar_recipe && recipe_add_info == 1) {
        ++blank_slots[2];
    }
    getCurCharacInvenR()->CalNeedSlot(needed_slots, original_materials);
    empty_slots += blank_slots[0];
    for (int type = 1; type <= 10; ++type) {
        if (needed_slots[type] > present_slots[type] + blank_slots[type]) {
            empty_slots += blank_slots[type] + present_slots[type] -
                needed_slots[type];
            if (empty_slots < 0) {
                return 4;
            }
        }
    }

    STItemScript::SEXPERTJOB::stExpertCompoundResultVariation variation;
    const int expert_job_level = GetCurExpertJobLevel(GetCurCharacExpertJobExp());
    getCurCharacInvenR()->GetExpertJobCompoundResultVariation(
        static_cast<ENUM_EXPERT_JOB_TYPE>(GetCurCharacExpertJobType()),
        expert_job_level,
        variation);

    if (command_id == ENUM_CMDPACKET_COMPOUND_ITEM || expert_job_command) {
        PreparedCompoundInventory transaction;
        if (!transaction.Begin(*this)) {
            return 17;
        }

        std::vector<item_command_protocol::ExpertJobCompoundAttemptedItem>
            attempted_rows;
        if (expert_job_command) {
            const std::vector<std::pair<int, int> >& attempted_source =
                recipe->recipe_info().pairs_0c;
            if (!recipe->recipe_info().flag_25 ||
                attempted_source.empty() ||
                attempted_source.size() > UCHAR_MAX) {
                return 19;
            }
            attempted_rows.reserve(attempted_source.size());
            for (std::vector<std::pair<int, int> >::const_iterator attempted =
                     attempted_source.begin();
                 attempted != attempted_source.end();
                 ++attempted) {
                if (attempted->first <= 0 || attempted->second <= 0) {
                    return 19;
                }
                item_command_protocol::ExpertJobCompoundAttemptedItem row = {};
                row.item_id = static_cast<uint32_t>(attempted->first);
                row.base_count = static_cast<uint32_t>(attempted->second);
                attempted_rows.push_back(row);
            }
        }

        bool equipment_changed = false;
        const int deleted_material_rows =
            transaction.DeleteEventItems(materials, equipment_changed);
        if ((!materials.empty() && deleted_material_rows <= 0) ||
            (!avatar_recipe &&
             !transaction.DeleteRecipeSlot(recipe_slot, compound_count))) {
            return 17;
        }

        // Fix every random decision exactly once during Prepare.  The
        // resulting vectors/items are the immutable source for both the
        // finalized response and the desired inventory image.
        int planned_expert_exp = initial_expert_exp;
        int success_count = 0;
        int extra_success_count = 0;
        bool ordinary_has_non_stackable_result = false;
        if (variation.value_04 > 0.0f) {
            for (std::vector<std::pair<int, int> >::const_iterator item =
                     results.begin();
                 item != results.end();
                 ++item) {
                CItem* const prototype =
                    G_CDataManager()->find_item(item->first);
                if (!prototype || !prototype->is_stackable() ||
                    static_cast<CStackableItem*>(prototype)
                            ->getStackableLimit() == 1) {
                    ordinary_has_non_stackable_result = true;
                    break;
                }
            }
        }
        std::vector<std::pair<int, int> > expert_statistic_rows;
        if (recipe->recipe_info().flag_25) {
            if (expert_job_command) {
                expert_random_phase.Arm();
            }
            int64_t total_exp = 0;
            const float result_multiplier = variation.value_04 / 100.0f;
            for (int count = 0; count < compound_count; ++count) {
                int gained_exp = 0;
                if (expert_job::CExpertJob::IsSuccess(
                        this, recipe, gained_exp)) {
                    if (gained_exp < 0 ||
                        total_exp > static_cast<int64_t>(INT_MAX) -
                            gained_exp) {
                        return 19;
                    }
                    total_exp += gained_exp;
                    const unsigned int extra_result_roll =
                        get_rand_int(100);
                    if (variation.value_00 > static_cast<float>(
                            extra_result_roll % 100u) &&
                        !ordinary_has_non_stackable_result) {
                        ++extra_success_count;
                    }
                    ++success_count;
                }
            }
            if (!success_count) {
                results.clear();
            } else {
                if (initial_expert_exp < 0 ||
                    total_exp > static_cast<int64_t>(INT_MAX) -
                        initial_expert_exp) {
                    return 19;
                }
                planned_expert_exp = initial_expert_exp +
                    static_cast<int>(total_exp);
                for (std::vector<std::pair<int, int> >::iterator item =
                         results.begin();
                     item != results.end();
                     ++item) {
                    const int base_count = item->second / compound_count;
                    int64_t projected_count =
                        static_cast<int64_t>(success_count) * base_count;
                    if (extra_success_count) {
                        const double raw_extra =
                            static_cast<double>(base_count) *
                                static_cast<double>(result_multiplier) -
                            static_cast<double>(base_count);
                        if (raw_extra < static_cast<double>(INT_MIN) ||
                            raw_extra > static_cast<double>(INT_MAX)) {
                            return 19;
                        }
                        projected_count +=
                            static_cast<int64_t>(extra_success_count) *
                            static_cast<int>(raw_extra);
                    }
                    if (projected_count <= 0 || projected_count > INT_MAX) {
                        return 19;
                    }
                    item->second = static_cast<int>(projected_count);
                    expert_statistic_rows.push_back(*item);
                }
            }
        }

        // Product recipes keep the restored recipe success/fail-output roll.
        // Card composition returned through its two-candidate transaction
        // owner before entering this ordinary product path.
        const bool succeeded =
            isSuccessCompound(recipe->recipe_info().value_34);
        if (!succeeded) {
            const_cast<RecipeInfo&>(recipe->recipe_info()).changeOutput(results);
        }

        std::vector<int> inserted_slots;
        std::vector<size_t> item_add_ordinals;
        if (succeeded || !results.empty()) {
            const int inserted = transaction.InsertEventItems(
                results, inserted_slots, item_add_ordinals);
            if (inserted < 0 || inserted > UCHAR_MAX ||
                inserted != static_cast<int>(results.size()) ||
                item_add_ordinals.size() != results.size()) {
                return inserted < 0 ? 4 : 17;
            }
        }

        std::vector<Inven_Item> response_items;
        std::vector<item_command_protocol::CompoundAddedItem> added_rows;
        std::vector<int> changed_slots;
        std::vector<Inven_Item> copied_option_logs;
        std::vector<Inven_Item> broadcast_items;
        const size_t result_row_count = inserted_slots.size() / 3u;
        response_items.reserve(result_row_count);
        added_rows.reserve(result_row_count);
        changed_slots.reserve(result_row_count);
        copied_option_logs.reserve(result_row_count);
        broadcast_items.reserve(result_row_count);

        size_t result_index = 0u;
        for (std::vector<int>::const_iterator value = inserted_slots.begin();
             value != inserted_slots.end();) {
            const int slot = *value++;
            const int item_id = *value++;
            const int item_count = *value++;
            Inven_Item output;
            output.reset();
            if (item_id != 0) {
                const Inven_Item desired_output =
                    transaction.desired_inventory().GetInvenSlot(
                        static_cast<INVEN_TYPE>(1), slot);
                std::memcpy(&output, &desired_output, sizeof(output));
            } else {
                output.item_id_ = 0;
                output.set_add_info(item_count);
            }
            CItem* const output_item = item_id != 0
                ? G_CDataManager()->find_item(output.item_id_) : 0;
            bool copied_options = false;
            if (output.item_category_ == 1 && output_item) {
                if (condition.has_equipment_material) {
                    if (succeeded) {
                        if (recipe->recipe_info().value_3c == 1) {
                            output.SetUpgrade(static_cast<uint8_t>(
                                material.GetUpgrade()));
                            output.set_add_info(material.get_add_info());
                            output.upgrade_separate_.bits_ =
                                static_cast<uint8_t>(
                                    (material.upgrade_separate_.bits_ & 0x1fu) |
                                    (output.upgrade_separate_.bits_ & 0xe0u));
                            output.amplify_option_ = material.amplify_option_;
                            output.extend_info_ = material.extend_info_;
                            copied_options = true;
                        } else {
                            const int output_type =
                                output_item->vtable_->get_item_type(output_item);
                            const int upgrade = output_type == 11
                                ? 0 : getCompoundUpgrade(recipe, condition);
                            if (condition.has_amplify_option) {
                                output.amplify_option_.assign(
                                    condition.amplify_ability_type,
                                    condition.amplify_ability_value);
                                output.amplify_option_.identify();
                            }
                            output.SetUpgrade(static_cast<uint8_t>(upgrade));
                            output.seal_or_state_ =
                                condition.sealed == 1 &&
                                (output_item->GetAttachType() == 3 ||
                                 output_item->GetAttachType() == 4);
                            if (output_item->GetAttachType() == 3) {
                                output.SetReSealCount(condition.reseal_count);
                            }
                        }
                        if (recipe->recipe_info().value_38) {
                            broadcast_items.push_back(output);
                        }
                    } else if (recipe->recipe_info().value_3c == 1) {
                        output.SetUpgrade(static_cast<uint8_t>(
                            material.GetUpgrade()));
                        output.set_add_info(material.get_add_info());
                        output.upgrade_separate_.bits_ = static_cast<uint8_t>(
                            (material.upgrade_separate_.bits_ & 0x1fu) |
                            (output.upgrade_separate_.bits_ & 0xe0u));
                        output.amplify_option_ = material.amplify_option_;
                        output.extend_info_ = material.extend_info_;
                        copied_options = true;
                    }
                } else if (output_item->get_rarity() != 5 &&
                           output_item->vtable_->get_item_type(output_item) !=
                               11 &&
                           recipe_progression::HasConfiguredMinimum(recipe->GetNeedLevel())) {
                    const int skill_level =
                        item_making_skill->GetItemMakingSkillLevel(recipe, this);
                    const std::map<int, stUpgradeWithCompound>::const_iterator
                        rule = item_making_table->upgrade_with_compound.find(
                            skill_level);
                    if (rule == item_making_table->upgrade_with_compound.end()) {
                        return 17;
                    }
                    int upgrade = 0;
                    if (!recipe->recipe_info().flag_25) {
                        if (get_rand_int(10000) >=
                            rule->second.compound_exp) {
                            upgrade = rule->second.min_upgrade_value +
                                get_rand_int(rule->second.upgrade_range) / 1000;
                        } else {
                            upgrade = rule->second.min_compound_value +
                                get_rand_int(rule->second.compound_range) / 1000;
                        }
                    }
                    if (upgrade >= 32) {
                        upgrade = 0;
                    }
                    output.SetUpgrade(static_cast<uint8_t>(upgrade));
                }
                if (transaction.mutable_desired_inventory().update_item(
                        static_cast<INVEN_TYPE>(1), slot, output) == 0) {
                    return 17;
                }
                if (item_add_ordinals[result_index] == kNoItemAddOrdinal ||
                    !transaction.UpdateItemAddSnapshot(
                        item_add_ordinals[result_index], output)) {
                    return 17;
                }
            }
            if (copied_options) {
                copied_option_logs.push_back(output);
            }
            changed_slots.push_back(slot);
            response_items.push_back(output);
            ++result_index;
        }

        for (size_t index = 0u; index < result_row_count; ++index) {
            const size_t base = index * 3u;
            const Inven_Item& output = response_items[index];
            item_command_protocol::CompoundAddedItem row = {};
            row.item_space = 0u;
            row.slot = static_cast<uint16_t>(inserted_slots[base]);
            row.item_id = static_cast<uint32_t>(inserted_slots[base + 1u]);
            row.add_info = static_cast<uint32_t>(inserted_slots[base + 2u]);
            row.upgrade = static_cast<uint8_t>(output.GetUpgrade());
            row.avatar_select = output.avatar_select_;
            row.amplify_type = static_cast<uint8_t>(
                output.amplify_option_.getAbilityType());
            row.amplify_lock = static_cast<uint8_t>(
                output.amplify_option_.GetLock());
            row.amplify_value = static_cast<uint16_t>(
                output.amplify_option_.getAbilityValue());
            row.seal_state = output.seal_or_state_ != 0 ? 1u : 0u;
            row.item_tail = &response_items[index];
            added_rows.push_back(row);
        }

        if (!transaction.Prepare()) {
            return 17;
        }
        const std::vector<item_command_protocol::CompoundDeletedItem>&
            deleted_rows = transaction.deleted_items();
        PacketGuard response;
        const bool response_built = response.get() && (expert_job_command
            ? (extra_success_count <= UCHAR_MAX &&
               item_command_protocol::BuildExpertJobCompoundSuccess(
                   *response.get(),
                   attempted_rows.empty() ? 0 : &attempted_rows[0],
                   attempted_rows.size(),
                   static_cast<uint32_t>(success_count),
                   static_cast<uint32_t>(compound_count - success_count),
                   static_cast<uint8_t>(extra_success_count),
                   deleted_rows.empty() ? 0 : &deleted_rows[0],
                   deleted_rows.size(),
                   added_rows.empty() ? 0 : &added_rows[0],
                   added_rows.size()))
            : item_command_protocol::BuildCompoundItemSuccess(
                  *response.get(),
                  deleted_rows.empty() ? 0 : &deleted_rows[0],
                  deleted_rows.size(),
                  added_rows.empty() ? 0 : &added_rows[0],
                  added_rows.size()));
        if (!response_built) {
            return 17;
        }
        // Preserve the recovered RNG stream: compound outcome and output
        // upgrade rolls precede the item-making point roll.  Both ancillary
        // projections are still fully prepared before the inventory CAS.
        const bool item_making_plan_required =
            recipe_progression::HasConfiguredMinimum(recipe->GetNeedLevel());
        expert_job::PreparedExpertJobExpChange expert_exp_plan;
        if (expert_job_command &&
            !expert_job::PrepareExpertJobExpChange(
                this, planned_expert_exp, true, expert_exp_plan)) {
            return 19;
        }
        if (expert_job_command &&
            (!expert_job::VerifyExpertJobExpChange(this, expert_exp_plan) ||
             !expert_job::CanCommitExpertJobExpChange(
                 this, expert_exp_plan))) {
            return 17;
        }
        const bool expert_item_rng_requires_fail_stop =
            expert_job_command && item_making_plan_required;
        if (expert_item_rng_requires_fail_stop &&
            !transaction.MatchesLive()) {
            return 17;
        }
        // Prepare every failure-capable expert packet before consuming the
        // item-making RNG sample.  A packet allocation failure therefore
        // leaves both inventory and the recovered RNG sequence untouched.
        PreparedItemMakingSkillPoint item_making_plan;
        if (item_making_plan_required &&
            (!item_making_skill ||
             !item_making_skill->PrepareItemMakingSkillPoint(
                 recipe, this, item_making_plan))) {
            return 17;
        }
        const bool transaction_committed =
            GetCurCharacExpertJobExp() == initial_expert_exp &&
            (!item_making_plan_required ||
             item_making_skill->VerifyItemMakingSkillPoint(
                 this, item_making_plan)) &&
            (!expert_job_command ||
             expert_job::CanCommitExpertJobExpChange(
                 this, expert_exp_plan)) &&
            transaction.Commit();
        if (!transaction_committed) {
            if (expert_item_rng_requires_fail_stop) {
                cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
                trace("expert compound invariant failed after item-making "
                      "RNG; disconnecting account=%d character=%d",
                      get_acc_id(), getCurCharacNo());
                DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            }
            return 17;
        }
        if ((item_making_plan_required &&
             !item_making_skill->CommitItemMakingSkillPoint(
                 this, item_making_plan)) ||
            (expert_job_command &&
             !expert_job::CommitExpertJobExpChange(this, expert_exp_plan))) {
            cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
            trace("compound ancillary commit failed after inventory commit; "
                  "disconnecting account=%d character=%d",
                  get_acc_id(), getCurCharacNo());
            DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            return 17;
        }
        transaction.Publish();
        for (std::vector<std::pair<int, int> >::const_iterator statistic =
                 expert_statistic_rows.begin();
             statistic != expert_statistic_rows.end();
             ++statistic) {
            GetInstanceExpertJobStatistic()->increaseItemCount(
                static_cast<ENUM_EXPERT_JOB_TYPE>(GetCurCharacExpertJobType()),
                statistic->first,
                statistic->second);
        }
        for (std::vector<Inven_Item>::const_iterator logged =
                 copied_option_logs.begin();
             logged != copied_option_logs.end();
             ++logged) {
            LogHistory("Compound+,%u,%d,%d,%d,%d,%d,%d,%d,",
                       static_cast<unsigned int>(logged->item_id_),
                       logged->GetUpgrade(),
                       logged->get_add_info(),
                       logged->upgrade_separate_.bits_ & 0x1f,
                       logged->extend_info_,
                       logged->amplify_option_.getAbilityType(),
                       logged->amplify_option_.getAbilityValue(),
                       logged->amplify_option_.GetLock());
        }
        if (avatar_recipe) {
            for (size_t base = 0u; base < inserted_slots.size(); base += 3u) {
                GetInstanceCubeStatistic()->collectCubeStatistics(
                    inserted_slots[base + 1u],
                    inserted_slots[base + 2u],
                    this,
                    static_cast<CUBE_STATISTIC_FIELD>(3));
            }
        }

        _onCompoundItem(recipe->get_index());
        HistoryLog::WriteComposition(history_stream(), recipe->get_index());

        if (!expert_job_command &&
            planned_expert_exp != initial_expert_exp) {
            expert_job::CExpertJob::IncreaseExpertJobExp(
                this, planned_expert_exp);
        }

        if (!Send(response)) {
            cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
            trace("compound response send failed after commit; "
                  "disconnecting account=%d character=%d",
                  get_acc_id(), getCurCharacNo());
            DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            return 17;
        }
        if (expert_job_command &&
            !expert_job::PublishPreparedExpertJobInfo(
                this, expert_exp_plan)) {
            cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
            trace("compound NOTI205 publish failed after commit; "
                  "disconnecting account=%d character=%d",
                  get_acc_id(), getCurCharacNo());
            DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            return 17;
        }
        if (item_making_plan_required &&
            !item_making_skill->PublishItemMakingSkillPoint(
                this, item_making_plan)) {
            cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
            trace("compound item-making publish failed after commit; "
                  "disconnecting account=%d character=%d",
                  get_acc_id(), getCurCharacNo());
            DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            return 17;
        }
        if (expert_job_command &&
            !expert_job::PublishPreparedExpertJobNotifications(
                this, expert_exp_plan)) {
            cMyTrace trace(__PRETTY_FUNCTION__, __LINE__, 1);
            trace("compound expert notification publish failed after commit; "
                  "disconnecting account=%d character=%d",
                  get_acc_id(), getCurCharacNo());
            DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
            return 17;
        }

        // Action-point completion belongs to this command owner, but follows
        // CMD238 and its prepared expert-job notifications so it cannot
        // overtake the command response on the wire.
        if (expert_job_command) {
            const int expert_job_type = GetCurCharacExpertJobType();
            if (expert_job_type == 2) {
                APSystem::CUserProc::ClearActionAndSendtoUser(
                    this,
                    static_cast<APSystem::_ActionGroupIndex>(29),
                    0,
                    ENUM_PACKETCLASS_NOTIPACKET);
            } else if (expert_job_type == 4) {
                APSystem::CUserProc::ClearActionAndSendtoUser(
                    this,
                    static_cast<APSystem::_ActionGroupIndex>(30),
                    0,
                    ENUM_PACKETCLASS_NOTIPACKET);
            }
        }
        for (std::vector<int>::const_iterator slot = changed_slots.begin();
             slot != changed_slots.end();
             ++slot) {
            if (*slot >= 0 &&
                getCurCharacInvenR()->GetInvenSlot(1, *slot).item_category_ ==
                    1) {
                SendUpdateItem(static_cast<eSendTarget>(1),
                               static_cast<ENUM_ITEMSPACE>(0),
                               *slot);
            }
        }
        if (equipment_changed) {
            send_equip(oldsrv::config::kEquipmentTypeCreature);
        }
        for (std::vector<Inven_Item>::const_iterator broadcast =
                 broadcast_items.begin();
             broadcast != broadcast_items.end();
             ++broadcast) {
            compoundSystemMessage(*broadcast);
            compoundGuildMessage(*broadcast);
        }
        expert_random_phase.Complete();
        return 0;
    }

    CInventory preview;
    InventoryMemory preview_memory;
    preview.SetInventoryMemory(&preview_memory);
    preview.setCopy(*getCurCharacInvenRefR());
    if (!preview.tryDeleteEventItems(materials) ||
        (!avatar_recipe && preview.delete_item(
            static_cast<INVEN_TYPE>(1), recipe_slot, compound_count,
            static_cast<eItemDelReason>(kCompoundDeleteReason), false) != 1)) {
        return 17;
    }

    bool has_non_stackable_result = false;
    std::vector<std::pair<int, int> > preview_results(results);
    if (variation.value_04 <= 0.0f) {
        if (!preview.tryInsertEventItems(results)) {
            return 4;
        }
    } else {
        for (std::vector<std::pair<int, int> >::iterator it = preview_results.begin();
             it != preview_results.end();
             ++it) {
            CItem* const item = G_CDataManager()->find_item(it->first);
            if (!item || !item->is_stackable() ||
                static_cast<CStackableItem*>(item)->getStackableLimit() == 1) {
                has_non_stackable_result = true;
            }
            if (!has_non_stackable_result) {
                it->second *= static_cast<int>(variation.value_04 / 100.0f);
            }
        }
        if (!preview.tryInsertEventItems(preview_results)) {
            return has_non_stackable_result ? 4 : 100;
        }
    }

    PacketGuard packet;
    bool equipment_changed = false;
    if (packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        packet.put_byte(1) != 1) {
        return 17;
    }
    if (recipe->recipe_info().flag_25) {
        const bool write_expert_result_prefix =
            command_id == ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB;
        if (write_expert_result_prefix &&
            (recipe->recipe_info().pairs_0c.size() > UCHAR_MAX ||
             packet.put_byte(static_cast<int>(
                 recipe->recipe_info().pairs_0c.size())) != 1)) {
            return 17;
        }
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 recipe->recipe_info().pairs_0c.begin();
             it != recipe->recipe_info().pairs_0c.end();
             ++it) {
            if (write_expert_result_prefix &&
                (packet.put_int(it->first) != 1 ||
                 packet.put_int(it->second) != 1)) {
                return 17;
            }
        }

        int total_exp = 0;
        int success_count = 0;
        int extra_success_count = 0;
        const float result_multiplier = variation.value_04 / 100.0f;
        for (int count = 0; count < compound_count; ++count) {
            int gained_exp = 0;
            if (expert_job::CExpertJob::IsSuccess(this, recipe, gained_exp)) {
                total_exp += gained_exp;
                const unsigned int extra_result_roll = get_rand_int(100);
                if (variation.value_00 > static_cast<float>(
                        extra_result_roll % 100u) &&
                    !has_non_stackable_result) {
                    ++extra_success_count;
                }
                ++success_count;
            }
        }
        if (!success_count) {
            results.clear();
        } else {
            expert_job::CExpertJob::IncreaseExpertJobExp(
                this, GetCurCharacExpertJobExp() + total_exp);
            for (std::vector<std::pair<int, int> >::iterator it = results.begin();
                 it != results.end();
                 ++it) {
                const int base_count = it->second / compound_count;
                it->second = success_count * base_count;
                if (extra_success_count) {
                    it->second += extra_success_count *
                        static_cast<int>(base_count * result_multiplier - base_count);
                }
                GetInstanceExpertJobStatistic()->increaseItemCount(
                    static_cast<ENUM_EXPERT_JOB_TYPE>(
                        GetCurCharacExpertJobType()),
                    it->first,
                    it->second);
            }
        }
        if (write_expert_result_prefix &&
            (packet.put_int(success_count) != 1 ||
             packet.put_int(compound_count - success_count) != 1 ||
             packet.put_byte(extra_success_count) != 1)) {
            return 17;
        }
    }

    std::vector<int> changed_slots;
    if (!_ProcCompoundCore(materials, results, changed_slots, recipe_slot,
                           avatar_recipe, &packet, equipment_changed,
                           compound_count, condition, recipe, material)) {
        return 17;
    }
    if (packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 17;
    }
    Send(packet);
    for (std::vector<int>::const_iterator it = changed_slots.begin();
         it != changed_slots.end();
         ++it) {
        if (*it >= 0 && getCurCharacInvenR()->GetInvenSlot(1, *it).item_category_ == 1) {
            SendUpdateItem(static_cast<eSendTarget>(1),
                           static_cast<ENUM_ITEMSPACE>(0), *it);
        }
    }
    if (equipment_changed) {
        send_equip(oldsrv::config::kEquipmentTypeCreature);
    }
    _onCompoundItem(recipe->get_index());
    if (recipe_progression::HasConfiguredMinimum(recipe->GetNeedLevel())) {
        static_cast<CItemMakingSkill*>(GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(10)))->GainItemMakingSkillPoint(
                recipe, this);
    }
    HistoryLog::WriteComposition(history_stream(), recipe->get_index());
    return 0;
}

// IDA_EA: 0x86646C2
// IDA_NAME: _ZN5CUser15_onCompoundItemEi
// DEMANGLED: CUser::_onCompoundItem(int)
void CUser::_onCompoundItem(int item_index) {
    (void)item_index;
}
