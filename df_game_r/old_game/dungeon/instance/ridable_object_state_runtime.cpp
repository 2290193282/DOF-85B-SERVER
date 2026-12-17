#include "old_game/pvp/battlefield/battle_field.h"
#include "old_game/dungeon/notification/ridable_object_spawn_wire.h"
#include "old_game/dungeon/instance/randomized_object_runtime.h"

#include "infra/network/packet/packet_guard.h"

#include <stdint.h>

namespace randomized_object_runtime {
namespace {
struct Metadata { bool regenerate; bool minimap; };
typedef std::map<int, Metadata> Entries;
typedef std::map<const CRidable*, Entries> Owners;
// Owner containers may outlive global teardown ordering. Entries themselves
// are erased on every run reset/destruction; only the empty registry lives on.
Owners& Runtime() { static Owners* owners = new Owners; return *owners; }
const Metadata* Find(const CRidable* owner, int key) {
    Owners::const_iterator o = Runtime().find(owner);
    if (o == Runtime().end()) return 0;
    Entries::const_iterator e = o->second.find(key);
    return e == o->second.end() ? 0 : &e->second;
}
}
void Remember(const CRidable* owner, int key, bool regenerate, bool minimap) {
    const Metadata metadata = {regenerate, minimap};
    Runtime()[owner][key] = metadata;
}
void Clear(const CRidable* owner) { Runtime().erase(owner); }
bool Regenerate(const CRidable* owner, int key, bool fallback) {
    const Metadata* m = Find(owner, key);
    return m ? m->regenerate : fallback;
}
bool Minimap(const CRidable* owner, int key) {
    const Metadata* m = Find(owner, key);
    return m ? m->minimap : true;
}
int SetStateInRoom(CRidable& owner, int template_id, int state, int x, int y) {
    if (state < 1 || state > 3) return 0;
    DungeonRidableObject* target = 0;
    for (CRidable::iterator i = owner.begin(); i != owner.end(); ++i) {
        DungeonRidableObject& o = i->second;
        if (o.value_08 == template_id && o.value_00 == x && o.value_04 == y &&
            (o.state == 1 || o.state == 2)) {
            if (target) return 0; // Reject ambiguous same-room actors.
            target = &o;
        }
    }
    if (!target) return 0;
    target->state = state;
    return 1;
}
}

// IDA_EA: 0x82FE9C8
// IDA_NAME: _ZN8CRidable24CheckAppearRidableObjectEP6CPartyiiP11PacketGuard
// DEMANGLED: CRidable::CheckAppearRidableObject(CParty *,int,int,PacketGuard *)
int CRidable::CheckAppearRidableObject(CParty*,
                                        int pos_x,
                                        int pos_y,
                                        PacketGuard* packet) {
    if (!packet) return 0;
    int count = 0;
    for (std::map<int, DungeonRidableObject>::const_iterator it = begin();
         it != end();
         ++it) {
        const DungeonRidableObject& object = it->second;
        if (object.value_00 != pos_x || object.value_04 != pos_y ||
            (object.state != 4 && !(object.state == 3 &&
             randomized_object_runtime::Regenerate(this, it->first, reveal_pending_)))) {
            continue;
        }
        if (count == 0xff) {
            break;
        }

        ++count;
    }

    // DNF12 wraps the room-local object count in an outer group count.  The
    // official CRidable instance owns one group; an empty room has no group.
    if (!count) {
        return packet->put_byte(0);
    }
    if (packet->put_byte(1) != 1 || packet->put_byte(count) != 1) {
        return 0;
    }

    int emitted = 0;
    for (std::map<int, DungeonRidableObject>::iterator it = begin();
         it != end() && emitted < count;
         ++it) {
        DungeonRidableObject& object = it->second;
        if (object.value_00 != pos_x || object.value_04 != pos_y ||
            (object.state != 4 && !(object.state == 3 &&
             randomized_object_runtime::Regenerate(this, it->first, reveal_pending_)))) {
            continue;
        }

        object.state = 1;
        ++emitted;
        const dungeon::notification::RidableObjectSpawnFields fields = {
            object.value_0c,          // PVF [pos] X
            object.value_10,          // PVF [pos] Y
            object.value_08,          // PVF [index] template
            object.value_14,          // PVF [team]
            object.passive_object_type  // PVF [object type], default monster
        };
        // Keep the existing 4/3 -> 1 reveal transition separate from the wire
        // discriminator. This local writer reports failure but does not make
        // the enclosing legacy START_MAP state transition transactional.
        if (!dungeon::notification::WriteRidableObjectSpawnFields(*packet, fields)) {
            return 0;
        }
    }
    return emitted == count ? 1 : 0;
}

// IDA_EA: 0x82FEC2C
// IDA_NAME: _ZN8CRidable12GetObjectPosERSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: CRidable::GetObjectPos(std::vector<std::pair<int,int>> &)
int CRidable::GetObjectPos(std::vector<std::pair<int, int> >& positions) {
    for (std::map<int, DungeonRidableObject>::const_iterator it = begin();
         it != end();
         ++it) {
        if (!randomized_object_runtime::Minimap(this, it->first)) continue;
        positions.push_back(std::make_pair(it->second.value_00,
                                           it->second.value_04));
    }
    return static_cast<int>(positions.size());
}

// IDA_EA: 0x830EA0A
// IDA_NAME: _ZN8CRidable12GetObjectCntEv
// DEMANGLED: CRidable::GetObjectCnt(void)
int CRidable::GetObjectCnt() {
    return static_cast<int>(size());
}

// IDA_EA: 0x82FEB5E
// IDA_NAME: _ZN8CRidable21SetRidableObjectStateEi19eRidableObjectState
// DEMANGLED: CRidable::SetRidableObjectState(int,eRidableObjectState)
int CRidable::SetRidableObjectState(int object_id,
                                    eRidableObjectState requested_state) {
    std::map<int, DungeonRidableObject>::iterator found = find(object_id);
    if (found == end()) {
        return 0;
    }

    int& current_state = found->second.state;
    if (current_state == 0 || current_state == 4 || current_state == 3 ||
        current_state > 4) {
        return 0;
    }

    current_state = static_cast<int>(requested_state);
    return 1;
}

// IDA_EA: 0x85BF228
// IDA_NAME: _ZN13CBattle_Field21SetRidableObjectStateEi19eRidableObjectState
// DEMANGLED: CBattle_Field::SetRidableObjectState(int,eRidableObjectState)
int CBattle_Field::SetRidableObjectState(
    int object_id,
    eRidableObjectState requested_state) {
    // Network ID is a template in the current room, never an internal key.
    return randomized_object_runtime::SetStateInRoom(
        ridable_, object_id, static_cast<int>(requested_state),
        current_position_.first, current_position_.second);
}

bool CBattle_Field::GetRandomizedObjectStateInCurrentRoom(
    int template_id, int kind, int* state) const {
    if (!state) return false;
    bool found = false;
    for (CRidable::const_iterator i = ridable_.begin(); i != ridable_.end(); ++i) {
        const DungeonRidableObject& o = i->second;
        if (o.value_08 == template_id && o.passive_object_type == kind &&
            o.value_00 == current_position_.first && o.value_04 == current_position_.second) {
            if (found) return false;
            *state = o.state;
            found = true;
        }
    }
    return found;
}
int CBattle_Field::CountRandomizedObjectsInState(int template_id, int kind, int state) const {
    int count = 0;
    for (CRidable::const_iterator i = ridable_.begin(); i != ridable_.end(); ++i)
        if (i->second.value_08 == template_id && i->second.passive_object_type == kind &&
            i->second.state == state) ++count;
    return count;
}
