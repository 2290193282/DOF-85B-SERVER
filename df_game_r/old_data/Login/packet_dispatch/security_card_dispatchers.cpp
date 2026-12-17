#include "old_data/Login/packet_dispatch/security_card_dispatchers.h"

#include <stdint.h>

#include "common/manager/global_data.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/Login/security/security_card.h"
#include "old_data/Login/security/security_card_auth_reply_protocol.h"
#include "old_data/Login/security/security_card_cert_key_protocol.h"
#include "old_data/Login/security/security_card_issue_response_protocol.h"
#include "old_data/Login/security/security_card_request_protocol.h"
#include "old_data/Login/security/security_card_retransfer_protocol.h"
#include "old_game/economy/trade/secure_input_notification_protocol.h"
#include "old_data/db/auth_security/db_passpad_update_cancel_cnt.h"
#include "old_data/db/auth_security/db_security_card_disuse.h"
#include "old_data/db/auth_security/db_security_card_update_cancel_cnt.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

// The two state-2 security dispatcher triplets below each have exactly one
// source/vtable owner.  Do not move this include into the public header.
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"

namespace {

enum { kTargetSecurityServiceUnavailableError = 1 };

const char kSecurityCardIssueDispatchSignature[] =
    "virtual int Dispatcher_SecurityCardIssue::dispatch_sig(CUser*, PacketBuf&)";
const char kSecurityCardRetransferDispatchSignature[] =
    "virtual int Dispatcher_SecurityCardRetransfer::dispatch_sig(CUser*, PacketBuf&)";

void SendSecurityCardIssueFailure(CUser* user, uint8_t error_code) {
    PacketGuard packet;
    if (security_card::BuildIssueFailureResponse(packet, error_code)) {
        user->Send(packet);
    }
}

void SendSecurityCardRetransferFailure(CUser* user, uint8_t error_code) {
    PacketGuard packet;
    if (security_card::BuildRetransferFailureResponse(packet, error_code)) {
        user->Send(packet);
    }
}

void SendSecurityCardCertKeyFailure(CUser* user, uint8_t error_code) {
    PacketGuard packet;
    if (security_card::BuildCertKeyFailureResponse(packet, error_code)) {
        user->Send(packet);
    }
}

}  // namespace

// IDA_EA: 0x8596444
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssueC2Ev
// DEMANGLED: Dispatcher_SecurityCardIssue::Dispatcher_SecurityCardIssue(void)
Dispatcher_SecurityCardIssue::Dispatcher_SecurityCardIssue() {}

// IDA_EA: 0x82422BC
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssueD2Ev
// DEMANGLED: Dispatcher_SecurityCardIssue::~Dispatcher_SecurityCardIssue()
// IDA_EA: 0x82422EC
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssueD0Ev
// DEMANGLED: Dispatcher_SecurityCardIssue::~Dispatcher_SecurityCardIssue()
Dispatcher_SecurityCardIssue::~Dispatcher_SecurityCardIssue() {}

// IDA_EA: 0x8209C8C
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssue12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardIssue::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardIssue::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (user->get_state() != 3) {
        return LineFunc(42390, kSecurityCardIssueDispatchSignature, 0, 0);
    }

    // The ABACA issue UI is owned by a web/TP callback whose request body is
    // not exposed by the clean client. Never reinterpret it as the retired
    // Taiwan phone/hash request or issue a legacy database transaction.
    (void)packet;
    SendSecurityCardIssueFailure(user, kTargetSecurityServiceUnavailableError);
    return 0;
}

// IDA_EA: 0x8233A42
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssue4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardIssue::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardIssue::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233A4C
// IDA_NAME: _ZN28Dispatcher_SecurityCardIssue7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardIssue::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardIssue::process(CUser* user, MSG_BASE& message,
                                          ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x85964EC
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransferC2Ev
// DEMANGLED: Dispatcher_SecurityCardRetransfer::Dispatcher_SecurityCardRetransfer(void)
Dispatcher_SecurityCardRetransfer::Dispatcher_SecurityCardRetransfer() {}

// IDA_EA: 0x8242136
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransferD2Ev
// DEMANGLED: Dispatcher_SecurityCardRetransfer::~Dispatcher_SecurityCardRetransfer()
// IDA_EA: 0x8242166
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransferD0Ev
// DEMANGLED: Dispatcher_SecurityCardRetransfer::~Dispatcher_SecurityCardRetransfer()
Dispatcher_SecurityCardRetransfer::~Dispatcher_SecurityCardRetransfer() {}

// IDA_EA: 0x820A9A0
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransfer12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardRetransfer::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardRetransfer::dispatch_sig(CUser* user,
                                                     PacketBuf& packet) {
    if (user->get_state() != 3) {
        return LineFunc(42668, kSecurityCardRetransferDispatchSignature, 0, 0);
    }

    // ABACA emits an exact-empty CMD199. The retired Taiwan phone/hash owner
    // is not a fallback for this request.
    if (!security_card::ReadRetransferRequest(packet)) {
        return LineFunc(42669, kSecurityCardRetransferDispatchSignature,
                        0, 0);
    }
    SendSecurityCardRetransferFailure(
        user, kTargetSecurityServiceUnavailableError);
    return 0;
}

// IDA_EA: 0x8233AA6
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransfer4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardRetransfer::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardRetransfer::read(PacketBuf& packet,
                                             MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233AB0
// IDA_NAME: _ZN33Dispatcher_SecurityCardRetransfer7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardRetransfer::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardRetransfer::process(CUser* user, MSG_BASE& message,
                                               ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8596460
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuseC2Ev
// DEMANGLED: Dispatcher_SecurityCardDisuse::Dispatcher_SecurityCardDisuse(void)
Dispatcher_SecurityCardDisuse::Dispatcher_SecurityCardDisuse() {}

// IDA_EA: 0x824226E
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuseD2Ev
// DEMANGLED: Dispatcher_SecurityCardDisuse::~Dispatcher_SecurityCardDisuse()
// IDA_EA: 0x824229E
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuseD0Ev
// DEMANGLED: Dispatcher_SecurityCardDisuse::~Dispatcher_SecurityCardDisuse()
Dispatcher_SecurityCardDisuse::~Dispatcher_SecurityCardDisuse() {}

// IDA_EA: 0x820A0F6
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuse12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardDisuse::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!security_card::ReadDisuseRequest(packet)) {
        return LineFunc(
            42459,
            "virtual int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }
    if (user->get_state() != 3) {
        return LineFunc(
            42460,
            "virtual int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    WongWork::CSecurityCard* const security_card = user->getSecurityCard();
    if (!security_card->isActivate()) {
        return LineFunc(
            42467,
            "virtual int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }
    if (!security_card->isCertified()) {
        return LineFunc(
            42470,
            "virtual int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    if (security_card->getFailCnt() > 2) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_SECURITY_CARD_DISUSE, 122);
        return 0;
    }

    PacketGuard response;
    if (!security_card::BuildDisuseSuccessResponse(response)) {
        return LineFunc(
            42476,
            "virtual int Dispatcher_SecurityCardDisuse::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }
    user->Send(response);

    DB_SecurityCardDisuse::makeRequest(
        static_cast<unsigned int>(user->get_acc_id()));
    security_card->init();
    return 0;
}

// IDA_EA: 0x8233A56
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuse4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardDisuse::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardDisuse::read(PacketBuf& packet, MSG_BASE& message) {
    (void)message;
    return security_card::ReadDisuseRequest(packet) ? 0 : 1;
}

// IDA_EA: 0x8233A60
// IDA_NAME: _ZN29Dispatcher_SecurityCardDisuse7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardDisuse::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardDisuse::process(CUser* user,
                                           MSG_BASE& message,
                                           ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x859647C
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReqC2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthReq::Dispatcher_SecurityCardAuthReq(void)
Dispatcher_SecurityCardAuthReq::Dispatcher_SecurityCardAuthReq() {}

// IDA_EA: 0x8242220
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReqD2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthReq::~Dispatcher_SecurityCardAuthReq()
// IDA_EA: 0x8242250
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReqD0Ev
// DEMANGLED: Dispatcher_SecurityCardAuthReq::~Dispatcher_SecurityCardAuthReq()
Dispatcher_SecurityCardAuthReq::~Dispatcher_SecurityCardAuthReq() {}

// IDA_EA: 0x820A2C4
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReq12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardAuthReq::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardAuthReq::dispatch_sig(CUser* user,
                                                 PacketBuf& packet) {
    if (!security_card::ReadAuthRequest(packet)) {
        return LineFunc(
            42492,
            "virtual int Dispatcher_SecurityCardAuthReq::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }
    if (user->get_state() <= 2) {
        return LineFunc(
            42493,
            "virtual int Dispatcher_SecurityCardAuthReq::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    WongWork::CSecurityCard* security_card = user->getSecurityCard();
    if (!security_card->isActivate()) {
        Sanicova::CPad* const pad = user->getPad();
        if (!pad->isActivate()) {
            return LineFunc(
                42533,
                "virtual int Dispatcher_SecurityCardAuthReq::dispatch_sig(CUser*, PacketBuf&)",
                0, 0);
        }
    }

    security_card = user->getSecurityCard();
    if (security_card->isActivate()) {
        security_card = user->getSecurityCard();
        if (security_card->getFailCnt() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_SECURITY_CARD_AUTH_REQ,
                                     122);
            return 0;
        }
    } else {
        Sanicova::CPad* const pad = user->getPad();
        if (pad->getFailCnt() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_SECURITY_CARD_AUTH_REQ,
                                     136);
            return 0;
        }
    }

    GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(0));
    return 0;
}

// IDA_EA: 0x8233A6A
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReq4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardAuthReq::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardAuthReq::read(PacketBuf& packet, MSG_BASE& message) {
    (void)message;
    return security_card::ReadAuthRequest(packet) ? 0 : 1;
}

// IDA_EA: 0x8233A74
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthReq7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardAuthReq::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardAuthReq::process(CUser* user,
                                            MSG_BASE& message,
                                            ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x85964B4
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKeyC2Ev
// DEMANGLED: Dispatcher_SecurityCardCertKey::Dispatcher_SecurityCardCertKey(void)
Dispatcher_SecurityCardCertKey::Dispatcher_SecurityCardCertKey() {}

// IDA_EA: 0x8242184
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKeyD2Ev
// DEMANGLED: Dispatcher_SecurityCardCertKey::~Dispatcher_SecurityCardCertKey()
// IDA_EA: 0x82421B4
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKeyD0Ev
// DEMANGLED: Dispatcher_SecurityCardCertKey::~Dispatcher_SecurityCardCertKey()
Dispatcher_SecurityCardCertKey::~Dispatcher_SecurityCardCertKey() {}

// IDA_EA: 0x820A6BC
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKey12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardCertKey::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardCertKey::dispatch_sig(CUser* user,
                                                 PacketBuf& packet) {
    if (user->get_state() <= 2) {
        return LineFunc(
            42613,
            "virtual int Dispatcher_SecurityCardCertKey::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    // The ABACA five-digit UI submission remains behind its TP selector. Its
    // serializer is not attributable, so the only safe CN owner is the exact
    // command failure; never parse the old counted string or activate DB state.
    (void)packet;
    SendSecurityCardCertKeyFailure(
        user, kTargetSecurityServiceUnavailableError);
    return 0;
}

// IDA_EA: 0x8233A7E
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKey4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardCertKey::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardCertKey::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233A88
// IDA_NAME: _ZN30Dispatcher_SecurityCardCertKey7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardCertKey::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardCertKey::process(CUser* user,
                                            MSG_BASE& message,
                                            ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x85964D0
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancelC2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::Dispatcher_SecurityCardAuthCancel(void)
Dispatcher_SecurityCardAuthCancel::Dispatcher_SecurityCardAuthCancel() {}

// IDA_EA: 0x82421D2
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancelD2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::~Dispatcher_SecurityCardAuthCancel()
// IDA_EA: 0x8242202
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancelD0Ev
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::~Dispatcher_SecurityCardAuthCancel()
Dispatcher_SecurityCardAuthCancel::~Dispatcher_SecurityCardAuthCancel() {}

// IDA_EA: 0x820A42C
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancel12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_SecurityCardAuthCancel::dispatch_sig(CUser* user,
                                                    PacketBuf& packet) {
    (void)packet;
    if (user->get_state() <= 1) {
        return LineFunc(
            42541,
            "virtual int Dispatcher_SecurityCardAuthCancel::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    WongWork::CSecurityCard* security_card = user->getSecurityCard();
    if (security_card->isActivate()) {
        security_card = user->getSecurityCard();
        if (security_card->getRequestState() != 1) {
            return 0;
        }
        if (!process(user)) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_SECURITY_CARD_AUTH_CANCEL,
                                     125);
        }
    } else {
        Sanicova::CPad* pad = user->getPad();
        if (!pad->isActivate()) {
            return LineFunc(
                42576,
                "virtual int Dispatcher_SecurityCardAuthCancel::dispatch_sig(CUser*, PacketBuf&)",
                0, 0);
        }
        pad = user->getPad();
        if (pad->getRequestState() != 1) {
            return 0;
        }
        if (!process(user)) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_SECURITY_CARD_AUTH_CANCEL,
                                     139);
        }
    }
    return 0;
}

// IDA_EA: 0x820A580
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancel7processEP5CUser
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::process(CUser *)
int Dispatcher_SecurityCardAuthCancel::process(CUser* user) {
    WongWork::CSecurityCard* security_card = user->getSecurityCard();
    if (security_card->isActivate()) {
        security_card = user->getSecurityCard();
        security_card->setRequestState(
            WongWork::CSecurityCard::REQUEST_STATE_NONE);
        security_card = user->getSecurityCard();
        security_card->incCancelCnt();
        security_card = user->getSecurityCard();
        const unsigned int cancel_count =
            static_cast<unsigned int>(security_card->getCancelCnt());
        DB_SecurityCardUpdateCancelCnt::makeRequest(
            static_cast<unsigned int>(user->get_acc_id()), cancel_count);
        security_card = user->getSecurityCard();
        security_card->getCancelCnt();
    } else {
        Sanicova::CPad* pad = user->getPad();
        if (pad->isActivate()) {
            pad = user->getPad();
            pad->setRequestState(Sanicova::CPad::ENUM_REQUEST_STATE_NONE);
            pad = user->getPad();
            pad->incCancelCnt();
            char* const web_address = user->getWebAddress();
            pad = user->getPad();
            const unsigned int cancel_count =
                static_cast<unsigned int>(pad->getCancelCnt());
            DB_PassPadUpdateCancelCnt::makeRequest(
                static_cast<unsigned int>(user->get_acc_id()), cancel_count,
                web_address);
            pad = user->getPad();
            pad->getCancelCnt();
        }
    }
    return 1;
}

// IDA_EA: 0x8233A92
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancel4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardAuthCancel::read(PacketBuf& packet,
                                            MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233A9C
// IDA_NAME: _ZN33Dispatcher_SecurityCardAuthCancel7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardAuthCancel::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardAuthCancel::process(CUser* user,
                                               MSG_BASE& message,
                                               ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8265362
// IDA_NAME: _ZN16SecuCardRpyParamC2Ev
// DEMANGLED: SecuCardRpyParam::SecuCardRpyParam(void)
SecuCardRpyParam::SecuCardRpyParam() : ParamBase(), success(0), error(0) {}

// IDA_EA: 0x8265A20
// IDA_NAME: _ZN16SecuCardRpyParamD2Ev
// DEMANGLED: SecuCardRpyParam::~SecuCardRpyParam()
// IDA_EA: 0x8265A50
// IDA_NAME: _ZN16SecuCardRpyParamD0Ev
// DEMANGLED: SecuCardRpyParam::~SecuCardRpyParam()
SecuCardRpyParam::~SecuCardRpyParam() {}

// IDA_EA: 0x8266BA4
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EE17dispatch_templateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::dispatch_template(CUser *,PacketBuf &)
// IDA_EA: 0x8266D00
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EE12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::dispatch_sig(CUser *,PacketBuf &)
// IDA_EA: 0x8266D0A
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EE11check_stateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::check_state(CUser *,PacketBuf &)
// IDA_EA: 0x826705C
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EED2Ev
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::~IPacketDispatcher()
// IDA_EA: 0x826708C
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EED0Ev
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::~IPacketDispatcher()
// IDA_EA: 0x8267152
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EE4sendEP5CUserR9ParamBase
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::send(CUser *,ParamBase &)
// IDA_EA: 0x85986F6
// IDA_NAME: _ZN17IPacketDispatcherI12MSG_SECU_RPY16SecuCardRpyParamL8ch_state2EEC2Ev
// DEMANGLED: IPacketDispatcher<MSG_SECU_RPY,SecuCardRpyParam,(ch_state)2>::IPacketDispatcher(void)
template class IPacketDispatcher<MSG_SECU_RPY, SecuCardRpyParam,
                                static_cast<ch_state>(2)>;

// IDA_EA: 0x8596498
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpyC2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::Dispatcher_SecurityCardAuthRpy(void)
Dispatcher_SecurityCardAuthRpy::Dispatcher_SecurityCardAuthRpy() {}

// IDA_EA: 0x82657FE
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpyD2Ev
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::~Dispatcher_SecurityCardAuthRpy()
// IDA_EA: 0x826582E
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpyD0Ev
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::~Dispatcher_SecurityCardAuthRpy()
Dispatcher_SecurityCardAuthRpy::~Dispatcher_SecurityCardAuthRpy() {}

// IDA_EA: 0x8262658
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpy4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::read(PacketBuf &,MSG_BASE &)
int Dispatcher_SecurityCardAuthRpy::read(PacketBuf& packet,
                                         MSG_BASE& message) {
    MSG_SECU_RPY& input = static_cast<MSG_SECU_RPY&>(message);
    // The target answer serializer remains behind the TP boundary. Do not
    // reinterpret any incoming bytes as the retired encrypted-answer record.
    // A neutral message flows only to the fail-closed CN process path.
    (void)packet;
    input.security_service = 0u;
    input.cipher_sequence = 0u;
    input.encrypted_length = 0u;
    input.modification_type = 0u;
    return 0;
}

// IDA_EA: 0x82627CA
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpy7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_SecurityCardAuthRpy::process(CUser* user, MSG_BASE& message,
                                            ParamBase& param) {
    // No decrypt, replay, counter update, certification transition or DB
    // write is permitted until the DNF12 TP serializer is authoritative.
    (void)user;
    (void)message;
    SecuCardRpyParam& result = static_cast<SecuCardRpyParam&>(param);
    result.success = 0;
    result.error = kTargetSecurityServiceUnavailableError;
    return 0;
}

// IDA_EA: 0x8262F4E
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpy4sendEP5CUserR9ParamBase
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::send(CUser *,ParamBase &)
void Dispatcher_SecurityCardAuthRpy::send(CUser* user, ParamBase& param) {
    SecuCardRpyParam& result = static_cast<SecuCardRpyParam&>(param);
    if (result.success) {
        CTradeSpace* const trade_space =
            G_CGameManager()->GetTradeSpace(user->GetTradeSpace());
        if (trade_space && trade_space->is_empty() != 1) {
            PacketGuard trade_notification;
            CUser* const opposite = trade_space->GetOppositeUser(user);
            if (opposite &&
                secure_input_notification::
                    BuildSecureInputMessageTradingNotification(
                        *trade_notification.get(), 0)) {
                opposite->Send(trade_notification);
            }
        }
        return;
    }

    if (result.error) {
        PacketGuard reply;
        if (security_card::BuildAuthReplyFailureResponse(
                reply, result.error)) {
            user->Send(reply);
        }
    }
}

// IDA_EA: 0x826314C
// IDA_NAME: _ZN30Dispatcher_SecurityCardAuthRpy11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: Dispatcher_SecurityCardAuthRpy::check_error(CUser *,MSG_BASE &)
int Dispatcher_SecurityCardAuthRpy::check_error(CUser* user,
                                                MSG_BASE& message) {
    const MSG_SECU_RPY& input = static_cast<const MSG_SECU_RPY&>(message);
    if (input.cipher_sequence && input.cipher_sequence <= 13u &&
        input.cipher_sequence != 5u) {
        if (user->get_state() > 1) {
            return 0;
        }
        cMyTrace trace(
            "int Dispatcher_SecurityCardAuthRpy::check_error(CUser*, MSG_BASE&)",
            340, 0);
        trace("ERROR [TRACE AUTH RPY] : get_state()<LOGIN");
        return 341;
    }

    cMyTrace trace(
        "int Dispatcher_SecurityCardAuthRpy::check_error(CUser*, MSG_BASE&)",
        332, 0);
    trace("ERROR [TRACE AUTH RPY] : crypto_type2");
    return 333;
}
