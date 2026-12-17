#ifndef OLDSRV_LOGIN_PACKET_DISPATCH_LOGIN_PROTOCOL_H_
#define OLDSRV_LOGIN_PACKET_DISPATCH_LOGIN_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace login_protocol {

enum {
    kMemberIdCapacity = 24,
    kPasswordHashCapacity = 132,
    kMaximumLoginProofLength = 127,
    kAccountCredentialProofCiphertextLength = 8,
    kAccountCredentialProofTextCapacity = 7,
};

// Production admission gate for the CN account-credential proof.  It
// initializes the same fixed-key CTEA primitive used by the recovered client
// writer and by the official 0828 mouse-password login path.
bool IsAccountCredentialProofVerifierReady();

struct AccountCredentialLoginRequest {
    char member_id[kMemberIdCapacity];
    char password_hash[kPasswordHashCapacity];
    uint8_t login_kind;  // Client parser mode 0..3; mode 3 maps to DB state 0.
    uint32_t login_proof_length;
    uint8_t login_proof[kMaximumLoginProofLength];
    uint32_t client_login_value;
    uint32_t executable_version;
    uint16_t client_config_word;
    uint32_t runtime_value;
    uint8_t repeat_login_flag;
};

// Reads the complete CMD1 body emitted by the registered account-credential
// client path, including validated zero block padding.  The optional raw-16 writer branch is deliberately absent:
// the writer's sole registered caller passes NULL, so accepting it would make
// the server parse a packet that this client cannot send normally.
bool ReadAccountCredentialLoginRequest(
    PacketBuf& packet,
    AccountCredentialLoginRequest& request);

// Decrypts and validates the exact eight-byte proof emitted by
// Client_SendLoginRequest.  On success, proof_text receives the zero-
// terminated mouse-password text consumed by SIG_LOGIN_DATA; on failure the
// caller's output buffer is left unchanged.
bool VerifyAccountCredentialLoginProof(
    const AccountCredentialLoginRequest& request,
    char* proof_text,
    size_t proof_text_capacity);

struct LoginSuccessReply {
    uint8_t account_age;
    uint8_t pc_room_state;
    uint8_t channel_environment;
    uint8_t tournament_account;
    uint32_t account_id;
    const char* relay_ip;
    uint32_t relay_tcp_port;
    uint32_t relay_udp_port;
    uint8_t sex;
    uint8_t reliable_person;
    uint8_t security_card_active;
    uint8_t security_card_certified;
    uint8_t pad_version;
    uint8_t pad_certified;
    uint8_t resting_user;
    uint8_t event_character;
    uint8_t preliminary_play_type;
    uint8_t preliminary_team_count;
    uint8_t gm_account;
    uint32_t reserved_runtime_value_0;
    uint32_t reserved_runtime_value_1;
    uint16_t time_gate_npc_index;
    uint8_t reserved_feature_flag_0;
    uint8_t reserved_feature_flag_1;
    uint8_t reserved_feature_flag_2;
};

bool BuildLoginSuccess(PacketBuf& destination,
                       const LoginSuccessReply& reply);

enum LoginFailureDetailKind {
    LOGIN_FAILURE_DETAIL_NONE = 0,
    LOGIN_FAILURE_DETAIL_BYTE,
    LOGIN_FAILURE_DETAIL_SHORT_AND_TWO_DWORDS,
    LOGIN_FAILURE_DETAIL_DWORD,
};

struct LoginFailureDetail {
    LoginFailureDetailKind kind;
    uint8_t byte_value;
    uint16_t short_value;
    uint32_t dword_value_0;
    uint32_t dword_value_1;
};

// Target CMD1 only has command-specific failure tails for error 72 (u8),
// error 161 (u16,u32,u32), and error 235 (u32).  The detail tag must match the
// error code so callers cannot accidentally append a legacy or guessed tail.
bool BuildLoginFailure(PacketBuf& destination,
                       uint8_t error_code,
                       const LoginFailureDetail& detail);

}  // namespace login_protocol

#endif  // OLDSRV_LOGIN_PACKET_DISPATCH_LOGIN_PROTOCOL_H_
