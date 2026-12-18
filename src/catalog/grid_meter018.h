#pragma once
// Inclusive time inside the original control chain, limited to redraw-suppressed
// passes. Do not retain titles, cell values, item handles or HWNDs.
namespace grid16 {
struct GridMeter {
    enum Kind { Primary,Other,Bounds,Resize,Font,Widths,Count };
    struct Bucket {int calls=0;uint64_t ticks=0;};
    Bucket data[Count]{};
    uint64_t began=0,serial=0;
    bool running=false;
    unsigned nested=0;
    static uint64_t now(){
        LARGE_INTEGER q{};QueryPerformanceCounter(&q);return q.QuadPart;
    }
    static Kind kind(UINT m,LPARAM lp){
        if(m==LVM_SETITEMW && lp){
            auto& item=*reinterpret_cast<const LVITEMW*>(lp);
            if(item.mask==LVIF_TEXT)return item.iSubItem?Other:Primary;
        }
        if(m==LVM_GETITEMRECT)return Bounds;
        if(m==LVM_INSERTITEMW || m==LVM_DELETEITEM || m==LVM_SETITEMCOUNT || m==LVM_DELETEALLITEMS)return Resize;
        if(m==WM_GETFONT)return Font;
        if(m==LVM_GETCOLUMNWIDTH)return Widths;
        return Count;
    }
    template<class Next>
    LRESULT forward(UINT m,LPARAM lp,Next next){
        if(!began)return next();
        auto k=kind(m,lp);
        if(k==Count)return next();
        if(running){++nested;return next();}
        auto version=serial;
        running=true;
        auto start=now();
        auto result=next();
        auto elapsed=now()-start;
        running=false;
        if(version==serial){
            ++data[k].calls;
            data[k].ticks+=elapsed;
        }
        return result;
    }
    void begin(){
        for(auto& d:data)d={};
        nested=0;
        ++serial;
        began=now();
    }
    template<class Mark>
    void end(Mark mark){
        if(!began)return;
        auto wall=now()-began;
        began=0;++serial;
        LARGE_INTEGER freq{};
        if(!QueryPerformanceFrequency(&freq) || freq.QuadPart<=0)return;
        auto us=[&](uint64_t ticks){return size_t(double(ticks)*1000000.0/double(freq.QuadPart));};
        const char* labels[Count]={"grid18-primary-us","grid18-other-us","grid18-bounds-us",
                                   "grid18-resize-us","grid18-font-us","grid18-width-us"};
        for(unsigned i=0;i<Count;++i)if(data[i].calls)mark(labels[i],data[i].calls,us(data[i].ticks));
        mark("grid18-window-us",int(nested),us(wall));
    }
};
}
