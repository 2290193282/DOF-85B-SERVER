#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/appearance/pet/creature.h"

#include <cstring>
#include <utility>

namespace WongWork {

namespace {

typedef std::map<int, Avatar_Item*> AvatarItemMap;

bool CloneAvatarItemMap(const AvatarItemMap& source, AvatarItemMap& target) {
    for (AvatarItemMap::const_iterator entry = source.begin();
         entry != source.end();
         ++entry) {
        if (!entry->second) {
            return false;
        }

        Avatar_Item* const clone = CAvatarItemMgr::m_AvatarItemPool.Acquire();
        if (!clone) {
            return false;
        }
        *clone = *entry->second;

        try {
            const std::pair<AvatarItemMap::iterator, bool> inserted =
                target.insert(std::make_pair(entry->first, clone));
            if (!inserted.second) {
                clone->init();
                CAvatarItemMgr::m_AvatarItemPool.Free(clone);
                return false;
            }
        } catch (...) {
            clone->init();
            CAvatarItemMgr::m_AvatarItemPool.Free(clone);
            throw;
        }
    }
    return true;
}

bool AvatarItemMapsEqual(const AvatarItemMap& first,
                         const AvatarItemMap& second) {
    if (first.size() != second.size()) {
        return false;
    }
    AvatarItemMap::const_iterator left = first.begin();
    AvatarItemMap::const_iterator right = second.begin();
    for (; left != first.end(); ++left, ++right) {
        if (left->first != right->first || !left->second || !right->second ||
            std::memcmp(left->second,
                        right->second,
                        sizeof(Avatar_Item)) != 0) {
            return false;
        }
    }
    return true;
}

}  // namespace

// IDA_EA: 0x822D22C
// IDA_NAME: _ZN8WongWork14CAvatarItemMgrC2Ev
// DEMANGLED: WongWork::CAvatarItemMgr::CAvatarItemMgr(void)
CAvatarItemMgr::CAvatarItemMgr() {
    Reset();
}

// IDA_EA: 0x869937C
// IDA_NAME: _ZN8WongWork14CAvatarItemMgrC2ERKS0_
// DEMANGLED: WongWork::CAvatarItemMgr::CAvatarItemMgr(WongWork::CAvatarItemMgr const&)
CAvatarItemMgr::CAvatarItemMgr(const CAvatarItemMgr& other)
    : assigned_items_(),
      wait_assign_items_(),
      next_temp_key_(1),
      default_emblem_(),
      default_emblem_alignment_(0),
      emblem_reduce_rates_(),
      pending_endurance_() {
    default_emblem_.init();
    // ABI-compatible copy construction cannot report pool exhaustion.  It is
    // deep and ownership-safe, but transactional callers must use the bool
    // copy_transaction_state_from() entry point and check its result.
    (void)copy_transaction_state_from(other);
}

// IDA_EA: 0x822D2E0
// IDA_NAME: _ZN8WongWork14CAvatarItemMgrD2Ev
// DEMANGLED: WongWork::CAvatarItemMgr::~CAvatarItemMgr(void)
CAvatarItemMgr::~CAvatarItemMgr() {
    Reset();
}

// IDA_EA: 0x869D692
// IDA_NAME: _ZN8WongWork14CAvatarItemMgraSERKS0_
// DEMANGLED: WongWork::CAvatarItemMgr::operator=(WongWork::CAvatarItemMgr const&)
CAvatarItemMgr& CAvatarItemMgr::operator=(const CAvatarItemMgr& other) {
    (void)copy_transaction_state_from(other);
    return *this;
}

bool CAvatarItemMgr::copy_transaction_state_from(
    const CAvatarItemMgr& other) {
    if (this == &other) {
        return true;
    }

    CAvatarItemMgr prepared;
    try {
        prepared.next_temp_key_ = other.next_temp_key_;
        prepared.default_emblem_ = other.default_emblem_;
        prepared.default_emblem_alignment_ =
            other.default_emblem_alignment_;
        prepared.emblem_reduce_rates_ = other.emblem_reduce_rates_;
        prepared.pending_endurance_ = other.pending_endurance_;
        if (!CloneAvatarItemMap(other.assigned_items_,
                                prepared.assigned_items_) ||
            !CloneAvatarItemMap(other.wait_assign_items_,
                                prepared.wait_assign_items_)) {
            return false;
        }
    } catch (...) {
        // The prepared owner releases every acquired pool record.  The live
        // manager has not been touched, preserving a strong failure guarantee.
        return false;
    }

    swap_transaction_state(prepared);
    return true;
}

bool CAvatarItemMgr::transaction_state_equals(
    const CAvatarItemMgr& other) const {
    return next_temp_key_ == other.next_temp_key_ &&
           default_emblem_alignment_ == other.default_emblem_alignment_ &&
           std::memcmp(&default_emblem_,
                       &other.default_emblem_,
                       sizeof(default_emblem_)) == 0 &&
           emblem_reduce_rates_ == other.emblem_reduce_rates_ &&
           pending_endurance_ == other.pending_endurance_ &&
           AvatarItemMapsEqual(assigned_items_, other.assigned_items_) &&
           AvatarItemMapsEqual(wait_assign_items_, other.wait_assign_items_);
}

void CAvatarItemMgr::swap_transaction_state(CAvatarItemMgr& other) {
    assigned_items_.swap(other.assigned_items_);
    wait_assign_items_.swap(other.wait_assign_items_);
    std::swap(next_temp_key_, other.next_temp_key_);
    std::swap(default_emblem_, other.default_emblem_);
    std::swap(default_emblem_alignment_,
              other.default_emblem_alignment_);
    emblem_reduce_rates_.swap(other.emblem_reduce_rates_);
    pending_endurance_.swap(other.pending_endurance_);
}

// IDA_EA: 0x82F9AE4
// IDA_NAME: _ZN8WongWork14CAvatarItemMgr5ResetEv
// DEMANGLED: WongWork::CAvatarItemMgr::Reset(void)
int CAvatarItemMgr::Reset() {
    // IDA +48 is the next temporary avatar key; the original resets it before
    // checking the two item maps, even on the empty fast path.
    next_temp_key_ = 1;
    const int result = assigned_items_.empty() && wait_assign_items_.empty();
    if (!result) {
        // Registered items receive their own reset before returning to the
        // Avatar_Item pool. Waiting-assignment entries only return to that
        // pool, exactly as in the original two-loop body.
        for (std::map<int, Avatar_Item*>::iterator it = assigned_items_.begin();
             it != assigned_items_.end(); ++it) {
            if (it->second) {
                it->second->init();
                m_AvatarItemPool.Free(it->second);
            }
        }
        for (std::map<int, Avatar_Item*>::iterator it =
                 wait_assign_items_.begin();
             it != wait_assign_items_.end(); ++it) {
            if (it->second) {
                m_AvatarItemPool.Free(it->second);
            }
        }

        assigned_items_.clear();
        wait_assign_items_.clear();
        default_emblem_.init();
        emblem_reduce_rates_.clear();
        pending_endurance_.clear();
    }
    return result;
}

}  // namespace WongWork
