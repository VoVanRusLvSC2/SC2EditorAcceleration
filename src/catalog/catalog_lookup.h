static constexpr wchar_t candidatePathProperty[]=L"SC2AccelCandidatePathV11";
struct PathLabel {
    std::wstring scratch;
    wchar_t buffer[512]{};
    const wchar_t* start=nullptr;
    size_t units=0;
    bool inlineRead=false;
    bool read(HWND h,HTREEITEM item) {
        if(!inlineRead && !experiment(InlineCompare)) {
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
    if(!tree.paths) {
        tree.paths=std::make_shared<PathIndex>();
        if(GetPropW(tree.h,candidatePathProperty)) tree.paths->configure(tree.observedRows);
    }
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
        scratch.inlineRead=cache->inlineRead;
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
            if(visited>cache->visitLimit) return nullptr;
            const size_t key=PathIndex::key(part,length);
            if(cache->order && !experiment(CaptureNames)) group->prepare();
            if(cache->buckets && !experiment(CaptureNames)) group->partition();
            auto firstName=group->names.begin();
            auto lastName=group->names.end();
            if(group->offsets) {
                const auto bucket=key&255;
                lastName=firstName+group->offsets[bucket+1];
                firstName+=group->offsets[bucket];
            }
            if(group->ordered)
                firstName=std::lower_bound(firstName,lastName,key,[](const auto& a,size_t b){return a.key<b;});
            for(auto it=firstName;it!=lastName;++it) {
                const auto& entry=*it;
                if(group->ordered && entry.key!=key) break;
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
            group->dirty=false;
        } else {
            auto child=parent==TVI_ROOT?TreeView_GetRoot(h):TreeView_GetChild(h,parent);
            std::vector<PathIndex::Entry> names;
            for(auto item=child;item;item=TreeView_GetNextSibling(h,item)) {
                if(++visited>cache->visitLimit || cache->epoch!=epoch) return nullptr;
                if(!scratch.read(h,item) || cache->epoch!=epoch) return nullptr;
                if(scratch.equal(part,length)) {
                    if(match) return nullptr;
                    match=item;
                }
                if(cacheGroup && names.size()<=cache->groupSize) {
                    if(names.size()==1024 && cache->inlineLarge) scratch.inlineRead=true;
                    // Only the first proven broad group can use the size hint.
                    // It never determines how many items will actually be read.
                    if(names.size()==4096 && cache->reserveHint) {
                        auto capacity=cache->reserveHint;
                        cache->reserveHint=0;
                        if(capacity>names.capacity()) names.reserve(capacity);
                    }
                    names.push_back({item,scratch.key()});
                }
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
static constexpr ULONG_PTR candidatePathTag=0x53435042;
static HTREEITEM checkedPath(Tree& tree,const COPYDATASTRUCT& request,bool requireSelection) {
    if(!tree.fixedLabels || !tree.navigation || writingTree || !request.lpData ||
       request.cbData<4 || request.cbData>4096 || request.cbData%sizeof(wchar_t)) return nullptr;
    auto first=static_cast<const wchar_t*>(request.lpData);
    auto end=first+request.cbData/sizeof(wchar_t);
    if(end[-1]) return nullptr;
    if(!tree.readEpoch) tree.readEpoch=std::make_shared<unsigned long long>(0);
    const auto stamp=tree.readEpoch;
    const auto epoch=*stamp;
    const HWND h=tree.h;
    const auto selected=requireSelection?TreeView_GetSelection(h):nullptr;
    if((requireSelection && !selected) || epoch!=*stamp) return nullptr;
    // Preflight and readback use the same bounded lookup and live ancestor checks.
    // The requester never provides a handle or changes selection through this query.
    const auto candidate=indexedPath(tree,request);
    if(!candidate || epoch!=*stamp || (requireSelection && candidate!=selected)) return nullptr;
    HTREEITEM node=candidate;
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
    if(node || (requireSelection && TreeView_GetSelection(h)!=selected) || *stamp!=epoch) return nullptr;
    return candidate;
}
static HTREEITEM selectedPath(Tree& tree,const COPYDATASTRUCT& request) {
    return checkedPath(tree,request,true);
}
