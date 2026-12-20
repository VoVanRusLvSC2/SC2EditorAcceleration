// Included from controlcheck020.cpp inside the hidden-control fixture.
struct Monitor22 {
    int writes=0,primary=0,notices=0;
    bool veto=false,mutate=false;
    static LRESULT CALLBACK list(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref){
        auto& self=*reinterpret_cast<Monitor22*>(ref);
        if(m==LVM_SETITEMW && lp){
            ++self.writes;
            if(!reinterpret_cast<LVITEMW*>(lp)->iSubItem)++self.primary;
        }
        return DefSubclassProc(h,m,wp,lp);
    }
    static LRESULT CALLBACK parent(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref){
        auto& self=*reinterpret_cast<Monitor22*>(ref);
        if(m==WM_NOTIFY && lp){
            auto& hdr=*reinterpret_cast<NMHDR*>(lp);
            if(hdr.code==LVN_ITEMCHANGING || hdr.code==LVN_ITEMCHANGED){
                ++self.notices;
                if(self.veto && hdr.code==LVN_ITEMCHANGING)return TRUE;
                if(self.mutate && hdr.code==LVN_ITEMCHANGING){
                    self.mutate=false;
                    wchar_t text[]=L"nested";
                    ListView_SetItemText(hdr.hwndFrom,0,1,text);
                }
            }
        }
        return DefSubclassProc(h,m,wp,lp);
    }
};
void reports22(bool parallel){
    const auto plan=parse({L"--mode",L"Experimental",L"--workers",L"2",L"--enable",parallel?L"pack22":L"open22"});
    const auto flags=plan.flags();
    require(plan.has(L"data-local") && flags.at(L"SC2_V19_POOL")==L"0" &&
            flags.at(L"SC2_V16_CELLS")==L"0" && !plan.has(L"cpu21"),"0.22 policy isolation");
    for(const auto& [key,v]:flags)SetEnvironmentVariableW(key.c_str(),v.c_str());
    Monitor22 monitor;
    Fixture fixture;
    auto h=fixture.child(WC_LISTVIEWW,1025,LVS_REPORT);
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=96;
    for(int i=0;i<3;++i)require(ListView_InsertColumn(h,i,&col)==i,"Column creation");
    require(SetWindowSubclass(fixture.root,Monitor22::parent,22,DWORD_PTR(&monitor)) &&
            SetWindowSubclass(h,Monitor22::list,22,DWORD_PTR(&monitor)) && grid16::attach(h,true),"Grid attachment");
    auto* owner=reinterpret_cast<grid16::Grid*>(GetPropW(h,grid16::prop));
    require(owner && owner->report22 && !owner->labels && !owner->fresh,"Wrong 0.22 binding");
    auto& report=*owner->report22;
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    ListView_SetItemCount(h,1097);
    require(report.active==parallel && !report.cache.stats.submitted,"Units dispatch policy");
    ListView_SetItemCount(h,6720);
    require(report.active,"Missing capacity hint");
    constexpr int count=1025;
    for(int i=0;i<count;++i){
        LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i;
        require(ListView_InsertItem(h,&row)==i,"Append");
    }
    auto title=[](int row,int column)->W{
        if(column==2)return row%3?L"Units / Marine":L"";
        return (column?L"Модель / Ж":L"Actor / ")+std::to_wstring(row);
    };
    auto write=[&](int i,int c,W text){
        LVITEMW q{};q.iItem=i;q.iSubItem=c;q.mask=LVIF_TEXT;q.pszText=text.data();
        return ListView_SetItem(h,&q)!=0;
    };
    auto get=[&](int i,int c,int size=600){
        wchar_t out[600]{};
        LVITEMW q{};q.iItem=i;q.iSubItem=c;q.mask=LVIF_TEXT;q.pszText=out;q.cchTextMax=size;
        require(ListView_GetItem(h,&q) && q.pszText==out,"Read");
        return W(out);
    };
    for(int i=0;i<count;++i)
        for(int c=0;c<3;++c)require(write(i,c,title(i,c)),"Population");
    auto& cache=report.cache;
    require(!cache.stats.submitted && !cache.stats.serial && !cache.demand,"Speculative indexing on first pass");
    wchar_t header[]=L"Updated title";
    LVCOLUMNW renamed{};renamed.mask=LVCF_TEXT;renamed.pszText=header;
    require(ListView_SetColumn(h,1,&renamed) && report.headerSeen && report.active &&
            !report.hintsOnly && !cache.stats.submitted,"Caption-only update invalidated population");
    const auto primary=monitor.primary,notices=monitor.notices;
    const auto writes=monitor.writes;
    for(int i=0;i<1024;++i){
        if(i==31)require(!cache.stats.submitted,"Premature dispatch");
        if(parallel && i==128){
            // Only this test waits. The DLL never waits for a sealed block.
            const auto deadline=Clock::now()+1500ms;
            for(unsigned j=1;j<8;++j){
                auto& page=cache.pages[j];
                while(page.result && !page.result->ready.load() && Clock::now()<deadline)Sleep(1);
                require(page.result && page.result->ready,"Worker result unavailable");
            }
        }
        require(write(i,0,title(i,0)) && write(i,1,title(i,1)),"Second pass");
        require(get(i,0)==title(i,0) && get(i,1)==title(i,1) && get(i,2)==title(i,2),"Width read");
    }
    const auto& s=cache.stats;
    require(monitor.primary-primary==1024 && monitor.writes-writes==1024 && monitor.notices-notices==2048,
            "Primary notices or redundant subitem writes");
    require(report.active && !report.disabled && s.skipped+s.confirmed==1024 && s.checked+s.reads==3072 &&
            s.confirmed>=32 && s.checked>=96 && s.skipped && s.reads,"No validated column reuse");
    require(parallel?(s.submitted==8 && s.consumed==7 && s.serial==1 && s.packed && s.packed<s.skipped+s.reads && s.cycles &&
                      cache.activity && cache.activity->peak.load()>=1 && cache.activity->peak.load()<=2):
                     (s.serial==8 && !s.packed && !s.submitted),"No applied pages");
    std::cout<<(parallel?"pack22":"open22")<<" primary="<<monitor.primary-primary
             <<" notices="<<monitor.notices-notices<<" duplicate="<<s.skipped<<" probes="<<s.confirmed
             <<" reads="<<s.reads<<" checked="<<s.checked<<" worker_uses="<<s.packed
             <<" worker_pages="<<s.consumed<<'\n';
    require(get(0,0,4)==title(0,0).substr(0,3),"Truncated read");
    auto selectionPass=[&](int first,int second){
        for(int i=0;i<512;++i){
            const int row=(i*127)%512;
            const auto selected=ListView_GetItemState(h,row,LVIS_SELECTED);
            require(bool(selected)==(row==first || row==second),"Selection in permuted report");
        }
    };
    selectionPass(-1,-1);
    ListView_SetItemState(h,419,LVIS_SELECTED,LVIS_SELECTED);
    ListView_SetItemState(h,37,LVIS_SELECTED,LVIS_SELECTED);
    selectionPass(37,419);
    ListView_SetItemState(h,37,0,LVIS_SELECTED);
    selectionPass(-1,419);
    require(report.selection.served && report.selection.checked>=24,"Missing sparse read evidence");
    std::cout<<"selection22 served="<<report.selection.served<<" checks="<<report.selection.checked<<" scans=3\n";
    ListView_SetItemState(h,-1,LVIS_SELECTED,LVIS_SELECTED);
    const auto priorReads=report.selection.served;
    for(int i=0;i<128;++i)require(ListView_GetItemState(h,i,LVIS_SELECTED)==LVIS_SELECTED,"Dense selection");
    require(report.selection.served==priorReads,"Did not decline dense selection");
    ListView_SetItemState(h,-1,0,LVIS_SELECTED);
    monitor.veto=true;
    require(!write(2,0,L"veto") && get(2,0)==title(2,0),"Lost veto");
    monitor.veto=false;
    require(write(0,1,L"new") && get(0,1)==L"new","Changed literal");
    require(write(1,1,W(516,L'z')) && get(1,1)==W(516,L'z'),"Long literal");
    // A native column refresh between two passes does not announce capacity again.
    LVCOLUMNW refresh{};refresh.mask=LVCF_WIDTH;refresh.cx=110;
    require(ListView_SetColumn(h,1,&refresh) && report.active && report.hintsOnly,"Lost column refresh");
    auto priorWrites=monitor.writes;
    require(write(321,1,title(321,1)) && monitor.writes==priorWrites && s.advisory==1,"Unverified duplicate");
    LVITEMW hidden{};hidden.iItem=322;hidden.iSubItem=1;hidden.mask=LVIF_TEXT;
    wchar_t replacement[]=L"Different";hidden.pszText=replacement;
    require(CallWindowProcW(owner->original,h,LVM_SETITEMW,0,LPARAM(&hidden))!=0,"Hidden change");
    require(get(322,1)==replacement && write(322,1,title(322,1)) && get(322,1)==title(322,1)
            && monitor.writes==priorWrites+2,"Stale hint suppressed a write");
    require(ListView_DeleteColumn(h,2) && ListView_InsertColumn(h,2,&refresh)==2 &&
            report.active && !report.hintsOnly && !cache.extent,"Column recreation");
    require(write(330,2,L"replacement") && get(330,2)==L"replacement","Recreated column contents");
    require(write(321,1,L"fresh") && get(321,1)==L"fresh" && !cache.stats.advisory,
            "Column rebuild must capture new writes without stale verification");
    require(write(321,1,L"fr") && get(321,1)==L"fr","Shorter replacement");
    auto boundary=cache.epoch->load();
    require(ListView_DeleteItem(h,0) && !report.active && cache.epoch->load()!=boundary &&
            get(0,1)==W(516,L'z'),"Stale position after delete");
    ListView_SetItemCount(h,10142);
    monitor.mutate=true;
    require(write(1,0,L"again") && !report.active && get(0,1)==L"nested","Nested mutation");
    ListView_SetItemCount(h,10142);
    require(write(1,1,L"correct"),"Mismatch setup");
    LVITEMW q{};q.iItem=1;q.iSubItem=1;q.mask=LVIF_TEXT;
    wchar_t alternate[]=L"unobserved";q.pszText=alternate;
    require(CallWindowProcW(owner->original,h,LVM_SETITEMW,0,LPARAM(&q))!=0,"Bypass fixture");
    if(parallel){
        cache.advance(1);
        auto& page=cache.pages[0];
        const auto deadline=Clock::now()+1500ms;
        while(page.result && !page.result->ready.load() && Clock::now()<deadline)Sleep(1);
    }
    require(get(1,1)==alternate && report.disabled && !report.active,"Divergence must disable the cache");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
}

void trees22(){
    for(auto layout:{true,false}){
        auto plan=parse({L"--mode",L"Experimental",L"--enable",L"tree22",layout?L"layout-tree":L"trigger-tree"});
        auto flags=plan.flags();
        require(!plan.has(L"cpu21") && !plan.has(L"data-local") &&
                flags.at(L"SC2_V19_POOL")==L"0" &&
                flags.at(L"SC2_V11_DATA")==L"0","Independent 0.22 tree mode");
        for(const auto& [key,v]:flags)SetEnvironmentVariableW(key.c_str(),v.c_str());
        Fixture f;
        auto h=f.child(WC_TREEVIEWW,layout?18:28);
        tree17::attach(h,layout);
        DWORD_PTR ref=0;
        require(GetWindowSubclass(h,catalog::treeProc,1,&ref)!=FALSE && ref,"Missing tree policy");
        auto tree=reinterpret_cast<catalog::Tree*>(ref)->scene;
        require(tree->tree22 && tree->fastLabels && bool(tree->lanes)==layout,"Wrong caption mode");
        auto insert=[&](HTREEITEM parent,W text){
            TVINSERTSTRUCTW item{};
            item.hParent=parent;item.hInsertAfter=TVI_LAST;item.item.mask=TVIF_TEXT;
            item.item.pszText=text.data();
            HTREEITEM id=TreeView_InsertItem(h,&item);
            require(id && tree->owns(id),"Missing logical tree node");
            return id;
        };
        auto root=insert(TVI_ROOT,L"Root");
        // Exercise the post-observer path used after the first native paint.
        opening18::finish(false);
        HTREEITEM previous=nullptr;
        for(int i=0;i<512;++i){
            auto title=layout?L"Layout / "+std::to_wstring(i):W(i%2?L"Trigger":L"Variable");
            auto child=insert(root,title);
            require(TreeView_GetParent(h,child)==root &&
                    (previous?TreeView_GetNextSibling(h,previous):TreeView_GetChild(h,root))==child,"Wrong sibling");
            previous=child;
            TVITEMW q{};q.hItem=child;q.mask=TVIF_PARAM;q.lParam=i;
            require(TreeView_SetItem(h,&q)!=0,"Set tree param");
            q.lParam=-1;
            require(TreeView_GetItem(h,&q) && q.lParam==i,"Read tree parameter including index zero");
            wchar_t out[80]{};q.mask=TVIF_TEXT;q.pszText=out;q.cchTextMax=80;
            require(TreeView_GetItem(h,&q) && title==out,"Wrong tree label");
        }
        require(tree->param22==512 && tree->linkReads==1024,"Missing known parameter or link reads");
        require(layout ? (tree->captions.queued()>=256 && !tree->local22):
                         (tree->local22==513 && tree->fastLabels->reused==510 && !tree->captions.queued()),
                "Wrong tree caption strategy");
        std::cout<<(layout?"layout22":"trigger22")<<" links="<<tree->linkReads<<" params="<<tree->param22
                 <<" local="<<tree->local22<<" queued="<<tree->captions.queued()<<" hits="<<tree->fastLabels->reused<<'\n';
        require(TreeView_DeleteAllItems(h) && !tree->owns(previous) && !tree->param22 && !tree->local22,
                "Tree generation reset");
    }
}

void proof22(){
    using trial::Sample22;
    Sample22 category("Models");
    category.observe("grid22-start","10142,1");
    category.observe("grid22-workers","8,8");
    category.observe("grid22-cycles","2,17241");
    category.observe("grid22-used","3908,12");
    category.observe("grid22-same","977,47");
    require(!category.applied(true,2),"Overstated use");
    category.observe("grid22-reads","2931,141");
    require(category.applied(true,2) && !category.applied(true,1) && !category.applied(false,2),
            "Wrong pooled proof");
    Sample22 data("Data");
    data.observe("grid16-repeat","0,1097");
    require(!data.applied(true,8),"Geometry alone is not proof of new work");
    data.observe("grid22-selection","60,8");
    require(data.applied(true,8) && !data.used,"Baseline Data must not claim packed pages");
    Sample22 actor("Actors");
    actor.observe("grid16-rect","120,0");
    require(!actor.applied(false,8),"Grid attachment proves no additional work");
    Sample22 layout("UI"),trigger("Triggers");
    for(auto* target:{&layout,&trigger}){
        target->observe("layout22-reads","10,0");
        target->observe("layout19-labels","70,210");
        target->observe("layout18-index","22,2");
    }
    require(!layout.applied(false,2),"Missing caption evidence");
    layout.observe("layout18-captions","37,2");
    layout.observe("layout18-recent","15,0");
    auto real=Sample22("UI");
    real.observe("layout22-reads","75847,0");
    real.observe("layout19-labels","511,11700");
    real.observe("layout18-index","3859,8");
    real.observe("layout18-captions","9685,8");
    real.observe("layout18-recent","5826,0");
    require(real.applied(true,8) && !real.applied(true,4),"Independent UI caches");
    real.observe("layout18-index","1,8");
    require(!real.applied(true,8),"Inconsistent index totals");
    require(layout.applied(false,2) && !trigger.applied(true,2),"Cross-window tree proof");
    trigger.observe("trigger22-reads","17,513");
    trigger.observe("trigger19-labels","510,3");
    require(trigger.applied(false,2),"Local trigger proof");
    for(auto event:{"grid22-mismatch","grid22-fallback","tree22-fallback"}){
        bool failed=false;
        try{category.observe(event,"1,0");}catch(const std::invalid_argument&){failed=true;}
        require(failed,"Missing fallback rejection");
    }
    for(auto conflict:{L"cpu21",L"data-flow19",L"column20",L"data-labels"}){
        bool failed=false;
        try{(void)parse({L"--mode",L"Experimental",L"--enable",L"pack22",conflict});}
        catch(const std::invalid_argument&){failed=true;}
        require(failed,"Conflicting 0.22 policies");
    }
    auto both=parse({L"--mode",L"Experimental",L"--enable",L"pack22",L"tree22"});
    require(both.workers==8 && both.has(L"trigger-tree") && both.has(L"layout-tree") &&
            both.flags().at(L"SC2_V19_POOL")==L"0" && !both.has(L"cpu21"),"Combined opening policy");
    // No thread scheduling assumptions. Publish a result late and ensure it
    // cannot resurrect a changed cell or an old document.
    opening022::Snapshot cache;
    cache.append(1,1,L"Before");
    cache.append(1,1,L"After");
    cache.append(2,1,L"After");
    cache.append(1,2,L"");
    cache.advance(1);
    bool background=false;
    const auto text=cache.lookup(1,1,background);
    require(text==L"After" && cache.lookup(2,1,background).data()==text.data() &&
            cache.lookup(1,2,background).data() && !cache.lookup(1,3,background).data(),"Column offsets");
    const auto epoch=cache.epoch->load();
    cache.clear();
    auto old=cache.pages[0].result=std::make_shared<opening022::Publication>();
    cache.next=1;
    require(!cache.lookup(1,1,background).data() && cache.stats.misses==1,"Pending lookup blocked");
    cache.forget(1,1);
    auto input=std::make_shared<opening022::Stream>();
    input->append(opening022::Snapshot::slot(1,1),L"Stale");
    old->publish(input);
    require(!cache.lookup(1,1,background).data() && cache.epoch->load()!=epoch,"Stale publication");
    cache.clear();
    require(!cache.lookup(1,1,background).data(),"Epoch invalidation");
    std::cout<<"open22 combined policy, evidence isolation, last write, empty strings and cancellation OK\n";
}

// One tiny, separate control experiment. No SC2 process, simulated pauses,
// sleeps, message probes, waits for worker completion or repeated timing loop.
void controlTiming22(){
    constexpr int n=1025,columns=6;
    std::vector<std::array<W,columns>> data(n);
    for(int row=0;row<n;++row){
        for(int col=0;col<columns;++col)
            data[row][col]=L"Ж / Actor / "+std::to_wstring(col)+L" / "+std::to_wstring(col<3?row:row/8);
    }
    for(int mode=0;mode<3;++mode){
        Fixture fixture;
        auto h=fixture.child(WC_LISTVIEWW,1025,LVS_REPORT);
        LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=96;
        for(int i=0;i<columns;++i)require(ListView_InsertColumn(h,i,&col)==i,"Timing column");
        if(mode){
            auto flags=parse({L"--mode",L"Experimental",L"--workers",L"2",L"--enable",mode==1?L"open22":L"pack22"}).flags();
            for(auto& [key,v]:flags)SetEnvironmentVariableW(key.c_str(),v.c_str());
            require(grid16::attach(h,true),"Timing grid attachment");
        }
        auto start=Clock::now();
        SendMessageW(h,WM_SETREDRAW,FALSE,0);
        ListView_SetItemCount(h,6720);
        for(int i=0;i<n;++i){
            LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i;
            require(ListView_InsertItem(h,&row)==i,"Timing insert");
        }
        auto fill=[&]{
            for(int i=0;i<n;++i){
                for(int c=0;c<columns;++c){
                    LVITEMW q{};q.iItem=i;q.iSubItem=c;q.mask=LVIF_TEXT;q.pszText=data[i][c].data();
                    require(ListView_SetItem(h,&q)!=0,"Timing fill");
                }
            }
        };
        fill();
        auto first=Clock::now();
        fill();
        auto second=Clock::now();
        for(int c=0;c<columns;++c){
            for(int i=0;i<n;++i){
                wchar_t out[64]{};
                LVITEMW q{};q.iItem=i;q.iSubItem=c;q.mask=LVIF_TEXT;q.pszText=out;q.cchTextMax=64;
                require(ListView_GetItem(h,&q) && q.pszText==out && out==data[i][c],"Timing readback");
            }
        }
        auto read=Clock::now();
        SendMessageW(h,WM_SETREDRAW,TRUE,0);
        auto end=Clock::now();
        // Inspect every value through an uncached control message.
        for(int i=0;i<n;++i)for(int c=0;c<columns;++c){
            wchar_t out[64]{};
            ListView_GetItemText(h,i,c,out,64);
            require(out==data[i][c],"Timing final grid");
        }
        auto us=[](auto a,auto b){return std::chrono::duration_cast<std::chrono::microseconds>(b-a).count();};
        std::cout<<"grid_us,"<<(mode==0?"native":mode==1?"open22":"pack22")<<','<<us(start,first)
                 <<','<<us(first,second)<<','<<us(second,read)<<','<<us(start,end)<<'\n';
    }
}
