#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <streambuf>
#include <istream>
#include <ostream>
#include <locale>
#include <new>
#include <limits>

namespace dnf { namespace tss {
namespace {
struct LegacyState {std::uint32_t count;unsigned char value[4];};
struct LegacyFile {FILE* file;bool created;unsigned char pad[3];};

// Linux libstdc++ i386 has a 24-byte __c_lock and an 8-byte mbstate_t.
// MinGW's native filebuf is 32 bytes smaller. Keep the vendor layout while
// performing actual binary file I/O with the Windows CRT. Character streams
// use the native, layout-compatible std::streambuf / std::ios base classes.
class ForeignFilebuf:public std::streambuf {
public:
    unsigned char lock_[24];
    LegacyFile file_;
    std::ios_base::openmode mode_;
    LegacyState state_beg_,state_cur_,state_last_;
    char* buffer_;std::size_t buffer_size_;bool allocated_,reading_,writing_;char putback_;
    char* putback_cur_;char* putback_end_;bool putback_active_;
    const std::codecvt<char,char,std::mbstate_t>* codecvt_;
    char* external_;std::streamsize external_size_;const char* external_next_;char* external_end_;

    ForeignFilebuf():lock_{},file_{},mode_(std::ios_base::openmode(0)),state_beg_{},state_cur_{},state_last_{},
        buffer_(nullptr),buffer_size_(8192),allocated_(false),reading_(false),writing_(false),putback_(0),
        putback_cur_(nullptr),putback_end_(nullptr),putback_active_(false),codecvt_(nullptr),external_(nullptr),external_size_(0),external_next_(nullptr),external_end_(nullptr){setg(nullptr,nullptr,nullptr);setp(nullptr,nullptr);}
    ~ForeignFilebuf() override{close();}
    ForeignFilebuf* open(const char* path,std::ios_base::openmode mode){
        if(file_.file)return nullptr;
        const auto flags=mode&~(std::ios_base::ate|std::ios_base::binary);
        const char* text=nullptr;
        if(flags==std::ios_base::in)text="rb";
        else if(flags==std::ios_base::out||flags==(std::ios_base::out|std::ios_base::trunc))text="wb";
        else if(flags==std::ios_base::app||flags==(std::ios_base::out|std::ios_base::app))text="ab";
        else if(flags==(std::ios_base::in|std::ios_base::out))text="r+b";
        else if(flags==(std::ios_base::in|std::ios_base::out|std::ios_base::trunc))text="w+b";
        else if(flags==(std::ios_base::in|std::ios_base::app)||flags==(std::ios_base::in|std::ios_base::out|std::ios_base::app))text="a+b";
        if(!text)return nullptr;
        file_.file=std::fopen(path,text);if(!file_.file)return nullptr;file_.created=true;mode_=mode;
        try{buffer_=new char[buffer_size_?buffer_size_:1];allocated_=true;}catch(...){std::fclose(file_.file);file_={};throw;}
        if((mode&std::ios_base::ate)&&_fseeki64(file_.file,0,SEEK_END)){close();return nullptr;}
        setg(buffer_,buffer_,buffer_);setp(nullptr,nullptr);return this;
    }
    ForeignFilebuf* close(){
        if(!file_.file)return nullptr;bool ok=sync()==0;
        if(file_.created&&std::fclose(file_.file))ok=false;file_={};
        if(allocated_)delete[]buffer_;buffer_=nullptr;allocated_=reading_=writing_=false;mode_=std::ios_base::openmode(0);
        setg(nullptr,nullptr,nullptr);setp(nullptr,nullptr);return ok?this:nullptr;
    }
protected:
    int_type underflow() override{
        if(!file_.file||!(mode_&std::ios_base::in))return traits_type::eof();
        if(gptr()&&gptr()<egptr())return traits_type::to_int_type(*gptr());
        if(writing_&&std::fflush(file_.file))return traits_type::eof();writing_=false;reading_=true;
        const std::size_t n=std::fread(buffer_,1,buffer_size_?buffer_size_:1,file_.file);setg(buffer_,buffer_,buffer_+n);
        return n?traits_type::to_int_type(*gptr()):traits_type::eof();
    }
    int_type overflow(int_type character=traits_type::eof()) override{
        if(!file_.file||!(mode_&std::ios_base::out))return traits_type::eof();
        if(!prepare_output())return traits_type::eof();
        if(traits_type::eq_int_type(character,traits_type::eof()))return std::fflush(file_.file)?traits_type::eof():traits_type::not_eof(character);
        return std::fputc(traits_type::to_char_type(character),file_.file)==EOF?traits_type::eof():character;
    }
    std::streamsize xsgetn(char* output,std::streamsize count) override{
        std::streamsize done=0;while(done<count){if(!gptr()||gptr()==egptr()){if(traits_type::eq_int_type(underflow(),traits_type::eof()))break;}
            auto n=(std::min)(count-done,static_cast<std::streamsize>(egptr()-gptr()));std::memcpy(output+done,gptr(),static_cast<std::size_t>(n));gbump(static_cast<int>(n));done+=n;}return done;
    }
    std::streamsize xsputn(const char* input,std::streamsize count) override{
        if(count<=0||!file_.file||!(mode_&std::ios_base::out)||!prepare_output())return 0;
        return static_cast<std::streamsize>(std::fwrite(input,1,static_cast<std::size_t>(count),file_.file));
    }
    int sync() override{
        if(!file_.file)return 0;
        if(reading_&&gptr()&&egptr()>gptr()&&_fseeki64(file_.file,-static_cast<long long>(egptr()-gptr()),SEEK_CUR))return -1;
        setg(buffer_,buffer_,buffer_);reading_=false;
        if(writing_&&std::fflush(file_.file))return -1;writing_=false;return 0;
    }
    pos_type seekoff(off_type offset,std::ios_base::seekdir direction,std::ios_base::openmode) override{
        if(!file_.file||sync())return pos_type(off_type(-1));int origin=direction==std::ios_base::beg?SEEK_SET:(direction==std::ios_base::cur?SEEK_CUR:(direction==std::ios_base::end?SEEK_END:-1));
        if(origin<0||_fseeki64(file_.file,offset,origin))return pos_type(off_type(-1));return pos_type(_ftelli64(file_.file));
    }
    pos_type seekpos(pos_type position,std::ios_base::openmode which) override{return seekoff(off_type(position),std::ios_base::beg,which);}
    int_type pbackfail(int_type value=traits_type::eof()) override{
        if(!file_.file||!(mode_&std::ios_base::in)||sync())return traits_type::eof();auto position=_ftelli64(file_.file);if(position<=0||_fseeki64(file_.file,-1,SEEK_CUR))return traits_type::eof();
        if(traits_type::eq_int_type(value,traits_type::eof()))return traits_type::not_eof(value);
        putback_=traits_type::to_char_type(value);setg(&putback_,&putback_,&putback_+1);return value;
    }
    std::streambuf* setbuf(char*,std::streamsize size) override{if(!file_.file&&size==0)buffer_size_=1;return this;}
    void imbue(const std::locale&) override{sync();}
private:
    bool prepare_output(){if(reading_&&sync())return false;writing_=true;return true;}
};
class ForeignIfstream:public std::istream{public:ForeignFilebuf buffer;ForeignIfstream():std::istream(nullptr),buffer(){init(&buffer);}~ForeignIfstream()override{}};
class ForeignOfstream:public std::ostream{public:ForeignFilebuf buffer;ForeignOfstream():std::ostream(nullptr),buffer(){init(&buffer);}~ForeignOfstream()override{}};
static_assert(sizeof(ForeignFilebuf)==136&&sizeof(ForeignIfstream)==280&&sizeof(ForeignOfstream)==276,"Linux i386 stream ABI");
extern "C" void foreign_filebuf_ctor(void* self){new(self)ForeignFilebuf();}
extern "C" void* foreign_filebuf_open(ForeignFilebuf* self,const char* path,std::ios_base::openmode mode){return self->open(path,mode);}
extern "C" void* foreign_filebuf_close(ForeignFilebuf* self){return self->close();}
extern "C" bool foreign_basicfile_open(const LegacyFile* self){return self->file!=nullptr;}
extern "C" void foreign_basicfile_destroy(LegacyFile* self){if(self->file&&self->created)std::fclose(self->file);self->file=nullptr;self->created=false;}
}
void* ResolveStreamImport(const char* name){
    if(std::strcmp(name,"_ZNSt13basic_filebufIcSt11char_traitsIcEEC1Ev")==0)return reinterpret_cast<void*>(&foreign_filebuf_ctor);
    if(std::strcmp(name,"_ZNSt13basic_filebufIcSt11char_traitsIcEE4openEPKcSt13_Ios_Openmode")==0)return reinterpret_cast<void*>(&foreign_filebuf_open);
    if(std::strcmp(name,"_ZNSt13basic_filebufIcSt11char_traitsIcEE5closeEv")==0)return reinterpret_cast<void*>(&foreign_filebuf_close);
    if(std::strcmp(name,"_ZNKSt12__basic_fileIcE7is_openEv")==0)return reinterpret_cast<void*>(&foreign_basicfile_open);
    if(std::strcmp(name,"_ZNSt12__basic_fileIcED1Ev")==0)return reinterpret_cast<void*>(&foreign_basicfile_destroy);
    if(std::strcmp(name,"_ZTVSt13basic_filebufIcSt11char_traitsIcEE")==0){static ForeignFilebuf probe;return *reinterpret_cast<void***>(&probe)-2;}
    if(std::strcmp(name,"_ZTVSt14basic_ifstreamIcSt11char_traitsIcEE")==0){static ForeignIfstream probe;return *reinterpret_cast<void***>(&probe)-3;}
    if(std::strcmp(name,"_ZTVSt14basic_ofstreamIcSt11char_traitsIcEE")==0){static ForeignOfstream probe;return *reinterpret_cast<void***>(&probe)-3;}
    return nullptr;
}
} }
