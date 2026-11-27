#include "platform/windows/ui_integrity.h"
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <algorithm>
#include <atomic>
#include <exception>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace lume::platform::windows {
namespace {
#include "ui_integrity_manifest.h"
namespace fs=std::filesystem;
std::wstring Native(const fs::path& path){
    auto text=path.wstring();std::replace(text.begin(),text.end(),L'/',L'\\');
    if(text.rfind(L"\\\\?\\",0)==0)return text;
    if(text.rfind(L"\\\\",0)==0)return L"\\\\?\\UNC\\"+text.substr(2);
    return L"\\\\?\\"+text;
}
struct Handle {
    HANDLE value=INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE file):value(file){}
    ~Handle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
};
// One SHA-256 provider per verification thread; each file only creates a hash
// object. A failed open is retried by the next file, as when each opened its own.
struct Sha256 {
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    Sha256()=default;
    Sha256(const Sha256&)=delete;
    Sha256& operator=(const Sha256&)=delete;
    ~Sha256(){if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);}
    BCRYPT_ALG_HANDLE Get(){
        if(!algorithm&&BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)algorithm=nullptr;
        return algorithm;
    }
};
struct Hash {
    BCRYPT_HASH_HANDLE hash=nullptr;
    explicit Hash(Sha256& provider){
        if(const auto algorithm=provider.Get())
            BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0);
    }
    ~Hash(){if(hash)BCryptDestroyHash(hash);}
    bool Add(const void* data,ULONG length){return hash&&BCryptHashData(hash,static_cast<PUCHAR>(const_cast<void*>(data)),length,0)>=0;}
    std::string Finish(){
        std::array<UCHAR,32> digest{};
        if(!hash||BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)<0)return {};
        std::string text;constexpr char hex[]="0123456789abcdef";
        for(const auto byte:digest){text+=hex[byte>>4];text+=hex[byte&15];}return text;
    }
};
bool Relative(const UiIntegrityEntry& entry){
    if(entry.relative.empty()||entry.relative.size()>240||entry.relative.find_first_of(L"\\:")!=entry.relative.npos||
       entry.sha256.size()!=64||entry.sha256.find_first_not_of("0123456789abcdef")!=entry.sha256.npos||entry.bytes>64ULL*1024*1024)return false;
    const fs::path path(entry.relative);
    if(path.is_absolute()||path.has_root_path())return false;
    for(const auto& part:path)if(part.empty()||part==L"."||part==L".."||part.native().back()==L'.'||part.native().back()==L' ')return false;
    return true;
}
bool Directory(const fs::path& root,bool create){
    if(!root.is_absolute())return false;
    auto current=root.root_path();
    for(const auto& part:root.relative_path()){
        if(part==L"."||part==L"..")return false;
        current/=part;
        auto attributes=GetFileAttributesW(Native(current).c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES&&create){
            if(!CreateDirectoryW(Native(current).c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
            attributes=GetFileAttributesW(Native(current).c_str());
        }
        if(attributes==INVALID_FILE_ATTRIBUTES||!(attributes&FILE_ATTRIBUTE_DIRECTORY)||(attributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    }
    return true;
}
// Identity and times of a file as it was hashed. Writing, truncating, replacing
// or renaming the file changes at least one of them.
struct FileStamp {
    DWORD volume=0;
    std::uint64_t index=0,bytes=0;
    std::int64_t written=0,changed=0;
    bool operator==(const FileStamp& other)const{
        return volume==other.volume&&index==other.index&&bytes==other.bytes&&written==other.written&&changed==other.changed;
    }
};
bool Stamp(HANDLE file,FileStamp& stamp){
    BY_HANDLE_FILE_INFORMATION info{};FILE_BASIC_INFO basic{};
    if(file==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(file,&info)||
        !GetFileInformationByHandleEx(file,FileBasicInfo,&basic,sizeof(basic))||
        (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return false;
    stamp.volume=info.dwVolumeSerialNumber;
    stamp.index=(static_cast<std::uint64_t>(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
    stamp.bytes=(static_cast<std::uint64_t>(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    stamp.written=basic.LastWriteTime.QuadPart;stamp.changed=basic.ChangeTime.QuadPart;
    return true;
}
// Each page window verifies the whole tree before it loads, and after the
// scanner's cache expires every first read waits for a scan again. A file this
// process already hashed is not read again while its stamp is unchanged. A
// file written in the last two seconds is not remembered: a later write in the
// same clock tick would leave its times as they were.
// This catches damage, not tampering: SetFileInformationByHandle(FileBasicInfo)
// can restore both times after a same-length write in place, which keeps the
// whole stamp. Whoever can write the install directory can replace the shell
// itself, and a page reads its files after this check anyway. Tamper detection
// would need a stamp user mode cannot set, such as the file's USN.
struct Verified { std::string sha256; FileStamp stamp; };
std::mutex verifiedMutex;
std::unordered_map<std::wstring,Verified> verified;
bool Remembered(const std::wstring& path,const UiIntegrityEntry& entry){
    FileStamp expected;
    {
        std::lock_guard lock(verifiedMutex);
        const auto found=verified.find(path);
        if(found==verified.end()||found->second.sha256!=entry.sha256)return false;
        expected=found->second.stamp;
    }
    // Attribute access only: this neither reads the bytes nor waits for a scan.
    Handle file(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    FileStamp current;
    return Stamp(file.value,current)&&current==expected;
}
void Remember(const std::wstring& path,const UiIntegrityEntry& entry,const FileStamp& stamp){
    FILETIME now{};GetSystemTimeAsFileTime(&now);
    const auto current=static_cast<std::int64_t>((static_cast<std::uint64_t>(now.dwHighDateTime)<<32)|now.dwLowDateTime);
    if(current-std::max(stamp.written,stamp.changed)<2LL*10000000)return;
    std::lock_guard lock(verifiedMutex);
    verified[path]=Verified{entry.sha256,stamp};
}
bool Matches(Sha256& sha,const fs::path& root,const UiIntegrityEntry& entry){
    const auto path=root/fs::path(entry.relative);
    if(!Directory(path.parent_path(),false))return false;
    const auto native=Native(path);
    if(Remembered(native,entry))return true;
    Handle file(CreateFileW(native.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    FileStamp stamp;
    if(!Stamp(file.value,stamp)||stamp.bytes!=entry.bytes)return false;
    Hash hash(sha);std::array<unsigned char,65536> buffer{};DWORD read=0;
    for(;;){
        if(!ReadFile(file.value,buffer.data(),static_cast<DWORD>(buffer.size()),&read,nullptr))return false;
        if(!read)break;
        if(!hash.Add(buffer.data(),read))return false;
    }
    if(hash.Finish()!=entry.sha256)return false;
    Remember(native,entry,stamp);
    return true;
}
// The scanner checks each file on its first read, about 8 ms a file when its
// cache is cold, so one thread took 5 to 10 s for the whole tree at startup.
// Several threads overlap those waits. Stops early once a file fails if asked.
std::vector<char> MatchEach(const fs::path& root,const std::vector<UiIntegrityEntry>& entries,bool stopOnFailure){
    std::vector<char> matched(entries.size(),0);
    std::atomic<std::size_t> next{0};
    std::atomic<bool> failed{false};
    std::mutex errorMutex;std::exception_ptr error;
    const auto work=[&]{
        try{
            Sha256 sha;
            for(std::size_t index;!(stopOnFailure&&failed.load())&&(index=next.fetch_add(1))<entries.size();){
                matched[index]=Matches(sha,root,entries[index]);
                if(!matched[index])failed.store(true);
            }
        }catch(...){
            std::lock_guard lock(errorMutex);
            if(!error)error=std::current_exception();
            failed.store(true);next.store(entries.size());
        }
    };
    std::vector<std::thread> workers;
    const auto count=std::min<std::size_t>(entries.size()/16,7);
    for(std::size_t index=0;index<count;++index){
        try{workers.emplace_back(work);}catch(...){break;}
    }
    work();
    for(auto& worker:workers)worker.join();
    if(error)std::rethrow_exception(error);
    return matched;
}
bool AllMatch(const fs::path& root,const std::vector<UiIntegrityEntry>& entries){
    const auto matched=MatchEach(root,entries,true);
    return std::all_of(matched.begin(),matched.end(),[](char value){return value!=0;});
}
bool CopyVerified(Sha256& sha,const fs::path& source,const fs::path& cache,const UiIntegrityEntry& entry){
    const auto from=source/fs::path(entry.relative),to=cache/fs::path(entry.relative);
    if(!Directory(from.parent_path(),false)||!Directory(to.parent_path(),true))return false;
    // Bound the snapshot before writing. It remains pinned against concurrent
    // write/delete and is checked again before the atomic destination rename.
    Handle input(CreateFileW(Native(from).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if(input.value==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(input.value,&info)||
        (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
        ((static_cast<std::uint64_t>(info.nFileSizeHigh)<<32)|info.nFileSizeLow)!=entry.bytes)return false;
    std::vector<unsigned char> bytes(static_cast<std::size_t>(entry.bytes));DWORD count=0;
    if(!bytes.empty()&&(!ReadFile(input.value,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)||count!=bytes.size()))return false;
    Hash hash(sha);
    if(!hash.Add(bytes.data(),static_cast<ULONG>(bytes.size()))||hash.Finish()!=entry.sha256)return false;
    const auto temporary=to.wstring()+L".repair-"+std::to_wstring(GetCurrentProcessId())+L".tmp";
    bool written=false;
    {
        Handle output(CreateFileW(Native(temporary).c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,nullptr));
        if(output.value==INVALID_HANDLE_VALUE)return false;
        written=WriteFile(output.value,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)&&
            count==bytes.size()&&FlushFileBuffers(output.value);
    }
    if(!written){DeleteFileW(Native(temporary).c_str());return false;}
    const auto attributes=GetFileAttributesW(Native(to).c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))){DeleteFileW(Native(temporary).c_str());return false;}
    if(!MoveFileExW(Native(temporary).c_str(),Native(to).c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileW(Native(temporary).c_str());return false;
    }
    return Matches(sha,cache,entry);
}
}
const std::vector<UiIntegrityEntry>& BuiltUiManifest(){return UiIntegrityEntries;}
const char* BuiltUiIdentity(){return UiIntegrityId;}
UiIntegrityResult PrepareUiDirectory(const fs::path& ui,const fs::path& backup,const fs::path& cache,
    const std::vector<UiIntegrityEntry>& entries){
    UiIntegrityResult result;
    if(entries.empty()){result.failedFile=L"UI manifest";return result;}
    if(!std::all_of(entries.begin(),entries.end(),Relative)){result.failedFile=L"UI manifest";return result;}
    const auto installed=MatchEach(ui,entries,false);
    for(std::size_t index=0;index<entries.size();++index){
        if(!installed[index]){
            if(result.failedFile.empty())result.failedFile=entries[index].relative;
            ++result.damaged;
        }
    }
    if(!result.damaged){result.directory=ui;return result;}
    // The installer already flushed and verified this independent copy. Prefer
    // it directly when intact: recovery must not copy the entire asset tree at boot.
    if(AllMatch(backup,entries)){result.directory=backup;result.recovered=true;result.failedFile.clear();return result;}
    if(cache.empty())return result;
    Sha256 sha;
    const bool cached=AllMatch(cache,entries);
    if(!cached){
        if(!Directory(cache,true))return result;
        for(const auto& entry:entries){
            if(Matches(sha,cache,entry))continue;
            const auto source=Matches(sha,ui,entry)?ui:backup;
            if(!Matches(sha,source,entry)||!CopyVerified(sha,source,cache,entry)){result.failedFile=entry.relative;return result;}
        }
    }
    result.directory=cache;result.recovered=true;result.failedFile.clear();return result;
}
}
