#include "old_game/social/guild/guild_double_check_dispatchers.h"

#include <cstring>
#include <map>
#include <stdint.h>
#include <string>

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/slang_filter.h"
#include "old_game/social/guild/guild_create_wire.h"
#include "old_game/social/guild/guild_create_transaction.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "old_game/social/guild/guild_url_validation.h"
#include "infra/security/policy/packet_dispatcher_guard.h"
#include "infra/security/policy/restrict_inputting_name.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/guild_parameter_script.h"
#include "old_data/db/legacy_dispatch/db_final_refill_exact27.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/log/format/log_manager.h"

namespace {

struct PendingGuildCreateDuplicateChecks {


  PendingGuildCreateDuplicateChecks()
      : account_id(0), charac_no(0), name_pending(false), address_pending(false),
        name_candidate_valid(false), address_candidate_valid(false) {
    std::memset(name, 0, sizeof(name));
    std::memset(address, 0, sizeof(address));
  }


  uint32_t account_id;
  uint32_t charac_no;
  bool name_pending;
  bool address_pending;
  bool name_candidate_valid;
  bool address_candidate_valid;
  char name[23];
  char address[13];
};


Mutex& GuildCreateTransactionMutex() {
  static Mutex mutex;
  return mutex;
}


std::map<int, PendingGuildCreateDuplicateChecks>& PendingGuildCreateDuplicateCheckStates() {
  static std::map<int, PendingGuildCreateDuplicateChecks> pending_checks;
  return pending_checks;
}


bool IsPendingDuplicateCheckOwner(const PendingGuildCreateDuplicateChecks& pending, CUser* user) {
  return user && pending.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
         pending.charac_no == static_cast<uint32_t>(user->getCurCharacNo());
}


bool HasPendingDuplicateCheck(const PendingGuildCreateDuplicateChecks& pending) {
  return pending.name_pending || pending.address_pending;
}


bool SendGuildCreateCommandStatus(CUser* user,
                                  int command_id,
                                  bool success,
                                  unsigned char error_code) {
  if (!user) {
    return false;
  }
  PacketGuard response;
  if (!oldsrv::guild_create_wire::PutCommandStatus(response, command_id, success, error_code) ||
      !oldsrv::guild_create_wire::Finalize(response)) {
    return false;
  }
  return user->Send(response) == 1;
}


bool SendGuildCreateMoneyUpdate(CUser* user) {
  if (!user || !user->getCurCharacInvenR()) {
    return false;
  }

  PacketGuard packet;
  if (packet.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST) == 0 || packet.put_byte(0) == 0 ||
      packet.put_short(1) == 0 ||
      user->getCurCharacInvenR()->MakeItemPacket(static_cast<INVEN_TYPE>(1), 0, packet) != 1 ||
      !oldsrv::guild_create_wire::Finalize(packet)) {
    return false;
  }
  return user->Send(packet) == 1;
}


CGuildServerProxy* ResolveGuildCreateProxy(CUser* user) {
  return user && GlobalData::s_guild_proxy_mgr
             ? GlobalData::s_guild_proxy_mgr->GetServerProxy(
                   static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()))
             : 0;
}


template <typename Request>


bool QueueGuildDuplicateCheck(CUser* user, int signal, const char* text, size_t text_length) {
  if (!user || !text || text_length == 0u || text_length >= sizeof(Request) ||
      !GlobalData::s_stream_pool || !GlobalData::s_msgq_mgr) {
    return false;
  }

  Stream* const stream = GlobalData::s_stream_pool->Acquire("PacketDispatcher_Impl_1.cpp",
                                                            signal == 0xEB ? 41885 : 41937);
  if (!stream) {
    return false;
  }
  CStreamGuard guard(stream, true);
  *guard << signal;
  *guard << user->GetUID();
  Request* const request = guard->GetInBuffer<Request>();
  if (!request) {
    return false;
  }
  std::memset(request, 0, sizeof(*request));
  std::memcpy(reinterpret_cast<char*>(request), text, text_length);
  return GlobalData::s_msgq_mgr->put(MsgQueueMgr::DB_Q, guard) == 1;
}


} // namespace

namespace oldsrv {
namespace guild_create_transaction {


bool BeginDuplicateCheck(CUser* user,
                         GuildCreateDuplicateCheckField field,
                         const char* candidate,
                         size_t candidate_length) {
  const size_t capacity = field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? 23u : 13u;
  if (!user || !candidate || candidate_length == 0u || candidate_length >= capacity ||
      (field != GUILD_CREATE_DUPLICATE_CHECK_NAME &&
       field != GUILD_CREATE_DUPLICATE_CHECK_ADDRESS)) {
    return false;
  }

  MutexGuard lock(&GuildCreateTransactionMutex());
  std::map<int, PendingGuildCreateDuplicateChecks>& pending_checks =
      PendingGuildCreateDuplicateCheckStates();
  std::map<int, PendingGuildCreateDuplicateChecks>::iterator found =
      pending_checks.find(user->GetUID());
  if (found != pending_checks.end() && !IsPendingDuplicateCheckOwner(found->second, user)) {
    // The DB reply is routed only by UID.  Never reuse a live UID lane for
    // another character until its old one-byte reply has drained.
    return false;
  }

  PendingGuildCreateDuplicateChecks& pending = pending_checks[user->GetUID()];
  pending.account_id = static_cast<uint32_t>(user->get_acc_id());
  pending.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
  bool* const in_flight =
      field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? &pending.name_pending : &pending.address_pending;
  bool* const candidate_valid = field == GUILD_CREATE_DUPLICATE_CHECK_NAME
                                    ? &pending.name_candidate_valid
                                    : &pending.address_candidate_valid;
  char* const stored_candidate =
      field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? pending.name : pending.address;
  if (*in_flight) {
    return false;
  }
  std::memset(stored_candidate, 0, capacity);
  std::memcpy(stored_candidate, candidate, candidate_length);
  *in_flight = true;
  *candidate_valid = true;
  return true;
}


void CancelDuplicateCheck(CUser* user,
                          GuildCreateDuplicateCheckField field,
                          const char* candidate) {
  if (!user || !candidate ||
      (field != GUILD_CREATE_DUPLICATE_CHECK_NAME &&
       field != GUILD_CREATE_DUPLICATE_CHECK_ADDRESS)) {
    return;
  }
  MutexGuard lock(&GuildCreateTransactionMutex());
  std::map<int, PendingGuildCreateDuplicateChecks>& pending_checks =
      PendingGuildCreateDuplicateCheckStates();
  std::map<int, PendingGuildCreateDuplicateChecks>::iterator found =
      pending_checks.find(user->GetUID());
  if (found == pending_checks.end() || !IsPendingDuplicateCheckOwner(found->second, user)) {
    return;
  }

  const size_t capacity = field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? 23u : 13u;
  bool* const in_flight = field == GUILD_CREATE_DUPLICATE_CHECK_NAME
                              ? &found->second.name_pending
                              : &found->second.address_pending;
  bool* const candidate_valid = field == GUILD_CREATE_DUPLICATE_CHECK_NAME
                                    ? &found->second.name_candidate_valid
                                    : &found->second.address_candidate_valid;
  char* const stored_candidate =
      field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? found->second.name : found->second.address;
  if (*in_flight &&
      (!*candidate_valid || std::memcmp(stored_candidate, candidate, capacity) == 0)) {
    *in_flight = false;
    *candidate_valid = false;
    std::memset(stored_candidate, 0, capacity);
  }
  if (!HasPendingDuplicateCheck(found->second)) {
    pending_checks.erase(found);
  }
}


bool ConsumeDuplicateCheck(CUser* user,
                           GuildCreateDuplicateCheckField field,
                           const char* current_candidate) {
  if (!user || (field != GUILD_CREATE_DUPLICATE_CHECK_NAME &&
                field != GUILD_CREATE_DUPLICATE_CHECK_ADDRESS)) {
    return false;
  }
  MutexGuard lock(&GuildCreateTransactionMutex());
  std::map<int, PendingGuildCreateDuplicateChecks>& pending_checks =
      PendingGuildCreateDuplicateCheckStates();
  std::map<int, PendingGuildCreateDuplicateChecks>::iterator found =
      pending_checks.find(user->GetUID());
  if (found == pending_checks.end()) {
    return false;
  }

  const size_t capacity = field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? 23u : 13u;
  bool* const in_flight = field == GUILD_CREATE_DUPLICATE_CHECK_NAME
                              ? &found->second.name_pending
                              : &found->second.address_pending;
  bool* const candidate_valid = field == GUILD_CREATE_DUPLICATE_CHECK_NAME
                                    ? &found->second.name_candidate_valid
                                    : &found->second.address_candidate_valid;
  char* const stored_candidate =
      field == GUILD_CREATE_DUPLICATE_CHECK_NAME ? found->second.name : found->second.address;
  const bool matches = *in_flight && *candidate_valid &&
                       IsPendingDuplicateCheckOwner(found->second, user) && current_candidate &&
                       std::memcmp(stored_candidate, current_candidate, capacity) == 0;
  *in_flight = false;
  *candidate_valid = false;
  std::memset(stored_candidate, 0, capacity);
  if (!HasPendingDuplicateCheck(found->second)) {
    pending_checks.erase(found);
  }
  return matches;
}


void ResetPendingDuplicateChecks(CUser* user) {
  if (!user) {
    return;
  }
  MutexGuard lock(&GuildCreateTransactionMutex());
  std::map<int, PendingGuildCreateDuplicateChecks>& pending_checks =
      PendingGuildCreateDuplicateCheckStates();
  std::map<int, PendingGuildCreateDuplicateChecks>::iterator found =
      pending_checks.find(user->GetUID());
  if (found == pending_checks.end()) {
    return;
  }
  // Preserve occupied lanes as tombstones.  Because 0xEB/0xEC do not echo
  // a nonce/candidate, a fresh request may not reuse the lane until the old
  // reply arrives and ConsumeDuplicateCheck drains it.
  if (found->second.name_pending) {
    found->second.name_candidate_valid = false;
    std::memset(found->second.name, 0, sizeof(found->second.name));
  }
  if (found->second.address_pending) {
    found->second.address_candidate_valid = false;
    std::memset(found->second.address, 0, sizeof(found->second.address));
  }
}


} // namespace guild_create_transaction
} // namespace oldsrv

// IDA_EA: 0x8595C2C
// IDA_NAME: _ZN31Dispatcher_CallGuildCreateRightC2Ev


Dispatcher_CallGuildCreateRight::Dispatcher_CallGuildCreateRight() {
}


// IDA_EA: 0x824337E / 0x82433AE


Dispatcher_CallGuildCreateRight::~Dispatcher_CallGuildCreateRight() {
}


// IDA_EA: 0x81FFCC2
// IDA_NAME: _ZN31Dispatcher_CallGuildCreateRight12dispatch_sigEP5CUserR9PacketBuf


int Dispatcher_CallGuildCreateRight::dispatch_sig(CUser* user, PacketBuf& packet) {
  static const char kSignature[] =
      "virtual int Dispatcher_CallGuildCreateRight::dispatch_sig(CUser*, PacketBuf&)";

  // CMD68 has an empty request body in the official 0828 contract.  Reject
  // any target-client tail rather than silently accepting a future layout.
  if (!packet.is_business_read_complete()) {
    return LineFunc(37873, kSignature, 0, 0);
  }
  if (!user || user->get_state() <= 2 || !user->getCurCharacR()) {
    return LineFunc(37876, kSignature, 0, 0);
  }

  ServiceRestrictManager* const restrict_manager = ARAD::Singleton<ServiceRestrictManager>::Get();
  if (!restrict_manager || !GlobalData::s_pSecuProtectionField) {
    return 0;
  }
  if (restrict_manager->isRestricted(user, RestrictCategory::AuthMobile, 28)) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 209u);
    return 0;
  }

  const int security_error =
      GlobalData::s_pSecuProtectionField->Check(user, static_cast<SECURITY_PROTCTION>(6));
  if (security_error != 0) {
    SendGuildCreateCommandStatus(user,
                                 ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT,
                                 false,
                                 static_cast<unsigned char>(security_error));
    return 0;
  }

  char* const guild_name_text = user->getCreateGuildName();
  char* const guild_address = user->getCreateGuildAddr();
  CSyncSlangFilter* const slang_filter = CSyncSlangFilter::GetInstance();
  CDataManager* const data_manager = G_CDataManager();
  if (!guild_name_text || !guild_address || !slang_filter || !data_manager) {
    return 0;
  }

  const std::string guild_name(guild_name_text);
  if (restrict_inputting_name::isClientStrInUnicodeRange(guild_name.c_str()) != 1 ||
      slang_filter->HasSlangName(guild_name) != 0 ||
      (slang_filter->HasSlang(guild_name) == 0 &&
       data_manager->hasSpecialCharacter(guild_name.c_str()) != 0)) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 159u);
    return 0;
  }

  if (user->get_charac_guildkey() != 0 || user->get_guild_create_right() == 2) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 32u);
    return 0;
  }
  if (user->isSetGuildCreateFlag(2) != 1) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 109u);
    return 0;
  }
  if (user->isSetGuildCreateFlag(4) != 1) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 113u);
    return 0;
  }

  const GuildParameterScript* const parameters = data_manager->GetGuildParameterScriptForBuild();
  CInventory* const inventory = user->getCurCharacInvenW();
  CGuildServerProxy* const guild_proxy = ResolveGuildCreateProxy(user);
  if (!parameters || !inventory || !guild_proxy) {
    return 0;
  }
  if (oldsrv::guild_create_transaction::HasPendingDebit(user)) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 32u);
    return 0;
  }
  const int guild_create_cost = parameters->guild_create_cost;
  if (guild_create_cost < 0 || inventory->get_money() < guild_create_cost) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 31u);
    return 0;
  }

  const int previous_create_right = user->get_guild_create_right();
  if (!oldsrv::guild_create_transaction::Prepare(
          user, guild_create_cost, previous_create_right, guild_name_text, guild_name.size())) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 32u);
    return 0;
  }

  // Prepare the owner/route journal before the first economic mutation.
  // A debit can therefore never exist without a recovery record.
  {
    // No typed guild outcome or second create request may interleave the
    // external debit and its DEBITED journal commit.
    oldsrv::guild_create_transaction::GuildCreatePublicationGuard debit_commit;
    if (inventory->use_money(guild_create_cost, static_cast<eMoneySubReason>(11), true) != 1) {
      oldsrv::guild_create_transaction::CancelPrepared(user);
      SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT, false, 31u);
      return 0;
    }
    if (!oldsrv::guild_create_transaction::MarkDebited(user)) {
      // The debit is known to have happened, but PREPARED itself is not
      // sufficient refund authority.  Preserve a reconcile-only record;
      // never turn this internal invariant failure into minted money.
      oldsrv::guild_create_transaction::MarkDebitCommitUncertain(user);
      return 0;
    }
  }

  if (user->get_charac_guildkey() != 0) {
    // A generic authoritative 0x040B may legally arrive during the local
    // prepare/debit window.  It is not evidence for this create request,
    // but it invalidates the key-zero precondition before any remote send.
    oldsrv::guild_create_transaction::MarkDefiniteSendRejected(user);
    oldsrv::guild_create_transaction::ReconcileDeferredResult(user);
    return 0;
  }

  // Match the official commit order: persist create_right before transport,
  // while the separate debit journal remains the sole refund authority.
  user->set_guild_create_right(1);
  user->UpdateData();
  bool request_accepted_or_uncertain = false;
  {
    // Serialize the final key-zero check and transport append against the
    // complete 0x040B transition handler.  No journal mutex is held while
    // calling the guild transport.
    oldsrv::guild_create_transaction::GuildCreatePublicationGuard request_attempt;
    if (user->get_charac_guildkey() != 0 ||
        !oldsrv::guild_create_transaction::MarkRequestAttempted(user)) {
      oldsrv::guild_create_transaction::MarkDefiniteSendRejected(user);
    } else if (guild_proxy->SendGuildCreate(static_cast<unsigned int>(user->getCurCharacNo()),
                                            guild_name_text,
                                            guild_address) != 1) {
      // SendGuildCreate returns zero only when it proved disconnection
      // before attempting to append the request.  Once attempted, every
      // transport result is accepted/uncertain.
      oldsrv::guild_create_transaction::MarkDefiniteSendRejected(user);
    } else {
      oldsrv::guild_create_transaction::MarkRequestAcceptedOrUncertain(user);
      request_accepted_or_uncertain = true;
    }
  }
  if (!request_accepted_or_uncertain) {
    oldsrv::guild_create_transaction::ReconcileDeferredResult(user);
    return 0;
  }

  SendGuildCreateMoneyUpdate(user);
  user->resetGuildCreateFlag();
  user->resetTempGuildNameAddr();
  return 0;
}


// IDA_EA: 0x81FFBDE
// IDA_NAME: _ZN31Dispatcher_CallGuildCreateRight28send_packet_guildcreaterightEP5CUserh


void Dispatcher_CallGuildCreateRight::send_packet_guildcreateright(CUser* user,
                                                                   unsigned char result) {
  (void)result;
  SendGuildCreateMoneyUpdate(user);
}


// IDA_EA: 0x8233580


int Dispatcher_CallGuildCreateRight::read(PacketBuf& packet, MSG_BASE& message) {
  (void)packet;
  (void)message;
  return 0;
}


// IDA_EA: 0x823358A


int Dispatcher_CallGuildCreateRight::process(CUser* user, MSG_BASE& message, ParamBase& param) {
  (void)user;
  (void)message;
  (void)param;
  return 0;
}


// IDA_EA: 0x85963B8
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDoubleC2Ev
// DEMANGLED: Dispatcher_CheckGuildNameDouble::Dispatcher_CheckGuildNameDouble(void)


Dispatcher_CheckGuildNameDouble::Dispatcher_CheckGuildNameDouble() {
}


// IDA_EA: 0x8242442
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDoubleD2Ev
// DEMANGLED: Dispatcher_CheckGuildNameDouble::~Dispatcher_CheckGuildNameDouble()
// IDA_EA: 0x8242472
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDoubleD0Ev
// DEMANGLED: Dispatcher_CheckGuildNameDouble::~Dispatcher_CheckGuildNameDouble()


Dispatcher_CheckGuildNameDouble::~Dispatcher_CheckGuildNameDouble() {
}


// IDA_EA: 0x82084E8
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDouble12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_CheckGuildNameDouble::dispatch_sig(CUser *,PacketBuf &)


int Dispatcher_CheckGuildNameDouble::dispatch_sig(CUser* user, PacketBuf& packet) {
  if (!user || user->get_state() <= 2 || !user->getCurCharacR()) {
    return LineFunc(41833,
                    "virtual int Dispatcher_CheckGuildNameDouble::dispatch_sig(CUser*, PacketBuf&)",
                    0,
                    0);
  }

  int text_length = 0;
  char candidate_name[23];
  const oldsrv::guild_create_wire::TextRequestReadResult read_result =
      oldsrv::guild_create_wire::ReadTextRequest(
          packet, candidate_name, sizeof(candidate_name), &text_length);
  if (read_result != oldsrv::guild_create_wire::TEXT_REQUEST_READ_OK) {
    LogManager::logFormat(1,
                          "guild_double_check_dispatchers.cpp",
                          __PRETTY_FUNCTION__,
                          0,
                          "[GUILD_CREATE][NAME_CHECK] bytes=%d read=%d",
                          text_length,
                          static_cast<int>(read_result));
  }
  if (read_result == oldsrv::guild_create_wire::TEXT_REQUEST_READ_MISSING_LENGTH ||
      read_result == oldsrv::guild_create_wire::TEXT_REQUEST_READ_INVALID_LENGTH) {
    return LineFunc(41854,
                    "virtual int Dispatcher_CheckGuildNameDouble::dispatch_sig(CUser*, PacketBuf&)",
                    0,
                    0);
  }
  if (read_result != oldsrv::guild_create_wire::TEXT_REQUEST_READ_OK) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, false, 106u);
    return 0;
  }
  // The packet/storage limit is 22 CP936 bytes.  Convert only for the
  // Unicode policy check; keep the original bytes for the DB/proxy ABI.
  const bool unicode_valid =
      restrict_inputting_name::isClientStrInUnicodeRange(candidate_name) == 1;
  const bool name_valid = unicode_valid && checkValidCharacName(candidate_name) != 0;
  LogManager::logFormat(1,
                        "guild_double_check_dispatchers.cpp",
                        __PRETTY_FUNCTION__,
                        0,
                        "[GUILD_CREATE][NAME_CHECK] bytes=%d unicode=%d filter=%d",
                        text_length,
                        static_cast<int>(unicode_valid),
                        static_cast<int>(name_valid));
  if (!name_valid) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, false, 108u);
    return 0;
  }

  char* const guild_name = user->getCreateGuildName();
  if (!guild_name) {
    return 0;
  }
  if (!oldsrv::guild_create_transaction::BeginDuplicateCheck(
          user,
          oldsrv::guild_create_transaction::GUILD_CREATE_DUPLICATE_CHECK_NAME,
          candidate_name,
          static_cast<size_t>(text_length))) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, false, 106u);
    return 0;
  }
  char previous_name[23];
  std::memcpy(previous_name, guild_name, sizeof(previous_name));
  const bool name_was_checked = user->isSetGuildCreateFlag(2) == 1;
  const bool address_was_checked = user->isSetGuildCreateFlag(4) == 1;
  user->resetGuildCreateFlag();
  if (address_was_checked) {
    user->setGuildCreateFlag(4);
  }
  std::memset(guild_name, 0, 23u);
  std::memcpy(guild_name, candidate_name, static_cast<size_t>(text_length));
  if (!QueueGuildDuplicateCheck<SIG_DOUBLE_CHECK_GUILD_NAME>(
          user, 0xEB, candidate_name, static_cast<size_t>(text_length))) {
    oldsrv::guild_create_transaction::CancelDuplicateCheck(
        user, oldsrv::guild_create_transaction::GUILD_CREATE_DUPLICATE_CHECK_NAME, candidate_name);
    std::memcpy(guild_name, previous_name, sizeof(previous_name));
    user->resetGuildCreateFlag();
    if (name_was_checked) {
      user->setGuildCreateFlag(2);
    }
    if (address_was_checked) {
      user->setGuildCreateFlag(4);
    }
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, false, 106u);
  }
  return 0;
}


// IDA_EA: 0x82339DE
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDouble4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_CheckGuildNameDouble::read(PacketBuf &,MSG_BASE &)


int Dispatcher_CheckGuildNameDouble::read(PacketBuf& packet, MSG_BASE& message) {
  (void)packet;
  (void)message;
  return 0;
}


// IDA_EA: 0x82339E8
// IDA_NAME: _ZN31Dispatcher_CheckGuildNameDouble7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_CheckGuildNameDouble::process(CUser *,MSG_BASE &,ParamBase &)


int Dispatcher_CheckGuildNameDouble::process(CUser* user, MSG_BASE& message, ParamBase& param) {
  (void)user;
  (void)message;
  (void)param;
  return 0;
}


// IDA_EA: 0x85963D4
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDoubleC2Ev
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::Dispatcher_CheckGuildAddressDouble(void)


Dispatcher_CheckGuildAddressDouble::Dispatcher_CheckGuildAddressDouble() {
}


// IDA_EA: 0x82423F4
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDoubleD2Ev
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::~Dispatcher_CheckGuildAddressDouble()
// IDA_EA: 0x8242424
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDoubleD0Ev
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::~Dispatcher_CheckGuildAddressDouble()


Dispatcher_CheckGuildAddressDouble::~Dispatcher_CheckGuildAddressDouble() {
}


// IDA_EA: 0x82087A4
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDouble12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::dispatch_sig(CUser *,PacketBuf &)


int Dispatcher_CheckGuildAddressDouble::dispatch_sig(CUser* user, PacketBuf& packet) {
  if (!user || user->get_state() <= 2 || !user->getCurCharacR()) {
    return LineFunc(
        41903,
        "virtual int Dispatcher_CheckGuildAddressDouble::dispatch_sig(CUser*, PacketBuf&)",
        0,
        0);
  }

  int text_length = 0;
  char candidate_address[13];
  const oldsrv::guild_create_wire::TextRequestReadResult read_result =
      oldsrv::guild_create_wire::ReadTextRequest(
          packet, candidate_address, sizeof(candidate_address), &text_length);
  if (read_result == oldsrv::guild_create_wire::TEXT_REQUEST_READ_MISSING_LENGTH) {
    return LineFunc(
        41918,
        "virtual int Dispatcher_CheckGuildAddressDouble::dispatch_sig(CUser*, PacketBuf&)",
        0,
        0);
  }
  if (read_result != oldsrv::guild_create_wire::TEXT_REQUEST_READ_OK) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE, false, 110u);
    return 0;
  }
  if (check_url(candidate_address) != 1) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE, false, 112u);
    return 0;
  }

  char* const guild_address = user->getCreateGuildAddr();
  if (!guild_address) {
    return 0;
  }
  if (!oldsrv::guild_create_transaction::BeginDuplicateCheck(
          user,
          oldsrv::guild_create_transaction::GUILD_CREATE_DUPLICATE_CHECK_ADDRESS,
          candidate_address,
          static_cast<size_t>(text_length))) {
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE, false, 110u);
    return 0;
  }
  char previous_address[13];
  std::memcpy(previous_address, guild_address, sizeof(previous_address));
  const bool name_was_checked = user->isSetGuildCreateFlag(2) == 1;
  const bool address_was_checked = user->isSetGuildCreateFlag(4) == 1;
  user->resetGuildCreateFlag();
  if (name_was_checked) {
    user->setGuildCreateFlag(2);
  }
  std::memset(guild_address, 0, 13u);
  std::memcpy(guild_address, candidate_address, static_cast<size_t>(text_length));
  if (!QueueGuildDuplicateCheck<SIG_DOUBLE_CHECK_GUILD_ADDRESS>(
          user, 0xEC, candidate_address, static_cast<size_t>(text_length))) {
    oldsrv::guild_create_transaction::CancelDuplicateCheck(
        user,
        oldsrv::guild_create_transaction::GUILD_CREATE_DUPLICATE_CHECK_ADDRESS,
        candidate_address);
    std::memcpy(guild_address, previous_address, sizeof(previous_address));
    user->resetGuildCreateFlag();
    if (name_was_checked) {
      user->setGuildCreateFlag(2);
    }
    if (address_was_checked) {
      user->setGuildCreateFlag(4);
    }
    SendGuildCreateCommandStatus(user, ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE, false, 110u);
  }
  return 0;
}


// IDA_EA: 0x82339F2
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDouble4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::read(PacketBuf &,MSG_BASE &)


int Dispatcher_CheckGuildAddressDouble::read(PacketBuf& packet, MSG_BASE& message) {
  (void)packet;
  (void)message;
  return 0;
}


// IDA_EA: 0x82339FC
// IDA_NAME: _ZN34Dispatcher_CheckGuildAddressDouble7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_CheckGuildAddressDouble::process(CUser *,MSG_BASE &,ParamBase &)


int Dispatcher_CheckGuildAddressDouble::process(CUser* user, MSG_BASE& message, ParamBase& param) {
  (void)user;
  (void)message;
  (void)param;
  return 0;
}
