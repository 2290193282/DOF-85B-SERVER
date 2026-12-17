#include "old_data/PVF/data/data_manager.h"

#include "old_data/PVF/equipment/datamanager/broadcast_item_script_data.h"

// Old C2/D2 offset +0xB5BC; cumulative DNF12 offset +0xB728.
// This B-owned accessor keeps that layout detail out of gameplay dispatchers.
const stBroadCastItemScript* CDataManager::get_broadcast_item_script() const {
    return &broadcast_item_script_;
}
