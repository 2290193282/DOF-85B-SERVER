#include "old_game/economy/inventory/inventory.h"

#include <stdint.h>

namespace {

enum CargoTransportPersistencePhase {
    kCargoTransportPersistenceIdle = 0,
    kCargoTransportPersistenceWaitingReset = 1,
    kCargoTransportPersistenceApplying = 2,
    kCargoTransportPersistenceWaitingCompensation = 3,
    kCargoTransportPersistenceWaitingProof = 4,
};

const uint32_t kCargoTransportCorrelationMask = 0x0fffffffu;
const uint32_t kCargoTransportPhaseMask = 0xe0000000u;
const unsigned int kCargoTransportPhaseShift = 29u;

uint32_t CargoTransportPhase(uint32_t state) {
    return (state & kCargoTransportPhaseMask) >>
           kCargoTransportPhaseShift;
}

uint32_t CargoTransportPhaseBits(CargoTransportPersistencePhase phase) {
    return static_cast<uint32_t>(phase) << kCargoTransportPhaseShift;
}

}  // namespace

// IDA_EA: 0x822F012
// IDA_NAME: _ZN13CAccountCargo11GetCapacityEv
// DEMANGLED: CAccountCargo::GetCapacity(void)
int CAccountCargo::GetCapacity() {
    return static_cast<int>(capacity_);
}

// IDA_EA: 0x8695A0C
// IDA_NAME: _ZN13CAccountCargo7IsAlterEv
// DEMANGLED: CAccountCargo::IsAlter(void)
int CAccountCargo::IsAlter() {
    return static_cast<int>(persistence_state_ & 1u);
}

// IDA_EA: 0x844DC16
// IDA_NAME: _ZN13CAccountCargo9SetStableEv
// DEMANGLED: CAccountCargo::SetStable(void)
CAccountCargo* CAccountCargo::SetStable() {
    persistence_state_ &= ~1u;
    return this;
}

bool CAccountCargo::BeginCargoTransportPersistence(uint32_t correlation) {
    // One account-cargo persistence transaction may own this session object.
    if (correlation == 0u ||
        correlation > kCargoTransportCorrelationMask ||
        persistence_state_ != 0u) {
        return false;
    }
    persistence_state_ =
        (correlation << 1) |
        CargoTransportPhaseBits(kCargoTransportPersistenceWaitingReset);
    return true;
}

bool CAccountCargo::ClaimCargoTransportPersistence(uint32_t correlation) {
    if (!OwnsCargoTransportPersistence(correlation) ||
        CargoTransportPhase(persistence_state_) !=
            kCargoTransportPersistenceWaitingReset) {
        return false;
    }
    persistence_state_ =
        (persistence_state_ & ~kCargoTransportPhaseMask) |
        CargoTransportPhaseBits(kCargoTransportPersistenceApplying);
    return true;
}

bool CAccountCargo::WaitCargoTransportCompensation(
    uint32_t correlation) {
    if (!OwnsCargoTransportPersistence(correlation) ||
        CargoTransportPhase(persistence_state_) !=
            kCargoTransportPersistenceApplying) {
        return false;
    }
    persistence_state_ =
        (persistence_state_ & ~kCargoTransportPhaseMask) |
        CargoTransportPhaseBits(
            kCargoTransportPersistenceWaitingCompensation);
    return true;
}

bool CAccountCargo::WaitCargoTransportPersistenceProof(
    uint32_t correlation) {
    if (!OwnsCargoTransportPersistence(correlation) ||
        CargoTransportPhase(persistence_state_) !=
            kCargoTransportPersistenceApplying) {
        return false;
    }
    persistence_state_ =
        (persistence_state_ & ~kCargoTransportPhaseMask) |
        CargoTransportPhaseBits(kCargoTransportPersistenceWaitingProof);
    return true;
}

bool CAccountCargo::HasCargoTransportPersistence() const {
    return ((persistence_state_ >> 1) &
            kCargoTransportCorrelationMask) != 0u &&
           CargoTransportPhase(persistence_state_) !=
               kCargoTransportPersistenceIdle;
}

bool CAccountCargo::CanCargoTransportPersistSnapshots() const {
    return HasCargoTransportPersistence() &&
           CargoTransportPhase(persistence_state_) ==
               kCargoTransportPersistenceApplying;
}

bool CAccountCargo::IsWaitingCargoTransportReset() const {
    return HasCargoTransportPersistence() &&
           CargoTransportPhase(persistence_state_) ==
               kCargoTransportPersistenceWaitingReset;
}

bool CAccountCargo::IsWaitingCargoTransportCompensation() const {
    return HasCargoTransportPersistence() &&
           CargoTransportPhase(persistence_state_) ==
               kCargoTransportPersistenceWaitingCompensation;
}

bool CAccountCargo::IsWaitingCargoTransportPersistenceProof() const {
    return HasCargoTransportPersistence() &&
           CargoTransportPhase(persistence_state_) ==
               kCargoTransportPersistenceWaitingProof;
}

bool CAccountCargo::OwnsCargoTransportPersistence(
    uint32_t correlation) const {
    return correlation != 0u &&
           correlation <= kCargoTransportCorrelationMask &&
           ((persistence_state_ >> 1) &
            kCargoTransportCorrelationMask) == correlation;
}

bool CAccountCargo::EndCargoTransportPersistence(uint32_t correlation) {
    if (!OwnsCargoTransportPersistence(correlation)) return false;
    persistence_state_ &= 1u;
    return true;
}

void CAccountCargo::ResetCargoTransportPersistence() {
    persistence_state_ &= 1u;
}
