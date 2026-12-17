#ifndef CN12_INTRO_NOTICE_PENDING_H_
#define CN12_INTRO_NOTICE_PENDING_H_

#include <stddef.h>
#include <stdint.h>
#include <cstring>
#include <map>

class CUser;
class CCharacInformNotice;

namespace intro_notice {

enum { kIntroIndex = 16, kMaximumPending = 256, kDeferredLifetimeMs = 30000 };

// Only semantic CMD504(16) is exempt from the event11 bridge loading gate.
// Detached native transactions and raid admission keep their original gates.
// Current CN has a 13-byte header, one uint32 business field, and optionally
// the framework integrity word plus its eight-byte cipher padding. No raw
// packet is retained, and integrity/policy/template checks still run normally.
inline bool IsIntroFrame(unsigned packet_class, unsigned command,
                         const char* bytes, int length) {
  if (packet_class != 1u || command != 504u || !bytes ||
      (length != 17 && length != 21 && length != 29))
    return false;
  uint16_t wire_command = 0;
  uint32_t wire_length = 0, index = 0;
  std::memcpy(&wire_command, bytes + 1, sizeof(wire_command));
  std::memcpy(&wire_length, bytes + 3, sizeof(wire_length));
  std::memcpy(&index, bytes + 13, sizeof(index));
  if (static_cast<unsigned char>(bytes[0]) != 1u || wire_command != command ||
      wire_length != static_cast<uint32_t>(length) || index != kIntroIndex)
    return false;
  for (int offset = 21; offset < length; ++offset)
    if (bytes[offset] != 0)
      return false;
  return true;
}


struct Identity {
  int routing, increment, unique, account, character, group, login_tick;


  Identity()
      : routing(-1), increment(0), unique(0), account(0), character(0),
        group(0), login_tick(0) {}
};


inline bool SameSelection(const Identity& left, const Identity& right) {
  return left.routing == right.routing && left.increment == right.increment &&
      left.unique == right.unique && left.account == right.account &&
      left.character == right.character && left.group == right.group;
}


inline bool SameIdentity(const Identity& left, const Identity& right) {
  return SameSelection(left, right) && left.login_tick == right.login_tick;
}


struct Pending {
  Identity identity;
  uint64_t deadline, retry_after;
  bool awaiting_load, observed_native_load;


  Pending()
      : deadline(0), retry_after(0), awaiting_load(true),
        observed_native_load(false) {}
};


class PendingStore {
public:
  typedef std::map<int, Pending> Entries;
  Entries entries;


  bool Accept(const Identity& identity, uint64_t now) {
    Entries::iterator old = entries.find(identity.routing);
    if (old != entries.end() && SameIdentity(old->second.identity, identity))
      return true;  // duplicate does not refresh the lifecycle deadline
    if (old != entries.end())
      entries.erase(old);
    if (identity.routing < 0 || identity.increment <= 0 ||
        identity.account <= 0 || identity.character <= 0 ||
        entries.size() >= kMaximumPending)
      return false;
    Pending pending;
    pending.identity = identity;
    pending.deadline = now + kDeferredLifetimeMs;
    entries[identity.routing] = pending;
    return true;
  }


  void ObserveNativeLoad(const Identity& identity) {
    Entries::iterator found = entries.find(identity.routing);
    if (found != entries.end() && found->second.awaiting_load &&
        SameIdentity(found->second.identity, identity))
      found->second.observed_native_load = true;
  }


  bool AdoptReady(Pending& pending, const Identity& current) {
    if (SameIdentity(pending.identity, current)) {
      pending.observed_native_load = false;
      return true;
    }
    // Inter_LoadEtc sets GetLoginTick after component19.loadData. Only that
    // exact observed native load can advance this tick; browser input cannot.
    if (pending.awaiting_load && pending.observed_native_load &&
        SameSelection(pending.identity, current)) {
      pending.identity.login_tick = current.login_tick;
      pending.observed_native_load = false;
      return true;
    }
    return false;
  }
};


bool Accept(CUser* user, CCharacInformNotice* notice);
void ObserveGuard(CUser* user, const char* phase);
void OnNoticeLoaded(CUser* user, CCharacInformNotice* notice);
void OnCharacterReady(CUser* user);
void OnDisconnect(CUser* user);
void OnSaveQueued(CUser* user, CCharacInformNotice* notice, bool accepted);
void Tick();

}  // namespace intro_notice

#endif
