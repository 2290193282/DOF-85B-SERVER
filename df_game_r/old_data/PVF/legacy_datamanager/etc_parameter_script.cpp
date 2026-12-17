#include "common/types/compiler_symbol.h"
#include "old_data/PVF/data/datamanager/etc_parameter_script.h"

#include "old_game/world/region/world_value_types.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_data/PVF/common/startup_schema_gate.h"
#include "infra/log/format/trace.h"

#include <string.h>

#include <map>
#include <string>
#include <vector>


typedef char SecurityReward_Size_Must_Be_0x30[
    (sizeof(SecurityReward) == 0x30) ? 1 : -1];
typedef char DifficultPenaltyInfo_Size_Must_Be_0x14[
    (sizeof(DifficultPenaltyInfo) == 0x14) ? 1 : -1];

extern int PVPMAP_BIG_IMAGE[20] __asm__(DNF_COMPILER_SYMBOL("PVPMAP_BIG_IMAGE"));
extern int PVPMAP_SMALL_IMAGE[20] __asm__(DNF_COMPILER_SYMBOL("PVPMAP_SMALL_IMAGE"));
extern unsigned char PVPMAP_DEATHMATCH_MODE[20]
    __asm__(DNF_COMPILER_SYMBOL("PVPMAP_DEATHMATCH_MODE"));
extern unsigned char PVPMAP_ONLY_TOURNAMENT_EXPOSURE[20]
    __asm__(DNF_COMPILER_SYMBOL("PVPMAP_ONLY_TOURNAMENT_EXPOSURE"));
extern unsigned char PVPMAP_ONLY_NORMAL_EXPOSURE[20]
    __asm__(DNF_COMPILER_SYMBOL("PVPMAP_ONLY_NORMAL_EXPOSURE"));
extern unsigned char PVPMAP_ONLY_TOURNAMENT_RANDOM[20]
    __asm__(DNF_COMPILER_SYMBOL("PVPMAP_ONLY_TOURNAMENT_RANDOM"));

namespace {

bool ReadSecurityRewardGroup(const char* tag,
                             SecurityRewardGroup* group) {
    if (group == 0 || !strict_rdar::ReadType(tag)) {
        return false;
    }
    for (int reward_index = 0; reward_index < 2; ++reward_index) {
        if (!strict_rdar::ReadInteger(
                &group->rewards[reward_index].item_id) ||
            !strict_rdar::ReadInteger(
                &group->rewards[reward_index].item_count)) {
            return false;
        }
    }
    return true;
}

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

bool ParseGoldLimitByLevel(unsigned int* parsed) {
    if (parsed == 0 ||
        !strict_rdar::ReadType("[gold limit from level]")) {
        return false;
    }

    bool seen[kGoldLimitByLevelPvfRowCount] = {false};
    int row_count = 0;
    while (1) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE &&
            first.text == "[/gold limit from level]") {
            break;
        }
        if (!strict_rdar::IsInteger(first)) {
            return false;
        }

        const int level = first.integer_value;
        int limit = 0;
        if (level < 0 || level >= kGoldLimitByLevelPvfRowCount ||
            seen[level] || !strict_rdar::ReadInteger(&limit) || limit < 0) {
            return false;
        }
        parsed[level] = static_cast<unsigned int>(limit);
        seen[level] = true;
        ++row_count;
    }

    if (row_count != kGoldLimitByLevelPvfRowCount) {
        return false;
    }
    for (int level = 0; level < kGoldLimitByLevelPvfRowCount; ++level) {
        if (!seen[level]) {
            return false;
        }
    }
    return strict_rdar::ReadEndOfFile();
}

}  // namespace

// IDA_EA: 0x89113EC
// IDA_NAME: _Z20ImportSecurityRewardP14SecurityReward
// DEMANGLED: ImportSecurityReward(SecurityReward *)
int ImportSecurityReward(SecurityReward* reward) {
    if (reward == 0 ||
        !loadRDARScriptFile("", "Etc/SecurityReward.etc")) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "ImportSecurityReward",
                              0x2C36,
                              "CRITICAL ERROR : SecurityReward faild!");
        return 0;
    }

    SecurityReward parsed;
    ::memset(&parsed, 0, sizeof(parsed));
    if (!ReadSecurityRewardGroup("[GoblinPad Reward]",
                                 &parsed.goblin_pad) ||
        !ReadSecurityRewardGroup("[SecurityCard Reward]",
                                 &parsed.security_card) ||
        !ReadSecurityRewardGroup("[OTP Reward]", &parsed.otp) ||
        !strict_rdar::ReadEndOfFile()) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "ImportSecurityReward",
                              0x2C36,
                              "CRITICAL ERROR : SecurityReward schema invalid");
        return 0;
    }

    *reward = parsed;
    return 1;
}

// IDA_EA: 0x88FDB69
// IDA_NAME: _Z22importGoldLimitByLevelPj
// DEMANGLED: importGoldLimitByLevel(unsigned int *)
int importGoldLimitByLevel(unsigned int* gold_limit_by_level) {
    if (gold_limit_by_level == 0 ||
        !loadRDARScriptFile("", "Etc/GoldLimitByLevel.etc")) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "importGoldLimitByLevel",
                              0xE3,
                              "CRITICAL ERROR : ");
        return 0;
    }
    RdarUnloadGuard unload_guard;

    unsigned int parsed[kGoldLimitByLevelCapacity];
    memset(parsed, 0, sizeof(parsed));
    if (!ParseGoldLimitByLevel(parsed)) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "importGoldLimitByLevel",
                              0xE3,
                              "CRITICAL ERROR : GoldLimitByLevel schema "
                              "invalid (required [gold limit from level] "
                              "levels 0..99 and physical EOF)");
        return 0;
    }

    memcpy(gold_limit_by_level, parsed, sizeof(parsed));
    return 1;
}

// IDA_EA: 0x8919127
// IDA_NAME: _Z22importQuestPieceScriptPKcRSt3mapIiiSt4lessIiESaISt4pairIKiiEEE
// DEMANGLED: importQuestPieceScript(char const*,std::map<int,int,std::less<int>,std::allocator<std::pair<int const,int>>> &)
int importQuestPieceScript(const char* filename, std::map<int, int>& table) {
    if (loadRDARScriptFile("", filename)) {
        std::string tag;
        bool success = false;
        while (ScanType(tag, true) == 1) {
            if (tag == "[piece quest list]") {
                while (1) {
                    const int quest_id = ScanInt(&success);
                    if (!success) {
                        break;
                    }
                    const int piece_count = ScanInt(&success);
                    if (!success) {
                        break;
                    }
                    table.insert(std::make_pair(quest_id, piece_count));
                }
            }
        }
    }
    return 0;
}

// IDA_EA: 0x890A427
// IDA_NAME: _Z25loadPvpMapBasicDataScriptPKcPSt6vectorI11PVPMAP_DATASaIS2_EE
// DEMANGLED: loadPvpMapBasicDataScript(char const*,std::vector<PVPMAP_DATA,std::allocator<PVPMAP_DATA>> *)
int loadPvpMapBasicDataScript(const char* filename,
                              std::vector<PVPMAP_DATA>* pvp_map_data) {
    if (!loadRDARScriptFile("", filename)) {
        LogManager::logFormat(0,
                              "../RDARScriptEtcParameter.cpp",
                              "loadPvpMapBasicDataScript",
                              0x1C00,
                              "error : %s ",
                              filename);
        return 0;
    }
    RdarUnloadGuard unload_guard;

    int parsed_big_image[20] = {};
    int parsed_small_image[20] = {};
    unsigned char parsed_deathmatch[20] = {};
    unsigned char parsed_tournament_exposure[20] = {};
    unsigned char parsed_normal_exposure[20] = {};
    unsigned char parsed_tournament_random[20] = {};
    int parsed_map_indexes[20] = {};
    bool parsed_has_random[20] = {};
    std::vector<PVPMAP_DATA> parsed_order;
    bool saw_order = false;
    int row = 0;

    while (1) {
        const strict_rdar::Token tag = strict_rdar::ReadToken();
        if (tag.type == DNF_TOK_EOF) {
            break;
        }
        if (tag.type != DNF_TOK_TYPE) {
            return 0;
        }

        if (tag.text == "[pvp map order]") {
            if (saw_order) {
                return 0;
            }
            saw_order = true;
            while (1) {
                const strict_rdar::Token value = strict_rdar::ReadToken();
                if (value.type == DNF_TOK_TYPE &&
                    value.text == "[/pvp map order]") {
                    break;
                }
                if (!strict_rdar::IsInteger(value)) {
                    return 0;
                }
                PVPMAP_DATA data;
                data.clear();
                data.map_index = static_cast<uint32_t>(value.integer_value);
                parsed_order.push_back(data);
            }
        } else if (tag.text == "[pvp map basic data]") {
            if (row >= 20) {
                return 0;
            }
            int ignored_map_index = 0;
            int deathmatch = 0;
            int tournament_exposure = 0;
            int normal_exposure = 0;
            if (!strict_rdar::ReadInteger(&ignored_map_index) ||
                !strict_rdar::ReadInteger(&parsed_big_image[row]) ||
                !strict_rdar::ReadInteger(&parsed_small_image[row]) ||
                !strict_rdar::ReadInteger(&deathmatch) ||
                !strict_rdar::ReadInteger(&tournament_exposure) ||
                !strict_rdar::ReadInteger(&normal_exposure)) {
                return 0;
            }
            parsed_map_indexes[row] = ignored_map_index;
            parsed_deathmatch[row] = deathmatch != 0 ? 1 : 0;
            parsed_tournament_exposure[row] =
                tournament_exposure != 0 ? 1 : 0;
            parsed_normal_exposure[row] = normal_exposure != 0 ? 1 : 0;

            const strict_rdar::Token tail = strict_rdar::ReadToken();
            if (strict_rdar::IsInteger(tail)) {
                parsed_tournament_random[row] =
                    tail.integer_value != 0 ? 1 : 0;
                parsed_has_random[row] = true;
                if (!strict_rdar::ReadType("[/pvp map basic data]")) {
                    return 0;
                }
            } else if (tail.type != DNF_TOK_TYPE ||
                       tail.text != "[/pvp map basic data]") {
                return 0;
            }
            ++row;
        } else {
            return 0;
        }
    }

    if (!saw_order || parsed_order.empty() || row == 0) {
        return 0;
    }
    int short_map_ids[20] = {};
    int short_count = 0;
    for (int index = 0; index < row; ++index) {
        if (!parsed_has_random[index]) {
            short_map_ids[short_count++] = parsed_map_indexes[index];
        }
    }
    if (!startup_schema_gate::ValidatePvp(
            startup_schema_gate::FromNkpi(IsNkpiScriptPack()),
            parsed_order.size(),
            row,
            short_map_ids,
            short_count)) {
        return 0;
    }
    memcpy(PVPMAP_BIG_IMAGE, parsed_big_image, sizeof(parsed_big_image));
    memcpy(PVPMAP_SMALL_IMAGE, parsed_small_image, sizeof(parsed_small_image));
    memcpy(PVPMAP_DEATHMATCH_MODE,
           parsed_deathmatch,
           sizeof(parsed_deathmatch));
    memcpy(PVPMAP_ONLY_TOURNAMENT_EXPOSURE,
           parsed_tournament_exposure,
           sizeof(parsed_tournament_exposure));
    memcpy(PVPMAP_ONLY_NORMAL_EXPOSURE,
           parsed_normal_exposure,
           sizeof(parsed_normal_exposure));
    memcpy(PVPMAP_ONLY_TOURNAMENT_RANDOM,
           parsed_tournament_random,
           sizeof(parsed_tournament_random));
    if (pvp_map_data != 0) {
        pvp_map_data->swap(parsed_order);
    }
    return 1;
}
