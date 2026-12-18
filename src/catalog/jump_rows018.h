#pragma once
#include <memory>
#include <vector>
#include <string>

namespace jump16 {
// Build exactly once per dialog. Workers get only an immutable names vector.
// Keep the identities on the UI thread, including distinct keys with equal labels.
struct DialogRows {
    using Names=std::vector<std::wstring>;
    std::shared_ptr<const Names> names;
    std::vector<LPARAM> keys;
    size_t size()const{return keys.size();}
    template<class Read>
    bool load(size_t count,Read read){
        if(!count || count>50000)return false;
        auto labels=std::make_shared<Names>(count);
        std::vector<LPARAM> ids(count);
        for(size_t i=0;i<count;++i)
            if(!read(int(i),(*labels)[i],ids[i]))return false;
        names=std::move(labels);
        keys.swap(ids);
        return true;
    }
    bool matches(size_t i,const std::wstring& name,LPARAM key)const{
        return i<size() && key==keys[i] && name==(*names)[i];
    }
};
}
