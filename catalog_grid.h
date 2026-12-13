// Trial builds select one policy at compile time. Only measurements of the
// exact string are shared, never a row identifier or an editable value.
enum GridOption : unsigned {
    ChangedText=1, LimitBytes=2, GrowWidths=4, WideWidths=8,
    LastWidth=16, DualGenerations=32, ContentEpoch=64,
    GapRows=128, IndexRows=256, BlockCells=512, NativeRows=1024, LazyRows=2048,
    ScatteredRows=4096, MeasuredDC=8192
};
#ifndef SC2_GRID_TRIAL
#define SC2_GRID_TRIAL (ChangedText|LimitBytes|GrowWidths|WideWidths|ContentEpoch|GapRows|IndexRows|LazyRows|ScatteredRows|NativeRows|MeasuredDC)
#endif
static constexpr bool gridOption(GridOption option) { return (SC2_GRID_TRIAL & option)!=0; }

#include "width_probe_v10.h"
struct WidthCache {
    WidthProbe probe;
    using Store=std::unordered_map<std::wstring,LRESULT>;
    HWND frame=nullptr;
    Store widths,older;
    std::wstring scratch;
    const std::pair<const std::wstring,LRESULT>* hot=nullptr;
    unsigned long long generation=0;
    size_t hits=0,misses=0,charge=0;
    static constexpr size_t initial=gridOption(GrowWidths)?512*1024:
        (gridOption(WideWidths)?12*1024*1024:4*1024*1024);
    size_t limit=initial;

    static size_t bytes(const std::wstring& key) {
        // Include node, next pointer, string capacity and an allowance for buckets.
        return 112+sizeof(wchar_t)*(key.capacity()+1);
    }
    void clear(){
        if(gridOption(MeasuredDC)) probe.reset();
        hot=nullptr;
        ++generation;
        widths.clear();
        older.clear();
        charge=0;
        limit=initial;
    }
    void forget(const wchar_t* text){
        ++generation;
        hot=nullptr;
        if(!text || text==LPSTR_TEXTCALLBACKW) {clear();return;}
        const size_t n=wcsnlen_s(text,257);
        if(n>256) return;
        scratch.assign(text,n);
        auto it=widths.find(scratch);
        if(it!=widths.end()){
            if(gridOption(LimitBytes)) charge-=bytes(it->first);
            widths.erase(it);
        }
        if(gridOption(DualGenerations)) older.erase(scratch);
    }
    void rotate(){
        hot=nullptr;
        ++generation;
        if(gridOption(DualGenerations)) {
            older.clear();
            widths.swap(older);
        } else widths.clear();
        charge=0;
    }
    void makeRoom(size_t need) {
        if(gridOption(LimitBytes)) {
            if(charge+need<=limit) return;
            constexpr size_t maxBytes=gridOption(WideWidths)?12*1024*1024:4*1024*1024;
            if(gridOption(GrowWidths) && limit<maxBytes) {
                limit=(std::min)(maxBytes,limit*2);
                return;
            }
            rotate();
        } else if(widths.size()>=(enabled9(WidthCapacity)?8192u:2048u)) {
            if(enabled9(PartialEvict)){
                hot=nullptr;
                for(unsigned n=0;n<128;++n) widths.erase(widths.begin());
            } else rotate();
        }
    }
};
