#include "old_game/pvp/battlefield/battle_field.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"

// IDA_EA: 0x8374F24
// IDA_NAME: _ZN8WongWork13CDungeonClear17addClearedDungeonEsc
// DEMANGLED: WongWork::CDungeonClear::addClearedDungeon(short,char)
void WongWork::CDungeonClear::addClearedDungeon(short dungeon_index,
                                                char difficulty) {
    Base::iterator found = Base::find(dungeon_index);
    if (found == Base::end()) {
        Base::insert(std::make_pair(dungeon_index, difficulty));
        return;
    }
    found->second = difficulty;
}

// IDA_EA: 0x85BF96C
// IDA_NAME: _ZNK8WongWork13CDungeonClear21getClearedDungeonDiffEs
// DEMANGLED: WongWork::CDungeonClear::getClearedDungeonDiff(short)const
int WongWork::CDungeonClear::getClearedDungeonDiff(short dungeon_index) const {
    Base::const_iterator found = Base::find(dungeon_index);
    int permission = found == Base::end() ? 0 :
        static_cast<unsigned char>(found->second);
    // CN Otherverse exposes guide/main dungeons as reciprocal PVF pairs.
    // Clearing guide 184 unlocks adventure in main 63; the old lookup used
    // only 63 and rejected that valid selection with error 19. Read the
    // shared permission without creating synthetic clears or changing rows.
    CDataManager* const data = G_CDataManager();
    const CDungeon* const dungeon = data ? data->find_dungeon(dungeon_index) : 0;
    const int shared = dungeon ? dungeon->getSharedDifficultDungeonIndex() : -1;
    const CDungeon* const other = shared > 0 && shared <= 32767 && shared != dungeon_index
        ? data->find_dungeon(shared) : 0;
    if (other && other->getSharedDifficultDungeonIndex() == dungeon_index &&
        dungeon->isGuideMovieDungeon() != other->isGuideMovieDungeon()) {
        Base::const_iterator peer = Base::find(static_cast<short>(shared));
        if (peer != Base::end()) {
            const int peer_permission = static_cast<unsigned char>(peer->second);
            if (peer_permission > permission) permission = peer_permission;
        }
    }
    return permission;
}
