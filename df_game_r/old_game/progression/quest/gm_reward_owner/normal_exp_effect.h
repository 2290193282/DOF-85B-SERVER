#ifndef CN12_GM_NORMAL_EXP_EFFECT_H_
#define CN12_GM_NORMAL_EXP_EFFECT_H_

#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"

class CUser;
class MySQL;

namespace gm_normal_exp_effect {
using namespace gm_reward_owner;

#pragma pack(push, 1)

struct Companion {
  uint32_t magic;
  uint16_t version;
  uint16_t kind;
  uint32_t source_policy;
  uint32_t native_reason;
  uint32_t delta;
  uint32_t dungeon_before;
  uint32_t dungeon_after;
  uint32_t reason_before;
  uint32_t reason_after;
  int32_t routing_user;
  uint32_t session_increment;
  uint32_t character_unique;
  uint64_t character_epoch;
  uint64_t authenticated_uid;
  uint32_t member_id;
  uint32_t character_no;
  int32_t server_group;
};

#pragma pack(pop)
static_assert(sizeof(Companion) == 76u, "normal EXP companion ABI changed");

// Main thread. Native quest rewards use reason 13: they update dungeon_exp,
// but do not update the reason-1/2 counter. The permanent native member EXP
// consumer owns the delta, so no GM delta is ever put into play_experience_.
Result Capture(CUser*, Intent&);
Result PreflightLive(CUser*, const Identity& current, const EffectIntent&);
Result ApplyLive(CUser*, const Identity& current, const EffectIntent&);
bool Bind(EffectIntent&, const Identity&, uint32_t dungeon, uint32_t reason);
bool DecodeCompanion(const EffectIntent&, Companion&);
bool Supports(const Intent&, const EffectIntent&);

// Register once on the native DB owner using its actual configured handle 6.
// This captures real schema/server metadata, not a readiness flag. Q6 never
// borrows that connection: it verifies this proof using its own native2.
Result RegisterStatisticsTopology(MySQL* exact_native6);

// FeatureDB thread. Exact immutable journal/domain receipts and both durable
// fences precede native state mutation; status=1 requires an actual receipt.
Result Preflight(const Intent&, const EffectIntent&);
Result Confirmed(const Identity& current, const EffectIntent&);
// Closed level policy consumer: revalidates normal_level_effect's typed
// allowlist against the immutable journal. It is not a generic no-op API.
Result PreflightLevelPolicy(const Intent&, const EffectIntent&);
Result ConfirmedLevelPolicy(const Identity&, const EffectIntent&);

// Diagnostic only; this read is not a write lease. Native writers must hold
// the account-owner row lease across their entire handle6 DML/readback and
// pin handle6 against reconnect. A denial preserves the immutable payload.
bool LegacyStatisticsAllowed(MySQL* exact_native2, int actual_group, uint32_t member_id);

} // namespace gm_normal_exp_effect
#endif
