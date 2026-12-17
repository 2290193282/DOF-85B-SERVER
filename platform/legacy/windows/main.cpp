#include "dnf/platform/windows_service.hpp"
#include <atomic>
#include <thread>
#include <fstream>
#include <iostream>
#include <fcntl.h>
#include "launch.hpp"
#ifdef DNF_LEGACY_CONST_ARGV
extern int dnf_legacy_main(int,const char**);
#else
extern int dnf_legacy_main(int,char**);
#endif
extern "C" int dnf_bound_socket_count();
extern "C" void dnf_dispatch_signal(int);
#ifndef DNF_LEGACY_STOP_SIGNAL
#define DNF_LEGACY_STOP_SIGNAL 15
#endif

int main(int argc,char** argv) {
    _fmode=_O_BINARY;
    std::setvbuf(stdout,nullptr,_IONBF,0);
    std::setvbuf(stderr,nullptr,_IONBF,0);
    if(argc<3){std::cerr<<"usage: service <instance> <start|run|test|stop>\n";return 2;}
    const std::string argument=argv[1],command=argv[2];
    std::string instance=argument;
    if(instance.compare(0,6,"./cfg/")==0)instance=instance.substr(6);
    if(instance.size()>4&&instance.substr(instance.size()-4)==".cfg")instance.resize(instance.size()-4);
    if(instance.empty()||instance.size()>64||instance.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return 2;
    const std::string pid="./pid/"+instance+".pid";
    namespace win=::dnf::platform::windows;
    if(command=="start"){std::vector<std::string> words(argv+1,argv+argc);words[1]="run";return ::dnf::legacy::Start(words);}
    if(command=="stop")return win::Stop(pid);
    if(command!="run"&&command!="test")return 2;
    std::string error;
    win::Instance owner;
    if(!owner.Acquire("./pid/"+instance+".windows.lock",&error)){std::cerr<<error<<'\n';return 1;}
    // The Windows instance lock is acquired before examining stale legacy PID
    // files. A live process is never displaced by another launcher.
    {
        std::ifstream old(pid.c_str());unsigned long number=0;
        if(old>>number){HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,number);if(process){bool alive=WaitForSingleObject(process,0)==WAIT_TIMEOUT;CloseHandle(process);if(alive){std::cerr<<"PID file belongs to a live process\n";return 1;}}}
    }
    std::remove(pid.c_str());
    std::atomic<bool> finished(false);
    std::thread control([&](){bool ready=false;while(!finished.load()){
#ifndef DNF_GAME_NATIVE
        if(!ready&&dnf_bound_socket_count()>0){win::MarkReady();ready=true;}
#endif
        if(win::StopRequested()){dnf_dispatch_signal(DNF_LEGACY_STOP_SIGNAL);return;}
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }});
    std::vector<char*> forwarded(argv,argv+argc);
    char foreground[]=DNF_LEGACY_FOREGROUND;forwarded[2]=foreground;forwarded.push_back(nullptr);
    int result=1;
    try{
#ifdef DNF_LEGACY_CONST_ARGV
        std::vector<const char*> readonly(forwarded.begin(),forwarded.end());result=dnf_legacy_main(argc,readonly.data());
#else
        result=dnf_legacy_main(argc,forwarded.data());
#endif
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';}catch(...){std::cerr<<"legacy service exception\n";}
    finished.store(true);control.join();std::remove(pid.c_str());
    return win::StopRequested()?0:result;
}
