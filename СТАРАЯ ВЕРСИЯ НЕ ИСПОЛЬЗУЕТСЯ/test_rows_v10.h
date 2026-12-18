#include <cassert>
#include <random>

// Exercise logical indices after deletion and reuse, including short strings,
// long text crossing a storage page, and duplicate labels with different data.
static void testHiddenRows(){
    using namespace catalog;
    std::mt19937 rnd(0x4211);
    HiddenRows rows;
    std::vector<size_t> expected;
    auto put=[&](size_t i,size_t key) {
        expected.insert(expected.begin()+i,key);
        rows.insert(i,key);
        rows.set(rows[i].cells[0],(L"Идентификатор / "+std::to_wstring(key)).c_str());
        rows.set(rows[i].cells[1],L"Повтор");
        rows.set(rows[i].cells[1],L"Duplicate");
    };
    auto verify=[&] {
        assert(rows.size()==expected.size());
        for(size_t i=0;i<rows.size();++i) {
            assert(rows[i].data==static_cast<LPARAM>(expected[i]));
            assert(L"Идентификатор / "+std::to_wstring(expected[i])==rows[i].cells[0].c_str());
            assert(wcscmp(rows[i].cells[1].c_str(),L"Duplicate")==0);
        }
    };
    if(gridOption(ScatteredRows)) {
        for(size_t i=0;i<2048;++i) put(i,i);
        for(size_t i=0;i<512;++i) {
            rows.remove(256);
            expected.erase(expected.begin()+256);
        }
        assert(!rows.indexed() && rows.gap==512);
        rows.remove(1300);
        expected.erase(expected.begin()+1300);
        assert(rows.indexed() && rows.gap==513);
        verify();
        for(size_t i=0;i<520;++i) put(rnd()%(rows.size()+1),i+2400);
        verify();
        assert(rows.gap==0);
        rows.clear();
        expected.clear();
    }
    for(int pass=0;pass<6;++pass) {
        rows.reserve(4096);
        for(size_t i=0;i<2048;++i) put(i,i);
        for(size_t i=0;i<3000;++i) {
            if(i%4==0) put(rnd()%(rows.size()+1),3000+i);
            else if(rows.size()) {
                auto k=rnd()%rows.size();
                if(pass==1) k=0;
                if(pass==2) k=rows.size()-1;
                if(pass==3) k=rows.size()/2;
                rows.remove(k);
                expected.erase(expected.begin()+k);
            }
            if(!(i%200)) verify();
        }
        verify();
        put(rows.size(),42);
        put(0,42);
        verify();
        std::wstring large(23000,L'Я');
        rows.set(rows[0].cells[1],large.c_str());
        assert(large==rows[0].cells[1].c_str());
        expected.clear();
        if(pass%2) rows.release(); else rows.clear();
        assert(rows.empty() && rows.gap==0);
    }
}

struct TableLifetime {
    HWND h;
    int seen[12]{};
    int inserted=0,cells=0;
};
static LRESULT CALLBACK observeRowLifetime(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto& life=*reinterpret_cast<TableLifetime*>(data);
    if(msg==WM_NOTIFY && lp) {
        const auto* event=reinterpret_cast<NMLISTVIEW*>(lp);
        if(event->hdr.hwndFrom==life.h) {
            if(event->hdr.code==LVN_DELETEALLITEMS) return FALSE;
            if(event->hdr.code==LVN_DELETEITEM) {
                assert(event->lParam>=1 && event->lParam<=12);
                assert(++life.seen[event->lParam-1]==1);
            }
        }
    }
    if(h==life.h && msg==LVM_INSERTITEMW) ++life.inserted;
    if(h==life.h && msg==LVM_SETITEMTEXTW) ++life.cells;
    return DefSubclassProc(h,msg,wp,lp);
}

template<class Factory>
static void checkTableCleanup(HWND root,Factory control){
    auto tree=control(WC_TREEVIEW,25);
    auto edit=control(L"EDIT",40);
    auto button=control(L"BUTTON",38);
    for(int stage=0;stage<5;++stage) {
        HWND h=control(WC_LISTVIEW,26,LVS_REPORT);
        LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=180;
        for(int col=0;col<2;++col) assert(ListView_InsertColumn(h,col,&column)==col);
        catalog::observe({0,0,LVM_SETITEMCOUNT,h});
        auto state=reinterpret_cast<catalog::Table*>(GetPropW(h,L"SC2AccelCatalogTable"));
        assert(state && state->pending);
        TableLifetime life{h};
        assert(SetWindowSubclass(root,observeRowLifetime,912,reinterpret_cast<DWORD_PTR>(&life)));
        for(int i=0;i<12;++i) {
            LVITEMW item{};
            item.mask=LVIF_PARAM;item.iItem=i;item.lParam=i+1;
            assert(ListView_InsertItem(h,&item)==i);
            item.mask=LVIF_TEXT;item.pszText=const_cast<LPWSTR>(L"Колонка");
            for(int j=0;j<2;++j) {
                item.iSubItem=j;
                assert(ListView_SetItem(h,&item));
            }
        }
        // A later subclass must still observe every native insert and update.
        assert(SetWindowSubclass(h,observeRowLifetime,913,reinterpret_cast<DWORD_PTR>(&life)));
        if(stage==1) state->failAt=4;
        if(stage==2) state->failCell=0;
        if(stage==3) state->failCell=6;
        if(stage) assert(state->show(h)==(stage==4));
        int nativeCount=stage==0?0:stage==1?4:stage==2?1:stage==3?7:12;
        assert(life.inserted==nativeCount);
        assert(life.cells==nativeCount-int(stage==2 || stage==3));
        assert(RemoveWindowSubclass(h,observeRowLifetime,913));
        assert(DestroyWindow(h));
        assert(RemoveWindowSubclass(root,observeRowLifetime,912));
        for(auto& seen:life.seen) assert(seen==1);
        assert(catalog::lastTable!=h);
    }
    assert(DestroyWindow(tree) && DestroyWindow(edit) && DestroyWindow(button));
}
