#include "old_game/player/core/premium_equipment_type_level_owner.h"

#include "common/config.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <new>
#include <utility>

namespace WongWork {
namespace {

enum {
    kTailFirstEquipmentType = oldsrv::config::kEquipmentTypeSupportWeapon,
    kTailLastEquipmentType = oldsrv::config::kEquipmentTypeCharm,
    kTailEquipmentTypeCount =
        kTailLastEquipmentType - kTailFirstEquipmentType + 1
};

struct EquipmentTypeLevelTail {
    EquipmentTypeLevelTail() : levels() {
        std::fill(levels, levels + kTailEquipmentTypeCount, 0);
    }

    int levels[kTailEquipmentTypeCount];
};

bool IsTailEquipmentType(int equipment_type) {
    return equipment_type >= kTailFirstEquipmentType &&
           equipment_type <= kTailLastEquipmentType;
}

int TailIndex(int equipment_type) {
    return equipment_type - kTailFirstEquipmentType;
}

}  // namespace

struct PremiumEquipmentTypeLevelOwner::Impl {
    typedef std::map<const CUserPremium*, EquipmentTypeLevelTail> StateMap;

    Impl() : mutex(), states() {}

    mutable std::mutex mutex;
    StateMap states;
};

PremiumEquipmentTypeLevelOwner::PremiumEquipmentTypeLevelOwner()
    : impl_(new (std::nothrow) Impl()) {}

PremiumEquipmentTypeLevelOwner::~PremiumEquipmentTypeLevelOwner() {
    delete impl_;
    impl_ = 0;
}

PremiumEquipmentTypeLevelOwner&
PremiumEquipmentTypeLevelOwner::Instance() {
    // The manager intentionally has process lifetime. CUserPremium instances
    // are pooled and may destruct during other global teardown; their Unbind
    // must never race a destroyed owner.
    static PremiumEquipmentTypeLevelOwner* const owner =
        new PremiumEquipmentTypeLevelOwner();
    return *owner;
}

bool PremiumEquipmentTypeLevelOwner::Bind(
    const CUserPremium* premium) {
    if (!impl_ || !premium) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->states.find(premium) != impl_->states.end()) {
        // Reject a second live binding. Address reuse becomes valid only after
        // the preceding object's D2 has explicitly removed its state.
        return false;
    }
    try {
        return impl_->states.insert(std::make_pair(
            premium, EquipmentTypeLevelTail())).second;
    } catch (...) {
        return false;
    }
}

bool PremiumEquipmentTypeLevelOwner::Clear(
    const CUserPremium* premium) {
    if (!impl_ || !premium) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl::StateMap::iterator found = impl_->states.find(premium);
    if (found == impl_->states.end()) {
        return false;
    }
    std::fill(found->second.levels,
              found->second.levels + kTailEquipmentTypeCount,
              0);
    return true;
}

bool PremiumEquipmentTypeLevelOwner::ApplyMaximum(
    const CUserPremium* premium,
    int equipment_type,
    int level) {
    if (!impl_ || !premium || !IsTailEquipmentType(equipment_type)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl::StateMap::iterator found = impl_->states.find(premium);
    if (found == impl_->states.end()) {
        return false;
    }
    int& destination = found->second.levels[TailIndex(equipment_type)];
    destination = std::max(destination, level);
    return true;
}

bool PremiumEquipmentTypeLevelOwner::Get(
    const CUserPremium* premium,
    int equipment_type,
    int& level) const {
    level = 0;
    if (!impl_ || !premium || !IsTailEquipmentType(equipment_type)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl::StateMap::const_iterator found = impl_->states.find(premium);
    if (found == impl_->states.end()) {
        return false;
    }
    level = found->second.levels[TailIndex(equipment_type)];
    return true;
}

bool PremiumEquipmentTypeLevelOwner::Unbind(
    const CUserPremium* premium) {
    if (!impl_ || !premium) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->states.erase(premium) == 1u;
}

bool PremiumEquipmentTypeLevelOwner::IsBound(
    const CUserPremium* premium) const {
    if (!impl_ || !premium) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->states.find(premium) != impl_->states.end();
}

#if defined(OLDSRV_PREMIUM_EQUIPMENT_TYPE_LEVEL_TESTING)
size_t PremiumEquipmentTypeLevelOwner::GetBindingCountForTesting() const {
    if (!impl_) {
        return 0u;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->states.size();
}
#endif

}  // namespace WongWork
