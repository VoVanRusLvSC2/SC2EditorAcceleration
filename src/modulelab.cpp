// A hidden, single-threaded test host. The registered callback is the same
// export the launcher selects. No other process is opened or controlled.
#include "session.hpp"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
struct Frame {
    HWND h=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,600,300,nullptr,nullptr,nullptr,nullptr);
    HWND child(unsigned id,const wchar_t* name){
        auto w=CreateWindowW(name,L"",WS_CHILD,0,0,500,200,h,HMENU(UINT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        require(w && !IsWindowVisible(w),"Child");
        return w;
    }
    ~Frame(){DestroyWindow(h);}
};
void one(bool layout,bool late,bool otherId){
    Frame other,frame;
    auto spare=other.child(otherId?0:18,WC_TREEVIEWW);
    if(otherId){
        SetWindowLongPtrW(spare,GWLP_ID,17);
        if(layout){
            other.child(15,L"Edit");other.child(16,L"ComboBox");other.child(19,L"Scintilla");
        }else{
            other.child(28,WC_TREEVIEWW);other.child(38,WC_TREEVIEWW);
        }
    }
    auto h=frame.child(late?0:18,WC_TREEVIEWW);
    if(late)SetWindowLongPtrW(h,GWLP_ID,18);
    if(layout){
        frame.child(15,L"Edit");frame.child(16,L"ComboBox");frame.child(19,L"Scintilla");
    }else{
        frame.child(28,WC_TREEVIEWW);frame.child(38,WC_TREEVIEWW);
    }
    auto put=[](HWND window,HTREEITEM parent){
        TVINSERTSTRUCTW x{};x.hParent=parent;x.hInsertAfter=TVI_LAST;
        wchar_t value[]=L"Элемент";x.item.mask=TVIF_TEXT;x.item.pszText=value;
        auto result=TreeView_InsertItem(window,&x);
        require(result,"Insert");
        return result;
    };
    auto root=put(h,nullptr),child=put(h,root);
    for(int i=0;i<512;++i)put(h,child);
    require(TreeView_GetCount(h)==514 && TreeView_GetChild(h,root)==child,"Contents");
    require(TreeView_Expand(h,root,TVE_EXPAND) && TreeView_SelectItem(h,child) &&
            TreeView_GetSelection(h)==child,"Selection");
    auto idle=put(spare,nullptr);
    require(TreeView_GetRoot(spare)==idle && TreeView_GetCount(spare)==1,"Neighbor");
    SendMessageW(h,WM_PAINT,0,0);
}
}
int wmain(int argc,wchar_t** argv){
    using namespace app;
    try{
        require(argc==2 && (W(argv[1])==L"normal" || W(argv[1])==L"late" || W(argv[1])==L"other"),"Expected normal, late or other");
        auto base=binary();
        require(base.filename()==L"modulelab","Test host directory");
        auto file=base/L"SC2Editor_x64.exe";
        auto log=base/(W(argv[1])+L"-"+std::to_wstring(GetTickCount64())+L".csv");
        auto plan=parse({L"--mode",L"Experimental",L"--monitor",L"--workers",L"2",L"--enable",
                         L"layout-tree",L"trigger-tree",L"tree-local",L"tree-inserts",L"tree-params",L"tree-pages",L"reserve"});
        auto envs=environment(plan,file,log);
        for(auto p=envs.data();*p;p+=wcslen(p)+1){
            auto pair=W(p);
            if(pair.find(L"SC2_"))continue;
            auto split=pair.find(L'=');
            require(split!=W::npos && SetEnvironmentVariableW(pair.substr(0,split).c_str(),p+split+1),"Test environment");
        }
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"Common controls");
        WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=DefWindowProcW;cls.lpszClassName=L"Scintilla";
        require(RegisterClassW(&cls)!=0,"Scintilla stub");
        Library dll(base.parent_path()/L"bin"/L"SC2EditorCatalog018.dll");
        Registration hook;
        hook.hook=SetWindowsHookExW(WH_CBT,dll.get<HOOKPROC>("EditorLayoutTest"),dll.h,GetCurrentThreadId());
        require(hook.hook,"Callback");
        one(true,W(argv[1])==L"late",W(argv[1])==L"other");
        one(false,W(argv[1])==L"late",W(argv[1])==L"other");
        std::ifstream in(log);
        std::string events((std::istreambuf_iterator<char>(in)),{});
        std::cout<<events;
        require(events.find(",extension18-ready,")!=std::string::npos,"Host not ready");
        for(auto prefix:{"layout","trigger"}){
            for(auto name:{"18-local,18,","17-built,514,","18-insert,"}){
                auto key=","+std::string(prefix)+name;
                auto pos=events.find(key);
                require(pos!=std::string::npos && events.find(key,pos+1)==std::string::npos,"Missing or repeated callback");
                if(std::string(name)=="18-insert,")require(std::stoul(events.substr(pos+key.size()))>0,"No virtual insert");
            }
        }
        require(events.find("scene-failure")==std::string::npos,"Tree failure");
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
