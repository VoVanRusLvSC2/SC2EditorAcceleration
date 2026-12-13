#include "catalog_controls.h"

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

extern "C" __declspec(dllexport) LRESULT CALLBACK EditorCatalogMessage(int code,WPARAM wp,LPARAM lp) {
    if (code==HC_ACTION && lp) {
        static const bool enabled=editorHost();
        static const bool recorded=(catalog::trace(nullptr,enabled?"extension-ready":"host-rejected"),true);
        (void)recorded;
        if (enabled) catalog::observeWindow(*reinterpret_cast<const CWPSTRUCT*>(lp));
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
