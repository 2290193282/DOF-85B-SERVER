#ifndef CN12_GM_WEB_LEGACY_WRITER_GATE_H_
#define CN12_GM_WEB_LEGACY_WRITER_GATE_H_

#include <stdint.h>
#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"

class DBMgr;
class MySQL;

namespace gm_web_job_legacy {

struct Coverage {
  bool canonical_writers_installed;
  bool load_and_publication_gates_installed;
  bool deletion_gate_installed;
  bool dirty_retry_producers_installed;
  Coverage();
};

struct Route {
  MySQL* db2;
  int group;
  uint32_t member;
  uint32_t character;
  Route();
};

// The caller holds this lease across its complete legacy post-image, including
// native DB3 inventory/skills writes. An existing DB2 transaction is joined,
// never restarted or committed by this guard. Prepare locks the same account
// then character rows, including atomically inserted revision-zero rows.
class WriteGuard {
public:
  WriteGuard();
  ~WriteGuard();
  bool AcquireRouted(int queued_user, uint32_t member_hint, uint32_t character);
  bool AcquireExact(MySQL* actual_db2, int group, uint32_t member, uint32_t character);
  bool AcquireForCharacter(int group, uint32_t character);
  bool Finish(bool successful);
  // Finish on a joined transaction is NOT a durable commit receipt. Check
  // after the caller's original commit: both native sessions must be inactive.
  bool StorageCommitted() const;
  bool CoversDatabase(const MySQL* actual) const;
  const Route& BoundRoute() const;

private:
  WriteGuard(const WriteGuard&);
  WriteGuard& operator=(const WriteGuard&);
  bool LockRows();
  bool AcquireBound(MySQL*, int group, uint32_t member_hint, uint32_t character, bool allow_inference);
  bool Stable() const;
  bool Cleanup(bool commit);
  Route route_;
  MySQL* db3_;
  unsigned long long connection_;
  bool attempted_;
  bool acquired_;
  bool owns_transaction_;
  bool finished_;
  bool pinned_db2_;
  bool pinned_db3_;
  bool finish_successful_;
};

enum LoadSection { kCharacterBaseline = 1, kInventoryBaseline = 2, kQuestBaseline = 3,
                   kEtcBaseline = 4, kAccountBaseline = 5 };
struct RecoveryLoadProof {
  gm_reward_owner::Identity identity;
  gm_reward_owner::Digest entitlement_key;
  gm_reward_owner::Digest payload_hash;
  uint64_t permit_token;
  uint8_t section;
  RecoveryLoadProof();
};

class RecoveryLoadGate {
public:
  virtual ~RecoveryLoadGate();
  // Registry-only, no CUser in DB_Q. Includes authenticated UID/routing UID/
  // increment/unique/trusted epoch + exact accepted journal key/hash/token.
  virtual bool FindPrivateRawLoad(int queued_user, const Route&, uint8_t section, RecoveryLoadProof&) const = 0;
  virtual bool AuthorizePrivateRawLoad(MySQL* actual_db2, const Route&, const RecoveryLoadProof&) const = 0;
};

bool ConfigureRecoveryLoadGate(const RecoveryLoadGate*);
bool AllowPrivateRawLoad(int queued_user, uint32_t member_hint, uint32_t character, uint8_t section);
// Never apply a private raw permit to existing side-effecting normal loaders.

bool Configure(const Coverage&);
bool Enabled();
// Inactive returns true without touching SQL or legacy routing. Active must
// prove current actual native DB2 and the complete queued session binding.
bool Resolve(DBMgr*, int queued_user, int local_group, uint32_t member_hint,
    uint32_t character, Route&);
bool AllowRouted(int queued_user, uint32_t member_hint, uint32_t character);
// Also usable by the separately-owned account-quest worker. The pointer must
// be exactly this thread's native2 (Feature context -> dedicated18) connection.
bool AllowExact(MySQL*, int group, uint32_t member, uint32_t character);
// A rejected load is deferred, never converted to a new client disconnect.
// Trusted recovery permits are a separate root integration; this ordinary
// publication gate never treats an outstanding journal as readable completion.
bool AllowOrdinaryLoad(int queued_user, uint32_t member_hint, uint32_t character);

}  // namespace gm_web_job_legacy
#endif
