#include "common/manager/user.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <algorithm>
#include <list>
#include <map>
#include <stdint.h>
#include <vector>




namespace village_object {

typedef unsigned char (*IObjectMakePacketFn)(IObject*, PacketGuard*);

// IDA_EA: 0x85CB63A
// IDA_NAME: _ZN14village_object4ZoneC2Ehh
// DEMANGLED: village_object::Zone::Zone(unsigned char,unsigned char)
Zone::Zone(uint8_t village_value, uint8_t area_value)
    : village(village_value), area(area_value) {}

// IDA_EA: 0x86B744C
// IDA_NAME: _ZNK14village_object4ZoneltERKS0_
// DEMANGLED: village_object::Zone::operator<(village_object::Zone const&)const
bool Zone::operator<(const Zone& rhs) const {
    if (village < rhs.village) {
        return true;
    }
    return village == rhs.village && area < rhs.area;
}

// IDA_EA: 0x86B6F30
// IDA_NAME: _ZN14village_object17CVillageObjectMgrC2Ev
// DEMANGLED: village_object::CVillageObjectMgr::CVillageObjectMgr(void)
CVillageObjectMgr::CVillageObjectMgr()
    : objects() {}

// IDA_EA: 0x86B6F44
// IDA_NAME: _ZN14village_object17CVillageObjectMgrD2Ev
// DEMANGLED: village_object::CVillageObjectMgr::~CVillageObjectMgr()
CVillageObjectMgr::~CVillageObjectMgr() {}

// IDA_EA: 0x86B6F58
// IDA_NAME: _ZN14village_object17CVillageObjectMgr15register_objectENS_4ZoneEPNS_7IObjectE
// DEMANGLED: village_object::CVillageObjectMgr::register_object(village_object::Zone,village_object::IObject *)
int CVillageObjectMgr::register_object(Zone zone, IObject* object) {
    if (!object) {
        return 0;
    }
    std::map<Zone, std::list<IObject*> >::iterator area = objects.find(zone);
    if (area != objects.end()) {
        std::list<IObject*>& area_objects = area->second;
        for (std::list<IObject*>::const_iterator existing =
                 area_objects.begin();
             existing != area_objects.end();
             ++existing) {
            if (!*existing || *existing == object ||
                (*existing)->include(*object)) {
                return 0;
            }
        }
        area_objects.push_back(object);
    } else {
        std::list<IObject*> area_objects;
        area_objects.push_back(object);
        objects.insert(std::make_pair(zone, area_objects));
    }
    return 1;
}

// IDA_EA: 0x86B70D0
// IDA_NAME: _ZN14village_object17CVillageObjectMgr17unregister_objectENS_4ZoneEPNS_7IObjectE
// DEMANGLED: village_object::CVillageObjectMgr::unregister_object(village_object::Zone,village_object::IObject *)
int CVillageObjectMgr::unregister_object(Zone zone, IObject* object) {
    std::map<Zone, std::list<IObject*> >::iterator area = objects.find(zone);
    if (area == objects.end()) {
        return 0;
    }

    std::list<IObject*>& area_objects = area->second;
    std::list<IObject*>::iterator found =
        std::find(area_objects.begin(), area_objects.end(), object);
    if (found == area_objects.end()) {
        return 0;
    }
    area_objects.erase(found);
    return 1;
}

int CVillageObjectMgr::unregister_object_identity(IObject* object) {
    if (!object) return 0;
    int removed = 0;
    for (std::map<Zone, std::list<IObject*> >::iterator zone = objects.begin();
         zone != objects.end(); ++zone) {
        std::list<IObject*>& entries = zone->second;
        for (std::list<IObject*>::iterator entry = entries.begin();
             entry != entries.end();) {
            if (*entry == object) {
                entry = entries.erase(entry);
                ++removed;
            } else {
                ++entry;
            }
        }
    }
    return removed;
}


namespace {

void SendAreaObjectList(
    CVillageObjectMgr* manager,
    CUser* user,
    const ClientObjectOwnerState& client_owner_state,
    std::vector<IObject*>* serialized_objects) {
    if (serialized_objects) {
        serialized_objects->clear();
    }
    if (!manager || !user) {
        return;
    }
    const uint8_t area = static_cast<uint8_t>(user->get_area(false));
    const uint8_t village = static_cast<uint8_t>(
        user->getCurCharacVill());
    Zone zone(village, area);

    std::map<Zone, std::list<IObject*> >::iterator it =
        manager->objects.find(zone);
    std::list<IObject*> empty_area_objects;
    std::list<IObject*>& area_objects =
        it == manager->objects.end() ? empty_area_objects : it->second;
    PacketGuard packet;
    if (!packet.get()) {
        return;
    }
    packet.clear();
    if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_VILLAGE_OBJECT_LIST) != 1) {
        return;
    }
    int count_index = packet.get_index();
    int object_count = 0;
    if (packet.put_byte(0) != 1) {
        return;
    }

    for (std::list<IObject*>::const_iterator obj_it = area_objects.begin();
         obj_it != area_objects.end();
         ++obj_it) {
        // NOTI202 carries an unsigned-byte row count.  Never serialize rows
        // that cannot be represented by that count field.
        if (object_count >= 0xff) {
            break;
        }
        IObject* object = *obj_it;
        if (!object) {
            continue;
        }
        if (!private_store::GetInstancePrivateStoreMgr()
                 ->CanSerializeVillageObjectForClient(
                     object, client_owner_state)) {
            continue;
        }
        void** vtable = *reinterpret_cast<void***>(object);
        IObjectMakePacketFn make_packet =
            reinterpret_cast<IObjectMakePacketFn>(vtable[1]);
        const int row_start = packet.get_index();
        if (make_packet && make_packet(object, &packet) == 1 &&
            !packet.getLastError()) {
            ++object_count;
            if (serialized_objects) {
                serialized_objects->push_back(object);
            }
            continue;
        }

        // Virtual object writers are not all transactional.  Never leave a
        // failed row prefix/body in NOTI202, and stop cleanly when the bounded
        // packet cannot hold another complete object.
        packet.set_index(row_start);
        if (packet.getLastError()) {
            packet.get()->setLastError(PacketBuf::PACKETBUF_ERROR_NONE);
            break;
        }
    }

    if (packet.put_byte(count_index, object_count) != 1 ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        if (serialized_objects) {
            serialized_objects->clear();
        }
        return;
    }
    const int send_result = user->Send(packet);
    if (send_result != 1 && serialized_objects) {
        serialized_objects->clear();
    }
}

}  // namespace

// IDA_EA: 0x86B71DA
// IDA_NAME: _ZN14village_object17CVillageObjectMgr12on_move_areaEP5CUser
// DEMANGLED: village_object::CVillageObjectMgr::on_move_area(CUser *)
void CVillageObjectMgr::on_move_area(CUser* user) {
    const ClientObjectOwnerState client_owner_state =
        SnapshotClientObjectOwnerState(user);
    SendAreaObjectList(this, user, client_owner_state, 0);
}

void CVillageObjectMgr::on_move_area(
    CUser* user,
    const ClientObjectOwnerState& client_owner_state,
    std::vector<IObject*>& serialized_objects) {
    SendAreaObjectList(
        this, user, client_owner_state, &serialized_objects);
}

}  // namespace village_object
