#pragma once
#include <optional>
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <string_view>

namespace accel17 {
// P214 uses exists(k) followed by lookup(k). Preserve a copy only between
// those two calls. An empty translation is a hit. Suffix calls go to fallback.
template<class Lookup> class FieldOperation {
    Lookup read;
    std::string key;
    std::optional<std::string> value;
public:
    explicit FieldOperation(Lookup fn):read(std::move(fn)){}
    bool exists(const std::string& k){
        value.reset();
        key=k;
        value=read(k);
        return value.has_value();
    }
    std::string lookup(const std::string& k){
        auto saved=std::exchange(value,std::nullopt);
        if(saved && k==key)return std::move(*saved);
        return read(k).value_or(k);
    }
    template<class T> std::string parentText(const T& p)const{return p.display;}
};

// P269. The mixed zero/nonzero token relation is not transitive and
// cannot be unordered_map's equality. Keep candidate positions in chain order.
struct Key {
    uint32_t hash;
    uint64_t token;
    std::string bytes;
};
struct Row {Key key; uint16_t ordinal;};
using Rows=std::vector<Row>;
using Hit=std::optional<uint16_t>;
inline bool equal(const Key& a,const Key& b){
    return a.hash==b.hash && (a.token && b.token ? a.token==b.token : a.bytes==b.bytes);
}
class Registry {
    Rows rows;
    std::unordered_map<uint32_t,std::vector<size_t>> candidates;
    bool indexed=false;
    unsigned depth=0;
    void drop(){indexed=false;candidates.clear();}
public:
    explicit Registry(Rows snapshot):rows(std::move(snapshot)){}
    void prepare(){
        if(depth || indexed)return;
        drop();
        for(size_t i=0;i<rows.size();++i)candidates[rows[i].key.hash].push_back(i);
        indexed=true;
    }
    Hit find(const Key& q) const{
        if(!indexed || depth){
            for(auto& row:rows)if(equal(row.key,q))return row.ordinal;
        }else{
            auto it=candidates.find(q.hash);
            if(it!=candidates.end())for(auto i:it->second)
                if(equal(rows[i].key,q))return rows[i].ordinal;
        }
        return {};
    }
    template<class Mutation> void change(Mutation fn){
        drop();++depth;
        try{fn(rows);}catch(...){--depth;drop();throw;}
        --depth;drop();
    }
};

// Snapshot indices only. Consumers join blocks in source order on the
// coordinator thread. No Editor API is called from a worker.
using Owners=std::vector<uint32_t>;
using Positions=std::unordered_map<uint32_t,std::vector<size_t>>;
inline Positions group(const Owners& src,size_t begin,size_t end){
    Positions out;
    for(size_t i=begin;i<end;++i)out[src[i]].push_back(i);
    return out;
}
}
