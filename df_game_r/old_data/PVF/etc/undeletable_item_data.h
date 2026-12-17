#ifndef OLDSRV_OLD_DATA_PVF_ETC_UNDELETABLE_ITEM_DATA_H_
#define OLDSRV_OLD_DATA_PVF_ETC_UNDELETABLE_ITEM_DATA_H_

#include <stdint.h>

#include <set>

class CDataManager;

// CHN-owned policy for items that a player may not delete through CMD18.
// This is intentionally separate from Taiwan's DeleteInvalidItemScript,
// whose job is to remove obsolete items and issue compensation mail.
class UndeletableItemScript {
public:
    UndeletableItemScript();

    int loadScript(const CDataManager& data_manager);
    void clear();
    bool isUndeletable(int32_t item_id) const;

private:
    std::set<int32_t> item_ids_;
};

#if defined(__i386__)
static_assert(sizeof(UndeletableItemScript) == 0x18u,
              "UndeletableItemScript i386 owner size drift");
#endif

#endif  // OLDSRV_OLD_DATA_PVF_ETC_UNDELETABLE_ITEM_DATA_H_
