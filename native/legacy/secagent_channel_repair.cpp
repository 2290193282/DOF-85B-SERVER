// One-time recovery of the zeroed channel left by the old unconstructed slot.
#include <sys/mman.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>
int main(int argc,char** argv){
    if(argc!=2||std::strcmp(argv[1],"--remove-zero-channel-12"))return 2;
    const char* name="sec/tss_sdk_bus_12";
    int descriptor=shm_open(name,O_RDWR,0);if(descriptor<0){std::perror("open channel 12");return 1;}
    struct stat metadata{};if(fstat(descriptor,&metadata)||metadata.st_size<4104){close(descriptor);return 3;}
    void* view=mmap(nullptr,4104,PROT_READ,MAP_SHARED,descriptor,0);if(view==MAP_FAILED){close(descriptor);return 4;}
    bool zero=true;for(unsigned i=0;i<4104;++i)if(static_cast<const unsigned char*>(view)[i]){zero=false;break;}
    munmap(view,4104);close(descriptor);
    if(!zero){std::fprintf(stderr,"Channel 12 has a nonzero header; preserved\n");return 5;}
    if(shm_unlink(name)){std::perror("unlink uninitialized channel 12");return 6;}
    std::printf("Removed only all-zero channel 12 in this environment's IPC namespace; bytes=%ld\n",static_cast<long>(metadata.st_size));return 0;
}
