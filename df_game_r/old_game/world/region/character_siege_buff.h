#ifndef CN12_CHARACTER_SIEGE_BUFF_H_
#define CN12_CHARACTER_SIEGE_BUFF_H_

#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include "old_game/player/core/player_state_notification_protocol.h"
#include <stdint.h>
#include <vector>

class CUser;
class MySQL;

namespace character_siege_buff {

enum {
  kSignal = 812,
  kMagic = 0x53424731,
  kItem = 7745,
  kLeaseSeconds = 60
};

#pragma pack(push, 1)

struct Query {
  uint32_t magic;
  int32_t uid, group;
  uint32_t unique, account, character;
  uint64_t generation, sequence;
  uint32_t code, enabled;
};

#pragma pack(pop)

bool QueryValid(const Query&);
bool ReadConfiguration(MySQL*, Query&);
bool Queue(const Query&);
bool Initialize();
void OnCharacterReady(CUser*);
void OnDisconnect(CUser*);
void ObserveNaturalGrant(CUser*, int remaining_seconds);
void Tick();
void OnResult(const Query&);
bool Append(CUser*, std::vector<player_state_notification::ContinuousItemEntry>&);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int, int, Stream*);
};

class Reply : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

static_assert(sizeof(Query) + 8 < 2048, "siege configuration read is bounded");

} // namespace character_siege_buff

#endif
