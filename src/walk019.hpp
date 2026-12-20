#pragma once
// One sequential first-use pilot. This format deliberately cannot enter
// the independent, cold-process five-window release gate.
namespace trial {
inline const Words walkCategories={L"Actors",L"Effects",L"Abilities",L"Behaviors",L"Models",
                                    L"Weapons",L"Validators",L"Units"};
inline const Words walkMain={L"Triggers",L"UI",L"Data",L"Import",L"AI",L"Overview Manager",L"Cutscenes",L"Terrain"};
// Only for completing the remaining modules when a sequential probe has
// stopped. No simulator, no reuse of prior handles or partially open windows.
inline const Words walkTail={L"Overview Manager",L"Cutscenes",L"Terrain"};
inline const Words focusCategories={L"Actors",L"Models"};
inline const Words focusFour={L"Data",L"UI"};
inline const Words focusFive={L"Data",L"UI",L"Triggers"};
inline bool walkConsole(HMENU menu,UINT& result){
    unsigned matches=0;
    for(int i=0;i<GetMenuItemCount(menu);++i){
        wchar_t text[256]{};
        if(!GetMenuStringW(menu,UINT(i),text,256,MF_BYPOSITION))continue;
        auto name=clean(text);
        if(name!=L"Window" && name!=L"Окно")continue;
        auto sub=GetSubMenu(menu,i);
        for(int j=0;j<GetMenuItemCount(sub);++j){
            if(!GetMenuStringW(sub,UINT(j),text,256,MF_BYPOSITION))continue;
            auto command=clean(text);
            if((command!=L"Console" && command!=L"Консоль") || GetSubMenu(sub,j) ||
               (GetMenuState(sub,UINT(j),MF_BYPOSITION)&(MF_DISABLED|MF_GRAYED)))continue;
            result=GetMenuItemID(sub,j);
            ++matches;
        }
    }
    return matches==1 && result && result<65535;
}
// The file list may live on a hidden page. Read the logical count only.
// Never address a new selection, send input or switch that page.
inline bool archiveCount(HWND root,DWORD pid,DWORD_PTR& rows,bool& visible){
    const auto files=GetDlgItem(root,18);
    auto valid=[&]{return belongs(root,pid) && belongs(files,pid) &&
        GetParent(files)==root && GetAncestor(files,GA_ROOT)==root &&
        GetDlgItem(root,18)==files && GetDlgCtrlID(files)==18 && kind(files)==WC_LISTVIEWW;};
    if(!valid())return false;
    visible=IsWindowVisible(files) && IsWindowEnabled(files);
    return SendMessageTimeoutW(files,LVM_GETITEMCOUNT,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,2000,&rows) &&
        valid() && visible==bool(IsWindowVisible(files) && IsWindowEnabled(files)) && rows<=500000;
}
#ifdef SC2_V23
inline void directUnits23(HMENU layer,std::vector<UINT>& matches){
    // "Select From > Units" changes the selection filter, not the layer.
    for(int j=0;j<GetMenuItemCount(layer);++j){
        if(GetSubMenu(layer,j))continue;
        wchar_t item[128]{};
        if(!GetMenuStringW(layer,UINT(j),item,128,MF_BYPOSITION) ||
           !equal(clean(item),L"Units"))continue;
        auto id=GetMenuItemID(layer,j);
        if(id && id<65535 && !(GetMenuState(layer,UINT(j),MF_BYPOSITION)&(MF_DISABLED|MF_GRAYED)))
            matches.push_back(id);
    }
}
#endif
inline void verifyWalk(){
#ifdef SC2_V23
    auto layer=CreatePopupMenu(),filter=CreatePopupMenu();
    require(layer && filter && AppendMenuW(filter,MF_STRING,100,L"Units") &&
        AppendMenuW(layer,MF_POPUP,UINT_PTR(filter),L"Select From") &&
        AppendMenuW(layer,MF_STRING,101,L"&Units\tU"),"Layer fixture");
    std::vector<UINT> units;
    directUnits23(layer,units);
    DestroyMenu(layer);
    require(units==std::vector<UINT>{101},"Wrong Units command");
#endif
    std::set<W> items;
    for(auto& m:walkMain)require(items.insert(m).second,"Repeated module");
    for(auto& m:walkCategories)require(items.insert(m).second,"Repeated category");
    require(items.size()==16 && walkCategories.back()==L"Units" && equal(L"Модели",L"Models"),"Walk order");
    require(walkTail.size()<=walkMain.size() && std::equal(walkTail.rbegin(),walkTail.rend(),walkMain.rbegin()),"Walk suffix");
    Words order;
    for(const auto& name:focusFive){
        order.push_back(name);
        if(name==L"Data")order.insert(order.end(),focusCategories.begin(),focusCategories.end());
    }
    require(order==Words{L"Data",L"Actors",L"Models",L"UI",L"Triggers"},"Priority order");
    auto menu=CreateMenu(),sub=CreatePopupMenu();
    require(menu && sub && AppendMenuW(menu,MF_POPUP,UINT_PTR(sub),L"&Window") &&
        AppendMenuW(sub,MF_STRING,118,L"&Console"),"Walk menu fixture");
    UINT id=0;
    require(walkConsole(menu,id) && id==118,"Console command");
    require(AppendMenuW(sub,MF_STRING,119,L"Console") && !walkConsole(menu,id),"Ambiguous console");
    DestroyMenu(menu);
    INITCOMMONCONTROLSEX init{sizeof(INITCOMMONCONTROLSEX),ICC_LISTVIEW_CLASSES};
    require(InitCommonControlsEx(&init),"Common controls");
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,nullptr,nullptr);
    auto list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT|LVS_OWNERDATA,0,0,1,1,
                            root,HMENU(INT_PTR(18)),nullptr,nullptr);
    DWORD_PTR count=1;
    bool visible=true;
    const auto pid=GetCurrentProcessId();
    require(root && list && archiveCount(root,pid,count,visible) && !visible && !count &&
        !archiveCount(root,pid+1,count,visible),"Hidden archive ownership");
    SendMessageW(list,LVM_SETITEMCOUNT,39,0);
    require(archiveCount(root,pid,count,visible) && !visible && count==39,"Archive count refresh");
    DestroyWindow(list);
    require(!archiveCount(root,pid,count,visible),"Missing archive list");
    DestroyWindow(root);
    std::cout<<"Walk: module sequence, categories and unique Console command OK\n";
}
class Walk {
    Foreground& f;
    std::ofstream rows;
    Time origin;
    Snapshot previous{};
    bool privateRun;
#ifdef SC2_V21
    struct Span { W name;ULONGLONG begin,end; };
    std::vector<Span> spans;
#endif
    static std::string ascii(const W& name){
        std::string result;
        for(auto c:name){require(c>=32 && c<127 && c!=L',',"Invalid label");result+=char(c);}
        return result;
    }
    void activity(){
        f.checkExclusive();
        f.peak=0;f.sampled=Clock::now();
        f.previous=Snapshot::now(f.process);
        previous=f.previous;
        f.primaryRows=f.panelUnits=0;f.expanded=0;f.messages=false;
    }
    void record(const W& labelName,Time begin,ULONGLONG tick,Time ready,ULONGLONG end,
                const W& sample,const char* proof,Snapshot endCpu){
        const auto dt=endCpu.all-previous.all;
        double external=0;
        if(dt)external=std::max(0.,100.*(double(endCpu.busy-previous.busy)-
                double(endCpu.process-previous.process))/double(dt));
        auto peak=std::max(f.peak,external);
        const double seconds=std::chrono::duration<double>(ready-begin).count();
        require(!sample.empty() && seconds>0 && end>=tick,"Empty opening proof");
        rows<<ascii(labelName)<<','<<seconds<<','<<std::chrono::duration<double>(ready-origin).count()
            <<','<<tick<<','<<end<<','<<checksum(sample)<<','<<proof<<','<<f.primaryRows<<','
            <<f.panelUnits<<','<<f.expanded<<','<<peak<<','<<double(endCpu.process-previous.process)/1e7
            <<','<<int(peak<=25.)<<",0\n"<<std::flush;
        require(bool(rows),"Cannot store opening");
#ifdef SC2_V20
#ifdef SC2_V21
        if(labelName==L"UI" || labelName==L"Triggers" || labelName==L"Data" ||
           labelName==L"Actors" || labelName==L"Models")spans.push_back({labelName,tick,end});
#endif
        if(dt && labelName!=L"Text"){
#ifdef SC2_V21
            f.log<<"system_ticks_"<<ascii(labelName)<<','<<dt<<'\n'
                 <<"busy_ticks_"<<ascii(labelName)<<','<<endCpu.busy-previous.busy<<'\n'
                 <<"editor_ticks_"<<ascii(labelName)<<','<<endCpu.process-previous.process<<'\n';
#endif
            f.log<<"mean_system_pct_"<<ascii(labelName)<<','
                 <<100.*double(endCpu.busy-previous.busy)/double(dt)<<'\n'
                 <<"mean_editor_pct_"<<ascii(labelName)<<','
                 <<100.*double(endCpu.process-previous.process)/double(dt)<<'\n'
                 <<"mean_external_pct_"<<ascii(labelName)<<','<<external<<'\n';
        }
#endif
        std::cout<<ascii(labelName)<<" "<<seconds<<" s, external "<<peak<<"%\n"<<std::flush;
    }
    // Read stable control structure and populated list/tree sizes without
    // including HWNDs, transient focus, redraw state or user-specific names.
    bool paletteVisible=false,listingVisible=false;
    W controls(bool terrain=false){
        std::vector<W> shape;
        bool palette=false,summary=false;
        for(auto h:f.children()){
            W cls=kind(h);
            auto id=GetDlgCtrlID(h);
            if(cls==WC_LISTVIEWW || cls==WC_TREEVIEWW){
                // A disabled secondary list is part of the window shape. Never
                // address it as an interactive target or assume zero rows.
                if(!IsWindowEnabled(h)){
                    shape.push_back(cls+L":"+std::to_wstring(id)+L":disabled");
                    continue;
                }
                auto n=f.msg(h,cls==WC_LISTVIEWW?LVM_GETITEMCOUNT:TVM_GETCOUNT);
                require(n>=0 && n<=500000,"Invalid control count");
                if(id==15 && n>0)summary=true;
                if(terrain && id==1442 && cls==WC_TREEVIEWW && n>0){palette=true;f.panelUnits=uint64_t(n);}
                shape.push_back(cls+L":"+std::to_wstring(id)+L":"+std::to_wstring(n));
            }
        }
        if(f.scenario==L"Overview Manager" && !summary)return {};
        if(terrain){
            paletteVisible=palette;
            // Terrain can leave the asset palette on an inactive brush page.
            // Observe its logical row count only, as for Trigger panel 38.
            // Never expand, switch pages, select or send input to this page.
            if(!palette){
                struct Probe {DWORD pid;HWND found=nullptr;bool ambiguous=false;} state{f.pid};
                f.target(f.frame);
                EnumChildWindows(f.frame,[](HWND h,LPARAM p)->BOOL{
                    auto& s=*reinterpret_cast<Probe*>(p);
                    if(!belongs(h,s.pid) || GetDlgCtrlID(h)!=1442)return TRUE;
                    wchar_t cls[64]{};
                    if(!GetClassNameW(h,cls,64) || wcscmp(cls,WC_TREEVIEWW))return TRUE;
                    if(s.found)s.ambiguous=true;
                    s.found=h;
                    return TRUE;
                },LPARAM(&state));
                auto h=state.found;
                if(state.ambiguous || !belongs(h,f.pid) || GetAncestor(h,GA_ROOT)!=f.frame ||
                   IsWindowVisible(h) || GetDlgCtrlID(h)!=1442 || kind(h)!=WC_TREEVIEWW)return {};
                DWORD_PTR count=0;
                f.target(f.frame);
                if(!SendMessageTimeoutW(h,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,1000,&count)
                   || !count || count>500000)return {};
                shape.push_back(L"hidden:1442:"+std::to_wstring(count));
                f.panelUnits=count;
            }
        }
        std::sort(shape.begin(),shape.end());
        auto count=f.children().size();
        if(!count || (terrain && count<2))return {};
        W value=std::to_wstring(count);
        for(auto& item:shape)value+=L"/"+item;
        f.primaryRows=count;
        return value;
    }
    W assetTree(bool select,bool browse){
        auto h=f.control(browse?17:25,WC_TREEVIEWW);
        f.target(h);
        Accessible access(h);
        auto node=f.msg(h,TVM_GETNEXTITEM,TVGN_ROOT);
        W path;
        f.expanded=0;
        for(int depth=0;depth<5;++depth){
            require(node!=0,"Missing asset root");
            auto id=f.msg(h,TVM_MAPHTREEITEMTOACCID,WPARAM(node));
            auto text=access.text(LONG(id));
            path+=std::to_wstring(text.size())+L":"+text;
            auto child=f.msg(h,TVM_GETNEXTITEM,TVGN_CHILD,node);
            if(!child || depth==4)break;
            if(select && !(f.msg(h,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED))
                f.msg(h,TVM_EXPAND,TVE_EXPAND,node);
            require((f.msg(h,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED)!=0,"Asset expansion");
            node=child;++f.expanded;
        }
        if(select){
            f.target(h);
            DWORD_PTR result=0;
            require(SendMessageTimeoutW(h,TVM_SELECTITEM,TVGN_CARET,node,SMTO_ERRORONEXIT,browse?90000:30000,&result) &&
                result,"Resource selection timeout");
        }
        require(f.msg(h,TVM_GETNEXTITEM,TVGN_CARET)==node,"Asset selection lost");
        f.primaryRows=f.msg(h,TVM_GETCOUNT);
        require(f.primaryRows>0 && f.primaryRows<=500000,"Asset count");
        if(browse){
            f.target(f.frame);
            DWORD_PTR count=0;
            require(archiveCount(f.frame,f.pid,count,listingVisible),"Archive listing count");
            f.panelUnits=count;
            path+=listingVisible?L"/shown":L"/hidden";
        }
        return path+L"/"+std::to_wstring(f.primaryRows)+L"/"+std::to_wstring(f.panelUnits);
    }
    bool openFrame(const W& name){
        if(name==L"UI" && !f.messages){
            auto top=f.activeFrame();
            if(belongs(top,f.pid) && title(top)==L"Messages - StarCraft II Editor"){
                HWND layout=nullptr;
                for(auto h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT)){
                    if(!belongs(h,f.pid) || !IsWindowVisible(h) || !f.confirmed(title(h),name))continue;
                    require(!layout,"Ambiguous layout");layout=h;
                }
                if(!layout || !IsWindowEnabled(layout))return false;
                f.frame=layout;f.layoutMessages();
            }
        }
        if(name==L"Console" || name==L"Browse"){
            auto h=f.activeFrame();
            if(!belongs(h,f.pid) || !IsWindowVisible(h) || !IsWindowEnabled(h) ||
               label(title(h))!=name || IsIconic(h))return false;
            DWORD_PTR result=0;
            if(!SendMessageTimeoutW(h,WM_NULL,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,100,&result))return false;
            f.frame=h;
            if(name==L"Console")return f.control(13,L"RichEdit20W") && f.control(14,L"");
            if(kind(h)!=L"#32770")return false;
        }else if(!f.frameReady(name))return false;
        if(name==L"Data")return f.category(L"Units") && f.control(1025,WC_LISTVIEWW);
        if(name==L"UI" || name==L"Triggers")return f.control(18,WC_TREEVIEWW)!=nullptr;
        if(name==L"Browse" || name==L"Cutscenes"){
            auto tree=f.control(name==L"Browse"?17:25,WC_TREEVIEWW);
            return tree && f.msg(tree,TVM_GETCOUNT)>0;
        }
        return !f.children().empty();
    }
    template<class Start,class Check> void measure(const W& name,const char* proof,Start start,Check sample){
        f.scenario=name;
        f.target(f.frame);
        f.log<<"walk_step,"<<ascii(name)<<'\n'<<std::flush;
        activity();
        auto tick=GetTickCount64();
        auto begin=Clock::now();
        start();
        const auto controlsAt=Clock::now();
#ifdef SC2_V23
        if(privateRun && name==L"Terrain"){
            units23();
            palette23();
            f.paint();
            auto ready=Clock::now();
            auto end=GetTickCount64();
            record(name,begin,tick,ready,end,paletteProof23,"visible_palette_selection",Snapshot::now(f.process));
            return;
        }
#endif
        // Creation may replace a child between enumeration and WM_GETCOUNT.
        // On the private desktop only, retry the read-only sample and paint
        // checkpoint. The command above is sent exactly once. Never catch
        // a lost job, a user intervention, or an input/selection failure.
        if(privateRun && (name==L"Overview Manager" || name==L"Terrain" || name==L"Console")){
            const HWND owner=f.frame;
            unsigned retries=0;
            f.until([&]{
                ++retries;
                f.guard();
                if(!belongs(owner,f.pid) || f.frame!=owner || f.activeFrame()!=owner ||
                   !IsWindowVisible(owner) || !IsWindowEnabled(owner) || label(title(owner))!=name)return false;
                try{
                    f.target(owner);
                    auto state=controls(name==L"Terrain");
                    if(state.empty())return false;
                    f.paint();
                    auto ready=Clock::now();
                    auto end=GetTickCount64();
                    auto cpu=Snapshot::now(f.process);
                    auto measuredPeak=f.peak;
                    std::this_thread::sleep_for(200ms);
                    f.target(owner);
                    if(controls(name==L"Terrain")!=state)return false;
                    f.target(owner);
                    f.peak=measuredPeak;
                    f.log<<"read_retries_"<<ascii(name)<<','<<(retries-1)<<'\n';
                    if(name==L"Terrain"){
                        f.log<<"terrain_palette_visible,"<<paletteVisible<<'\n';
                        proof=paletteVisible?"terrain_palette":"terrain_controls_hidden_palette";
                    }
                    record(name,begin,tick,ready,end,state,proof,cpu);
                    return true;
                }catch(const Foreground::ChangingTarget&){return false;}
            },name==L"Terrain"?45:20);
            return;
        }
        W value=sample(true);
        for(unsigned tries=0;;++tries){
            require(tries<8 && !value.empty(),"No stable sample");
            f.paint();
            auto ready=Clock::now();
            auto end=GetTickCount64();
            auto cpu=Snapshot::now(f.process);
            auto measuredPeak=f.peak;
            std::this_thread::sleep_for(200ms);
            f.guard();
            if(!f.messages && f.layoutMessages()){value=sample(false);continue;}
            auto next=sample(false);
            if(value==next){
                f.peak=measuredPeak;
                if(name==L"Terrain"){
                    f.log<<"terrain_palette_visible,"<<paletteVisible<<'\n'<<std::flush;
                    proof=paletteVisible?"terrain_palette":"terrain_controls_hidden_palette";
                }
                if(name==L"Browse"){
                    f.log<<"archive_list_visible,"<<listingVisible<<'\n'<<std::flush;
                    proof=listingVisible?"asset_tree_and_list":"asset_tree_hidden_list";
                }
                record(name,begin,tick,ready,end,value,proof,cpu);
#ifdef SC2_V20
                // Logged after timing. This is the first verified control,
                // before selection and the final composition checkpoint.
                f.log<<"controls_ms_"<<ascii(name)<<','
                     <<std::chrono::duration<double,std::milli>(controlsAt-begin).count()<<'\n'<<std::flush;
#else
                (void)controlsAt;
#endif
                return;
            }
            value=std::move(next);
        }
    }
#ifdef SC2_V23
    // A Messages window may stay above Terrain on a private desktop.
    // Probe only our process. Never dismiss a warning or fake palette readiness.
    // Only on a dedicated lab desktop. Select a palette entry, never
    // click in the viewport or modify the map.
    void units23(){
        f.target(f.frame);
        std::vector<UINT> matches;
        auto menu=GetMenu(f.frame);
        for(int i=0;i<GetMenuItemCount(menu);++i){
            wchar_t name[128]{};
            GetMenuStringW(menu,UINT(i),name,128,MF_BYPOSITION);
            auto text=clean(name);
            if(text==L"Layer" || text==L"Layers" || text==L"Слой" || text==L"Слои")
                directUnits23(GetSubMenu(menu,i),matches);
        }
        f.log<<"terrain_unit_commands,"<<matches.size()<<'\n'<<std::flush;
        if(matches.size()==1){
            f.target(f.frame);
            require(PostMessageW(f.frame,WM_COMMAND,matches.front(),0),"Terrain command");
        }
    }
    void palette23(){
        HWND tree=nullptr,list=nullptr;
        f.until([&]{
            if(!f.frameReady(L"Terrain"))return false;
            auto units=f.control(337,WC_LISTVIEWW);
            if(units && IsWindowEnabled(units) && f.msg(units,LVM_GETITEMCOUNT)>0){
                list=units;return true;
            }
            for(int id:{1442,1642}){
                auto h=f.control(id,WC_TREEVIEWW);
                if(h && IsWindowEnabled(h) && f.msg(h,TVM_GETCOUNT)>0){tree=h;return true;}
            }
            return false;
        },30);
        if(list){
            // The Units layer can expose a list instead of the category tree.
            // Verify an actual selection and the companion graphics control.
            auto state=f.listSample(list,&f.primaryRows);
            Accessible access(list);
            auto first=f.msg(list,LVM_GETNEXTITEM,WPARAM(-1),LVNI_SELECTED);
            const int item=first==0 && f.primaryRows>1?1:0;
            f.target(list);
            if(FAILED(access.obj->accSelect(SELFLAG_TAKESELECTION,Accessible::child(item+1))))
                throw Foreground::Timeout();
            HWND preview=nullptr;
            f.until([&]{
                if(f.msg(list,LVM_GETSELECTEDCOUNT)!=1 ||
                   f.msg(list,LVM_GETNEXTITEM,WPARAM(-1),LVNI_SELECTED)!=item)return false;
                for(auto child:f.children()){
                    if(kind(child)!=L"GfxViewClass" || GetDlgCtrlID(child)==19 || !IsWindowEnabled(child))continue;
                    RECT size{};
                    if(!GetClientRect(child,&size) || size.right<=0 || size.bottom<=0)continue;
                    preview=child;return true;
                }
                return false;
            },10);
            auto viewport=f.control(19,L"GfxViewClass");
            if(!viewport || !IsWindowEnabled(viewport))throw Foreground::Timeout();
            f.msg(viewport,WM_NULL);f.msg(preview,WM_NULL);f.paint();
            if(state!=f.listSample(list) || f.msg(list,LVM_GETNEXTITEM,WPARAM(-1),LVNI_SELECTED)!=item)
                throw Foreground::Timeout();
            f.panelUnits=337;
            paletteProof23=L"Units/"+state+L"/"+std::to_wstring(item)+L"/"+access.text(item+1);
            f.log<<"terrain_selected_index,"<<item<<"\nterrain_preview,1\n"<<std::flush;
            return;
        }
        auto count=f.msg(tree,TVM_GETCOUNT);
        auto node=f.msg(tree,TVM_GETNEXTITEM,TVGN_ROOT);
        W path;
        for(int level=0;level<24 && node;++level){
            auto child=f.msg(tree,TVM_GETNEXTITEM,TVGN_CHILD,node);
            if(!child)break;
            if(!(f.msg(tree,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED))
                f.msg(tree,TVM_EXPAND,TVE_EXPAND,node);
            if(!(f.msg(tree,TVM_GETITEMSTATE,WPARAM(node),TVIS_EXPANDED)&TVIS_EXPANDED))throw Foreground::Timeout();
            node=child;++f.expanded;
        }
        if(!node || f.msg(tree,TVM_GETNEXTITEM,TVGN_CHILD,node))throw Foreground::Timeout();
        f.msg(tree,TVM_SELECTITEM,TVGN_CARET,node);
        f.until([&]{return f.msg(tree,TVM_GETNEXTITEM,TVGN_CARET)==node;},10);
        f.paint();
        auto viewport=f.control(19,L"GfxViewClass");
        if(!viewport || !IsWindowEnabled(viewport))throw Foreground::Timeout();
        f.msg(viewport,WM_NULL);
        Accessible access(tree);
        auto id=f.msg(tree,TVM_MAPHTREEITEMTOACCID,WPARAM(node));
        path=access.text(LONG(id));
        if(f.msg(tree,TVM_GETNEXTITEM,TVGN_CARET)!=node || f.msg(tree,TVM_GETCOUNT)!=count)
            throw Foreground::Timeout();
        f.primaryRows=uint64_t(count);f.panelUnits=uint64_t(GetDlgCtrlID(tree));
        paletteProof23=std::to_wstring(f.panelUnits)+L"/"+std::to_wstring(count)+L"/"+path;
    }
    W paletteProof23;
    bool viewport23(double& seconds,Time begin){
        HWND viewport=nullptr;
        for(auto top=GetTopWindow(nullptr);top;top=GetWindow(top,GW_HWNDNEXT)){
            if(!belongs(top,f.pid) || !IsWindowVisible(top) || IsIconic(top) ||
               !IsWindowEnabled(top) || !f.confirmed(title(top),L"Terrain"))continue;
            struct Probe {HWND found;DWORD pid;} search{nullptr,f.pid};
            EnumChildWindows(top,[](HWND h,LPARAM data)->BOOL{
                auto& probe=*reinterpret_cast<Probe*>(data);
                wchar_t cls[64]{};
                if(belongs(h,probe.pid) && IsWindowVisible(h) && IsWindowEnabled(h) &&
                   GetDlgCtrlID(h)==19 && GetClassNameW(h,cls,64) && !wcscmp(cls,L"GfxViewClass")){
                    probe.found=h;return FALSE;
                }
                return TRUE;
            },LPARAM(&search));
            viewport=search.found;
            if(viewport)break;
        }
        RECT r{};
        DWORD_PTR reply=0;
        if(!viewport || !GetClientRect(viewport,&r) || r.right<=0 || r.bottom<=0 ||
           !SendMessageTimeoutW(viewport,WM_NULL,0,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,100,&reply) ||
           DwmFlush()!=S_OK || !belongs(viewport,f.pid) || !IsWindowVisible(viewport))return false;
        seconds=std::chrono::duration<double>(Clock::now()-begin).count();
        f.log<<"terrain_viewport_s,"<<seconds<<"\nterrain_pixels,"<<r.right<<"x"<<r.bottom<<'\n'<<std::flush;
        return true;
    }
#endif
    void module(const W& name){
        for(auto h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT))
            require(!belongs(h,f.pid) || label(title(h))!=name,"Already open");
#ifdef SC2_V23
        if(privateRun && name==L"Terrain"){
            measure(name,"controls",[&]{
                const auto start=Clock::now();
                f.issue(name,true);
                double observed=0;
                f.until([&]{
                    if(!observed)viewport23(observed,start);
                    if(observed && Clock::now()-start>std::chrono::duration<double>(observed+15))
                        throw Foreground::Timeout();
                    return observed>0 && openFrame(name);
                },120);
            },[&](bool){return controls(true);});
            return;
        }
#endif
        const bool tree=name==L"Triggers" || name==L"UI";
        measure(name,tree?"tree_panel":name==L"Data"?"object_fields":name==L"Cutscenes"?"asset_tree":"controls",
            [&]{f.issue(name,true);f.until([&]{return openFrame(name);},120);},
            [&](bool select){
                if(tree)return f.tree(select);
                if(name==L"Data")return f.data(select);
                if(name==L"Cutscenes")return assetTree(select,false);
                W state;
                f.until([&]{state=controls(name==L"Terrain");return !state.empty();},name==L"Terrain"?45:20);
                return state;
            });
    }
    void categories(bool focused){
        for(auto& category:(focused?focusCategories:walkCategories)){
            measure(category,"object_fields",[&]{
                f.issue(category,false);
                f.until([&]{return f.frameReady(L"Data") && f.category(category) &&
                    f.control(1025,WC_LISTVIEWW);},60);
            },[&](bool select){return f.data(select);});
        }
        if(focused)return;
        auto table=f.control(1025,WC_LISTVIEWW);
        auto count=f.msg(table,LVM_GETITEMCOUNT);
        require(count>0 && f.category(L"Units"),"Missing Units");
        for(bool search:{true,false}){
            auto edit=f.control(18,L"Edit");
            auto query=search?(title(f.frame).find(L"Data - ")==0?L"Marine":L"Морпех"):L"";
            measure(search?L"search":L"clear","read_list",[&]{
                require(f.msg(edit,WM_SETTEXT,0,LPARAM(query)),"Search refused");
                f.until([&]{
                    auto n=f.msg(table,LVM_GETITEMCOUNT);
                    return search?n>0 && n<count:n==count;
                },15);
            },[&](bool){return f.listSample(table,&f.primaryRows);});
        }
        measure(L"fields","object_fields",[]{},[&](bool select){return f.data(select);});
        for(bool xml:{true,false}){
            W key=xml?L"XML View":L"Table View";
            measure(key,xml?"xml_length":"object_fields",[&]{
                f.issue(key,false);
                f.until([&]{
                    auto text=f.control(2029,L"Scintilla");
                    auto fields=f.control(2025,WC_LISTVIEWW);
                    return xml?text && f.msg(text,2006)>0:!text && fields && f.msg(fields,LVM_GETITEMCOUNT)>0;
                },30);
            },[&](bool select){
                if(!xml)return f.data(select);
                f.panelUnits=f.msg(f.control(2029,L"Scintilla"),2006);
                return std::to_wstring(f.panelUnits);
            });
        }
    }
    void archive(){
        UINT id=0;
        f.target(f.frame);
        require(walkConsole(GetMenu(f.frame),id),"Console command unavailable");
        measure(L"Console","console_controls",[&]{
            f.target(f.frame);
            require(PostMessageW(f.frame,WM_COMMAND,id,0)!=FALSE,"Cannot open Console");
            f.until([&]{return openFrame(L"Console");},20);
        },[&](bool){return controls();});
        auto edit=f.control(13,L"RichEdit20W"),enter=f.control(14,L"");
        require(title(enter)==L"Enter" || title(enter)==L"Ввод","Unexpected Console button");
        require(f.msg(edit,WM_GETTEXTLENGTH)==0 && f.msg(edit,WM_SETTEXT,0,LPARAM(L"browse")) &&
            f.msg(edit,WM_GETTEXTLENGTH)==6,"Console not empty or unavailable");
        measure(L"Browse","asset_tree_and_list",[&]{
            f.target(enter);
            require(PostMessageW(enter,BM_CLICK,0,0)!=FALSE,"Cannot open Browse");
            f.until([&]{return openFrame(L"Browse");},180);
        },[&](bool select){return assetTree(select,true);});
    }
public:
#ifdef SC2_V21
    // Raw wall times remain available on a miss. Report CPU attribution only
    // from counters for this module inside its actual measured interval.
#ifdef SC2_V22
    void report22(const Path& marks,const Plan& plan){
        std::ifstream in(marks);
        require(bool(in),"Missing 0.22 marks");
        for(const auto& span:spans){
            const auto name=ascii(span.name);
            if(!plan.has(name=="UI" || name=="Triggers"?L"tree22":L"open22"))continue;
            Sample22 sample(name);
            in.clear();in.seekg(0);
            std::string row;
            while(std::getline(in,row)){
                auto first=row.find(','),second=row.find(',',first+1);
                require(first!=row.npos && second!=row.npos,"Broken 0.22 mark");
                const auto tick=std::stoull(row.substr(0,first));
                if(tick<span.begin || tick>span.end)continue;
                sample.observe(row.substr(first+1,second-first-1),row.substr(second+1));
            }
            sample.emit(f.log,"_"+name);
            f.log<<"open22_applied_"<<name<<','<<sample.applied(plan.has(L"pack22"),unsigned(plan.workers))<<'\n';
        }
    }
#endif
    void cpuReport(const Path& marks,unsigned workers){
        std::ifstream in(marks);
        require(bool(in),"Missing CPU marks");
        for(const auto& span:spans){
            Sample21 sample(span.name);
            in.clear();in.seekg(0);
            std::string row;
            while(std::getline(in,row)){
                auto first=row.find(','),second=row.find(',',first+1);
                require(first!=row.npos && second!=row.npos,"Broken CPU mark");
                const auto tick=std::stoull(row.substr(0,first));
                if(tick<span.begin || tick>span.end)continue;
                sample.observe(row.substr(first+1,second-first-1),row.substr(second+1));
            }
            sample.emit(f.log,"_"+ascii(span.name));
            f.log<<"cpu21_consumed_"<<ascii(span.name)<<','<<sample.consumed(workers)<<'\n';
        }
    }
#endif
    Walk(Foreground& state,const Path& dest,Time start,bool lab)
        :f(state),rows(dest/L"walk.csv"),origin(start),privateRun(lab){
        require(bool(rows),"Missing walk log");
        rows<<std::setprecision(10)
            <<"action,seconds,elapsed_s,begin_tick,end_tick,sample_sha256,proof,rows,panel,expanded,external_pct,cpu_s,load_ok,gate_eligible\n";
    }
    void run(HANDLE process,DWORD pid,FrameBinding* binding,bool tail,bool four,bool five,bool maps,bool terrainOnly){
        const Words justTerrain={L"Terrain"};
        const Words focusMaps={L"Data",L"UI",L"Triggers",L"Cutscenes",L"Terrain"};
        auto tick=GetTickCount64();
        previous=Snapshot::now(process);
        f.prepare(process,pid,origin,binding);
        // Toolkit returns after process creation. Until then its helper and
        // process costs cannot be separated from application startup.
        auto sample=controls();
        auto ready=Clock::now();
        auto end=GetTickCount64();
        auto cost=Snapshot::now(process);
        if(!tail)record(L"Text",origin,tick,ready,end,sample,"startup_with_map",cost);
        // One new process per arm, no pre-opening, searches or unrelated windows.
        bool archived=false;
        for(auto& name:(terrainOnly?justTerrain:maps?focusMaps:five?focusFive:four?focusFour:tail?walkTail:walkMain)){
#ifdef SC2_V22
            // A missing Terrain palette must not prevent the independent archive
            // measurement. Only close these two known windows on the lab desktop.
            if(privateRun && !maps && name==L"Terrain"){
                UINT id=0;
                if(walkConsole(GetMenu(f.frame),id)){
                    archive();
                    archived=true;
                    for(const auto* expected:{L"Browse",L"Console"}){
                        auto window=f.activeFrame();
                        if(!belongs(window,f.pid) || label(title(window))!=expected){
                            if(W(expected)==L"Console")break;
                            require(false,"Unexpected archive owner");
                        }
                        f.frame=window;
                        f.target(window);
                        require(PostMessageW(window,WM_CLOSE,0,0)!=FALSE,"Cannot dismiss archive");
                        f.until([&]{return !belongs(window,f.pid) || !IsWindowVisible(window);},15);
                    }
                    f.until([&]{return f.frameReady(L"Cutscenes");},15);
                }
            }
#endif
            try{module(name);}
            catch(const Foreground::Timeout&){
                // If a required panel is absent, never record its opening
                // time. Continue the lab only from a responsive, owned frame.
#ifdef SC2_V23
                if(privateRun && (maps || archived) && name==L"Terrain"){
                    f.guard();
                    f.walkMissing=true;
                    f.log<<"missing,Terrain\n"<<std::flush;
                    continue;
                }
#endif
                if(!privateRun || (name!=L"Terrain" && name!=L"Overview Manager") || !f.frameReady(name))throw;
                f.target(f.frame);
                f.walkMissing=true;
                f.log<<"missing,"<<ascii(name)<<'\n'<<std::flush;
            }
            if(name==L"Data")categories(four || five || maps);
        }
        if(!maps && !four && !five && !archived)archive();
        if(!privateRun)f.closeOwned(true);
    }
};
inline int walkRun(int argc,wchar_t** argv){
    require(argc>=6 && env(L"SC2_V18_STABLE_HOST")==L"1","Walk needs stability confirmation and MAP DEST --mode");
    const bool tail=W(argv[1])==L"--walk-tail-lab";
    const bool four=W(argv[1])==L"--walk-four-lab";
    const bool five=W(argv[1])==L"--walk-five-lab";
    const bool terrainOnly=W(argv[1])==L"--walk-terrain-lab";
    const bool maps=terrainOnly || W(argv[1])==L"--walk-maps-lab";
    const bool lab=maps || tail || four || five || W(argv[1])==L"--walk-lab";
    auto inputStamp=input();
    require(lab?defaultInput():clearDesktop(),"Unavailable desktop");
    if(!lab)ensureAvailable(inputStamp);
    auto map=fs::canonical(argv[2]),dest=fs::absolute(argv[3]);
    require(ordinary(map) && local(map) && local(dest) && lower(map.extension().wstring())==L".sc2map","Expected local map");
    auto plan=parse(Words(argv+4,argv+argc),map);
    require(!plan.preview && !plan.metrics && plan.map==map && plan.module==L"Text" &&
            (plan.mode==L"Original" || (plan.mode==L"Experimental" && plan.extension())) &&
            !plan.has(L"opening19") && !plan.has(L"routes19") && !plan.has(L"map-open") &&
            !plan.has(L"startup-index") && plan.workers<=8,"Unsupported walk configuration");
    require(Identity(editor()).valid,"Unverified editor");
    const auto sha=fileHash(map);
    require(fs::create_directories(dest),"Walk output exists");
    std::ofstream out(dest/L"session.csv");
    require(bool(out),"No walk log");
    plan.monitor=true;plan.map=dest/L"Seed.SC2Map";
    require(fs::copy_file(map,plan.map) && fileHash(plan.map)==sha,"Map copy mismatch");
    out<<std::setprecision(12)<<"key,value\nversion,"<<releaseAscii<<"\nisolated,"<<lab<<"\nmap_sha256,"<<sha
       <<"\neditor_sha256,"<<supported<<"\nrunner_sha256,"<<fileHash(executable())
       <<"\nworkers,"<<plan.workers<<"\nfeatures,";
    for(auto& feature:plan.selected){
        for(auto c:feature){require(c>=32 && c<127,"Invalid feature");out<<char(c);}
        out<<' ';
    }
    out<<"\ntail_only,"<<tail<<"\ngate_eligible,0\n";
    if(terrainOnly)out<<"route,Terrain\n";
    else if(maps)out<<"route,Data Actors Models UI Triggers Cutscenes Terrain\n";
    if(four)out<<"route,Data Actors Models UI\n";
    if(five)out<<"route,Data Actors Models UI Triggers\n";
    if(plan.extension())out<<"dll_sha256,"<<fileHash(library())<<'\n';
    out<<std::flush;
    require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"No accessibility");
    struct End {~End(){CoUninitialize();}} apartment;
    Foreground test{inputStamp,0,nullptr,0,nullptr,L"Text",out};
    auto start=Clock::now();
    TrialObserver observe=[&](HANDLE process,DWORD pid,DWORD tid,FrameBinding* binding,const W& marks){
        require((binding!=nullptr)==plan.extension(),"Wrong DLL state");
        test.launchThread=tid;
        Walk walk(test,dest,start,lab);
        try{
            walk.run(process,pid,binding,tail,four,five,maps,terrainOnly);
        }catch(...){
            if(!lab && test.source && !test.closing && noIntervention(inputStamp) && belongs(test.activeFrame(),pid)){
                try{test.closeOwned(true);}catch(...){}
            }
            if(plan.extension() && fs::is_regular_file(marks))fs::copy_file(marks,dest/L"events.csv");
            throw;
        }
        if(plan.extension()){
            require(fs::copy_file(marks,dest/L"events.csv"),"Missing extension events");
            std::ifstream events(dest/L"events.csv");
            std::string line;
            bool verified=false,activated=false;
            while(std::getline(events,line)){
                if(line.find(",route19-verified,95,0")!=line.npos)verified=true;
                if(line.find(",extension18-ready,")!=line.npos)activated=true;
                require(line.find("-mismatch,")==line.npos && line.find("scene-failure,")==line.npos,"DLL mismatch");
            }
            require(verified && activated,"No matching 98745 activation");
#ifdef SC2_V21
#ifdef SC2_V22
            if(plan.has(L"open22") || plan.has(L"tree22"))walk.report22(dest/L"events.csv",plan);
#endif
            if(plan.has(L"cpu21"))walk.cpuReport(dest/L"events.csv",unsigned(plan.workers));
#endif
        }
    };
    try{
        if(lab)toolkit(plan,observe);
        else{
            require(input()==inputStamp && clearDesktop(),"Intervention before start");
            run(plan,start,nullptr,observe,&out);
        }
        require(fileHash(map)==sha && fileHash(plan.map)==sha,"Changed source or copy");
        out<<"unchanged,1\ncomplete,"<<int(!test.walkMissing)<<'\n';
        if(test.walkMissing)return 5;
    }catch(const std::exception& e){out<<"complete,0\nerror,"<<e.what()<<'\n'<<std::flush;throw;}
    return 0;
}
}
