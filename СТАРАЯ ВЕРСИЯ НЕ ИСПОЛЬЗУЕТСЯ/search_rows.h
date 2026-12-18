#pragma once
#include "search_team.h"
#include <algorithm>
#include <cstdint>
#include <cstring>

// All inputs and outputs are caller-owned. Calls are synchronous. Nothing
// remains live on native threads after a call. Strings are normalized UTF-8.
namespace row_search {
using Position=uint32_t;
constexpr int block=512;

// Bound single-call scratch storage for a page on the calling thread.
constexpr int maxPage=400;
constexpr int maxTeam=16;
inline bool validTerms(const char* const* terms,int n) noexcept {
    if(!terms || n<0) return false;
    for(int i=0;i<n;++i) if(!terms[i]) return false;
    return true;
}
inline bool includes(const char* row,const char* const* terms,int n) noexcept {
    for(int j=0;j<n;++j)
        if(!std::strstr(row,terms[j])) return false;
    return true;
}
inline const char* at(const char* const* rows,int count,const Position* group,int i) noexcept {
    const auto offset=group?group[i]:static_cast<Position>(i);
    return offset<static_cast<Position>(count)?rows[offset]:nullptr;
}
}

// Build a borrowed pointer view into exactly count NUL-terminated strings.
// Embedded NULs or trailing input cause rejection. A rejected view is unusable.
API int BindSearchPool(const char* data,size_t bytes,const char** rows,int count) noexcept {
    if(!rows || !data || count<0 || bytes>0x7fffffff || size_t(count)>bytes) return 0;
    const auto end=data+bytes;
    for(int i=0;i<count;++i) {
        rows[i]=data;
        const auto next=static_cast<const char*>(std::memchr(data,0,size_t(end-data)));
        if(!next) return 0;
        data=next+1;
    }
    return data==end;
}

// The returned pointers borrow the very same immutable byte pool. Duplicate
// or unsorted positions are valid. No data are owned by this DLL.
API int BindSearchGroup(const char* const* rows,int count,const uint32_t* indices,
                        int length,const char** output) noexcept {
    if(!rows || !indices || !output || count<0 || length<0) return 0;
    for(int i=0;i<length;++i) {
        auto row=row_search::at(rows,count,indices,i);
        if(!row) return 0;
        output[i]=row;
    }
    return 1;
}

// Local offsets only. A nonnegative count is the number of ordered matches
// written. Continue at output[returned-1]+1 after a full page. Values are
// checked as visited. A negative result invalidates the entire output.
API int SearchRowsPage(const char* const* rows,int count,const uint32_t* indices,
                       int length,const char* const* terms,int termCount,
                       uint32_t* output,int capacity,int start,int workers) noexcept {
    using namespace row_search;
    if(!rows || !output || count<0 || length<0 || (!indices && length>count) ||
       start<0 || start>length || capacity<1 || capacity>maxPage ||
       !validTerms(terms,termCount) || workers<1 || workers>maxTeam) return -1;
    int team=workers;
    if(team>1 && teamPolicy()==TeamPolicy::Adaptive) {
        const int remaining=length-start;
        if(remaining<=8192) team=1;
        else {
            // A dense page usually fits in one stripe. Sampling only selects
            // the execution policy, never excludes a candidate.
            unsigned hits=0;
            for(int i=0;i<16;++i) {
                const auto row=at(rows,count,indices,start+i);
                if(!row) break;
                hits+=includes(row,terms,termCount);
                if(hits>=4) break;
            }
            if(hits>=4) team=1;
            else team=(std::min)(team,(std::max)(2,remaining/8192));
        }
    }
    if(team==1) {
        int found=0;
        for(int i=start;i<length;++i) {
            const auto row=at(rows,count,indices,i);
            if(!row) return -1;
            if(includes(row,terms,termCount)) {
                output[found++]=uint32_t(i);
                if(found==capacity) break;
            }
        }
        return found;
    }
    // Compute contiguous partitions independently. Keeping the first capacity
    // positions per partition is sufficient for the first global page.
    struct Stripe {int total; uint32_t positions[maxPage];};
    Stripe parts[maxTeam];
    partition(team,[&](int part) noexcept {
        const int first=start+int(int64_t(length-start)*part/team);
        const int last=start+int(int64_t(length-start)*(part+1)/team);
        auto& current=parts[part];
        int n=0;
        for(int i=first;i<last;++i) {
            const auto row=at(rows,count,indices,i);
            if(!row) {n=-1;break;}
            if(includes(row,terms,termCount)) {
                current.positions[n++]=uint32_t(i);
                if(n==capacity) break;
            }
        }
        current.total=n;
    });
    int found=0;
    for(int i=0;i<team;++i) {
        if(parts[i].total<0) return -1;
        const int take=(std::min)(capacity-found,parts[i].total);
        std::memcpy(output+found,parts[i].positions,size_t(take)*sizeof(uint32_t));
        found+=take;
    }
    return found;
}

// Research mode 1 scans set bytes directly, 2 forms a bounded sparse list,
// 3 selects a representation from the observed candidate density. Inputs are
// complete matching masks of the same view. Only local candidate positions
// are dereferenced and the caller supplies a distinct zeroed output buffer.
API int RefineSearchRows(const char* const* rows,int count,const uint32_t* indices,
                         int length,const char* const* terms,int n,
                         const unsigned char* previous,unsigned char* output,
                         int mode,int workers) noexcept {
    using namespace row_search;
    if(!rows || length<0 || count<0 || (!indices && length>count) ||
       !validTerms(terms,n) || !previous || !output || output==previous ||
       workers<1 || workers>maxTeam || mode<1 || mode>3) return 0;
    const int blocks=int((int64_t(length)+block-1)/block);
    const int team=(std::min)(workers,(std::max)(1,length/1024));
    int errors[maxTeam]{};
    partition(team,[&](int stripe) noexcept {
      int bad=0;
      const int last=boundary(blocks,stripe+1,team);
      for(int b=boundary(blocks,stripe,team);b<last;++b) {
        const int base=b*block;
        const int size=(std::min)(block,length-base);
        const auto first=previous+base;
        const auto end=first+size;
        int strategy=mode;
        if(mode==3) {
            unsigned sample=0;
            for(int j=0;j<size;j+=16) sample+=first[j];
            strategy=sample>=4?0:1;
        }
        if(strategy==0) {
            for(int j=0;j<size;++j) if(first[j]) {
                const auto row=at(rows,count,indices,base+j);
                if(!row) bad=1;
                else output[base+j]=includes(row,terms,n);
            }
            continue;
        }
        uint16_t positions[block];
        int used=0;
        for(auto cur=first;cur<end;) {
            cur=static_cast<const unsigned char*>(std::memchr(cur,1,end-cur));
            if(!cur) break;
            const int j=int(cur-first);
            if(strategy==2) positions[used++]=uint16_t(j);
            else {
                const auto row=at(rows,count,indices,base+j);
                if(!row) bad=1;
                else output[base+j]=includes(row,terms,n);
            }
            ++cur;
        }
        for(int k=0;k<used;++k) {
            const int i=base+positions[k];
            const auto row=at(rows,count,indices,i);
            if(!row) bad=1;
            else output[i]=includes(row,terms,n);
        }
      }
      errors[stripe]=bad;
    });
    for(int i=0;i<team;++i) if(errors[i]) return 0;
    return 1;
}

// Reorder the private array of pointers only, never the pointed-to text.
// All terms are still tested for every accepted row. Ties are stable.
API int RankSearchTerms(const char* const* rows,int count,const uint32_t* indices,
                        int length,const char** terms,int n,int sample) noexcept {
    using namespace row_search;
    if(!rows || length<1 || count<0 || (!indices && length>count) || n>16 ||
       !validTerms(terms,n) || sample<1 || sample>256) return 0;
    int hits[16]{};
    sample=(std::min)(length,sample);
    for(int i=0;i<sample;++i) {
        const auto pos=int((int64_t(2*i+1)*length)/(sample*2));
        const auto row=at(rows,count,indices,pos);
        if(!row) return 0;
        for(int j=0;j<n;++j) hits[j]+=std::strstr(row,terms[j])!=nullptr;
    }
    for(int j=1;j<n;++j) {
        const int score=hits[j];
        const char* text=terms[j];
        int k=j;
        while(k && hits[k-1]>score) {
            terms[k]=terms[k-1];
            hits[k]=hits[k-1];
            --k;
        }
        hits[k]=score;
        terms[k]=text;
    }
    return 1;
}

// Refine a complete list of at most 400 local offsets. A truncated page must
// never be submitted as a complete candidate set. Output capacity is 'used'.
API int RefineSearchPage(const char* const* rows,int count,const uint32_t* indices,
                         int length,const char* const* terms,int n,
                         const uint32_t* previous,int used,uint32_t* output) noexcept {
    using namespace row_search;
    if(!rows || length<0 || count<0 || (!indices && length>count) ||
       !validTerms(terms,n) || !previous || !output || used<0 || used>maxPage) return -1;
    int found=0;
    for(int k=0;k<used;++k) {
        auto i=previous[k];
        if(i>=uint32_t(length)) return -1;
        const auto row=at(rows,count,indices,int(i));
        if(!row) return -1;
        if(includes(row,terms,n)) output[found++]=i;
    }
    return found;
}
