#ifndef CN12_GM_ACHIEVEMENT_PROJECTOR_H_
#define CN12_GM_ACHIEVEMENT_PROJECTOR_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"

class CUser;
namespace gm_quest_reward { struct BasicQuote; }

namespace gm_reward_owner {

// New domain ids, not a change to the legacy payload or CData ABI. The first
// cell explicitly represents absence: normal new characters may have no row.
enum { kTitleBookDomain = 8, kAchievementDomain = 9,
       kAchievementManifest = 219, kAchievementPersonalMail = 220,
       kAchievementChapterMail = 221, kAchievementTitleIdentity = 222 };

struct AchievementItemRule {
    uint32_t item_id;
    int32_t add_info;
    bool stackable;
    bool avatar;
    bool creature;
    bool growth;
    bool package;
    int32_t native_type;           // equipment/stackable subtype, not virtual type22
    int32_t attach_type;
    int32_t period_after_unsealing;
    int32_t usable_days;
    int32_t expiration_time;
    int32_t maximum_endurance;
    int32_t trade_limit_count;
    AchievementItemRule();
};

struct AchievementPostalRule {
    bool present;
    AchievementItemRule item;
    std::string title;             // native sender_charac_name, not sender_name PVF
    std::string text;
    AchievementPostalRule();
};

struct AchievementRule {
    uint32_t achievement_id;
    uint32_t character_level;
    uint32_t minimum_level;
    uint32_t captured_seconds;
    uint8_t local_hour;            // native id6596 requires >20
    uint16_t initial_progress[3];
    Bytes completion_time;        // exact 19-byte MySQL DATETIME postimage
    bool has_title;
    int32_t title_category;
    int32_t title_slot;
    AchievementItemRule title_item;
    AchievementPostalRule personal;
    bool has_section;
    uint32_t section_index;       // frozen first normal inclusive-end match
    int32_t section_category;
    int32_t section_start;
    int32_t section_end;          // normal completion range is end-exclusive
    std::vector<uint32_t> section_achievements;
    AchievementPostalRule chapter;
    AchievementRule();
};

struct AchievementGuidReservation {
    Digest business_key;
    Bytes guid;                  // exact native10; never fabricated GUID0
    Digest durable_proof;        // checked by the owning durable allocator
};

struct AchievementSnapshot {
    std::vector<Cell> title;       // present + all4 complete compressed banks
    std::vector<Cell> achievement; // present + compressed6144 + raw DATETIME
};

struct AchievementProjection {
    DomainIntent title;
    DomainIntent achievement;
    std::vector<EffectIntent> effects; // manifest + exact personal/chapter mails
    bool chapter_historical_skipped;
    AchievementProjection();
};

// Metadata-only native capture. Does NOT call make_item, rand, GUID generator,
// InstallInitial, putTitleOnly, setTrigger, DB queues, packets or normal savers.
Result CaptureAchievementRule(CUser*, const Identity&, uint32_t achievement,
                              AchievementRule&);
// Normal reward_type24 (including grade2), NOT the grade7 achievement chain.
Result QuoteTitleTask(CUser*, uint16_t quest, gm_quest_reward::BasicQuote&);

bool ResolveAchievementTitleSlot(int category, int slot, unsigned& bank,
                                 unsigned& physical_slot);
bool AchievementBusinessKey(const Identity&, uint16_t kind, uint32_t node,
                            int category, int start, int end, Digest&);
bool AchievementItemNeedsGuid(const AchievementItemRule&);
Result ProjectAchievementItem(const AchievementItemRule&, uint32_t captured_seconds,
                              const Bytes& frozen_guid, Bytes& exact_item61,
                              bool titlebook_copy = false);
Result ProjectAchievement(const Identity&, const AchievementSnapshot&,
                          const AchievementRule&,
                          const std::vector<AchievementGuidReservation>&,
                          AchievementProjection&);
Result AttachAchievement(Intent&, const AchievementRule&,
                         const std::vector<AchievementGuidReservation>&,
                         const AchievementProjection&);
bool ValidateAchievementIntent(const Intent&);
bool DecodeAchievementManifest(const EffectIntent&, AchievementRule&,
                       std::vector<AchievementGuidReservation>&);
bool DecodeAchievementMail(const Identity&, const EffectIntent&,
                          uint32_t& achievement, int& category, int& start, int& end,
                          Bytes& request, uint8_t token[16]);

bool DescribeAchievementDomain(uint16_t, const char*& table, unsigned& handle,
                               std::vector<std::string>& columns);
Result ValidateAchievementDomain(const DomainIntent&);
Result ValidateAchievementSnapshotRow(uint16_t, const std::vector<Cell>&);

}  // namespace gm_reward_owner
#endif
