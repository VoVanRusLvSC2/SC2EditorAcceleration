#include "session.hpp"
int wmain(int argc,wchar_t** argv){
    auto started=app::Clock::now();
    if(argc==2 && std::wstring(argv[1])==L"--help"){
        std::wcout<<L"SC2 Editor Acceleration "<<app::release<<L" Preview\n[map] [--module NAME] [--mode Auto|Original|Experimental|Performance|Maximum]\n"
                  <<L"[--workers 1|2|4|8|12|16] [--enable FEATURE ...] [--monitor] [--dry-run [--read-ahead]]\n";
        for(auto& f:app::features)std::wcout<<f.name<<L" ";
        std::wcout<<L"\n";return 0;
    }
    try{return app::run(app::parse(app::Words(argv+1,argv+argc)),started);}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}
}
