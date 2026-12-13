struct PathLabel {
    std::wstring scratch;
    wchar_t buffer[512]{};
    const wchar_t* start=nullptr;
    size_t units=0;
    bool read(HWND h,HTREEITEM item) {
        if(!experiment(InlineCompare)) {
            if(!catalogLabel(h,item,scratch)) return false;
            start=scratch.c_str();
            units=scratch.size();
            return true;
        }
        buffer[0]=0;
        buffer[_countof(buffer)-1]=0;
        TVITEMW request{};
        request.mask=TVIF_TEXT;
        request.hItem=item;
        request.pszText=buffer;
        request.cchTextMax=_countof(buffer);
        if(!TreeView_GetItem(h,&request) || request.pszText!=buffer) return false;
        units=wcsnlen_s(buffer,_countof(buffer));
        if(units>=_countof(buffer)-1) return false;
        start=buffer;
        while(units && labelSpace(*start)) {++start;--units;}
        while(units && labelSpace(start[units-1])) --units;
        return true;
    }
    bool equal(const wchar_t* part,size_t length) const {
        return units==length && !wmemcmp(start,part,length);
    }
    size_t key() const {return PathIndex::key(start,units);}
};

// Called only for a tree observed empty before its first item, with literal
// labels and no in-place editor. No selection, modification or cross-thread read.
static HTREEITEM indexedPath(Tree& tree,const COPYDATASTRUCT& request) {
    if(!request.lpData || request.cbData<4 || request.cbData>4096 ||
        request.cbData%sizeof(wchar_t) || writingTree) return nullptr;
    auto first=static_cast<const wchar_t*>(request.lpData);
    size_t units=request.cbData/sizeof(wchar_t);
    auto end=first+units;
    if(end[-1]) return nullptr;
    if(!tree.paths) tree.paths=std::make_shared<PathIndex>();
    auto cache=tree.paths;
    // A native read can send nested messages and destroy the control.
    // Hold only the index during sends, never touch Tree afterwards.
    const auto epoch=cache->epoch;
    const auto captured=tree.captured;
    TreeMutation lookupGuard(true);
    if(experiment(RecentPaths)) {
        auto recent=cache->previous(first,units);
        if(recent) return recent;
    }
    auto part=first;
    size_t depth=0,visited=0;
    HTREEITEM match=nullptr;
    auto h=tree.h;
    PathLabel scratch;
    while(part<end) {
        size_t length=wcsnlen_s(part,end-part);
        if(!length || length>510 || ++depth>48) return nullptr;
        auto parent=match?match:TVI_ROOT;
        match=nullptr;
        const bool cacheGroup=depth==1?experiment(RootNames):experiment(BranchNames);
        const auto* group=cacheGroup?cache->find(parent):nullptr;
        if(experiment(CaptureNames) && cacheGroup && !group && captured)
            group=captured->find(parent);
        if(group) {
            visited+=group->names.size();
            if(visited>32768) return nullptr;
            const size_t key=PathIndex::key(part,length);
            for(const auto& entry:group->names) {
                if(entry.key!=key && (!(experiment(PatchLabel)||experiment(CaptureNames)) || entry.key)) continue;
                // Hash collisions always fall back to a real text comparison.
                if(!scratch.read(h,entry.item) || cache->epoch!=epoch) return nullptr;
                if((experiment(PatchLabel)||experiment(CaptureNames)) && !entry.key)
                    entry.key=scratch.key();
                if(scratch.equal(part,length)) {
                    if(match) return nullptr;
                    match=entry.item;
                }
            }
        } else {
            auto child=parent==TVI_ROOT?TreeView_GetRoot(h):TreeView_GetChild(h,parent);
            std::vector<PathIndex::Entry> names;
            for(auto item=child;item;item=TreeView_GetNextSibling(h,item)) {
                if(++visited>32768 || cache->epoch!=epoch) return nullptr;
                if(!scratch.read(h,item) || cache->epoch!=epoch) return nullptr;
                if(scratch.equal(part,length)) {
                    if(match) return nullptr;
                    match=item;
                }
                if(cacheGroup && names.size()<=4096)
                    names.push_back({item,scratch.key()});
            }
            if(cache->epoch!=epoch) return nullptr;
            if(cacheGroup) cache->add(parent,names);
        }
        if(!match) return nullptr;
        part+=length+1;
    }
    if(experiment(RecentPaths)) cache->remember(first,units,match);
    return match;
}

// Read back the selection and every current ancestor directly from the
// native control. No HTREEITEM or address is accepted from another process.
// Only available for observed non-editable trees with literal labels.
static constexpr ULONG_PTR verifyPathTag=0x53435041;
static constexpr wchar_t verifyPathProperty[]=L"SC2AccelSelectedPathV10";
static HTREEITEM selectedPath(Tree& tree,const COPYDATASTRUCT& request) {
    if(!tree.fixedLabels || !tree.navigation || writingTree || !request.lpData ||
       request.cbData<4 || request.cbData>4096 || request.cbData%sizeof(wchar_t)) return nullptr;
    auto first=static_cast<const wchar_t*>(request.lpData);
    auto end=first+request.cbData/sizeof(wchar_t);
    if(end[-1]) return nullptr;
    if(!tree.readEpoch) tree.readEpoch=std::make_shared<unsigned long long>(0);
    const auto stamp=tree.readEpoch;
    const auto epoch=*stamp;
    const HWND h=tree.h;
    const auto selected=TreeView_GetSelection(h);
    if(!selected || epoch!=*stamp) return nullptr;
    // A rename/sort/delete during the editor's selection notification must
    // also pass an unambiguous resolution in the current revision.
    if(indexedPath(tree,request)!=selected || epoch!=*stamp) return nullptr;
    HTREEITEM node=selected;
    std::wstring name;
    unsigned depth=0;
    while(end!=first) {
        const auto stop=end-1;
        auto start=stop;
        while(start!=first && start[-1]) --start;
        if(!node || start==stop || stop-start>510 || ++depth>48) return nullptr;
        if(!catalogLabel(h,node,name) || *stamp!=epoch ||
           name.size()!=size_t(stop-start) || wmemcmp(start,name.data(),name.size())) return nullptr;
        node=TreeView_GetParent(h,node);
        if(epoch!=*stamp) return nullptr;
        end=start;
    }
    if(node || TreeView_GetSelection(h)!=selected || *stamp!=epoch) return nullptr;
    return selected;
}
