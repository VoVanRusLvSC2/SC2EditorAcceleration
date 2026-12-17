#pragma once
// Included in namespace catalog. Worker inputs never contain Windows item handles.
namespace assets14 {
using Label=std::shared_ptr<const std::wstring>;
struct Row {
    unsigned parent;
    Label text;
    bool operator==(const Row& b) const {
        return parent==b.parent && (text==b.text || *text==*b.text);
    }
};
using Rows=std::vector<Row>;
struct Index {
    Rows rows;
    std::vector<unsigned> order;
    std::vector<Label> paths;
    size_t changed=0;
    bool less(unsigned a,unsigned b) const {
        const auto& x=rows[a]; const auto& y=rows[b];
        if(x.parent!=y.parent)return x.parent<y.parent;
        if(*x.text!=*y.text)return *x.text<*y.text;
        return a<b;
    }
    void build(const Index* old) {
        paths.resize(rows.size());
        std::vector<unsigned> fresh,origin(rows.size());
        size_t budget=16000000;
        std::vector<size_t> lengths(rows.size());
        for(unsigned i=0;i<rows.size();++i) {
            unsigned p=rows[i].parent;
            lengths[i]=rows[i].text->size()+(p?lengths[p-1]+1:0);
            if(lengths[i]>budget)throw std::bad_alloc();
            budget-=lengths[i];
            if(old && (!p || origin[p-1])) {
                auto parent=p?origin[p-1]:0;
                if(i<old->rows.size() && parent==old->rows[i].parent && *rows[i].text==*old->rows[i].text)
                    origin[i]=i+1;
                else {
                    auto it=std::lower_bound(old->order.begin(),old->order.end(),*rows[i].text,
                        [&](unsigned k,const auto& text){
                            auto& x=old->rows[k];
                            return x.parent<parent || (x.parent==parent && *x.text<text);
                        });
                    if(it!=old->order.end() && old->rows[*it].parent==parent &&
                       *rows[i].text==*old->rows[*it].text)origin[i]=*it+1;
                }
                if(origin[i])paths[i]=old->paths[origin[i]-1];
            }
            if(!old || origin[i]!=i+1 || p!=old->rows[i].parent)fresh.push_back(i);
        }
        changed=std::count(origin.begin(),origin.end(),0u);
#ifdef SC2_V17
        // Rows are topologically ordered, including after compaction.
        // Reuse the already computed prefix, including embedded separators.
        if(accel17::option(L"SC2_V17_ASSETS")){
            for(unsigned i=0;i<rows.size();++i){
                if(paths[i])continue;
                auto p=rows[i].parent;
                if(!p){paths[i]=rows[i].text;continue;}
                std::wstring path;
                path.reserve(lengths[i]);
                path.append(*paths[p-1]);path.push_back(0);
                path.append(*rows[i].text);
                paths[i]=std::make_shared<const std::wstring>(std::move(path));
            }
        }
#endif
        auto prepare=[&](size_t a,size_t b){
            for(size_t j=a;j<b;++j) {
                unsigned i=fresh[j];
                if(paths[i])continue;
                std::wstring path=*rows[i].text;
                for(unsigned p=rows[i].parent;p;p=rows[p-1].parent){
                    path.insert(0,1,L'\0');
                    path.insert(0,*rows[p-1].text);
                }
                paths[i]=std::make_shared<const std::wstring>(std::move(path));
            }
            if(order.empty())std::sort(fresh.begin()+a,fresh.begin()+b,[this](auto x,auto y){return less(x,y);});
        };
        auto cmp=[this](auto x,auto y){return less(x,y);};
        const auto size=fresh.size();
        if(size>=1024
#ifdef SC2_V17
            && !accel17::option(L"SC2_V17_ASSETS")
#endif
        ) {
            auto half=size/2;
            auto work=std::async(std::launch::async,prepare,0,half);
            prepare(half,size);work.get();
            if(order.empty())std::inplace_merge(fresh.begin(),fresh.begin()+half,fresh.end(),cmp);
        } else prepare(0,size);
        if(!order.empty())return; // verified permutation read from disk
        if(old)for(auto i:old->order)
            if(i<rows.size() && origin[i]==i+1 && rows[i].parent==old->rows[i].parent) order.push_back(i);
        auto middle=order.size();
        order.insert(order.end(),fresh.begin(),fresh.end());
        if(middle)std::inplace_merge(order.begin(),order.begin()+middle,order.end(),cmp);
    }
};
using Ready=std::shared_ptr<const Index>;
using File=std::unique_ptr<FILE,decltype(&fclose)>;
static constexpr unsigned magic=0x14334353;
static Ready load(const std::wstring& file) {
    if(file.empty())return {};
    File f(_wfsopen(file.c_str(),L"rb",_SH_DENYWR),fclose);
    if(!f)return {};
    unsigned header[2]{};
    if(fread(header,sizeof header,1,f.get())!=1 || header[0]!=magic || header[1]>100000)return {};
    auto result=std::make_shared<Index>();
    size_t total=0;
    for(unsigned i=0;i<header[1];++i) {
        unsigned pair[2]{};
        if(fread(pair,sizeof pair,1,f.get())!=1 || pair[0]>i || pair[1]>510 ||
            (total+=pair[1])>4000000)return {};
        std::wstring s(pair[1],0);
        if(fread(s.data(),2,s.size(),f.get())!=s.size() || s.find(L'\0')!=s.npos)return {};
        unsigned depth=0;
        for(unsigned p=pair[0];p;p=result->rows[p-1].parent)if(++depth>32)return {};
        result->rows.push_back({pair[0],std::make_shared<const std::wstring>(std::move(s))});
    }
    std::vector<unsigned> sorted(header[1]);
    if(fread(sorted.data(),sizeof(unsigned),sorted.size(),f.get())!=sorted.size() || fgetc(f.get())!=EOF)return {};
    for(size_t i=0;i<sorted.size();++i)
        if(sorted[i]>=sorted.size() || (i && !result->less(sorted[i-1],sorted[i])))return {};
    result->order=std::move(sorted);
    result->build(nullptr);
    result->changed=0;
    return result;
}
static void save(const std::wstring& file,const Index& index){
    const auto& rows=index.rows;
    if(file.empty() || rows.empty())return;
    auto tmp=file+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetCurrentThreadId());
    File f(_wfsopen(tmp.c_str(),L"wbx",_SH_DENYRW),fclose);
    if(!f)return;
    unsigned header[]={magic,unsigned(rows.size())};
    bool ok=fwrite(header,sizeof header,1,f.get())==1;
    for(auto& row:rows) {
        unsigned pair[]={row.parent,unsigned(row.text->size())};
        if(fwrite(pair,sizeof pair,1,f.get())!=1 ||
           fwrite(row.text->data(),2,pair[1],f.get())!=pair[1]){ok=false;break;}
    }
    if(fwrite(index.order.data(),sizeof(unsigned),index.order.size(),f.get())!=rows.size())ok=false;
    if(fclose(f.release()) || !ok || !MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(tmp.c_str());
}
struct Live {
    Ready previous,unfiltered;
    bool filtered=false;
    std::future<Ready> task;
    Rows rows;
    std::unordered_map<HTREEITEM,unsigned> ids;
    std::vector<HTREEITEM> handles;
    std::vector<unsigned> depth;
    struct Links {
        HTREEITEM first=nullptr,next=nullptr,last=nullptr;
        LPARAM param=0;
        bool known=false;
    };
    std::vector<Links> links;
    Links root;
    Links* link(HTREEITEM h){
        if(!h || h==TVI_ROOT)return &root;
        auto it=ids.find(h);
        return it==ids.end()?nullptr:&links[it->second];
    }
    std::wstring file;
    bool valid=true,dirty=false,matched=false;
#ifdef SC2_V17
    accel17::Epoch version;
    bool scheduled=accel17::option(L"SC2_V17_ASSETS");
    template<class F> void launch(F fn){
        if(!scheduled){task=std::async(std::launch::async,std::move(fn));return;}
        auto pool=accel17::runtime();
        if(!pool)return;
        accel17::samplePressure(*pool);
        if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
        task=pool->submit({version,version->load()},false,std::move(fn));
        sessionMark(task.valid()?"assets17-queued":"assets17-full",unsigned(rows.size()),accel17::workers());
    }
    ~Live(){if(version)++*version;}
#endif
    explicit Live(bool disk=true){
        if(!disk)return;
        wchar_t path[1024]{};
        auto n=GetEnvironmentVariableW(L"SC2_ASSET_INDEX",path,1024);
        if(n && n<1024) {
            file=path;
#ifdef SC2_V17
            launch([pathCopy=file]{return load(pathCopy);});
#else
            task=std::async(std::launch::async,load,file);
#endif
        }
    }
    void poll(){
        if(task.valid() && task.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try{previous=task.get();}catch(...){previous.reset();dirty=true;}
            if(previous)sessionMark("index-ready",unsigned(previous->rows.size()),unsigned(previous->changed));
        }
    }
    void submit(){
        poll();
        if(!valid || !dirty || task.valid() || rows.empty())return;
        dirty=false;
        if(filtered && !unfiltered)unfiltered=previous;
        if(!filtered && unfiltered){
            previous=std::move(unfiltered);
        }
        matched=previous && previous->rows==rows;
        if(matched){sessionMark("index-reuse",unsigned(rows.size()));return;}
        sessionMark("index-build",unsigned(rows.size()));
        auto buildSnapshot=[old=previous,snapshot=rows,target=filtered?std::wstring():file]() mutable -> Ready {
            auto index=std::make_shared<Index>();
            index->rows=std::move(snapshot);
            index->build(old.get());
            save(target,*index);
            return index;
        };
#ifdef SC2_V17
        launch(std::move(buildSnapshot));
        if(!task.valid())dirty=true;
#else
        task=std::async(std::launch::async,std::move(buildSnapshot));
#endif
    }
    void reset(){
        submit();
        rows.clear();ids.clear();handles.clear();depth.clear();links.clear();root={};
        valid=true;matched=dirty=false;
    }
    Label label(unsigned i,unsigned p,const wchar_t* s){
        if(previous && i<previous->rows.size()){
            auto& a=previous->rows[i];
            if(p==a.parent && *a.text==s)return a.text;
        }
        return std::make_shared<const std::wstring>(s);
    }
    void add(HTREEITEM item,HTREEITEM parent,wchar_t* s){
        if(!valid)return;
        if(!item || !validText(s) || rows.size()>=100000 ||
           wcsnlen_s(s,511)>510){valid=false;return;}
        unsigned p=0;
        if(parent && parent!=TVI_ROOT) {
            auto it=ids.find(parent);
            if(it==ids.end() || depth[it->second]>=32){valid=false;return;}
            p=it->second+1;
        }
        if(rows.empty())poll();
        unsigned i=unsigned(rows.size());
        if(!ids.emplace(item,i).second){valid=false;return;}
        rows.push_back({p,label(i,p,s)});
        handles.push_back(item); depth.push_back(p?depth[p-1]+1:0);
        links.emplace_back();
        auto& group=p?links[p-1]:root;
        if(group.last)links[ids.at(group.last)].next=item;
        else group.first=item;
        group.last=item;
        dirty=true;matched=false;
    }
    // A native deletion can remove an entire subtree. Compact the live handles,
    // preserving the labels and parent relationships of surviving siblings.
    void remove(HTREEITEM item){
        if(!valid || !ids.count(item)){valid=false;return;}
        std::vector<unsigned> newIds(rows.size());
        unsigned n=0;
        root={};ids.clear();
        for(unsigned i=0;i<rows.size();++i) {
            unsigned parent=rows[i].parent;
            unsigned p=parent?newIds[parent-1]:0;
            if(handles[i]==item || (parent && !p))continue;
            newIds[i]=n+1;
            if(i!=n) {
                rows[n]=std::move(rows[i]);
                depth[n]=depth[i];
                handles[n]=handles[i];
            }
            rows[n].parent=p;
            links[n]={};
            auto& group=p?links[p-1]:root;
            if(group.last)links[ids.at(group.last)].next=handles[n];
            else group.first=handles[n];
            group.last=handles[n];
            ids.emplace(handles[n],n); ++n;
        }
        handles.resize(n);links.resize(n);rows.resize(n);depth.resize(n);
        dirty=true;matched=false;
    }
    void rename(HTREEITEM item,wchar_t* s){
        auto it=ids.find(item);
        if(!valid || it==ids.end() || !validText(s) || wcsnlen_s(s,511)>510){valid=false;return;}
        auto& row=rows[it->second];
        if(*row.text==s)return;
        row.text=label(it->second,row.parent,s);
        dirty=true;matched=false;
    }
    HTREEITEM find(const std::vector<std::wstring>& parts,unsigned count){
        submit();
        if(!valid || dirty || !previous || count!=rows.size() || (!matched && rows!=previous->rows))return nullptr;
        matched=true;
        unsigned p=0;
        auto& order=previous->order;
        for(auto& name:parts){
            auto it=std::lower_bound(order.begin(),order.end(),name,[&](unsigned i,const auto& s){
                return rows[i].parent<p || (rows[i].parent==p && *rows[i].text<s);
            });
            if(it==order.end() || rows[*it].parent!=p || *rows[*it].text!=name)return nullptr;
            unsigned i=*it;
            if(++it!=order.end() && rows[*it]==rows[i])return nullptr;
            p=i+1;
        }
        return p?handles[p-1]:nullptr;
    }
};
}
