#include "old_game/appearance/pet/creature_growth_runtime.h"
#ifndef CREATURE_GROWTH_CORE_TEST
#include "old_data/db/creature/db_creature_growth.h"
#ifndef CREATURE_GROWTH_RUNTIME_TEST
#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/mt_rand.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/creature/creature_script.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/packet_dispatcher_stackable_action_use.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#endif
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>

namespace carry_gold {
bool HasPendingUser(int uid);
}

namespace avatar_emblem_mutation {
bool HasPendingUser(int uid);
}

namespace increase_chance_lottery {
bool HasPendingUser(int uid);
}

namespace expert_job_giveup {
bool HasPendingUser(const CUser* user);
}

namespace raid_inventory_reward {
bool HasPendingUser(int uid);
}

namespace cn_rental {
bool HasPendingUser(int uid);
}

namespace cn12_event11_bridge {
bool HasPending(int uid);
}

namespace creature_growth {
namespace {

Catalog catalog;

struct Token {
  DNFLEX_TOKEN type;
  int integer;
  float real;
  std::string text;
};


bool ReadCatalog(Catalog& result) {
  if (!loadRDARScriptFile("", "creature/common/creaturegroup.cre"))
    return false;
  std::vector<Token> tokens;
  for (unsigned index = 0; index < 10000u; ++index) {
    Token token = {};
    token.type = ScanAll(&token.integer, &token.real, &token.text);
    if (token.type == DNF_TOK_EOF)
      break;
    if (token.type != DNF_TOK_TYPE && token.type != DNF_TOK_DECIMAL &&
        token.type != DNF_TOK_HEXADECIMAL)
      return false;
    tokens.push_back(token);
    if (index == 9999u)
      return false;
  }
  size_t position = 0;
  const auto tag = [&](const char* name) -> bool {
    if (position >= tokens.size() || tokens[position].type != DNF_TOK_TYPE ||
        tokens[position].text != name)
      return false;
    ++position;
    return true;
  };
  const auto number = [&](uint32_t& value) -> bool {
    if (position >= tokens.size() || tokens[position].type == DNF_TOK_TYPE ||
        tokens[position].integer <= 0)
      return false;
    value = static_cast<uint32_t>(tokens[position++].integer);
    return true;
  };
  std::set<uint32_t> groups;
  while (position < tokens.size()) {
    uint32_t group = 0;
    if (!tag("[creature growth group]") || !number(group) || !groups.insert(group).second)
      return false;
    while (position < tokens.size() && tokens[position].text != "[/creature growth group]") {
      uint32_t type = 0, material = 0;
      if (!tag("[convert type]") || !number(type) || type > 4 || !number(material))
        return false;
      unsigned rows = 0;
      while (position < tokens.size() && tokens[position].text != "[/convert type]") {
        Rule rule;
        rule.group = group;
        rule.type = type;
        rule.material = material;
        if (!tag("[convert info]") || !number(rule.count) || rule.count > INT_MAX)
          return false;
        std::vector<uint32_t> values;
        while (position < tokens.size() && tokens[position].type != DNF_TOK_TYPE) {
          uint32_t value = 0;
          if (!number(value) || values.size() >= 64u)
            return false;
          values.push_back(value);
        }
        if (!tag("[/convert info]"))
          return false;
        if (type == 1 || type == 2) {
          if (values.size() < 2 || (type == 1 && values.size() != 2))
            return false;
          rule.sources.push_back(values[0]);
          rule.targets.assign(values.begin() + 1, values.end());
        } else if (type == 3) {
          if (values.size() < 5 || values.size() % 2 != 1)
            return false;
          const size_t count = (values.size() - 1) / 2;
          // Native type3 accepts its base and every weighted target as inputs.
          rule.sources.assign(values.begin(), values.begin() + 1 + count);
          rule.targets.assign(values.begin() + 1, values.begin() + 1 + count);
          rule.weights.assign(values.begin() + 1 + count, values.end());
          unsigned long long total = 0;
          for (const auto weight : rule.weights)
            total += weight;
          if (total != 10000u)
            return false;
        } else {
          if (values.size() < 2)
            return false;
          rule.sources = values;
          rule.targets = values;
        }
        result.rules.push_back(rule);
        ++rows;
      }
      if (!rows || !tag("[/convert type]"))
        return false;
    }
    if (!tag("[/creature growth group]"))
      return false;
  }
  result.valid = !result.rules.empty();
  return result.valid;
}


#ifndef CREATURE_GROWTH_CORE_TEST
struct Pending {
  CUser* owner;
  creature_growth_db::Request request;
  bool applied;
  uint32_t retry_at;


  Pending() : owner(0), applied(false), retry_at(0) {
    std::memset(&request, 0, sizeof(request));
  }


};

std::map<int, Pending> pending;
std::mutex pending_mutex;
std::atomic<uint32_t> sequence(1u);
const uint32_t nonce =
    static_cast<uint32_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());


uint64_t NewToken() {
  uint32_t value = sequence.fetch_add(1);
  if (!value)
    value = sequence.fetch_add(1);
  return (static_cast<uint64_t>(std::time(0)) << 32) | (value * 0x9e3779b9u ^ nonce);
}


uint32_t LoginTick(CUser* user) {
  return user && user->getCurCharacR() ? static_cast<uint32_t>(user->GetLoginTick()) : 0u;
}


bool Identity(CUser* user, const creature_growth_db::Request& request) {
  return user && user->GetUID() == request.user_idx &&
         static_cast<uint32_t>(user->get_unique_id()) == request.unique_id &&
         static_cast<uint32_t>(user->get_acc_id()) == request.account_id &&
         static_cast<uint32_t>(user->getCurCharacNo()) == request.charac_no &&
         user->GetServerGroup() == request.server_group && LoginTick(user) == request.login_tick;
}


bool KnownTarget(uint32_t target, int level) {
  CItem* const prototype = G_CDataManager() ? G_CDataManager()->find_item(target) : 0;
  if (!prototype || !prototype->vtable_ || prototype->is_stackable() ||
      prototype->vtable_->get_item_type(prototype) != oldsrv::config::kEquipmentTypeCreature)
    return false;
  const int species = static_cast<CEquipItem*>(prototype)->get_creature_species();
  user_creature::CCreatureScript* const script =
      user_creature::GetInstanceCreatureScriptMgr()
          ? user_creature::GetInstanceCreatureScriptMgr()->FindCreatureScript(species)
          : 0;
  return species > 0 && script && script->GetItemId() == static_cast<int>(target) &&
         script->GetMaxLevel() >= level && script->IsItemGrowCreature() == 0;
}


bool SendResult(CUser* user, const creature_growth_db::Request& request, uint8_t error) {
  PacketGuard packet;
  packet.put_header(1, ENUM_CMDPACKET_USE_STACKABLE_ACTION);
  packet.put_byte(error ? 0 : 1);
  if (error)
    packet.put_byte(error);
  packet.put_short(static_cast<uint16_t>(request.material_slot));
  packet.put_byte(0);
  packet.put_byte(kAction);
  if (!packet.finalize(true))
    return false;
  return user->Send(packet) == 1;
}


#endif

} // namespace


const Catalog& Config() {
  return catalog;
}


const Rule* FindRule(uint32_t material, uint32_t source) {
  if (!catalog.valid || material != kMaterial)
    return 0;
  // Native action values [0,1,1,2,3] search allowed types in this order.
  for (uint32_t type = 1; type <= 3; ++type) {
    for (const auto& rule : catalog.rules) {
      if (rule.group == 1 && rule.type == type && rule.material == material &&
          std::find(rule.sources.begin(), rule.sources.end(), source) != rule.sources.end())
        return &rule;
    }
  }
  return 0;
}


bool TargetAllowed(const Rule& rule, uint32_t target) {
  return std::find(rule.targets.begin(), rule.targets.end(), target) != rule.targets.end();
}


uint32_t TargetForRoll(const Rule& rule, uint32_t roll) {
  if (rule.targets.empty())
    return 0;
  if (rule.weights.empty())
    return roll < rule.targets.size() ? rule.targets[roll] : 0;
  if (rule.weights.size() != rule.targets.size())
    return 0;
  uint32_t accumulated = 0;
  for (size_t index = 0; index < rule.weights.size(); ++index) {
    if (rule.weights[index] > UINT_MAX - accumulated)
      return 0;
    accumulated += rule.weights[index];
    if (roll < accumulated)
      return rule.targets[index];
  }
  return 0;
}


bool Initialize() {
  if (catalog.valid)
    return true;
  Catalog loaded;
  if (!ReadCatalog(loaded))
    return false;
  catalog = loaded;
  return true;
}


#ifndef CREATURE_GROWTH_CORE_TEST


bool HasPendingUser(int uid) {
  std::lock_guard<std::mutex> lock(pending_mutex);
  return pending.find(uid) != pending.end();
}


int Check(CUser* user, int material_slot, int item_space, int pet_slot, uint32_t arg4) {
  if (!user || !catalog.valid || user->get_state() != 3 || !user->getCurCharacR() ||
      !LoginTick(user) || user->CheckInTrade() || user->isLocked4DataLoad() || item_space != 0 ||
      cn12_event11_bridge::HasPending(user->GetUID()) || HasPendingUser(user->GetUID()) ||
      carry_gold::HasPendingUser(user->GetUID()) ||
      avatar_emblem_mutation::HasPendingUser(user->GetUID()) ||
      increase_chance_lottery::HasPendingUser(user->GetUID()) ||
      expert_job_giveup::HasPendingUser(user) ||
      raid_inventory_reward::HasPendingUser(user->GetUID()) ||
      cn_rental::HasPendingUser(user->GetUID()))
    return 19;
  private_store::CPrivateStoreMgr* const stores = private_store::GetInstancePrivateStoreMgr();
  if (!stores || stores->IsBusyPrivateStore(user))
    return 19;
  CInventory* const inventory = user->getCurCharacInvenR();
  if (!inventory || material_slot < 0 ||
      material_slot >= oldsrv::config::kMainInventoryPrimaryItemCount || pet_slot < 0 ||
      pet_slot >= oldsrv::config::kCreatureInventoryEquipmentFirst ||
      inventory->CheckValidSlot(1, material_slot) != 1 ||
      inventory->CheckValidSlot(3, pet_slot) != 1 || user->CheckItemLock(1, material_slot) ||
      user->CheckItemLock(3, pet_slot))
    return 19;
  const Inven_Item* const material = inventory->GetInvenRef(1, material_slot);
  const Inven_Item* const pet = inventory->GetInvenRef(3, pet_slot);
  if (!material || !pet || material->item_id_ != kMaterial || pet->item_category_ != 5 ||
      pet->get_add_info() <= 0 || !pet->item_id_)
    return 19;
  CItem* const prototype = G_CDataManager()->find_item(kMaterial);
  if (!prototype || !prototype->is_stackable())
    return 19;
  CStackableItem* const item = static_cast<CStackableItem*>(prototype);
  const int expected[] = {0, 1, 1, 2, 3};
  if (!item->verifyStackableAction(static_cast<StackableAction::Type>(kAction)) ||
      item->action_values().size() != 5 ||
      !std::equal(item->action_values().begin(), item->action_values().end(), expected))
    return 19;
  const Rule* const rule = FindRule(kMaterial, static_cast<uint32_t>(pet->item_id_));
  // The multi-target native window (0x937BE0) submits selection+1. Fixed
  // upgrades and weighted type3 keep the old zero-only request contract.
  if (!rule || (rule->type == 2u
          ? arg4 == 0u || arg4 > rule->targets.size()
          : arg4 != 0u))
    return 19;
  const user_creature::CCreatureItem* const creature =
      inventory->GetCreatureMgrR()->FindCreatureItem(pet->get_add_info());
  if (!rule || material->get_add_info() < static_cast<int>(rule->count) || !creature ||
      const_cast<user_creature::CCreatureItem*>(creature)->GetCreatureItemType() !=
          user_creature::CREATURE_ITME_TYPE_CREATURE ||
      const_cast<user_creature::CCreatureItem*>(creature)->GetUid() != pet->get_add_info() ||
      const_cast<user_creature::CCreatureItem*>(creature)->GetSlotNo() != pet_slot ||
      const_cast<user_creature::CCreatureItem*>(creature)->GetItemId() != pet->item_id_)
    return 19;
  const int level =
      const_cast<user_creature::CCreature*>(static_cast<const user_creature::CCreature*>(creature))
          ->GetLevel();
  for (const auto target : rule->targets)
    if (!KnownTarget(target, level))
      return 19;
  return 0;
}


int Use(CUser* user, int material_slot, int item_space, int pet_slot, uint32_t arg4) {
  const int error = Check(user, material_slot, item_space, pet_slot, arg4);
  if (error)
    return error;
  CInventory* const inventory = user->getCurCharacInvenR();
  const Inven_Item* const material = inventory->GetInvenRef(1, material_slot);
  const Inven_Item* const pet = inventory->GetInvenRef(3, pet_slot);
  const Rule* const rule = FindRule(kMaterial, static_cast<uint32_t>(pet->item_id_));
  Pending operation;
  auto& request = operation.request;
  operation.owner = user;
  request.magic = creature_growth_db::kMagic;
  request.version = creature_growth_db::kVersion;
  request.operation = creature_growth_db::kApply;
  request.token = NewToken();
  request.user_idx = user->GetUID();
  request.server_group = user->GetServerGroup();
  request.unique_id = static_cast<uint32_t>(user->get_unique_id());
  request.account_id = static_cast<uint32_t>(user->get_acc_id());
  request.charac_no = user->getCurCharacNo();
  request.login_tick = LoginTick(user);
  request.material_slot = material_slot;
  request.pet_slot = pet_slot;
  request.count = rule->count;
  if (rule->type == 2u) {
    // The validated one-based selector chooses exactly this PVF target.
    // Do not roll again and silently replace the player's chosen species.
    request.target_item = rule->targets[arg4 - 1u];
  } else {
    CMTRand random;
    request.target_item = TargetForRoll(
        *rule,
        random.randInt(rule->weights.empty() ? static_cast<unsigned long>(rule->targets.size() - 1)
                                             : 9999u));
  }
  std::memcpy(request.material_before, material, sizeof(Inven_Item));
  std::memcpy(request.pet_before, pet, sizeof(Inven_Item));
  if (!creature_growth_db::ValidRequest(request) || user->SaveInventory() != 1)
    return 19;
  {
    std::lock_guard<std::mutex> lock(pending_mutex);
    if (pending.find(request.user_idx) != pending.end())
      return 19;
    pending[request.user_idx] = operation;
  }
  user->lock4DataLoad();
  if (!creature_growth_db::Queue(request)) {
    {
      std::lock_guard<std::mutex> lock(pending_mutex);
      pending.erase(request.user_idx);
    }
    user->unlock4DataLoad();
    return 19;
  }
  {
    std::lock_guard<std::mutex> lock(pending_mutex);
    const auto found = pending.find(request.user_idx);
    if (found != pending.end() && found->second.request.token == request.token)
      found->second.retry_at = static_cast<uint32_t>(std::time(0)) + 2;
  }
  return 0;
}


void ClearLiveSidecar(CUser* user) {
  if (!user)
    return;
  std::lock_guard<std::mutex> lock(pending_mutex);
  const auto found = pending.find(user->GetUID());
  if (found != pending.end() && found->second.owner == user)
    pending.erase(found);
}


void LoadState(CUser* user) {
  // Login DB recovery runs before the native inventory and creature loaders.
  // This hook revokes only the stale game-side correlation for a trusted load.
  ClearLiveSidecar(user);
}


void TickPendingFailures() {
  const uint32_t now = static_cast<uint32_t>(std::time(0));
  std::vector<creature_growth_db::Request> retries;
  {
    std::lock_guard<std::mutex> lock(pending_mutex);
    for (auto& entry : pending) {
      Pending& operation = entry.second;
      if (now < operation.retry_at)
        continue;
      retries.push_back(operation.request);
      operation.retry_at = now + 2;
    }
  }
  for (const auto& request : retries)
    (void)creature_growth_db::Queue(request);
}


void OnDatabaseResult(CUser* user, const creature_growth_db::Result& result) {
  std::lock_guard<std::mutex> lock(pending_mutex);
  const auto found = pending.find(result.request.user_idx);
  if (found == pending.end() || found->second.owner != user || !Identity(user, result.request) ||
      std::memcmp(&found->second.request, &result.request, sizeof(result.request)))
    return;
  Pending& operation = found->second;
  if (result.code != creature_growth_db::kSuccess) {
    if (result.code == creature_growth_db::kNotInstalled ||
        result.code == creature_growth_db::kInvalid ||
        result.code == creature_growth_db::kConflict) {
      if (!SendResult(user, result.request, 19))
        return;
      pending.erase(found);
      user->unlock4DataLoad();
    }
    return;
  }
  if (result.request.operation == creature_growth_db::kFinalize) {
    if (!operation.applied)
      return;
    if (user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                 static_cast<ENUM_ITEMSPACE>(0),
                                 result.request.material_slot) != 1 ||
        user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                 static_cast<ENUM_ITEMSPACE>(7),
                                 result.request.pet_slot) != 1 ||
        user->getCurCharacInvenW()->GetCreatureMgrW()->SendCreatureItemList() != 1 ||
        !SendResult(user, result.request, 0))
      return;
    pending.erase(found);
    user->unlock4DataLoad();
    return;
  }
  CInventory* const inventory = user->getCurCharacInvenW();
  Inven_Item expected_material, expected_pet;
  std::memcpy(&expected_material, result.request.material_before, sizeof(expected_material));
  std::memcpy(&expected_pet, result.request.pet_before, sizeof(expected_pet));
  if (expected_material.get_add_info() < static_cast<int>(result.request.count))
    return;
  expected_material.add_info_ -= static_cast<int>(result.request.count);
  if (!expected_material.add_info_)
    expected_material.reset();
  expected_pet.item_id_ = static_cast<int32_t>(result.request.target_item);
  if (std::memcmp(result.material_after, &expected_material, sizeof(expected_material)) ||
      std::memcmp(result.pet_after, &expected_pet, sizeof(expected_pet)))
    return;
  Inven_Item* const material =
      inventory ? inventory->GetInvenRef(1, result.request.material_slot) : 0;
  Inven_Item* const pet = inventory ? inventory->GetInvenRef(3, result.request.pet_slot) : 0;
  Inven_Item pet_before;
  std::memcpy(&pet_before, result.request.pet_before, sizeof(pet_before));
  user_creature::CCreatureItem* const creature =
      inventory ? const_cast<user_creature::CCreatureItem*>(
                      inventory->GetCreatureMgrR()->FindCreatureItem(pet_before.get_add_info()))
                : 0;
  if (!material || !pet || !creature ||
      std::memcmp(material, result.request.material_before, sizeof(Inven_Item)) ||
      std::memcmp(pet, result.request.pet_before, sizeof(Inven_Item)) ||
      creature->GetCreatureItemType() != user_creature::CREATURE_ITME_TYPE_CREATURE ||
      creature->GetItemId() != pet->item_id_ ||
      creature->GetSlotNo() != static_cast<int>(result.request.pet_slot))
    return;
  std::memcpy(material, result.material_after, sizeof(Inven_Item));
  std::memcpy(pet, result.pet_after, sizeof(Inven_Item));
  static_cast<user_creature::CCreature*>(creature)->SetItemId(result.request.target_item);
  operation.applied = true;
  operation.request.operation = creature_growth_db::kFinalize;
  (void)creature_growth_db::Queue(operation.request);
  operation.retry_at = static_cast<uint32_t>(std::time(0)) + 2;
}


#endif

} // namespace creature_growth
