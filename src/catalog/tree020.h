#pragma once
#include "binding020.h"
#include "background17.h"
#include "page_supply018.h"
#include <array>
#include <intrin.h>
#include <unordered_map>

namespace opening020 {
// P1030: the lowest available ordinal matters. This allocator is private
// to the DLL. TreeView lParam (including zero) is always an opaque value.
// Never use lParam as a free bit or as an address in a Blizzard object.
class FreeSlots {
    using Word=unsigned long long;
    std::array<Word,1024> leaves{};
    std::array<Word,16> groups{};
    Word top=0xffff;
    static unsigned low(Word x)noexcept{
        unsigned long index=0;
        _BitScanForward64(&index,x);
        return unsigned(index);
    }
public:
    FreeSlots(){leaves.fill(~Word(0));groups.fill(~Word(0));}
    static constexpr unsigned limit=65536;
    unsigned take()noexcept{
        if(!top)return limit;
        const unsigned block=low(top),leaf=block*64+low(groups[block]);
        auto& bits=leaves[leaf];
        const auto id=leaf*64+low(bits);
        bits&=bits-1;
        if(!bits){
            groups[block]&=groups[block]-1;
            if(!groups[block])top&=top-1;
        }
        return id;
    }
    void release(unsigned id)noexcept{
        const unsigned leaf=id/64,block=leaf/64;
        leaves[leaf]|=Word(1)<<(id%64);
        groups[block]|=Word(1)<<(leaf%64);
        top|=Word(1)<<block;
    }
};
class NativeItems {
public:
    struct Row {
        LPARAM param=0;
        uint64_t topology=0;
        std::array<LRESULT,4> neighbours{};
        unsigned known=0;
        bool hasParam=false;
    };
private:
    FreeSlots free;
    std::unordered_map<HTREEITEM,unsigned> ordinals;
    std::array<std::unique_ptr<Row[]>,256> pages;
    opening018::PageSupply<std::unique_ptr<Row[]>,80> supply;
    const bool layout,stage;
    bool started=false;
    Row& row(unsigned id)noexcept{return pages[id/256][id%256];}
public:
    explicit NativeItems(bool ui,bool allow):layout(ui),stage(allow){
        ordinals.reserve(layout?22000u:4300u);
    }
    void report()noexcept{
        if(supply.offered)catalog::sessionMark(layout?"layout20-stage":"trigger20-stage",
            int(supply.taken),supply.offered);
    }
    Row* find(HTREEITEM item)noexcept{
        auto i=ordinals.find(item);
        return i==ordinals.end()?nullptr:&row(i->second);
    }
    Row* add(HTREEITEM item){
        if(auto* r=find(item))return r;
        const auto id=free.take();
        if(id==FreeSlots::limit)return nullptr;
        auto& page=pages[id/256];
        if(!page){
            // After observed demand, prepare empty 256-entry slabs on the
            // existing pool. Handles, topology and values stay on the owner.
            if(stage && !started && id>=256){
                started=true;
                supply.start(accel17::requestRuntime(),layout?80u:16u,
                             []{return std::make_unique<Row[]>(256);});
            }
            page=supply.take();
            if(!page)page=std::make_unique<Row[]>(256);
        }
        ordinals.emplace(item,id);
        row(id)={};
        return &row(id);
    }
    void erase(HTREEITEM item)noexcept{
        auto i=ordinals.find(item);
        if(i==ordinals.end())return;
        free.release(i->second);
        ordinals.erase(i);
    }
};

struct NativeTree {
    bool disabled=false,blocked=false,seen=false,firstInsert=false;
    const bool apply=accel17::option(L"SC2_V20_APPLY");
    int id=0;
    bool layout=false;
    DWORD began=0;
    uint64_t revision=0,topology=1;
    unsigned attempts=0,inserts=0;
    unsigned rejected=0;
    std::unique_ptr<NativeItems> index;
    struct Counts {
        unsigned eligible=0,checked=0,served=0;
        bool fast(bool use)noexcept{
            ++eligible;
            return use && checked>=16 && eligible%64;
        }
    };
    Counts params,links;
    void report()noexcept{
        if(!id)return;
        if(inserts || params.eligible || links.eligible){
            catalog::sessionMark(layout?"layout20-build":"trigger20-build",id,inserts);
            catalog::sessionMark(layout?"layout20-checked":"trigger20-checked",int(params.checked),links.checked);
            if(apply)catalog::sessionMark(layout?"layout20-served":"trigger20-served",int(params.served),links.served);
        }
        inserts=0;params={};links={};
    }
    void cancel()noexcept{
        ++revision;++topology;
        if(index)index->report();
        index.reset();params={};links={};inserts=0;
    }
    void close()noexcept{disabled=true;report();cancel();}
    void mismatch()noexcept{
        catalog::sessionMark("tree20-mismatch",id);
        close();
    }
    static bool is(HWND root,int number,LPCWSTR expected)noexcept{
        wchar_t cls[64]{};
        auto h=GetDlgItem(root,number);
        return h && GetParent(h)==root && GetWindowThreadProcessId(h,nullptr)==GetCurrentThreadId() &&
            GetClassNameW(h,cls,64) && !_wcsicmp(cls,expected);
    }
    bool identify(HWND h){
        const auto current=GetDlgCtrlID(h);
        auto root=GetParent(h);
        if(!root || root!=GetAncestor(h,GA_ROOT) || GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId() ||
           !IsWindowUnicode(h) || GetDlgItem(root,current)!=h){rejected=1;return false;}
        if((current!=18 && current!=28 && current!=38) || !is(root,18,WC_TREEVIEWW)){
            rejected=2;return false;
        }
        const bool ui=is(root,19,L"Scintilla") && is(root,15,L"Edit") && is(root,16,L"ComboBox");
        const bool triggers=is(root,28,WC_TREEVIEWW) && is(root,38,WC_TREEVIEWW);
        if(ui==triggers || (ui && current!=18)){rejected=3;return false;}
        if(!accel17::option(ui?L"SC2_V20_LAYOUT":L"SC2_V20_TRIGGER") ||
           !catalog::feature(ui?L"SC2_ACCEL_UI":L"SC2_ACCEL_TRIGGERS") ||
           !catalog::feature(ui?L"SC2_V11_UI":L"SC2_V11_TRIGGERS")){
            catalog::sessionMark("tree20-disabled",current,int(ui));
            disabled=true;return false;
        }
        layout=ui;id=current;
        catalog::sessionMark(layout?"layout20-attached":"trigger20-attached",id,attempts);
        return true;
    }
    static int direction(WPARAM mode)noexcept{
        switch(mode){
        case TVGN_PARENT:return 0;
        case TVGN_CHILD:return 1;
        case TVGN_NEXT:return 2;
        case TVGN_PREVIOUS:return 3;
        default:return -1;
        }
    }
    template<class Next>
    LRESULT message(HWND h,UINT m,WPARAM wp,LPARAM lp,bool nested,Next& next){
        if(!seen){seen=true;catalog::sessionMark("tree20-dispatch",int(m));}
        if(m==WM_SETREDRAW){
            blocked=!wp;
            if(!blocked)report();
        }
        if(!firstInsert && (m==TVM_INSERTITEMW || m==TVM_INSERTITEMA)){
            firstInsert=true;
            catalog::sessionMark("tree20-first-insert",int(m),unsigned(nested));
        }
        if(m==TVM_DELETEITEM || m==WM_DESTROY || m==TVM_INSERTITEMA || m==TVM_SETITEMA ||
           m==WM_STYLECHANGED || m==TVM_SETUNICODEFORMAT || m==WM_INPUTLANGCHANGE ||
           (m==WM_SETREDRAW && !wp) || (m==WM_PAINT && !blocked) || m==WM_KILLFOCUS ||
           (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST)){
            // DELETEITEM can free an entire subtree, whose handles can be reused.
            report();cancel();return next();
        }
        if(m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB || m==TVM_EXPAND){
            // Collapsing with TVE_COLLAPSERESET can delete child handles.
            if(m==TVM_EXPAND && (wp&TVE_COLLAPSERESET)){report();cancel();}
            else{++revision;++topology;}
            return next();
        }
        if(m==TVM_INSERTITEMW){
            if(nested || !lp){cancel();return next();}
            if(!id){
                // Siblings and the final control ID can appear after creation.
                // Retry sparsely during insertion without scanning every node.
                ++attempts;
                if(attempts>4 && (attempts&(attempts-1)))return next();
                if(!identify(h)){
                    if(!disabled && (attempts==1 || attempts==256))
                        catalog::sessionMark("tree20-unmatched",GetDlgCtrlID(h),rejected);
                    if(attempts>=256)disabled=true;
                    return next();
                }
            }
            if(id!=GetDlgCtrlID(h)){close();return next();}
            if(!index){index=std::make_unique<NativeItems>(layout,apply);began=GetTickCount();}
            ++topology;
            ++inserts;
            const auto before=++revision;
            auto result=next();
            if(index && result && before==revision)index->erase(reinterpret_cast<HTREEITEM>(result));
            return result;
        }
        if(!index)return next();
        if(!blocked && GetTickCount()-began>30000){report();cancel();return next();}
        if(m==TVM_SETITEMW){
            if(!lp){cancel();return next();}
            const auto& item=*reinterpret_cast<const TVITEMW*>(lp);
            if(!(item.mask&TVIF_PARAM))return next();
            if(nested){cancel();return next();}
            const auto handle=item.hItem;
            const auto value=item.lParam;
            const bool exact=!wp && item.mask==TVIF_PARAM && handle && handle!=TVI_ROOT;
            index->erase(handle);
            const auto before=++revision;
            const auto ok=next();
            if(ok && exact && index && before==revision){
                if(auto* row=index->add(handle)){
                    row->param=value;row->hasParam=true;
                }
            }
            return ok;
        }
        if(nested || InSendMessage() || !lp)return next();
        if(m==TVM_GETITEMW && !wp){
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            if(item.mask!=TVIF_PARAM || !item.hItem || item.hItem==TVI_ROOT)return next();
            const auto handle=item.hItem;
            auto* row=index->find(handle);
            const bool known=row && row->hasParam;
            const auto expected=known?row->param:LPARAM(0);
            if(known && params.fast(apply)){
                item.lParam=expected;
                ++params.served;
                return TRUE;
            }
            const auto before=revision;
            const auto ok=next();
            if(index && before==revision){
                if(known){
                    ++params.checked;
                    if(!ok || item.hItem!=handle || item.lParam!=expected)mismatch();
                }else if(ok && item.hItem==handle && item.mask==TVIF_PARAM){
                    if(auto* learned=index->add(handle)){
                        learned->param=item.lParam;learned->hasParam=true;
                    }
                }
            }
            return ok;
        }
        if(m==TVM_GETNEXTITEM){
            const auto d=direction(wp);
            const auto handle=reinterpret_cast<HTREEITEM>(lp);
            if(d<0 || handle==TVI_ROOT)return next();
            const unsigned bit=1u<<d;
            auto* row=index->find(handle);
            const bool known=row && row->topology==topology && (row->known&bit);
            const auto expected=known?row->neighbours[d]:LRESULT(0);
            if(known && links.fast(apply)){++links.served;return expected;}
            const auto before=revision;
            const auto actual=next();
            if(index && before==revision){
                if(known){
                    ++links.checked;
                    if(actual!=expected)mismatch();
                }else if(auto* learned=index->add(handle)){
                    if(learned->topology!=topology){learned->known=0;learned->topology=topology;}
                    learned->neighbours[d]=actual;learned->known|=bit;
                }
            }
            return actual;
        }
        return next();
    }
};
using TreeBinding=Binding<NativeTree,2002>;
inline bool observeTree(HWND h,UINT_PTR id,HWND parent)noexcept{
    if(id!=0 && id!=18 && id!=28 && id!=38)return false;
    static const bool layout=accel17::option(L"SC2_V20_LAYOUT");
    static const bool trigger=accel17::option(L"SC2_V20_TRIGGER");
    if((!layout && !trigger) || (!trigger && id>18) || !parent ||
       !catalog::feature(L"SC2_ACCEL_CATALOG") ||
       GetWindowThreadProcessId(parent,nullptr)!=GetCurrentThreadId() ||
       GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId())return false;
    wchar_t cls[64]{};
    if(!GetClassNameW(h,cls,64) || _wcsicmp(cls,WC_TREEVIEWW))return false;
    if(!TreeBinding::install(h))catalog::sessionMark("tree20-unavailable",int(id));
    else catalog::sessionMark("tree20-candidate",int(id));
    // Keep a single policy on these candidate controls. An unmatched tree
    // receives all native messages, including its first insertion.
    return true;
}
}
