#include "event11_runtime_bridge.h"
#include "db_max_level_exp_gage.h"
#include "old_game/social/guild/packet_dispatcher_break_guild.h"
#include "old_game/world/region/character_siege_buff.h"
#include "old_data/db/creature/db_creature_growth.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#include "event11_schedule_runtime.h"
#include "event116_runtime.h"
#include "db_event367.h"
#include "db_event425.h"
#include "event457_native.h"
#include "event366_reward.h"
#include "event11_mahjong_runtime.h"
#include "db_ninja116_weapon.h"
#include "db_event433.h"
#include "db_event363.h"
#include "db_event380.h"
#include "old_data/db/mail/event11_tracked_mail.h"
#include "old_game/activity/schedule/cn12_jumping_creation_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/intro_notice_pending.h"
#include "old_game/world/region/game_world.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/global_data.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/clog.h"
#include <map>
#include <ctime>

namespace cn12_event11_bridge {
namespace {
bool initialized = false;

struct User {
  CUser* p;
  uint32_t unique;
  std::vector<int> published;
};

std::map<int, User> users;


void Remember(CUser* u) {
  if (!u)
    return;
  auto it = users.find(u->GetUID());
  if (it == users.end() || it->second.p != u || it->second.unique != u->get_unique_id()) {
    User x;
    x.p = u;
    x.unique = u->get_unique_id();
    users[u->GetUID()] = x;
  }
}


} // namespace


void Initialize() {
  if (initialized)
    return;
  initialized = true;
  (void)cn12_event11::runtime::LoadOnceAtStartup();
  (void)cn12_jumping_creation::InitializeProfile();
  // No gameplay requests reach workers before bootstrap returns. These routes
  // are explicitly implemented, not ordinary best-effort mail fallbacks.
  const bool mail = event11_tracked_mail::ConfigureVerifiedConsumers(0x7e0);
  const bool exp_gage = max_level_exp_gage::Initialize(mail);
  CLog::instance()->logNotice("[max-level-exp-gage] ready=%u owner=%d command=603",
                              exp_gage ? 1u : 0u,
                              max_level_exp_gage_db::kSignal);
  const bool siege = character_siege_buff::Initialize();
  CLog::instance()->logNotice("[character-siege-buff] ready=%u owner=%d item=7745",
                              siege ? 1u : 0u,
                              character_siege_buff::kSignal);
  const bool creature_growth_ready = creature_growth::Initialize();
  CLog::instance()->logNotice("[creature-growth] ready=%u command=516 action=104 owner=%d",
                              creature_growth_ready ? 1u : 0u,
                              creature_growth_db::kSignal);
  const bool normal = G_GameWorld() && event367_db::ChannelAllowed(G_GameWorld()->GetChannelType());
  const bool ninja = event116_runtime::Initialize(normal);
  const bool weapon = ninja116_weapon_runtime::Initialize(normal);
  const bool grow = event367_runtime::Initialize();
  const bool rental = event425_runtime::Initialize(mail);
  const bool signin = event457_native::Initialize(event457_native::kAccountScope, 6, mail);
  const bool level = event366_reward::Initialize(mail);
  const bool goal433 = event433_runtime::Initialize();
  CLog::instance()->logNotice("[event11-bootstrap] event=433 pvf_rules_ready=%u owner=827 fence=14",
                              goal433 ? 1u : 0u);
  const bool clear363 = event363_runtime::Initialize(mail);
  CLog::instance()->logNotice(
      "[event11-bootstrap] event=363 pvf_rules_ready=%u owner=795 fence=15 mail=10 daily_reset=06",
      clear363 ? 1u : 0u);
  const bool mahjong = mail && event11_mahjong_runtime::Initialize();
  const bool sword = event380_runtime::Initialize(mail);
  CLog::instance()->logNotice(
      "[event11-bootstrap] event=380 ready=%u pool=all-channels normal_rate=1 fever_rate=2",
      sword ? 1u : 0u);
  CLog::instance()->logNotice("[event11-bootstrap] mail=%u normal=%u ninja=%u weapon=%u grow367=%u "
                              "rental425=%u signin457=%u level366=%u mahjong458=%u jump10028=%u",
                              mail ? 1u : 0u,
                              normal ? 1u : 0u,
                              ninja ? 1u : 0u,
                              weapon ? 1u : 0u,
                              grow ? 1u : 0u,
                              rental ? 1u : 0u,
                              signin ? 1u : 0u,
                              level ? 1u : 0u,
                              mahjong ? 1u : 0u,
                              cn12_jumping_creation::ProfileReady() ? 1u : 0u);
}


void OnLogin(CUser* u) {
  Remember(u);
  event116_runtime::OnLogin(u);
}


void OnCharacterReady(CUser* u) {
  Remember(u);
  intro_notice::OnCharacterReady(u);
  carry_gold::LoadState(u);
  creature_growth::LoadState(u);
  character_siege_buff::OnCharacterReady(u);
  max_level_exp_gage::OnCharacterReady(u);
  event116_runtime::OnCharacterReady(u);
  ninja116_weapon_runtime::OnCharacterReady(u);
  event367_runtime::OnCharacterReady(u);
  event425_runtime::OnCharacterReady(u);
  event457_native::OnCharacterReady(u);
  event11_mahjong_runtime::OnCharacterReady(u);
  event433_runtime::OnCharacterReady(u);
  event363_runtime::OnCharacterReady(u);
  event380_runtime::OnCharacterReady(u);
}


void OnDisconnect(CUser* u) {
  intro_notice::OnDisconnect(u);
  carry_gold::ClearLiveSidecar(u);
  creature_growth::ClearLiveSidecar(u);
  character_siege_buff::OnDisconnect(u);
  break_guild_request::Detach(u);
  max_level_exp_gage::OnDisconnect(u);
  if (!u)
    return;
  event116_runtime::OnDisconnect(u);
  ninja116_weapon_runtime::OnDisconnect(u);
  event367_runtime::OnDisconnect(u);
  event425_runtime::OnDisconnect(u);
  event457_native::OnDisconnect(u);
  event11_mahjong_runtime::OnDisconnect(u);
  event433_runtime::OnDisconnect(u);
  event363_runtime::OnDisconnect(u);
  event380_runtime::OnDisconnect(u);
  auto it = users.find(u->GetUID());
  if (it != users.end() && it->second.p == u)
    users.erase(it);
}


bool HasPending(int uid) {
  return carry_gold::HasPendingUser(uid) || creature_growth::HasPendingUser(uid) ||
         ninja116_weapon_runtime::HasPendingUser(uid) || event367_runtime::HasPendingUser(uid) ||
         event425_runtime::HasPendingUser(uid) || event11_mahjong_runtime::HasPendingUser(uid) ||
         event433_runtime::HasPendingUser(uid) || event363_runtime::HasPendingUser(uid) ||
         event380_runtime::HasPendingUser(uid);
}


void ProperClear(CUser* u, int dungeon, uint64_t run) {
  (void)event425_runtime::OnProperDungeonClear(u, dungeon, run);
  event11_mahjong_runtime::OnProperDungeonClear(u, run, true);
  event433_runtime::OnProperDungeonClear(u, run);
  event363_runtime::OnProperDungeonClear(u, run);
  event380_runtime::OnProperDungeonClear(u, dungeon, run);
}


void LevelChanged(CUser* u) {
  event116_runtime::OnLevelUp(u);
  event116_runtime::OnGrowTypeChanged(u);
}


void ReadyIds(CUser* u, std::vector<int>& out) {
  if (!initialized || !u)
    return;
  const time_t now = std::time(0);
  const int ids[] = {116, 363, 364, 366, 367, 380, 425, 433, 457, 458, 10028};
  const bool ready[] = {event116_runtime::IsReadyForUser(u),
                        event363_runtime::IsReadyForUser(u),
                        true,
                        event366_reward::Ready(),
                        event367_runtime::IsReadyForUser(u),
                        event380_runtime::IsReadyForUser(u),
                        event425_runtime::IsReadyForUser(u),
                        event433_runtime::IsReadyForUser(u),
                        event457_native::IsReadyForUser(u),
                        event11_mahjong_runtime::IsReadyForUser(u),
                        cn12_jumping_runtime::Connected() && cn12_jumping_creation::ProfileReady()};
  static_assert(sizeof(ids) / sizeof(ids[0]) == sizeof(ready) / sizeof(ready[0]),
                "Every event descriptor must have a readiness predicate");
  for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
    if (ready[i] && cn12_event11::runtime::IsScheduled(ids[i], now))
      out.push_back(ids[i]);
}


void Tick() {
  intro_notice::Tick();
  carry_gold::TickPendingFailures();
  creature_growth::TickPendingFailures();
  character_siege_buff::Tick();
  max_level_exp_gage::Tick();
  event116_runtime::Tick();
  ninja116_weapon_runtime::Tick();
  event367_runtime::Tick();
  event425_runtime::Tick();
  event457_native::Tick();
  event11_mahjong_runtime::Tick();
  event433_runtime::Tick();
  event363_runtime::Tick();
  event380_runtime::Tick();
  for (auto it = users.begin(); it != users.end(); ++it) {
    User& s = it->second;
    CUser* u = s.p;
    if (!u || u->get_unique_id() != s.unique || u->GetUID() != it->first || u->get_state() < 2)
      continue;
    std::vector<int> ids;
    ReadyIds(u, ids);
    if (ids == s.published)
      continue;
    PacketGuard packet;
    if (GlobalData::s_event_manager && GlobalData::s_event_manager->MakeNotiEventInfo(packet, u)) {
      u->Send(packet);
      s.published = ids;
    }
  }
}


int Dispatcher::dispatch_sig(CUser* u, PacketBuf& p) {
  switch (command_) {
  case 603:
    return max_level_exp_gage::OnRequest(u, p);
  case 568:
    return event116_runtime::OnDecide(u, p);
  case 678:
    return event363_runtime::OnRequest(u, p);
  case 679:
    return event367_runtime::OnRequest(u, p);
  case 921:
    return event380_runtime::OnRequest(u, p);
  case 929:
    return ninja116_weapon_runtime::OnRequest(u, p);
  case 934:
    return event425_runtime::OnRequest(u, p);
  case 939:
    return event433_runtime::OnRequest(u, p);
  case 944:
    return event457_native::OnRequest(u, p);
  case 941:
  case 942:
  case 943:
    return event11_mahjong_runtime::OnRequest(u, static_cast<uint16_t>(command_), p);
  default:
    return 0;
  }
}


} // namespace cn12_event11_bridge
