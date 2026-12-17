#ifndef OLDSRV_SPECIAL_QUEST_STATUS_POLICY_H_
#define OLDSRV_SPECIAL_QUEST_STATUS_POLICY_H_
#include <cmath>
#include <string>
#include <vector>
namespace special_quest_status {
enum StatusKind { kPhysicalAttack, kPhysicalDefense, kMagicalAttack, kMagicalDefense,
    kAllElementalResistance, kAllElementalAttack, kSeparateAttack,
    kPhysicalCriticalHit, kMagicalCriticalHit, kStuck, kStuckResistance,
    kMoveSpeed, kHpRegenRate, kMpRegenRate, kStatusKindCount };
struct RewardRow {
    RewardRow() : kind(kStatusKindCount), amount(0.0), is_percent(false) {}
    StatusKind kind;
    double amount;
    // Catalog metadata only. The client replays the PVF reward from completed
    // quest IDs; do not convert the amount or apply these stats a second time.
    bool is_percent;
};


inline StatusKind ParseKind(const std::string& name) {
    static const char* const names[kStatusKindCount] = {
        "physical attack", "physical defense", "magical attack", "magical defense",
        "all elemental resistance", "all elemental attack", "separate attack",
        "physical critical hit", "magical critical hit", "stuck", "stuck resistance",
        "move speed", "hp regen rate", "mp regen rate" };
    for (int index = 0; index < kStatusKindCount; ++index)
        if (name == names[index]) return static_cast<StatusKind>(index);
    return kStatusKindCount;
}


inline bool ValidateRow(const RewardRow& row) {
    return row.kind >= 0 && row.kind < kStatusKindCount &&
           std::isfinite(row.amount) && row.amount <= 65535.0 &&
           row.amount >= (row.kind == kStuck ? -65535.0 : 0.0);
}


// Accept only the two native reward operations and publish atomically. Native
// ChangeStatusData uses a separate percent flag, keeping `% 3` as value 3.
inline bool TryBuildRewardRow(const std::string& name,
                              const std::string& operation,
                              double amount, RewardRow* out) {
    if (!out || (operation != "+" && operation != "%")) return false;
    RewardRow candidate;
    candidate.kind = ParseKind(name);
    candidate.amount = amount;
    candidate.is_percent = operation == "%";
    if (!ValidateRow(candidate)) return false;
    *out = candidate;
    return true;
}


inline bool ValidateRows(const std::vector<RewardRow>& rows) {
    if (rows.empty() || rows.size() > static_cast<size_t>(kStatusKindCount)) return false;
    bool seen[kStatusKindCount] = {};
    for (size_t index = 0; index < rows.size(); ++index) {
        const RewardRow& row = rows[index];
        if (!ValidateRow(row) || seen[row.kind]) return false;
        seen[row.kind] = true;
    }
    return true;
}
}  // namespace special_quest_status
#endif
