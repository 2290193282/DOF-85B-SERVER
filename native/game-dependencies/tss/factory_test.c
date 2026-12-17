#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
typedef void*(__cdecl* Factory)(void);
static HANDLE finished;
static DWORD WINAPI deadline(void* unused){(void)unused;if(WaitForSingleObject(finished,20000)==WAIT_TIMEOUT){fprintf(stderr,"SDK test timed out\n");ExitProcess(3);}return 0;}
struct Business{void** table;unsigned sent,punished,protected_messages;};
static int __cdecl send_buffer(struct Business* self,int destination,int first,int second,unsigned serial,unsigned char* data,short length){(void)destination;(void)first;(void)second;(void)serial;if(!data||length<0)return -1;++self->sent;return 0;}
static int __cdecl punish(struct Business* self,int first,int second,unsigned destination,int mode,void* info,char* unused){(void)first;(void)second;(void)destination;(void)mode;(void)info;(void)unused;++self->punished;return 0;}
static int __cdecl protect(struct Business* self,void* message){(void)message;++self->protected_messages;return 0;}
struct Worker{void* object;void** table;int status;};
static DWORD WINAPI client_worker(void* value){
    struct Worker* worker=(struct Worker*)value;unsigned char user[76]={0};
    typedef int(__cdecl* Add)(void*,int,int,unsigned,unsigned,unsigned char*);typedef void(__cdecl* Delete)(void*,int,int,unsigned);
    int index=((Add)worker->table[1])(worker->object,11,0,2,12,user);if(index<=0){worker->status=1;return 1;}
    ((Delete)worker->table[2])(worker->object,11,0,2);worker->status=0;return 0;
}
int main(int argc,char** argv){
    if(argc!=2&&argc!=3)return 2;SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    finished=CreateEventW(NULL,TRUE,FALSE,NULL);HANDLE watcher=CreateThread(NULL,0,deadline,NULL,0,NULL);
    HMODULE module=LoadLibraryA(argv[1]);if(!module){fprintf(stderr,"SDK LoadLibrary failed: %lu\n",GetLastError());return 1;}
    Factory factory=(Factory)GetProcAddress(module,"GetAntiBotInterfaceAll");if(!factory){fprintf(stderr,"Factory export missing\n");return 1;}
    void* object=factory();if(!object){fprintf(stderr,"SDK factory returned null\n");return 1;}
    void** table=*(void***)object;unsigned i;for(i=0;i<16;++i)if(!table[i]){fprintf(stderr,"SDK vtable slot %u missing\n",i);return 1;}
    puts("Native Windows SDK: original factory and 16 vtable slots present");fflush(stdout);
    if(argc==3){
        typedef int(__cdecl* Initialize)(void*,void*,char*);void* callbacks[3]={(void*)send_buffer,(void*)punish,(void*)protect};struct Business business={callbacks,0,0,0};
        Initialize initialize=(Initialize)table[0];int result=initialize(object,NULL,"11");fprintf(stderr,"Initialize invalid business=%d\n",result);if(result!=-1)return 1;
        result=initialize(object,&business,"11");fprintf(stderr,"Initialize native SDK=%d\n",result);fflush(stderr);if(result){
            typedef void*(__cdecl* Lookup)(const char*);typedef const char*(__cdecl* Error)(void);
            Lookup lookup=(Lookup)GetProcAddress(module,"dnf_tss_lookup");Error error=lookup?(Error)lookup("_ZN12tss_sdk_impl15TssSdkFramework14get_last_errorEv"):NULL;if(error)fprintf(stderr,"SDK detail: %s\n",error());error=(Error)GetProcAddress(module,"dnf_tss_last_detail");if(error)fprintf(stderr,"SDK plugin detail: %s\n",error());return 1;
        }
        typedef int(__cdecl* AddClient)(void*,int,int,unsigned,unsigned,unsigned char*);unsigned char user[76]={0};
        result=((AddClient)table[1])(object,11,0,1,12,user);fprintf(stderr,"AddClient index=%d\n",result);if(result<=0)return 1;
        unsigned index=(unsigned)result;
        typedef int(__cdecl* Encrypt)(void*,unsigned,unsigned char*,unsigned,unsigned char*,unsigned*);
        typedef int(__cdecl* Decrypt)(void*,unsigned,unsigned char*,unsigned short,unsigned char*,unsigned short*);
        unsigned char input[64]={0},output[65552];unsigned size=65536;unsigned short short_size=65535;
        memset(output,0xa5,sizeof(output));result=((Encrypt)table[10])(object,index,NULL,1,output,&size);if(result!=-1)return 1;
        result=((Decrypt)table[11])(object,index,NULL,1,output,&short_size);if(result!=-1)return 1;
        size=65536;result=((Encrypt)table[10])(object,index,input,sizeof(input),output,&size);fprintf(stderr,"Encrypt request status=%d size=%u\n",result,size);if(size>65536)return 1;
        {unsigned i;for(i=65536;i<sizeof(output);++i)if(output[i]!=0xa5)return 1;}
        short_size=65535;result=((Decrypt)table[11])(object,index,input,sizeof(input),output,&short_size);fprintf(stderr,"Decrypt request status=%d size=%u\n",result,short_size);
        {unsigned i;for(i=65536;i<sizeof(output);++i)if(output[i]!=0xa5)return 1;}
        typedef void(__cdecl* Process)(void*);((Process)table[4])(object);
        typedef void(__cdecl* DeleteClient)(void*,int,int,unsigned);((DeleteClient)table[2])(object,11,0,1);
        struct Worker worker={object,table,-1};HANDLE thread=CreateThread(NULL,0,client_worker,&worker,0,NULL);if(!thread||WaitForSingleObject(thread,15000)!=WAIT_OBJECT_0||worker.status)return 1;CloseHandle(thread);
        fprintf(stderr,"SDK callbacks send=%u punish=%u protect=%u\n",business.sent,business.punished,business.protected_messages);
    }
    SetEvent(finished);WaitForSingleObject(watcher,INFINITE);CloseHandle(watcher);CloseHandle(finished);return 0;
}
