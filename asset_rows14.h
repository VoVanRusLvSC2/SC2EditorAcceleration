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
