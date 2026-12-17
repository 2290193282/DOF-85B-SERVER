#include "infra/network/dispatcher/phoenix_observation_dispatcher.h"

#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/security/policy/packet_dispatcher_guard.h"

#include <cstring>

namespace {
struct PhoenixContract { uint16_t opcode; const char* official_name; uint32_t payload_length; };
const PhoenixContract kCmdContracts[] = {
    {static_cast<uint16_t>(ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD),
     "PHOENIX_WEAPON_EVENT_REWARD", 20},
    {static_cast<uint16_t>(ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC),
     "PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC", 52},
    {static_cast<uint16_t>(ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL),
     "PHOENIX_WEAPON_EVENT_REWARD_MAIL", 52},
    {static_cast<uint16_t>(ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_CHANGE_PERIOD),
     "PHOENIX_WEAPON_EVENT_CHANGE_PERIOD", 24},
    {static_cast<uint16_t>(ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_CHANGE_WEAPON),
     "PHOENIX_WEAPON_EVENT_CHANGE_WEAPON", 20},
};
const PhoenixContract kNotiContract = {
    static_cast<uint16_t>(ENUM_NOTIPACKET_PHOENIX_WEAPON_EVENT_DATA),
    "PHOENIX_WEAPON_EVENT_DATA", 4};

const PhoenixContract* FindCmd(uint16_t opcode) {
    for (size_t i = 0; i < sizeof(kCmdContracts) / sizeof(kCmdContracts[0]); ++i)
        if (kCmdContracts[i].opcode == opcode) return &kCmdContracts[i];
    return 0;
}

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) packet_.set_index(entry_index_);
    }

    void Commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

void LogFailClosedDispatch(uint16_t opcode, const char* official_name) {
    LogManager::logFormat(
        1, "phoenix_observation_dispatcher.cpp", "LogFailClosedDispatch",
        __LINE__,
        "phoenix opcode=%u official_name=%s outcome=business_owner_unavailable "
        "response=none mutation=none",
        static_cast<unsigned int>(opcode), official_name);
}

int RejectParsedRequest(uint16_t opcode, const char* official_name) {
    LogFailClosedDispatch(opcode, official_name);
    return 0;
}

int RejectUnparsedRequest(const char* signature) {
    return LineFunc(__LINE__, signature, 0, 0);
}

void Emit(PhoenixObservationLogger logger, const char* category,
          const PhoenixContract& contract, uint32_t payload_length,
          bool success, const char* failure_code) {
    PhoenixObservationEvent event = {category, category, contract.opcode,
        contract.official_name, payload_length, success, !success,
        failure_code, "observation_only"};
    if (logger != 0) logger(event);
}
}  // namespace

bool ObservePhoenixCmdFrame(uint16_t expected_opcode, const char* frame,
                            size_t frame_length,
                            PhoenixObservationLogger logger) {
    const PhoenixContract* contract = FindCmd(expected_opcode);
    if (contract == 0) return false;
    if (frame == 0 || frame_length < sizeof(CS_Header)) {
        Emit(logger, "CMD", *contract, 0, false, "truncated_frame_header");
        return false;
    }
    const CS_Header* header = reinterpret_cast<const CS_Header*>(frame);
    const size_t expected = sizeof(CS_Header) + contract->payload_length;
    const bool valid = header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
                       header->type == expected_opcode &&
                       header->length == expected && frame_length == expected;
    Emit(logger, "CMD", *contract,
         static_cast<uint32_t>(frame_length - sizeof(CS_Header)), valid,
         valid ? "" : "frame_header_or_payload_length_mismatch");
    return valid;
}

bool ObservePhoenixNotiFrame(const char* frame, size_t frame_length,
                             PhoenixObservationLogger logger) {
    const size_t expected = sizeof(SC_Header) + 4u;
    if (frame == 0 || frame_length < sizeof(SC_Header)) {
        Emit(logger, "NOTI", kNotiContract, 0, false, "truncated_frame_header");
        return false;
    }
    const SC_Header* header = reinterpret_cast<const SC_Header*>(frame);
    const bool valid = header->cmd == ENUM_PACKETCLASS_NOTIPACKET &&
                       header->type == kNotiContract.opcode &&
                       header->length == expected && frame_length == expected;
    Emit(logger, "NOTI", kNotiContract,
         static_cast<uint32_t>(frame_length - sizeof(SC_Header)), valid,
         valid ? "" : "frame_header_or_payload_length_mismatch");
    return valid;
}

void LogPhoenixObservation(const PhoenixObservationEvent& event) {
    LogManager::logFormat(1, "phoenix_observation_dispatcher.cpp",
        "LogPhoenixObservation", __LINE__,
        "phoenix category=%s direction=%s opcode=%u official_name=%s payload_length=%u "
        "success=%u failure=%u failure_code=%s outcome=%s", event.category,
        event.direction, static_cast<unsigned int>(event.opcode), event.official_name,
        static_cast<unsigned int>(event.payload_length), event.success ? 1u : 0u,
        event.failure ? 1u : 0u, event.failure_code, event.outcome);
}

bool ReadPhoenixWeaponRewardRequest(
    PacketBuf& packet,
    PhoenixWeaponRewardRequest* request) {
    if (!request) return false;

    PacketCursorRollback rollback(packet);
    PhoenixWeaponRewardRequest decoded = {};
    int reward_choice = 0;
    if (packet.get_binary(
            reinterpret_cast<char*>(decoded.opaque_prefix),
            sizeof(decoded.opaque_prefix)) != 1 ||
        packet.get_int(reward_choice) != 1 ||
        !packet.is_business_read_complete() ||
        (reward_choice != 0 && reward_choice != 1)) {
        return false;
    }
    decoded.reward_choice = static_cast<int32_t>(reward_choice);
    rollback.Commit();
    *request = decoded;
    return true;
}

bool ReadPhoenixWeaponRewardMailRequest(
    PacketBuf& packet,
    PhoenixWeaponRewardMailRequest* request) {
    if (!request) return false;

    PacketCursorRollback rollback(packet);
    PhoenixWeaponRewardMailRequest decoded = {};
    int character_name_length = 0;
    if (packet.get_binary(
            reinterpret_cast<char*>(decoded.opaque_prefix),
            sizeof(decoded.opaque_prefix)) != 1 ||
        packet.get_int(character_name_length) != 1 ||
        packet.get_binary(decoded.character_name_slot,
                          sizeof(decoded.character_name_slot)) != 1 ||
        !packet.is_business_read_complete() || character_name_length < 1 ||
        character_name_length > 28 ||
        decoded.character_name_slot[character_name_length] != '\0') {
        return false;
    }
    decoded.character_name_length =
        static_cast<uint32_t>(character_name_length);
    rollback.Commit();
    *request = decoded;
    return true;
}

Dispatcher_PhoenixWeaponEventReward::
    Dispatcher_PhoenixWeaponEventReward() {}
Dispatcher_PhoenixWeaponEventReward::~Dispatcher_PhoenixWeaponEventReward() {}

int Dispatcher_PhoenixWeaponEventReward::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    (void)user;
    PhoenixWeaponRewardRequest request = {};
    if (!ReadPhoenixWeaponRewardRequest(packet, &request)) {
        return RejectUnparsedRequest(
            "virtual int Dispatcher_PhoenixWeaponEventReward::dispatch_sig(CUser*, PacketBuf&)");
    }
    return RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD,
        "PHOENIX_WEAPON_EVENT_REWARD");
}

int Dispatcher_PhoenixWeaponEventReward::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    (void)message;
    PhoenixWeaponRewardRequest request = {};
    return ReadPhoenixWeaponRewardRequest(packet, &request) ? 0 : 1;
}

int Dispatcher_PhoenixWeaponEventReward::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD,
        "PHOENIX_WEAPON_EVENT_REWARD");
    return -1;
}

Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::
    Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter() {}
Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::
    ~Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter() {}

int Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    (void)user;
    PhoenixWeaponRewardMailRequest request = {};
    if (!ReadPhoenixWeaponRewardMailRequest(packet, &request)) {
        return RejectUnparsedRequest(
            "virtual int Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::dispatch_sig(CUser*, PacketBuf&)");
    }
    return RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC,
        "PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC");
}

int Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    (void)message;
    PhoenixWeaponRewardMailRequest request = {};
    return ReadPhoenixWeaponRewardMailRequest(packet, &request) ? 0 : 1;
}

int Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC,
        "PHOENIX_WEAPON_EVENT_REWARD_MAIL_CHECK_CHARAC");
    return -1;
}

Dispatcher_PhoenixWeaponEventRewardMail::
    Dispatcher_PhoenixWeaponEventRewardMail() {}
Dispatcher_PhoenixWeaponEventRewardMail::~Dispatcher_PhoenixWeaponEventRewardMail() {}

int Dispatcher_PhoenixWeaponEventRewardMail::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    (void)user;
    PhoenixWeaponRewardMailRequest request = {};
    if (!ReadPhoenixWeaponRewardMailRequest(packet, &request)) {
        return RejectUnparsedRequest(
            "virtual int Dispatcher_PhoenixWeaponEventRewardMail::dispatch_sig(CUser*, PacketBuf&)");
    }
    return RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL,
        "PHOENIX_WEAPON_EVENT_REWARD_MAIL");
}

int Dispatcher_PhoenixWeaponEventRewardMail::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    (void)message;
    PhoenixWeaponRewardMailRequest request = {};
    return ReadPhoenixWeaponRewardMailRequest(packet, &request) ? 0 : 1;
}

int Dispatcher_PhoenixWeaponEventRewardMail::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    RejectParsedRequest(
        ENUM_CMDPACKET_PHOENIX_WEAPON_EVENT_REWARD_MAIL,
        "PHOENIX_WEAPON_EVENT_REWARD_MAIL");
    return -1;
}
