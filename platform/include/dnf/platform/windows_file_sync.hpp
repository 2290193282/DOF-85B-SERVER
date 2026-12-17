#pragma once
#ifdef _WIN32
#include <windows.h>
#include <string>
#include <vector>
#include <utility>
namespace dnf { namespace platform {
namespace file_sync {
class Handle {
    HANDLE value_;
public:
    explicit Handle(HANDLE value=INVALID_HANDLE_VALUE):value_(value){}
    ~Handle(){if(value_!=INVALID_HANDLE_VALUE)CloseHandle(value_);}
    Handle(Handle&& other)noexcept:value_(other.value_){other.value_=INVALID_HANDLE_VALUE;}
    Handle& operator=(Handle&& other)noexcept{if(this!=&other){if(value_!=INVALID_HANDLE_VALUE)CloseHandle(value_);value_=other.value_;other.value_=INVALID_HANDLE_VALUE;}return *this;}
    HANDLE get()const{return value_;}
    bool valid()const{return value_!=INVALID_HANDLE_VALUE;}
private:Handle(const Handle&);Handle& operator=(const Handle&);
};
inline bool Information(HANDLE file,BY_HANDLE_FILE_INFORMATION& info,bool directory){return GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&((info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0)==directory;}
inline bool Same(const BY_HANDLE_FILE_INFORMATION& a,const BY_HANDLE_FILE_INFORMATION& b){return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow;}
inline bool Component(const std::wstring& value){return !value.empty()&&value!=L"."&&value!=L".."&&value.back()!=L'.'&&value.back()!=L' '&&value.find_first_of(L"\\/:<>\"|?*")==std::wstring::npos;}
inline Handle Directory(const std::wstring& path){Handle result(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES|SYNCHRONIZE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));BY_HANDLE_FILE_INFORMATION info{};if(!result.valid()||!Information(result.get(),info,true))return Handle();return result;}
}
inline bool SyncClosedWindowsFiles(const std::string& directory,const std::string& schema,const std::vector<std::string>& files){
    if(directory.empty()||directory.size()>1024||directory.find('\0')!=std::string::npos||files.empty())return false;
    int count=MultiByteToWideChar(936,MB_ERR_INVALID_CHARS,directory.data(),directory.size(),nullptr,0);if(!count)return false;std::wstring path(count,L'\0');MultiByteToWideChar(936,MB_ERR_INVALID_CHARS,directory.data(),directory.size(),&path[0],count);for(auto& c:path)if(c==L'/')c=L'\\';if(path.compare(0,4,L"\\\\?\\")==0)path.erase(0,4);
    if(path.size()<3||path[1]!=L':'||path[2]!=L'\\'||!((path[0]>=L'A'&&path[0]<=L'Z')||(path[0]>=L'a'&&path[0]<=L'z')))return false;std::wstring current=path.substr(0,3);UINT drive=GetDriveTypeW(current.c_str());if(drive!=DRIVE_FIXED&&drive!=DRIVE_RAMDISK)return false;
    std::vector<file_sync::Handle> anchors;auto root=file_sync::Directory(current);if(!root.valid())return false;anchors.push_back(std::move(root));
    for(size_t start=3;start<path.size();){size_t end=path.find(L'\\',start);if(end==std::wstring::npos)end=path.size();auto part=path.substr(start,end-start);if(!file_sync::Component(part))return false;if(current.back()!=L'\\')current+=L'\\';current+=part;auto next=file_sync::Directory(current);if(!next.valid())return false;anchors.push_back(std::move(next));start=end+1;}
    std::wstring database(schema.begin(),schema.end());if(!file_sync::Component(database))return false;if(current.back()!=L'\\')current+=L'\\';current+=database;auto folder=file_sync::Directory(current);if(!folder.valid())return false;BY_HANDLE_FILE_INFORMATION before{};if(!file_sync::Information(folder.get(),before,true))return false;
    for(const auto& filename:files){std::wstring name(filename.begin(),filename.end());if(!file_sync::Component(name))return false;std::wstring full=current+L'\\'+name;file_sync::Handle file(CreateFileW(full.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));BY_HANDLE_FILE_INFORMATION first{},after{},named{};if(!file.valid()||!file_sync::Information(file.get(),first,false)||!FlushFileBuffers(file.get())||!file_sync::Information(file.get(),after,false))return false;file_sync::Handle check(CreateFileW(full.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));if(!check.valid()||!file_sync::Information(check.get(),named,false)||!file_sync::Same(first,after)||!file_sync::Same(after,named))return false;}
    // Directory persistence is required too. Propagate any unsupported/access
    // failure from the OS; a successful file flush alone is not a receipt.
    file_sync::Handle writable(ReOpenFile(folder.get(),GENERIC_WRITE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_FLAG_BACKUP_SEMANTICS));if(!writable.valid()||!FlushFileBuffers(writable.get()))return false;BY_HANDLE_FILE_INFORMATION after{},named{};auto check=file_sync::Directory(current);return check.valid()&&file_sync::Information(folder.get(),after,true)&&file_sync::Information(check.get(),named,true)&&file_sync::Same(before,after)&&file_sync::Same(after,named);
}
} }
#endif
