// Real common controls in this process only. Neither parent nor table is shown.
#define SC2_GRID_BENCH18
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/catalog_grid16.h"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
struct Notes {
    int changing=0,changed=0,callback=0,renamed=0;
    bool veto=false;
};
Notes notes;
HWND list;
LRESULT CALLBACK owner(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==WM_NOTIFY && lp){
        const auto& hdr=*reinterpret_cast<const NMHDR*>(lp);
        if(hdr.hwndFrom==list){
            if(hdr.code==LVN_ITEMCHANGING){++notes.changing;if(notes.veto)return TRUE;}
            if(hdr.code==LVN_ITEMCHANGED)++notes.changed;
            if(hdr.code==LVN_GETDISPINFOW)++notes.callback;
        }
    }
    return DefSubclassProc(w,m,wp,lp);
}
void CALLBACK event(HWINEVENTHOOK,DWORD,HWND h,LONG object,LONG child,DWORD,DWORD){
    if(h==list && object==OBJID_CLIENT && child>0)++notes.renamed;
}
void drain(){
    auto till=Clock::now()+35ms;
    do{
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        Sleep(1);
    }while(Clock::now()<till);
}
struct Table {
    HWND root;
    grid16::Grid* state=nullptr;
    Table(unsigned arm,int width){
        root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,600,480,nullptr,nullptr,nullptr,nullptr);
        require(root && SetWindowSubclass(root,owner,1,0),"Parent");
        list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT|LVS_SHOWSELALWAYS,
            0,0,580,420,root,HMENU(1025),nullptr,nullptr);
        require(list && !IsWindowVisible(list),"Hidden list");
        for(int i=0;i<width;++i){
            LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=80;
            require(ListView_InsertColumn(list,i,&col)==i,"Column");
        }
        if(arm){
            SetEnvironmentVariableW(L"SC2_V18_LITERALS",arm==2?L"1":L"0");
            require(grid16::attach(list,true),"Grid attachment");
            state=reinterpret_cast<grid16::Grid*>(GetPropW(list,grid16::prop));
            require(state && bool(state->hints)==(arm==2),"Wrong experiment");
        }
        notes={};
    }
    ~Table(){DestroyWindow(root);list=nullptr;}
    void insert(int n){
        ListView_SetItemCount(list,n);
        for(int i=0;i<n;++i){
            LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i+10;
            require(ListView_InsertItem(list,&row)==i,"Insert");
        }
    }
    static bool put(int i,int column,const wchar_t* label){
        LVITEMW cell{};cell.iItem=i;cell.iSubItem=column;cell.mask=LVIF_TEXT;
        cell.pszText=const_cast<wchar_t*>(label);
        return ListView_SetItem(list,&cell)!=FALSE;
    }
    static W get(int i,int column){
        wchar_t buf[300]{};
        LVITEMW q{};q.iItem=i;q.iSubItem=column;q.mask=LVIF_TEXT;
        q.pszText=buf;q.cchTextMax=300;
        require(ListView_GetItem(list,&q)!=0 && q.pszText==buf,"Native read");
        return buf;
    }
};
Notes verify(unsigned arm){
    Table t(arm,7);
    auto events=SetWinEventHook(EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE,nullptr,event,
                               GetCurrentProcessId(),GetCurrentThreadId(),WINEVENT_OUTOFCONTEXT);
    require(events!=nullptr,"Accessibility listener");
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    t.insert(3);
    drain();notes={};
    for(auto label:{L"Юнит #1",L"Юнит #1",L"Юнит #2"})require(t.put(0,0,label),"Primary column");
    notes.veto=true;
    t.put(0,0,L"veto");
    notes.veto=false;
    require(t.get(0,0)==L"Юнит #2","Veto lost");
    for(int col=1;col<=6;++col){
        for(auto text:{W(L""),W(L"Подпись"),W(128,L'к'),W(129,L'д'),W(220,L'в')}){
            require(t.put(1,col,text.c_str()) && t.put(1,col,text.c_str()) && t.get(1,col)==text,"Label");
        }
    }
    require(t.put(0,1,L"Literal") && t.put(0,1,LPSTR_TEXTCALLBACKW),"Callback setup");
    require(t.put(0,1,L"Literal") && t.get(0,1)==L"Literal","Callback must be replaced");
    require(t.put(1,1,L"first") && t.put(2,1,L"second") && ListView_DeleteItem(list,1),"Move");
    require(t.put(1,1,L"first") && t.get(1,1)==L"first","Stale position");
    require(ListView_DeleteAllItems(list),"Reset");t.insert(3);
    require(t.put(0,1,L"Literal") && t.get(0,1)==L"Literal","Reset stale");
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    drain();
    require(UnhookWinEvent(events)!=FALSE,"Listener cleanup");
    return notes;
}
void verifyOpening(){
    for(auto key:{L"SC2_V18_OPENING_POOL",L"SC2_V16_CELLS",L"SC2_V18_DATA_FILL"})
        SetEnvironmentVariableW(key,L"1");
    SetEnvironmentVariableW(L"SC2_V17_WORKERS",L"8");
    Table t(1,3);
    auto g=t.state;
    require(g->labels && g->cells,"Missing pool mode");
    const int count=4096;
    auto key=[](int i){return L"Объект / "+std::to_wstring(i+10000)+L"/Model";};
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    t.insert(count);
    SendMessageW(list,WM_PAINT,0,0);
    for(int i=0;i<count;++i)require(t.put(i,1,key(i).c_str()),"First column of labels");
    require(g->opening && g->categoryFill,"Missed fill after paint");
    for(int i=0;i<count;++i)require(t.put(i,2,key(i%512).c_str()),"Second column of labels");
    auto& bank=g->labels->bank;
    auto hits=bank.hits-bank.nearby;
    require(bank.submitted && hits,"No labels prepared in time");
    std::cout<<"Subitems "<<count*2<<" worker matches "<<hits<<" batches "<<bank.submitted<<" peak "<<bank.peak()<<"\n";
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    require(!g->opening && !bank.find(key(0)),"Stale fill");
    for(int i=0;i<count;++i)
        require(t.get(i,1)==key(i) && t.get(i,2)==key(i%512),"Wrong text");
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    require(t.put(0,1,L"Изменено") && t.get(0,1)==L"Изменено","Changed cell");
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
}
void verifyFill(){
    SetEnvironmentVariableW(L"SC2_V18_DATA_FILL",L"1");
    Table t(1,3);
    auto p=t.state;
    auto read=[](){return SendMessageW(list,WM_GETFONT,0,0);};
    auto set=[](int index){
        auto font=WPARAM(GetStockObject(index));
        require(font!=0,"Stock font");
        SendMessageW(list,WM_SETFONT,font,FALSE);
        return LRESULT(font);
    };
    SendMessageW(list,WM_PAINT,0,0);
    for(auto count:{1097,6720,10142}){
        auto old=set(DEFAULT_GUI_FONT);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        require(p->categoryFill && p->opening && !p->font,"Unscoped font");
        require(read()==old && read()==old && p->fontHits==1,"First font");
        auto fresh=set(ANSI_FIXED_FONT);
        require(old!=fresh && read()==fresh && read()==fresh,"Stale font");
        SendMessageW(list,WM_SETTINGCHANGE,0,0);
        require(!p->font && read()==fresh,"Setting change");
        for(int i=0;i<count;++i)require(read()==fresh,"Wrong font during fill");
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        require(!p->font && !p->categoryFill && !p->opening && p->fontHits>=unsigned(count),"Leaked category");
        auto calls=p->queries;
        require(read()==fresh && p->queries==calls,"Read outside fill");
        std::cout<<count<<","<<calls<<","<<p->fontHits<<"\n";
    }
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    read();
    SendMessageW(list,WM_PAINT,0,0);
    require(!p->font && !p->opening && !p->categoryFill,"Font survived paint");
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    SetEnvironmentVariableW(L"SC2_V18_DATA_FILL",L"0");
}
void verifySnapshot(){
    // In-process controls only. Keep the two native passes over column zero
    // and check row identity after the worker result has become available.
    SetEnvironmentVariableW(L"SC2_V18_STABLE_HOST",L"1");
    SetEnvironmentVariableW(L"SC2_V17_WORKERS",L"16");
    SetEnvironmentVariableW(L"SC2_V18_SNAPSHOT",L"1");
    for(int count:{6720,10142}){
        Words rows;
        for(int i=0;i<count;++i)rows.push_back(L"Объект / "+std::to_wstring(i%2123));
        Notes reference{};
        for(unsigned arm:{0u,1u}){
            Table t(arm,2);
            SendMessageW(list,WM_SETREDRAW,FALSE,0);
            t.insert(count);
            notes={};
            for(int pass=0;pass<2;++pass)
                for(int i=0;i<count;++i)require(t.put(i,0,rows[i].c_str()),"Snapshot write");
            SendMessageW(list,WM_SETREDRAW,TRUE,0);
            if(!arm){reference=notes;continue;}
            require(notes.changing==reference.changing && notes.changed==reference.changed &&
                    notes.callback==reference.callback,"Snapshot notifications");
            auto pool=accel17::available();
            require(pool && pool->metrics().lanes<=16 && t.state->display.repeats==unsigned(count),"Pool or repeats");
            auto& data=t.state->display;
            for(int i=0;i<1000 && !data.prepared();++i)Sleep(1);
            auto result=data.verified(rows);
            require(result && result->first.size()==2123,"Snapshot not ready");
            for(int i=0;i<count;++i){
                LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;
                require(ListView_GetItem(list,&row) && row.lParam==i+10 && t.get(i,0)==rows[i] &&
                        result->group[i]==unsigned(i%2123),"Snapshot changed table");
            }
            std::cout<<count<<","<<data.repeats<<","<<notes.changing<<","<<notes.changed<<","
                     <<result->first.size()<<","<<pool->metrics().high<<"\n";
        }
    }
}
void verifyMetrics(){
    SetEnvironmentVariableW(L"SC2_V18_METRICS",L"1");
    Table t(1,3);
    auto meter=t.state->meter;
    require(bool(meter),"Missing metrics");
    using M=grid16::GridMeter;
    for(int pass=0;pass<2;++pass){
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        if(!pass)t.insert(4);
        for(int i=0;i<4;++i){
            require(t.put(i,0,L"primary") && t.put(i,1,L"other"),"Meter pass");
            RECT r{};require(ListView_GetItemRect(list,i,&r,LVIR_BOUNDS),"Item bounds");
            require(t.get(i,0)==L"primary" && t.get(i,1)==L"other","Changed labels");
        }
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        require(!meter->began && meter->data[M::Primary].calls==4 && meter->data[M::Other].calls==4 &&
                meter->data[M::Bounds].calls==4 && meter->data[M::Resize].calls==(pass?0:5),"Wrong bucket");
        t.put(0,0,L"outside");
        require(meter->data[M::Primary].calls==4,"Counted outside batch");
    }
    meter->begin();
    auto result=meter->forward(WM_GETFONT,0,[&]{
        return meter->forward(WM_GETFONT,0,[]{return LRESULT(19);});
    });
    require(result==19 && meter->nested==1 && meter->data[M::Font].calls==1,"Nested messages counted twice");
    meter->forward(LVM_GETITEMRECT,0,[&]{meter->begin();return 0;});
    require(!meter->data[M::Bounds].calls,"Stale duration retained");
    SetEnvironmentVariableW(L"SC2_V18_METRICS",L"0");
}
void bench(int n,int width,int pair,unsigned arm,const Words& labels){
    Table t(arm,width);
    auto start=Clock::now();
    unsigned probes=0,hits=0;
    double phase[2]{};
    for(int pass=0;pass<2;++pass){
        auto begin=Clock::now();
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        if(!pass)t.insert(n);
        for(int i=0;i<n;++i){
            for(int col=0;col<width;++col)
                require(t.put(i,col,labels[size_t(i)*width+col].c_str()),"Fill");
        }
        if(arm==2){probes+=t.state->hints->probes;hits+=t.state->hints->hits;}
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        phase[pass]=ms(begin);
    }
    auto elapsed=ms(start);
    auto before=notes;
    require(ListView_GetItemCount(list)==n && !IsWindowVisible(list),"Count");
    for(int i=0;i<n;++i){
        LVITEMW item{};item.mask=LVIF_PARAM;item.iItem=i;
        require(ListView_GetItem(list,&item) && item.lParam==i+10,"Identity");
        for(int col=0;col<width;++col)require(t.get(i,col)==labels[size_t(i)*width+col],"Mismatch");
    }
    std::cout<<n<<","<<width<<","<<pair<<","<<arm<<","<<phase[0]<<","<<phase[1]<<","<<elapsed
             <<","<<probes<<","<<hits<<","<<before.changing<<","<<before.changed<<"\n"<<std::flush;
}
}
int main(int argc,char** argv){
    try{
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_LISTVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"Control registration");
        SetEnvironmentVariableW(L"SC2_V16_CELLS",L"0");
        SetEnvironmentVariableW(L"SC2_V17_DATA_VISIBLE",L"1");
        SetEnvironmentVariableW(L"SC2_V18_SNAPSHOT",L"0");
        if(argc==2 && std::string(argv[1])=="--opening"){verifyOpening();return 0;}
        if(argc==2 && std::string(argv[1])=="--fill"){
            std::cout<<"rows,queries,hits\n";
            verifyFill();return 0;
        }
        if(argc==2 && std::string(argv[1])=="--snapshot"){
            std::cout<<"rows,repeats,changing,changed,groups,peak\n";
            verifySnapshot();return 0;
        }
        int pairs=argc==2?std::stoi(argv[1]):1;
        require(pairs>=0 && pairs<=30,"Expected 0 to 30 repetitions");
        verifyMetrics();
        auto a=verify(0),b=verify(2);
        for(auto v:{a,b})std::cerr<<"notifications "<<v.changing<<"/"<<v.changed<<" display "<<v.callback
                                  <<" accessibility "<<v.renamed<<"\n";
        require(a.changing==b.changing && a.changed==b.changed && a.callback==b.callback &&
                a.renamed==b.renamed,"Notification mismatch");
        std::cout<<"rows,columns,series,arm,first_ms,second_ms,total_ms,probes,hits,changing,changed\n";
        for(int n:{1097,6720,10142}){
            int width=n==6720?6:5;
            Words labels;
            for(int i=0;i<n;++i)for(int col=0;col<width;++col)
                labels.push_back(L"Объект / "+std::to_wstring(i)+L" #"+std::to_wstring(col));
            for(int i=0;i<pairs;++i)for(int k=0;k<3;++k)
                bench(n,width,i+1,unsigned((i+(i%2?2:1)*k)%3),labels);
        }
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
