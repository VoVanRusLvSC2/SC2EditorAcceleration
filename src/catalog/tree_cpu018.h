#pragma once
#include "page_supply018.h"
#include <array>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <intrin.h>
#include <memory>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>

namespace opening018 {
// 98745: 0x1F39EA0 scans byte zero of each 48-byte entry. The model
// handles ordinals only. A complete stream of alloc/free/reset is required.
class FirstFree {
    using Word=std::uint64_t;
    static constexpr unsigned limit=64*64*64;
    std::vector<Word> holes;
    std::array<Word,64> groups{};
    Word nonempty=0;
    unsigned count=0;
    static unsigned first(Word bits){
        unsigned long i=0;
        _BitScanForward64(&i,bits);
        return unsigned(i);
    }
    static Word bit(unsigned i){return Word(1)<<(i%64);}
public:
    void reset(){holes.clear();groups.fill(0);count=0;nonempty=0;}
    bool release(unsigned i){
        if(i>=count || (holes[i/64]&bit(i)))return false;
        holes[i/64]|=bit(i);
        groups[i/4096]|=bit(i/64);
        nonempty|=bit(i/4096);
        return true;
    }
    unsigned claim(){
        if(!nonempty){
            if(count==limit)throw std::length_error("slot limit");
            if(count%64==0)holes.push_back(0);
            return count++;
        }
        unsigned group=first(nonempty);
        unsigned word=group*64+first(groups[group]);
        auto& bits=holes[word];
        unsigned result=word*64+first(bits);
        bits&=bits-1;
        if(!bits){
            groups[group]&=~bit(word);
            if(!groups[group])nonempty&=~bit(group);
        }
        return result;
    }
};

// One writer, no moved strings. Each caption is published once. Alias pointers
// to older pages remain valid across resets and while workers read them.
class CaptionPages {
    using Page=std::array<std::wstring,128>;
    std::shared_ptr<Page> current;
    PageSupply<std::shared_ptr<Page>,172> supply;
    unsigned used=0;
public:
    using Label=std::shared_ptr<const std::wstring>;
    void prepare(accel17::Pool* pool,unsigned pages)noexcept{
        supply.start(pool,pages,[]{return std::make_shared<Page>();});
    }
    unsigned offered()const noexcept{return supply.offered;}
    unsigned taken()const noexcept{return supply.taken;}
    void reset(){current.reset();used=0;supply.reset();}
    Label make(std::wstring_view value){
        if(!current || used==current->size()){
            auto page=supply.take();
            current=page?std::move(page):std::make_shared<Page>();
            used=0;
        }
        auto& slot=(*current)[used];
        slot.assign(value);
        ++used;
        return Label(current,&slot);
    }
};

// After a confirmed reset the old row contains only immutable text and
// a parent ordinal. Neither structure, native state nor identity is reused.
template<class Rows,class Make>
auto rowCaption(Rows& old,unsigned i,unsigned parent,std::wstring_view text,unsigned& hits,Make make){
    if(i<old.size() && old[i].parent==parent && old[i].text && *old[i].text==text){
        ++hits;
        return std::move(old[i].text);
    }
    return make();
}

// Append order can differ from the current sibling order.
// Accept an ordinal only if the current forward link proves adjacency.
// Null as the first sibling is a successful query, distinct from fallback.
template<class Tree,class Handle>
bool previousVirtual(const Tree& t,Handle id,Handle& out){
    if(t.flat || t.clearing || !t.module || !t.model->valid || !t.owns(id))return false;
    const auto i=t.index(id);
    const auto& m=*t.model;
    if(t.slots[i].actual || i>=m.rows.size())return false;
    const auto parent=m.rows[i].parent;
    if(!parent || parent>m.links.size() || parent>t.slots.size() || t.slots[parent-1].open)return false;
    const auto first=m.links[parent-1].first;
    if(first==id){out=Handle{};return true;}
    const auto prior=t.slots[i].previous;
    if(!first || !prior || prior>t.slots.size() || prior>m.links.size() || prior>m.rows.size() ||
       prior==i+1 || m.rows[prior-1].parent!=parent || m.links[prior-1].next!=id)return false;
    out=t.key(prior-1);
    return true;
}

// The same logical record is consumed by Scene15::realize and ::release.
// Caller has validated the generation, exact mask, and virtual-only state.
template<class Link,class Value>
void virtualParam(Link& link,Value& value,bool write) noexcept{
    if(write){link.param=value;link.known=true;}
    else value=link.param;
}

// No native row exists yet. The same values must be used at realization.
template<class Slot,class Item>
void virtualIcons(Slot& slot,Item& item,bool write) noexcept{
    if(write){
        slot.image=item.iImage;slot.selected=item.iSelectedImage;slot.icons=true;
    }else{
        item.iImage=slot.image;item.iSelectedImage=slot.selected;
    }
}
// Only a pure TVIF_TEXT assignment on a virtual module node is eligible.
// Empty strings are real values. Reject callback sentinels in the caller.
template<class Row,class MakeLabel>
bool virtualText(Row& row,const wchar_t* text,MakeLabel make){
    auto length=wcsnlen_s(text,511);
    if(length>510 || !row.text)return false;
    const std::wstring_view value(text,length);
    if(*row.text!=value)row.text=make(value);
    return true;
}

// Operation-local, bounded storage for a verified font/DPI and text epoch.
// No persistent handles or renderer state. Keep negative outcomes uncached.
struct TextMetrics {
    struct Size {int cx=0,cy=0;};
    struct Cell {std::wstring text; Size size; bool valid=false;};
    std::vector<Cell> entries;
    explicit TextMetrics(size_t n=2048):entries(n){
        if(!n)throw std::invalid_argument("empty metrics cache");
    }
    std::uint64_t epoch=0;
    void invalidate(){++epoch;for(auto& cell:entries)cell.valid=false;}
    template<class Measure>
    bool get(std::wstring_view text,Size& out,Measure measure){
        if(text.size()>510)return measure(text,out);
        auto& cell=entries[std::hash<std::wstring_view>{}(text)%entries.size()];
        if(cell.valid && cell.text==text){out=cell.size;return true;}
        auto before=epoch;
        if(!measure(text,out))return false;
        if(before!=epoch)return true;
        cell.valid=false;
        cell.text.assign(text);
        cell.size=out;
        cell.valid=true;
        return true;
    }
};
}
