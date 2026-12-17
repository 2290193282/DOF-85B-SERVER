#include "old_data/PVF/etc/raid/raid_list_importer.h"

#include "old_data/PVF/common/dnf_lex.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/etc/raid/raid_script_validation.h"

#include <set>
#include <new>
#include <string>
#include <vector>

namespace raid {
namespace {

class RaidScriptFileScope {
public:
    RaidScriptFileScope() : loaded_(false) {}

    ~RaidScriptFileScope() {
        if (loaded_) {
            unloadRDARScriptFile();
        }
    }

    bool Load(const char* filename) {
        if (!filename || filename[0] == '\0') {
            return false;
        }
        loaded_ = loadRDARScriptFile("", filename);
        return loaded_;
    }

private:
    bool loaded_;

    RaidScriptFileScope(const RaidScriptFileScope&);
    RaidScriptFileScope& operator=(const RaidScriptFileScope&);
};

}  // namespace

bool ImportRaidList(std::vector<RaidListEntry>* entries,
                    const char* filename) {
    if (!entries || !filename) {
        return false;
    }
    try {
        if (!ValidateRaidPvfPath(filename)) {
            return false;
        }

        RaidScriptFileScope file;
        if (!file.Load(filename)) {
            return false;
        }

        std::vector<RaidListEntry> imported;
        std::set<int32_t> raid_ids;
        for (;;) {
            bool got_id = false;
            const int32_t raid_id = static_cast<int32_t>(ScanInt(&got_id));
            if (!got_id) {
                if (g_dnfLex.getLastToken() != DNF_TOK_EOF) {
                    return false;
                }
                break;
            }

            std::string script_path;
            if (ScanStr(&script_path) != 1) {
                return false;
            }

            RaidListEntry entry;
            entry.raid_id = raid_id;
            entry.script_path = script_path;
            if (!ValidateRaidListEntry(entry) ||
                !raid_ids.insert(entry.raid_id).second) {
                return false;
            }
            imported.push_back(entry);
        }

        if (imported.empty()) {
            return false;
        }
        entries->swap(imported);
    } catch (const std::bad_alloc&) {
        return false;
    }
    return true;
}

}  // namespace raid
