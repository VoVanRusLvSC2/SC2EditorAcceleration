#include "catalog_controls.h"
#ifdef SC2_V19
#define SC2_ROUTE_OBSERVER
#include "routes019.h"
#endif

#ifdef SC2_V20
// Additional loaded-code fingerprints for the selected 98745 controls.
// Only validate known entry bytes. No writing or redirection of editor code.
static bool compatible20() noexcept {
    const auto* base=reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if(!base)return false;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    auto matches=[&](uint32_t rva,uint32_t expected){
        const opening019::Route row{rva,rva+24u,expected,""};
        if(row.end>nt->OptionalHeader.SizeOfImage)return false;
        MEMORY_BASIC_INFORMATION info{};
        const auto* at=base+rva;
        return VirtualQuery(at,&info,sizeof info) && info.AllocationBase==base &&
            info.State==MEM_COMMIT && !(info.Protect&(PAGE_NOACCESS|PAGE_GUARD)) &&
            at+24<=static_cast<const unsigned char*>(info.BaseAddress)+info.RegionSize && row.matches(at);
    };
    bool column=accel17::option(L"SC2_V20_COLUMN");
    bool layout=accel17::option(L"SC2_V20_LAYOUT"),trigger=accel17::option(L"SC2_V20_TRIGGER");
#ifdef SC2_V22
    if(accel17::option(L"SC2_V22_OPEN")){
        if(!matches(0x1F2FC20,0xC2F0E9E5u) || !matches(0x1F2E790,0x737EC45Fu) ||
           !matches(0x925320,0xAE84C536u) || !matches(0x9253F0,0x61FD263Cu) ||
           !matches(0x9255D0,0xABA4FAE3u))return false;
        column=true;
    }
    if(accel17::option(L"SC2_V22_TREE")){
        if(!matches(0x1F3D5F0,0xE5E6275Eu))return false;
        layout=accel17::option(L"SC2_V17_LAYOUT_TREE");
        trigger=accel17::option(L"SC2_V17_TRIGGER_TREE");
    }
#endif
    if(column &&
       (!matches(0x2C2960,0x5E967457u) || !matches(0x1F2E280,0x3B695C16u) ||
        !matches(0x51A260,0xDFA43284u)))return false;
    if((layout||trigger) && (!matches(0x1F39970,0x7AE41957u) || !matches(0x1F3A290,0xB1CC350Cu) ||
                             !matches(0x1F39EA0,0x53E9F4C1u)))return false;
    return (!layout || matches(0x70E070,0x95423B38u)) && (!trigger || matches(0x8CF670,0x27F11A75u));
}
#endif

// The launcher starts one supported editor. Do not observe any other application.
static bool editorHost() {
    wchar_t expected[1024]{}, path[1024]{};
    DWORD len=GetEnvironmentVariableW(L"SC2_ACCEL_CATALOG_HOST",expected,_countof(expected));
    if (!len || len>=_countof(expected) ||
        GetModuleFileNameW(nullptr,path,_countof(path))!=len || _wcsicmp(expected,path)) return false;
    auto name=wcsrchr(path,L'\\');
    if (!name || _wcsicmp(name+1,L"SC2Editor_x64.exe")) return false;
    // The launcher can close before the editor destroys its catalog controls.
    HMODULE library=nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&editorHost),&library)!=FALSE;
}

static bool ready() {
    static const bool enabled=[] {
        if(!editorHost()) {
            catalog::trace(nullptr,"host-rejected");
            return false;
        }
        catalog::diagnostic::session.connect();
#ifdef SC2_V19
        if(!opening019::compatible()){
            catalog::sessionMark("route19-mismatch",0);
            return false;
        }
#ifdef SC2_V20
        if(!compatible20()){
            catalog::sessionMark("route20-mismatch",0);
            return false;
        }
        catalog::sessionMark("route20-verified",1);
#endif
        catalog::sessionMark("route19-verified",int(std::size(opening019::routes)));
#ifdef SC2_V21
        if(opening021::Budget::enabled()){
            opening020::Burst::sample();
#ifdef SC2_V22
            if(accel17::option(L"SC2_V22_LAYOUT_POOL"))
                catalog::sessionMark("layout22-requested",int(accel17::workers()),opening020::Burst::target);
            else
#endif
            catalog::sessionMark("cpu21-requested",int(accel17::workers()),opening020::Burst::target);
        }
#endif
        if(accel17::option(L"SC2_V19_POOL"))accel17::requestRuntime();
#endif
        catalog::trace(nullptr,"extension-ready");
#ifdef SC2_V18
        catalog::sessionMark("extension18-ready",0);
#endif
        return true;
    }();
    return enabled;
}

extern "C" __declspec(dllexport) LRESULT CALLBACK EditorCatalogCreated(int code,WPARAM wp,LPARAM lp) {
    // Limit this policy to the launcher's one verified editor GUI thread.
    if(code==HCBT_CREATEWND && wp && lp && ready()) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs) catalog::dispatch::created(reinterpret_cast<HWND>(wp),*event->lpcs);
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

extern "C" __declspec(dllexport) LRESULT CALLBACK EditorCatalogMessage(int code,WPARAM wp,LPARAM lp) {
    if (code==HC_ACTION && lp) {
        if(ready()){
            const auto& message=*reinterpret_cast<const CWPSTRUCT*>(lp);
#ifdef SC2_V19
            static const bool traceRoutes=accel17::option(L"SC2_V19_ROUTES");
            if(traceRoutes){
                opening019::sample(message,[](const char* name,unsigned a,unsigned b){
                    catalog::sessionMark(name,int(a),b);
                });
            }else
#endif
            catalog::measuredWindow(message);
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

#ifdef SC2_ASSET_PREVIEW
#include "live_assets.h"
#endif
