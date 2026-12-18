// Included from the private control harness inside lab.
static std::wstring propertyText(int i) {
    return L"Параметр "+std::to_wstring(i)+L" / ScoreValue / Mod "+std::to_wstring(i%17);
}

static int CALLBACK byParam(LPARAM left,LPARAM right,LPARAM direction){
    return static_cast<int>(direction)*(left<right?-1:left>right?1:0);
}
static void widthsTrial(const char* scenario,int n,int width,int round,bool native) {
    const bool multiple=!strcmp(scenario,"tables");
    const bool dense=!strcmp(scenario,"properties");
    const bool frequent=!strcmp(scenario,"repeated");
    assert(multiple || dense || frequent);
    SetWindowTextW(root,L"Data - [Offline.SC2Map]");
    const int num=multiple?5:1;
    const int cells=(std::min)(128,n);
    auto reference=control(WC_LISTVIEW,5555,LVS_REPORT|WS_VISIBLE);
    std::vector<std::wstring> values;
    std::vector<int> expected;
    for(int i=0;i<width;++i) {
        values.push_back(propertyText(i));
        expected.push_back(ListView_GetStringWidth(reference,values.back().c_str()));
        assert(expected.back()>0);
    }
    const std::wstring pending=L"Несохранённое значение #42";
    HWND grid[5]{};
    std::shared_ptr<catalog::WidthCache> states[5];
    for(int g=0;g<num;++g) {
        grid[g]=control(WC_LISTVIEW,2022+g,LVS_REPORT|WS_VISIBLE);
        if(!withObserver && !native) catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grid[g]});
        LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=183;
        for(int col=0;col<2;++col) assert(ListView_InsertColumn(grid[g],col,&column)==col);
        for(int j=0;j<cells;++j) {
            LVITEMW row{};row.iItem=j;row.mask=LVIF_PARAM|LVIF_TEXT;row.lParam=j+1;
            row.pszText=values[j%width].data();
            assert(ListView_InsertItem(grid[g],&row)==j);
        }
        ListView_SetItemText(grid[g],3,1,const_cast<LPWSTR>(pending.c_str()));
        ListView_SetItemState(grid[g],3,LVIS_FOCUSED|LVIS_SELECTED,LVIS_FOCUSED|LVIS_SELECTED);
        if(!native) {
            DWORD_PTR p=0;
            assert(GetWindowSubclass(grid[g],catalog::widthsProc,5,&p));
            states[g]=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(p);
        }
    }
    Measure m{n,width,round,scenario};
    size_t hits=0,misses=0;
    auto end=[&](const char* op,int sequence=-1){
        size_t currentHits=0,currentMisses=0;
        for(auto& cache:states) if(cache){
            currentHits+=cache->hits;
            currentMisses+=cache->misses;
        }
        m.hits=currentHits-hits;m.misses=currentMisses-misses;
        hits=currentHits;misses=currentMisses;
        m.end(op,sequence);
    };
    auto measure=[&](int first,int count,int offset){
        for(int i=first;i<first+count;++i) {
            int g=(i+offset)%num;
            int k=(frequent ? i/12 : i)%width;
            int observed=ListView_GetStringWidth(grid[g],values[k].c_str());
            assert(observed==expected[k]);
            m.fingerprint=m.fingerprint*131+unsigned(observed);
        }
    };
    auto check=[&]{
        for(int g=0;g<num;++g) {
            int sel=ListView_GetNextItem(grid[g],-1,LVNI_SELECTED);
            assert(sel>=0 && ListView_GetNextItem(grid[g],-1,LVNI_FOCUSED)==sel);
            LVITEMW item{};item.mask=LVIF_PARAM;item.iItem=sel;
            assert(ListView_GetItem(grid[g],&item) && item.lParam==4);
            wchar_t text[128]{};
            ListView_GetItemText(grid[g],sel,1,text,128);
            assert(pending==text);
        }
    };
    m.begin();measure(0,n,0);end("cold");
    m.begin();measure(0,n,0);end("sameObject");
    m.begin();measure(0,n,1);end("switchObject");
    m.begin();measure(0,n,0);end("returnObject");
    for(int step=0;step<110;++step) {
        m.begin();
        int g=step%num;
        ListView_SetItemText(grid[g],6,0,values[(step*17+2)%width].data());
        measure(step*11,64,g);
        end("singleEdit",step);
    }
    check();
    m.begin();
    for(int i=0;i<cells;++i) {
        for(int g=0;g<num;++g) ListView_SetItemText(grid[g],i,0,values[(i*13)%width].data());
    }
    measure(0,n,0);end("bulkEdit");
    check();
    m.begin();
    for(int g=0;g<num;++g) assert(ListView_SortItems(grid[g],byParam,-1));
    measure(0,n,0);end("sortAndMeasure");
    check();
    m.begin();
    for(int g=0;g<num;++g) SendMessageW(grid[g],WM_THEMECHANGED,0,0);
    measure(0,n,0);end("theme");
    check();
    for(int g=0;g<num;++g) {
        states[g].reset();
        assert(DestroyWindow(grid[g]));
    }
    assert(DestroyWindow(reference));
    m.begin();m.end("destroyed");
}

struct Life {
    HWND h;
    int created=0,deleted=0,all=0;
    std::vector<unsigned char> seen;
    explicit Life(HWND which,int count):h(which),seen(count,0){}
};
static LRESULT CALLBACK listEvents(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto& life=*reinterpret_cast<Life*>(data);
    if(msg==WM_NOTIFY && lp) {
        auto* n=reinterpret_cast<NMLISTVIEW*>(lp);
        if(n->hdr.hwndFrom==life.h) {
            if(n->hdr.code==LVN_DELETEITEM) {
                assert(n->lParam>0 && static_cast<size_t>(n->lParam)<=life.seen.size());
                assert(!life.seen[n->lParam-1]++);
                ++life.deleted;
            }
            if(n->hdr.code==LVN_INSERTITEM) ++life.created;
            if(n->hdr.code==LVN_DELETEALLITEMS) {++life.all;return FALSE;}
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static bool listCase(const char* s) {
    return !strcmp(s,"suffix") || !strcmp(s,"every") || !strcmp(s,"front") ||
           !strcmp(s,"random") || !strcmp(s,"allRows") || !strcmp(s,"middle");
}
static void tableTrial(const char* scenario,int n,int width,int round,bool native) {
    assert(width>=0 && width<n);
    SetWindowTextW(root,L"Cutscenes - [Offline.SC2Map]");
    auto edit=control(L"EDIT",40);
    auto button=control(L"BUTTON",38);
    auto tree=control(WC_TREEVIEW,25);
    auto h=control(WC_LISTVIEW,26,LVS_REPORT);
    LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=180;
    for(int col=0;col<2;++col) assert(ListView_InsertColumn(h,col,&column)==col);
    if(!withObserver && !native) catalog::observe({0,0,LVM_SETITEMCOUNT,h});
    Life life(h,n);
    assert(SetWindowSubclass(root,listEvents,44,reinterpret_cast<DWORD_PTR>(&life)));
    std::vector<int> expected(n),remove;
    std::iota(expected.begin(),expected.end(),0);
    std::mt19937 gen(412641+round);
    if(!strcmp(scenario,"every")) {
        assert(width>=2);
        for(int i=n-1;i>=0;--i) if(i%width) remove.push_back(i);
        expected.clear();
        for(int i=0;i<n;i+=width) expected.push_back(i);
    } else if(!strcmp(scenario,"suffix")) {
        for(int i=n-1;i>=width;--i) remove.push_back(i);
        expected.resize(width);
    } else if(strcmp(scenario,"allRows")) {
        for(int i=0;i<width;++i) {
            int k=0;
            if(!strcmp(scenario,"random")) k=static_cast<int>(gen()%expected.size());
            if(!strcmp(scenario,"middle")) k=static_cast<int>(expected.size()/2);
            remove.push_back(k);
            expected.erase(expected.begin()+k);
        }
    }
    assert(!expected.empty());
    const int keep=static_cast<int>(expected.size());
    const int mark=keep/2;
    std::vector<std::wstring> values;
    values.reserve(2*n);
    for(int i=0;i<n;++i) {
        values.push_back(L"Объект / "+std::to_wstring(i%17));
        values.push_back(L"Assets\\Models\\Пример\\"+std::to_wstring(i)+L"\\Version.m3");
    }
    Measure m{n,width,round,scenario};
    m.begin();
    ListView_SetItemCount(h,n);
    for(int i=0;i<n;++i) {
        LVITEMW item{};item.mask=LVIF_PARAM;item.iItem=i;item.lParam=i+1;
        assert(ListView_InsertItem(h,&item)==i);
        for(int col=0;col<2;++col) {
            item.iSubItem=col;item.mask=LVIF_TEXT;item.pszText=values[2*i+col].data();
            assert(ListView_SetItem(h,&item));
        }
    }
    ListView_SetSelectionMark(h,expected[mark]);
    m.end("fill");
    auto table=reinterpret_cast<catalog::Table*>(GetPropW(h,L"SC2AccelCatalogTable"));
    assert(native || (table && table->pending && table->rows.size()==static_cast<size_t>(n)));
    assert(ListView_GetItemCount(h)==n);
    m.begin();
    for(auto k:remove) assert(ListView_DeleteItem(h,k));
    m.end("filter");
    assert(native || (table->pending && !life.created));
    assert(life.deleted==n-keep && ListView_GetItemCount(h)==keep);
    assert(ListView_GetSelectionMark(h)==mark);
    auto verify=[&](int i) {
        LVITEMW item{};item.mask=LVIF_PARAM;item.iItem=i;
        assert(ListView_GetItem(h,&item) && item.lParam==expected[i]+1);
        m.fingerprint=m.fingerprint*131+item.lParam;
        for(int col=0;col<2;++col){
            wchar_t text[160]{};
            item.mask=LVIF_TEXT;item.iSubItem=col;item.cchTextMax=160;item.pszText=text;
            assert(ListView_GetItem(h,&item) && values[2*expected[i]+col]==text);
        }
    };
    for(int i:{0,mark,keep-1}) verify(i);
    m.begin();
    ShowWindow(h,SW_SHOWNA);
    m.end("show");
    assert(native || (!table->pending && life.created==keep && !table->rows.size()));
    assert(ListView_GetItemCount(h)==keep && ListView_GetSelectionMark(h)==mark);
    m.begin();
    for(int i=0;i<(std::min)(keep,24);++i) verify(i);
    m.end("firstPage");
    m.begin();
    for(int i=0;i<keep;++i) verify(i);
    m.end("validateAll");
    ListView_SetItemState(h,mark,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    assert(ListView_EnsureVisible(h,mark,FALSE));
    assert(ListView_GetNextItem(h,-1,LVNI_FOCUSED)==mark && ListView_GetNextItem(h,-1,LVNI_SELECTED)==mark);
    int top=ListView_GetTopIndex(h);
    assert(top<=mark && mark<top+ListView_GetCountPerPage(h)+1);
    m.begin();
    assert(ListView_DeleteAllItems(h));
    m.end("cleanup");
    assert(life.deleted==n && life.all>0);
    for(auto count:life.seen) assert(count==1);
    assert(DestroyWindow(h));
    assert(RemoveWindowSubclass(root,listEvents,44));
    assert(DestroyWindow(tree) && DestroyWindow(button) && DestroyWindow(edit));
    m.begin();m.end("destroyed");
}

// Replacement policies are measured only on a list populated by this
// harness. Do not silently rewrite an editor-owned table or proxy its values.
static void filterTrial(const char* scenario,int n,int width,int round) {
    auto h=control(WC_LISTVIEW,5555,LVS_REPORT|WS_VISIBLE);
    auto field=control(L"EDIT",5959,WS_VISIBLE);
    assert(SetWindowTextW(field,L"Несохранённое значение"));
    LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=235;
    assert(ListView_InsertColumn(h,0,&column)==0);
    wchar_t choice[8]{};
    GetEnvironmentVariableW(L"SC2_ACCEL_TEST_FILTER",choice,8);
    int mode=_wtoi(choice);
    assert(mode>=0 && mode<=3);
    std::vector<std::wstring> values;
    for(int i=0;i<n;++i) values.push_back(L"Объект / "+std::to_wstring(i));
    std::vector<std::vector<int>> views;
    for(auto pattern:{L"",L"1",L"12",L"123",L"12",L"1",L"",L"0",L"01",L"не найдено",L"0",L""}) {
        auto& next=views.emplace_back();
        for(int i=0;i<n && static_cast<int>(next.size())<width;++i)
            if(values[i].find(pattern)!=std::wstring::npos) next.push_back(i);
    }
    Measure m{n,width,round,scenario};
    auto put=[&](int i,int key,bool append) {
        LVITEMW row{};row.iItem=i;row.lParam=key+1;
        row.pszText=values[key].data();row.mask=LVIF_TEXT|LVIF_PARAM;
        if(append) assert(ListView_InsertItem(h,&row)==i);
        else assert(ListView_SetItem(h,&row));
    };
    auto keyAt=[&](int i) {
        if(i<0 || i>=ListView_GetItemCount(h)) return -1;
        LVITEMW item{};item.mask=LVIF_PARAM;item.iItem=i;
        assert(ListView_GetItem(h,&item));
        return static_cast<int>(item.lParam)-1;
    };
    std::vector<int> before;
    for(int step=0;step<120;++step) {
        const auto& next=views[(step+round)%views.size()];
        if(!before.empty()) {
            int row=static_cast<int>(before.size()/2);
            ListView_SetItemState(h,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
            ListView_SetItemState(h,row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
            assert(ListView_EnsureVisible(h,row,FALSE));
        }
        m.begin();
        int old=keyAt(ListView_GetNextItem(h,-1,LVNI_SELECTED));
        int anchor=keyAt(ListView_GetTopIndex(h));
        if(mode==0 || (mode==3 && next.size()<before.size())) {
            assert(ListView_DeleteAllItems(h));
            for(int i=0;i<static_cast<int>(next.size());++i) put(i,next[i],true);
        } else if(mode==1 || mode==3) {
            size_t prefix=0;
            while(prefix<before.size() && prefix<next.size() && before[prefix]==next[prefix]) ++prefix;
            size_t suffix=0;
            while(suffix+prefix<before.size() && suffix+prefix<next.size() &&
                  before[before.size()-1-suffix]==next[next.size()-1-suffix]) ++suffix;
            size_t common=(std::min)(before.size(),next.size())-suffix;
            for(size_t i=before.size()-suffix;i>common;--i) assert(ListView_DeleteItem(h,static_cast<int>(i-1)));
            for(size_t i=prefix;i<common;++i)
                if(before[i]!=next[i]) put(static_cast<int>(i),next[i],false);
            for(size_t i=common;i<next.size()-suffix;++i) put(static_cast<int>(i),next[i],true);
        } else {
            for(int i=static_cast<int>(before.size())-1;i>=0;--i) {
                if(!std::binary_search(next.begin(),next.end(),before[i])) assert(ListView_DeleteItem(h,i));
            }
            for(int i=0;i<static_cast<int>(next.size());++i)
                if(!std::binary_search(before.begin(),before.end(),next[i])) put(i,next[i],true);
        }
        auto position=[&](int value){
            auto found=std::lower_bound(next.begin(),next.end(),value);
            return found!=next.end() && *found==value ? static_cast<int>(found-next.begin()) : -1;
        };
        int selected=position(old),top=position(anchor);
        ListView_SetItemState(h,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
        if(selected>=0) ListView_SetItemState(h,selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        int target=selected>=0?selected:top;
        if(target>=0) assert(ListView_EnsureVisible(h,target,FALSE));
        m.end(before.size()>next.size()?"narrow":before.size()<next.size()?"broaden":"unchanged",step);
        assert(ListView_GetItemCount(h)==static_cast<int>(next.size()));
        assert(ListView_GetNextItem(h,-1,LVNI_SELECTED)==selected);
        assert(ListView_GetNextItem(h,-1,LVNI_FOCUSED)==selected);
        if(target>=0){
            int first=ListView_GetTopIndex(h);
            assert(first<=target && target<first+ListView_GetCountPerPage(h)+1);
        }
        wchar_t text[200]{};
        assert(GetWindowTextW(field,text,200)>0 && !wcscmp(text,L"Несохранённое значение"));
        for(int i=0;i<static_cast<int>(next.size());++i) {
            assert(keyAt(i)==next[i]);
            ListView_GetItemText(h,i,0,text,200);
            assert(values[next[i]]==text);
            m.fingerprint=m.fingerprint*131+next[i]+1;
        }
        before=next;
    }
    assert(DestroyWindow(h) && DestroyWindow(field));
    m.begin();m.end("destroyed");
}

// Private tree views only. No terrain rendering and no game assets.
static void paletteTrial(const char* scenario,int n,int width,int round,bool native) {
    assert(width>=4 && width<=4096 && n%width==0 && n/width>=4);
    SetWindowTextW(root,L"Terrain - [Offline.SC2Map]");
    const int groups=n/width;
    auto assets=control(WC_TREEVIEW,25);
    auto h=control(WC_TREEVIEW,(round%2)?1642:1442,TVS_HASBUTTONS);
    if(!withObserver && !native) catalog::observe({0,0,TVM_INSERTITEMW,h});
    std::vector<std::wstring> values;
    values.reserve(n);
    for(int i=0;i<n;++i) values.push_back(label(i));
    std::vector<HTREEITEM> nodes(groups),leaves(n);
    Measure m{n,width,round,scenario};
    auto fill=[&](int source) {
        for(int i=0;i<groups;++i) {
            nodes[i]=insert(h,TVI_ROOT,values[i+source]);
            for(int j=0;j<width;++j) {
                int k=i*width+j;
                leaves[k]=insert(h,nodes[i],values[(k+source)%n]);
                TVITEMW update{};
                update.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
                update.hItem=leaves[k];
                update.iImage=k%13;
                update.iSelectedImage=k%7;
                assert(TreeView_SetItem(h,&update));
            }
        }
        assert(TreeView_GetCount(h)==static_cast<unsigned>(n+groups));
    };
    auto verify=[&](int k,int source) {
        TVITEMW item{};
        item.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
        item.hItem=leaves[k];
        assert(TreeView_GetItem(h,&item) && item.iImage==k%13 && item.iSelectedImage==k%7);
        assert(TreeView_GetParent(h,leaves[k])==nodes[k/width]);
        assert(getText(h,leaves[k])==values[(k+source)%n]);
        assert(getText(h,nodes[k/width])==values[k/width+source]);
        m.fingerprint=m.fingerprint*131+k+source;
    };
    auto choose=[&](int group,int source) {
        auto key=group*width+width/2;
        assert(TreeView_Expand(h,nodes[group],TVE_EXPAND));
        assert(TreeView_SelectItem(h,leaves[key]));
        assert(TreeView_GetSelection(h)==leaves[key]);
        verify(key,source);
    };
    m.begin();
    fill(0);
    assert(TreeView_Expand(h,nodes[0],TVE_EXPAND));
    m.end("hiddenFill");
    DWORD_PTR p=0;
#ifdef SC2_V10_TRIAL
    if(!native && catalog::experiment(catalog::NativePalette)) {
        assert(GetPropW(h,L"SC2AccelIgnore") && !GetWindowSubclass(h,catalog::treeProc,1,&p));
        native=true;
    }
#endif
    assert(native || GetWindowSubclass(h,catalog::treeProc,1,&p));
    auto tree=reinterpret_cast<catalog::Tree*>(p);
    assert(native || (tree && tree->hidden && (tree->defer!=tree->pending.empty())));
    assert(TreeView_GetRoot(h)==nodes[0]);
    for(int i=0;i<groups;++i) {
        assert(TreeView_GetChild(h,nodes[i])==leaves[i*width]);
        if(i+1<groups) assert(TreeView_GetNextSibling(h,nodes[i])==nodes[i+1]);
        assert(TreeView_GetPrevSibling(h,leaves[(i+1)*width-1])==leaves[(i+1)*width-2]);
    }
    auto join=[&] {
        if(tree) {
            tree->finishRelease(true);
            assert(tree->pending.empty() && tree->pendingChildren.empty());
        }
        assert(!TreeView_GetCount(h));
    };
    m.begin();
    ShowWindow(h,SW_SHOWNA);
    verify(0,0);verify(width-1,0);
    m.end("reveal");
    assert(native || !tree->hidden);
    m.begin();
    choose(groups/2,0);
    m.end("openGroup");
    int key=(groups/2)*width+width/2;
    m.begin();
    ShowWindow(h,SW_HIDE);
    ShowWindow(h,SW_SHOWNA);
    assert(TreeView_GetSelection(h)==leaves[key]);
    verify(key,0);
    m.end("return");
    m.begin();
    assert(TreeView_DeleteAllItems(h));
    m.end("removeSet");
    m.begin();
    join();
    m.end("joined");
    m.begin();
    fill(1);
    m.end("replace");
    m.begin();
    choose(groups-1,1);
    verify(n-1,1);
    m.end("reopen");
    // Make sure old captions did not survive recycled handles.
    for(int i=0;i<groups;i+=(std::max)(groups/20,1)) verify(i*width,1);
    m.begin();
    assert(TreeView_DeleteAllItems(h));
    join();
    m.end("release");
    assert(DestroyWindow(h) && DestroyWindow(assets));
#ifdef SC2_V10_TRIAL
    if(withObserver && catalog::experiment(catalog::RememberPalette)) assert(!catalog::ignoredPalette);
#endif
    m.begin();m.end("destroyed");
}
