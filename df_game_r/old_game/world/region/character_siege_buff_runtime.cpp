#include "old_game/world/region/character_siege_buff.h"

#include "common/manager/data_manager.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>
#include <map>

namespace character_siege_buff {
namespace {

typedef std::chrono::steady_clock Clock;
bool ready = false;
uint64_t next_generation = 0;

struct Session {
  CUser* owner;
  Query query;
  bool loaded, enabled, active, refresh;
  int last_state;
  Clock::time_point polled, confirmed, published, natural_expiry;


  Session()
      : owner(0), query(), loaded(false), enabled(false), active(false), refresh(false),
        last_state(0), polled(), confirmed(), published(), natural_expiry() {
  }


};

std::map<int, Session> sessions;


bool Identity(CUser* user, const Session& session) {
  return user && user == session.owner && user->get_state() >= 3 && user->get_state() <= 12 &&
         user->GetUID() == session.query.uid && user->get_unique_id() == session.query.unique &&
         user->get_acc_id() == session.query.account &&
         user->getCurCharacNo() == session.query.character &&
         user->GetServerGroup() == session.query.group;
}


CUser* Live(const Session& session) {
  CGameManager* manager = G_CGameManager();
  CUser* user = manager ? manager->getUser(session.query.uid, 0) : 0;
  return Identity(user, session) ? user : 0;
}


bool Enabled(const Session& session) {
  return ready && session.loaded && session.enabled &&
         Clock::now() - session.confirmed < std::chrono::seconds(90);
}


bool Poll(Session& session) {
  if (session.query.sequence == std::numeric_limits<uint64_t>::max())
    return false;
  Query request = session.query;
  ++request.sequence;
  request.code = 0;
  request.enabled = 0;
  session.polled = Clock::now();
  if (!Queue(request))
    return false;
  session.query = request;
  session.active = true;
  session.polled = Clock::now();
  return true;
}


void Publish(Session& session, CUser* user) {
  if (!Identity(user, session))
    return;
  // Use the native timed-effect reload, without an inventory reward or the
  // NOTI257 "obtained morale" popup on every renewal. Normal timed effects
  // are retained by the existing serializer; this owner appends one lease.
  if (user->SendEffectItemInfo(GlobalData::s_systemTime_.getCurSec()) == 1) {
    session.published = Clock::now();
    session.last_state = user->get_state();
    session.refresh = false;
  }
}


} // namespace


bool Initialize() {
  std::ifstream entropy("/dev/urandom", std::ios::in | std::ios::binary);
  entropy.read(reinterpret_cast<char*>(&next_generation), sizeof(next_generation));
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(kItem) : 0;
  ready = entropy.good() && next_generation != 0 &&
          next_generation != std::numeric_limits<uint64_t>::max() && prototype &&
          prototype->vtable_ && prototype->is_stackable() == 1 &&
          static_cast<CStackableItem*>(prototype)->GetEffectItemOption().value == 0x0101u;
  // Current7745 has [effect maintenance]1,1,0,0. The third flag is the
  // ordinary effect-persistence switch, not proof that native7745 exists.
  // Validate its actual maintenance profile without requiring persistence.
  return ready;
}


void OnCharacterReady(CUser* user) {
  if (!ready || !user || !user->getCurCharacR() || user->get_state() < 3 ||
      user->get_state() > 12 || user->get_unique_id() == 0 || user->get_acc_id() <= 0 ||
      user->getCurCharacNo() <= 0 || user->GetUID() < 0 || user->GetServerGroup() < 0 ||
      user->GetServerGroup() >= 18)
    return;
  auto found = sessions.find(user->GetUID());
  if (found != sessions.end() && Identity(user, found->second))
    return;
  sessions.erase(user->GetUID());
  if (next_generation == std::numeric_limits<uint64_t>::max())
    return;
  Session session;
  session.owner = user;
  session.query.magic = kMagic;
  session.query.uid = user->GetUID();
  session.query.group = user->GetServerGroup();
  session.query.unique = user->get_unique_id();
  session.query.account = user->get_acc_id();
  session.query.character = user->getCurCharacNo();
  session.query.generation = ++next_generation;
  sessions[session.query.uid] = session;
  (void)Poll(sessions[session.query.uid]);
}


void OnDisconnect(CUser* user) {
  if (!user)
    return;
  auto found = sessions.find(user->GetUID());
  if (found != sessions.end() && found->second.owner == user)
    sessions.erase(found);
}


void ObserveNaturalGrant(CUser* user, int remaining_seconds) {
  if (remaining_seconds <= 0)
    return;
  OnCharacterReady(user);
  auto found = user ? sessions.find(user->GetUID()) : sessions.end();
  if (found == sessions.end() || !Identity(user, found->second))
    return;
  Session& session = found->second;
  const Clock::time_point expiry = Clock::now() + std::chrono::seconds(remaining_seconds);
  session.natural_expiry = std::max(session.natural_expiry, expiry);
}


void OnResult(const Query& reply) {
  auto found = sessions.find(reply.uid);
  if (found == sessions.end())
    return;
  Session& session = found->second;
  const Query& request = session.query;
  if (!session.active || !QueryValid(reply) || reply.group != request.group ||
      reply.unique != request.unique || reply.account != request.account ||
      reply.character != request.character || reply.generation != request.generation ||
      reply.sequence != request.sequence || reply.enabled > 1 || reply.code > 1)
    return;
  session.active = false;
  if (reply.code)
    return;
  const bool changed = !session.loaded || session.enabled != (reply.enabled != 0);
  session.loaded = true;
  session.enabled = reply.enabled != 0;
  session.confirmed = Clock::now();
  if (changed && session.enabled)
    session.refresh = true;
  else if (changed && session.published != Clock::time_point())
    session.refresh = true;
}


bool Append(CUser* user, std::vector<player_state_notification::ContinuousItemEntry>& entries) {
  if (!user)
    return true;
  auto found = sessions.find(user->GetUID());
  if (found == sessions.end() || !Identity(user, found->second))
    return true;
  const Session& session = found->second;
  const Clock::time_point now = Clock::now();
  const int natural = session.natural_expiry > now
                          ? static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
                                                 session.natural_expiry - now)
                                                 .count())
                          : 0;
  const int duration =
      Enabled(session) ? std::max(natural, static_cast<int>(kLeaseSeconds)) : natural;
  if (duration <= 0)
    return true;
  for (auto& entry : entries) {
    if (entry.item_index == kItem) {
      entry.remaining_seconds = std::max<int32_t>(entry.remaining_seconds, duration);
      return true;
    }
  }
  // The DB owner stores at most 50 real entries, while NOTI174 accepts an
  // independent u8 count up to 255. The virtual lease never enters that DB
  // image. If the wire list is full, preserve it without displacing effects.
  if (entries.size() >= 255)
    return true;
  player_state_notification::ContinuousItemEntry item = {};
  item.item_index = kItem;
  item.remaining_seconds = duration;
  entries.push_back(item);
  return true;
}


void Tick() {
  for (auto it = sessions.begin(); it != sessions.end();) {
    Session& session = it->second;
    CUser* user = Live(session);
    if (!user) {
      it = sessions.erase(it);
      continue;
    }
    const Clock::time_point now = Clock::now();
    if (session.active && now - session.polled >= std::chrono::seconds(10))
      session.active = false;
    if (!session.active && now - session.polled >= std::chrono::seconds(20))
      (void)Poll(session);
    const bool enabled = Enabled(session);
    if (session.enabled && !enabled && session.published != Clock::time_point()) {
      session.enabled = false;
      session.refresh = true;
    }
    if (session.refresh || (enabled && (session.last_state != user->get_state() ||
                                        now - session.published >= std::chrono::seconds(30))))
      Publish(session, user);
    ++it;
  }
}


} // namespace character_siege_buff
