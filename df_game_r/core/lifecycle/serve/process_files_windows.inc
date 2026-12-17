#include "dnf/platform/windows_service.hpp"
#include <shellapi.h>
#include <vector>
#include <string>
namespace {
HANDLE game_pid_handle=INVALID_HANDLE_VALUE;
std::string game_pid_path;
bool game_startup_committed=false;
bool ReadWindowsPid(HANDLE file,pid_t& result){
    LARGE_INTEGER zero{};if(!SetFilePointerEx(file,zero,nullptr,FILE_BEGIN))return false;char text[32]{};DWORD bytes=0;if(!ReadFile(file,text,sizeof(text)-1,&bytes,nullptr)||!bytes)return false;unsigned long value=0;unsigned position=0;for(;position<bytes&&text[position]>='0'&&text[position]<='9';++position){unsigned digit=text[position]-'0';if(value>(0x7fffffffu-digit)/10)return false;value=value*10+digit;}if(!position||!value)return false;if(position<bytes&&text[position]=='\r')++position;if(position<bytes&&text[position]=='\n')++position;if(position!=bytes)return false;result=static_cast<pid_t>(value);return true;
}
bool SameWindowsInstance(HANDLE process,const char* instance){
    namespace win=dnf::platform::windows;auto expected=win::ExecutablePath(),actual=win::ExecutablePath(process);if(expected.empty()||actual.empty()||_wcsicmp(expected.c_str(),actual.c_str()))return false;
    struct UnicodeString{USHORT length,maximum;wchar_t* buffer;};typedef LONG(WINAPI* QueryProcess)(HANDLE,ULONG,void*,ULONG,ULONG*);auto module=GetModuleHandleW(L"ntdll.dll");auto query=reinterpret_cast<QueryProcess>(GetProcAddress(module,"NtQueryInformationProcess"));if(!query)return false;ULONG size=0;query(process,60,nullptr,0,&size);if(size<sizeof(UnicodeString)||size>1024*1024)return false;std::vector<unsigned char> memory(size);if(query(process,60,memory.data(),size,&size)<0)return false;auto line=reinterpret_cast<UnicodeString*>(memory.data());auto first=reinterpret_cast<uintptr_t>(memory.data()),pointer=reinterpret_cast<uintptr_t>(line->buffer);if(pointer<first||pointer-first>memory.size()||line->length>memory.size()-(pointer-first)||line->length%2)return false;
    std::wstring command(line->buffer,line->length/2);int count=0;wchar_t** words=CommandLineToArgvW(command.c_str(),&count);if(!words)return false;std::wstring wanted(instance,instance+std::strlen(instance));bool same=count>=3&&words[1]==wanted;LocalFree(words);return same;
}
}
bool BeginProcessPidLifecycle(const char* operation,const char* instance){
    if(!IsSafeProcessInstanceName(instance)||!operation||game_pid_handle!=INVALID_HANDLE_VALUE)return false;
    if(std::strcmp(operation,"nofork")&&std::strcmp(operation,"test"))return false;
    if(!CreateDirectoryA("pid",nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;DWORD directory=GetFileAttributesA("pid");if(directory==INVALID_FILE_ATTRIBUTES||!(directory&FILE_ATTRIBUTE_DIRECTORY)||(directory&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    game_pid_path=std::string("pid/")+instance+".pid";game_pid_handle=CreateFileA(game_pid_path.c_str(),GENERIC_READ|GENERIC_WRITE|0x00010000u,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_WRITE_THROUGH,nullptr);if(game_pid_handle==INVALID_HANDLE_VALUE)return false;
    BY_HANDLE_FILE_INFORMATION information{};if(!GetFileInformationByHandle(game_pid_handle,&information)||(information.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||information.nNumberOfLinks!=1){CloseHandle(game_pid_handle);game_pid_handle=INVALID_HANDLE_VALUE;return false;}
    std::string value=std::to_string(GetCurrentProcessId())+"\n";LARGE_INTEGER zero{};DWORD written=0;bool ok=SetFilePointerEx(game_pid_handle,zero,nullptr,FILE_BEGIN)&&SetEndOfFile(game_pid_handle)&&WriteFile(game_pid_handle,value.data(),value.size(),&written,nullptr)&&written==value.size()&&FlushFileBuffers(game_pid_handle);if(!ok)AbortProcessStartup();return ok;
}
bool CommitProcessStartup(){pid_t value=0;if(game_pid_handle==INVALID_HANDLE_VALUE||!ReadWindowsPid(game_pid_handle,value)||value!=static_cast<pid_t>(GetCurrentProcessId()))return false;game_startup_committed=true;dnf::platform::windows::MarkReady();return true;}
bool RemoveOwnedPidFile(){if(game_pid_handle==INVALID_HANDLE_VALUE)return true;pid_t value=0;if(!ReadWindowsPid(game_pid_handle,value)||value!=static_cast<pid_t>(GetCurrentProcessId()))return false;FILE_DISPOSITION_INFO disposition{TRUE};bool ok=SetFileInformationByHandle(game_pid_handle,FileDispositionInfo,&disposition,sizeof(disposition))!=0;CloseHandle(game_pid_handle);game_pid_handle=INVALID_HANDLE_VALUE;return ok;}
void AbortProcessStartup(){if(game_startup_committed)return;if(game_pid_handle!=INVALID_HANDLE_VALUE){FILE_DISPOSITION_INFO disposition{TRUE};SetFileInformationByHandle(game_pid_handle,FileDispositionInfo,&disposition,sizeof(disposition));CloseHandle(game_pid_handle);game_pid_handle=INVALID_HANDLE_VALUE;}}
bool ReadValidatedInstancePid(const char* instance,pid_t* result,char* error,size_t capacity){
    bool valid=false;if(IsSafeProcessInstanceName(instance)&&result){std::string path=std::string("pid/")+instance+".pid";HANDLE input=CreateFileA(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(input!=INVALID_HANDLE_VALUE){BY_HANDLE_FILE_INFORMATION information{};pid_t value=0;if(GetFileInformationByHandle(input,&information)&&!(information.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&information.nNumberOfLinks==1&&ReadWindowsPid(input,value)){HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,value);if(process){valid=WaitForSingleObject(process,0)==WAIT_TIMEOUT&&SameWindowsInstance(process,instance);CloseHandle(process);if(valid)*result=value;}}CloseHandle(input);}}
    if(!valid&&error&&capacity)std::snprintf(error,capacity,"PID does not identify the matching native Game instance");return valid;
}
