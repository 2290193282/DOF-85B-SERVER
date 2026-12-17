#include "old_game/appearance/knight_shield/knight_shield_runtime.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "core/config/env/environment.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/character/knight/knight_shield_catalog.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/appearance/knight_shield/knight_shield_protocol.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/player/core/cuser.h"

#include <cstring>


namespace knight_shield {
namespace {

typedef DeckOwner::PendingOperation PendingOperation;

bool IsCurrentSession(CUser* user, const PendingOperation& pending) {
    return user && user->GetUID() == pending.user_idx &&
           static_cast<uint32_t>(user->get_acc_id()) == pending.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) == pending.charac_no &&
           static_cast<uint32_t>(user->GetLoginTick()) == pending.login_tick &&
           user->get_charac_job() == kKnightJob &&
           user->getCurCharFirstGrowType() == pending.grow_type;
}

bool IsCatalogDeck(CUser* user, int grow_type, const Deck& deck) {
    if (!user || user->get_charac_job() != kKnightJob ||
        user->getCurCharFirstGrowType() != grow_type ||
        !IsKnightGrowType(grow_type) || !IsCatalogReady() ||
        !IsWellFormedDeck(deck)) {
        return false;
    }
    CCharacList* const character_list =
        G_CDataManager()->get_character_list();
    if (!character_list ||
        !character_list->characters_[kKnightJob]
             .can_use_support_weapon(grow_type) ||
        !character_list->characters_[kKnightJob]
             .is_support_weapon_sub_type_allowed(grow_type, 3)) {
        return false;
    }
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        const int item_id = deck.item_ids[slot];
        if (item_id != 0 &&
            !IsShieldItemForGrowType(item_id, grow_type)) {
            return false;
        }
    }
    return true;
}

bool SendDeckChangeFailure(CUser* user) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    PacketBuf* const destination = response.get();
    if (!destination ||
        !BuildDeckChangeFailure(
            *destination, static_cast<uint8_t>(kDeckChangeRejected))) {
        return false;
    }
    return user->Send(response) == 1;
}

bool SendDeckChangeSuccess(CUser* user, const Deck& deck) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    PacketBuf* const destination = response.get();
    if (!destination || !BuildDeckChangeSuccess(*destination, deck)) {
        return false;
    }
    return user->Send(response) == 1;
}

knight_shield_deck_db::Message MakeMessage(
    const PendingOperation& pending) {
    knight_shield_deck_db::Message message;
    std::memset(&message, 0, sizeof(message));
    message.magic = knight_shield_deck_db::kMessageMagic;
    message.version = knight_shield_deck_db::kMessageVersion;
    message.operation = pending.operation;
    message.result = static_cast<uint8_t>(
        knight_shield_deck_db::kResultRequest);
    message.user_idx = pending.user_idx;
    message.account_id = pending.account_id;
    message.charac_no = pending.charac_no;
    message.server_group = pending.server_group;
    message.login_tick = pending.login_tick;
    message.correlation = pending.correlation;
    message.revision = pending.expected_revision;
    message.deck_grow_type = static_cast<uint8_t>(pending.grow_type);
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        message.item_ids[slot] = pending.deck.item_ids[slot];
    }
    return message;
}

bool QueueOperation(PendingOperation pending) {
    DeckOwner& owner = GetDeckOwner();
    if (!owner.BeginOperation(&pending)) {
        return false;
    }
    const knight_shield_deck_db::Message message = MakeMessage(pending);
    if (!knight_shield_deck_db::DB_KnightShieldDeck::Queue(
            pending.user_idx, message)) {
        owner.EndOperation(pending.user_idx, pending.correlation);
        return false;
    }
    return true;
}

PendingOperation MakeOperation(CUser* user,
                               uint8_t operation,
                               int grow_type,
                               uint32_t expected_revision,
                               const Deck& deck) {
    PendingOperation pending;
    pending.operation = operation;
    pending.user_idx = user->GetUID();
    pending.account_id = static_cast<uint32_t>(user->get_acc_id());
    pending.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    pending.server_group = G_CEnvironment()->get_server_group();
    pending.login_tick = static_cast<uint32_t>(user->GetLoginTick());
    pending.expected_revision = expected_revision;
    pending.grow_type = grow_type;
    pending.deck = deck;
    return pending;
}

bool ResponseMatchesPending(
    const knight_shield_deck_db::Message& response,
    const PendingOperation& pending) {
    return response.magic == knight_shield_deck_db::kMessageMagic &&
           response.version == knight_shield_deck_db::kMessageVersion &&
           response.operation == pending.operation &&
           response.user_idx == pending.user_idx &&
           response.account_id == pending.account_id &&
           response.charac_no == pending.charac_no &&
           response.server_group == pending.server_group &&
           response.login_tick == pending.login_tick &&
           response.correlation == pending.correlation &&
           response.reserved[0] == 0u && response.reserved[1] == 0u &&
           (response.result == knight_shield_deck_db::kResultOk ||
            response.result == knight_shield_deck_db::kResultFailed);
}

Deck ResponseDeck(const knight_shield_deck_db::Message& response) {
    Deck deck;
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        deck.item_ids[slot] = response.item_ids[slot];
    }
    return deck;
}

bool IsZeroDeck(const Deck& deck) {
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        if (deck.item_ids[slot] != 0) {
            return false;
        }
    }
    return true;
}

void ClearEquippedSupportWeapon(CUser* user) {
    CInventory* const inventory = user ? user->getCurCharacInvenW() : 0;
    Inven_Item* const equipped = inventory
        ? inventory->GetEquipmentSlotW(
              oldsrv::config::kEquipmentTypeSupportWeapon)
        : 0;
    if (!equipped) {
        return;
    }
    equipped->reset();
    // Inven_Item::reset preserves the ownership GUID by design.  This slot is
    // a projection of the authoritative deck record, not a separately owned
    // persistent item, so a cleared projection must retain no prior identity.
    equipped->globally_unique_id_.reset();
}

bool PublishEquippedSupportWeapon(CUser* user, const Deck& deck) {
    if (!user || !IsWellFormedDeck(deck)) {
        return false;
    }
    CInventory* const inventory = user->getCurCharacInvenW();
    Inven_Item* const equipped = inventory
        ? inventory->GetEquipmentSlotW(
              oldsrv::config::kEquipmentTypeSupportWeapon)
        : 0;
    if (!equipped) {
        return false;
    }

    const int item_id = deck.item_ids[0];
    if (item_id == 0) {
        ClearEquippedSupportWeapon(user);
        return true;
    }

    CItem* const prototype = G_CDataManager()
        ? G_CDataManager()->find_item(item_id)
        : 0;
    if (!prototype || !prototype->vtable_ ||
        !prototype->vtable_->make_item ||
        !prototype->vtable_->get_item_type ||
        prototype->vtable_->get_item_type(prototype) !=
            oldsrv::config::kEquipmentTypeSupportWeapon) {
        ClearEquippedSupportWeapon(user);
        return false;
    }

    Inven_Item projected;
    projected.item_id_ = item_id;
    prototype->vtable_->make_item(prototype, projected);
    projected.item_id_ = item_id;
    // Deck persistence owns the item identity.  The equipped record is a
    // read-only USERINFO/gameplay projection and must never create a second
    // durable GUID that inventory persistence could mistake for ownership.
    projected.globally_unique_id_.reset();
    *equipped = projected;
    return true;
}

}  // namespace

bool RequestDeckLoad(CUser* user) {
    if (!user || user->get_charac_job() != kKnightJob) {
        ClearEquippedSupportWeapon(user);
        return true;
    }
    const int grow_type = user->getCurCharFirstGrowType();
    if (!IsKnightGrowType(grow_type) || !IsCatalogReady() ||
        user->GetUID() == -1 || user->get_acc_id() <= 0 ||
        user->getCurCharacNo() <= 0 || user->GetLoginTick() <= 0) {
        Deck empty;
        ClearEquippedSupportWeapon(user);
        GetDeckOwner().Erase(
            static_cast<uint32_t>(user->getCurCharacNo()));
        SendDeckNotification(user, empty);
        return false;
    }
    DeckOwner& owner = GetDeckOwner();
    PendingOperation existing;
    if (owner.FindPendingOperation(user->GetUID(), &existing)) {
        if (IsCurrentSession(user, existing)) {
            return false;
        }
        // User indices are reusable. A reply from an older login tick cannot
        // own or block the newly selected character session.
        owner.EndOperation(existing.user_idx, existing.correlation);
    }
    Deck empty;
    ClearEquippedSupportWeapon(user);
    GetDeckOwner().Erase(
        static_cast<uint32_t>(user->getCurCharacNo()));
    const PendingOperation pending = MakeOperation(
        user,
        static_cast<uint8_t>(knight_shield_deck_db::kOperationLoad),
        grow_type,
        0u,
        empty);
    if (!QueueOperation(pending)) {
        ClearEquippedSupportWeapon(user);
        GetDeckOwner().Erase(pending.charac_no);
        SendDeckNotification(user, empty);
        return false;
    }
    return true;
}

void EndDeckSession(CUser* user) {
    ClearEquippedSupportWeapon(user);
    if (!user || user->GetUID() == -1 || user->getCurCharacNo() <= 0 ||
        user->GetLoginTick() <= 0) {
        return;
    }
    const int user_idx = user->GetUID();
    const uint32_t charac_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    const uint32_t login_tick =
        static_cast<uint32_t>(user->GetLoginTick());
    DeckOwner& owner = GetDeckOwner();
    owner.EndPendingSession(user_idx, charac_no, login_tick);
    owner.EraseSession(user_idx, charac_no, login_tick);
}

bool RequestDeckChange(CUser* user, const Deck& candidate) {
    if (!user || user->get_state() <= 2 ||
        user->get_charac_job() != kKnightJob) {
        SendDeckChangeFailure(user);
        return false;
    }
    const int grow_type = user->getCurCharFirstGrowType();
    DeckOwner::Record current;
    if (!IsCatalogDeck(user, grow_type, candidate) ||
        !GetDeckOwner().Find(
            static_cast<uint32_t>(user->getCurCharacNo()), &current) ||
        current.user_idx != user->GetUID() ||
        current.login_tick != static_cast<uint32_t>(user->GetLoginTick()) ||
        current.grow_type != grow_type ||
        GetDeckOwner().HasPendingOperation(user->GetUID())) {
        SendDeckChangeFailure(user);
        return false;
    }

    const PendingOperation pending = MakeOperation(
        user,
        static_cast<uint8_t>(knight_shield_deck_db::kOperationSave),
        grow_type,
        current.revision,
        candidate);
    if (!QueueOperation(pending)) {
        SendDeckChangeFailure(user);
        return false;
    }
    return true;
}

void ApplyDatabaseResult(
    CUser* user,
    const knight_shield_deck_db::Message& response) {
    DeckOwner& owner = GetDeckOwner();
    PendingOperation pending;
    if (!owner.FindPendingOperation(response.user_idx, &pending) ||
        !ResponseMatchesPending(response, pending)) {
        return;
    }
    if (!owner.EndOperation(pending.user_idx, pending.correlation)) {
        return;
    }
    if (!IsCurrentSession(user, pending)) {
        return;
    }

    if (pending.operation == knight_shield_deck_db::kOperationLoad) {
        const Deck stored = ResponseDeck(response);
        if (response.result != knight_shield_deck_db::kResultOk ||
            (response.row_present == 0u &&
             (response.revision != 0u ||
              response.deck_grow_type != pending.grow_type ||
              !IsZeroDeck(stored))) ||
            (response.row_present != 0u &&
             (response.row_present != 1u || response.revision == 0u))) {
            Deck empty;
            ClearEquippedSupportWeapon(user);
            GetDeckOwner().Erase(pending.charac_no);
            SendDeckNotification(user, empty);
            return;
        }

        if ((response.row_present != 0u &&
             response.deck_grow_type != pending.grow_type) ||
            !IsCatalogDeck(user, pending.grow_type, stored)) {
            Deck empty;
            ClearEquippedSupportWeapon(user);
            GetDeckOwner().Erase(pending.charac_no);
            SendDeckNotification(user, empty);
            return;
        }
        if (!GetDeckOwner().Publish(pending.charac_no,
                                    pending.user_idx,
                                    pending.login_tick,
                                    pending.grow_type,
                                    response.revision,
                                    stored) ||
            !PublishEquippedSupportWeapon(user, stored)) {
            Deck empty;
            ClearEquippedSupportWeapon(user);
            GetDeckOwner().Erase(pending.charac_no);
            SendDeckNotification(user, empty);
            return;
        }
        SendDeckNotification(user, stored);
        return;
    }

    if (response.result != knight_shield_deck_db::kResultOk ||
        response.row_present != 1u ||
        response.deck_grow_type != pending.grow_type ||
        response.revision != pending.expected_revision + 1u ||
        !DecksEqual(ResponseDeck(response), pending.deck) ||
        !IsCatalogDeck(user, pending.grow_type, pending.deck)) {
        SendDeckChangeFailure(user);
        return;
    }

    const bool published = GetDeckOwner().Publish(
        pending.charac_no,
        pending.user_idx,
        pending.login_tick,
        pending.grow_type,
        response.revision,
        pending.deck);
    const bool projected = published &&
        PublishEquippedSupportWeapon(user, pending.deck);
    if (!published || !projected) {
        ClearEquippedSupportWeapon(user);
        GetDeckOwner().Erase(pending.charac_no);
        SendDeckChangeFailure(user);
        return;
    }
    if (!SendDeckChangeSuccess(user, pending.deck)) {
        SendDeckNotification(user, pending.deck);
    }
}

bool SendDeckNotification(CUser* user, const Deck& deck) {
    if (!user || !IsWellFormedDeck(deck)) {
        return false;
    }
    PacketGuard notification;
    PacketBuf* const destination = notification.get();
    if (!destination || !BuildDeckInfoNotification(*destination, deck)) {
        return false;
    }
    return user->Send(notification) == 1;
}

}  // namespace knight_shield
