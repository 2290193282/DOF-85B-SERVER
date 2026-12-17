#include "common/types/compiler_symbol.h"
#include <map>
#include <stdint.h>

#include "old_game/gm/core/cgm_manager_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/user.h"
#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/session_transition_protocol.h"
#include "old_game/world/region/game_world.h"
#include "old_game/pvp/battlefield/power_war_runtime.h"
#include "infra/network/packet/packet_guard.h"

extern const char* NumberToString(unsigned int value, int slot)
    __asm__(DNF_COMPILER_SYMBOL("_Z14NumberToStringji"));


// IDA_EA: 0x86C5288
// IDA_NAME: _ZN9GameWorld16leave_game_worldEP5CUser
// DEMANGLED: GameWorld::leave_game_world(CUser *)
int GameWorld::leave_game_world(CUser* user) {
    if (!user) {
        return 0;
    }

    GameWorld* const world = this;
    const unsigned int account_id =
        static_cast<unsigned int>(user->get_acc_id());

    GameWorldUserMap& users = users_in_world_;
    const uint16_t unique_id =
        static_cast<uint16_t>(user->get_unique_id());
    GameWorldUserMap::iterator user_it = users.find(unique_id);
    bool removed_user_registration = false;
    bool user_owner_mismatch = false;
    if (user_it == users.end()) {
        LogManager::logFormat(1,
                              "world.cpp",
                              "bool GameWorld::leave_game_world(CUser*)",
                              0x56A,
                              "m_UsersInWorld.find(%d)",
                              unique_id);
    } else if (user_it->second != user) {
        // A recycled UID must not let an old CUser erase the newer owner.
        user_owner_mismatch = true;
        LogManager::logFormat(1,
                              "world.cpp",
                              "bool GameWorld::leave_game_world(CUser*)",
                              0x56A,
                              "m_UsersInWorld owner mismatch(%d)",
                              unique_id);
    } else {
        users.erase(user_it);
        removed_user_registration = true;
    }

    GameWorldSessionMap& sessions = sessions_by_account_;
    const uint32_t session_key = account_id;
    GameWorldSessionMap::iterator session_it = sessions.find(session_key);
    bool removed_account_session = false;
    if (session_it == sessions.end()) {
        // A missing account index is an inconsistency, not permission to skip
        // area, manager, guild, power-war and population cleanup.
        LogManager::logFormat(1,
                              "world.cpp",
                              "bool GameWorld::leave_game_world(CUser*)",
                              0x588,
                              "session_list.find(%s)",
                              NumberToString(account_id, 0));
    } else if (session_it->second != unique_id || user_owner_mismatch) {
        // Preserve a newer session generation registered for this account.
        LogManager::logFormat(1,
                              "world.cpp",
                              "bool GameWorld::leave_game_world(CUser*)",
                              0x588,
                              "session_list owner mismatch(%s,%d,%d)",
                              NumberToString(account_id, 0),
                              unique_id,
                              session_it->second);
    } else {
        sessions.erase(session_it);
        removed_account_session = true;
    }

    // Either index is sufficient proof that this invocation owns the one-shot
    // teardown.  This heals the historical partial state where one index was
    // erased before an early return, while making a fully repeated call inert.
    const bool owns_cleanup =
        removed_user_registration || removed_account_session;
    if (!owns_cleanup) {
        return 0;
    }

    if (static_cast<unsigned char>(
            GlobalData::s_GM_Manager->GetCurrentGmMode(account_id))) {
        user->SetGameMasterMode(false);
        GlobalData::s_GM_Manager->TurnGmMode(account_id);
    }

    const int area = user->get_area(false);
    const int village = user->getCurCharacVill();
    if (world->check_valid_area(village, area)) {
        Village* user_village = world->getUserVillage(user);
        if (user_village) {
            Area* user_area = user_village->getArea(user->get_area(false));
            if (user_area) {
                user_area->erase_user(user);
            }
        }
    }

    PacketGuard packet;
    if (session_transition_protocol::BuildUserLeaveNotification(
            packet, unique_id)) {
        world->send_user_leave(packet, unique_id);
    }

    g_schoolMgr.DelUser(user);

    const unsigned int guild_key =
        static_cast<unsigned int>(user->get_charac_guildkey());
    if (guild_key) {
        g_guildAgitMgr.ReleaseGuildAgitArea(guild_key);
    }

    if (static_cast<unsigned char>(user->isJoinPowerWar())) {
        GlobalData::s_power_manager->DecreasePowerUserCount(
            static_cast<char>(user->getPowerSide()));
    }

    if (static_cast<unsigned char>(user->isHangameUser())) {
        if (hangame_user_count_ > 0) {
            --hangame_user_count_;
        }
    } else {
        if (other_user_count_ > 0) {
            --other_user_count_;
        }
    }
    // Do not carry a recipient's client-object assumptions into a later
    // character/login generation that happens to reuse this CUser pointer.
    village_object::ForgetClientObjectOwnerState(user);
    return 1;
}
