#ifndef OLDSRV_DUNGEON_STAMINA_RECOVERY_H_
#define OLDSRV_DUNGEON_STAMINA_RECOVERY_H_

class CUser;


namespace dungeon_stamina_recovery {

enum { kRecoveryPotionItem = 10087825 };

// Read only the selected character's server-owned, absolute-expiry effect
// list. Carrying a bottle or having its cooldown is not an active drug effect.
bool HasActivePotion(CUser* user);
// Does not consume another item or a contract charge. A committed character
// recovery is retained if the subsequent notification cannot be delivered.
bool RecoverFromPotion(CUser* user);

}  // namespace dungeon_stamina_recovery

#endif  // OLDSRV_DUNGEON_STAMINA_RECOVERY_H_
