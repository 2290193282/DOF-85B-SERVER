#ifndef CN12_JUMPING_CREATION_STATUS_H_
#define CN12_JUMPING_CREATION_STATUS_H_
#include "old_game/activity/schedule/cn12_jumping_creation_profile.h"

namespace cn12_jumping_creation {
// These are internal DB_Q/DISPATCH_Q signal4 envelope magics, not client opcodes.
static constexpr uint32_t kStatusRequestMagic=UINT32_C(0x3151544a);
static constexpr uint32_t kStatusReplyMagic=UINT32_C(0x3152544a);
static constexpr uint32_t kExcludedJobMask=(UINT32_C(1)<<9)|(UINT32_C(1)<<10);
static constexpr uint32_t kCapabilityMarker=10028;
enum StatusQueryResult { kStatusOk=0,kStatusNotReady=1,kStatusDbFailure=2 };
#pragma pack(push,1)
struct JumpStatusRequest {
    uint32_t magic;
    uint16_t version;
    uint16_t byte_size;
    uint32_t account_id;
    int32_t server_group;
    uint64_t session_nonce; // Must change on every login/list-session generation.
    int32_t user_idx;
    uint32_t reserved;
};
struct JumpStatusReply {
    JumpStatusRequest identity;
    uint32_t result;
    uint32_t remaining;
    uint32_t pending;
    uint32_t charac_no;
    uint32_t level;
    uint32_t excluded_job_mask;
    uint32_t capability_marker;
    uint32_t reserved;
};
#pragma pack(pop)
static_assert(sizeof(JumpStatusRequest)==32&&sizeof(JumpStatusReply)==64,"status envelopes are exact fixed sizes");
inline bool ValidStatusIdentity(const JumpStatusRequest& r){return r.version==1&&r.account_id!=0&&r.server_group>=0&&r.server_group<18&&r.session_nonce!=0&&r.user_idx>=0&&r.reserved==0;}
inline bool ValidateStatusRequest(const JumpStatusRequest& r){return r.magic==kStatusRequestMagic&&r.byte_size==sizeof(JumpStatusRequest)&&ValidStatusIdentity(r);}
inline bool ValidateStatusReply(const JumpStatusReply& r,const JumpStatusRequest& expected){
    if(!ValidateStatusRequest(expected)||r.identity.magic!=kStatusReplyMagic||r.identity.byte_size!=sizeof(JumpStatusReply)||!ValidStatusIdentity(r.identity)||r.identity.account_id!=expected.account_id||r.identity.server_group!=expected.server_group||r.identity.session_nonce!=expected.session_nonce||r.identity.user_idx!=expected.user_idx||r.result>kStatusDbFailure||r.remaining>1||r.pending>1||r.level!=20||r.excluded_job_mask!=kExcludedJobMask||r.capability_marker!=kCapabilityMarker||r.reserved!=0)return false;
    if(r.result!=kStatusOk)return r.remaining==0&&r.pending==0&&r.charac_no==0;
    return r.remaining?(r.pending==0&&r.charac_no==0):(r.charac_no!=0);
}
inline bool MakeStatusReply(const JumpStatusRequest& request,uint32_t result,bool remaining,bool pending,uint32_t charac_no,JumpStatusReply* output){
    if(!output||!ValidateStatusRequest(request))return false;JumpStatusReply r={};r.identity=request;r.identity.magic=kStatusReplyMagic;r.identity.byte_size=sizeof(r);r.result=result;r.remaining=remaining?1u:0u;r.pending=pending?1u:0u;r.charac_no=charac_no;r.level=20;r.excluded_job_mask=kExcludedJobMask;r.capability_marker=kCapabilityMarker;if(!ValidateStatusReply(r,request))return false;*output=r;return true;
}
// Envelope classification is exact length+magic; invalid extension/status must
// never fall through to ordinary SIG_CREATE_CHARAC. Codecs explicitly use LE.
inline void EncodeStatusIdentity(const JumpStatusRequest& r,unsigned char* b){wire_detail::WriteLe(b,r.magic,4);wire_detail::WriteLe(b+4,r.version,2);wire_detail::WriteLe(b+6,r.byte_size,2);wire_detail::WriteLe(b+8,r.account_id,4);wire_detail::WriteLe(b+12,static_cast<uint32_t>(r.server_group),4);wire_detail::WriteLe(b+16,r.session_nonce,8);wire_detail::WriteLe(b+24,static_cast<uint32_t>(r.user_idx),4);wire_detail::WriteLe(b+28,r.reserved,4);}
inline JumpStatusRequest DecodeStatusIdentity(const unsigned char* b){JumpStatusRequest r={};r.magic=static_cast<uint32_t>(wire_detail::ReadLe(b,4));r.version=static_cast<uint16_t>(wire_detail::ReadLe(b+4,2));r.byte_size=static_cast<uint16_t>(wire_detail::ReadLe(b+6,2));r.account_id=static_cast<uint32_t>(wire_detail::ReadLe(b+8,4));r.server_group=static_cast<int32_t>(wire_detail::ReadLe(b+12,4));r.session_nonce=wire_detail::ReadLe(b+16,8);r.user_idx=static_cast<int32_t>(wire_detail::ReadLe(b+24,4));r.reserved=static_cast<uint32_t>(wire_detail::ReadLe(b+28,4));return r;}
inline bool EncodeStatusRequest(const JumpStatusRequest& r,void* dst,size_t size){if(!dst||size!=sizeof(r)||!ValidateStatusRequest(r))return false;unsigned char b[32]={};EncodeStatusIdentity(r,b);memcpy(dst,b,sizeof(b));return true;}
inline bool DecodeStatusRequest(const void* src,size_t size,JumpStatusRequest* dst){if(!src||!dst||size!=sizeof(JumpStatusRequest))return false;JumpStatusRequest r=DecodeStatusIdentity(static_cast<const unsigned char*>(src));if(!ValidateStatusRequest(r))return false;*dst=r;return true;}
inline bool EncodeStatusReply(const JumpStatusReply& r,const JumpStatusRequest& expected,void* dst,size_t size){if(!dst||size!=sizeof(r)||!ValidateStatusReply(r,expected))return false;unsigned char b[64]={};EncodeStatusIdentity(r.identity,b);const uint32_t fields[]={r.result,r.remaining,r.pending,r.charac_no,r.level,r.excluded_job_mask,r.capability_marker,r.reserved};for(size_t i=0;i<8;++i)wire_detail::WriteLe(b+32+i*4,fields[i],4);memcpy(dst,b,sizeof(b));return true;}
inline bool DecodeStatusReply(const void* src,size_t size,const JumpStatusRequest& expected,JumpStatusReply* dst){if(!src||!dst||size!=sizeof(JumpStatusReply))return false;const unsigned char* b=static_cast<const unsigned char*>(src);JumpStatusReply r={};r.identity=DecodeStatusIdentity(b);uint32_t f[8];for(size_t i=0;i<8;++i)f[i]=static_cast<uint32_t>(wire_detail::ReadLe(b+32+i*4,4));r.result=f[0];r.remaining=f[1];r.pending=f[2];r.charac_no=f[3];r.level=f[4];r.excluded_job_mask=f[5];r.capability_marker=f[6];r.reserved=f[7];if(!ValidateStatusReply(r,expected))return false;*dst=r;return true;}
} // namespace cn12_jumping_creation
#endif
