#pragma once
// UI thread only. A logical id lives for one generation. Native item handles
// are never carried to the next generation or written to the index.
struct Scene15 {
    struct Slot {
        HTREEITEM actual=nullptr;
        int image=0,selected=0;
        bool icons=false;
        bool open=false;
#ifdef SC2_V18
        std::uint16_t integral=0; // zero means use the native default
        unsigned previous=0;
#endif
    };
#ifdef SC2_V18
    static_assert(sizeof(Slot)==24,"x64 predecessor must fit existing padding");
#endif
    HWND h;
    std::shared_ptr<assets14::Live> model;
    std::vector<Slot> slots;
    std::unordered_map<HTREEITEM,HTREEITEM> back;
    size_t base=0x15000000001ULL;
    bool flat=false,clearing=false;
#ifdef SC2_V17
    bool archive=false;
    unsigned module=0;
    bool recycle=accel17::option(L"SC2_V17_SCENE_REUSE");
    assets14::Rows recycled;
    unsigned moved=0,renamed=0;
#endif
#ifdef SC2_V18
    opening018::Captions captions;
#ifdef SC2_V19
    std::unique_ptr<opening019::FillLabels19> fastLabels;
    unsigned linkReads=0;
#ifdef SC2_V22
#ifdef SC2_V23
    bool fast23=accel17::option(L"SC2_V23_FAST");
    unsigned text23=0;
    bool literal23(TVITEMW& item)noexcept{
        if(!fast23 || !tree22 || !fastLabels || reported || internal || flat || clearing ||
           !model->valid || item.mask!=TVIF_TEXT || !owns(item.hItem) || !validText(item.pszText))return false;
        const auto i=index(item.hItem);
        if(slots[i].actual || !fastLabels->readVirtual(model->rows[i].text,item.pszText,item.cchTextMax))return false;
        ++text23;
        return true;
    }
#endif
    bool tree22=false;
    unsigned param22=0,local22=0;
    // 0x1F39970 asks for TVIF_PARAM only. This read has no owner callback
    // and may borrow the current scene, even after the early observer detaches.
    bool parameter22(TVITEMW& item)noexcept{
        if(!tree22 || reported || internal || flat || clearing || !model->valid ||
           item.mask!=TVIF_PARAM || !owns(item.hItem))return false;
        const auto i=index(item.hItem);
        const auto& link=model->links[i];
        if(!link.known)return false;
        item.lParam=link.param;
        ++param22;
        return true;
    }
#endif
#endif
    opening018::CaptionPages pages;
    bool usePages=false;
    unsigned stagePages=0;
    void stageCaptions(accel17::Pool* pool){
        if(!pool)return;
        pages.prepare(pool,stagePages);
        stagePages=0;
    }
    unsigned pageLabels=0,packedLabels=0;
    accel17::Pool* lanes=nullptr;
    bool awaiting=false;
    bool levelSort=false,compact=false;
    unsigned sortedLevels=0;
    bool deferHeight=false,logicalPrevious=false;
    unsigned heightWrites=0,hiddenHeights=0,previousLookups=0,previousHits=0;
    opening018::Phase phase;
    void beginModule(){
        deferHeight=module==2 && accel17::option(L"SC2_V18_TRIGGER_HEIGHT");
        logicalPrevious=accel17::option(L"SC2_V18_TREE_PREV");
        levelSort=accel17::option(L"SC2_V18_TREE_LEVEL");
        compact=accel17::option(L"SC2_V18_TREE_COMPACT");
        usePages=accel17::option(L"SC2_V18_TREE_PAGES");
#ifdef SC2_V19
#ifdef SC2_V22
        tree22=accel17::option(L"SC2_V22_TREE");
        const bool pooledLayout=tree22 && module==1;
        if(tree22 || accel17::option(L"SC2_V19_TREE_FLOW"))
#else
        if(accel17::option(L"SC2_V19_TREE_FLOW"))
#endif
            fastLabels.reset(new(std::nothrow) opening019::FillLabels19);
        if(fastLabels)captions.earlyPages();
#endif
#ifdef SC2_V22
        if(pooledLayout || accel17::option(L"SC2_V18_CAPTIONS")){
            captions.streaming(pooledLayout || accel17::option(L"SC2_V18_OPENING_POOL"));
#else
        if(accel17::option(L"SC2_V18_CAPTIONS")){
            captions.streaming(accel17::option(L"SC2_V18_OPENING_POOL"));
#endif
            lanes=accel17::requestRuntime();
            awaiting=!lanes;
            if(lanes)accel17::samplePressure(*lanes);
        }
        phase.begin(lanes,module);
        if(usePages && accel17::option(L"SC2_V18_TREE_STAGE")){
            stagePages=module==1?172u:34u;
            stageCaptions(accel17::requestRuntime());
        }
        // Hints only. Still accept arbitrary counts and normal dynamic growth.
        if(accel17::option(L"SC2_V18_RESERVE")){
            auto n=module==1?22000u:4300u;
            slots.reserve(n);model->rows.reserve(n);
            if(!compact)skeleton.reserve(n);
            model->links.reserve(n);
            if(!compact){model->depth.reserve(n);model->handles.reserve(n);}
        }
    }
#endif
    assets14::Label caption(unsigned i,unsigned p,std::wstring_view text){
#ifdef SC2_V18
#ifdef SC2_V22
        if(tree22 && module==2 && !reported && fastLabels && usePages){
            try{
                auto label=fastLabels->local(p,text,[&](std::wstring_view value){return pages.make(value);});
                ++local22;++pageLabels;
                return label;
            }catch(...){usePages=false;sessionMark("tree22-fallback",int(module));}
        }
#endif
        if(stagePages && !(i%64))stageCaptions(accel17::available());
        if(awaiting && !(i%64)){
            if(auto pool=accel17::available()){
                lanes=pool;awaiting=false;
                accel17::samplePressure(*pool);
                phase.pool=pool;
            }
        }
        if(lanes || awaiting){
            try{
#ifdef SC2_V19
                if(fastLabels){
                    if(auto hit=fastLabels->intern(captions,lanes,p,text)){
                        ++pageLabels;
                        return hit;
                    }
                    return pages.make(text);
                }
#endif
                if(auto match=captions.find(text))return match;
                if(compact && usePages){
                    if(auto label=captions.pack(lanes,text)){
                        ++pageLabels;++packedLabels;
                        return label;
                    }
                }
                auto label=usePages?pages.make(text):model->label(i,p,text);
                if(usePages)++pageLabels;
                captions.add(lanes,label);
                return label;
            }catch(...){awaiting=false;lanes=nullptr;captions.clear();sessionMark("captions18-fallback",int(module));}
        }
        if(usePages){
            try{
                auto label=pages.make(text);
                ++pageLabels;
                return label;
            }catch(...){usePages=false;sessionMark("pages18-fallback",int(module));}
        }
#endif
        return model->label(i,p,text);
    }
#ifdef SC2_V18
    bool writeVirtual(unsigned i,const wchar_t* text){
        auto& row=model->rows[i];
        auto prior=row.text;
        if(!opening018::virtualText(row,text,[&](std::wstring_view value){
            if(usePages && !lanes && !awaiting){
                auto label=pages.make(value);
                ++pageLabels;
                return label;
            }
            return caption(i,row.parent,value);
        }))return false;
        if(row.text!=prior){model->dirty=true;model->matched=false;}
        return true;
    }
#endif
    const void* internal=nullptr;
    // Validated edges of the last hierarchy. No UI handles or owner
    // pointers survive reset. Track the previous sibling by ordinal.
    struct Edge {
        unsigned parent,previous,depth;
        assets14::Label initial;
    };
    std::vector<Edge> skeleton;
    unsigned shared=0,created=0;
    bool reported=false;
    unsigned depthAt(size_t i)const noexcept{
#ifdef SC2_V18
        if(compact)return model->links[i].level;
#endif
        return model->depth[i];
    }
    unsigned appendRow(unsigned p,std::wstring_view text){
        auto& m=*model;
        auto i=unsigned(m.rows.size());
        if(!i){
#ifdef SC2_V18
            if(compact)m.logicalBase=base;
#endif
            try{m.poll();}catch(...){m.previous.reset();}
        }
        auto id=key(i);
        auto last=p?m.links[p-1].last:m.root.last;
        auto prior=last?unsigned(index(last))+1:0;
        const unsigned depth=p?depthAt(p-1)+1:0;
#ifdef SC2_V18
        if(compact){
            auto label=opening018::rowCaption(recycled,i,p,text,shared,[&]{return caption(i,p,text);});
            m.rows.push_back({p,std::move(label)});
        }else
#endif
        {
            if(i<skeleton.size() && skeleton[i].depth==depth && skeleton[i].parent==p && skeleton[i].previous==prior &&
               *skeleton[i].initial==text){
                ++shared;
            }else{
                Edge edge{p,prior,depth,caption(i,p,text)};
                if(i==skeleton.size())skeleton.push_back(std::move(edge));
                else skeleton[i]=std::move(edge);
            }
            auto& edge=skeleton[i];
#ifdef SC2_V17
            // Previous rows contain only an ordinal and immutable text. Handle,
            // param, icon, selection, and notification state are always rebuilt.
            if(recycle && !module && !archive && i<recycled.size() &&
               recycled[i].parent==p && recycled[i].text==edge.initial){
                m.rows.push_back(std::move(recycled[i]));
                ++moved;
            }else
#endif
            m.rows.push_back({edge.parent,edge.initial});
        }
        m.links.emplace_back();
#ifdef SC2_V18
        if(compact)m.links.back().level=static_cast<unsigned char>(depth);
        else
#endif
        {
            m.handles.push_back(id);
            m.depth.push_back(depth);
        }
        auto& group=p?m.links[p-1]:m.root;
        if(prior)m.links[prior-1].next=id;
        else group.first=id;
        group.last=id;
        m.dirty=true;m.matched=false;
        return prior;
    }
    explicit Scene15(HWND control,std::shared_ptr<assets14::Live> data):h(control),model(data){}
    HTREEITEM key(size_t i)const{return HTREEITEM(base+2*i);}
    bool tagged(HTREEITEM v)const{return (UINT_PTR(v)&1) && UINT_PTR(v)>=0x15000000001ULL && UINT_PTR(v)<0x700000000000ULL;}
    size_t index(HTREEITEM v)const{return (UINT_PTR(v)-base)/2;}
    bool owns(HTREEITEM v)const{return tagged(v) && index(v)<slots.size();}
    HTREEITEM logical(HTREEITEM v)const{
        auto it=back.find(v);
        return it==back.end()?v:it->second;
    }
    HTREEITEM native(HTREEITEM v)const{
        return owns(v)?slots[index(v)].actual:(tagged(v)?nullptr:v);
    }
    LRESULT call(UINT msg,void* arg){
        auto saved=internal;
        internal=arg;
        auto r=SendMessageW(h,msg,0,LPARAM(arg));
        internal=saved;
        return r;
    }
    bool realize(unsigned i,HTREEITEM after=TVI_LAST){
        if(slots[i].actual)return true;
        auto p=model->rows[i].parent;
        auto generation=base;
        if(p && (!realize(p-1) || base!=generation))return false;
        TVINSERTSTRUCTW x{};
        x.hParent=p?slots[p-1].actual:TVI_ROOT;
        x.hInsertAfter=after;
        auto& item=x.itemex;
        item.mask=TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN;
#ifdef SC2_V18
        if(slots[i].integral){
            item.mask|=TVIF_INTEGRAL;
            item.iIntegral=slots[i].integral;
        }
#endif
        auto label=model->rows[i].text;
        item.pszText=const_cast<wchar_t*>(label->c_str());
        item.lParam=model->links[i].param;
        item.cChildren=model->links[i].first?1:0;
        if(slots[i].icons){
            item.mask|=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            item.iImage=slots[i].image;
            item.iSelectedImage=slots[i].selected;
        }
        auto before=base;
        auto a=HTREEITEM(call(TVM_INSERTITEMW,&x));
        if(!a || before!=base)return false;
        slots[i].actual=a;
#ifdef SC2_V18
        if(slots[i].integral){
            --hiddenHeights;
            slots[i].integral=0;
        }
#endif
        back.emplace(a,key(i));
        ++created;
        return true;
    }
    bool children(HTREEITEM parent){
        if(!owns(parent) || flat || clearing)return true;
        unsigned p=unsigned(index(parent));
        if(slots[p].open)return true;
        auto before=base;
        auto start=created;
        for(auto child=model->links[p].first;child;){
            auto i=unsigned(index(child));
            if(!realize(i) || base!=before)return false;
            child=model->links[i].next;
        }
        slots[p].open=true;
        if(created>start
#ifdef SC2_V17
           && (!module || created-start>=32 || (reported && created<200))
#endif
           )sessionMark("scene-children",created-start,created);
        return true;
    }
    bool ensure(HTREEITEM id){
        if(!owns(id))return !tagged(id);
        if(native(id))return true;
        if(flat || clearing)return false;
        auto p=model->rows[index(id)].parent;
        auto parent=p?key(p-1):nullptr;
        return parent && ensure(parent) && children(parent) && native(id);
    }
    bool flush(){
        if(flat)return true;
        for(unsigned i=0;i<slots.size();++i){
#ifdef SC2_V17
            if(module && !slots[i].actual){
                // Ordinal insertion order may differ from final sibling order.
                if(!ensure(key(i)))return false;
                continue;
            }
#endif
            if(!realize(i))return false;
        }
        flat=true;
        model->valid=false;
        sessionMark("scene-eager",created);
        return true;
    }
#ifdef SC2_V18
    // Native, non-recursive text sort. Only the children of this one parent
    // need handles. Read Windows' resulting order back, including ties.
    LRESULT sortLevel(HTREEITEM id,const TVSORTCB* callback=nullptr){
        auto sort=[&](){
            if(!callback)return DefSubclassProc(h,TVM_SORTCHILDREN,0,LPARAM(native(id)));
            auto copy=*callback;
            copy.hParent=native(id);
            return DefSubclassProc(h,TVM_SORTCHILDRENCB,0,LPARAM(&copy));
        };
        const auto generation=base;
        const bool root=!id || id==TVI_ROOT;
        if(!root && (!ensure(id) || base!=generation || !children(id) || base!=generation))return FALSE;
        const unsigned p=root?0:unsigned(index(id))+1;
        auto& group=root?model->root:model->links[p-1];
        size_t count=0;
        for(auto node=group.first;node;node=model->links[index(node)].next)++count;
        std::vector<HTREEITEM> order;
        try{order.reserve(count);}
        catch(...){
            if(!flush())return FALSE;
            return sort();
        }
        auto result=sort();
        if(base!=generation || flat || !IsWindow(h))return result;
        auto current=HTREEITEM(DefSubclassProc(h,TVM_GETNEXTITEM,root?TVGN_ROOT:TVGN_CHILD,
                                               root?0:LPARAM(native(id))));
        while(current && order.size()<count){
            auto node=logical(current);
            if(!owns(node) || model->rows[index(node)].parent!=p)break;
            order.push_back(node);
            current=HTREEITEM(DefSubclassProc(h,TVM_GETNEXTITEM,TVGN_NEXT,LPARAM(current)));
        }
        if(current || order.size()!=count){
            sessionMark("tree18-sort-fallback",int(count),order.size());
            flush();
            return result;
        }
        auto& updated=root?model->root:model->links[p-1];
        updated.first=count?order.front():nullptr;
        updated.last=count?order.back():nullptr;
        for(size_t i=0;i<count;++i){
            auto pos=index(order[i]);
            model->links[pos].next=i+1<count?order[i+1]:nullptr;
            slots[pos].previous=i?unsigned(index(order[i-1]))+1:0;
        }
#ifdef SC2_V23
        if(!module && model->labels23){
            if(!sortedLevels++)sessionMark("scene23-level",int(count),slots.size()-created);
            return result;
        }
#endif
        if(!sortedLevels++)sessionMark(module==1?"layout18-level":"trigger18-level",int(count),slots.size()-created);
        return result;
    }
#endif
    void submit(){
#ifdef SC2_V17
        // The archive tree is not a Cutscene model. No shared on-disk index.
        if(module){
            if(!reported && !slots.empty()){
#ifdef SC2_V18
#ifdef SC2_V22
                if(tree22)sessionMark(module==1?"layout22-reads":"trigger22-reads",int(param22),local22);
#endif
                if(heightWrites)sessionMark("trigger18-height",int(hiddenHeights),heightWrites);
                if(previousLookups)sessionMark(module==1?"layout18-adjacent":"trigger18-adjacent",
                                               int(previousHits),previousLookups);
                if(compact)sessionMark(module==1?"layout18-compact":"trigger18-compact",
                                       int(slots.size()),shared);
                if(usePages)sessionMark(module==1?"layout18-pages":"trigger18-pages",int(pageLabels));
#ifdef SC2_V19
#ifdef SC2_V23
                if(text23)sessionMark(module==1?"layout23-text":"trigger23-text",int(text23),0);
#endif
                if(fastLabels){
                    sessionMark(module==1?"layout19-labels":"trigger19-labels",
                                int(fastLabels->reused),fastLabels->stored);
                    sessionMark(module==1?"layout19-links":"trigger19-links",int(linkReads),slots.size());
                    sessionMark(module==1?"layout19-text":"trigger19-text",
                                int(fastLabels->virtualReads),fastLabels->virtualSame);
                    if(fastLabels->virtualWrites)sessionMark(module==1?"layout19-renamed":"trigger19-renamed",
                                                             int(fastLabels->virtualWrites));
                }
#endif
                if(packedLabels)sessionMark(module==1?"layout18-packed":"trigger18-packed",
                                             int(packedLabels),captions.queued());
                if(pages.offered())sessionMark(module==1?"layout18-stage":"trigger18-stage",
                                              int(pages.taken()),pages.offered());
                stagePages=0;
                usePages=false;pages.reset();
                if(lanes || awaiting){
#ifdef SC2_V21
                    captions.report21(module,sessionMark);
#endif
                    sessionMark(module==1?"layout18-captions":"trigger18-captions",int(captions.hits),captions.submitted);
                    sessionMark(module==1?"layout18-recent":"trigger18-recent",int(captions.nearby),captions.missed);
                    sessionMark(module==1?"layout18-index":"trigger18-index",int(captions.hits-captions.nearby),
                                lanes?lanes->metrics().lanes:0);
                    sessionMark(module==1?"layout18-queued":"trigger18-queued",
                                int(captions.queued()),captions.staged());
                    if(captions.peak())sessionMark(module==1?"layout18-lanes":"trigger18-lanes",
                                                   int(captions.peak()),captions.submitted);
                }
                phase.end(sessionMark);
#endif
                sessionMark(module==1?"layout17-built":"trigger17-built",unsigned(slots.size()),created);
                reported=true;
            }
            return;
        }
        if(archive){
            if(!reported && !slots.empty()){
                sessionMark("archive17-built",unsigned(slots.size()),created);
                reported=true;
            }
            return;
        }
#endif
        if(!reported && !slots.empty()){
            reported=true;
            sessionMark("scene-topology",unsigned(slots.size()),shared);
#ifdef SC2_V23
            if(model->labels23){
                sessionMark("scene23-labels",int(model->hits23),unsigned(model->labels23->dictionary.size()));
                model->hits23=0;
            }
#endif
#ifdef SC2_V17
            if(recycle){
                sessionMark("scene17-reused",int(moved),created);
                sessionMark("scene17-final-label",int(renamed),created);
            }
#endif
        }
        if(model->dirty){
            auto filter=GetDlgItem(GetAncestor(h,GA_ROOT),40);
            model->filtered=filter && GetWindowTextLengthW(filter)>0;
        }
        try{model->submit();}catch(...){model->valid=false;}
    }
    LRESULT appendText(HTREEITEM parent,HTREEITEM insertAfter,std::wstring_view text){
#ifndef SC2_V17
        (void)insertAfter;
#endif
        auto i=unsigned(slots.size());
        unsigned p=owns(parent)?unsigned(index(parent))+1:0;
        if(p && depthAt(p-1)>=32)return 0;
        auto id=key(i);
        auto reserve=[i](auto& v){
            if(v.capacity()<=i)v.reserve((std::max)(size_t(256),2*size_t(i)));
        };
        reserve(slots);reserve(model->rows);reserve(model->links);
#ifdef SC2_V18
        if(!compact)
#endif
            reserve(skeleton);
#ifdef SC2_V18
        if(!compact)
#endif
        {reserve(model->depth);reserve(model->handles);}
        const auto prior=appendRow(p,text);
        slots.emplace_back();
#ifdef SC2_V18
        slots[i].previous=prior;
#endif
        if(!model->valid)return 0;
        auto after=TVI_LAST;
#ifdef SC2_V17
        if(module && insertAfter)after=native(insertAfter);
#endif
        if(!p || slots[p-1].open){
            if(!realize(i,after)){
                if(base+2*i==UINT_PTR(id) && slots.size()==i+1){
                    auto& group=p?model->links[p-1]:model->root;
                    if(prior){
                        model->links[prior-1].next=nullptr;
                        group.last=key(prior-1);
                    }else group.first=group.last=nullptr;
                    slots.pop_back();model->links.pop_back();model->rows.pop_back();
#ifdef SC2_V18
                    if(!compact)
#endif
                    {model->handles.pop_back();model->depth.pop_back();}
                }
                return 0;
            }
        }else if(slots[p-1].actual && model->links[p-1].first==id){
            TVITEMW update{};
            update.hItem=slots[p-1].actual;
            update.mask=TVIF_CHILDREN;
            update.cChildren=1;
            if(!call(TVM_SETITEMW,&update))flush();
        }
#ifdef SC2_V17
        if(module && insertAfter && insertAfter!=TVI_LAST){
            auto& group=p?model->links[p-1].last:model->root.last;
            auto& first=p?model->links[p-1].first:model->root.first;
            if(prior){
                auto last=key(prior-1);
                if(last!=insertAfter){
                    model->links[prior-1].next=nullptr;
                    group=last;
                    auto& target=insertAfter==TVI_FIRST?first:model->links[index(insertAfter)].next;
                    model->links[i].next=target;
#ifdef SC2_V18
                    slots[i].previous=insertAfter==TVI_FIRST?0:unsigned(index(insertAfter))+1;
                    if(owns(target))slots[index(target)].previous=i+1;
#endif
                    target=id;
                }
            }
        }
#endif
        return LRESULT(id);
    }
    void release(unsigned i){
        for(auto c=model->links[i].first;c;){
            unsigned j=unsigned(index(c));
            release(j);
            c=model->links[j].next;
        }
        if(slots[i].actual)return;
        NMTREEVIEWW note{};
        note.hdr={h,UINT_PTR(GetDlgCtrlID(h)),TVN_DELETEITEMW};
        note.itemOld.mask=TVIF_HANDLE|TVIF_PARAM;
        note.itemOld.hItem=key(i);
        note.itemOld.lParam=model->links[i].param;
        SendMessageW(GetParent(h),WM_NOTIFY,note.hdr.idFrom,LPARAM(&note));
    }
    LRESULT reset(UINT msg,WPARAM wp,LPARAM lp){
        if(clearing)return FALSE;
        clearing=true;
        if(!flat && !slots.empty()){
            submit();
            sessionMark("scene-reset",unsigned(slots.size()),created);
            for(unsigned i=0;i<slots.size();++i)if(!model->rows[i].parent)release(i);
        }
        auto result=DefSubclassProc(h,msg,wp,lp);
        if(result){
#ifdef SC2_V18
            sortedLevels=0;
            heightWrites=hiddenHeights=previousLookups=previousHits=0;
            // A native DeleteAll on an empty control can precede its first
            // real insert. It should not turn off the selected page mode.
            if(!slots.empty()){
                usePages=false;stagePages=0;pages.reset();
            }
#ifdef SC2_V19
            if(fastLabels)fastLabels->reset();
            linkReads=0;
#ifdef SC2_V22
            param22=local22=0;
#ifdef SC2_V23
            text23=0;
#endif
#endif
#endif
            captions.clear();pageLabels=packedLabels=0;
#endif
            base+=2*(slots.size()+1);
#ifdef SC2_V18
            if(compact){
                if(flat || !model->valid || model->rows.size()!=slots.size())recycled.clear();
                else if(!model->rows.empty()){
                    recycled.clear();
                    recycled.swap(model->rows);
                }
            }else
#endif
            if(!slots.empty())skeleton.resize(slots.size());
            slots.clear();back.clear();created=shared=0;reported=false;
#ifdef SC2_V17
            if(archive || module)model->dirty=false;
            if(recycle && !archive && !module){
                moved=renamed=0;
                // An extra DeleteAll on an already empty tree is not a
                // new catalog. Retain the last bounded value-only snapshot.
                if(flat || !model->valid || model->rows.size()>50000)recycled.clear();
                else if(!model->rows.empty()){
                    recycled.clear();
                    recycled.swap(model->rows);
                }
            }
#endif
            model->reset();
            flat=false;
        }
        clearing=false;
        return result;
    }
    LRESULT route(Tree& owner,UINT msg,WPARAM wp,LPARAM lp){
        if(internal && LPARAM(internal)==lp && (msg==TVM_INSERTITEMW || msg==TVM_SETITEMW))
            return DefSubclassProc(h,msg,wp,lp);
        if(msg==WM_DESTROY && !slots.empty() && !clearing)TreeView_DeleteAllItems(h);
        if(msg==TVM_DELETEITEM && (!lp || HTREEITEM(lp)==TVI_ROOT))return reset(msg,wp,lp);
        if(msg==WM_COPYDATA && lp && GetPropW(h,lookupProperty)){
            auto& data=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
            if(data.dwData==lookupTag)return LRESULT(catalogLookup(h,data,&owner));
        }
        if(msg==TVM_GETCOUNT && !flat){
            submit();
            auto actual=DefSubclassProc(h,msg,wp,lp);
            sessionMark("scene-count",unsigned(slots.size()),DWORD(actual));
            return slots.size();
        }
#ifdef SC2_V17
        if(module && !flat && (msg==TVM_SORTCHILDRENCB || msg==TVM_DELETEITEM || msg==TVM_SORTCHILDREN ||
            (msg==TVM_EXPAND && (wp&TVE_COLLAPSERESET)) || msg==TVM_EDITLABELA || msg==TVM_EDITLABELW ||
            msg==TVM_SETITEMA))sessionMark("tree17-mutation",int(msg),wp);
#endif
        if(msg==TVM_INSERTITEMW || msg==TVM_INSERTITEMA){
            if(!lp || clearing)return 0;
            auto& src=*reinterpret_cast<TVINSERTSTRUCTW*>(lp);
            size_t length=0;
#ifdef SC2_V17
            // The Layout builder passes the previous global handle even
            // when it is not a sibling. The reference appends in that case.
            if(module==1 && !flat && msg==TVM_INSERTITEMW && src.item.mask==TVIF_TEXT && owns(src.hInsertAfter) &&
               (!src.hParent || src.hParent==TVI_ROOT || owns(src.hParent)) &&
               model->rows[index(src.hInsertAfter)].parent!=(owns(src.hParent)?unsigned(index(src.hParent))+1:0)){
#ifdef SC2_V18
                if(model->valid && validText(src.item.pszText) && (length=wcsnlen_s(src.item.pszText,511))<=510 &&
                   slots.size()<100000u && (!owns(src.hParent)||depthAt(index(src.hParent))<32)){
                    return appendText(src.hParent,TVI_LAST,{src.item.pszText,length});
                }
#endif
                TVINSERTSTRUCTW local{};
                local.hParent=src.hParent;local.hInsertAfter=TVI_LAST;
                local.item.mask=TVIF_TEXT;local.item.pszText=src.item.pszText;
                return route(owner,msg,wp,LPARAM(&local));
            }
#endif
            if(!flat && model->valid && msg==TVM_INSERTITEMW &&
#ifdef SC2_V17
               (src.hInsertAfter==TVI_LAST || (module && (!src.hInsertAfter || src.hInsertAfter==TVI_FIRST ||
                    (owns(src.hInsertAfter) && model->rows[index(src.hInsertAfter)].parent==
                        (owns(src.hParent)?unsigned(index(src.hParent))+1:0))))) &&
#else
               src.hInsertAfter==TVI_LAST &&
#endif
               (!src.hParent || src.hParent==TVI_ROOT || owns(src.hParent)) && src.item.mask==TVIF_TEXT &&
               validText(src.item.pszText) && (length=wcsnlen_s(src.item.pszText,511))<=510 && slots.size()<
#ifdef SC2_V17
               (archive?250000u:100000u) &&
#else
               100000u &&
#endif
               (!owns(src.hParent)||depthAt(index(src.hParent))<32))
                return appendText(src.hParent,src.hInsertAfter,{src.item.pszText,length});
#ifdef SC2_V17
            if(module && !flat)sessionMark("tree17-insert-fallback",int(src.item.mask),unsigned(slots.size()));
#endif
            if(!flush())return 0;
            auto parent=src.hParent,after=src.hInsertAfter;
            src.hParent=native(parent);src.hInsertAfter=native(after);
            auto result=DefSubclassProc(h,msg,wp,lp);
            src.hParent=parent;src.hInsertAfter=after;
            return result;
        }
        if(msg==TVM_GETNEXTITEM){
            auto id=HTREEITEM(lp);
            if(!flat && owns(id)){
                auto i=index(id);
#ifdef SC2_V18
                // The early observer detaches at first paint. Keep this
                // check in the model so it still works without that observer.
                if(logicalPrevious && wp==TVGN_PREVIOUS && !internal){
                    HTREEITEM answer=nullptr;
                    ++previousLookups;
                    if(opening018::previousVirtual(*this,id,answer)){
                        ++previousHits;
                        return LRESULT(answer);
                    }
                }
#endif
                if(wp==TVGN_CHILD)return LRESULT(model->links[i].first);
                if(wp==TVGN_NEXT)return LRESULT(model->links[i].next);
                if(wp==TVGN_PARENT){
                    auto p=model->rows[i].parent;
                    return p?LRESULT(key(p-1)):0;
                }
            }
            if(!ensure(id))return 0;
            return LRESULT(logical(HTREEITEM(DefSubclassProc(h,msg,wp,LPARAM(native(id))))));
        }
        if(msg==TVM_GETITEMSTATE){
            auto id=HTREEITEM(wp);
            if(tagged(id) && !native(id))return 0;
            return DefSubclassProc(h,msg,WPARAM(native(id)),lp);
        }
        if(msg==TVM_GETITEMRECT && lp){
            auto a=native(*reinterpret_cast<HTREEITEM*>(lp));
            if(!a)return FALSE;
            *reinterpret_cast<HTREEITEM*>(lp)=a;
            return DefSubclassProc(h,msg,wp,lp);
        }
        if((msg==TVM_SETITEMW || msg==TVM_GETITEMW || msg==TVM_SETITEMA || msg==TVM_GETITEMA) && lp){
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            auto id=item.hItem;
            if(!flat && owns(id) && (msg==TVM_GETITEMW || msg==TVM_SETITEMW)){
                auto i=index(id);
                auto& slot=slots[i];
                auto& link=model->links[i];
                bool write=msg==TVM_SETITEMW;
#ifdef SC2_V19
                if(fastLabels && !slot.actual && !internal && !reported && !clearing &&
                   model->valid && !wp && item.mask==TVIF_TEXT && validText(item.pszText)){
                    auto& row=model->rows[i];
                    if(!write){
                        if(fastLabels->readVirtual(row.text,item.pszText,item.cchTextMax))return TRUE;
                    }else{
                        const auto changed=fastLabels->virtualWrites;
                        if(fastLabels->writeVirtual(row.text,item.pszText,[&](std::wstring_view value){
                            return caption(unsigned(i),row.parent,value);
                        })){
                            if(changed!=fastLabels->virtualWrites){model->dirty=true;model->matched=false;}
                            return TRUE;
                        }
                    }
                }
#endif
#ifdef SC2_V17
                // Switching documents updates TVIS_SELECTED. Materialize only
                // the referenced group and preserve the original notifications.
                if(module==2 && write && item.mask==TVIF_STATE && item.stateMask==TVIS_SELECTED){
                    auto before=base;
                    if(!ensure(id) || before!=base || !native(id))return FALSE;
                    TVITEMW change{};
                    change.mask=TVIF_STATE;change.hItem=native(id);
                    change.state=item.state;change.stateMask=item.stateMask;
                    return DefSubclassProc(h,msg,wp,LPARAM(&change));
                }
#endif
                if(item.mask==TVIF_PARAM){
#ifdef SC2_V18
                    if(!slot.actual){
                        opening018::virtualParam(link,item.lParam,write);
                        return TRUE;
                    }
#endif
                    if(write){link.param=item.lParam;link.known=true;}
                    else if(link.known){item.lParam=link.param;return TRUE;}
                    if(!slot.actual){item.lParam=link.param;return TRUE;}
                }else if(item.mask==(TVIF_IMAGE|TVIF_SELECTEDIMAGE)){
                    if(write){slot.image=item.iImage;slot.selected=item.iSelectedImage;slot.icons=true;}
                    if(!slot.actual){
                        if(!write){item.iImage=slot.image;item.iSelectedImage=slot.selected;}
                        return TRUE;
                    }
                }else if((item.mask==TVIF_TEXT
#ifdef SC2_V17
                    // A Trigger caption can carry the height multiplier (0x81).
                    // Ensure just this sibling group and forward the full TVITEMEX.
                    || (module==2 && write && item.mask==(TVIF_INTEGRAL|TVIF_TEXT))
#endif
                    ) && validText(item.pszText) &&
                         (!write || wcsnlen_s(item.pszText,511)<=510)){
#ifdef SC2_V17
                    if(module==2 && write && (item.mask&TVIF_INTEGRAL)){
#ifdef SC2_V18
                        // Only an unrealized child of a closed group can
                        // carry its exact multiplier forward to insertion.
                        // A text-only update later must retain this height.
                        if(deferHeight && !slot.actual && !internal && !reported && !clearing &&
                           model->valid && !wp && i<model->rows.size()){
                            auto parent=model->rows[i].parent;
                            auto units=reinterpret_cast<const TVITEMEXW*>(lp)->iIntegral;
                            if(parent && parent<=slots.size() && !slots[parent-1].open &&
                               units>0 && units<=255 && writeVirtual(unsigned(i),item.pszText)){
                                if(!slot.integral)++hiddenHeights;
                                slot.integral=std::uint16_t(units);
                                ++heightWrites;
                                return TRUE;
                            }
                        }
#endif
                        auto before=base;
                        if(!ensure(id) || before!=base || !native(id))return FALSE;
                        TVITEMEXW update{};
                        update.mask=item.mask;update.pszText=item.pszText;
                        update.iIntegral=reinterpret_cast<const TVITEMEXW*>(lp)->iIntegral;
                        update.hItem=native(id);
                        auto result=DefSubclassProc(h,msg,wp,LPARAM(&update));
                        if(result && before==base && owns(id) && !flat){
                            auto& row=model->rows[i];
                            row.text=caption(unsigned(i),row.parent,item.pszText);
                            model->dirty=true;model->matched=false;
                        }
                        return result;
                    }
#endif
                    if(write && *model->rows[i].text!=item.pszText){
                        auto& row=model->rows[i];
#ifdef SC2_V17
                        // A model can be inserted with a provisional title and
                        // then renamed. Match the final value at the write, never
                        // expose it early and never carry a handle across resets.
                        if(recycle && !module && !archive && i<recycled.size() &&
                           recycled[i].parent==row.parent && recycled[i].text &&
                           *recycled[i].text==item.pszText){
                            row.text=std::move(recycled[i].text);
                            ++renamed;
                        }else
#endif
                        row.text=caption(unsigned(i),row.parent,item.pszText);
                        model->dirty=true;model->matched=false;
                    }
                    if(!slot.actual){
                        if(!write && item.cchTextMax>0)wcsncpy_s(item.pszText,item.cchTextMax,model->rows[i].text->c_str(),_TRUNCATE);
                        return TRUE;
                    }
                }else if(write){
#ifdef SC2_V17
                    if(module)sessionMark("tree17-write",int(item.mask),(item.mask&TVIF_STATE)?item.stateMask:0);
#endif
                    if(!flush())return FALSE;
                }
            }else if(msg==TVM_SETITEMA && !flush())return FALSE;
            if(!ensure(id))return FALSE;
            if((msg==TVM_SETITEMW || msg==TVM_SETITEMA) &&
               !(item.mask & ~(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE|TVIF_PARAM|TVIF_STATE|TVIF_HANDLE|TVIF_CHILDREN))){
                auto copy=item;
                copy.hItem=native(id);
                return DefSubclassProc(h,msg,wp,LPARAM(&copy));
            }
            item.hItem=native(id);
            auto r=DefSubclassProc(h,msg,wp,lp);
            item.hItem=id;
            return r;
        }
        if(msg==TVM_EXPAND && !(wp&TVE_COLLAPSERESET)){
            submit();
            auto id=HTREEITEM(lp);
            if(!ensure(id) || ((wp&TVE_EXPAND) && !children(id)))return FALSE;
            return DefSubclassProc(h,msg,wp,LPARAM(native(id)));
        }
#ifdef SC2_V18
#ifdef SC2_V23
        // Sort only the addressed sibling list. Windows still decides the
        // actual order including callback ties. Recursive requests go native.
        if(fast23 && model->labels23 && !wp && !flat && !clearing && !internal && model->valid &&
           (msg==TVM_SORTCHILDREN || (msg==TVM_SORTCHILDRENCB && lp))){
            auto comparator=msg==TVM_SORTCHILDRENCB?reinterpret_cast<const TVSORTCB*>(lp):nullptr;
            auto parent=comparator?comparator->hParent:HTREEITEM(lp);
            if(!parent || parent==TVI_ROOT || owns(parent))return sortLevel(parent,comparator);
        }
#endif
        if(msg==TVM_SORTCHILDREN && !wp && levelSort && module && !flat && !clearing &&
           model->valid && (!lp || HTREEITEM(lp)==TVI_ROOT || owns(HTREEITEM(lp))))
            return sortLevel(HTREEITEM(lp));
#endif
        if(msg==TVM_SORTCHILDRENCB && lp){
            if(!flush())return FALSE;
            auto sort=*reinterpret_cast<const TVSORTCB*>(lp);
            sort.hParent=native(sort.hParent);
            return DefSubclassProc(h,msg,wp,LPARAM(&sort));
        }
        if(msg==TVM_DELETEITEM || msg==TVM_SORTCHILDREN || msg==TVM_EXPAND ||
           msg==TVM_EDITLABELA || msg==TVM_EDITLABELW)if(!flush())return FALSE;
        if(msg==TVM_SETINSERTMARK || msg==TVM_SELECTITEM || msg==TVM_ENSUREVISIBLE || msg==TVM_CREATEDRAGIMAGE ||
           msg==TVM_DELETEITEM || msg==TVM_SORTCHILDREN || msg==TVM_EXPAND ||
           msg==TVM_EDITLABELA || msg==TVM_EDITLABELW || msg==TVM_SHOWINFOTIP){
            auto id=HTREEITEM(lp);
            if(!ensure(id))return 0;
            return DefSubclassProc(h,msg,wp,LPARAM(native(id)));
        }
        if(msg==TVM_MAPHTREEITEMTOACCID){
            if(!ensure(HTREEITEM(wp)))return 0;
            return DefSubclassProc(h,msg,WPARAM(native(HTREEITEM(wp))),lp);
        }
        if(msg==TVM_MAPACCIDTOHTREEITEM || msg==TVM_HITTEST){
            auto r=logical(HTREEITEM(DefSubclassProc(h,msg,wp,lp)));
            if(msg==TVM_HITTEST && lp)reinterpret_cast<TVHITTESTINFO*>(lp)->hItem=r;
            return LRESULT(r);
        }
        if(msg==TVM_GETITEMPARTRECT && lp){
            auto& part=*reinterpret_cast<TVGETITEMPARTRECTINFO*>(lp);
            auto id=part.hti;
            if(!native(id))return FALSE;
            part.hti=native(id);
            auto r=DefSubclassProc(h,msg,wp,lp);part.hti=id;return r;
        }
        return DefSubclassProc(h,msg,wp,lp);
    }
};
static LRESULT sceneNotify(std::shared_ptr<Scene15> s,HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto& hdr=*reinterpret_cast<NMHDR*>(lp);
    HTREEITEM *a=nullptr,*b=nullptr;
    DWORD_PTR* draw=nullptr;
    auto& n=*reinterpret_cast<NMTREEVIEWW*>(lp);
    switch(hdr.code){
    case TVN_ITEMEXPANDINGW:case TVN_ITEMEXPANDINGA:
        if(n.action&TVE_EXPAND){
            try{if(!s->children(s->logical(n.itemNew.hItem)))return TRUE;}
            catch(...){sessionMark("scene-failure",hdr.code);return TRUE;}
        }
        a=&n.itemOld.hItem;b=&n.itemNew.hItem;break;
    case TVN_ASYNCDRAW:a=&reinterpret_cast<NMTVASYNCDRAW*>(lp)->hItem;break;
    case TVN_SINGLEEXPAND:
    case TVN_ITEMEXPANDEDW:case TVN_ITEMEXPANDEDA:
    case TVN_SELCHANGINGW:case TVN_SELCHANGINGA:
    case TVN_SELCHANGEDW:case TVN_SELCHANGEDA:
        a=&n.itemOld.hItem;b=&n.itemNew.hItem;break;
    case TVN_BEGINDRAGW:case TVN_BEGINDRAGA:
    case TVN_BEGINRDRAGW:case TVN_BEGINRDRAGA:b=&n.itemNew.hItem;break;
    case TVN_DELETEITEMW:case TVN_DELETEITEMA:a=&n.itemOld.hItem;break;
    case TVN_GETDISPINFOW:case TVN_GETDISPINFOA:case TVN_SETDISPINFOW:case TVN_SETDISPINFOA:
    case TVN_BEGINLABELEDITW:case TVN_BEGINLABELEDITA:case TVN_ENDLABELEDITW:case TVN_ENDLABELEDITA:
        a=&reinterpret_cast<NMTVDISPINFOW*>(lp)->item.hItem;break;
    case TVN_GETINFOTIPW:case TVN_GETINFOTIPA:a=&reinterpret_cast<NMTVGETINFOTIPW*>(lp)->hItem;break;
    case TVN_ITEMCHANGINGW:case TVN_ITEMCHANGINGA:case TVN_ITEMCHANGEDW:case TVN_ITEMCHANGEDA:
        a=&reinterpret_cast<NMTVITEMCHANGE*>(lp)->hItem;break;
    case NM_CUSTOMDRAW:{
        auto& cd=*reinterpret_cast<NMCUSTOMDRAW*>(lp);
        if(cd.dwDrawStage&CDDS_ITEM)draw=&cd.dwItemSpec;
        break;
    }
    }
    HTREEITEM one=a?*a:nullptr,two=b?*b:nullptr;
    auto spec=draw?*draw:0;
    if(a)*a=s->logical(one);
    if(b)*b=s->logical(two);
    if(draw)*draw=DWORD_PTR(s->logical(HTREEITEM(spec)));
    auto r=DefSubclassProc(h,msg,wp,lp);
    if((hdr.code==TVN_DELETEITEMW || hdr.code==TVN_DELETEITEMA) && s->flat && !s->clearing){
        auto it=s->back.find(one);
        if(it!=s->back.end()){
            s->slots[s->index(it->second)].actual=nullptr;
            s->back.erase(it);
        }
    }
    if(a)*a=one;
    if(b)*b=two;
    if(draw)*draw=spec;
    return r;
}
