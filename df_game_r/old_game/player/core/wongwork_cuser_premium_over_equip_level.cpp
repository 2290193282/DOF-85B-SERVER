#include "old_game/player/core/premium_runtime.h"
#include "common/config.h"
#include "old_game/player/core/premium_equipment_type_level_owner.h"

namespace WongWork {

// IDA_EA: 0x84E99FC
// IDA_NAME: _ZNK8WongWork12CUserPremium21GetOverEquipableLevelE18ENUM_EQUIPMENTTYPE
// DEMANGLED: WongWork::CUserPremium::GetOverEquipableLevel(ENUM_EQUIPMENTTYPE)const
int CUserPremium::GetOverEquipableLevel(
    ENUM_EQUIPMENTTYPE equipment_type) const {
    const int type = static_cast<int>(equipment_type);
    if (!oldsrv::config::IsEquipmentTypeInVocabulary(type)) {
        return 0;
    }
    if (type <= oldsrv::config::kEquipmentTypeMagicStone) {
        return over_equipable_level_[type];
    }
    int level = 0;
    if (!PremiumEquipmentTypeLevelOwner::Instance().Get(
            this, type, level)) {
        return 0;
    }
    return level;
}

}  // namespace WongWork
