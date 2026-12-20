// Primary and isolated laboratories. No desktop switching, keystrokes or synthetic clicks.
// A live trial owns the process and map copy it created. Intervention ends commands.
#include "session.hpp"
#include "compare.hpp"
#ifdef SC2_V21
#include "sample021.hpp"
#endif
#include <tlhelp32.h>
#include <oleacc.h>
#include <dwmapi.h>
#include <iomanip>
#include <functional>
namespace trial {
using namespace app;
DWORD input(){
    LASTINPUTINFO v{sizeof(LASTINPUTINFO),0};
    require(GetLastInputInfo(&v)!=0,"No input timestamp");
    return v.dwTime;
}
// An isolated trial is in a new, non-input desktop, never made visible.
// Activity on Default cannot select a control here. Losing isolation aborts.
thread_local W privateName;
bool defaultInput(){
    auto desk=OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);
    if(!desk)return false;
    wchar_t name[128]{};
    DWORD n=0;
    auto ok=GetUserObjectInformationW(desk,UOI_NAME,name,sizeof(name),&n) && !_wcsicmp(name,L"Default");
    CloseDesktop(desk);
    return ok;
}
bool onPrivate(DWORD tid){
    wchar_t name[128]{};
    DWORD n=0;
    return !privateName.empty() && GetUserObjectInformationW(GetThreadDesktop(tid),UOI_NAME,name,sizeof(name),&n)
        && name==privateName;
}
bool noIntervention(DWORD stamp){
    if(privateName.empty())return input()==stamp;
    return defaultInput() && onPrivate(GetCurrentThreadId());
}
// The primary test needs exclusive use of the desktop. Toolkit is an
// independent, per-job Editor with its own desktop and map. Do not query
// or address other Editor instances when running a Toolkit diagnostic.
bool competingEditor(DWORD owner,DWORD observed,const wchar_t* name){
    return observed!=owner && (!_wcsicmp(name,L"SC2Editor_x64.exe") || !_wcsicmp(name,L"SC2Editor.exe"));
}
bool noOtherEditor(DWORD owner=0){
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);
    if(!snapshot || !Process32FirstW(snapshot.value,&e))return false;
    do{
        if(competingEditor(owner,e.th32ProcessID,e.szExeFile))return false;
    }while(Process32NextW(snapshot.value,&e));
    return GetLastError()==ERROR_NO_MORE_FILES;
}
bool clearDesktop(){
    if(!privateName.empty())return false;
    wchar_t name[128]{};
    DWORD n=0;
    return GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,name,sizeof(name),&n)
        && !_wcsicmp(name,L"Default") && defaultInput() && noOtherEditor();
}
bool belongs(HWND h,DWORD pid){
    DWORD owner=0;
    return h && IsWindow(h) && GetWindowThreadProcessId(h,&owner) && owner==pid;
}
W kind(HWND h){
    wchar_t cls[128]{};GetClassNameW(h,cls,128);return cls;
}
W clean(W s){
    auto tab=s.find(L'\t');
    if(tab!=s.npos)s.resize(tab);
    s.erase(std::remove(s.begin(),s.end(),L'&'),s.end());
    auto begin=s.find_first_not_of(L' ');
    return begin==s.npos?W():s.substr(begin,s.find_last_not_of(L' ')-begin+1);
}
bool equal(const W& name,const W& key){
    if(name==key)return true;
    for(auto& m:modules)if(key==m.name && name==m.alias)return true;
    if(key==L"Units")return name==L"Юниты" || name==L"Боевые единицы";
    if(key==L"Actors")return name==L"Актёры" || name==L"Актеры" || name==L"Акторы" || name==L"Действующие лица";
    if(key==L"Models")return name==L"Модели";
    if(key==L"Table View")return name==L"Таблица" || name==L"Табличный вид";
    if(key==L"XML View")return name==L"XML" || name==L"Просмотр XML" || name==L"Вид XML";
    if(key==L"Effects")return name==L"Эффекты";
    if(key==L"Abilities")return name==L"Способности";
    if(key==L"Behaviors")return name==L"Поведения" || name==L"Модели поведения";
    if(key==L"Weapons")return name==L"Оружие";
    if(key==L"Validators")return name==L"Валидаторы";
    return false;
}
void scan(HMENU menu,const W& key,int depth,bool module,std::vector<UINT>& ids){
    if(!menu || depth>10)return;
    for(int i=0;i<GetMenuItemCount(menu);++i){
        wchar_t text[256]{};
        if(!GetMenuStringW(menu,UINT(i),text,256,MF_BYPOSITION))continue;
        W name=clean(text);
        auto sub=GetSubMenu(menu,i);
        if(sub){
            if(module && (depth!=0 || (name!=L"Modules" && name!=L"Module" && name!=L"Модули" && name!=L"Модуль")))continue;
            scan(sub,key,depth+1,module,ids);
        }else if((!module || depth==1) && equal(name,key) &&
                !(GetMenuState(menu,UINT(i),MF_BYPOSITION)&(MF_DISABLED|MF_GRAYED))){
            auto id=GetMenuItemID(menu,i);
            if(id && id<65535)ids.push_back(id);
        }
    }
}
struct Accessible {
    IAccessible* obj=nullptr;
    explicit Accessible(HWND h){
        require(SUCCEEDED(AccessibleObjectFromWindow(h,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&obj))) && obj,
                "No accessible control");
    }
    Accessible(const Accessible&)=delete;
    ~Accessible(){if(obj)obj->Release();}
    static VARIANT child(LONG i){VARIANT c{};c.vt=VT_I4;c.lVal=i;return c;}
    W text(LONG i){
        require(i>0,"Invalid child");
        BSTR b=nullptr;
        HRESULT hr=obj->get_accName(child(i),&b);
        W value=b?W(b,SysStringLen(b)):W();
        SysFreeString(b);
        require(SUCCEEDED(hr) && !value.empty(),"Missing item label");
        return value;
    }
};
std::string checksum(const W& value){
    Hash h;
    BYTE bytes[32]{};
    require(value.size()<=1000000 && BCryptOpenAlgorithmProvider(&h.alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptHash(h.alg,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(value.data())),
                   ULONG(value.size()*sizeof(wchar_t)),bytes,32)>=0,"Sample digest failed");
    std::ostringstream result;
    for(auto v:bytes)result<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(v);
    return result.str();
}
std::string fileHash(const Path& file){
    Handle guard(readLock(file));require(bool(guard),"Cannot lock input");
    return digest(guard.value);
}
struct Snapshot {
    uint64_t all,busy,process;
    static uint64_t number(FILETIME f){return (uint64_t(f.dwHighDateTime)<<32)|f.dwLowDateTime;}
    static Snapshot now(HANDLE process){
        FILETIME i{},k{},u{},a{},b{},c{},d{};
        require(GetSystemTimes(&i,&k,&u) && GetProcessTimes(process,&a,&b,&c,&d),"Cannot measure CPU");
        auto total=number(k)+number(u);
        return {total,total-number(i),number(c)+number(d)};
    }
};
// Process I/O counts include buffered and non-file reads. Keep these out
// of the user-visible timing gate. Missing optional counters never mean zero.
struct Cost {
    double cpu=0,ui=0;
    uint64_t reads=0,bytes=0;
    bool threadOK=false,ioOK=false;
    static Cost capture(HANDLE child,HWND frame,DWORD pid){
        Cost result;
        FILETIME a{},b{},k{},u{};
        auto total=[&]{return double(Snapshot::number(k)+Snapshot::number(u))/10000.0;};
        require(GetProcessTimes(child,&a,&b,&k,&u)!=FALSE,"Cannot read process time");
        result.cpu=total();
        IO_COUNTERS io{};
        if(GetProcessIoCounters(child,&io)){
            result.ioOK=true;
            result.reads=io.ReadOperationCount;result.bytes=io.ReadTransferCount;
        }
        DWORD owner=0;
        auto tid=frame?GetWindowThreadProcessId(frame,&owner):0;
        if(tid && pid && owner==pid){
            Handle thread(OpenThread(THREAD_QUERY_LIMITED_INFORMATION,FALSE,tid));
            if(thread && GetProcessIdOfThread(thread.value)==pid && GetThreadTimes(thread.value,&a,&b,&k,&u)){
                result.ui=total();result.threadOK=true;
            }
        }
        return result;
    }
    void emit(std::ostream& out,const char* stage)const{
        out<<stage<<"_process_cpu_ms,"<<cpu<<'\n';
        if(threadOK)out<<stage<<"_frame_cpu_ms,"<<ui<<'\n';
        if(ioOK)out<<stage<<"_reads,"<<reads<<'\n'<<stage<<"_read_bytes,"<<bytes<<'\n';
    }
};
struct Foreground {
    DWORD stamp;
    DWORD launchThread=0;
    HANDLE process=nullptr;
    DWORD pid=0;
    HWND frame=nullptr;
    W scenario;
    std::ofstream& log;
    Snapshot previous{};
    double peak=0;
    Time sampled{};
    uint64_t primaryRows=0,panelUnits=0;
    unsigned expanded=0;
    HWND activeFrame()const{
        if(privateName.empty())return GetForegroundWindow();
        struct Frames {DWORD pid;HWND top=nullptr;bool failed=false;};
        Frames f{pid};
        require(onPrivate(GetCurrentThreadId()),"Wrong observer desktop");
        EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()),[](HWND h,LPARAM p)->BOOL{
            auto& state=*reinterpret_cast<Frames*>(p);
            if(!belongs(h,state.pid) || !IsWindowVisible(h) || IsIconic(h))return TRUE;
            try{
                auto t=title(h);
                if(label(t).empty() && t!=L"Messages - StarCraft II Editor" && kind(h)!=L"#32770")return TRUE;
                state.top=h;
            }catch(...){state.failed=true;}
            return FALSE;
        },LPARAM(&f));
        require(!f.failed,"Window enumeration");
        return f.top;
    }
    void checkExclusive(){
        // Snapshot names and process IDs only. Never open a competing process.
        // On failure the cleanup path may still close our own clean document.
        if(privateName.empty() && !closing)
            require(noOtherEditor(pid),"Concurrent editor during primary trial");
    }
    void guard(bool focus=true){
        require(noIntervention(stamp),"User input, stopped");
        require(process && WaitForSingleObject(process,0)==WAIT_TIMEOUT,"Editor exited");
        if(focus && activeFrame())require(belongs(activeFrame(),pid),"Lost foreground");
        if(Clock::now()-sampled>=500ms){
            checkExclusive();
            auto a=Snapshot::now(process);
            auto total=a.all-previous.all;
            if(total){
                auto busy=double(a.busy-previous.busy)-double(a.process-previous.process);
                peak=std::max(peak,100.0*busy/double(total));
            }
            sampled=Clock::now();previous=a;
        }
    }
    bool messages=false;
    struct ChangingTarget:std::invalid_argument{
        ChangingTarget():std::invalid_argument("Wrong target or intervention"){}
    };
    void target(HWND h){
        guard();
        if(!messages && !closing && scenario==L"UI" && frame!=activeFrame() &&
           belongs(frame,pid) && confirmed(title(frame),L"UI"))layoutMessages();
        if(!belongs(h,pid) || GetAncestor(h,GA_ROOT)!=frame || activeFrame()!=frame ||
           !IsWindowVisible(h) || !IsWindowEnabled(h))throw ChangingTarget();
    }
    struct Timeout:std::runtime_error{Timeout():std::runtime_error("Readiness timeout"){} };
    template<class F> void until(F predicate,int seconds,bool focus=true){
        auto deadline=Clock::now()+std::chrono::seconds(seconds);
        do{
            guard(focus);
            if(predicate())return;
            std::this_thread::sleep_for(25ms);
        }while(Clock::now()<deadline);
        throw Timeout();
    }
    LRESULT msg(HWND h,UINT id,WPARAM wp=0,LPARAM lp=0){
        target(h);
        DWORD_PTR reply=0;
        auto before=Clock::now();
        if(!SendMessageTimeoutW(h,id,wp,lp,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,
                                privateName.empty()?2000:12000,&reply)){
            auto code=GetLastError();
            log<<"failed_control,"<<GetDlgCtrlID(h)<<"\nfailed_message,"<<id
               <<"\nfailed_wait_ms,"<<ms(before)<<"\nlast_error,"<<code<<'\n'<<std::flush;
            throw std::runtime_error("Control timeout or destroyed control");
        }
        return LRESULT(reply);
    }
    ULONGLONG moduleBegin=0,actionBegin=0,actionEnd=0;
    HWND source=nullptr;
    bool confirmed(const W& t,const W& m)const{
        if(label(t)!=m)return false;
        if(document(t))return true;
        return m!=L"Text" && belongs(source,pid) && document(title(source)) &&
            t.substr(t.find(L" - "))==L" - StarCraft II Editor";
    }
    bool frameReady(const W& module){
        auto h=activeFrame();
        if(!belongs(h,pid) || !IsWindowVisible(h) || !IsWindowEnabled(h) || IsIconic(h))return false;
        auto t=title(h);
        if(!confirmed(t,module))return false;
        DWORD_PTR reply=0;
        if(!SendMessageTimeoutW(h,WM_NULL,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,100,&reply))return false;
        frame=h;return true;
    }
    std::vector<HWND> children(){
        struct State{DWORD pid;std::vector<HWND> handles;bool failed=false;};
        State state{pid,{},false};
        EnumChildWindows(frame,[](HWND h,LPARAM arg)->BOOL{
            auto& s=*reinterpret_cast<State*>(arg);
            if(belongs(h,s.pid) && IsWindowVisible(h)){
                try{s.handles.push_back(h);}catch(...){s.failed=true;return FALSE;}
            }
            return TRUE;
        },LPARAM(&state));
        require(!state.failed,"Enumeration failed");
        return state.handles;
    }
    HWND control(int id,const W& cls){
        HWND found=nullptr;
        for(auto h:children())if(GetDlgCtrlID(h)==id && (cls.empty() || cls==kind(h))){
            require(!found,"Ambiguous control");found=h;
        }
        return found;
    }
    void issue(const W& key,bool module){
        target(frame);
        std::vector<UINT> choices;
        scan(GetMenu(frame),key,0,module,choices);
        log<<"menu_matches,"<<choices.size()<<'\n'<<std::flush;
        require(choices.size()==1,"No unique menu command");
        target(frame);
        require(PostMessageW(frame,WM_COMMAND,choices[0],0)!=FALSE,"Cannot post command");
    }
    bool category(const W& name){
        for(auto h:children())if(kind(h)==L"Static"){
            auto s=title(h);auto colon=s.find(L':');
            if(colon!=s.npos && equal(clean(s.substr(0,colon)),name))return true;
        }
        return false;
    }
    void paint(){
        target(frame);
        msg(frame,WM_NULL);
        require(DwmFlush()==S_OK,"No composition checkpoint");
        target(frame);
    }
    W listSample(HWND h,uint64_t* observed=nullptr){
        auto count=msg(h,LVM_GETITEMCOUNT);
        require(count>0 && count<=500000,"Invalid list count");
        if(observed)*observed=uint64_t(count);
        W out=std::to_wstring(count);
        Accessible access(h);
        for(auto i:{1,int(count/2+1),int(count)}){
            target(h);
            auto value=access.text(i);
            out+=L"|"+std::to_wstring(value.size())+L":"+value;
        }
        require(count==msg(h,LVM_GETITEMCOUNT),"Rows changed");
        return out;
    }
    W data(bool select){
        auto table=control(1025,WC_LISTVIEWW);
        require(msg(control(18,L"Edit"),WM_GETTEXTLENGTH)==0,"Nonempty filter");
        if(control(2029,L"")){
            require(select,"XML restored during validation");
            issue(L"Table View",false);
            until([&]{return control(2025,WC_LISTVIEWW)!=nullptr;},15);
            table=control(1025,WC_LISTVIEWW);
        }
        auto rows=listSample(table,&primaryRows);
        if(select){
            Accessible access(table);
            target(table);
            require(SUCCEEDED(access.obj->accSelect(SELFLAG_TAKESELECTION,Accessible::child(1))),"Selection failed");
        }
        auto ready=[&]{
            auto fields=control(2025,WC_LISTVIEWW);
            return fields && msg(table,LVM_GETSELECTEDCOUNT)==1 &&
                msg(table,LVM_GETNEXTITEM,WPARAM(-1),LVNI_SELECTED)==0 && msg(fields,LVM_GETITEMCOUNT)>0;
        };
        if(select)until(ready,12);
        require(ready(),"No selected object or fields");
        return rows+L"/"+listSample(control(2025,WC_LISTVIEWW),&panelUnits);
    }
    W tree(bool select){
        auto h=control(18,WC_TREEVIEWW);
        target(h);
        Accessible access(h);
        auto node=msg(h,TVM_GETNEXTITEM,TVGN_ROOT);
        W path;
        expanded=0;panelUnits=0;
        for(int depth=0;depth<5;++depth){
            require(node!=0,"Missing root");
            auto id=msg(h,TVM_MAPHTREEITEMTOACCID,WPARAM(node));
            auto name=access.text(LONG(id));
            path+=std::to_wstring(name.size())+L":"+name;
            auto next=msg(h,TVM_GETNEXTITEM,TVGN_CHILD,node);
            if(!next || depth==4)break;
            if(select && !(msg(h,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED))
                msg(h,TVM_EXPAND,TVE_EXPAND,node);
            require((msg(h,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED)!=0,"Branch did not open");
            ++expanded;
            node=next;
        }
        if(select)msg(h,TVM_SELECTITEM,TVGN_CARET,node);
        require(msg(h,TVM_GETNEXTITEM,TVGN_CARET)==node,"Tree selection lost");
        auto nodes=msg(h,TVM_GETCOUNT);
        require(nodes>0 && nodes<=500000,"Invalid tree count");
        primaryRows=uint64_t(nodes);
        path+=L"/"+std::to_wstring(nodes);
        if(scenario==L"UI"){
            auto doc=control(19,L"Scintilla");
            auto length=doc?msg(doc,2006):0;
            require(length>0,"Empty Layout document");
            panelUnits=uint64_t(length);
            path+=L"/"+std::to_wstring(length);
        }else{
            unsigned visible=0;
            for(auto id:{28,38}){
                // The two companion trees can be on different pages.
                // Never activate a hidden page. Read its logical count only.
                target(frame);
                auto other=GetDlgItem(frame,id);
                require(belongs(other,pid) && GetParent(other)==frame &&
                        GetDlgCtrlID(other)==id && kind(other)==WC_TREEVIEWW,"Missing trigger panel");
                bool shown=IsWindowVisible(other)!=FALSE;
                DWORD_PTR count=0;
                require(SendMessageTimeoutW(other,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,2000,&count)
                        && count<500000,"Trigger panel timeout");
                const bool active=shown && IsWindowEnabled(other);
                if(active){++visible;panelUnits+=count;}
                if(select)log<<"trigger_"<<id<<"_visible,"<<shown<<"\ntrigger_"<<id<<"_rows,"<<count<<'\n'<<std::flush;
                path+=L"/"+std::to_wstring(id)+(active?L"v":shown?L"d":L"h")+std::to_wstring(count);
            }
            if(select)log<<"trigger_active_panels,"<<visible<<'\n';
            require(visible || !privateName.empty(),"No visible companion panel");
        }
        return path;
    }
    static W normalizeUI(const W& text){
        W normalized;
        std::wistringstream lines(text);
        W line;
        while(std::getline(lines,line)){
            if(!line.empty() && line.back()==L'\r')line.pop_back();
            if(line.empty())continue;
            auto split=line.find(L"] UI: ");
            require(line.front()==L'[' && split!=W::npos && split>=10 && split<40 &&
                    line.find(L']')==split && line.substr(1,split-1).find_first_not_of(L"0123456789/ :APM.")==W::npos,
                    "Unexpected Messages content");
            normalized+=line.substr(split+2)+L"\n";
        }
        require(!normalized.empty(),"Empty Messages");
        return normalized;
    }
    bool layoutMessages(){
        auto h=activeFrame();
        if(scenario!=L"UI" || !belongs(h,pid) || title(h)!=L"Messages - StarCraft II Editor")return false;
        auto layout=frame;
        require(belongs(layout,pid) && confirmed(title(layout),L"UI") && IsWindowEnabled(layout),"Unexpected modal");
        messages=true;
        frame=h;target(h);
        auto controls=children();
        require(controls.size()==1 && kind(controls.front())==L"RichEdit20W","Unexpected Messages panel");
        auto text=controls.front();
        auto read=[&]{
            auto length=msg(text,WM_GETTEXTLENGTH);
            require(length>0 && length<400000,"Unexpected Messages length");
            W content(size_t(length)+2,L'\0');
            auto actual=msg(text,WM_GETTEXT,content.size(),LPARAM(content.data()));
            require(actual>0 && size_t(actual)<content.size()-1,"Incomplete Messages");
            content.resize(size_t(actual));
            return normalizeUI(content);
        };
        auto lines=read();
        std::this_thread::sleep_for(50ms);
        require(lines==read(),"Messages changing");
        log<<"ui_message_count,"<<std::count(lines.begin(),lines.end(),L'\n')
           <<"\nui_message_sha256,"<<checksum(lines)<<'\n'<<std::flush;
        target(h);
        require(PostMessageW(h,WM_CLOSE,0,0)!=FALSE,"Cannot close Messages");
        frame=layout;
        until([&]{return activeFrame()==layout && frameReady(L"UI");},6);
        return true;
    }
    bool closing=false;
#ifdef SC2_V19
    bool walkMissing=false;
#endif
    void closeOwned(bool walk=false){
        closing=true;
        for(int i=0;i<(walk?14:3);++i){
            if(WaitForSingleObject(process,300)!=WAIT_TIMEOUT)return;
            guard();
            frame=activeFrame();
            auto t=title(frame),app=label(t);
            const bool extra=walk && (app==L"Import" || app==L"AI" || app==L"Overview Manager" ||
                app==L"Cutscenes" || app==L"Terrain");
            const bool documentWindow=(extra || app==L"Text" || app==L"Data" || app==L"UI" || app==L"Triggers") &&
                confirmed(t,app);
            require((documentWindow || (walk && (app==L"Console" || app==L"Browse"))) &&
                    t.find(L'*')==W::npos,"Unexpected window, leaving open");
            target(frame);
            require(PostMessageW(frame,WM_CLOSE,0,0)!=FALSE,"Cannot request close");
            if(frame==source){
                require(WaitForSingleObject(process,20000)==WAIT_OBJECT_0,"Still open after Text close");
                return;
            }
            auto deadline=Clock::now()+12s;
            while(belongs(frame,pid)){
                require(noIntervention(stamp) && Clock::now()<deadline,"Close interrupted, leaving open");
                if(WaitForSingleObject(process,100)!=WAIT_TIMEOUT)return;
            }
        }
        require(WaitForSingleObject(process,2000)==WAIT_OBJECT_0,"Still open after close");
    }
    static bool document(const W& name){
        auto at=name.find(L" - [");
        if(at==W::npos)return false;
        auto end=name.find(L"] - StarCraft II Editor",at+4);
        if(end==W::npos)return false;
        auto path=name.substr(at+4,end-at-4);
        return lower(Path(path.substr(0,path.find(L" > "))).filename().wstring())==L"seed.sc2map";
    }
    void prepare(HANDLE child,DWORD id,Time start,FrameBinding* binding){
        process=child;pid=id;previous=Snapshot::now(child);sampled=Clock::now();
        log<<"pid,"<<pid<<"\nextension,"<<bool(binding)<<'\n'<<std::flush;
        log<<"observer_ms,"<<ms(start)<<'\n';
        Cost::capture(process,nullptr,pid).emit(log,"observer");
        bool sawWindow=false,sawSeed=false;
        until([&]{
            auto active=activeFrame();
            if(belongs(active,pid) && IsWindowVisible(active)){
                auto name=title(active);
                if(!sawWindow && !label(name).empty()){
                    sawWindow=true;
                    log<<"first_frame_ms,"<<ms(start)<<"\nfirst_frame_text,"<<(label(name)==L"Text")<<'\n'<<std::flush;
                }
                if(!sawSeed && document(name)){
                    sawSeed=true;
                    log<<"seed_caption_ms,"<<ms(start)<<'\n'<<std::flush;
                }
            }
            return frameReady(L"Text") && !children().empty();
        },privateName.empty()?180:10,false);
        log<<"text_confirmed_ms,"<<ms(start)<<'\n';
        source=frame;
        if(binding){
            target(source);
            require(binding->bind(source),"No registration on Text thread");
            log<<"binding_on_frame,"<<bool(binding->owner)<<'\n';
        }
        if(launchThread)log<<"text_on_launch_thread,"<<(GetWindowThreadProcessId(frame,nullptr)==launchThread)<<'\n';
        paint();
        log<<"text_ms,"<<ms(start)<<'\n'<<std::flush;
        Cost::capture(process,frame,pid).emit(log,"text");
    }
    void execute(HANDLE child,DWORD id,Time start,FrameBinding* binding){
        prepare(child,id,start,binding);
        const bool categoryTest=scenario==L"Actors" || scenario==L"Models";
        const bool hierarchy=scenario==L"UI" || scenario==L"Triggers";
        const W module=categoryTest?L"Data":scenario;
        for(auto h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT))
            require(!belongs(h,pid) || label(title(h))!=module,"Already open");
        checkExclusive();
        auto commandCost=Cost::capture(process,frame,pid);
        auto open=Clock::now();
        moduleBegin=actionBegin=GetTickCount64();
        issue(module,true);
        until([&]{
            // The editor can present its modeless layout log before the first
            // responsive UI frame. Only accept a single owned, enabled UI window.
            auto active=activeFrame();
            if(scenario==L"UI" && !messages && belongs(active,pid) && title(active)==L"Messages - StarCraft II Editor"){
                HWND layout=nullptr;
                for(auto h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT)){
                    if(!belongs(h,pid) || !IsWindowVisible(h) || !confirmed(title(h),L"UI"))continue;
                    require(!layout,"Ambiguous layout window");layout=h;
                }
                if(!layout || !IsWindowEnabled(layout))return false;
                frame=layout;
                layoutMessages();
            }
            return frameReady(module) && (hierarchy?control(18,WC_TREEVIEWW)!=nullptr:
                           category(L"Units") && control(1025,WC_LISTVIEWW)!=nullptr);
        },120);
        if(categoryTest){
            auto initial=checksum(listSample(control(1025,WC_LISTVIEWW)));
            paint();
            log<<"data_before_ms,"<<ms(open)<<"\ninitial_sha256,"<<initial<<'\n'<<std::flush;
            Cost::capture(process,frame,pid).emit(log,"units");
            checkExclusive();
            commandCost=Cost::capture(process,frame,pid);
            open=Clock::now();
            actionBegin=GetTickCount64();
            issue(scenario,false);
            until([&]{return frameReady(module) && category(scenario);},120);
        }
        const auto response=ms(open);
        if(launchThread)log<<"module_on_launch_thread,"<<(GetWindowThreadProcessId(frame,nullptr)==launchThread)<<'\n';
        log<<"before_selection_ms,"<<response<<'\n';
        W evidence=hierarchy?tree(true):data(true);
        Cost paintedCost;
        double selected=0,action=0,total=0;
        for(int attempt=0;;++attempt){
            selected=ms(open);
            paint();
            actionEnd=GetTickCount64();
            action=ms(open);
            total=ms(start);
            // Keep the sample belonging to the accepted painted frame.
            // Validation sleeps and read-back are outside the final interval.
            paintedCost=Cost::capture(process,frame,pid);
            std::this_thread::sleep_for(200ms);
            guard();
            if(!messages && layoutMessages()){
                evidence=tree(false);
                continue;
            }
            require(frameReady(module),"Lost module during validation");
            auto check=hierarchy?tree(false):data(false);
            // A stable empty companion is not a ready editing panel.
            // Diagnostic observations on private desktops remain diagnostic.
            if(check==evidence && (panelUnits || !privateName.empty()))break;
            require(attempt<5,"Unstable content");
            evidence=std::move(check);
        }
        checkExclusive();
        log<<"action_proof,1\nprimary_rows,"<<primaryRows<<"\npanel_units,"<<panelUnits
           <<"\nexpanded_levels,"<<expanded<<'\n';
        log<<"ui_messages,"<<messages<<'\n';
        log<<"selection_checkpoint_ms,"<<selected<<"\ncomposition_ms,"<<action-selected<<'\n';
        commandCost.emit(log,"command");
        paintedCost.emit(log,"action");
        log<<"reply_ms,"<<response<<"\naction_ms,"<<action<<"\nworkflow_ms,"<<total
           <<"\nsample_sha256,"<<checksum(evidence)<<"\nload_peak_pct,"<<peak
           <<"\nload_ok,"<<(peak<=25.0)<<'\n'<<std::flush;
        // Relinquish the Toolkit job instead of saving application preferences
        // through File/Exit. The visible laboratory still closes normally.
        if(privateName.empty())closeOwned();
    }
};
// Diagnostic run through the local Toolkit. Only a fresh child in this
// invocation's job and private desktop is eligible. No external PID option.
void toolkit(const Plan& plan,const TrialObserver& observer){
    Path sdk=fs::canonical(L".work/sdk-lab15/bin-release/HiddenEditorHost.exe");
    require(fileHash(sdk)=="e71b3bc7a973e451866d524b358d9ded338c3497115227d8c1ceb713ac970940","Unexpected lab host");
    auto folder=plan.map.parent_path()/L"toolkit";
    auto marks=plan.map.parent_path()/L"lab-events.csv";
    auto name=L"Local\\SC2NativeApi-Opening-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    Handle job(CreateJobObjectW(nullptr,name.c_str()));
    require(job && GetLastError()!=ERROR_ALREADY_EXISTS,"Expected fresh job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    require(SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limit,sizeof(limit)),"Job isolation");
    auto cmd=line({sdk.wstring(),L"--out",folder.wstring(),L"--editor",editor().wstring(),
        L"--document",plan.map.wstring(),L"--timeout",L"90",L"--job-name",name,
        L"--module",L"text",L"--render-backend",L"legacy"});
    auto block=plan.extension()?environment(plan,editor(),marks):std::vector<wchar_t>{};
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    require(defaultInput() && CreateProcessW(sdk.c_str(),cmd.data(),nullptr,nullptr,FALSE,
        CREATE_UNICODE_ENVIRONMENT|CREATE_NO_WINDOW,block.empty()?nullptr:block.data(),
        sdk.parent_path().c_str(),&si,&pi),"Cannot launch dedicated Toolkit");
    Handle host(pi.hProcess),mainThread(pi.hThread);
    require(WaitForSingleObject(host.value,120000)==WAIT_OBJECT_0,"Toolkit timeout");
    DWORD exitCode=1;
    require(GetExitCodeProcess(host.value,&exitCode) && exitCode==0,"Toolkit startup failed, see private state.json");
    std::ifstream in(folder/L"state.json",std::ios::binary);
    std::string state((std::istreambuf_iterator<char>(in)),{});
    const std::string prefix="{\"status\":\"HIDDEN_EDITOR_READY\",\"pid\":";
    require(state.find(prefix)==0 && state.size()<1000000,"Toolkit not ready");
    auto id=std::stoul(state.substr(prefix.size()));
    Handle child(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,id));
    BOOL member=FALSE;
    wchar_t image[1024]{};DWORD len=1024;
    require(child && IsProcessInJob(child.value,job.value,&member) && member,"Outside the trial job");
    require(QueryFullProcessImageNameW(child.value,0,image,&len) && fs::equivalent(image,editor()),"Unexpected editor path");
    const std::string marker="\"desktop\":\"SC2Native-";
    auto pos=state.find(marker);
    require(pos!=std::string::npos,"Missing desktop");
    auto guid=state.substr(pos+marker.size(),state.find('"',pos+marker.size())-(pos+marker.size()));
    require(guid.size()>=30 && guid.size()<=40 && guid.find_first_not_of("0123456789abcdefABCDEF-{}")==guid.npos,
            "Unexpected private desktop");
    auto desktopName=L"SC2Native-"+W(guid.begin(),guid.end());
    auto desktop=OpenDesktopW(desktopName.c_str(),0,FALSE,DESKTOP_CREATEWINDOW|DESKTOP_CREATEMENU|
        DESKTOP_ENUMERATE|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS|DESKTOP_HOOKCONTROL);
    std::unique_ptr<std::remove_pointer_t<HDESK>,decltype(&CloseDesktop)> cleanup(desktop,CloseDesktop);
    require(desktop!=nullptr,"No dedicated desktop");
    std::exception_ptr error;
    std::thread worker([&]{
        try{
            require(SetThreadDesktop(desktop)!=FALSE,"Cannot associate observer");
            privateName=desktopName;
            require(noIntervention(0) && SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"Worker unavailable");
            struct Apartment { ~Apartment(){CoUninitialize();} } apartment;
            if(plan.extension()){
                Library dll(library());
                FrameBinding binding(child.value,id,0,dll.h,dll.get<HOOKPROC>("EditorLayoutTest"),
                    plan.has(L"priority")?dll.get<HOOKPROC>("EditorCommands16"):nullptr);
                observer(child.value,id,0,&binding,marks);
            }else observer(child.value,id,0,nullptr,marks);
        }catch(...){error=std::current_exception();}
    });
    worker.join();
    if(error)std::rethrow_exception(error);
}
// Only a supply consumed by the target control belongs in this opening.
unsigned stageCap(const W& scenario,const std::string& event){
    if(scenario==L"UI")return event=="layout18-stage"?172u:0u;
    if(scenario==L"Triggers")return event=="trigger18-stage"?34u:0u;
    if(scenario==L"Data" || scenario==L"Actors" || scenario==L"Models")
        return event=="data18-stage"?127u:0u;
    return 0;
}
void verify(){
    require(stageCap(L"UI","layout18-stage")==172 && !stageCap(L"UI","trigger18-stage") &&
            stageCap(L"Triggers","trigger18-stage")==34 && !stageCap(L"Triggers","data18-stage") &&
            !stageCap(L"Actors","layout18-stage") && !stageCap(L"Browse","data18-stage"),
            "Wrong window for staged pages");
    for(auto window:{L"Data",L"Actors",L"Models"})
        require(stageCap(window,"data18-stage")==127,"Missing grid supply event");
    require(!competingEditor(23,23,L"SC2Editor_x64.exe") &&
            !competingEditor(23,42,L"SC2EditorTool.exe") &&
            competingEditor(23,42,L"sc2editor_X64.EXE") &&
            competingEditor(0,23,L"SC2Editor.exe"),"Primary editor isolation");
    require(Foreground::normalizeUI(L"[12/18/2026 11:14:00 PM] UI: File [a]\r\n")==L"UI: File [a]\n","UI timestamp");
    bool refused=false;
    try{Foreground::normalizeUI(L"[12/18/2026 11:14:00 PM] Other: warning");}
    catch(const std::invalid_argument&){refused=true;}
    require(refused,"Unrelated notification accepted");
    auto snapshot=Cost::capture(GetCurrentProcess(),nullptr,GetCurrentProcessId());
    require(snapshot.cpu>=0 && !snapshot.threadOK && snapshot.ioOK,"Process telemetry");
    HWND probe=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,nullptr,nullptr);
    require(probe && !IsWindowVisible(probe),"Test frame");
    auto own=Cost::capture(GetCurrentProcess(),probe,GetCurrentProcessId());
    auto wrong=Cost::capture(GetCurrentProcess(),probe,0);
    DestroyWindow(probe);
    require(own.threadOK && own.cpu>=snapshot.cpu && own.bytes>=snapshot.bytes && !wrong.threadOK,"Frame telemetry");
    std::ostringstream counters;
    own.emit(counters,"stage");
    require(counters.str().find("stage_frame_cpu_ms,")!=std::string::npos,"Missing CPU record");
    require(Foreground::document(L"Text - [C:\\maps\\Seed.SC2Map] - StarCraft II Editor"),"Seed detection failed");
    require(!Foreground::document(L"Data - [otherSeed.SC2Map] - StarCraft II Editor"),"Wrong document accepted");
    require(clean(L"&Data\tF7")==L"Data" && equal(L"Модели",L"Models"),"Command normalization");
    auto bar=CreateMenu(),sub=CreatePopupMenu();
    require(bar && sub,"Failed to make test menu");
    AppendMenuW(bar,MF_POPUP,UINT_PTR(sub),L"&Модули");
    AppendMenuW(sub,MF_STRING,100,L"Данные\tF7");
    AppendMenuW(sub,MF_STRING|MF_DISABLED,101,L"Data");
    AppendMenuW(bar,MF_STRING,102,L"Data");
    std::vector<UINT> ids;
    scan(bar,L"Data",0,true,ids);
    require(ids==std::vector<UINT>{100},"Wrong command selected");
    AppendMenuW(sub,MF_STRING,103,L"Data");
    ids.clear();scan(bar,L"Data",0,true,ids);
    require(ids.size()==2,"Ambiguous menu was not detected");
    DestroyMenu(bar);
    require(checksum(L"abc")!=checksum(L"abc!"),"Sample hash");
    std::cout<<"Self-test OK. No editor opened.\n";
}
}
static int runOne(int argc,wchar_t** argv,DWORD expected){
    using namespace trial;
    std::ofstream out;
    try{
        if(argc==2 && W(argv[1])==L"--verify"){verify();return 0;}
        if(argc==2 && W(argv[1])==L"--status"){
            bool available=clearDesktop();
            std::cout<<(available?"No editor on Default":"Occupied or unavailable desktop")<<"\n";
            std::cout<<"Idle seconds "<<(GetTickCount()-input())/1000<<"\n";
            return available?0:3;
        }
        const bool lab=argc>=7 && W(argv[1])==L"--toolkit";
        require(argc>=6 && (lab || W(argv[1])==L"--primary"),"live018 --primary|--toolkit MAP TARGET DEST --mode Original|Experimental [options]");
        require(lab?defaultInput():clearDesktop(),"Occupied desktop. No launch or input.");
        require(env(L"SC2_V18_STABLE_HOST")==L"1","Host stability not confirmed");
        auto stamp=input();
        require(!expected || stamp==expected,"Intervention between trials");
        require(lab || GetTickCount()-stamp>=15000,"Desktop in use");
        const W scenario=argv[3];
        require(scenario==L"Data" || scenario==L"Actors" || scenario==L"Models" || scenario==L"UI" ||
                scenario==L"Triggers","Choose Data, Actors, Models, UI or Triggers");
        auto original=fs::canonical(argv[2]);
        require(lower(original.extension().wstring())==L".sc2map" && ordinary(original) && local(original),"Invalid fixture");
        auto plan=parse(Words(argv+5,argv+argc),original);
        require(!lab || !(plan.has(L"startup-index") || plan.has(L"map-open")),
                "Launcher preloads require primary trials");
        require(plan.map==original && plan.module==L"Text" && !plan.preview &&
                (plan.mode==L"Original" || plan.mode==L"Experimental" || plan.mode==L"Performance" || plan.mode==L"Maximum"),"Unsupported candidate");
        auto dest=fs::absolute(argv[4]);
        require(local(dest),"Local output required");
        require(fs::create_directories(dest),"Output directory already exists");
        out.open(dest/L"trial.csv");
        require(bool(out),"No output log");
        auto sha=fileHash(original);
        auto ascii=[](const W& s){std::string value;for(auto c:s)value+=char(c);return value;};
        out<<std::setprecision(12);
        out<<"key,value\neditor_sha256,"<<supported<<"\nmap_sha256,"<<sha<<"\nscenario,"<<ascii(scenario)<<"\n";
        #ifdef SC2_V19
        out<<"acceleration_version,"<<releaseAscii<<"\n";
#endif
        out<<"runner_sha256,"<<fileHash(executable())<<'\n';
        plan.map=dest/L"Seed.SC2Map";
        plan.monitor=true;
        require(fs::copy_file(original,plan.map) && fileHash(plan.map)==sha,"Fixture mismatch");
        require(Identity(editor()).valid,"Unverified editor");
        if(plan.extension())out<<"dll_sha256,"<<fileHash(library())<<'\n';
        out<<"isolated,"<<lab<<'\n';
        bool diagnosticRun=plan.metrics || lab || plan.has(L"routes19") || plan.has(L"opening19");
#ifdef SC2_V20
        const bool data20=plan.has(L"column20") && (scenario==L"Data" || scenario==L"Actors" || scenario==L"Models");
        const bool ui20=plan.has(L"layout20") && scenario==L"UI";
        const bool trigger20=plan.has(L"trigger20") && scenario==L"Triggers";
        const bool target20=data20 || ui20 || trigger20;
        if(target20 && !plan.has(L"apply20"))diagnosticRun=true;
#endif
        out<<"diagnostic,"<<diagnosticRun<<"\nfeatures,";
        for(auto& feature:plan.selected)out<<ascii(feature)<<" ";
        out<<'\n';
        out<<"mode,"<<ascii(plan.mode)<<"\nworkers,"<<plan.workers<<'\n'<<std::flush;
        require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"No accessibility");
        Foreground test{stamp,0,nullptr,0,nullptr,scenario,out};
        require(lab?defaultInput():(clearDesktop() && noIntervention(stamp)),"New editor or input during setup");
        FILETIME utc{};
        GetSystemTimePreciseAsFileTime(&utc);
        out<<"start_utc,"<<Snapshot::number(utc)<<'\n'<<std::flush;
        auto begin=Clock::now();
        TrialObserver observe=[&](HANDLE child,DWORD pid,DWORD tid,FrameBinding* binding,const W& marks){
            bool loaded=binding!=nullptr;
            if(lab)out<<"toolkit_read_timeout_ms,12000\n";
            test.launchThread=tid;
            require(loaded==plan.extension(),"Missing extension");
            try{test.execute(child,pid,begin,binding);}
            catch(...){
                if(!lab && !test.closing && test.source && noIntervention(stamp) && belongs(test.activeFrame(),pid)){
                    try{test.closeOwned();}catch(...){}
                }
                throw;
            }
            bool activated=false,localTree=false,localGrid=false,hostReady=false;
#ifdef SC2_V20
#ifdef SC2_V21
#ifdef SC2_V22
            Sample22 opening22(ascii(scenario));
            const bool target22=plan.has(scenario==L"UI" || scenario==L"Triggers"?L"tree22":L"open22");
#endif
            const bool cpu21=plan.has(L"cpu21");
            Sample21 cpuSample(scenario);
#endif
            bool image20=false;
            uint64_t checked20=0,served20=0,packed20=0,ready20=0,requests20=0;
#endif
#ifdef SC2_V19
            uint64_t flowHits=0,flowStored=0,widthServed=0,widthRequests=0;
#endif
            uint64_t displayReused=0,displayIndexed=0,displayPartial=0;
            uint64_t directInserts=0,captionHits=0,displayQueued=0,displayReady=0;
            uint64_t avoided=0,categoryFonts=0,poolHits=0,peakWorkers=0;
            uint64_t rangeHits=0,rangeChecks=0;
            uint64_t retiredBands=0,reusedBands=0,stagedPages=0,takenPages=0;
            uint64_t deferredHeights=0,heightWrites=0,logicalHits=0,logicalReads=0;
            uint64_t compactRows=0,compactReuse=0,packedLabels=0,packedQueued=0;
            uint64_t queuedLabels=0,stagedLabels=0,carriedLabels=0,prevHits=0,prevReads=0;
            if(loaded && fs::is_regular_file(marks)){
                fs::copy_file(marks,dest/L"events.csv");
                std::ifstream events(dest/L"events.csv");
                std::string row;
                while(std::getline(events,row)){
                    auto start=row.find(',');
                    auto end=row.find(',',start+1);
                    require(start!=row.npos && end!=row.npos,"Bad event log");
                    auto tick=std::stoull(row.substr(0,start));
                    auto event=row.substr(start+1,end-start-1);
                    require(event!="scene-failure" && event!="visible17-mismatch","Module failure");
#ifdef SC2_V19
                    require(event!="route19-mismatch" && event!="width19-mismatch" &&
                            event!="data19-count-mismatch","Opening verification mismatch");
                    if(event=="route19-verified"){
                        require(row.substr(end+1)=="95,0","Unexpected route manifest");
                        out<<"verified_routes,95\n";
                    }
                    if(event=="layout19-check" || event=="trigger19-18" || event=="trigger19-28" || event=="trigger19-38")
                        require(row.substr(row.rfind(',')+1)=="0","Tree navigation mismatch");
#endif
#ifdef SC2_V20
                    require(event!="route20-mismatch" && event!="column20-mismatch" &&
                            event!="tree20-mismatch" && event!="opening20-fallback","0.20 control mismatch or fallback");
                    if(event=="route20-verified")image20=true;
#endif
                    if(event=="extension18-ready")hostReady=true;
                    // Category trials open Units first. Count the initial binding
                    // only for that module, never as a category operation.
                    if(event=="grid18-local" && test.moduleBegin && tick>=test.moduleBegin &&
                       (scenario==L"Data"?tick<=test.actionEnd:
                         ((scenario==L"Actors" || scenario==L"Models") && tick<=test.actionBegin)) &&
                       row.compare(end+1,5,"1025,")==0)
                        localGrid=true;
#ifdef SC2_V22
                    require(!Sample22::failure(event),"0.22 control failed");
#endif
                    if(tick<test.actionBegin || tick>test.actionEnd)continue;
#ifdef SC2_V22
                    if(target22){
                        opening22.observe(event,row.substr(end+1));
                        if(opening22.selection || opening22.same || opening22.reads)activated=true;
                    }
#endif
#ifdef SC2_V21
                    if(cpu21)cpuSample.observe(event,row.substr(end+1));
#endif
#ifdef SC2_V19
#ifdef SC2_V20
                    if(target20 && ((data20 && (event=="column20-checked" || event=="column20-served" ||
                            event=="data20-pages" || event=="data20-reads")) ||
                        (ui20 && (event=="layout20-checked" || event=="layout20-served")) ||
                        (trigger20 && (event=="trigger20-checked" || event=="trigger20-served")))){
                        const auto sep=row.find(',',end+1);
                        require(sep!=row.npos,"Invalid 0.20 counter");
                        const auto n=std::stoull(row.substr(end+1,sep-end-1)),k=std::stoull(row.substr(sep+1));
                        if(event=="data20-reads")packed20+=n;
                        else if(event=="data20-pages")ready20+=n;
                        else if(event=="column20-checked"){checked20+=n;requests20+=k;}
                        else if(event=="column20-served")served20+=n;
                        else if(event.find("-checked")!=std::string::npos)checked20+=n+k;
                        else served20+=n+k;
                    }
#endif
                    const bool table19=scenario==L"Data" || scenario==L"Actors" || scenario==L"Models";
                    if((table19 && (event=="data19-labels" || event=="width19-served")) ||
                       (scenario==L"UI" && event=="layout19-labels") ||
                       (scenario==L"Triggers" && event=="trigger19-labels")){
                        auto split=row.find(',',end+1);
                        require(split!=row.npos,"Bad fill counter");
                        auto first=std::stoull(row.substr(end+1,split-end-1)),second=std::stoull(row.substr(split+1));
                        if(event=="width19-served"){widthServed+=first;widthRequests+=second;}
                        else{flowHits+=first;flowStored+=second;}
                        if(table19 && first)activated=true;
                    }
#endif
                    const bool tree=scenario==L"UI" || scenario==L"Triggers";
                    if((!tree && (event=="data18-pool" || event=="data18-lanes")) ||
                       (scenario==L"UI" && event=="layout18-lanes") ||
                       (scenario==L"Triggers" && event=="trigger18-lanes")){
                        auto count=std::stoull(row.substr(end+1));
                        if(event=="data18-pool")poolHits+=count;
                        else peakWorkers=(std::max)(peakWorkers,count);
                    }
                    const bool compact=(scenario==L"UI" && event=="layout18-compact") ||
                        (scenario==L"Triggers" && event=="trigger18-compact");
                    const bool queued=(!tree && event=="data18-queued") ||
                        (scenario==L"UI" && event=="layout18-queued") ||
                        (scenario==L"Triggers" && event=="trigger18-queued");
                    const bool sibling=(scenario==L"UI" && event=="layout18-prev") ||
                        (scenario==L"Triggers" && event=="trigger18-prev");
                    const bool packed=(scenario==L"UI" && event=="layout18-packed") ||
                        (scenario==L"Triggers" && event=="trigger18-packed");
                    const bool adjacent=(scenario==L"UI" && event=="layout18-adjacent") ||
                        (scenario==L"Triggers" && event=="trigger18-adjacent");
                    const bool heights=scenario==L"Triggers" && event=="trigger18-height";
                    const bool bands=!tree && event=="data18-bands";
                    const bool ranges=!tree && event=="data18-ranges";
                    const auto staged=stageCap(scenario,event);
                    if(staged || ranges || bands || heights || adjacent || compact || packed || queued || sibling || (!tree && event=="data18-carried")){
                        const auto split=row.find(',',end+1);
                        require(split!=row.npos,"Missing opening counter");
                        const auto count=std::stoull(row.substr(end+1,split-end-1));
                        const auto total=std::stoull(row.substr(split+1));
                        if(staged){
                            require(total>0 && count<=total && total<=staged,"Invalid page supply");
                            stagedPages+=total;takenPages+=count;
                            if(!tree && count && plan.has(L"data-stage"))activated=true;
                            continue;
                        }
                        if(ranges){
                            rangeHits+=count;rangeChecks+=total;
                            continue;
                        }
                        if(bands){
                            require((count==0 || count>=8) && count<=128 && total<=32,"Invalid band count");
                            retiredBands+=count;reusedBands+=total;
                            continue;
                        }
                        if(packed){
                            require(count>=total && count<=32768,"Invalid packed page counter");
                            packedLabels+=count;packedQueued+=total;
                            continue;
                        }
                        if(compact){
                            require(count>=total && count<=100000,"Invalid compact tree counter");
                            compactRows+=count;compactReuse+=total;
                            continue;
                        }
                        require(count<=total,"Invalid opening counter");
                        if(heights){deferredHeights+=count;heightWrites+=total;}
                        else if(adjacent){logicalHits+=count;logicalReads+=total;}
                        else if(queued){queuedLabels+=count;stagedLabels+=total;}
                        else if(sibling){prevHits+=count;prevReads+=total;}
                        else carriedLabels+=count;
                    }
#ifdef SC2_V19
                    if(table19 && plan.has(L"data-flow19") && (poolHits || carriedLabels))activated=true;
#endif
                    if(event=="data18-pool-fallback" || event=="captions18-fallback")
                        throw std::runtime_error("Worker index fallback");
                    if(event=="tree18-sort-fallback")throw std::runtime_error("Sort order fallback");
                    if((scenario==L"UI" && event=="layout18-level") ||
                       (scenario==L"Triggers" && event=="trigger18-level") || event=="data18-category-font"){
                        auto split=row.find(',',end+1);
                        require(split!=row.npos,"Bad fill count");
                        if(event=="data18-category-font")categoryFonts+=std::stoull(row.substr(end+1,split-end-1));
                        else avoided+=std::stoull(row.substr(split+1));
                    }
                    if((scenario==L"UI" && event=="layout18-index") ||
                       (scenario==L"Triggers" && event=="trigger18-index") ||
                       event=="display18-queued" || event=="display18-ready" ||
                       event=="display18-partial" || event=="display18-reused"){
                        auto split=row.find(',',end+1);
                        require(split!=row.npos,"Bad parallel count");
                        auto count=std::stoull(row.substr(end+1,split-end-1));
                        if(event=="display18-queued")displayQueued+=count;
                        else if(event=="display18-ready")displayReady+=count;
                        else if(event=="display18-partial")displayPartial+=count;
                        else if(event=="display18-reused"){
                            auto indexed=std::stoull(row.substr(split+1));
                            require(indexed<=1 && count>=1024 && count<=16384,"Bad reused display");
                            displayReused+=count;
                            if(indexed)displayIndexed+=count;
                        }else captionHits+=count;
                    }
                    if((scenario==L"UI" && event=="layout18-insert") ||
                       (scenario==L"Triggers" && event=="trigger18-insert")){
                        const auto split=row.find(',',end+1);
                        require(split!=row.npos,"Bad insertion count");
                        directInserts+=std::stoull(row.substr(end+1,split-end-1));
                    }
                    if((scenario==L"UI" && event=="layout18-local") ||
                       (scenario==L"Triggers" && event=="trigger18-local"))localTree=true;
                    if(scenario==L"UI")activated|=event=="layout17-built";
                    else if(scenario==L"Triggers")activated|=event=="trigger17-built";
                    else activated|=event=="data18-fill" || event=="visible17-hits" || event=="grid16-first" || event=="grid16-repeat";
                }
            }
#ifdef SC2_V20
            if(target20){
                activated=image20 && plan.has(L"apply20") && checked20 && served20 &&
                    (!data20 || !plan.has(L"data-pages20") || (packed20 && ready20));
                out<<"image20,"<<image20<<"\nchecked20,"<<checked20<<"\nserved20,"<<served20
                   <<"\nrequests20,"<<requests20<<"\npacked20,"<<packed20<<"\nready20,"<<ready20<<'\n';
            }
#endif
            if(plan.has(L"tree-inserts") && (scenario==L"UI" || scenario==L"Triggers"))
                activated=activated && directInserts!=0;
            if(plan.has(L"tree-local") && (scenario==L"UI" || scenario==L"Triggers"))
                activated=activated && localTree;
            if(plan.has(L"data-local") && scenario!=L"UI" && scenario!=L"Triggers")
                activated=activated && localGrid;
            if(loaded && !hostReady)activated=false;
            if(plan.has(L"tree-compact") && (scenario==L"UI" || scenario==L"Triggers"))
                activated=activated && compactRows!=0;
#ifdef SC2_V21
#ifdef SC2_V22
            if(target22){
                activated=activated && image20 && opening22.applied(plan.has(L"pack22"),unsigned(plan.workers));
                out<<"image22,"<<image20<<'\n';
                opening22.emit(out);
            }
#endif
            if(cpu21){
                activated=activated && image20 && cpuSample.consumed(unsigned(plan.workers));
                cpuSample.emit(out);
            }
#endif
            out<<"range_hits,"<<rangeHits<<"\nrange_checks,"<<rangeChecks<<'\n';
#ifdef SC2_V19
            out<<"flow_hits,"<<flowHits<<"\nflow_stored,"<<flowStored
               <<"\nwidth_served,"<<widthServed<<"\nwidth_requests,"<<widthRequests<<'\n';
#endif
            out<<"staged_pages,"<<stagedPages<<"\ntaken_pages,"<<takenPages<<'\n';
            out<<"retired_bands,"<<retiredBands<<"\nreused_bands,"<<reusedBands<<'\n';
            out<<"deferred_heights,"<<deferredHeights<<"\nheight_writes,"<<heightWrites
               <<"\nlogical_hits,"<<logicalHits<<"\nlogical_reads,"<<logicalReads<<'\n';
            out<<"packed_labels,"<<packedLabels<<"\npacked_queued,"<<packedQueued<<'\n';
            out<<"compact_rows,"<<compactRows<<"\ncompact_reused,"<<compactReuse<<'\n';
            out<<"local_grid,"<<localGrid<<"\nmodule_begin_tick,"<<test.moduleBegin<<'\n';
            out<<"labels_queued,"<<queuedLabels<<"\nlabels_staged,"<<stagedLabels
               <<"\nlabels_carried,"<<carriedLabels<<"\nprevious_hits,"<<prevHits
               <<"\nprevious_reads,"<<prevReads<<'\n';
            out<<"pool_cell_hits,"<<poolHits<<"\npeak_index_workers,"<<peakWorkers<<'\n';
            out<<"remaining_virtual,"<<avoided<<"\ncategory_font_hits,"<<categoryFonts<<'\n';
            out<<"parallel_caption_hits,"<<captionHits<<"\ndisplay_queued_rows,"<<displayQueued
               <<"\ndisplay_ready_rows,"<<displayReady<<'\n';
            out<<"display_reused_rows,"<<displayReused<<"\ndisplay_indexed_reused_rows,"<<displayIndexed
               <<"\ndisplay_partial_rows,"<<displayPartial<<'\n';
            out<<"extension_ready,"<<hostReady<<'\n';
            out<<"local_tree,"<<localTree<<'\n';
            out<<"virtual_inserts,"<<directInserts<<'\n';
            out<<"action_begin_tick,"<<test.actionBegin<<"\naction_end_tick,"<<test.actionEnd
               <<"\nactivated,"<<activated<<'\n';
        };
        if(lab)toolkit(plan,observe);
        else run(plan,begin,nullptr,observe,&out);
        CoUninitialize();
        require(fileHash(original)==sha && fileHash(plan.map)==sha,"Map changed");
        out<<"unchanged,1\ncomplete,1\ngate_eligible,0\n";
        return 0;
    }catch(const std::exception& e){
        if(out.is_open())out<<"complete,0\nerror,"<<e.what()<<'\n';
        std::cerr<<e.what()<<'\n';return 2;
    }
}

namespace trial {
struct TrialSpec {
    W scenario;
    int round;
    bool candidate;
};
std::vector<TrialSpec> series(int pairs){
    require(pairs>=1 && pairs<=20,"Choose 1 to 20 pairs");
    std::vector<TrialSpec> result;
    for(int r=0;r<pairs;++r){
        int index=0;
        for(auto scenario:{L"Data",L"Actors",L"Models",L"UI",L"Triggers"}){
            bool first=(r+index++)%2!=0;
            result.push_back({scenario,r+1,first});
            result.push_back({scenario,r+1,!first});
        }
    }
    return result;
}
void verifySuite(){
    auto plan=series(20);
    require(plan.size()==200,"Missing trials");
    for(size_t i=0;i<plan.size();i+=2){
        require(plan[i].scenario==plan[i+1].scenario && plan[i].candidate!=plan[i+1].candidate &&
                plan[i].round==plan[i+1].round,"Broken pair");
        if(i>=10)require(plan[i].scenario==plan[i-10].scenario && plan[i].candidate!=plan[i-10].candidate,"Order");
    }
}
void ensureAvailable(DWORD stamp){
    require(clearDesktop() && input()==stamp && GetTickCount()-stamp>=15000,"Desktop in use. No commands.");
    auto a=Snapshot::now(GetCurrentProcess());
    std::this_thread::sleep_for(850ms);
    auto b=Snapshot::now(GetCurrentProcess());
    require(b.all>a.all && double(b.busy-a.busy)/double(b.all-a.all)<=0.25,"External CPU >25% before launch");
    require(input()==stamp && clearDesktop(),"Intervention before launch");
}
int suite(int argc,wchar_t** argv){
    require(argc>=7,"live018 --suite MAP NEW_FOLDER PAIRS --mode Experimental [settings]");
    const auto stamp=input();
    W count=argv[4];
    require(!count.empty() && count.size()<=2 && count.find_first_not_of(L"0123456789")==W::npos,"Invalid pairs");
    const auto plan=series(std::stoi(count));
    const auto map=fs::canonical(argv[2]),dest=fs::absolute(argv[3]);
    require(ordinary(map) && local(map) && lower(map.extension().wstring())==L".sc2map" && local(dest),"Expected local fixture");
    Words options(argv+5,argv+argc);
    auto candidate=parse(options,map);
    require((candidate.extension() || candidate.has(L"startup-index") || candidate.has(L"map-open")) &&
            candidate.map==map && candidate.module==L"Text" &&
            !candidate.metrics && !candidate.preview && env(L"SC2_V18_STABLE_HOST")==L"1","Expected enabled candidate");
    ensureAvailable(stamp);
    require(fs::create_directories(dest),"Output directory already exists");
    std::ofstream summary(dest/L"summary.csv");
    require(bool(summary),"Cannot write summary");
    summary<<"scenario,round,first,original_ms,candidate_ms,original_workflow_ms,candidate_workflow_ms,ratio,status\n";
    auto asciiName=[](const W& text){
        std::string result;
        for(auto c:text){require(c<128,"Unknown scenario");result.push_back(char(c));}
        return result;
    };
    std::map<W,Words> accepted;
    bool excluded=false,worse=false;
    for(auto& step:plan){
        auto path=dest/(step.scenario+L"-"+std::to_wstring(step.round));
        auto folder=path/(step.candidate?L"candidate":L"original");
        Words args={argv[0],L"--primary",map.wstring(),step.scenario,folder.wstring()};
        if(step.candidate)args.insert(args.end(),options.begin(),options.end());
        else args.insert(args.end(),{L"--mode",L"Original"});
        std::vector<wchar_t*> raw;
        for(auto& a:args)raw.push_back(a.data());
        ensureAvailable(stamp);
        require(runOne(int(raw.size()),raw.data(),stamp)==0,"Interrupted trial. Stopped.");
        require(input()==stamp,"User input after run. Stopped.");
        if(!fs::exists(path/L"original"/L"trial.csv") || !fs::exists(path/L"candidate"/L"trial.csv"))continue;
        auto a=pilot::read(path/L"original"),b=pilot::read(path/L"candidate");
        auto key=asciiName(step.scenario);
        auto x=pilot::number(a,"action_ms"),y=pilot::number(b,"action_ms");
        require(x>0 && y>0,"Invalid action time");
        summary<<key<<','<<step.round<<','<<(step.candidate?"original":"candidate")<<','<<x<<','<<y
               <<','<<pilot::number(a,"workflow_ms")<<','<<pilot::number(b,"workflow_ms")<<',';
        try{
            pilot::same(a,b);
            pilot::checkBinding(a,false);
            pilot::checkBinding(b,candidate.extension());
        }catch(...){summary<<",mismatch_or_unexpected_extension\n"<<std::flush;throw;}
        try{pilot::validate(a);pilot::validate(b);}
        catch(const std::exception& e){
            summary<<",excluded "<<e.what()<<'\n'<<std::flush;
            excluded=true;continue;
        }
        auto& folders=accepted[step.scenario];
        folders.push_back((path/L"original").wstring());
        folders.push_back((path/L"candidate").wstring());
        summary<<x/y<<",pilot\n"<<std::flush;
        std::cout<<key<<" "<<step.round<<" "<<x<<" -> "<<y<<" ms\n"<<std::flush;
    }
    for(auto& entry:accepted){
        std::cout<<asciiName(entry.first)<<'\n';
        if(pilot::compare(entry.second)!=0)worse=true;
    }
    return excluded?5:worse?4:0;
}
}
#ifdef SC2_V19
#include "walk019.hpp"
#endif
int wmain(int argc,wchar_t** argv){
    try{
#ifdef SC2_V19
#ifdef SC2_V21
#ifdef SC2_V23
        if(argc>1 && (app::W(argv[1])==L"--walk-maps-lab" || app::W(argv[1])==L"--walk-terrain-lab"))return trial::walkRun(argc,argv);
#endif
        if(argc>1 && app::W(argv[1])==L"--walk-five-lab")
            return trial::walkRun(argc,argv);
#endif
#ifdef SC2_V20
        if(argc>1 && app::W(argv[1])==L"--walk-four-lab")
            return trial::walkRun(argc,argv);
#endif
        if(argc>1 && (app::W(argv[1])==L"--walk" || app::W(argv[1])==L"--walk-lab" || app::W(argv[1])==L"--walk-tail-lab"))
            return trial::walkRun(argc,argv);
        if(argc==2 && app::W(argv[1])==L"--verify")trial::verifyWalk();
#endif
        if(argc==2 && app::W(argv[1])==L"--verify"){trial::verifySuite();std::cout<<"Suite order verified.\n";}
        if(argc>1 && app::W(argv[1])==L"--suite")return trial::suite(argc,argv);
        return runOne(argc,argv,0);
    }catch(const std::exception& e){
        std::cerr<<e.what()<<'\n';return 2;
    }
}
