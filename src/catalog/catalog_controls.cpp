#include "catalog_controls.h"
#ifdef SC2_V19
#define SC2_ROUTE_OBSERVER
#include "routes019.h"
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
        catalog::sessionMark("route19-verified",int(std::size(opening019::routes)));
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
