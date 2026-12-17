#include "old_game/progression/quest/gm_web_job/native_account_step.h"
#include "old_game/economy/mail/gm_native_mail.h"

#include <climits>
#include <cstring>
#include <set>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;


bool CurrencyBaseline(const std::vector<Cell>& wallet, const std::vector<Cell>& shop) {
  if (wallet.size() != 1u || shop.size() != 2u || wallet[0].kind != kUnsigned ||
      !wallet[0].binary.empty() || wallet[0].number > INT_MAX)
    return false;
  for (size_t i = 0; i < shop.size(); ++i)
    if (shop[i].kind != kUnsigned || !shop[i].binary.empty() ||
        shop[i].number > (i ? 65535u : 0xffffffffu))
      return false;
  return true;
}


bool AppendOverflow(Intent& intent, uint64_t overflow) {
  uint32_t ordinal = 1u;
  std::set<uint32_t> ordinals;
  for (size_t i = 0; i < intent.mails.size(); ++i) {
    const uint32_t current = intent.mails[i].business_ordinal;
    if (!current || current == 0xffffffffu || !ordinals.insert(current).second)
      return false;
    if (current >= ordinal)
      ordinal = current + 1u;
  }
  while (overflow) {
    if (intent.mails.size() >= 512u || ordinal == 0xffffffffu)
      return false;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request = {};
    std::strcpy(request.sender_charac_name, "GM");
    request.receiver_charac_no = intent.accepted_identity.character_no;
    request.server_group = intent.accepted_identity.server_group;
    request.occ_time = 15;
    request.gold = overflow > INT_MAX ? INT_MAX : static_cast<int32_t>(overflow);
    if (!gm_native_mail::Canonical(request))
      return false;
    MailIntent mail;
    mail.business_ordinal = ordinal++;
    mail.request.resize(sizeof(request));
    std::memcpy(&mail.request[0], &request, sizeof(request));
    intent.mails.push_back(mail);
    overflow -= static_cast<uint32_t>(request.gold);
  }
  return true;
}


} // namespace


NativeAccountDraft::NativeAccountDraft() : overflow_gold(0u) {
}


Result DraftNativeAccountStep(const Identity& current,
                              const Request& request,
                              uint64_t revision,
                              const AccountQuestImage& account,
                              const AccountQuestRule& rule,
                              const std::vector<Cell>& wallet,
                              const std::vector<Cell>& shop,
                              uint32_t limit,
                              NativeAccountDraft& output) {
  if (!ValidIdentity(current) || !ValidRequest(request) || !SameRequestedOwner(request, current) ||
      revision == static_cast<uint64_t>(-1) || !CurrencyBaseline(wallet, shop) || !limit ||
      limit > INT_MAX || !rule.quest || rule.quest >= 30000u || rule.rewards.basic.experience < 0 ||
      rule.rewards.basic.quest_points < 0 || rule.rewards.basic.quest_pieces < 0)
    return kInvalid;
  NativeAccountDraft draft;
  Intent& intent = draft.intent;
  intent.accepted_identity = current;
  intent.job_key = request.job_key;
  intent.pvf_hash = request.pvf_hash;
  intent.rule_hash = request.rule_hash;
  intent.node_id = rule.quest;
  intent.node_kind = 1u;
  intent.scope = 2u;
  intent.expected_owner_revision = revision;
  if (!RequestHash(request, intent.plan_hash) ||
      !EntitlementKey(current, 2u, 1u, rule.quest, "", intent.entitlement_key))
    return kInvalid;
  DomainIntent account_domain;
  EffectIntent manifest;
  const Result projected = ProjectAccountQuest(current, account, rule, account_domain, manifest);
  if (projected != kReady)
    return projected;
  uint32_t desired_wallet = 0u, desired_qp = 0u, desired_pieces = 0u;
  if (!SplitGold(wallet[0].number, limit, rule.rewards.gold, desired_wallet, draft.overflow_gold) ||
      !AddQuestCurrency(static_cast<uint32_t>(shop[0].number),
                        static_cast<uint32_t>(rule.rewards.basic.quest_points),
                        desired_qp) ||
      !AddQuestPieces(static_cast<uint32_t>(shop[1].number),
                      static_cast<uint32_t>(rule.rewards.basic.quest_pieces),
                      desired_pieces))
    return kInvalid;
  DomainIntent wallet_domain;
  wallet_domain.domain = kWallet;
  wallet_domain.expected = wallet;
  wallet_domain.desired.push_back(Cell::Unsigned(desired_wallet));
  intent.domains.push_back(wallet_domain);
  DomainIntent shop_domain;
  shop_domain.domain = kQuestShop;
  shop_domain.expected = shop;
  shop_domain.desired.push_back(Cell::Unsigned(desired_qp));
  shop_domain.desired.push_back(Cell::Unsigned(desired_pieces));
  intent.domains.push_back(shop_domain);
  intent.required_effects = kWalletGold | kQuestPointsAndPieces;
  intent.covered_effects = intent.required_effects;
  const Result attached = AttachAccountQuest(intent, rule, account_domain, manifest);
  if (attached != kReady)
    return attached;
  output = draft;
  return kReady;
}


Result SealNativeAccountStep(const NativeAccountDraft& draft,
                             const std::vector<MailIntent>& items,
                             Intent& output,
                             Digest& hash) {
  Intent intent = draft.intent;
  if (intent.scope != 2u || intent.node_kind != 1u || !intent.mails.empty() || items.size() > 512u)
    return kInvalid;
  intent.mails = items;
  if (!AppendOverflow(intent, draft.overflow_gold))
    return kInvalid;
  if (!intent.mails.empty()) {
    intent.required_effects |= kMailedItemsAndGold;
    intent.covered_effects |= kMailedItemsAndGold;
  }
  Digest sealed;
  if (!SealAccountQuest(intent, sealed) || Validate(intent) != kReady)
    return kInvalid;
  output = intent;
  hash = sealed;
  return kReady;
}


} // namespace gm_web_job
