#ifdef SC2_TEST_V6
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif
// Compare every width with another ordinary Win32 ListView in a private desktop.
// No editor, renderer, or installed map needed.
#include <catalog_controls.h>
#include <cassert>
#include <random>
#include <thread>
#include <algorithm>
#include <iterator>
#include <cstdint>

static LRESULT CALLBACK onFont(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(message==WM_GETFONT) {
        RemoveWindowSubclass(h,onFont,id);
        *reinterpret_cast<bool*>(data)=true;
        switch(id) {
            case 1: SendMessageW(h,WM_THEMECHANGED,0,0);break;
            case 2: assert(ListView_GetStringWidth(h,L"Nested measure")>0);break;
            case 3: assert(DestroyWindow(h));return 0;
            case 4: return 0;
        }
    }
    return DefSubclassProc(h,message,wp,lp);
}

static void nested(HWND root){
    for(UINT_PTR id=1;id<=4;++id) {
        auto view=CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|LVS_REPORT,
            0,0,310,300,root,reinterpret_cast<HMENU>(2024),nullptr,nullptr);
        assert(view);
        wchar_t text[]=L"Nested query after a font change";
        int expected=ListView_GetStringWidth(view,text);
        catalog::observe({0,0,LVM_GETSTRINGWIDTHW,view});
        DWORD_PTR ptr=0;
        assert(GetWindowSubclass(view,catalog::widthsProc,5,&ptr));
        auto cache=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(ptr);
        bool fired=false;
        assert(SetWindowSubclass(view,onFont,id,reinterpret_cast<DWORD_PTR>(&fired)));
        int width=ListView_GetStringWidth(view,text);
        assert(fired);
        if(id==3) {
            assert(!IsWindow(view) && !cache->probe.dc && cache->widths.empty());
        } else {
            assert(width==expected);
            if(id==1) assert(cache->widths.empty());
            if(id==4) assert(cache->probe.blocked && !cache->probe.dc);
            assert(DestroyWindow(view));
        }
    }
}

static void check() {
    auto old=GetThreadDesktop(GetCurrentThreadId());
    wchar_t label[64]{};
    swprintf_s(label,L"WidthChecks-%lu",GetCurrentProcessId());
    auto desk=CreateDesktopW(label,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desk && SetThreadDesktop(desk));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"Data - [Test.SC2Map]",WS_POPUP,0,0,420,380,nullptr,nullptr,nullptr,nullptr);
    assert(root);
    nested(root);
    std::mt19937 rng(761111);
    std::vector<std::wstring> values;
    for(int i=0;i<32;++i) values.emplace_back(L"Образец / 0123-"+std::to_wstring(i));
    for(auto line:{L"",L" ",L"  AV  ",L" A&V ",L"&&",L"Ёжик",L"Раз два",L"1\n2",L"1\r2",L"AV\tUTF",
          L"fi ffi fl ff",L"Класс / Widget_X\\123",L"אבא",L"混合 Latin",L"レイアウト",L"🌇",L"e\u0301",
          L"путь>каталог",L"Строка, остальные знаки %_!@?<>()",L"a\u00a0b",L"x\u200fy",L"проверка\u0483"}) {
        values.emplace_back(line);
    }
    for(int i=0;i<284;++i) {
        std::wstring s;
        const int length=i<257?i:257+i;
        for(int j=0;j<length;++j) {
            unsigned ch=(rng()%3) ? 32+rng()%95 : 0x400+rng()%256;
            s+=static_cast<wchar_t>(ch);
        }
        values.push_back(std::move(s));
    }
    size_t errors=0,total=0,direct=0,sets=0;
    for(DWORD style:{DWORD(LVS_REPORT),DWORD(LVS_LIST),DWORD(LVS_REPORT|LVS_NOCOLUMNHEADER)}) {
        auto make=[&](int id) {
            return CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|style,
                0,0,320,320,root,reinterpret_cast<HMENU>(INT_PTR(id)),nullptr,nullptr);
        };
        auto grid=make(2025),base=make(5555);
        assert(grid && base);
        catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grid});
        DWORD_PTR ptr=0;
        assert(GetWindowSubclass(grid,catalog::widthsProc,5,&ptr));
        auto cache=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(ptr);
        auto evaluate=[&] {
            for(int pass=0;pass<2;++pass) for(size_t i=0;i<values.size();++i) {
                size_t k=pass?values.size()-i-1:i;
                const auto& text=values[k];
                auto expected=ListView_GetStringWidth(base,text.c_str());
                auto actual=ListView_GetStringWidth(grid,text.c_str());
                if(expected!=actual) {
                    if(errors<5) fprintf(stderr,"set=%zu k=%zu units=%zu correct=%d observed=%d\n",
                        sets,k,text.size(),int(expected),int(actual));
                    ++errors;
                }
                ++total;
            }
            ++sets;
        };
        evaluate();
        for(auto name:{L"Arial",L"Segoe UI",L"Tahoma",L"Courier New",L"Times New Roman",L"Consolas"}) {
            for(int height:{11,17,26}) for(int kind=0;kind<3;++kind) {
                auto font=CreateFontW(-height,0,0,0,kind==1?FW_BOLD:FW_NORMAL,kind==2,0,0,DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,name);
                assert(font);
                for(auto view:{base,grid}) SendMessageW(view,WM_SETFONT,WPARAM(font),FALSE);
                assert(cache->widths.empty());
                evaluate();
                const UINT msgs[]={WM_DPICHANGED_AFTERPARENT,WM_THEMECHANGED,WM_FONTCHANGE,WM_DISPLAYCHANGE,WM_SETTINGCHANGE};
                for(auto view:{base,grid}) SendMessageW(view,msgs[sets%std::size(msgs)],0,0);
                assert(cache->widths.empty());
                evaluate();
                for(auto view:{base,grid}) SendMessageW(view,WM_SETFONT,0,FALSE);
                assert(DeleteObject(font));
            }
        }
        direct+=cache->probe.beyond;
        assert(DestroyWindow(grid) && DestroyWindow(base));
        assert(cache->widths.empty() && !cache->probe.dc);
    }
    assert(DestroyWindow(root));
    assert(SetThreadDesktop(old));
    assert(CloseDesktop(desk));
    printf("{\"configurations\":%zu,\"queries\":%zu,\"direct\":%zu,\"errors\":%zu}\n",sets,total,direct,errors);
    if(errors || !direct) std::exit(1);
}
int main() {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::thread worker(check);
    worker.join();
}
