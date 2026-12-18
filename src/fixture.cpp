// Test-only child. No graphics, no SC2 code. Verify exact arguments then record entry time.
#include "config.hpp"
int wmain(int argc,wchar_t** argv){
    LARGE_INTEGER tick{},freq{};
    QueryPerformanceCounter(&tick);QueryPerformanceFrequency(&freq);
    if(app::env(L"SC2_TEST_RECEIPT").empty())return 2;
    if(argc!=6 || app::W(argv[1])!=L"-product" || app::W(argv[2])!=L"SC2" ||
       app::W(argv[3])!=L"-loadfile" || app::W(argv[4])!=app::env(L"SC2_TEST_DOCUMENT") ||
       app::W(argv[5])!=app::env(L"SC2_TEST_MODULE") || !app::env(L"SC2_ACCEL_CATALOG_HOST").empty())return 3;
    // The CRT removes quotes from switches. Also check the raw spelling that a
    // program with its own token scanner sees before CRT argument parsing.
    const app::W raw=GetCommandLineW();
    if(raw.find(L" -product SC2 -loadfile ")==app::W::npos ||
       raw.substr(raw.find_last_of(L' ')+1)!=argv[5])return 4;
    std::ofstream out(app::Path(app::env(L"SC2_TEST_RECEIPT")));
    out<<tick.QuadPart<<" "<<freq.QuadPart<<'\n';
    return out.good()?0:4;
}
