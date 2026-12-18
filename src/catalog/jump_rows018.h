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
    struct Local {std::wstring name;LPARAM key=0;};
    std::vector<Local> local;
    size_t size()const{return names?keys.size():local.size();}
    const std::wstring& label(size_t i)const{return names?(*names)[i]:local[i].name;}
    template<class Read>
    bool load(size_t count,Read read){
        if(!count || count>50000)return false;
        // The small-list path is synchronous. Keep its original single allocation.
        if(count<2048){
            std::vector<Local> temp(count);
            for(size_t i=0;i<count;++i)
                if(!read(int(i),temp[i].name,temp[i].key))return false;
            local.swap(temp);names.reset();keys.clear();
            return true;
        }
        auto labels=std::make_shared<Names>(count);
        std::vector<LPARAM> ids(count);
        for(size_t i=0;i<count;++i)
            if(!read(int(i),(*labels)[i],ids[i]))return false;
        local.clear();names=std::move(labels);
        keys.swap(ids);
        return true;
    }
    bool matches(size_t i,const std::wstring& name,LPARAM key)const{
        return i<size() && key==(names?keys[i]:local[i].key) && name==label(i);
    }
};
}
