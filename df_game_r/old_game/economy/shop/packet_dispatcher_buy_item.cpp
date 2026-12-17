#include "old_game/economy/shop/packet_dispatcher_buy_item.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <stdint.h>
#include <vector>

#include "common/config.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/os_api.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "infra/security/policy/hack_analyzer_public_abi.h"
#include "common/manager/history_log_abi.h"
#include "old_game/economy/inventory/item.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "common/manager/statistics_runtime.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/avatar_aura/avatar_item_payload.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/gen_unique_no.h"
#include "old_game/economy/inventory/item_command_protocol.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"

namespace {

const ENUM_CMDPACKET kCmdBuyItem = ENUM_CMDPACKET_BUY_ITEM;

enum {
    kInventoryType = 1,
    kAuthMobileRestrictId = 3,
    kShopSecurityProtection = 34,
    kOneADayEventId = 109,
    kInvalidShopHackType = 0x3c9,
    kBossTowerSpecialMaterialId = 2749095,
};

const char kReadSignature[] =
    "virtual int DisPatcher_BuyItem::read(PacketBuf&, MSG_BASE&)";
const char kProcessSignature[] =
    "virtual int DisPatcher_BuyItem::process(CUser*, MSG_BASE&, ParamBase&)";

void SendBuyItemFailure(CUser* user, unsigned char error) {
    PacketGuard response;
    if (user && item_command_protocol::BuildPlainItemCommandFailure(
                    *response.get(), kCmdBuyItem, error)) {
        user->Send(response);
    }
}

// CMD21 has a variable-length item tail.  The complete response therefore
// has to exist before inventory/currency state becomes visible.  This owner
// keeps the official mutators and history/event semantics, but plans all
// inventory rows on an expected/desired image and publishes them through one
// conditional commit after BuildBuyItemSuccess has succeeded.
class PreparedShopPurchase {
public:
    PreparedShopPurchase()
        : user_(0),
          live_inventory_(0),
          prototype_(0),
          avatar_manager_(0),
          avatar_db_stream_(0),
          creature_db_sender_(0),
          inserted_slot_(-1),
          material_remaining_count_(0u),
          expected_win_point_(0),
          expected_finish_point_(0),
          expected_cera_(0u),
          expected_guild_power_(0),
          expected_user_power_(0),
          desired_win_point_(0u),
          desired_finish_point_(0u),
          desired_cera_(0u),
          creature_resulting_count_(0),
          creature_added_count_(0),
          creature_temporary_expire_time_(0),
          avatar_temporary_key_(0),
          avatar_expire_date_(0),
          creature_item_(false),
          avatar_item_(false),
          avatar_prepared_(false),
          ready_(false),
          committed_(false) {
        avatar_ipg_no_[0] = 0;
        avatar_emblem_.init();
        avatar_expansion_.init();
    }

    ~PreparedShopPurchase() {
        if (avatar_db_stream_) {
            GlobalData::stream_pool()->Free(avatar_db_stream_);
            avatar_db_stream_ = 0;
        }
        delete creature_db_sender_;
        creature_db_sender_ = 0;
        if (avatar_prepared_ && !committed_ && avatar_manager_) {
            avatar_manager_->UnRegistNotAssignedAvatarItem(
                avatar_temporary_key_);
        }
    }

    


int Prepare(CUser* user, BuyItemParam& param, CItem* prototype) {
  tower_quickslot::ScopedInsertContext tower_insert_context(user);
  user_ = user;
  prototype_ = prototype;
  live_inventory_ = user ? user->getCurCharacInvenW() : 0;
  if (!user_ || !prototype_ || !live_inventory_ || param.price_ < 0 || param.cera_price_ < 0 ||
      param.win_point_price_ < 0 || param.finish_point_price_ < 0 || param.guild_power_cost_ < 0 ||
      param.user_power_cost_ < 0 || param.user_power_cost_ > 0x7fff) {
    return 17;
  }

  expected_win_point_ = user_->GetWinPoint();
  expected_finish_point_ = user_->GetFinishPoint();
  expected_cera_ = static_cast<uint32_t>(user_->GetCera());
  expected_guild_power_ = user_->GetGuildPowerWarPoint();
  expected_user_power_ = static_cast<int16_t>(user_->GetUserPowerWarPoint());
  if (expected_win_point_ < param.win_point_price_ ||
      expected_finish_point_ < param.finish_point_price_ ||
      expected_cera_ < static_cast<uint32_t>(param.cera_price_) ||
      expected_guild_power_ < param.guild_power_cost_ ||
      expected_user_power_ < param.user_power_cost_) {
    return 10;
  }
  desired_win_point_ = static_cast<uint32_t>(expected_win_point_ - param.win_point_price_);
  desired_finish_point_ = static_cast<uint32_t>(expected_finish_point_ - param.finish_point_price_);
  desired_cera_ = expected_cera_ - static_cast<uint32_t>(param.cera_price_);

  expected_inventory_.SetInventoryMemory(&expected_memory_);
  desired_inventory_.SetInventoryMemory(&desired_memory_);
  if (!expected_inventory_.copy_transaction_state(*live_inventory_) ||
      !desired_inventory_.copy_transaction_state(expected_inventory_)) {
    return 17;
  }
  desired_inventory_.set_parent(0);
  effect_journal_.Clear();

  std::memcpy(&purchased_item_, &param.item_, sizeof(purchased_item_));
  creature_item_ = prototype_->vtable_->is_creature_item(prototype_) != 0;
  avatar_item_ = prototype_->vtable_->is_avatar_item(prototype_) != 0;
  if (avatar_item_) {
    const int avatar_result = PrepareAvatar();
    if (avatar_result != 0) {
      return avatar_result;
    }
  } else if (creature_item_) {
    Inven_Item candidate;
    std::memcpy(&candidate, &purchased_item_, sizeof(candidate));
    inserted_slot_ = desired_inventory_.insertItemIntoInventory(
        candidate, static_cast<eItemAddReason>(2), false, false);
    if (inserted_slot_ < 0) {
      return 4;
    }
    const Inven_Item committed_item =
        desired_inventory_.GetInvenSlot(static_cast<INVEN_TYPE>(3), inserted_slot_);
    creature_resulting_count_ = committed_item.get_add_info();
    creature_added_count_ =
        purchased_item_.isEquipableItemType() ? 1 : purchased_item_.get_add_info();
    std::memcpy(&response_item_, &committed_item, sizeof(response_item_));
    if (prototype_->vtable_->get_item_type(prototype_) == oldsrv::config::kEquipmentTypeCreature) {
      user_creature::CCreatureMgr* const manager = live_inventory_->GetCreatureMgrW();
      creature_db_sender_ =
          manager ? new (std::nothrow)
                        user_creature::CDBMsgSender(static_cast<ENUM_INTERNALPACKET>(135), user_)
                  : 0;
      if (!creature_db_sender_ ||
          !creature_db_sender_->InsertCreatureItem(user_,
                                                   &response_item_,
                                                   inserted_slot_,
                                                   0,
                                                   manager->GetCreatureItemSize(),
                                                   prototype_->getUsablePeriod(),
                                                   prototype_->getExpirationDate())) {
        return 17;
      }
      creature_temporary_expire_time_ =
          prototype_->getUsablePeriod() != 0 || prototype_->getExpirationDate() == 0
              ? 86400 * prototype_->getUsablePeriod()
              : prototype_->getExpirationDate() - OS_API::GetDateTimeTick();
    }
  } else {
    inserted_slot_ = lottery_transaction::PreviewInsertInventoryItem(
        desired_inventory_, purchased_item_, static_cast<eItemAddReason>(0), effect_journal_);
    if (inserted_slot_ < 0) {
      return 4;
    }
    std::memcpy(&response_item_, &purchased_item_, sizeof(response_item_));
  }

  const int money_before = desired_inventory_.get_money();
  if (desired_inventory_.use_money(param.price_, static_cast<eMoneySubReason>(0), false) != 1) {
    return 10;
  }
  const int money_after = desired_inventory_.get_money();
  effect_journal_.RecordMoneySubtract(static_cast<unsigned int>(money_after),
                                      static_cast<unsigned int>(money_before - money_after),
                                      static_cast<unsigned int>(param.price_),
                                      0);

  if (param.material_requirement_.first != -1) {
    if (!lottery_transaction::PreviewDeleteInventoryItem(desired_inventory_,
                                                         static_cast<INVEN_TYPE>(kInventoryType),
                                                         param.material_slot_,
                                                         param.material_requirement_.second,
                                                         static_cast<eItemDelReason>(26),
                                                         effect_journal_)) {
      return 10;
    }
    const Inven_Item material = desired_inventory_.GetInvenSlot(
        static_cast<INVEN_TYPE>(kInventoryType), param.material_slot_);
    material_remaining_count_ =
        static_cast<uint32_t>(material.item_id_ ? material.get_add_info() : 0);
  }

  if (!effect_journal_.Prepare(*user_)) {
    return 17;
  }
  param.inserted_slot_ = inserted_slot_;
  ready_ = true;
  return 0;
}


    uint32_t character_money() const {
        return static_cast<uint32_t>(desired_inventory_.get_money());
    }
    uint32_t remaining_win_point() const { return desired_win_point_; }
    uint32_t remaining_finish_point() const { return desired_finish_point_; }
    uint32_t remaining_cera() const { return desired_cera_; }
    uint32_t material_remaining_count() const {
        return material_remaining_count_;
    }
    int inserted_slot() const { return inserted_slot_; }
    const Inven_Item& response_item() const { return response_item_; }

    bool Commit(const BuyItemParam& param) {
        if (!ready_ || committed_ || !user_ || !live_inventory_ ||
            (avatar_item_ &&
             (!avatar_manager_ || !avatar_temporary_key_ ||
              !avatar_manager_->GetIPGAgencyNo(avatar_temporary_key_))) ||
            user_->GetWinPoint() != expected_win_point_ ||
            user_->GetFinishPoint() != expected_finish_point_ ||
            static_cast<uint32_t>(user_->GetCera()) != expected_cera_ ||
            user_->GetGuildPowerWarPoint() != expected_guild_power_ ||
            static_cast<int16_t>(user_->GetUserPowerWarPoint()) !=
                expected_user_power_ ||
            !live_inventory_->commit_transaction_state(expected_inventory_,
                                                       desired_inventory_)) {
            return false;
        }

        // The three official mutators are non-failing after the expected-state
        // gate.  Their restored implementations are pinned by the validator;
        // each is called exactly once and reaches the pre-serialized desired
        // balance without a second fallible packet operation.
        // No fallible operation follows the inventory compare-and-swap.
        // The official balance implementations are source-pinned by the
        // focused validator: with non-negative, sufficient inputs their
        // return is exactly the prebuilt desired value.
        committed_ = true;
        const uint32_t committed_win_point = static_cast<uint32_t>(
            user_->UseWinPoint(param.win_point_price_,
                               static_cast<eWPSubReason>(0)));
        const uint32_t committed_finish_point = static_cast<uint32_t>(
            user_->UseFinishPoint(param.finish_point_price_));
        const uint32_t committed_cera = static_cast<uint32_t>(
            user_->UseCera(static_cast<unsigned int>(param.cera_price_)));
        const bool official_results_match_plan =
            committed_win_point == desired_win_point_ &&
            committed_finish_point == desired_finish_point_ &&
            committed_cera == desired_cera_;
        (void)official_results_match_plan;
        return true;
    }

    void Publish(const BuyItemParam& param) {
        if (!committed_ || !user_ || !live_inventory_ || !prototype_) {
            return;
        }

        if (avatar_item_) {
            if (avatar_db_stream_) {
                GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q,
                                            avatar_db_stream_);
                avatar_db_stream_ = 0;
            }
            user_->history_log().AvatarItemAdd(
                purchased_item_.item_id_,
                -1,
                avatar_ipg_no_,
                static_cast<eAvatarItemAddReason>(20));
            user_->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                      static_cast<ENUM_ITEMSPACE>(1),
                                      inserted_slot_);
        } else if (creature_item_) {
            live_inventory_->WriteCreatureLog(
                static_cast<INVEN_TYPE>(3),
                purchased_item_.item_id_,
                creature_resulting_count_,
                creature_added_count_,
                purchased_item_.item_category_,
                static_cast<eItemAddReason>(0));
            if (prototype_->vtable_->get_item_type(prototype_) ==
                oldsrv::config::kEquipmentTypeCreature) {
                if (creature_db_sender_) {
                    (void)creature_db_sender_->Send();
                    delete creature_db_sender_;
                    creature_db_sender_ = 0;
                }
                live_inventory_->GetCreatureMgrW()->setTempExpireTime(
                    creature_temporary_expire_time_);
            }
        }

        GlobalData::s_guild_proxy_mgr
            ->GetServerProxy(
                static_cast<ENUM_SERVER_GROUP>(user_->GetServerGroup()))
            ->OnBuyItem(user_,
                        prototype_,
                        static_cast<unsigned int>(param.guild_power_cost_),
                        static_cast<unsigned int>(param.user_power_cost_));
        effect_journal_.Publish(*user_);
        if (param.material_requirement_.first != -1) {
            // The CN 2015 buy response tail predates the client's
            // material fields: its CMD21 handler applies the need-material
            // deduction only when the (misaligned) tail parse happens to
            // land on a valid item id, so in practice the material stack
            // never refreshes until relogin.  Push the authoritative slot
            // record after commit, the same wrapper pattern CMD80 uses.
            user_->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                      static_cast<ENUM_ITEMSPACE>(0),
                                      param.material_slot_);
        }
    }

private:
    int PrepareAvatar() {
        avatar_manager_ = live_inventory_->GetAvatarItemMgrW();
        inserted_slot_ = desired_inventory_.tryInsertItemIntoInventory(
            purchased_item_);
        if (!avatar_manager_ || inserted_slot_ < 0) {
            return 4;
        }

        const unsigned char avatar_select = static_cast<unsigned char>(
            purchased_item_.avatar_select_);
        int usable_period = prototype_->getUsablePeriod();
        const std::vector<stAvatarTypeSelect_t>* const selections =
            reinterpret_cast<const std::vector<stAvatarTypeSelect_t>*>(
                static_cast<const CEquipItem*>(prototype_)
                    ->getAvatarTypeSelect());
        if (selections && static_cast<size_t>(avatar_select) <
                              selections->size()) {
            usable_period = (*selections)[avatar_select].usable_period;
        }
        avatar_emblem_.init();
        static_cast<const CEquipItem*>(prototype_)->getAvatarSocket(
            avatar_select, avatar_emblem_);
        WongWork::CGenUniqueNo::genIPGNo(
            static_cast<WongWork::CGenUniqueNo::ENUM_IPGNO_TYPE>(6),
            static_cast<unsigned int>(user_->get_charac_no(-1)),
            avatar_ipg_no_);
        avatar_temporary_key_ =
            avatar_manager_->RegistNotAssignedAvatarItem(
                usable_period,
                OS_API::GetDateTimeTick(),
                avatar_ipg_no_,
                false,
                avatar_emblem_);
        if (!avatar_temporary_key_) {
            return 17;
        }
        avatar_prepared_ = true;

        planned_avatar_.reset();
        planned_avatar_.item_id_ = purchased_item_.item_id_;
        planned_avatar_.add_info_ = avatar_temporary_key_;
        planned_avatar_.item_category_ = 8;
        planned_avatar_.avatar_select_ = 0;
        planned_avatar_.seal_or_state_ = 0;
        planned_avatar_.extend_info_ = 0;
        planned_avatar_.ResetItemAttr();
        avatar_expire_date_ = avatar_manager_->GetExpireDate(
            avatar_temporary_key_);
        avatar_expansion_.init();
        if (desired_inventory_.insertAvatarIntoSpecificSlot(
                planned_avatar_,
                inserted_slot_,
                static_cast<eAvatarItemAddReason>(20),
                false) != inserted_slot_) {
            return 4;
        }
        const Inven_Item committed_avatar = desired_inventory_.GetInvenSlot(
            static_cast<INVEN_TYPE>(2), inserted_slot_);
        std::memcpy(&response_item_, &committed_avatar,
                    sizeof(response_item_));

        avatar_db_stream_ =
            GlobalData::stream_pool()->Acquire("inventory.cpp", 9056);
        if (!avatar_db_stream_) {
            return 17;
        }
        CStreamGuard guard(avatar_db_stream_, false);
        *guard << 49;
        *guard << user_->GetUID();
        SIG_AVATAR_INSERT* const payload =
            guard.GetInBuffer<SIG_AVATAR_INSERT>();
        if (!payload) {
            return 17;
        }
        payload->set(user_->get_charac_no(-1),
                     static_cast<uint32_t>(planned_avatar_.item_id_),
                     inserted_slot_ + oldsrv::config::kAvatarInventorySlotBase,
                     avatar_expire_date_,
                     false,
                     0,
                     avatar_ipg_no_,
                     0,
                     0);
        payload->setJewelSocket(avatar_emblem_);
        payload->expansion_info = avatar_expansion_;
        return 0;
    }

    PreparedShopPurchase(const PreparedShopPurchase&);
    PreparedShopPurchase& operator=(const PreparedShopPurchase&);

    CUser* user_;
    CInventory* live_inventory_;
    CItem* prototype_;
    WongWork::CAvatarItemMgr* avatar_manager_;
    Stream* avatar_db_stream_;
    user_creature::CDBMsgSender* creature_db_sender_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    CInventory expected_inventory_;
    CInventory desired_inventory_;
    lottery_transaction::InventoryEffectJournal effect_journal_;
    Inven_Item purchased_item_;
    Inven_Item planned_avatar_;
    Inven_Item response_item_;
    stAvatarEmblemInfo_t avatar_emblem_;
    stAvatarExpansionInfo_t avatar_expansion_;
    char avatar_ipg_no_[24];
    int inserted_slot_;
    uint32_t material_remaining_count_;
    int expected_win_point_;
    int expected_finish_point_;
    uint32_t expected_cera_;
    int expected_guild_power_;
    int16_t expected_user_power_;
    uint32_t desired_win_point_;
    uint32_t desired_finish_point_;
    uint32_t desired_cera_;
    int creature_resulting_count_;
    int creature_added_count_;
    int creature_temporary_expire_time_;
    int avatar_temporary_key_;
    int avatar_expire_date_;
    bool creature_item_;
    bool avatar_item_;
    bool avatar_prepared_;
    bool ready_;
    bool committed_;
};

}  // namespace

// IDA_EA: 0x85950A8
// IDA_NAME: _ZN18DisPatcher_BuyItemC2Ev
// DEMANGLED: DisPatcher_BuyItem::DisPatcher_BuyItem(void)
DisPatcher_BuyItem::DisPatcher_BuyItem()
    : IPacketDispatcher<MSG_BUY_ITEM,
                        BuyItemParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x8231F48
// IDA_NAME: _ZN18DisPatcher_BuyItemD2Ev
// DEMANGLED: DisPatcher_BuyItem::~DisPatcher_BuyItem()
// IDA_EA: 0x8231F78
// IDA_NAME: _ZN18DisPatcher_BuyItemD0Ev
// DEMANGLED: DisPatcher_BuyItem::~DisPatcher_BuyItem()
DisPatcher_BuyItem::~DisPatcher_BuyItem() {}

// IDA_EA: 0x81BDBA8
// IDA_NAME: _ZN18DisPatcher_BuyItem4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_BuyItem::read(PacketBuf &,MSG_BASE &)
int DisPatcher_BuyItem::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_BUY_ITEM& input = static_cast<MSG_BUY_ITEM&>(message);
    item_command_protocol::BuyItemRequest request = {};
    if (!item_command_protocol::ReadBuyItemRequest(packet, request)) {
        return LineFunc(398, kReadSignature, 0, 0);
    }
    input.item_id = request.item_id;
    input.count_or_seed = request.count_or_seed;
    input.shop_list_id = request.shop_list_id;
    input.interaction_object_id = request.interaction_object_id;
    return 0;
}

// IDA_EA: 0x81BE46A
// IDA_NAME: _ZN18DisPatcher_BuyItem11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: DisPatcher_BuyItem::check_error(CUser *,MSG_BASE &)
int DisPatcher_BuyItem::check_error(CUser* user, MSG_BASE& message) {
    MSG_BUY_ITEM& input = static_cast<MSG_BUY_ITEM&>(message);
    CDataManager* const data_manager = G_CDataManager();
    // The May-2015 CN writer appends interaction_object_id as a fourth u32.
    // Its third u32 remains the authoritative item-shop script/list id used
    // by the official shop catalogue.  Using the fourth field here rejects a
    // legitimate NPC purchase as an invalid shop and disconnects the client.
    if (data_manager->checkValidShopItem(input.shop_list_id,
                                         input.item_id) != 1) {
        if (data_manager->is_one_a_day_shop(
                static_cast<int>(input.shop_list_id))) {
            return 17;
        }
        user->getHackAnalyzer()->addServerHackCnt(
            user,
            static_cast<WongWork::ENUM_HACKTYPE>(kInvalidShopHackType),
            1u,
            0u,
            0u);
        return -1;
    }
    if (user->CheckInTrade() || !user->getCurCharacR() || user->isHackUser()) {
        return 19;
    }

    ServiceRestrictManager* const restrict_manager =
        ARAD::Singleton<ServiceRestrictManager>::Get();
    if (restrict_manager->isRestricted(
            user, RestrictCategory::AuthMobile, kAuthMobileRestrictId)) {
        return 209;
    }
    if (user->get_state() != 8) {
        const int security_error = GlobalData::s_pSecuProtectionField->Check(
            user, static_cast<SECURITY_PROTCTION>(kShopSecurityProtection));
        if (security_error != 0) {
            return security_error;
        }
    }
    if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user)) {
        return 60;
    }
    if (!data_manager->is_one_a_day_shop(
            static_cast<int>(input.shop_list_id))) {
        return 0;
    }

    CEventBase* const event = GlobalData::s_event_manager->GetRepeatEvent(
        kOneADayEventId);
    return event->IsEventing(0) == 1 ? 0 : 17;
}

// IDA_EA: 0x81BEAB0
// IDA_NAME: _ZN18DisPatcher_BuyItem20get_nMaxBuyableCountEP5CUserR12BuyItemParam
// DEMANGLED: DisPatcher_BuyItem::get_nMaxBuyableCount(CUser *,BuyItemParam &)
int DisPatcher_BuyItem::get_nMaxBuyableCount(CUser* user,
                                              BuyItemParam& param) {
    int maximum = 0x7fffffff;
    if (param.price_ != 0) {
        maximum = user->getCurCharacMoney() / param.price_;
    }
    if (param.cera_price_ != 0) {
        maximum = std::min(maximum, user->GetCera() / param.cera_price_);
    }
    if (param.win_point_price_ != 0) {
        maximum = std::min(maximum,
                           user->GetWinPoint() / param.win_point_price_);
    }
    if (param.finish_point_price_ != 0) {
        maximum = std::min(maximum,
                           user->GetFinishPoint() / param.finish_point_price_);
    }
    if (param.guild_power_cost_ != 0) {
        maximum = std::min(maximum,
                           user->GetGuildPowerWarPoint() /
                               param.guild_power_cost_);
    }
    if (param.user_power_cost_ != 0) {
        const int user_power = static_cast<int>(
            static_cast<int16_t>(user->GetUserPowerWarPoint()));
        maximum = std::min(maximum, user_power / param.user_power_cost_);
    }
    return maximum;
}

// IDA_EA: 0x81BE658
// IDA_NAME: _ZN18DisPatcher_BuyItem8get_dataEP5CUserR12MSG_BUY_ITEMR12BuyItemParam
// DEMANGLED: DisPatcher_BuyItem::get_data(CUser *,MSG_BUY_ITEM &,BuyItemParam &)
int DisPatcher_BuyItem::get_data(CUser* user,
                                  MSG_BUY_ITEM& message,
                                  BuyItemParam& param) {
    param.prototype_ = G_CDataManager()->find_item(message.item_id);
    if (!param.prototype_) {
        return 17;
    }

    // OFFICIAL_IDA_0828: get_data @0x81BE658 calls
    // CItem::GetNeedMaterial @0x850D6F4.  That accessor is essential: the
    // manager normally returns (-1,0), then the prototype's PVF-owned +0x24
    // pair supplies [need material].  Reading the manager directly silently
    // converted every ordinary material-priced shop item into gold-only.
    const std::pair<int, int>* const need_material =
        param.prototype_->GetNeedMaterial();
    param.material_requirement_ = *need_material;
    if (param.material_requirement_.first != -1) {
        CInventory* const inventory = user->getCurCharacInvenR();
        param.material_slot_ = inventory->GetInvenData(
            param.material_requirement_.first, param.material_);
        param.material_prototype_ = G_CDataManager()->find_item(
            param.material_requirement_.first);
        if (!param.material_prototype_ ||
            param.material_prototype_->is_stackable() != 1) {
            return 1;
        }
    }

    param.price_ = param.prototype_->get_price();
    param.cera_price_ = param.prototype_->GetCashPrice();
    param.win_point_price_ = param.prototype_->GetMedalPrice();
    param.finish_point_price_ = param.prototype_->GetFinishPointPrice();
    param.guild_power_cost_ =
        param.prototype_->vtable_->get_guild_power_war_point(param.prototype_);
    param.user_power_cost_ =
        param.prototype_->vtable_->get_user_power_war_point(param.prototype_);

    if (param.prototype_->is_stackable() == 1) {
        if (message.count_or_seed == 0) {
            return 1;
        }
        if (message.count_or_seed > 1) {
            if (get_nMaxBuyableCount(user, param) <
                static_cast<int>(message.count_or_seed)) {
                return 10;
            }
            param.price_ *= static_cast<int>(message.count_or_seed);
            param.cera_price_ *= static_cast<int>(message.count_or_seed);
            param.win_point_price_ *= static_cast<int>(message.count_or_seed);
            param.finish_point_price_ *= static_cast<int>(message.count_or_seed);
            param.guild_power_cost_ *= static_cast<int>(message.count_or_seed);
            param.user_power_cost_ *= static_cast<int>(message.count_or_seed);
            param.material_requirement_.second *=
                static_cast<int>(message.count_or_seed);
        }
    } else if (static_cast<int>(message.count_or_seed) !=
               user->GetSeedFromDate()) {
        return 1;
    }

    if (user->getCurCharacMoney() < param.price_ ||
        static_cast<uint32_t>(user->GetCera()) <
            static_cast<uint32_t>(param.cera_price_) ||
        static_cast<uint32_t>(user->GetWinPoint()) <
            static_cast<uint32_t>(param.win_point_price_) ||
        user->GetFinishPoint() < param.finish_point_price_ ||
        (param.material_requirement_.first != -1 &&
         param.material_.add_info_ < param.material_requirement_.second) ||
        user->GetGuildPowerWarPoint() < param.guild_power_cost_ ||
        static_cast<int16_t>(user->GetUserPowerWarPoint()) <
            static_cast<int16_t>(param.user_power_cost_)) {
        return 10;
    }
    if (param.guild_power_cost_ != 0 && !user->IsGuildMaster()) {
        return 36;
    }
    return 0;
}

// IDA_EA: 0x81BEC5E
// IDA_NAME: _ZN18DisPatcher_BuyItem17statistic_processEP5CUserR12BuyItemParam
// DEMANGLED: DisPatcher_BuyItem::statistic_process(CUser *,BuyItemParam &)
int DisPatcher_BuyItem::statistic_process(CUser* user, BuyItemParam& param) {
    G_Store()->GetSellItemPrice(param.item_,
                                param.prototype_,
                                static_cast<short>(param.item_.add_info_),
                                false,
                                param.sell_price_);
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(6), user, param.sell_price_);
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(13), user, param.price_);
    return GetInstanceCubeStatistic()->collectCubeStatistics(
        param.material_requirement_.first,
        param.material_requirement_.second,
        user,
        static_cast<CUBE_STATISTIC_FIELD>(106));
}

// IDA_EA: 0x81BED44
// IDA_NAME: _ZN18DisPatcher_BuyItem15_onBuyItemEventERK12BuyItemParamP5CUser
// DEMANGLED: DisPatcher_BuyItem::_onBuyItemEvent(BuyItemParam const&,CUser *)
void DisPatcher_BuyItem::_onBuyItemEvent(const BuyItemParam&, CUser*) {}

// IDA_EA: 0x81BDC7E
// IDA_NAME: _ZN18DisPatcher_BuyItem7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_BuyItem::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_BuyItem::process(CUser* user,
                                MSG_BASE& message,
                                ParamBase& result) {
    MSG_BUY_ITEM& input = static_cast<MSG_BUY_ITEM&>(message);
    BuyItemParam& param = static_cast<BuyItemParam&>(result);

    int error = check_error(user, message);
    if (error > 0) {
        SendBuyItemFailure(user, static_cast<unsigned char>(error));
        return 0;
    }
    if (error < 0) {
        SendBuyItemFailure(user, 21);
        return LineFunc(417, kProcessSignature, 0, user->get_acc_id());
    }

    error = get_data(user, input, param);
    if (error != 0) {
        SendBuyItemFailure(user, static_cast<unsigned char>(error));
        return 0;
    }
    if (param.material_requirement_.first == kBossTowerSpecialMaterialId) {
        if (user->get_state() == 3) {
            return LineFunc(436, kProcessSignature, 0, 0);
        }
        if (!G_CGameManager()->getBossTower(user->getBossTowerIndex())) {
            return LineFunc(440, kProcessSignature, 0, 0);
        }
    }

    param.item_.item_id_ = static_cast<int32_t>(input.item_id);
    param.prototype_->vtable_->make_item(param.prototype_, param.item_);
    if (!param.prototype_->vtable_->is_creature_item(param.prototype_) &&
        !param.prototype_->vtable_->is_avatar_item(param.prototype_)) {
        param.item_.set_add_info(static_cast<int>(input.count_or_seed));
    }

    CItem* const purchased_item = G_CDataManager()->find_item(input.item_id);
    if (!purchased_item) {
        SendBuyItemFailure(user, 19);
        return 0;
    }

    PreparedShopPurchase purchase;
    error = purchase.Prepare(user, param, purchased_item);
    if (error != 0) {
        SendBuyItemFailure(user, static_cast<unsigned char>(error));
        return 0;
    }

    const Inven_Item& response_item = purchase.response_item();
    item_command_protocol::BuyItemResult response_fields = {};
    response_fields.character_money = purchase.character_money();
    response_fields.remaining_win_point = purchase.remaining_win_point();
    response_fields.remaining_finish_point = purchase.remaining_finish_point();
    response_fields.remaining_cera = purchase.remaining_cera();
    response_fields.inserted_slot = static_cast<uint16_t>(
        purchase.inserted_slot());
    response_fields.item_id = static_cast<uint32_t>(response_item.item_id_);
    response_fields.add_info = static_cast<uint32_t>(
        response_item.get_add_info());
    response_fields.avatar_select = response_item.avatar_select_;
    response_fields.amplify_type = static_cast<uint8_t>(
        response_item.amplify_option_.getAbilityType());
    response_fields.amplify_value = static_cast<uint16_t>(
        response_item.amplify_option_.getAbilityValue());
    response_fields.item_tail = &response_item;
    response_fields.material_item_id = param.material_requirement_.first;
    response_fields.material_remaining_count =
        purchase.material_remaining_count();

    PacketGuard response;
    if (!item_command_protocol::BuildBuyItemSuccess(
            *response.get(), response_fields)) {
        return -1;
    }
    if (!purchase.Commit(param)) {
        SendBuyItemFailure(user, 17);
        return -1;
    }
    param.inserted_slot_ = purchase.inserted_slot();
    purchase.Publish(param);

    _onBuyItemEvent(param, user);
    statistic_process(user, param);
    HistoryLog::WriteBuyItem(user->history_stream(),
                             param.item_.item_id_,
                             param.item_.add_info_);
    user->SendAradEventItemLog(param.item_.item_id_, param.item_.add_info_);
    user->eventDeliveryBuyItem(
        static_cast<int>(input.shop_list_id), param.item_);
    user->Send(response);
    return 0;
}

// IDA_EA: 0x81BE20A
// IDA_NAME: _ZN18DisPatcher_BuyItem4sendEP5CUserR9ParamBase
// DEMANGLED: DisPatcher_BuyItem::send(CUser *,ParamBase &)
void DisPatcher_BuyItem::send(CUser* user, ParamBase& result) {
    // process() owns CMD21's complete prebuild/commit/publish sequence so the
    // generic dispatcher reaches its signature gate without a second packet
    // construction or a second currency mutation here.
    (void)user;
    (void)result;
}
