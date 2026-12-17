#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_EVENT_MONSTER_RESOURCE_POLICY_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_EVENT_MONSTER_RESOURCE_POLICY_H_

namespace event_monster_resource_policy {

// A parsed event reference is not proof that the active PVF contains its
// monster. Require both the client's numbered file catalog and a successfully
// loaded server prototype. Pure lookup only: do not fabricate or lazy-load a
// replacement. There is intentionally no version-specific ID blacklist.
template <typename Catalog, typename Manager>
bool IsAvailable(int monster_id, const Catalog& catalog, const Manager* manager) {
    if (monster_id <= 0 || !manager) return false;
    const typename Catalog::const_iterator entry = catalog.find(monster_id);
    return entry != catalog.end() && !entry->second.empty() &&
           manager->find_monster(monster_id) != 0;
}

}  // namespace event_monster_resource_policy

#endif
