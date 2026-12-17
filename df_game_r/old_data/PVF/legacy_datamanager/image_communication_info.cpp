#include "old_data/PVF/data/datamanager/image_communication_info.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "infra/log/format/trace.h"

#include <set>
#include <string>


typedef char ImageCommunicationPosition_Size_Must_Be_0x0c[
    (sizeof(ImageCommunicationPosition) == 0x0c) ? 1 : -1];
typedef char ImageCommunicationNpc_Size_Must_Be_0x10[
    (sizeof(ImageCommunicationNpc) == 0x10) ? 1 : -1];
typedef char ImageCommunicationData_Size_Must_Be_0x2c[
    (sizeof(ImageCommunicationData) == 0x2c) ? 1 : -1];

namespace {

bool ReadType(const char* expected) {
    std::string tag;
    return g_dnfLex.getToken() == DNF_TOK_TYPE &&
           (tag = g_dnfLex.getType()) == expected;
}

bool ReadInteger(int32_t* value) {
    bool success = false;
    const int result = ScanInt(&success);
    if (success && value) {
        *value = result;
    }
    return success;
}

bool AtPhysicalEndOfFile() {
    return g_dnfLex.getToken() == DNF_TOK_EOF;
}

}  // namespace

ImageCommunicationPosition::ImageCommunicationPosition()
    : x(0), y(0), z(0) {}

ImageCommunicationNpc::ImageCommunicationNpc()
    : npc_index(0),
      position_x(0),
      position_y(0),
      required_quest_index(0) {}

// IDA_EA: 0x83712FE
// IDA_NAME: _ZN22ImageCommunicationDataC2Ev
// DEMANGLED: ImageCommunicationData::ImageCommunicationData(void)
ImageCommunicationData::ImageCommunicationData()
    : charge(0),
      summon_time_milliseconds(0),
      summon_position(),
      effect_position(),
      npcs() {}

// IDA_EA: 0x8913DBC
// IDA_NAME: _Z28importImageCommunicationInfoPKcP22ImageCommunicationData
// DEMANGLED: importImageCommunicationInfo(char const*,ImageCommunicationData *)
int importImageCommunicationInfo(const char* filename,
                                 ImageCommunicationData* data) {
    if (!loadRDARScriptFile("", filename)) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "importImageCommunicationInfo",
                              0x3233,
                              "ERROR : %s ",
                              filename);
        return 0;
    }

    if (!data || !ReadType("[image communication]")) {
        return 0;
    }

    ImageCommunicationData parsed;
    std::set<int32_t> npc_indexes;
    std::set<int32_t> quest_indexes;

    if (!ReadType("[charge]") || !ReadInteger(&parsed.charge) ||
        parsed.charge < 0 || !ReadType("[summon time]") ||
        !ReadInteger(&parsed.summon_time_milliseconds) ||
        parsed.summon_time_milliseconds < 0 ||
        !ReadType("[summon pos]") ||
        !ReadInteger(&parsed.summon_position.x) ||
        !ReadInteger(&parsed.summon_position.y) ||
        !ReadInteger(&parsed.summon_position.z) ||
        !ReadType("[effect pos]") ||
        !ReadInteger(&parsed.effect_position.x) ||
        !ReadInteger(&parsed.effect_position.y) ||
        !ReadInteger(&parsed.effect_position.z)) {
        return 0;
    }

    while (1) {
        const DNFLEX_TOKEN token = g_dnfLex.getToken();
        if (token != DNF_TOK_TYPE) {
            return 0;
        }
        const std::string tag = g_dnfLex.getType();
        if (tag == "[/image communication]") {
            break;
        }
        if (tag != "[npc]") {
            return 0;
        }

        ImageCommunicationNpc npc;
        if (!ReadType("[npc index]") || !ReadInteger(&npc.npc_index) ||
            !ReadType("[npc pos]") || !ReadInteger(&npc.position_x) ||
            !ReadInteger(&npc.position_y) ||
            !ReadType("[require quest]") ||
            !ReadInteger(&npc.required_quest_index) ||
            !ReadType("[/npc]") || npc.npc_index <= 0 ||
            npc.required_quest_index <= 0 ||
            !npc_indexes.insert(npc.npc_index).second ||
            !quest_indexes.insert(npc.required_quest_index).second) {
            return 0;
        }
        parsed.npcs.push_back(npc);
    }

    if (parsed.npcs.empty() || !AtPhysicalEndOfFile()) {
        return 0;
    }

    *data = parsed;
    return 1;
}
