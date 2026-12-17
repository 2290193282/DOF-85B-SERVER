#include "old_game/player/core/character_growth_tables.h"

#include "old_data/PVF/character/datamanager/character_script_runtime.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/datamanager/script_file_list.h"
#include "common/config.h"
#include "common/manager/global_tools.h"

#include <stdio.h>
#include <string>

extern STScriptFileList g_stCharacterScriptFileList;

// IDA_EA: 0x8349514
// IDA_NAME: _ZN11CCharacList4initEv
// DEMANGLED: CCharacList::init(void)
int CCharacList::init() {
    using namespace oldsrv::config;
    STCharacterScript script;
    bool imported_jobs[kCharacterJobCount] = {};
    for (int index = 0;
         index < kCharacterJobCount * kCharacterCreateEquipmentCount;
         ++index) {
        CREATECHARACTEREQUIP[index] = 0;
    }

    int result = 1;
    for (STScriptFileList::iterator it = g_stCharacterScriptFileList.begin();
         it != g_stCharacterScriptFileList.end(); ++it) {
        const char* const filename = it->second.c_str();
        if (!filename) {
            break;
        }
        if (ImportCharacterScript(&script, filename) != 1) {
            const std::string stream_name = g_dnfLex.getStreamName();
            const std::string token_data =
                g_dnfLex.getLastTokenDataAsString();
            fprintf(stderr,
                    "[character-loader] import failed file=%s stream=%s "
                    "line=%d token-kind=%d token=%s\n",
                    filename,
                    stream_name.c_str(),
                    g_dnfLex.getLastLineNo(),
                    static_cast<int>(g_dnfLex.getLastToken()),
                    token_data.c_str());
            fflush(stderr);
            result = 0;
            break;
        }
        if (script.character_job_ < 0 ||
            script.character_job_ >= kCharacterJobCount) {
            fprintf(stderr, "Charac Script Job Error: %s (job=%d)\n",
                   filename,
                   script.character_job_);
            result = 0;
            break;
        }
        if (imported_jobs[script.character_job_]) {
            fprintf(stderr, "Duplicate Charac Script Job: %s (job=%d)\n",
                   filename,
                   script.character_job_);
            result = 0;
            break;
        }
        if (!characters_[script.character_job_].set_data(&script)) {
            fprintf(stderr, "Charac Script Publish Error: %s (job=%d)\n",
                   filename,
                   script.character_job_);
            result = 0;
            break;
        }
        imported_jobs[script.character_job_] = true;
    }

    if (result) {
        for (int job = 0; job < kCharacterJobCount; ++job) {
            if (!imported_jobs[job]) {
                fprintf(stderr, "Missing Charac Script Job: %d\n", job);
                result = 0;
                continue;
            }
            const int equipment_base =
                job * kCharacterCreateEquipmentCount;
            for (int slot = 0; slot < kCharacterCreateEquipmentCount;
                 ++slot) {
                if (!CREATECHARACTEREQUIP[equipment_base + slot]) {
                    fprintf(stderr,
                           "Missing Create Equipment: job=%d slot=%d\n",
                           job,
                           slot);
                    result = 0;
                }
            }
        }
    }

    return result;
}
