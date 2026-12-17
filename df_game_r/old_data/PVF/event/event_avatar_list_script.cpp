#include "old_data/PVF/event/event_avatar_list_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string>

// IDA_EA: 0x8372E10
// IDA_NAME: _ZN21EventAvatarListScriptC2Ev
// DEMANGLED: EventAvatarListScript::EventAvatarListScript(void)
EventAvatarListScript::EventAvatarListScript() {
    clear();
}

// IDA_EA: 0x8372E52
// IDA_NAME: _ZN21EventAvatarListScript5clearEv
// DEMANGLED: EventAvatarListScript::clear(void)
int EventAvatarListScript::clear() {
    avatar_indexes.clear();
    return 0;
}

// IDA_EA: 0x837DD8C
// IDA_NAME: _ZN21EventAvatarListScriptD2Ev
// DEMANGLED: EventAvatarListScript::~EventAvatarListScript()
EventAvatarListScript::~EventAvatarListScript() {}

// IDA_EA: 0x895E17C
// IDA_NAME: _ZN21EventAvatarListScript17isfindEventAvatarEi
// DEMANGLED: EventAvatarListScript::isfindEventAvatar(int)
int EventAvatarListScript::isfindEventAvatar(int avatar_index) {
    if (avatar_indexes.empty()) {
        return 0;
    }
    return avatar_indexes.find(avatar_index) != avatar_indexes.end();
}

// IDA_EA: 0x895E1ED
// IDA_NAME: _Z27importEventAvatarListScriptP21EventAvatarListScriptPKc
// DEMANGLED: importEventAvatarListScript(EventAvatarListScript *,char const*)
int importEventAvatarListScript(EventAvatarListScript* script,
                                const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    script->clear();
    std::string tag;
    bool success = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[avatar list]") {
            while (true) {
                const int avatar_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->avatar_indexes.insert(avatar_index);
            }
        } else if (tag == "[event avatar list end]") {
            success = true;
            break;
        }
    }
    return success ? 1 : 0;
}
