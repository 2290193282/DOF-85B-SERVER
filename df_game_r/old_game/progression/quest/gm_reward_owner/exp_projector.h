#ifndef CN12_GM_EXP_PROJECTOR_H_
#define CN12_GM_EXP_PROJECTOR_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"
#include "old_data/db/character/db_save_charac.h"

class CUser;

namespace gm_reward_owner {

enum ExpEffectKind {
    kExpGageCredit = 1,
    kExpHades = 2,
    kExpPlayStatistics = 3,
    kLevelHistory = 100,
    kLevelPremiumGold = 101,
    kLevelPremiumRecalculate = 102,
    kLevelProcessReward = 103,
    kLevelAchievementEvent21 = 104,
    kLevelLegacyCampaignMail = 105,
    kLevelQuestTriggerMail = 106,
    kLevelLegacyPremiumTitleMail = 107,
    kLevelNpcGift = 108,
    kLevelRewardEvent93 = 109,
    kLevelNewAccountEvent104 = 110,
    kLevelSupportEvent158 = 111,
    kLevelSupportEvent163 = 112,
    kLevelHeroMission = 113,
    kLevelEvent11Bridge = 114,
    kLevelSupportThird = 115,
    kLevelFatigueBattery = 116,
    kLevelTwentyItem4183 = 117,
    kLevelDynamicScriptReward = 118,
    kLevelTutorialSso = 119,
    kLevelDimensionPermissions = 120,
    kLevelGuildMessage = 121,
    kLevelMonitorMaximum = 122,
    kLevelDungeonPermission = 123,
    kLevelFinalEquipmentLimit = 130,
    kLevelFinalUrgentQuest = 131,
    kLevelFinalGuildState = 132,
    kLevelFinalGuildMonitor = 133,
    kLevelFinalAvengerTitle = 134,
    kLevelFinalMercenary = 135,
    kLevelFinalGrowthPower = 136,
    kLevelFinalStatistics = 137,
    kLevelFinalExpertJob = 138,
    kLevelFinalChatEmoticon = 139,
    kLevelFinalMaximumAction = 140,
    kLevelFirstReach81To85 = 141,
};

#pragma pack(push, 1)
struct ExpEffectPayload {
    uint32_t magic;
    uint16_t kind;
    uint16_t level;
    uint16_t before_level;
    uint16_t after_level;
    uint32_t effective_experience;
    uint32_t gained_sp;
    uint32_t gained_sfp;
    uint64_t cap_experience;
    uint64_t authenticated_uid;
    uint32_t member_id;
    uint32_t character_no;
    int32_t server_group;
};
#pragma pack(pop)
static_assert(sizeof(ExpEffectPayload) == 52u, "GM EXP effect payload ABI changed");

#pragma pack(push, 1)
struct GmExpGageCompanion {
    uint32_t magic;          // 0x31434747, GGC1
    uint16_t version;        // 1
    uint16_t policy;         // 1: preserve crossing-to-cap remainder
    uint32_t raw_delta;      // 1..INT_MAX; exact ExpEffectPayload.cap_experience
    uint32_t rate;
    uint32_t maximum;
    uint32_t item;
    uint32_t count;
    uint64_t campaign;
    uint8_t source_token[16]; // first16 of the stable kind1 business key
    uint16_t sender_length;
    uint16_t message_length;
    char sender[30];
    char message[256];
    uint8_t rule_sha256[32];  // canonical exact rule fields, not current Config
};
#pragma pack(pop)
static_assert(sizeof(GmExpGageCompanion) == 374u, "GM gage companion ABI changed");

struct ExpRules {
    int32_t cumulative[86];
    int32_t sp_at_level[86];
    SIG_SAVE_CHARAC_ADDITIONAL_INFO growth;
    uint32_t server_type;
    bool preserve_crossing_cap_experience; // explicit GM preserve-residual rule
    uint32_t automatic_projection_level;
    Bytes automatic_tree[2];  // detached native raw 408-byte postimages
    ExpRules();
};

struct ExpSnapshot {
    std::vector<Cell> info;   // complete combined ordinary info/etc save: 24
    std::vector<Cell> stat;   // complete normal stat save: 44; actual totals
    std::vector<Cell> skill;  // points, version, compressed BOTH trees+commands
    uint16_t skill_domain;
    ExpSnapshot();
};

struct ExpProjection {
    std::vector<DomainIntent> domains;
    uint32_t before_level;
    uint32_t after_level;
    uint32_t effective_experience;
    uint32_t gained_sp;
    uint32_t gained_sfp;
    uint64_t cap_experience;
    std::vector<uint32_t> crossed_levels;
    ExpProjection();
};

// These descriptors are a closed native allowlist, never portal SQL names.
bool DescribeExpDomain(uint16_t, const char*&, unsigned& handle,
                       std::vector<std::string>& columns);
uint8_t ExpCellKind(uint16_t domain, size_t column);
Result ValidateExpDomain(const DomainIntent&);

// Pure calculations. Baseline corruption, invalid curves and numeric overflow
// fail closed instead of silently repairing unrelated historical damage.
Result ProjectExperience(const ExpSnapshot&, const ExpRules&,
                         uint64_t earned_experience, ExpProjection&);

// Game-thread capture only: reads real PVF curves/growth and uses detached
// SkillSlot::project_growtype_skill for normal automatic awakening levels.
// Never calls gain_exp_sp/SetCharacLevel or changes the selected character.
Result CaptureExpRules(CUser*, const ExpSnapshot&, uint64_t earned, ExpRules&);

// Appends v2 immutable domains and typed effects. No old tail is invoked.
// Effect consumers must dedupe exact business key/hash before confirming.
bool AttachExperience(Intent&, const ExpProjection&);
bool EffectBusinessKey(const Intent&, uint16_t kind, uint32_t level,
                       bool lifetime_first_reach, Digest&);
bool ValidExpEffect(const EffectIntent&);
bool ValidExpEffectOwner(const Intent&, const EffectIntent&);
bool DecodeExpEffect(const EffectIntent&, ExpEffectPayload&);
bool ValidateExperienceIntent(const Intent&);
bool BindEffectProjection(EffectIntent&, const Bytes& exact_native_projection);
bool BindGageCompanion(EffectIntent&, uint32_t rate, uint32_t maximum,
                       uint32_t item, uint32_t count, uint64_t campaign,
                       const std::string& sender, const std::string& message);
bool DecodeGageCompanion(const EffectIntent&, GmExpGageCompanion&);

}  // namespace gm_reward_owner
#endif
