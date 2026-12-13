// Private module startup simulator. Children belong exclusively to this thread.
// No editor, process scanning, game scene, data files, or screen capture.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <catalog_controls.h>
#include <cassert>
#include <psapi.h>
#include <cwchar>
#include <cstdio>
#include <array>
namespace fixture {
using Tick=unsigned long long;
constexpr wchar_t prefix[]=L"SC2V11-Lab-";
constexpr unsigned pageSize=80;
constexpr unsigned transitions=120;
enum Method { Stock, Empty, Full, Filtered, Created, Scoped };
static Method method=Stock;
static unsigned sends{},created{},updated{},routeChecks{};
static Tick now() {
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}
static Tick cycles() {
    ULONG64 n=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&n));
    return n;
}
static LRESULT CALLBACK observe(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp) {
        ++sends;
        if(method!=Empty) {
            const auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
            // Deliberately measure a fast rejection path on this fixed fixture only.
            if(method!=Filtered || m.message==WM_NCDESTROY ||
               (m.message>=LVM_FIRST && m.message<TV_FIRST+256) ||
               (m.message>=WM_KEYFIRST && m.message<=WM_MOUSELAST)) {
                ++routeChecks;
                catalog::observeWindow(m);
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
static LRESULT CALLBACK creation(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp) {
        ++created;
#ifndef PANEL_REFERENCE
        if(method==Scoped) {
            auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
            if(event->lpcs) {
                ++routeChecks;
                catalog::dispatch::created(reinterpret_cast<HWND>(wp),*event->lpcs);
            }
        }
#endif
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
static LRESULT CALLBACK owner(HWND h,UINT m,WPARAM wp,LPARAM lp) {
    if(m==WM_COMMAND && lp && HIWORD(wp)==EN_CHANGE) ++updated;
    return DefWindowProcW(h,m,wp,lp);
}
struct Page {
    HWND h{},reference{};
    HWND children[pageSize]{};
    unsigned fields=0;

    void create() {
        h=CreateWindowW(L"Panel11",L"Text - [Test.SC2Map] - StarCraft II Editor",
                        WS_POPUP,40,40,600,520,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        assert(h);
        for(unsigned j=0;j<pageSize;++j) {
            const auto type=j%10;
            const auto cls=type<4?L"Static":type<7?L"Button":type<9?L"Edit":WC_LISTVIEWW;
            const auto style=type==9?LVS_REPORT:type==8?ES_AUTOHSCROLL:0;
            // Occasionally collide with a recognised numeric ID but a different class.
            const auto id=type==1?18:type==6?28:type==4?2022:5000+j;
            auto x=CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,(j%4)*140,(j/4)*24,138,20,
                                 h,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            assert(x);
            children[j]=x;
            if(type==7 || type==8) ++fields;
            if(type==9) {
                wchar_t column[]=L"Description";
                LVCOLUMNW c{};
                c.mask=LVCF_TEXT|LVCF_WIDTH;
                c.pszText=column;
                c.cx=132;
                assert(ListView_InsertColumn(x,0,&c)==0);
            }
            if(j==7) reference=x;
            assert(!GetPropW(x,L"SC2AccelModuleV5"));
        }
    }
    void fill() {
        unsigned before=updated;
        wchar_t value[]=L"Page / Секция";
        for(unsigned j=0;j<pageSize;++j) {
            auto x=children[j];
            if(j%10==9) {
                LVITEMW row{};
                row.mask=LVIF_TEXT|LVIF_PARAM;
                row.lParam=j+1;
                row.pszText=value;
                assert(ListView_InsertItem(x,&row)==0);
                assert(ListView_GetItemCount(x)==1);
                unsigned size=ListView_GetStringWidth(x,value);
                assert(size>0);
            } else {
                assert(SetWindowTextW(x,value));
                assert(GetWindowTextLengthW(x)==int(wcslen(value)));
            }
        }
        assert(updated-before==fields);
        SendMessageW(reference,EM_SETSEL,2,6);
        unsigned a{},b{};
        SendMessageW(reference,EM_GETSEL,WPARAM(&a),LPARAM(&b));
        assert(a==2 && b==6);
    }
    unsigned route(unsigned count) {
        wchar_t expected[]=L"Page / Секция",buf[40]{};
        unsigned accepted=0;
        for(unsigned i=0;i<count;++i) {
            auto x=children[(i*13)%pageSize];
            SendMessageW(x,WM_GETFONT,0,0);
            if((i*13)%10!=9) {
                auto n=SendMessageW(x,WM_GETTEXT,40,LPARAM(buf));
                assert(n==LRESULT(wcslen(expected)) && !wcscmp(buf,expected));
            } else {
                assert(ListView_GetItemCount(x)==1);
            }
            ++accepted;
        }
        return accepted;
    }
    void verify() {
        unsigned a{},b{};
        SendMessageW(reference,EM_GETSEL,WPARAM(&a),LPARAM(&b));
        assert(a==2 && b==6 && GetAncestor(reference,GA_ROOT)==h);
        assert(!catalog::lastTable && !catalog::lastTree && !catalog::lastGrid);
    }
    void close() {
        assert(DestroyWindow(h));
        assert(!IsWindow(reference));
        h=nullptr;
        reference=nullptr;
        fields=0;
    }
};
static void memory() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb=sizeof(m);
    auto self=GetCurrentProcess();
    assert(K32GetProcessMemoryInfo(self,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)));
    DWORD handles=0;
    assert(GetProcessHandleCount(self,&handles));
    printf(",%llu,%llu,%lu,%lu,%lu",Tick(m.PrivateUsage),Tick(m.PeakWorkingSetSize),handles,
           GetGuiResources(self,GR_GDIOBJECTS),GetGuiResources(self,GR_USEROBJECTS));
}
static void run(int batches,unsigned repeat) {
    Page page;
    auto c=cycles();
    for(int i=0;i<batches;++i) {
        auto a=now();
        page.create();
        auto b=now();
        page.fill();
        auto d=now();
        page.verify();
        assert(page.route(repeat)==repeat);
        auto e=now();
        page.close();
        auto f=now();
        printf("p,%d,%llu,%llu,%llu,%llu,%llu\n",i,a,b,d,e,f);
    }
    auto x=cycles();
    printf("m,%lu,%u,%u,%u,%u,%llu",GetCurrentThreadId(),sends,created,routeChecks,updated,x-c);
    memory();
    printf("\n");

    Page first,second;
    first.create();
    second.create();
    first.fill();
    second.fill();
    auto begin=cycles();
    for(unsigned i=0;i<transitions;++i) {
        auto& current=(i&1)?first:second;
        auto& prior=(i&1)?second:first;
        auto t=now();
        ShowWindow(prior.h,SW_HIDE);
        ShowWindow(current.h,SW_SHOWNOACTIVATE);
        UpdateWindow(current.h);
        assert(IsWindowVisible(current.h) && !IsWindowVisible(prior.h));
        current.verify();
        assert(current.route(10)==10);
        auto u=now();
        printf("r,%u,%llu,%llu\n",i,t,u);
    }
    auto end=cycles();
    first.close();
    second.close();
    printf("end,%u,%u,%u,%u,%llu",sends,created,routeChecks,updated,end-begin);
    memory();
    printf("\n");
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace fixture;
    if(argc!=5) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    int arm=_wtoi(argv[2]),batches=_wtoi(argv[3]),repeat=_wtoi(argv[4]);
    if(arm<0 || arm>5 || batches<1 || batches>128 || repeat<1 || repeat>50000) return 4;
#ifdef PANEL_REFERENCE
    if(arm==Scoped) return 5;
#else
    if(arm!=Scoped) return 5;
#endif
    method=Method(arm);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=L"Panel11";
    cls.lpfnWndProc=owner;
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),Tick(hz.QuadPart));
    HHOOK hook=nullptr;
    if(method!=Stock) {
        bool cbt=method>=Created;
        hook=SetWindowsHookExW(cbt?WH_CBT:WH_CALLWNDPROC,cbt?creation:observe,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    run(batches,unsigned(repeat));
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
