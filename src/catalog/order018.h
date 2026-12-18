#pragma once
#include "snapshot018.h"
#include <numeric>
#include <cstring>

namespace opening018 {
// Only byte-ordered comparisons on validated pathKey results. Each directory
// component includes its final backslash. A shorter *whole directory* prefix
// therefore sorts AFTER its descendants. Never assume a native locale is binary.
inline bool binaryBefore(const KeyRow& a,const Prepared& x,const KeyRow& b,const Prepared& y){
    if(!a.overrideName.empty() || !b.overrideName.empty())
        return bytesCompare(x.display,y.display)<0;
    if(x.folded!=y.folded){
        auto dirs=[](const PathKey& p){return std::string_view(p.bytes).substr(p.root,p.leaf-p.root);};
        auto l=dirs(x.path),r=dirs(y.path);
        auto n=(std::min)(l.size(),r.size());
        if(n){
            auto diff=std::memcmp(l.data(),r.data(),n);
            if(diff)return diff<0;
        }
        if(l.size()!=r.size())return l.size()>r.size();
    }
    return bytesCompare(a.caption,b.caption)<0;
}

// Mirror the recovered partition boundary and final insertion sweep. In
// particular, tied rows can exchange positions. A stable_sort is not equivalent.
// Work only on private copies. Reject a broken sentinel instead of reading past it.
template<class T,class Before,class Assign,class Swap>
void exactOrder(std::vector<T>& items,Before before,Assign assign,Swap exchange){
    auto split=[&](auto&& self,size_t lo,size_t hi)->void{
        while(hi-lo>16){
            size_t mid=lo+(hi-lo)/2;
            if(before(items[mid],items[lo]))exchange(items[mid],items[lo]);
            if(before(items[hi-1],items[mid]))exchange(items[hi-1],items[mid]);
            if(before(items[lo],items[mid]))exchange(items[lo],items[mid]);
            size_t l=lo,r=hi;
            for(;;){
                do{if(++l==hi)throw std::logic_error("right sentinel");}
                while(before(items[l],items[lo]));
                do{if(r==lo)throw std::logic_error("left sentinel");--r;}
                while(before(items[lo],items[r]));
                if(l>=r)break;
                exchange(items[l],items[r]);
            }
            --l;
            exchange(items[l],items[lo]);
            if(l-lo<hi-l){self(self,lo,l);lo=l+1;}
            else{self(self,l+1,hi);hi=l;}
        }
    };
    split(split,0,items.size());
    for(size_t j=1;j<items.size();++j){
        if(before(items[j-1],items[j]))continue;
        T item=items[j];
        size_t i=j;
        do{assign(items[i],items[i-1]);--i;}while(i && before(item,items[i-1]));
        assign(items[i],item);
    }
}
template<class Before>
std::vector<unsigned> permutation(size_t n,Before before){
    if(n>UINT32_MAX)throw std::length_error("ordinal overflow");
    std::vector<unsigned> order(n);
    std::iota(order.begin(),order.end(),0u);
    exactOrder(order,before,[](unsigned& a,unsigned b){a=b;},
               [](unsigned& a,unsigned& b){std::swap(a,b);});
    return order;
}
}
