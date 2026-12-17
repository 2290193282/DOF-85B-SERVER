#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <mutex>
#include <cstdio>
#include <stdexcept>
#include <condition_variable>
#include <chrono>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
namespace SwapProbe {
struct Box {int value;};
static unsigned swaps=0;
void swap(Box& left,Box& right) noexcept {int saved=left.value;left.value=right.value;right.value=saved;++swaps;}
struct MayThrow {};
void swap(MayThrow&,MayThrow&){throw std::runtime_error("ADL swap exception");}
}
static DWORD WINAPI watchdog(void* event){if(WaitForSingleObject(static_cast<HANDLE>(event),5000)==WAIT_TIMEOUT)ExitProcess(3);return 0;}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr),watch=CreateThread(nullptr,0,watchdog,done,0,nullptr);
    static_assert(sizeof(std::filebuf)==136&&sizeof(std::ifstream)==280&&sizeof(std::ostringstream)==180,"vendor C++ ABI");
    {std::ofstream output(argv[1],std::ios::binary|std::ios::trunc);if(!output)return 1;output<<"SDK "<<42<<"\n";output.seekp(0,std::ios::end);output<<"second";output.flush();if(!output)return 1;}
    {std::ifstream input(argv[1],std::ios::binary);std::string line;std::getline(input,line);if(line!="SDK 42")return 1;auto saved=input.tellg();input.seekg(0);std::getline(input,line);if(line!="SDK 42")return 1;input.seekg(saved);std::getline(input,line);if(line!="second")return 1;}
    std::ostringstream formatted;formatted<<"value="<<123456789012345ull;if(formatted.str()!="value=123456789012345")return 1;
    bool caught=false;try{std::string("x").at(10);}catch(const std::out_of_range&){caught=true;}if(!caught)return 1;
    caught=false;try{throw std::runtime_error("runtime marker");}catch(const std::exception& error){caught=std::string(error.what())=="runtime marker";}if(!caught)return 1;
    std::pair<SwapProbe::Box,int> left{{7},11},right{{13},17};left.swap(right);
    if(SwapProbe::swaps!=1||left.first.value!=13||right.first.value!=7||left.second!=17||right.second!=11)return 1;
    std::pair<SwapProbe::MayThrow,int> throws_left,throws_right;
    static_assert(!noexcept(throws_left.swap(throws_right)),"pair swap must honor throwing ADL swap");
    caught=false;try{throws_left.swap(throws_right);}catch(const std::runtime_error&){caught=true;}if(!caught)return 1;
    std::once_flag once;unsigned attempts=0;try{std::call_once(once,[&]{++attempts;throw std::runtime_error("once retry");});}catch(const std::runtime_error&){}
    std::call_once(once,[&]{++attempts;});if(attempts!=2)return 1;
    std::mutex gate;unsigned count=0;auto work=[&]{for(unsigned i=0;i<10000;++i){std::lock_guard<std::mutex> lock(gate);++count;}};
    std::thread one(work),two(work);one.join();two.join();if(count!=20000)return 1;
    std::condition_variable condition;std::unique_lock<std::mutex> lock(gate);auto start=std::chrono::steady_clock::now();
    auto status=condition.wait_for(lock,std::chrono::milliseconds(40));auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
    if(status!=std::cv_status::timeout||elapsed<20||elapsed>1000)return 1;SetEvent(done);WaitForSingleObject(watch,INFINITE);CloseHandle(watch);CloseHandle(done);
    std::remove(argv[1]);std::puts("Native Windows SysV C++ runtime: streams, seek, strings, exceptions and threads passed");return 0;
}
