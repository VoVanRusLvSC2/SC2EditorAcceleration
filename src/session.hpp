#pragma once
#include "files.hpp"
#include <functional>

namespace app {
inline W label(const W& title){
    if(title==L"Archive Browser" || title==L"Браузер архивов")return L"Browse";
    if(title==L"Console - StarCraft II Editor" || title==L"Консоль - StarCraft II Editor")return L"Console";
    auto cut=title.find(L" - ");
    W suffix=L" - StarCraft II Editor";
    if(cut==W::npos || title.size()<suffix.size() || title.compare(title.size()-suffix.size(),suffix.size(),suffix))return {};
    auto prefix=title.substr(0,cut);
    for(auto& m:modules)if(prefix==m.name || prefix==m.alias)return m.name;
    return {};
}
inline W title(HWND h){
    wchar_t text[1024]{};
    GetWindowTextW(h,text,1024);return text;
}
struct Report {
    Time start;
    std::ofstream out,summary;
    W marks;
    Report(bool enabled,Time began):start(began){
        if(!enabled)return;
        auto dir=home()/L"observations";
        fs::create_directories(dir);
        auto base=dir/(std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(GetCurrentProcessId()));
        marks=base.wstring()+L".csv";
        out.open(base.wstring()+L".jsonl");
        if(!out)throw std::runtime_error("Cannot write observations");
        summary.open(base.wstring()+L"-RU.txt");
        summary<<"\xef\xbb\xbfSC2 Editor Acceleration "<<releaseAscii<<"\n"
               <<"Время в миллисекундах от запуска до ответа активного окна.\n"
               <<"Отклик не подтверждает заполнение данных и возможность редактирования.\n\n"<<std::flush;
    }
    void event(const char* type,const std::string& extra={}){
        if(out.is_open())out<<"{\"event\":\""<<type<<"\",\"sinceLaunchMs\":"<<ms(start)<<extra<<"}\n"<<std::flush;
    }
    bool startupProgress(const Startup& startup){
        if(!out.is_open() || startup.jobs.empty())return true;
        if(!startup.ready())return false;
        for(auto i:startup.jobs){
            const auto& r=startup.results[i];
            const auto& t=startup.times[i];
            // Publication can follow a poll. Include the actual completion
            // relative to the launcher, independent of observer cadence.
            const auto end=std::chrono::duration<double,std::milli>(startup.began-start).count()+t.queued+t.work;
            event(i==0?"startup18-map":i==1?"startup18-index":"startup18-runtime",
                  ",\"lane\":"+std::to_string(t.lane)+",\"queuedMs\":"+std::to_string(t.queued)+
                  ",\"workMs\":"+std::to_string(t.work)+",\"finishedMs\":"+std::to_string(t.lane?end:0)+
                  ",\"bytes\":"+std::to_string(r.bytes)+",\"regions\":"+std::to_string(r.regions)+
                  ",\"matched\":"+std::to_string(r.matched)+",\"selected\":"+std::to_string(r.selected)+
                  ",\"issued\":"+std::to_string(r.submitted)+",\"depth\":"+std::to_string(r.depth)+
                  ",\"pending\":"+std::to_string(r.asynchronous)+",\"pendingDepth\":"+std::to_string(r.pendingDepth)+
                  ",\"complete\":"+(r.complete?"true":"false"));
        }
        return true;
    }
    void observe(HANDLE process,DWORD pid,const std::function<bool(HWND)>& bindFrame,Startup& startup){
        bool bound=!bindFrame;
        bool recorded=startupProgress(startup);
        if(!out.is_open() && bound){WaitForSingleObject(process,INFINITE);return;}
        std::set<W> seen;
        W current;
        HWND previous=nullptr;
        bool replied=false;
        Time began{};
        while(WaitForSingleObject(process,replied?200:90)==WAIT_TIMEOUT){
            if(!recorded)recorded=startupProgress(startup);
            HWND h=GetForegroundWindow();
            DWORD owner=0;
            auto tid=GetWindowThreadProcessId(h,&owner);
            if(!h || !tid || owner!=pid)continue;
            auto caption=title(h);
            auto name=label(caption);
            if(name.empty())continue;
            if(!bound){
                bound=bindFrame(h);
                if(bound)event("module-owner-bound");
                if(!out.is_open()){
                    if(bound){WaitForSingleObject(process,INFINITE);return;}
                    continue;
                }
            }
            // label returns an ASCII identifier from our closed module list.
            std::string ascii;
            for(auto c:name)ascii+=char(c);
            std::string fields=",\"module\":\""+ascii+
                "\",\"first\":"+(seen.count(name)?"false":"true");
            if(h!=previous || current!=caption){
                previous=h;current=caption;began=Clock::now();replied=false;
                event("window-seen",fields);
            }
            if(replied)continue;
            GUITHREADINFO info{};info.cbSize=sizeof(info);
            DWORD_PTR result=0;
            if(SendMessageTimeoutW(h,WM_NULL,0,0,SMTO_ABORTIFHUNG,50,&result) &&
                GetGUIThreadInfo(tid,&info) && info.hwndActive==h && title(h)==caption){
                event("window-replied",fields+",\"sinceSeenMs\":"+std::to_string(ms(began)));
                summary<<ascii<<(seen.count(name)?" · повторный показ":" · первое наблюдение")
                       <<" · от запуска "<<ms(start)<<" мс · после появления "<<ms(began)<<" мс\n"<<std::flush;
                seen.insert(name);replied=true;
            }
        }
        if(!recorded){startup.finish();startupProgress(startup);}
        if(seen.empty())summary<<"Ответов распознанных окон не зафиксировано.\n";
        event("session-ended");
    }
};
struct CaseLess{
    bool operator()(const W& a,const W& b)const{
        return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
    }
};
inline std::vector<wchar_t> environment(const Plan& plan,const Path& exe,const W& marks){
    std::map<W,W,CaseLess> values;
    std::unique_ptr<wchar_t,decltype(&FreeEnvironmentStringsW)> vars(GetEnvironmentStringsW(),FreeEnvironmentStringsW);
    if(!vars)throw std::runtime_error("No environment");
    for(auto p=vars.get();*p;p+=wcslen(p)+1){
        auto eq=wcschr(p+1,L'=');
        if(eq)values[W(p,eq-p)]=eq+1;
    }
    for(auto& entry:plan.flags())values[entry.first]=entry.second;
    values[L"SC2_ACCEL_CATALOG_HOST"]=exe.wstring();
    values.erase(L"SC2_ASSET_INDEX");
    values.erase(L"SC2_V13_MARKS");
    values[L"SC2_V13_REPORT"]=plan.monitor?L"1":L"0";
    if(!marks.empty())values[L"SC2_V13_MARKS"]=marks;
    for(W name:{L"TREE_FORWARD",L"TREE_ACTIVE",L"TREE_READ",L"TREE_COUNT",L"WAIT_ROWS",L"NATIVE_PATH",L"QUERY_WIDE"})
        values.emplace(L"SC2_V11_"+name,L"1");
    bool flat=values.find(L"SC2_V11_TREE_SHAPE")==values.end() && !values.count(L"SC2_V11_TREE_TEXT") &&
              !values.count(L"SC2_V11_TREE_BATCH") && env(L"SC2_V12_FLAT")!=L"0";
    W policy=env(L"SC2_V13_DENSE")==L"0"?L"5":env(L"SC2_V131_EARLY")==L"0"?L"6":L"7";
    values.emplace(L"SC2_V11_TREE_SHAPE",flat?policy:L"1");
    values.emplace(L"SC2_V11_TREE_TEXT",flat?L"1":L"3");
    values.emplace(L"SC2_V11_TREE_BATCH",flat?L"1":L"0");
    std::vector<wchar_t> block;
    for(auto& [key,value]:values){
        W row=key+L"="+value;
        block.insert(block.end(),row.begin(),row.end());block.push_back(0);
    }
    block.push_back(0);
    return block;
}
struct Registration{
    HHOOK hook=nullptr;
    ~Registration(){if(hook)UnhookWindowsHookEx(hook);}
};
// Bind at most one module owner in addition to the launch thread. Some
// editors defer queue creation or hand their first frame to a GUI thread.
// Keep the thread object alive and re-check process ownership at registration.
struct FrameBinding {
    HANDLE child;
    DWORD pid;
    DWORD launch;
    HMODULE library;
    HOOKPROC layout;
    HOOKPROC commands;
    Handle owner;
    Registration windows,menu;
#ifdef SC2_V19
    HOOKPROC samples=nullptr;
    Registration sampled;
#endif
    FrameBinding(HANDLE process,DWORD id,DWORD registered,HMODULE dll,HOOKPROC target,HOOKPROC dispatch)
        :child(process),pid(id),launch(registered),library(dll),layout(target),commands(dispatch){}
    bool bind(HWND frame){
        DWORD id=0;
        auto tid=GetWindowThreadProcessId(frame,&id);
        if(!tid || !pid || id!=pid || !layout || !library || GetProcessId(child)!=pid ||
           WaitForSingleObject(child,0)!=WAIT_TIMEOUT || GetAncestor(frame,GA_ROOT)!=frame ||
           label(title(frame)).empty())return false;
        if(tid==launch)return true;
        if(owner)return GetThreadId(owner.value)==tid && WaitForSingleObject(owner.value,0)==WAIT_TIMEOUT;
        Handle thread(OpenThread(THREAD_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,tid));
        if(!thread || GetProcessIdOfThread(thread.value)!=pid || WaitForSingleObject(thread.value,0)!=WAIT_TIMEOUT ||
           GetWindowThreadProcessId(frame,&id)!=tid || id!=pid)return false;
        windows.hook=SetWindowsHookExW(WH_CBT,layout,library,tid);
        if(!windows.hook)return false;
#ifdef SC2_V19
        if(samples)sampled.hook=SetWindowsHookExW(WH_CALLWNDPROC,samples,library,tid);
#endif
        if(commands)menu.hook=SetWindowsHookExW(WH_GETMESSAGE,commands,library,tid);
        owner.value=thread.value;thread.value=nullptr;
        return true;
    }
};
using TrialObserver=std::function<void(HANDLE,DWORD,DWORD,FrameBinding*,const W&)>;
inline int run(const Plan& plan,Time start,Preflight* panel=nullptr,const TrialObserver& trial={},std::ostream* trialLog=nullptr){
    auto command=plan.command();
    const Path exe=command[0];
    require(fs::is_regular_file(exe),"SC2Editor_x64.exe not found. Check SC2_INSTALL");
    if(!plan.preview && !plan.selected.empty())
        require(env(L"SC2_V18_STABLE_HOST")==L"1","Experiments paused until host stability is confirmed (SC2_V18_STABLE_HOST)");
    Report report(plan.monitor && !plan.preview,start);
    report.event("launcher18",",\"workers\":"+std::to_string(plan.workers));
    Startup startup(plan);
    bool extended=plan.extension();
    if(plan.preview && plan.preload)startup.start();
    std::error_code ec;
    bool haveModule=extended && fs::is_regular_file(library(),ec);
    if(plan.preview){
        bool valid=haveModule && Identity(exe).valid;
        startup.finish();
        std::wcout<<L"extension="<<extended<<L" compatible="<<valid<<L" workers="<<plan.workers<<L"\n";
        if(extended)for(auto& [name,value]:plan.flags())std::wcout<<name<<L"="<<value<<L"\n";
        if(plan.preload)for(auto job:startup.jobs){
            auto& data=startup.results[job];
            std::wcout<<L"read "<<job<<L" "<<data.bytes<<L" "<<data.regions<<L" "<<data.matched<<L" "
                      <<data.selected<<L" "<<data.complete<<L"\n";
            if(!data.complete)return 4;
        }
        return extended && !valid?3:0;
    }
    // Keep an independent read lock through CreateProcess. The stock process
    // can start immediately, but the extension must wait for full verification.
    Preflight localCheck;
    auto& check=panel?*panel:localCheck;
    Handle launchFile(haveModule?readLock(exe):nullptr);
    // Quick rejection only. Exact length never grants access to the DLL.
    LARGE_INTEGER size{};
    if(launchFile && (!GetFileSizeEx(launchFile.value,&size) || size.QuadPart!=76447952))
        launchFile.reset();
    if(launchFile){
        report.event(check.ready()?"identity-prepared":"identity-start");
        check.start(exe);
    }else check.cancel();
    auto block=launchFile?environment(plan,exe,report.marks):std::vector<wchar_t>{};
    auto args=line(command);
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION process{};
    auto creation=Clock::now();
    if(!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_UNICODE_ENVIRONMENT,
                       launchFile?block.data():nullptr,exe.parent_path().c_str(),&si,&process))
        throw std::runtime_error("Cannot start SC2 Editor");
    const auto created=Clock::now();
    Handle host(process.hProcess),thread(process.hThread);
    // Launch the requested document first. Optional storage work overlaps
    // process initialization, without delaying CreateProcess or frame binding.
    report.event("editor-created",",\"pid\":"+std::to_string(process.dwProcessId)+
                 ",\"createMs\":"+std::to_string(ms(creation)));
    startup.start();
    std::unique_ptr<Library> extension;
    HOOKPROC callback=nullptr,commands=nullptr;
    if(extended){
        auto waitStart=Clock::now();
        auto identity=check.claim();
        if(launchFile && !identity)identity=std::make_unique<Identity>(exe);
        bool valid=identity && identity->matches(launchFile.value);
        if(valid){
            W image(32768,0);DWORD count=DWORD(image.size());
            valid=QueryFullProcessImageNameW(host.value,0,image.data(),&count)!=0;
            if(valid){
                image.resize(count);
                Handle loaded(readLock(image));
                valid=identity->matches(loaded.value);
            }
        }
        launchFile.reset();
        if(identity){
            auto& timing=identity->cost;
            report.event("identity-ready",",\"openMs\":"+std::to_string(timing.open)+
                ",\"readMs\":"+std::to_string(timing.read)+",\"hashMs\":"+std::to_string(timing.hash)+
                ",\"totalMs\":"+std::to_string(timing.total)+",\"waitAfterCreateMs\":"+std::to_string(ms(waitStart)));
            identity.reset();
        }
        report.event(valid?"compatible":"extension-unavailable");
        if(valid && WaitForSingleObject(host.value,0)==WAIT_TIMEOUT){
            try{
                auto loadStart=Clock::now();
                extension=std::make_unique<Library>(library());
                callback=extension->get<HOOKPROC>("EditorLayoutTest");
                if(plan.has(L"priority") || plan.flags().at(L"SC2_V16_GRID")==L"1")
                    commands=extension->get<HOOKPROC>("EditorCommands16");
                report.event("library-ready",",\"loadMs\":"+std::to_string(ms(loadStart)));
            }catch(...){callback=nullptr;commands=nullptr;extension.reset();report.event("library-error");}
        }
    }
#ifdef SC2_V19
    HOOKPROC samples=nullptr;
    Registration sampled;
    if(callback && plan.has(L"routes19")){
        try{samples=extension->get<HOOKPROC>("EditorCatalogMessage");}
        catch(...){callback=nullptr;commands=nullptr;report.event("routes19-unavailable");}
    }
#endif
    Registration layout,commandWatch;
    if(callback && process.dwThreadId && WaitForSingleObject(thread.value,0)==WAIT_TIMEOUT){
        auto install=[&]{return SetWindowsHookExW(WH_CBT,callback,extension->h,process.dwThreadId);};
        layout.hook=install();
        if(!layout.hook && GetLastError()==ERROR_INVALID_PARAMETER){
            auto state=WaitForInputIdle(host.value,250);
            if((!state || state==WAIT_TIMEOUT) && WaitForSingleObject(thread.value,0)==WAIT_TIMEOUT)
                layout.hook=install();
        }
        report.event(layout.hook?"hook-registered":"hook-error");
#ifdef SC2_V19
        if(layout.hook && samples){
            sampled.hook=SetWindowsHookExW(WH_CALLWNDPROC,samples,extension->h,process.dwThreadId);
            report.event(sampled.hook?"routes19-active":"routes19-unavailable");
        }
#endif
        if(layout.hook && commands){
            commandWatch.hook=SetWindowsHookExW(WH_GETMESSAGE,commands,extension->h,process.dwThreadId);
            report.event(commandWatch.hook?"command-hook":"command-hook-unavailable");
        }
    }
    FrameBinding binding(host.value,process.dwProcessId,layout.hook?process.dwThreadId:0,
                         extension?extension->h:nullptr,callback,commands);
#ifdef SC2_V19
    binding.samples=samples;
#endif
    if(trial && trialLog){
        using Millis=std::chrono::duration<double,std::milli>;
        *trialLog<<"create_begin_ms,"<<Millis(creation-start).count()
                 <<"\ncreated_ms,"<<Millis(created-start).count()<<'\n';
    }
    if(trial)trial(host.value,process.dwProcessId,process.dwThreadId,callback?&binding:nullptr,report.marks);
    if(!trial && (callback || plan.monitor)){
        std::function<bool(HWND)> bind;
        if(callback)bind=[&](HWND h){return binding.bind(h);};
        report.observe(host.value,process.dwProcessId,bind,startup);
    }else{
        startup.finish();
        if(trial && trialLog)startup.trialLog(*trialLog,start);
        report.startupProgress(startup);
    }
    return 0;
}
}
