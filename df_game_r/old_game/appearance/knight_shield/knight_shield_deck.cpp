#include "old_game/appearance/knight_shield/knight_shield_deck.h"

#include <cstring>
#include <map>


namespace knight_shield {

Deck::Deck() : item_ids() {
    std::memset(item_ids, 0, sizeof(item_ids));
}

bool IsKnightGrowType(int grow_type) {
    return grow_type >= kFirstGrowType && grow_type <= kLastGrowType;
}

bool IsWellFormedDeck(const Deck& deck) {
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        if (deck.item_ids[slot] < 0) {
            return false;
        }
    }
    return true;
}

bool DecksEqual(const Deck& lhs, const Deck& rhs) {
    return std::memcmp(lhs.item_ids, rhs.item_ids,
                       sizeof(lhs.item_ids)) == 0;
}

DeckOwner::Record::Record()
    : user_idx(-1), login_tick(0u), grow_type(0), revision(0u), deck() {}

DeckOwner::PendingOperation::PendingOperation()
    : operation(0u),
      user_idx(-1),
      account_id(0u),
      charac_no(0u),
      server_group(0),
      login_tick(0u),
      correlation(0u),
      expected_revision(0u),
      grow_type(0),
      deck() {}

DeckOwner::DeckOwner()
    : records_(), pending_operations_(), next_correlation_(0u) {}

bool DeckOwner::Publish(uint32_t charac_no,
                        int user_idx,
                        uint32_t login_tick,
                        int grow_type,
                        uint32_t revision,
                        const Deck& deck) {
    if (charac_no == 0u || user_idx == -1 || login_tick == 0u ||
        !IsKnightGrowType(grow_type) ||
        !IsWellFormedDeck(deck)) {
        return false;
    }
    Record record;
    record.user_idx = user_idx;
    record.login_tick = login_tick;
    record.grow_type = grow_type;
    record.revision = revision;
    record.deck = deck;
    records_[charac_no] = record;
    return true;
}

bool DeckOwner::EraseSession(int user_idx,
                             uint32_t charac_no,
                             uint32_t login_tick) {
    const RecordMap::iterator found = records_.find(charac_no);
    if (found == records_.end() || found->second.user_idx != user_idx ||
        found->second.login_tick != login_tick) {
        return false;
    }
    records_.erase(found);
    return true;
}

bool DeckOwner::Find(uint32_t charac_no, Record* record) const {
    if (!record || charac_no == 0u) {
        return false;
    }
    const RecordMap::const_iterator found = records_.find(charac_no);
    if (found == records_.end()) {
        return false;
    }
    *record = found->second;
    return true;
}

uint32_t DeckOwner::NextCorrelation() {
    ++next_correlation_;
    if (next_correlation_ == 0u) {
        ++next_correlation_;
    }
    return next_correlation_;
}

bool DeckOwner::BeginOperation(PendingOperation* operation) {
    if (!operation || operation->user_idx == -1 ||
        operation->account_id == 0u || operation->charac_no == 0u ||
        operation->login_tick == 0u || operation->correlation != 0u ||
        !IsKnightGrowType(operation->grow_type) ||
        pending_operations_.find(operation->user_idx) !=
            pending_operations_.end()) {
        return false;
    }
    operation->correlation = NextCorrelation();
    pending_operations_.insert(
        std::make_pair(operation->user_idx, *operation));
    return true;
}

bool DeckOwner::FindPendingOperation(
    int user_idx,
    PendingOperation* operation) const {
    if (!operation || user_idx == -1) {
        return false;
    }
    const PendingOperationMap::const_iterator found =
        pending_operations_.find(user_idx);
    if (found == pending_operations_.end()) {
        return false;
    }
    *operation = found->second;
    return true;
}

bool DeckOwner::HasPendingOperation(int user_idx) const {
    return user_idx != -1 &&
           pending_operations_.find(user_idx) != pending_operations_.end();
}

bool DeckOwner::EndOperation(int user_idx, uint32_t correlation) {
    const PendingOperationMap::iterator found =
        pending_operations_.find(user_idx);
    if (found == pending_operations_.end() || correlation == 0u ||
        found->second.correlation != correlation) {
        return false;
    }
    pending_operations_.erase(found);
    return true;
}

bool DeckOwner::EndPendingSession(int user_idx,
                                  uint32_t charac_no,
                                  uint32_t login_tick) {
    const PendingOperationMap::iterator found =
        pending_operations_.find(user_idx);
    if (found == pending_operations_.end() ||
        found->second.charac_no != charac_no ||
        found->second.login_tick != login_tick) {
        return false;
    }
    pending_operations_.erase(found);
    return true;
}

void DeckOwner::Erase(uint32_t charac_no) {
    records_.erase(charac_no);
}

void DeckOwner::Clear() {
    records_.clear();
    pending_operations_.clear();
    // Do not recycle correlations while the process is alive: a delayed
    // database reply from before Clear must not match newly queued work.
}

DeckOwner& GetDeckOwner() {
    static DeckOwner owner;
    return owner;
}

}  // namespace knight_shield
