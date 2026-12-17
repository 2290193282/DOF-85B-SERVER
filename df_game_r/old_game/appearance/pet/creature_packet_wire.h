#ifndef OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_PACKET_WIRE_H_
#define OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_PACKET_WIRE_H_

#include <stdint.h>

namespace user_creature {
namespace packet_wire {

// Command response prefix shared by CMD100/CMD102 creature operations.
template <typename Packet>
int PutCommandError(Packet& packet, int error_code) {
    return packet.put_byte(0) == 1 &&
           packet.put_byte(error_code) == 1;
}

template <typename Packet>
int PutCommandSuccess(Packet& packet) {
    return packet.put_byte(1) == 1;
}

template <typename Packet>
int PutRenameCommandSuccess(Packet& packet,
                            int creature_slot,
                            int rename_mode) {
    return PutCommandSuccess(packet) == 1 &&
           packet.put_short(creature_slot) == 1 &&
           packet.put_byte(rename_mode) == 1;
}

template <typename Packet>
int PutOwnerIdentity(Packet& packet, int owner_unique_id) {
    return packet.put_short(owner_unique_id) == 1;
}

template <typename Packet>
int PutRenameNotification(Packet& packet,
                          int owner_unique_id,
                          const char* name,
                          int name_length) {
    if (!name || name_length < 0) {
        return 0;
    }
    return PutOwnerIdentity(packet, owner_unique_id) == 1 &&
           packet.put_int(name_length) == 1 &&
           packet.put_str(name, name_length) == 1;
}

template <typename Packet>
int PutCreatureState(Packet& packet, int creature_uid, int state) {
    return packet.put_int(creature_uid) == 1 &&
           packet.put_int(state) == 1;
}

// NOTI102: the target client consumes the two item-growth bytes when the
// discriminator is one.
template <typename Packet>
int PutGainExperience(Packet& packet, int experience, bool item_growth) {
    if (item_growth) {
        return packet.put_byte(1) == 1 &&
               packet.put_int(static_cast<int>(
                   static_cast<int16_t>(experience >> 16))) == 1 &&
               packet.put_byte(10) == 1 &&
               packet.put_byte(static_cast<unsigned char>(experience)) == 1;
    }
    return packet.put_byte(0) == 1 && packet.put_int(experience) == 1;
}

template <typename Packet>
int PutGainExperienceNotification(Packet& packet,
                                  int level,
                                  int experience,
                                  bool item_growth) {
    return packet.put_byte(level) == 1 &&
           PutGainExperience(packet, experience, item_growth) == 1;
}

// CN NOTI105 reader @0x00B46CF0 consumes the two item-growth bytes only
// for discriminator 1 (@0x00B46D62), exactly as NOTI102 does.  Keep both
// writers on the same encoding so level/name and later rows stay aligned.
template <typename Packet>
int PutListExperience(Packet& packet, int experience, bool item_growth) {
    return PutGainExperience(packet, experience, item_growth);
}

// NOTI106 widened the evolved creature id to u16.  Keep both fields together
// so the production writer and the focused protocol harness share one owner.
template <typename Packet>
int PutEvolutionIdentity(Packet& packet,
                         int evolved_creature_id,
                         int owner_unique_id) {
    return packet.put_short(evolved_creature_id) == 1 &&
           packet.put_short(owner_unique_id) == 1;
}

// NOTI105 row owner.  Keeping the late name/no-charge fields here is
// important: a failure after the discriminator fields must still abort the
// draft instead of allowing the caller to finalize a truncated row.
template <typename Packet>
int PutCreatureListRow(Packet& packet,
                       int creature_uid,
                       int stomach,
                       int experience,
                       bool item_growth,
                       int level,
                       const char* name,
                       int name_length,
                       int no_charge) {
    if (!name || name_length < 0) {
        return 0;
    }
    return packet.put_int(creature_uid) == 1 &&
           packet.put_byte(stomach) == 1 &&
           PutListExperience(packet, experience, item_growth) == 1 &&
           packet.put_byte(level) == 1 &&
           packet.put_int(name_length) == 1 &&
           packet.put_str(name, name_length) == 1 &&
           packet.put_byte(no_charge) == 1;
}

template <typename Packet>
int FinalizeCreaturePacket(Packet& packet) {
    return packet.finalize(true) != 0 && packet.is_finallized() ? 1 : 0;
}

}  // namespace packet_wire
}  // namespace user_creature

#endif  // OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_PACKET_WIRE_H_
