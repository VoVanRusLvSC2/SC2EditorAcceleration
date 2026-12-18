#pragma once
#include "data_index17.h"
#include <string_view>

namespace opening018 {
using Index=accel17::DataCatalogIndex17;
using accel17::Ticket;
using accel17::Pool;

// 98745 0x256230, only when the prefix in the original descriptor is unset.
inline size_t prefixLength(std::string_view s){
    auto sep=[](char c){return c=='/' || c=='\\';};
    if(s.size()<2)return 0;
    if(s[1]==':')return s.size()>2 && sep(s[2])?3:2;
    if(!sep(s[0]) || !sep(s[1]))return 0;
    size_t i=2;
    for(int j=0;j<2 && i<s.size();++j){
        while(i<s.size() && !sep(s[i]))++i;
        if(i<s.size())++i;
    }
    return i;
}
// 0x295FB0 -> 0x206980 (flag 1) -> 0x221FB30. A matched NUL ends
// the common-prefix comparison, then the original lengths break ties.
inline int bytesCompare(std::string_view a,std::string_view b){
    auto n=(std::min)(a.size(),b.size());
    for(size_t i=0;i<n;++i){
        auto x=static_cast<unsigned char>(a[i]),y=static_cast<unsigned char>(b[i]);
        if(x!=y)return int(x)-int(y);
        if(!x)break;
    }
    return (a.size()>b.size())-(a.size()<b.size());
}
struct PathKey {
    std::string bytes;
    size_t root=0,leaf=0,extension=0;
};
inline PathKey pathKey(std::string_view input,size_t prefix){
    if(input.size()>259 || prefix>input.size() || input.find('\0')!=input.npos)
        throw std::invalid_argument("unconfirmed path");
    PathKey key;
    auto& out=key.bytes;
    out.reserve(input.size());
    key.root=key.leaf=prefix;
    for(size_t i=0;i<prefix;++i)out+=input[i]=='/'?'\\':input[i];
    size_t floor=prefix;
    for(size_t i=prefix;i<input.size();++i){
        char c=input[i];
        if(c!='/' && c!='\\'){out+=c;continue;}
        auto n=out.size()-key.leaf;
        if(!n || (n==1 && out.back()=='.'))out.resize(key.leaf);
        else if(n==2 && out[key.leaf]=='.' && out.back()=='.'){
            if(key.leaf==floor){out+='\\';floor=out.size();}
            else{
                size_t j=key.leaf-1;
                while(j>floor && out[j-1]!='\\')--j;
                out.resize(j);
            }
        }else out+='\\';
        key.leaf=out.size();
    }
    auto dot=out.rfind('.');
    key.extension=dot==out.npos || dot<key.leaf?out.size():dot;
    return key;
}
struct KeyRow {
    std::string path,caption,overrideName;
    size_t prefix=std::string_view::npos;
};
struct Prepared {
    PathKey path;
    std::string folded,display;
};
using Rows=std::vector<KeyRow>;
using Keys=std::vector<Prepared>;
inline Prepared prepare(const KeyRow& row){
    Prepared key;
    key.path=pathKey(row.path,row.prefix==std::string_view::npos?prefixLength(row.path):row.prefix);
    key.folded=key.path.bytes;
    for(auto& c:key.folded)if(c>='A' && c<='Z')c+='a'-'A';
    key.display=row.overrideName.empty()?row.path+row.caption:row.overrideName;
    return key;
}
// Same comparison seam as the recovered data_path.cpp. A native locale
// comparison must still be verified before substituting this in the editor.
template<class Compare>
int compare(const KeyRow& a,const Prepared& x,const KeyRow& b,const Prepared& y,Compare cmp){
    if(!a.overrideName.empty() || !b.overrideName.empty())return cmp(x.display,y.display);
    if(x.folded!=y.folded){
        auto dirs=[](const PathKey& p){return std::string_view(p.bytes).substr(p.root,p.leaf-p.root);};
        auto left=dirs(x.path),right=dirs(y.path);
        while(!left.empty() && !right.empty()){
            auto n=left.find('\\')+1,m=right.find('\\')+1;
            int delta=cmp(left.substr(0,n),right.substr(0,m));
            if(delta)return delta;
            left.remove_prefix(n);right.remove_prefix(m);
        }
        // Recovered order puts the deeper directory before its ancestor.
        if(!left.empty())return -1;
        if(!right.empty())return 1;
    }
    return cmp(a.caption,b.caption);
}
inline auto keys(Pool& pool,std::shared_ptr<const Rows> rows,Ticket ticket){
    auto output=std::make_shared<Keys>(rows->size());
    return pool.blocks(ticket,true,rows->size(),256,
        [rows,output](size_t a,size_t b){
            for(auto i=a;i<b;++i)(*output)[i]=prepare((*rows)[i]);
            return b;
        },[output](std::vector<size_t>){return std::shared_ptr<const Keys>(output);});
}
}
