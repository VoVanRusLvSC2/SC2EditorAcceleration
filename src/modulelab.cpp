// A hidden, single-threaded test host. The registered callback is the same
// export the launcher selects. The optional child is this same test host.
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
void one(bool layout,bool late,bool otherId,bool sort=false){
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
    if(sort)put(h,root);
    for(int i=0;i<(sort?511:512);++i)put(h,child);
    require(TreeView_GetCount(h)==514 && TreeView_GetChild(h,root)==child,"Contents");
    if(sort)require(TreeView_SortChildren(h,root,FALSE) && TreeView_GetCount(h)==514,"Sort branch");
    require(TreeView_Expand(h,root,TVE_EXPAND) && TreeView_SelectItem(h,child) &&
            TreeView_GetSelection(h)==child,"Selection");
    auto idle=put(spare,nullptr);
    require(TreeView_GetRoot(spare)==idle && TreeView_GetCount(spare)==1,"Neighbor");
    SendMessageW(h,WM_PAINT,0,0);
}
void data(){
    Frame f;
    f.child(18,L"Edit");f.child(2020,L"Edit");f.child(13,L"Static");
    auto list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,500,200,f.h,HMENU(1025),GetModuleHandleW(nullptr),nullptr);
    require(list && !IsWindowVisible(list),"Data table");
    f.child(2025,WC_LISTVIEWW);f.child(2026,WC_LISTVIEWW);f.child(2023,L"Static");
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=120;
    require(ListView_InsertColumn(list,0,&col)==0,"Column");
    auto font=GetStockObject(DEFAULT_GUI_FONT);
    SendMessageW(list,WM_SETFONT,WPARAM(font),FALSE);
    for(int count:{1097,6720,10142}){
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        require(ListView_DeleteAllItems(list),"Reset");
        ListView_SetItemCount(list,count);
        for(int i=0;i<count;++i){
            LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i+10;
            require(ListView_InsertItem(list,&row)==i,"Insert");
        }
        for(int i=0;i<count;++i){
            require(SendMessageW(list,WM_GETFONT,0,0)==LRESULT(font),"Font");
            auto text=std::to_wstring(i);
            LVITEMW item{};item.mask=LVIF_TEXT;item.iItem=i;item.pszText=text.data();
            require(ListView_SetItem(list,&item),"Text");
            require(ListView_GetColumnWidth(list,0)==120 && ListView_GetColumnWidth(list,0)==120,"Width");
        }
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        SendMessageW(list,WM_PAINT,0,0);
        require(ListView_GetItemCount(list)==count,"Row count");
        wchar_t value[32]{};
        ListView_GetItemText(list,count-1,0,value,32);
        require(std::to_wstring(count-1)==value,"Last row");
    }
}
void controls(){
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    require(InitCommonControlsEx(&init)!=FALSE,"Common controls");
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=DefWindowProcW;cls.lpszClassName=L"Scintilla";
    require(RegisterClassW(&cls)!=0,"Scintilla stub");
}
// The only child is a second copy of this exact test executable. No caller
// can specify an image, callback, process, thread or desktop.
void childCase(const Path& base,const Path& file,const Path& log){
    auto plan=parse({L"--mode",L"Experimental",L"--monitor",L"--workers",L"2",L"--enable",
                     L"layout-tree",L"trigger-tree",L"tree-local",L"tree-inserts",L"tree-params",L"tree-pages",
                     L"reserve",L"data-visible",L"tree-level",L"data-fill"});
    auto block=environment(plan,file,log);
    auto name=L"Local\\OpeningLab-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    Handle go(CreateEventW(nullptr,TRUE,FALSE,name.c_str()));
    require(go && GetLastError()!=ERROR_ALREADY_EXISTS,"Lab signal");
    Handle ready(CreateEventW(nullptr,TRUE,FALSE,(name+L"-ready").c_str()));
    require(ready && GetLastError()!=ERROR_ALREADY_EXISTS,"Lab ready signal");
    auto args=line({file,L"self-child",name});
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    require(CreateProcessW(file.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_UNICODE_ENVIRONMENT|CREATE_NO_WINDOW,
                           block.data(),base.c_str(),&si,&pi)!=FALSE,"Lab child");
    Handle child(pi.hProcess),thread(pi.hThread);
    Library dll(base.parent_path()/L"bin"/L"SC2EditorCatalog018.dll");
    require(WaitForSingleObject(ready.value,5000)==WAIT_OBJECT_0,"Child readiness");
    struct FrameInfo {DWORD child;HWND frame;};
    FrameInfo owned{pi.dwProcessId,nullptr};
    EnumWindows([](HWND h,LPARAM data)->BOOL{
        auto& info=*reinterpret_cast<FrameInfo*>(data);
        DWORD id=0;GetWindowThreadProcessId(h,&id);
        if(id==info.child && title(h)==L"Text - StarCraft II Editor"){info.frame=h;return FALSE;}
        return TRUE;
    },LPARAM(&owned));
    require(owned.frame && GetWindowThreadProcessId(owned.frame,nullptr)!=pi.dwThreadId,"Separate window thread");
    FrameBinding binding(child.value,pi.dwProcessId,pi.dwThreadId,dll.h,dll.get<HOOKPROC>("EditorLayoutTest"),nullptr);
    Frame unrelated;SetWindowTextW(unrelated.h,L"Text - StarCraft II Editor");
    require(!binding.bind(unrelated.h) && !binding.bind(nullptr),"Foreign frame accepted");
    require(binding.bind(owned.frame) && binding.bind(owned.frame) && binding.owner && SetEvent(go.value),"Lab setup");
    require(WaitForSingleObject(child.value,30000)==WAIT_OBJECT_0,"Child timeout");
    DWORD result=0;
    require(GetExitCodeProcess(child.value,&result) && result==0,"Child failed");
}
}
int wmain(int argc,wchar_t** argv){
    using namespace app;
    try{
        if(argc==3 && W(argv[1])==L"self-child"){
            require(binary().filename()==L"modulelab" && W(argv[2]).find(L"Local\\OpeningLab-")==0,"Lab only");
            Handle go(OpenEventW(SYNCHRONIZE,FALSE,argv[2]));
            Handle ready(OpenEventW(EVENT_MODIFY_STATE,FALSE,(W(argv[2])+L"-ready").c_str()));
            auto work=std::async(std::launch::async,[&]{
                controls();
                Frame source;
                require(SetWindowTextW(source.h,L"Text - StarCraft II Editor")!=FALSE,"Lab frame");
                require(ready && SetEvent(ready.value),"Ready signal");
                require(go && WaitForSingleObject(go.value,10000)==WAIT_OBJECT_0,"Signal timeout");
                one(true,false,false,true);one(false,false,false,true);data();
            });
            work.get();return 0;
        }
        require(argc==2 && (W(argv[1])==L"process" || W(argv[1])==L"normal" || W(argv[1])==L"late" || W(argv[1])==L"other"),"Expected normal, late or other");
        auto base=binary();
        require(base.filename()==L"modulelab","Test host directory");
        auto file=base/L"SC2Editor_x64.exe";
        auto log=base/(W(argv[1])+L"-"+std::to_wstring(GetTickCount64())+L".csv");
        if(W(argv[1])==L"process"){
            childCase(base,file,log);
            std::ifstream in(log);
            std::string events((std::istreambuf_iterator<char>(in)),{});
            std::cout<<events;
            for(auto key:{"extension18-ready","layout18-local","trigger18-local","layout17-built,514","trigger17-built,514",
                          "layout18-level,2,511","trigger18-level,2,511","data18-category-font,6719,6720",
                          "data18-category-font,10141,10142","grid16-attached","data18-fill","visible17-hits,1097,","visible17-hits,6720,","visible17-hits,10142,"})
                require(events.find(key)!=std::string::npos,key);
            return 0;
        }
        auto plan=parse({L"--mode",L"Experimental",L"--monitor",L"--workers",L"2",L"--enable",
                         L"layout-tree",L"trigger-tree",L"tree-local",L"tree-inserts",L"tree-params",L"tree-pages",L"reserve"});
        auto envs=environment(plan,file,log);
        for(auto p=envs.data();*p;p+=wcslen(p)+1){
            auto pair=W(p);
            if(pair.find(L"SC2_"))continue;
            auto split=pair.find(L'=');
            require(split!=W::npos && SetEnvironmentVariableW(pair.substr(0,split).c_str(),p+split+1),"Test environment");
        }
        controls();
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
