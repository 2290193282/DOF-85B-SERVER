#include "old_data/Login/packet_dispatch/login_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/security/crypto/crypto_types.h"
#include "infra/security/crypto/ctea_abi.h"
#include "infra/log/format/trace.h"

#include <cstring>
#include <new>

namespace login_protocol {
namespace {

enum {
    kCommandId = 1,
    kMaximumRelayIpLength = 15,
};

// DNF12 clean client evidence:
//   sub_1D56DE0 @0x01D56DE0 resolves dstr string 13005 and calls
//   sub_1EB7B50 @0x01EB7B50;
//   sub_1EB7760 @0x01EB7760 is the 32-round XTEA block encryptor;
//   the wrapper selects ECB mode and zero padding, producing one 8-byte block.
// Every language resource in the target dstr.dat maps 13005 to this key.  The
// official 0828 GlobalData initializer uses the same key for
// s_pcryptTEA_MousePassword_.
const char kAccountCredentialProofKey[] = "tjsghTlWkdajtwla";
static_assert(sizeof(kAccountCredentialProofKey) - 1u == 16u,
              "account credential proof key must remain 16 bytes");

static_assert(ENUM_CMDPACKET_LOGIN == kCommandId,
              "login command id changed");

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), begin_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(begin_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int begin_;
    bool committed_;
};

bool IsMemberIdByte(unsigned char value) {
    return (value >= '0' && value <= '9') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') || value == '_' || value == '-' ||
           value == '.' || value == '@';
}

bool IsCredentialByte(unsigned char value) {
    // CLIENT_EA: Client_SendLoginRequest @0x00FC998C serializes this field
    // through Packet_WriteCodePageString, not an ASCII-only hex writer.
    // The 113-byte runtime sample proves that this is an opaque launcher
    // credential carried through a code-page string object, not a fixed ASCII
    // hash.  Its length and packet boundary are authoritative; do not invent a
    // byte-domain restriction that the target writer does not enforce.
    (void)value;
    return true;
}

bool IsMousePasswordByte(unsigned char value) {
    return (value >= '0' && value <= '9') || value == 'a';
}

bool InitializeAccountCredentialProofCipher(CTEA& cipher) {
    return cipher.Initialize(kAccountCredentialProofKey,
                             sizeof(kAccountCredentialProofKey) - 1u,
                             CTEA::sm_chain0,
                             0,
                             0) == CRYPTO_RESULT_OK;
}

bool ReadLengthPrefixedText(PacketBuf& packet,
                            char* destination,
                            size_t capacity,
                            bool (*validator)(unsigned char)) {
    if (!destination || capacity < 2u || !validator) {
        return false;
    }
    unsigned int length = 0u;
    if (packet.get_int(length) != 1 || length == 0u || length >= capacity) {
        return false;
    }
    if (packet.get_binary(destination, static_cast<int>(length)) != 1) {
        return false;
    }
    for (unsigned int index = 0u; index < length; ++index) {
        if (!validator(static_cast<unsigned char>(destination[index]))) {
            return false;
        }
    }
    destination[length] = '\0';
    return true;
}

bool ConsumeLoginBlockPadding(PacketBuf& packet) {
    // Client graph 1 is CAST5 with an eight-byte block.  The native finalizer
    // zero-pads the serialized body before computing CRC and encrypting, so a
    // valid CMD1 can retain 0..7 bytes after its last semantic field.
    int padding_count = 0;
    while (!packet.is_read_complete()) {
        if (padding_count >= 7) {
            return false;
        }
        unsigned char padding = 0;
        if (packet.get_byte(padding) != 1 || padding != 0u) {
            return false;
        }
        ++padding_count;
    }
    return true;
}

bool LoginRequestReadFailure(
    const char* stage,
    PacketBuf& packet,
    const AccountCredentialLoginRequest& request) {
    LogManager::logFormat(
        1, "login_protocol_diag.cpp",
        "bool login_protocol::ReadAccountCredentialLoginRequest", 0,
        "[LOGIN_FLOW][CMD1_READ_FAIL] stage=%s cursor=%d last_error=%d "
        "mode=%u proof_length=%u repeat=%u",
        stage ? stage : "unknown",
        packet.get_index(), packet.getLastError(),
        static_cast<unsigned int>(request.login_kind),
        request.login_proof_length,
        static_cast<unsigned int>(request.repeat_login_flag));
    return false;
}

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t expected_body_size) {
    if (!candidate ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE +
                static_cast<int>(expected_body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BeginReply(PacketBuf& packet, bool success) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, kCommandId) == 1 &&
           packet.put_byte(success ? 1 : 0) == 1;
}

LoginFailureDetailKind ExpectedFailureDetail(uint8_t error_code) {
    switch (error_code) {
    case 72:
        return LOGIN_FAILURE_DETAIL_BYTE;
    case 161:
        return LOGIN_FAILURE_DETAIL_SHORT_AND_TWO_DWORDS;
    case 235:
        return LOGIN_FAILURE_DETAIL_DWORD;
    default:
        return LOGIN_FAILURE_DETAIL_NONE;
    }
}

}  // namespace

bool IsAccountCredentialProofVerifierReady() {
    CTEA cipher;
    return InitializeAccountCredentialProofCipher(cipher);
}

bool ReadAccountCredentialLoginRequest(
    PacketBuf& packet,
    AccountCredentialLoginRequest& request) {
    PacketCursorRollback cursor(packet);
    AccountCredentialLoginRequest candidate = {};
    if (!ReadLengthPrefixedText(packet,
                                candidate.member_id,
                                sizeof(candidate.member_id),
                                IsMemberIdByte)) {
        return LoginRequestReadFailure("member-id", packet, candidate);
    }
    if (!ReadLengthPrefixedText(packet,
                                candidate.password_hash,
                                sizeof(candidate.password_hash),
                                IsCredentialByte)) {
        return LoginRequestReadFailure("credential", packet, candidate);
    }
    if (packet.get_byte(candidate.login_kind) != 1) {
        return LoginRequestReadFailure("client-mode-read", packet, candidate);
    }
    if (candidate.login_kind > 3u) {
        return LoginRequestReadFailure("client-mode-range", packet, candidate);
    }
    if (packet.get_int(candidate.login_proof_length) != 1) {
        return LoginRequestReadFailure("proof-length-read", packet, candidate);
    }
    if (candidate.login_proof_length > kMaximumLoginProofLength) {
        return LoginRequestReadFailure("proof-length-range", packet, candidate);
    }
    if (candidate.login_proof_length != 0u &&
        packet.get_binary(
            reinterpret_cast<char*>(candidate.login_proof),
            static_cast<int>(candidate.login_proof_length)) != 1) {
        return LoginRequestReadFailure("proof-body", packet, candidate);
    }
    if (packet.get_int(candidate.client_login_value) != 1) {
        return LoginRequestReadFailure("client-value", packet, candidate);
    }
    if (packet.get_int(candidate.executable_version) != 1) {
        return LoginRequestReadFailure("executable-version", packet, candidate);
    }
    if (packet.get_short(candidate.client_config_word) != 1) {
        return LoginRequestReadFailure("client-config", packet, candidate);
    }
    if (packet.get_int(candidate.runtime_value) != 1) {
        return LoginRequestReadFailure("runtime-value", packet, candidate);
    }
    if (packet.get_byte(candidate.repeat_login_flag) != 1) {
        return LoginRequestReadFailure("repeat-login-read", packet, candidate);
    }
    if (candidate.repeat_login_flag > 1u) {
        return LoginRequestReadFailure("repeat-login-range", packet, candidate);
    }
    if (!ConsumeLoginBlockPadding(packet)) {
        return LoginRequestReadFailure("block-padding", packet, candidate);
    }
    cursor.commit();
    request = candidate;
    return true;
}

bool VerifyAccountCredentialLoginProof(
    const AccountCredentialLoginRequest& request,
    char* proof_text,
    size_t proof_text_capacity) {
    if (!proof_text ||
        proof_text_capacity < kAccountCredentialProofTextCapacity ||
        request.login_proof_length !=
            kAccountCredentialProofCiphertextLength) {
        return false;
    }

    CTEA cipher;
    if (!InitializeAccountCredentialProofCipher(cipher)) {
        return false;
    }

    unsigned char plaintext[kAccountCredentialProofCiphertextLength] = {};
    if (cipher.Decrypt(
            reinterpret_cast<const char*>(request.login_proof),
            reinterpret_cast<char*>(plaintext),
            request.login_proof_length) != CRYPTO_RESULT_OK) {
        return false;
    }

    size_t text_length = 0u;
    while (text_length < sizeof(plaintext) && plaintext[text_length] != 0u) {
        if (!IsMousePasswordByte(plaintext[text_length])) {
            return false;
        }
        ++text_length;
    }
    if (text_length > 6u) {
        return false;
    }
    for (size_t index = text_length; index < sizeof(plaintext); ++index) {
        if (plaintext[index] != 0u) {
            return false;
        }
    }

    char candidate[kAccountCredentialProofTextCapacity] = {};
    if (text_length != 0u) {
        std::memcpy(candidate, plaintext, text_length);
    }
    std::memcpy(proof_text, candidate, sizeof(candidate));
    return true;
}

bool BuildLoginSuccess(PacketBuf& destination,
                       const LoginSuccessReply& reply) {
    if (!reply.relay_ip) {
        return false;
    }
    const size_t relay_ip_length = std::strlen(reply.relay_ip);
    if (relay_ip_length == 0u || relay_ip_length > kMaximumRelayIpLength) {
        return false;
    }
    for (size_t index = 0u; index < relay_ip_length; ++index) {
        const unsigned char value =
            static_cast<unsigned char>(reply.relay_ip[index]);
        if (value < 0x21u || value > 0x7eu) {
            return false;
        }
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginReply(*candidate, true) &&
        candidate->put_byte(reply.account_age) == 1 &&
        candidate->put_byte(reply.pc_room_state) == 1 &&
        candidate->put_byte(reply.channel_environment) == 1 &&
        candidate->put_byte(reply.tournament_account) == 1 &&
        candidate->put_int(static_cast<int>(reply.account_id)) == 1 &&
        candidate->put_int(static_cast<int>(relay_ip_length)) == 1 &&
        candidate->put_str(reply.relay_ip,
                           static_cast<int>(relay_ip_length)) == 1 &&
        candidate->put_int(static_cast<int>(reply.relay_tcp_port)) == 1 &&
        candidate->put_int(static_cast<int>(reply.relay_udp_port)) == 1 &&
        candidate->put_byte(reply.sex) == 1 &&
        candidate->put_byte(reply.reliable_person) == 1 &&
        candidate->put_byte(reply.security_card_active) == 1 &&
        candidate->put_byte(reply.security_card_certified) == 1 &&
        candidate->put_byte(reply.pad_version) == 1 &&
        candidate->put_byte(reply.pad_certified) == 1 &&
        candidate->put_byte(reply.resting_user) == 1 &&
        candidate->put_byte(reply.event_character) == 1 &&
        candidate->put_byte(reply.preliminary_play_type) == 1 &&
        candidate->put_byte(reply.preliminary_team_count) == 1 &&
        candidate->put_byte(reply.gm_account) == 1 &&
        candidate->put_int(
            static_cast<int>(reply.reserved_runtime_value_0)) == 1 &&
        candidate->put_int(
            static_cast<int>(reply.reserved_runtime_value_1)) == 1 &&
        candidate->put_short(reply.time_gate_npc_index) == 1 &&
        candidate->put_byte(reply.reserved_feature_flag_0) == 1 &&
        candidate->put_byte(reply.reserved_feature_flag_1) == 1 &&
        candidate->put_byte(reply.reserved_feature_flag_2) == 1;
    const size_t body_size = 45u + relay_ip_length;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

bool BuildLoginFailure(PacketBuf& destination,
                       uint8_t error_code,
                       const LoginFailureDetail& detail) {
    if (detail.kind != ExpectedFailureDetail(error_code)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginReply(*candidate, false) &&
                 candidate->put_byte(error_code) == 1;
    size_t body_size = 2u;
    if (built) {
        switch (detail.kind) {
        case LOGIN_FAILURE_DETAIL_NONE:
            break;
        case LOGIN_FAILURE_DETAIL_BYTE:
            built = candidate->put_byte(detail.byte_value) == 1;
            body_size += 1u;
            break;
        case LOGIN_FAILURE_DETAIL_SHORT_AND_TWO_DWORDS:
            built = candidate->put_short(detail.short_value) == 1 &&
                    candidate->put_int(
                        static_cast<int>(detail.dword_value_0)) == 1 &&
                    candidate->put_int(
                        static_cast<int>(detail.dword_value_1)) == 1;
            body_size += 10u;
            break;
        case LOGIN_FAILURE_DETAIL_DWORD:
            built = candidate->put_int(
                        static_cast<int>(detail.dword_value_0)) == 1;
            body_size += 4u;
            break;
        default:
            built = false;
            break;
        }
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace login_protocol
