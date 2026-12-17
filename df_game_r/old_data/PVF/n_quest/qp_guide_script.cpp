#include "old_data/PVF/n_quest/qp_guide_recommend_data.h"

#include "common/config.h"
#include "common/manager/global_tools.h"
#include "old_data/PVF/common/rdar_script.h"

#include <string>

namespace {

bool importRecommendations(stQPGuideScript& script) {
    stQPGuideScript::stRecommendQPData recommendation;
    while (true) {
        recommendation.clear();

        std::string job_name;
        if (ScanStr(&job_name) != 1) {
            return !script.recommendations.at(
                oldsrv::config::kCharacterJobCount - 1).empty();
        }

        const int character_job = getCharacterJob(job_name.c_str());
        if (character_job < 0 ||
            character_job >= oldsrv::config::kCharacterJobCount) {
            return false;
        }
        recommendation.value_00 = character_job;

        std::string grow_type_name;
        if (ScanStr(&grow_type_name) != 1) {
            return false;
        }
        const int grow_type = getGrowTypeIndex(grow_type_name.c_str());
        if (static_cast<unsigned short>(grow_type) == 0xffffu) {
            return false;
        }
        recommendation.value_04 = grow_type;

        int qp_count = 0;
        if (!ScanInt(&qp_count) || qp_count <= 0) {
            return false;
        }
        for (int index = 0; index < qp_count; ++index) {
            int qp = -1;
            if (!ScanInt(&qp)) {
                return false;
            }
            recommendation.values.push_back(qp);
        }

        if (script.recommendations.size() !=
            static_cast<size_t>(oldsrv::config::kCharacterJobCount)) {
            return false;
        }
        script.recommendations[character_job].push_back(recommendation);
    }
}

bool importTooltipMappings(stQPGuideScript& script) {
    std::string tooltip;
    while (true) {
        int qp = -1;
        if (!ScanInt(&qp)) {
            return !script.tooltip_mappings.empty();
        }
        if (qp < 0 || ScanStr(&tooltip) != 1) {
            return false;
        }
        if (tooltip.empty()) {
            continue;
        }
        if (script.tooltip_mappings.find(qp) == script.tooltip_mappings.end()) {
            script.tooltip_mappings.insert(std::make_pair(qp, tooltip));
        }
    }
}

}  // namespace

// IDA_EA: 0x890FF93
// IDA_NAME: _Z19importQPGuideScriptPKcR15stQPGuideScript
// DEMANGLED: importQPGuideScript(char const*,stQPGuideScript &)
int importQPGuideScript(const char* filename, stQPGuideScript& script) {
    if (!loadRDARScriptFile("", filename)) {
        return 10422;
    }

    bool read_outer = true;
    bool read_recommendations = true;
    bool read_tooltips = true;
    std::string tag;
    while (read_outer && ScanType(tag, true) == 1) {
        if (tag == "[qp recommendation]") {
            if (!importRecommendations(script)) {
                return 0;
            }
            read_recommendations = false;
        } else if (tag == "[qp tooltip mapping]") {
            if (!importTooltipMappings(script)) {
                return 0;
            }
            read_tooltips = false;
            read_outer = false;
        }
    }

    return (!read_outer && !read_recommendations && !read_tooltips) ? 1 : 0;
}
