#pragma once
#include <windows.h>
#include <string>
#include <string_view>
#include <unordered_set>
#include <cstring>
#include <cstdint>

// x64 SFILE_FIND_DATA ABI. Only call with a live handle from the same
// StormLib module. The caller owns the module, archive and byte buffer.
namespace mpq_names {
struct Record {
    char name[260];
    char* leaf;
    DWORD index, block, size, flags, compressed, low, high, locale;
};
static_assert(sizeof(Record)==304 && offsetof(Record,locale)==300);
using First=HANDLE(WINAPI*)(HANDLE,const char*,Record*,const wchar_t*);
using Next=bool(WINAPI*)(HANDLE,Record*);
using Close=bool(WINAPI*)(HANDLE);
using Info=bool(WINAPI*)(HANDLE,unsigned,void*,DWORD,DWORD*);

template<class T> T symbol(HMODULE module,const char* name) {
    auto entry=GetProcAddress(module,name);
    T address=nullptr;
    static_assert(sizeof(address)==sizeof(entry));
    std::memcpy(&address,&entry,sizeof(address));
    return address;
}

struct Search {
    HANDLE value;
    Close close;
    ~Search(){if(value && value!=INVALID_HANDLE_VALUE) close(value);}
};

inline bool safe(const std::string& path,std::string& key) {
    if(path.empty() || path.size()>=259 ||
        (path.size()>12 && path.compare(0,4,"File")==0 && path[12]=='.') ||
        path.find(".sc2mcp-")!=std::string::npos || path.find(".sc2uimcp.")!=std::string::npos) return false;
    bool ascii=true;
    key.clear();
    for(unsigned char c:path) {
        if(c<32 || c==127 || std::strchr(":*?\"<>|",c)) return false;
        ascii=ascii && c<128;
        key.push_back((c>='A'&&c<='Z') ? char(c+32) : char(c));
    }
    if(!ascii && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.data(),int(path.size()),nullptr,0)) return false;
    std::string_view view(key);
    for(;;) {
        const auto slash=view.find('/');
        auto part=view.substr(0,slash);
        if(part.empty() || part.back()==' ' || part.back()=='.') return false;
        auto base=part.substr(0,part.find('.'));
        if(base=="con" || base=="prn" || base=="aux" || base=="nul") return false;
        if(base.size()==4 && (base.substr(0,3)=="com" || base.substr(0,3)=="lpt")
            && base[3]>='1' && base[3]<='9') return false;
        if(slash==std::string_view::npos) break;
        view.remove_prefix(slash+1);
    }
    return true;
}

inline int list(HMODULE module,HANDLE archive,char* destination,unsigned capacity,unsigned* needed) {
    if(!module || !archive || !needed || (!destination && capacity)) return 0;
    *needed=0;
    auto first=symbol<First>(module,"SFileFindFirstFile");
    auto next=symbol<Next>(module,"SFileFindNextFile");
    auto close=symbol<Close>(module,"SFileFindClose");
    auto info=symbol<Info>(module,"SFileGetFileInfo");
    if(!first || !next || !close || !info) return 0;
    DWORD count=0;
    ULONGLONG offset=0;
    if(!info(archive,5,&offset,sizeof(offset),nullptr) ||
        !info(archive,36,&count,sizeof(count),nullptr) || !count || count>100000) return 0;
    Record r{};
    Search search{first(archive,"*",&r,nullptr),close};
    if(!search.value || search.value==INVALID_HANDLE_VALUE) return 0;
    std::unordered_set<std::string> seen;
    seen.reserve(count);
    std::string path,key;
    unsigned used=0;
    uint64_t bytes=0;
    for(;;) {
        auto n=strnlen_s(r.name,sizeof(r.name));
        bytes+=r.size;
        if(n>=259 || seen.size()>=count || r.size>512u*1024*1024 || bytes>(uint64_t(4)<<30)) return 0;
        path.assign(r.name,n);
        for(auto& c:path) if(c=='\\') c='/';
        if(!safe(path,key)) return 0;
        if(r.locale) key=std::to_string(r.locale)+":"+key;
        if(!seen.insert(key).second) return 0;
        if(!r.locale && path!="(listfile)" && path!="(attributes)" && path!="(signature)") {
            // At most 100,000 strings of at most 258 bytes plus terminator.
            if(used+n+1<=capacity) std::memcpy(destination+used,path.c_str(),n+1);
            used+=unsigned(n)+1;
        }
        SetLastError(ERROR_SUCCESS);
        if(!next(search.value,&r)) {
            auto last=GetLastError();
            if(last!=ERROR_NO_MORE_FILES && last!=ERROR_SUCCESS) return 0;
            break;
        }
    }
    if(seen.size()!=count) return 0;
    *needed=used;
    return used<=capacity ? 1 : -1;
}
}

// 1 = complete NUL-separated UTF-8 names, -1 = retry with *needed bytes,
// 0 = unsupported or malformed. Never consume a partial output on failure.
extern "C" __declspec(dllexport) int EnumerateMapNames(HMODULE module,HANDLE archive,
        char* destination,unsigned capacity,unsigned* needed) noexcept {
    try {return mpq_names::list(module,archive,destination,capacity,needed);}
    catch(...) {return 0;}
}
