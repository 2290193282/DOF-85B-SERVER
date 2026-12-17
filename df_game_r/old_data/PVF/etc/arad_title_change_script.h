#ifndef OLDSRV_OLD_DATA_PVF_ETC_ARAD_TITLE_CHANGE_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_ETC_ARAD_TITLE_CHANGE_SCRIPT_H_

#include <stdint.h>

#include <vector>


// DNF12 CN etc/aradtitlechange_main.etc + etc/aradtitlechange_sub.etc.
// The main file maps each change material (e.g. embroidery thread) to its
// 10000-base success rate and usable source titles; the sub file maps each
// source title to the weighted success/failure result lists.  Both are
// process-wide immutable PVF configuration after CDataManager::init().
namespace arad_title_change {

struct Outcome {
    int32_t item_id;
    int32_t weight;
};

struct SourceRule {
    int32_t source_item_id;
    std::vector<Outcome> success_items;
    std::vector<Outcome> failure_items;
};

struct MaterialResource {
    int32_t source_item_id;
    // 0 inherits the owning material's base success rate.
    int32_t rate_override;
};

struct MaterialRule {
    int32_t material_item_id;
    // 10000-base success rate.
    int32_t success_rate;
    std::vector<MaterialResource> resources;
    std::vector<int32_t> final_item_ids;
};

// Parses both files into temporary tables and publishes them atomically; a
// failed import keeps the previous configuration.  Both files must parse.
bool ImportAradTitleChangeScripts(const char* main_filename,
                                  const char* sub_filename);
bool IsLoaded();
const MaterialRule* FindMaterialRule(int32_t material_item_id);
const SourceRule* FindSourceRule(int32_t source_item_id);

// Effective 10000-base success rate for (material, source), or -1 when the
// material cannot change that source title.
int32_t GetSuccessRate(const MaterialRule& material, int32_t source_item_id);

}  // namespace arad_title_change

#endif  // OLDSRV_OLD_DATA_PVF_ETC_ARAD_TITLE_CHANGE_SCRIPT_H_
