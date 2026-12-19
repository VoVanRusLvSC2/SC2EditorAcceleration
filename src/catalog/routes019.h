#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <cstring>

namespace opening019 {
struct Route {
    uint32_t first,end,signature;
    const char* label;
    bool matches(const unsigned char* bytes) const noexcept {
        uint32_t h=2166136261u;
        for(unsigned i=0;i<(std::min)(24u,end-first);++i)h=(h^bytes[i])*16777619u;
        return h==signature;
    }
};
inline constexpr Route routes[]={
#include "routes019.inc"
};
struct Fragment {uint32_t first,end,owner;};
inline constexpr Fragment fragments[]={
#include "chains019.inc"
};
inline const Route* primary(uint32_t rva)noexcept{
    auto it=std::upper_bound(std::begin(routes),std::end(routes),rva,
        [](auto key,const Route& route){return key<route.first;});
    if(it==std::begin(routes))return nullptr;
    --it;
    return rva<it->end?it:nullptr;
}
inline const Route* lookup(uint32_t rva)noexcept{
    if(auto route=primary(rva))return route;
    auto it=std::upper_bound(std::begin(fragments),std::end(fragments),rva,
        [](auto key,const Fragment& f){return key<f.first;});
    if(it==std::begin(fragments))return nullptr;
    --it;
    return rva<it->end?primary(it->owner):nullptr;
}
// Return addresses distinguish the direct and delayed populations even when
// the second call goes through a tail jump. They are not function entries.
inline const char* origin(uint32_t pc){
    if(pc==0x6393AF)return "data19-direct";
    if(pc==0x63A8C8)return "data19-deferred";
    return nullptr;
}
#ifdef SC2_ROUTE_OBSERVER
inline bool compatible(){
    auto base=reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if(!base)return false;
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    for(auto& row:routes){
        MEMORY_BASIC_INFORMATION info{};
        auto p=base+row.first;
        auto n=(std::min)(24u,row.end-row.first);
        if(row.end>nt->OptionalHeader.SizeOfImage || !VirtualQuery(p,&info,sizeof info) ||
           info.AllocationBase!=base || info.State!=MEM_COMMIT ||
           (info.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
           p+n>static_cast<unsigned char*>(info.BaseAddress)+info.RegionSize || !row.matches(p))return false;
    }
    return true;
}
template<class Mark>
inline void sample(const CWPSTRUCT& msg,Mark mark){
    static thread_local unsigned serial=0;
    static thread_local unsigned emitted=0;
    if(emitted>=96)return;
    switch(msg.message){
        case WM_SETREDRAW:case WM_INITDIALOG:break;
        case LVM_SETITEMW:case LVM_SETITEMTEXTW:case LVM_INSERTITEMW:case TVM_INSERTITEMW:
            if(++serial%128!=1)return;
            break;
        default:return;
    }
    void* frames[64]{};
    auto n=CaptureStackBackTrace(0,64,frames,nullptr);
    auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    for(unsigned i=0;i<n && emitted<96;++i){
        auto delta=reinterpret_cast<uintptr_t>(frames[i])-base;
        if(!delta || delta>UINT32_MAX)continue;
        if(auto path=origin(uint32_t(delta))){++emitted;mark(path,msg.message,serial);}
        if(auto r=lookup(uint32_t(delta-1))){++emitted;mark("route19",r->first,msg.message);}
    }
}
#endif
}
