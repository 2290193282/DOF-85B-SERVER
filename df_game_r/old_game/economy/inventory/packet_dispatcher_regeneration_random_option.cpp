#include "old_game/economy/inventory/packet_dispatcher_regeneration_random_option.h"
#include "infra/network/packet/PacketEnum.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "old_game/economy/inventory/item.h"
#include "infra/network/dispatcher/current_cn_command_response.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "common/manager/statistc_proxy_abi.h"
#include "old_data/PVF/equipment/random_option_script.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"
#include "common/config.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "infra/log/format/trace.h"
#include <memory>
#include <new>
#include <cstring>

namespace {

const char kReadSignature[] =
    "virtual int Dispather_RegenerationRandomOption::read(PacketBuf&, MSG_BASE&)";
const char kCheckStateSignature[] =
    "virtual int Dispather_RegenerationRandomOption::check_state(CUser*, PacketBuf&)";
const char kSendSignature[] =
    "virtual void Dispather_RegenerationRandomOption::send(CUser*, ParamBase&)";


bool BuildRegenerationInventoryProjection(CInventory& inventory,
                                          const int slots[2],
                                          int result_slot,
                                          PacketGuard& packet) {
  // NOTI14 updates an existing ordinary equipment object in place. Removing
  // its network projection first makes the next row construct the new
  // prototype, including its selected part and usable profession.
  const INVEN_TYPE inventory_type = static_cast<INVEN_TYPE>(1);
  const int record_count =
      3 + (slots[0] != result_slot ? 1 : 0) + (slots[1] != result_slot ? 1 : 0);
  item_trade_notification::ItemNotificationTail empty_tail = {};
  if (!packet.get() || packet.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST) != 1 ||
      packet.put_byte(static_cast<int>(static_cast<ENUM_ITEMSPACE>(0))) != 1 ||
      packet.put_short(record_count) != 1 ||
      !item_trade_notification::AppendEmptyItemNotificationRecord(
          *packet.get(), static_cast<uint16_t>(result_slot), -1, 0, empty_tail) ||
      inventory.MakeItemPacket(inventory_type, result_slot, packet) != 1) {
    return false;
  }
  for (unsigned index = 0; index < 2; ++index) {
    if (slots[index] != result_slot &&
        inventory.MakeItemPacket(inventory_type, slots[index], packet) != 1) {
      return false;
    }
  }
  return inventory.MakeItemPacket(inventory_type, 0, packet) == 1 && packet.finalize(true) != 0 &&
         packet.is_finallized() && packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


bool BuildRegenerationSuccessResponse(int result_slot, PacketGuard& packet) {
  return packet.get() && packet.put_header(1, ENUM_CMDPACKET_REGENERATION_RANDOM_OPTION) == 1 &&
         packet.put_byte(1) == 1 && packet.put_short(result_slot) == 1 &&
         packet.finalize(true) != 0 && packet.is_finallized() &&
         packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


int CommitRegeneratedEquipment(CUser& user,
                               const int slots[2],
                               const Inven_Item inputs[2],
                               const Inven_Item& reward,
                               int cost,
                               int& result_slot,
                               PacketGuard& inventory_projection,
                               PacketGuard& success_response) {
  tower_quickslot::ScopedInsertContext tower_insert_context(&user);
  CInventory* const live = user.getCurCharacInvenW();
  if (!live || cost < 0 || reward.item_category_ != 1)
    return 19;
  std::unique_ptr<InventoryMemory> expected_memory(new (std::nothrow) InventoryMemory);
  std::unique_ptr<InventoryMemory> desired_memory(new (std::nothrow) InventoryMemory);
  std::unique_ptr<CInventory> expected(new (std::nothrow) CInventory);
  std::unique_ptr<CInventory> desired(new (std::nothrow) CInventory);
  if (!expected_memory || !desired_memory || !expected || !desired ||
      !expected->SetInventoryMemory(expected_memory.get()) ||
      !desired->SetInventoryMemory(desired_memory.get()) ||
      !expected->copy_transaction_state(*live) || !desired->copy_transaction_state(*expected))
    return 19;
  desired->detach_transaction_observers();
  for (unsigned index = 0; index < 2; ++index) {
    const Inven_Item* const source = expected->GetInvenRef(1, slots[index]);
    if (!source || std::memcmp(source, &inputs[index], sizeof(Inven_Item)))
      return 19;
  }
  const unsigned money = static_cast<unsigned>(desired->get_money());
  if (static_cast<unsigned>(cost) > money)
    return 10;
  lottery_transaction::InventoryEffectJournal effects;
  desired->set_money(money - static_cast<unsigned>(cost));
  if (cost)
    effects.RecordMoneySubtract(money - static_cast<unsigned>(cost),
                                static_cast<unsigned>(cost),
                                static_cast<unsigned>(cost),
                                47);
  for (unsigned index = 0; index < 2; ++index) {
    if (!lottery_transaction::PreviewDeleteInventoryItem(*desired,
                                                         static_cast<INVEN_TYPE>(1),
                                                         slots[index],
                                                         1,
                                                         static_cast<eItemDelReason>(46),
                                                         effects))
      return 19;
  }
  result_slot = lottery_transaction::PreviewInsertInventoryItem(
      *desired, reward, static_cast<eItemAddReason>(54), effects);
  if (result_slot < 0 || !effects.Prepare(user))
    return 19;
  // Serialization needs the actor for Chronicle/PvP projection. Attach only
  // after all detached preview mutations, then detach before committing.
  desired->set_parent(&user);
  const bool packets_prepared =
      BuildRegenerationInventoryProjection(*desired, slots, result_slot, inventory_projection) &&
      BuildRegenerationSuccessResponse(result_slot, success_response);
  desired->detach_transaction_observers();
  if (!packets_prepared)
    return 19;
  if (!live->commit_transaction_state(*expected, *desired))
    return 19;
  if (user.SaveInventory() != 1) {
    return live->commit_transaction_state(*desired, *expected) ? 19 : 4;
  }
  effects.Publish(user);
  return 0;
}


} // namespace

// IDA_EA: 0x82316D0
// IDA_NAME: _ZN16stRegenROIResultC2Ev
// DEMANGLED: stRegenROIResult::stRegenROIResult(void)


stRegenROIResult::stRegenROIResult() : ParamBase(), result_code(0), item_slot(0) {
}


// IDA_EA: 0x8246E1A / 0x8246E4A
// IDA_NAME: _ZN16stRegenROIResultD2Ev / D0Ev
// DEMANGLED: stRegenROIResult::~stRegenROIResult()


stRegenROIResult::~stRegenROIResult() {
}


// IDA_EA: 0x81D69D2
// IDA_NAME: _ZN34Dispather_RegenerationRandomOption4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispather_RegenerationRandomOption::read(PacketBuf &,MSG_BASE &)


int Dispather_RegenerationRandomOption::read(PacketBuf& packet, MSG_BASE& message) {
  MSG_REGENERATION_RANDOM_OPTION& request = static_cast<MSG_REGENERATION_RANDOM_OPTION&>(message);
  if (packet.get_short(request.first_item_slot) != 1) {
    return LineFunc(16595, kReadSignature, 0, 0);
  }
  if (packet.get_short(request.second_item_slot) != 1) {
    return LineFunc(16598, kReadSignature, 0, 0);
  }
  if (packet.get_short(request.select_part) != 1) {
    return LineFunc(16602, kReadSignature, 0, 0);
  }
  if (packet.get_short(request.regeneration_mode) != 1) {
    return LineFunc(16605, kReadSignature, 0, 0);
  }
  return packet.is_business_read_complete() ? 0 : LineFunc(16606, kReadSignature, 0, 0);
}


// IDA_EA: 0x81D6AF4
// IDA_NAME:
// _ZN34Dispather_RegenerationRandomOption7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispather_RegenerationRandomOption::process(CUser *,MSG_BASE
// &,ParamBase &)


int Dispather_RegenerationRandomOption::process(CUser* user, MSG_BASE& message, ParamBase& param) {
  const MSG_REGENERATION_RANDOM_OPTION& request =
      static_cast<const MSG_REGENERATION_RANDOM_OPTION&>(message);
  stRegenROIResult& result = static_cast<stRegenROIResult&>(param);
  result.result_code = 0;
  result.item_slot = 0;
  if (!user || !user->getCurCharacInvenR() || !user->getCurCharacInvenW() ||
      request.first_item_slot == request.second_item_slot ||
      request.first_item_slot < oldsrv::config::kMainInventoryEquipmentSlotFirst ||
      request.first_item_slot > oldsrv::config::kMainInventoryEquipmentSlotLast ||
      request.second_item_slot < oldsrv::config::kMainInventoryEquipmentSlotFirst ||
      request.second_item_slot > oldsrv::config::kMainInventoryEquipmentSlotLast) {
    result.result_code = 19;
    return 0;
  }

  Inven_Item input_items[2];
  CItem* item_prototypes[2] = {0, 0};
  const int slots[2] = {request.first_item_slot, request.second_item_slot};
  uint8_t preserve_seal_or_state = 1;

  for (int index = 0; index <= 1; ++index) {
    const Inven_Item* const source = user->getCurCharacInvenR()->GetInvenRef(1, slots[index]);
    if (!source) {
      result.result_code = 19;
      return 0;
    }
    std::memcpy(&input_items[index], source, sizeof(Inven_Item));
    if (input_items[index].isEmpty() || !input_items[index].isEquipableItemType() ||
        input_items[index].chronicle_random_option_.random_option_.empty()) {
      result.result_code = 19;
      return 0;
    }

    item_prototypes[index] = G_CDataManager()->find_item(input_items[index].item_id_);
    if (item_prototypes[index] == 0 ||
        item_prototypes[index]->vtable_->is_random_option(item_prototypes[index]) != 1) {
      result.result_code = 19;
      return 0;
    }
    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 16) != 0) {
      result.result_code = 209;
      return 0;
    }
    const int security_error =
        GlobalData::s_pSecuProtectionField->Check(user, static_cast<SECURITY_PROTCTION>(27));
    if (security_error != 0) {
      result.result_code = security_error;
      return 0;
    }
    if (user->CheckItemLock(1, slots[index])) {
      result.result_code = 213;
      return 0;
    }
    if (input_items[index].seal_or_state_ != 1) {
      preserve_seal_or_state = 0;
    }
  }

  const uint8_t reseal_count =
      static_cast<uint8_t>((static_cast<unsigned int>(input_items[0].GetReSealCount()) +
                            static_cast<unsigned int>(input_items[1].GetReSealCount()) + 1u) /
                           2u);
  const int rarity = item_prototypes[0]->get_rarity();
  if ((rarity != 2 && rarity != 3) || item_prototypes[1]->get_rarity() != rarity) {
    result.result_code = 19;
    return 0;
  }
  int cost = 0;
  Inven_Item generated_item;
  const int regeneration_error = G_CDataManager()->get_regeneration_roi()->RegenerateForRarity(
      item_prototypes[0]->getUsableLevel(),
      item_prototypes[1]->getUsableLevel(),
      request.select_part,
      request.regeneration_mode,
      cost,
      generated_item,
      user,
      rarity);
  if (regeneration_error != 0) {
    result.result_code = regeneration_error;
    return 0;
  }

  generated_item.seal_or_state_ = preserve_seal_or_state;
  generated_item.SetReSealCount(reseal_count);
  int inserted_slot = -1;
  PacketGuard inventory_projection;
  PacketGuard success_response;
  result.result_code = CommitRegeneratedEquipment(*user,
                                                  slots,
                                                  input_items,
                                                  generated_item,
                                                  cost,
                                                  inserted_slot,
                                                  inventory_projection,
                                                  success_response);
  if (result.result_code)
    return 0;
  result.item_slot = static_cast<uint16_t>(inserted_slot);
  const char* const date = GlobalData::s_systemTime_.getCurDate();
  const int level_section = user->get_charac_10_level_section();
  statistc_proxy::add(user, "log_random_option", "regen_cnt", 1, "%d,'%s'", level_section, date);
  if (cost > 0) {
    statistc_proxy::add(
        user, "log_random_option", "regen_gold", cost, "%d,'%s'", level_section, date);
  }
  user->history_log().RandomOption(generated_item, static_cast<randomOptionReason::T>(1));
  const int projection_rc = user->Send(inventory_projection);
  const int response_rc = projection_rc == 1 ? user->Send(success_response) : 0;
  LogManager::logFormat(1,
                        "packet_dispatcher_regeneration_random_option.cpp",
                        kSendSignature,
                        0,
                        "[MAGIC_SEAL][RESULT] result_slot=%d item_id=%u cost=%d rebuild=1 "
                        "projection_rc=%d ack_rc=%d",
                        inserted_slot,
                        static_cast<unsigned>(generated_item.item_id_),
                        cost,
                        projection_rc,
                        response_rc);
  // Both packets were prepared before commit. The template's negative
  // process result skips send(), preventing a second or premature ACK.
  return -1;
}


// IDA_EA: 0x81D7278
// IDA_NAME: _ZN34Dispather_RegenerationRandomOption4sendEP5CUserR9ParamBase
// DEMANGLED: Dispather_RegenerationRandomOption::send(CUser *,ParamBase &)


void Dispather_RegenerationRandomOption::send(CUser* user, ParamBase& param) {
  const stRegenROIResult& result = static_cast<const stRegenROIResult&>(param);
  if (result.result_code != 0) {
    if (!oldsrv::current_cn_command_response::SendError(
            user, ENUM_CMDPACKET_REGENERATION_RANDOM_OPTION, result.result_code)) {
      (void)LineFunc(16716,
                     kSendSignature,
                     result.result_code,
                     user ? static_cast<unsigned int>(user->get_acc_id()) : 0u);
    }
    return;
  }

  PacketGuard packet;
  packet.put_header(1, ENUM_CMDPACKET_REGENERATION_RANDOM_OPTION);
  packet.put_byte(1);
  packet.put_short(result.item_slot);
  packet.finalize(true);
  user->Send(packet);
}


// IDA_EA: 0x8232984
// IDA_NAME:
// _ZN34Dispather_RegenerationRandomOption11check_stateEP5CUserR9PacketBuf
// DEMANGLED: Dispather_RegenerationRandomOption::check_state(CUser *, PacketBuf
// &)


int Dispather_RegenerationRandomOption::check_state(CUser* user, PacketBuf&) {
  if (user->get_state() <= 2 || user->getCurCharacR() == 0) {
    return LineFunc(2208, kCheckStateSignature, 0, 0);
  }
  if (user->CheckInTrade()) {
    return LineFunc(2212, kCheckStateSignature, 0, 0);
  }
  return 0;
}


// IDA_EA: 0x8244D64 / 0x8244D94
// IDA_NAME: _ZN34Dispather_RegenerationRandomOptionD2Ev / D0Ev
// DEMANGLED:
// Dispather_RegenerationRandomOption::~Dispather_RegenerationRandomOption()


Dispather_RegenerationRandomOption::~Dispather_RegenerationRandomOption() {
}


// IDA_EA: 0x85977C2
// IDA_NAME: _ZN34Dispather_RegenerationRandomOptionC2Ev
// DEMANGLED:
// Dispather_RegenerationRandomOption::Dispather_RegenerationRandomOption(void)


Dispather_RegenerationRandomOption::Dispather_RegenerationRandomOption()
    : IPacketDispatcher<MSG_REGENERATION_RANDOM_OPTION,
                        stRegenROIResult,
                        static_cast<ch_state>(0)>() {
}


// IDA_EA: 0x824FF82 / 0x82500D2 / 0x825D68A / 0x825D71C / 0x825C166 /
//         0x825C196 / 0x8598CA6
template class IPacketDispatcher<MSG_REGENERATION_RANDOM_OPTION,
                                 stRegenROIResult,
                                 static_cast<ch_state>(0)>;
