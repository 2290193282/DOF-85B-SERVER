#include "dnf/platform/windows_service.hpp"
#include <atomic>
#include <thread>
#include <cstdio>
#include <cstring>
#include <vector>
extern int dnf_legacy_main(int,const char**);
extern "C" void dnf_dispatch_signal(int);
extern "C" void dnf_security_mark_ready(){dnf::platform::windows::MarkReady();}
int main(int argc,char** argv){
    namespace win=dnf::platform::windows;
    if(argc==2&&std::strcmp(argv[1],"--windows-stop")==0)return win::Stop("pid/launcher.pid");
    if(!dnf::platform::MakeDirectory("./log")||!std::freopen("./log/windows-console.log","a",stdout)||!std::freopen("./log/windows-error.log","a",stderr))return 1;
    std::setvbuf(stdout,nullptr,_IONBF,0);std::setvbuf(stderr,nullptr,_IONBF,0);
    win::Instance owner;std::string error;if(!owner.Acquire("pid/launcher.pid",&error)){std::fprintf(stderr,"%s\n",error.c_str());return 1;}
    HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,win::EventName(L"ready",GetCurrentProcessId()).c_str());if(!ready)return 1;
    std::atomic<bool> finished(false);std::thread control([&](){while(!finished.load()){if(win::StopRequested())dnf_dispatch_signal(15);std::this_thread::sleep_for(std::chrono::milliseconds(25));}});
    std::vector<const char*> arguments;arguments.push_back(DNF_LEGACY_SECURITY_ROLE_NAME);for(int i=1;i<argc;++i){if(std::strcmp(argv[i],"-d"))arguments.push_back(argv[i]);}arguments.push_back(nullptr);
    int result=1;try{result=dnf_legacy_main(arguments.size()-1,arguments.data());}catch(const std::exception& exception){std::fprintf(stderr,"Native security service: %s\n",exception.what());}catch(...){std::fprintf(stderr,"Native security service exception\n");}
    finished.store(true);control.join();CloseHandle(ready);return win::StopRequested()?0:result;
}
