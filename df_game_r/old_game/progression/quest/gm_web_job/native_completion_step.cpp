#include "old_game/progression/quest/gm_web_job/native_completion_step.h"

#include <limits>

namespace gm_web_job {


Result BuildNativeCompletionStep(const Identity& identity,
                                 const Request& request,
                                 uint64_t revision,
                                 const gm_reward_owner::CompletionRule& rule,
                                 const std::vector<gm_reward_owner::Cell>& expected,
                                 Intent& out,
                                 Digest& payload_hash) {
  using namespace gm_reward_owner;
  if (!ValidIdentity(identity) || !ValidRequest(request) ||
      !SameRequestedOwner(request, identity) || !IsCompletionOnlyRuleHash(request.rule_hash) ||
      revision == std::numeric_limits<uint64_t>::max() ||
      (rule.repeatable && !request.include_periodic))
    return kInvalid;
  Intent intent;
  intent.encoding_version = 3u;
  intent.accepted_identity = identity;
  intent.job_key = request.job_key;
  intent.pvf_hash = request.pvf_hash;
  intent.rule_hash = request.rule_hash;
  intent.node_id = rule.node_id;
  intent.node_kind = rule.node_kind;
  intent.scope = rule.scope;
  intent.period = CompletionOnlyPeriod(request.job_key, rule.repeatable);
  intent.expected_owner_revision = revision;
  intent.normal_tail_audited = true;
  intent.explicit_choices_validated = true;
  intent.required_effects = rule.scope == 2u ? kAccountQuest : kQuestCompletion;
  intent.covered_effects = intent.required_effects;
  if (!RequestHash(request, intent.plan_hash) ||
      !EncodeCompletionRule(rule, intent.completion_rule) ||
      !EntitlementKey(identity,
                      rule.scope,
                      rule.node_kind,
                      rule.node_id,
                      intent.period,
                      intent.entitlement_key))
    return kInvalid;
  DomainIntent domain;
  const Result projected = ProjectCompletionOnly(identity, rule, expected, domain);
  if (projected != kReady)
    return projected;
  intent.domains.push_back(domain);
  Digest hash;
  if (!Seal(intent, hash))
    return kInvalid;
  out = intent;
  payload_hash = hash;
  return kReady;
}


} // namespace gm_web_job
