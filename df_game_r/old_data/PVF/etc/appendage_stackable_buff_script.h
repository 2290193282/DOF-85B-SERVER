#ifndef OLDSRV_OLD_DATA_PVF_ETC_APPENDAGE_STACKABLE_BUFF_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_ETC_APPENDAGE_STACKABLE_BUFF_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <string>
#include <vector>

namespace appendage_stackable_buff {

struct StatChange {
    StatChange();

    int32_t sign;
    int32_t value;
    std::string status_name;
};

struct BuffDefinition {
    BuffDefinition();

    int32_t index;
    std::vector<StatChange> stat_changes;
};

class Script {
public:
    Script();

    void clear();
    int loadScript(const char* filename);
    const BuffDefinition* find(int index) const;
    size_t size() const;

private:
    std::map<int32_t, BuffDefinition> buffs_;
};

#if defined(__i386__)
static_assert(sizeof(Script) == 0x18u,
              "appendage-stackable-buff script map layout drifted");
#endif

}  // namespace appendage_stackable_buff

#endif  // OLDSRV_OLD_DATA_PVF_ETC_APPENDAGE_STACKABLE_BUFF_SCRIPT_H_
