#pragma once
// Included in namespace catalog. Worker inputs never contain Windows item handles.
namespace assets14 {
#include "asset_rows14.h"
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
#ifdef SC2_V23
// A dictionary can be shared by sibling catalogs on one owner thread.
// Views point into the owned, immutable strings. No control, row ID or
// selection escapes a generation. Reaching either bound only stops admission.
struct Labels23 {
    std::unordered_map<std::wstring_view,Label> dictionary;
    size_t units=0;
    Label intern(std::wstring_view text,unsigned& hits){
        auto found=dictionary.find(text);
        if(found!=dictionary.end()){++hits;return found->second;}
        auto label=std::make_shared<const std::wstring>(text);
        if(dictionary.size()<32768 && text.size()<=2097152-units){
            dictionary.emplace(std::wstring_view(*label),label);
            units+=text.size();
        }
        return label;
    }
    static std::shared_ptr<Labels23> acquire(){
        static thread_local std::weak_ptr<Labels23> recent;
        auto labels=recent.lock();
        if(!labels){labels=std::make_shared<Labels23>();recent=labels;}
        return labels;
    }
};
#endif
struct Live {
#ifdef SC2_V23
    std::shared_ptr<Labels23> labels23;
    unsigned hits23=0;
    void enable23(){
        labels23=Labels23::acquire();
        rows.reserve(12288);links.reserve(12288);handles.reserve(12288);depth.reserve(12288);
    }
    // Path requests are infrequent. Walk only siblings at each level
    // instead of building and sorting every full path at each TVM_GETCOUNT.
    HTREEITEM path23(const std::vector<std::wstring>& parts,unsigned count) const {
        if(!valid || !count || count!=rows.size() || links.size()!=count ||
           handles.size()!=count || parts.empty())return nullptr;
        auto group=&root;
        unsigned parent=0,visited=0;
        for(const auto& part:parts){
            unsigned found=0;
            for(auto node=group->first;node;){
                auto delta=UINT_PTR(node)-UINT_PTR(handles.front());
                if((delta&1) || delta/2>=count || ++visited>count)return nullptr;
                unsigned i=unsigned(delta/2);
                if(handles[i]!=node || rows[i].parent!=parent || !rows[i].text)return nullptr;
                if(*rows[i].text==part){
                    if(found)return nullptr;
                    found=i+1;
                }
                node=links[i].next;
            }
            if(!found)return nullptr;
            parent=found;group=&links[found-1];
        }
        return handles[parent-1];
    }
#endif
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
#ifdef SC2_V18
        unsigned char level=0;
#endif
    };
#ifdef SC2_V18
    static_assert(sizeof(Links)==40,"level must fit in the existing x64 padding");
    // Only the compact module model uses ordinal handles. Other clients
    // retain physical handles in their original vector.
    size_t logicalBase=0;
#endif
    HTREEITEM handleAt(unsigned i)const{
        if(i>=rows.size())return nullptr;
#ifdef SC2_V18
        if(logicalBase)return HTREEITEM(logicalBase+2*size_t(i));
#endif
        return i<handles.size()?handles[i]:nullptr;
    }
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
#ifdef SC2_V18
            if(previous && previous->groups)sessionMark("assets18-groups",previous->groups,unsigned(previous->rows.size()));
#endif
            if(previous)sessionMark("index-ready",unsigned(previous->rows.size()),unsigned(previous->changed));
        }
    }
    void submit(){
#ifdef SC2_V23
        if(labels23)return;
#endif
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
#ifdef SC2_V18
        logicalBase=0;
#endif
        valid=true;matched=dirty=false;
    }
    Label label(unsigned i,unsigned p,std::wstring_view s){
#ifdef SC2_V23
        if(labels23)return labels23->intern(s,hits23);
#endif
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
#ifdef SC2_V23
        if(labels23)return path23(parts,count);
#endif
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
        return p?handleAt(p-1):nullptr;
    }
};
}
