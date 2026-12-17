#ifndef OLDSRV_EXPERT_JOB_MODERN_RULES_H_
#define OLDSRV_EXPERT_JOB_MODERN_RULES_H_

#include <map>
#include <utility>
#include "old_game/progression/career/expert_job_disjoint_types.h"

struct STExpertJobScript;

namespace expert_job_script {

// CN12 Client_DisjointItem_RebuildMaterialClassification (0x1AE99D0)
// uses a full extractor item ID, rarity, and identification state. The item
// ID must not be truncated into DisjointMachineGrade's one-byte machine key.
struct ExtractionKey {
    int extractor_item_id;
    int rarity;
    int unidentified;
    bool operator<(const ExtractionKey& other) const {
        if (extractor_item_id != other.extractor_item_id)
            return extractor_item_id < other.extractor_item_id;
        if (rarity != other.rarity) return rarity < other.rarity;
        return unidentified < other.unidentified;
    }
};

struct ModernRules {
    std::map<int, std::pair<int, int> > extract_experience;
    std::map<int, std::pair<int, int> > product_experience;
    std::map<ExtractionKey, stDisjointResult> extraction_results;
    int expensive_line;
    int bind_big_win[3];
    ModernRules() : expensive_line(0) {
        bind_big_win[0] = bind_big_win[1] = bind_big_win[2] = 0;
    }
};

// The registry is cleared by the actual STExpertJobScript lifecycle. It keeps
// all public/embedded script layouts stable across incremental object builds.
ModernRules& MutableModernRules(STExpertJobScript*);
const ModernRules* FindModernRules(const STExpertJobScript*);
void ClearModernRules(const STExpertJobScript*);

}  // namespace expert_job_script
#endif
