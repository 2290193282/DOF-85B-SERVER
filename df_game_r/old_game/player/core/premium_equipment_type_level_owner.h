#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_PREMIUM_EQUIPMENT_TYPE_LEVEL_OWNER_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_PREMIUM_EQUIPMENT_TYPE_LEVEL_OWNER_H_

#include <stddef.h>

namespace WongWork {

class CUserPremium;

// Formal ABI-external owner for premium equipment-level types 23..29.  The
// recovered CUserPremium prefix remains frozen through gold_bonus_ at +0x8c0;
// this manager owns only the vocabulary tail that cannot fit that prefix.
// Every live CUserPremium must Bind before InitPremium and Unbind during D2.
class PremiumEquipmentTypeLevelOwner {
public:
    static PremiumEquipmentTypeLevelOwner& Instance();

    bool Bind(const CUserPremium* premium);
    bool Clear(const CUserPremium* premium);
    bool ApplyMaximum(const CUserPremium* premium,
                      int equipment_type,
                      int level);
    bool Get(const CUserPremium* premium,
             int equipment_type,
             int& level) const;
    bool Unbind(const CUserPremium* premium);
    bool IsBound(const CUserPremium* premium) const;

#if defined(OLDSRV_PREMIUM_EQUIPMENT_TYPE_LEVEL_TESTING)
    size_t GetBindingCountForTesting() const;
#endif

private:
    struct Impl;

    PremiumEquipmentTypeLevelOwner();
    ~PremiumEquipmentTypeLevelOwner();
    PremiumEquipmentTypeLevelOwner(
        const PremiumEquipmentTypeLevelOwner&);
    PremiumEquipmentTypeLevelOwner& operator=(
        const PremiumEquipmentTypeLevelOwner&);

    Impl* impl_;
};

}  // namespace WongWork

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_PREMIUM_EQUIPMENT_TYPE_LEVEL_OWNER_H_
