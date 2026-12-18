#pragma once
// Included inside assets14. Immutable labels and parent ordinals only.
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
#ifdef SC2_V18
    unsigned groups=0;
    // Parent is a 1-based ordinal, or zero at the root. Preserve the tie-break
    // on the source row even for equal strings from different snapshots.
    void sortSiblings(std::vector<unsigned>::iterator first,std::vector<unsigned>::iterator last){
        auto cmp=[this](unsigned a,unsigned b){
            auto diff=rows[a].text->compare(*rows[b].text);
            return diff<0 || (!diff && a<b);
        };
        if(last-first>1 && !std::is_sorted(first,last,cmp))std::sort(first,last,cmp);
    }
    bool groupOrder(std::vector<unsigned>& fresh) {
        if(fresh.size()<1024 || fresh.size()*4<rows.size())return false;
        std::vector<unsigned> ends(rows.size());
        for(auto i:fresh)++ends[rows[i].parent];
        unsigned count=0,total=0;
        for(auto& n:ends) {
            count+=n!=0;
            auto size=n;
            n=total;
            total+=size;
        }
        if(count==1){
            sortSiblings(fresh.begin(),fresh.end());
            groups=1;
            return true;
        }
        std::vector<unsigned> sorted(total);
        for(auto i:fresh)sorted[ends[rows[i].parent]++]=i;
        auto first=sorted.begin();
        for(auto end:ends) {
            auto last=sorted.begin()+end;
            sortSiblings(first,last);
            first=last;
        }
        sorted.swap(fresh);
        groups=count;
        return true;
    }
#endif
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
#ifdef SC2_V18
        // Only cold, full snapshots. Keep the existing merge and disk paths intact.
        if(!old && order.empty() && size>=1024 && accel17::option(L"SC2_V17_ASSETS") &&
           accel17::option(L"SC2_V18_ASSET_GROUPS")){
            // All paths have already been computed above.
            if(!groupOrder(fresh))std::sort(fresh.begin(),fresh.end(),cmp);
        } else
#endif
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
