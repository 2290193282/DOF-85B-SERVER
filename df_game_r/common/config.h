#ifndef OLDSRV_COMMON_CONFIG_H_
#define OLDSRV_COMMON_CONFIG_H_

namespace oldsrv {
namespace config {

enum CharacterJobId {
    kCharacterJobSwordman = 0,
    kCharacterJobFighter = 1,
    kCharacterJobGunner = 2,
    kCharacterJobMage = 3,
    kCharacterJobPriest = 4,
    kCharacterJobAtGunner = 5,
    kCharacterJobThief = 6,
    kCharacterJobAtFighter = 7,
    kCharacterJobAtMage = 8,
    kCharacterJobDemonicSwordman = 9,
    kCharacterJobCreatorMage = 10,
    kCharacterJobAtSwordman = 11,
    kCharacterJobKnight = 12,
    kCharacterJobCount = 13,
    kCharacterJobCommon = kCharacterJobCount,
    kCharacterJobInvalid = kCharacterJobCommon,
    kCharacterJobWithCommonCount = kCharacterJobCount + 1
};

inline bool IsPlayableCharacterJob(int character_job) {
    return character_job >= kCharacterJobSwordman &&
           character_job < kCharacterJobCount;
}

enum CharacterCreateEquipmentSlot {
    kCharacterCreateEquipmentWeapon = 0,
    kCharacterCreateEquipmentCoat = 1,
    kCharacterCreateEquipmentPants = 2,
    kCharacterCreateEquipmentCount = 3
};

enum CharacterLevelConfig {
    kCharacterLevelMinimum = 1,
    kCharacterLevelMaximum = 85,
    kCharacterLevelBeforeMaximum = kCharacterLevelMaximum - 1,
    kCharacterLevelCount =
        kCharacterLevelMaximum - kCharacterLevelMinimum + 1,
    kCharacterLevelTableCount = kCharacterLevelMaximum + 1
};

enum CharacterLevelSubsystemConfig {
    kCharacterLevelRevision = 70,
    kTrainingQuestLevelMaximum = 70,
    kTrainingQuestLevelCount =
        kTrainingQuestLevelMaximum - kCharacterLevelMinimum + 1,
    kLevelRewardTableLevelCapacity = 70,
    kFatigueBatterySpecialCharacterLevel = 70,
    kFatigueBatteryMoneyActivationLevelDefault = 70,
    kChannelLevelStatisticMaximum = 70,
    kChannelLevelStatisticCount =
        kChannelLevelStatisticMaximum - kCharacterLevelMinimum + 1
};

enum CharacterJobSubsystemConfig {
    // UnlimitChallenge/level-reward uses its own historical reward groups.
    // This is not the playable-character domain; use kCharacterJobCount for
    // every all-job array, loop, and protocol contract.
    kLevelRewardTableJobCount = 8,
    kLevelRewardTableJobIndexCount = kLevelRewardTableJobCount + 1
};

// premiumlist_new.etc uses definition ids through 109.  This is the PVF
// definition-table extent; it is deliberately separate from the legacy
// per-user premium-state layout embedded in CUser.
enum PremiumDefinitionConfig {
    kPremiumDefinitionTypeMaximum = 109,
    kPremiumDefinitionTypeCount = kPremiumDefinitionTypeMaximum + 1,
    // SPremiumOverEquipableInfo stores a variable-length list in a fixed
    // 0x70-byte record.  This is list capacity, not an equipment-type-indexed
    // table, and therefore remains 27 when the vocabulary grows to 30.
    kPremiumOverEquipableListCapacity = 27
};

// CUserPremium embeds exactly 106 records at IDA +0x000..+0x847.  Record
// zero is a sentinel and only ids 1..105 are valid per-user state.  PVF
// definitions 106..109 remain parseable but require a separate authoritative
// owner before they can be activated for a character.
enum PremiumUserStateConfig {
    kPremiumUserStateTypeMinimum = 1,
    kPremiumUserStateTypeMaximum = 105,
    kPremiumUserStateTypeCount = 106
};

inline bool IsPremiumUserStateType(int premium_type) {
    return premium_type >= kPremiumUserStateTypeMinimum &&
           premium_type <= kPremiumUserStateTypeMaximum;
}

// The target PVF contains a native [weapon avatar] equipment category. The
// client consumes it at slot 10, so the following equipment categories use
// their native shifted values without a compatibility mapping layer.
enum EquipmentTypeConfig {
    kEquipmentTypeHatAvatar = 0,
    kEquipmentTypeHairAvatar = 1,
    kEquipmentTypeFaceAvatar = 2,
    kEquipmentTypeCoatAvatar = 3,
    kEquipmentTypePantsAvatar = 4,
    kEquipmentTypeShoesAvatar = 5,
    kEquipmentTypeBreastAvatar = 6,
    kEquipmentTypeWaistAvatar = 7,
    kEquipmentTypeSkinAvatar = 8,
    kEquipmentTypeAuroraAvatar = 9,
    kEquipmentTypeWeaponAvatar = 10,
    kEquipmentTypeWeapon = 11,
    kEquipmentTypeTitle = 12,
    kEquipmentTypeCoat = 13,
    kEquipmentTypeShoulder = 14,
    kEquipmentTypePants = 15,
    kEquipmentTypeShoes = 16,
    kEquipmentTypeWaist = 17,
    kEquipmentTypeAmulet = 18,
    kEquipmentTypeWrist = 19,
    kEquipmentTypeRing = 20,
    kEquipmentTypeSupport = 21,
    kEquipmentTypeMagicStone = 22,
    kEquipmentTypeSupportWeapon = 23,
    kEquipmentTypeCreature = 24,
    kEquipmentTypeArtifactRed = 25,
    kEquipmentTypeArtifactBlue = 26,
    kEquipmentTypeArtifactGreen = 27,
    kEquipmentTypeNameTag = 28,
    kEquipmentTypeCharm = 29,
    kEquipmentTypeVocabularyCount = 30,
    kEquipmentTypeInvalid = kEquipmentTypeVocabularyCount,
    kEquipmentTypeSkillCoat = 31,

    // The restored CInventory prefix physically owns exactly records 0..26.
    // Only semantic equipment types 0..23 use that prefix; its remaining
    // legacy records stay reserved so every following CInventory offset is
    // unchanged.  Semantic Creature/Artifact types 24..27 are addressed
    // through the creature persistence owner. NameTag and Charm use dedicated
    // policies and are not ordinary equipment slots.
    kEmbeddedEquipmentSlotFirst = kEquipmentTypeHatAvatar,
    kEmbeddedEquipmentSlotLast = 26,
    kEmbeddedEquipmentSlotCount =
        kEmbeddedEquipmentSlotLast - kEmbeddedEquipmentSlotFirst + 1,
    kAddressableEquipmentSlotFirst = kEquipmentTypeHatAvatar,
    kAddressableEquipmentSlotLast = kEquipmentTypeArtifactGreen,
    kAddressableEquipmentSlotCount =
        kAddressableEquipmentSlotLast - kAddressableEquipmentSlotFirst + 1,
    kGenericMutableEquipmentSlotFirst = kEquipmentTypeHatAvatar,
    kGenericMutableEquipmentSlotLast = kEquipmentTypeMagicStone,
    kGenericMutableEquipmentSlotCount =
        kGenericMutableEquipmentSlotLast -
        kGenericMutableEquipmentSlotFirst + 1,

    kAvatarEquipmentTypeFirst = kEquipmentTypeHatAvatar,
    kAvatarEquipmentTypeLast = kEquipmentTypeWeaponAvatar,
    kAvatarEquipmentTypeCount =
        kAvatarEquipmentTypeLast - kAvatarEquipmentTypeFirst + 1,
    kAvatarInventorySlotBase = kAvatarEquipmentTypeCount,

    kOrdinaryEquipmentTypeFirst = kEquipmentTypeWeapon,
    kOrdinaryEquipmentTypeLast = kEquipmentTypeMagicStone,
    kOrdinaryEquipmentTypeCount =
        kOrdinaryEquipmentTypeLast - kOrdinaryEquipmentTypeFirst + 1,
    kOrdinaryEquipmentTypeMask =
        ((1u << kOrdinaryEquipmentTypeCount) - 1u)
        << kOrdinaryEquipmentTypeFirst,

    kCharacterEquipmentTypeFirst = kEquipmentTypeHatAvatar,
    kCharacterEquipmentTypeLast = kEquipmentTypeMagicStone,
    kCharacterEquipmentTypeCount =
        kCharacterEquipmentTypeLast - kCharacterEquipmentTypeFirst + 1,

    kCreatureArtifactEquipmentTypeFirst = kEquipmentTypeCreature,
    kCreatureArtifactEquipmentTypeLast = kEquipmentTypeArtifactGreen,
    kCreatureArtifactEquipmentTypeCount =
        kCreatureArtifactEquipmentTypeLast -
        kCreatureArtifactEquipmentTypeFirst + 1,

    kCharacterViewEquipmentTypeFirst = kEquipmentTypeHatAvatar,
    kCharacterViewEquipmentTypeLast = kEquipmentTypeTitle,
    kCharacterViewEquipmentTypeCount =
        kCharacterViewEquipmentTypeLast -
        kCharacterViewEquipmentTypeFirst + 1
};

inline bool IsEquipmentTypeInVocabulary(int equipment_type) {
    return equipment_type >= kEquipmentTypeHatAvatar &&
           equipment_type < kEquipmentTypeVocabularyCount;
}

inline bool IsEmbeddedEquipmentSlot(int equipment_type) {
    return equipment_type >= kEmbeddedEquipmentSlotFirst &&
           equipment_type <= kEmbeddedEquipmentSlotLast;
}

inline bool IsAddressableEquipmentSlot(int equipment_type) {
    return equipment_type >= kAddressableEquipmentSlotFirst &&
           equipment_type <= kAddressableEquipmentSlotLast;
}

inline bool IsCreatureArtifactEquipmentType(int equipment_type) {
    return equipment_type >= kCreatureArtifactEquipmentTypeFirst &&
           equipment_type <= kCreatureArtifactEquipmentTypeLast;
}

inline bool IsSpecializedEquipmentType(int equipment_type) {
    return equipment_type == kEquipmentTypeNameTag ||
           equipment_type == kEquipmentTypeCharm;
}

// The CN item scripts add legendary as the seventh equipment rarity. Keep
// this domain in one place because upgrade.etc and amplifyitem.etc both index
// fixed arrays by the numeric rarity returned by CItem::get_rarity().
enum EquipmentRarityConfig {
    kEquipmentRarityCommon = 0,
    kEquipmentRarityUncommon = 1,
    kEquipmentRarityRare = 2,
    kEquipmentRarityUnique = 3,
    kEquipmentRarityEpic = 4,
    kEquipmentRarityChronicle = 5,
    kEquipmentRarityLegendary = 6,
    kEquipmentRarityFirst = kEquipmentRarityCommon,
    kEquipmentRarityLast = kEquipmentRarityLegendary,
    kEquipmentRarityCount = kEquipmentRarityLast + 1,
    kEquipmentRarityInvalid = kEquipmentRarityCount,
    kEquipmentRarityAmplifiableFirst = kEquipmentRarityRare
};

// The target client exposes five 56-slot main-inventory pages followed by
// the existing 63-slot jewel page.  Database persistence keeps the official
// split: the primary inventory blob owns slots 0..288 and the jewel blob owns
// slots 289..351.
enum InventoryLayoutConfig {
    kInventoryItemRecordSize = 0x3D,

    kMainInventoryQuickSlotFirst = 3,
    kMainInventoryQuickSlotLast = 8,
    kMainInventoryEquipmentSlotFirst = 9,
    kMainInventoryEquipmentSlotLast = 64,
    kMainInventoryConsumableSlotFirst = 65,
    kMainInventoryConsumableSlotLast = 120,
    kMainInventoryMaterialSlotFirst = 121,
    kMainInventoryMaterialSlotLast = 176,
    kMainInventoryQuestSlotFirst = 177,
    kMainInventoryQuestSlotLast = 232,
    kMainInventoryEtcSlotFirst = 233,
    kMainInventoryEtcSlotLast = 288,
    kMainInventoryJewelSlotFirst = 289,
    kMainInventoryJewelSlotLast = 351,

    kMainInventoryItemCount = 352,
    kMainInventoryLastSlot = kMainInventoryItemCount - 1,
    kMainInventoryPrimaryItemCount = 289,
    kMainInventoryExpandedItemCount =
        kMainInventoryItemCount - kMainInventoryPrimaryItemCount,

    // The DNF12 client receives only the number of avatar slots opened beyond
    // the 105-slot base and adds the base locally.  CN PVF tickets open seven
    // slots per stage for fifteen stages, so the independent persisted value
    // is 0..105 while the accessible avatar table grows from 105 to 210.
    kAvatarInventoryBaseSlotCount = 105,
    kAvatarInventoryMaximumExpansionSlotCount = 105,
    kAvatarInventoryMaximumSlotCount =
        kAvatarInventoryBaseSlotCount +
        kAvatarInventoryMaximumExpansionSlotCount,
    kAvatarInventoryExpansionSlotStep = 7,
    kDefaultAvatarInventoryExpansionSlotCount = 0,
    kAvatarInventoryItemCount = kAvatarInventoryMaximumSlotCount,
    kAvatarInventoryLastSlot = kAvatarInventoryItemCount - 1,
    // CUser embeds the restored 0828 InventoryMemory in the middle of its
    // fixed ABI.  That legacy seed stays at 105 records; CInventory binds the
    // formal 210-record avatar backing owner during SetInventoryMemory.
    kLegacyAvatarInventoryBackingItemCount =
        kAvatarInventoryBaseSlotCount,
    kCreatureInventoryItemCount = 242,
    kCreatureInventoryLastSlot = kCreatureInventoryItemCount - 1,
    // The DB/login creature table keeps its fixed equipment tail at
    // 238..241.  Official semantic types 24..27 project to those records;
    // the fixed packet and SQL payload sizes do not change.
    kCreatureInventoryEquipmentFirst = 238,
    kCreatureInventoryEquipmentLast =
        kCreatureInventoryEquipmentFirst +
        kCreatureArtifactEquipmentTypeCount - 1,
    kCreatureInventoryEquippedCreatureSlot =
        kCreatureInventoryEquipmentFirst,
    kCreatureEquipmentPersistenceOffset =
        kCreatureInventoryEquipmentFirst -
        kCreatureArtifactEquipmentTypeFirst,
    kCargoInventoryItemCount = 152,
    kCargoInventoryLastSlot = kCargoInventoryItemCount - 1,
    kPersistedClearAvatarCount = 11,
    kAvatarDetailItemCount =
        kAvatarEquipmentTypeCount + kAvatarInventoryItemCount,

    kEquippedAvatarAndOrdinaryItemCount =
        kAvatarEquipmentTypeCount + kOrdinaryEquipmentTypeCount,
    kEquipmentTransferItemCount = kEmbeddedEquipmentSlotCount,

    kMainInventoryGrowthItemCount = 40,
    kMainInventoryGrowthByteCount =
        kMainInventoryGrowthItemCount * kInventoryItemRecordSize
};

static_assert(kCreatureInventoryEquipmentLast == kCreatureInventoryLastSlot,
              "0828 creature equipment tail must remain DB slots 238..241");
static_assert(kEquipmentTypeCreature + kCreatureEquipmentPersistenceOffset ==
                  kCreatureInventoryEquippedCreatureSlot,
              "creature semantic type 24 must persist as DB slot 238");
static_assert(kEquipmentTypeArtifactGreen +
                      kCreatureEquipmentPersistenceOffset ==
                  kCreatureInventoryEquipmentLast,
              "green artifact semantic type 27 must persist as DB slot 241");
static_assert(kEmbeddedEquipmentSlotCount == 27,
              "CInventory embedded equipment prefix must stay 27 records");
static_assert(kGenericMutableEquipmentSlotCount == 23,
              "generic equipment mutation must remain semantic slots 0..22");
static_assert(kEquipmentTypeVocabularyCount == 30 &&
                  kEquipmentTypeInvalid == 30 &&
                  kEquipmentTypeSkillCoat == 31,
              "equipment vocabulary ids must match the client mapper");
static_assert(kAvatarInventoryMaximumExpansionSlotCount %
                      kAvatarInventoryExpansionSlotStep ==
                  0,
              "avatar inventory expansion must stay aligned to seven slots");
static_assert(kDefaultAvatarInventoryExpansionSlotCount >= 0 &&
                  kDefaultAvatarInventoryExpansionSlotCount <=
                      kAvatarInventoryMaximumExpansionSlotCount,
              "default avatar expansion must fit the enabled physical range");
static_assert(kDefaultAvatarInventoryExpansionSlotCount %
                      kAvatarInventoryExpansionSlotStep ==
                  0,
              "default avatar expansion must stay aligned to seven slots");

// CMD197 and NOTI173 carry a fixed sequence of 16-bit game options for the
// current CN client.  The runtime object, packet payload and DB persistence
// all use the expanded 0x74-byte extent.  The previous 0x4c-byte value remains
// only as an on-load database migration boundary.
enum GameOptionPayloadConfig {
    kPreviousGameEtcOptionBytes = 0x4c,
    kGameEtcOptionCount = 58,
    kGameEtcOptionBytes = kGameEtcOptionCount * 2,
    kGameEtcOptionDefaultValue = 0x7fff,
    kMaximumCompressedGameEtcOptionBytes =
        kGameEtcOptionBytes + 64
};

enum GameOptionIndex {
    kGameEtcOptionTargetSelectionMode = 36,
    kGameEtcOptionReserved37 = 37
};

static_assert(kPreviousGameEtcOptionBytes <= kGameEtcOptionBytes &&
                  kPreviousGameEtcOptionBytes % 2 == 0 &&
                  kGameEtcOptionBytes % 2 == 0,
              "game ETC-option migration extents must be ordered int16 data");

// Shared by the PVF importer, async DB envelope and persisted claim/ledger
// validators.  Keeping the feature limit here makes an oversized script fail
// during startup instead of creating a permanently unclaimable reward.
enum ReturnUserRewardConfig {
    kReturnUserRewardItemCountMaximum = 1000000
};

}  // namespace config
}  // namespace oldsrv

#endif  // OLDSRV_COMMON_CONFIG_H_
