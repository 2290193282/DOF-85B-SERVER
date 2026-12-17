#pragma once
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <vector>
namespace dnf { namespace platform {
// A Windows equivalent of a non-symlink, single-link owner-only secret file.
// Administrators and SYSTEM remain trusted OS authorities, as root is on Unix.
inline bool PrivateFileAccess(HANDLE file){
    HANDLE token=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;DWORD bytes=0;GetTokenInformation(token,TokenUser,nullptr,0,&bytes);std::vector<unsigned char> user(bytes);bool ok=bytes&&GetTokenInformation(token,TokenUser,user.data(),bytes,&bytes);CloseHandle(token);if(!ok)return false;
    BYTE system[SECURITY_MAX_SID_SIZE],administrators[SECURITY_MAX_SID_SIZE];DWORD system_size=sizeof(system),admin_size=sizeof(administrators);if(!CreateWellKnownSid(WinLocalSystemSid,nullptr,system,&system_size)||!CreateWellKnownSid(WinBuiltinAdministratorsSid,nullptr,administrators,&admin_size))return false;
    auto trusted=[&](PSID sid){return sid&&(EqualSid(sid,reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid)||EqualSid(sid,system)||EqualSid(sid,administrators));};
    PSID owner=nullptr;PACL dacl=nullptr;PSECURITY_DESCRIPTOR security=nullptr;if(GetSecurityInfo(file,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION,&owner,nullptr,&dacl,nullptr,&security)!=ERROR_SUCCESS)return false;
    ok=trusted(owner)&&dacl;for(DWORD i=0;ok&&i<dacl->AceCount;++i){void* raw=nullptr;if(!GetAce(dacl,i,&raw)){ok=false;break;}auto header=static_cast<ACE_HEADER*>(raw);if(header->AceType==ACCESS_ALLOWED_ACE_TYPE){auto ace=static_cast<ACCESS_ALLOWED_ACE*>(raw);DWORD access=GENERIC_ALL|GENERIC_READ|GENERIC_WRITE|FILE_READ_DATA|FILE_WRITE_DATA|FILE_APPEND_DATA|WRITE_DAC|WRITE_OWNER|0x00010000u;if((ace->Mask&access)&&!trusted(&ace->SidStart))ok=false;}else if(header->AceType!=ACCESS_DENIED_ACE_TYPE)ok=false;}
    LocalFree(security);return ok;
}
inline HANDLE OpenReadFile(const char* path,bool secret){
    HANDLE file=CreateFileA(path,GENERIC_READ|READ_CONTROL,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);if(file==INVALID_HANDLE_VALUE)return file;BY_HANDLE_FILE_INFORMATION information{};
    if(!GetFileInformationByHandle(file,&information)||(information.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||(secret&&(information.nNumberOfLinks!=1||!PrivateFileAccess(file)))){CloseHandle(file);return INVALID_HANDLE_VALUE;}return file;
}
} }
#endif
