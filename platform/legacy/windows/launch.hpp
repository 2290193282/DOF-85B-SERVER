#pragma once
#include "dnf/platform/windows_service.hpp"
namespace dnf { namespace legacy {
inline std::wstring Widen(const std::string& text){int n=MultiByteToWideChar(CP_ACP,0,text.data(),static_cast<int>(text.size()),nullptr,0);std::wstring wide(n,L'\0');if(n)MultiByteToWideChar(CP_ACP,0,text.data(),static_cast<int>(text.size()),&wide[0],n);return wide;}
inline std::wstring Quote(const std::wstring& text){std::wstring out=L"\"";size_t slashes=0;for(wchar_t c:text){if(c==L'\\'){++slashes;continue;}out.append(c==L'\"'?slashes*2+1:slashes,L'\\');slashes=0;out+=c;}out.append(slashes*2,L'\\');out+=L'\"';return out;}
inline int Start(const std::vector<std::string>& args){
    namespace win=::dnf::platform::windows;
    std::wstring executable=win::ExecutablePath();if(executable.empty())return 1;
    std::wstring command=Quote(executable);for(const auto& arg:args)command+=L" "+Quote(Widen(arg));
    std::vector<wchar_t> buffer(command.begin(),command.end());buffer.push_back(0);
    STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION child{};
    if(!::dnf::platform::MakeDirectory("./log"))return 1;
    SECURITY_ATTRIBUTES attributes{sizeof(attributes),nullptr,TRUE};
    HANDLE console=CreateFileW(L"./log/windows-console.log",FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,&attributes,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    HANDLE input=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&attributes,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(console==INVALID_HANDLE_VALUE||input==INVALID_HANDLE_VALUE){if(console!=INVALID_HANDLE_VALUE)CloseHandle(console);if(input!=INVALID_HANDLE_VALUE)CloseHandle(input);return 1;}
    startup.dwFlags=STARTF_USESTDHANDLES;startup.hStdOutput=console;startup.hStdError=console;startup.hStdInput=input;
    bool created=CreateProcessW(executable.c_str(),buffer.data(),nullptr,nullptr,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child)!=0;
    CloseHandle(input);CloseHandle(console);if(!created)return 1;
    HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,win::EventName(L"ready",child.dwProcessId).c_str());
    if(!ready){TerminateProcess(child.hProcess,1);CloseHandle(child.hThread);CloseHandle(child.hProcess);return 1;}
    ResumeThread(child.hThread);CloseHandle(child.hThread);HANDLE waits[]={child.hProcess,ready};
#ifdef DNF_GAME_NATIVE
    const DWORD startup_timeout=600000;
#else
    const DWORD startup_timeout=15000;
#endif
    DWORD result=WaitForMultipleObjects(2,waits,FALSE,startup_timeout);bool ok=result==WAIT_OBJECT_0+1&&WaitForSingleObject(child.hProcess,0)==WAIT_TIMEOUT;
    if(!ok&&WaitForSingleObject(child.hProcess,0)==WAIT_TIMEOUT){HANDLE stop=OpenEventW(EVENT_MODIFY_STATE,FALSE,win::EventName(L"stop",child.dwProcessId).c_str());if(stop){SetEvent(stop);CloseHandle(stop);}if(WaitForSingleObject(child.hProcess,3000)==WAIT_TIMEOUT)TerminateProcess(child.hProcess,1);}
    CloseHandle(ready);CloseHandle(child.hProcess);return ok?0:1;
}
} }
