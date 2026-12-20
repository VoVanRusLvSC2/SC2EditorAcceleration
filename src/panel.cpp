#include "session.hpp"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
enum Id {Map=10,Browse,Mode,First,Workers,Monitor,Launch,Note,Logs,Feature0=100};
HFONT normal=nullptr,headline=nullptr;
int dpi=96;
constexpr int featureRows=(int(std::size(features))+2)/3;
constexpr int extraHeight=featureRows>19?(featureRows-19)*15:0;
constexpr int panelHeight=576+extraHeight;
int px(int n){return MulDiv(n,dpi,96);}
HWND add(HWND parent,int id,const wchar_t* type,const wchar_t* text,DWORD style,int x,int y,int w,int h){
    auto child=CreateWindowExW(id==Map?WS_EX_CLIENTEDGE:0,type,text,WS_CHILD|WS_VISIBLE|style,
        px(x),px(y),px(w),px(h),parent,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
    if(!child)throw std::runtime_error("Cannot create control");
    SendMessageW(child,WM_SETFONT,WPARAM(id==1?headline:normal),TRUE);
    return child;
}
void dropdown(HWND parent,int id,int x,int w,const Words& labels,int selected){
    auto c=add(parent,id,WC_COMBOBOXW,L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,x,152,w,260);
    for(auto& text:labels)SendMessageW(c,CB_ADDSTRING,0,LPARAM(text.c_str()));
    SendMessageW(c,CB_SETCURSEL,selected,0);
}
int choice(HWND h,int id){return int(SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0));}
Preflight preparation;
bool checking=false;
void prepareForSelection(HWND h){
    auto mode=choice(h,Mode);
    bool needsModule=mode==3 || mode==4;
    if(mode==2){
        Plan p;
        if(GetWindowTextLengthW(GetDlgItem(h,Map)))p.map=L"selected";
        for(unsigned i=0;i<std::size(features);++i)
            if(IsDlgButtonChecked(h,Feature0+i)==BST_CHECKED)p.selected.insert(features[i].name);
        needsModule=p.extension();
    }
    if(!checking && needsModule && env(L"SC2_V18_STABLE_HOST")==L"1")
        preparation.start(editor());
    else preparation.cancel();
}
void refresh(HWND h){
    auto mode=choice(h,Mode);
    prepareForSelection(h);
    for(unsigned i=0;i<std::size(features);++i)EnableWindow(GetDlgItem(h,Feature0+i),mode==2);
    auto workers=GetDlgItem(h,Workers);
    #ifdef SC2_V19
    static int manual=3;
#else
    static int manual=1;
#endif
    if(IsWindowEnabled(workers))manual=choice(h,Workers);
    SendMessageW(workers,CB_SETCURSEL,mode==2?manual:(mode==3 || (mode==0 && W(release)!=L"0.18"))?3:mode==4?int(widths.size())-1:-1,0);
    EnableWindow(workers,mode==2);
    const wchar_t* notes[]={L"Сейчас Auto запускает штатный редактор. Испытания ускорений продолжаются.",
        L"Запуск без расширения. Подходит для сравнения.",
        L"Выберите функции. Для экспериментов используйте копию карты.",
        L"Восемь работников. Экспериментальные деревья и Data.",
        L"До 16 работников для Data. Параллельные подписи доступны в Experimental."};
    SetDlgItemTextW(h,Note,notes[mode]);
}
void initialize(HWND h){
    normal=CreateFontW(-px(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    headline=CreateFontW(-px(25),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    add(h,1,L"STATIC",L"SC2 Editor Acceleration",0,20,12,410,36);
    add(h,0,L"STATIC",(W(release)+L" Preview    /    C++ x64").c_str(),SS_RIGHT,425,20,270,24);
    add(h,0,L"STATIC",L"Карта или мод  ·  можно оставить пустым",0,20,57,680,23);
    add(h,Map,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,20,82,550,28);
    add(h,Browse,L"BUTTON",L"Выбрать…",WS_TABSTOP,580,80,115,32);
    Words labels;
    for(auto& m:modules)labels.emplace_back(m.name);
    add(h,0,L"STATIC",L"Первое окно карты",0,20,127,215,22);
    add(h,0,L"STATIC",L"Режим",0,265,127,175,22);
    add(h,0,L"STATIC",L"Работники",0,515,127,170,22);
    dropdown(h,First,20,220,labels,3);
    dropdown(h,Mode,265,225,modes,0);
    dropdown(h,Workers,515,180,widths,W(release)!=L"0.18"?3:1);
    add(h,Note,L"STATIC",L"",0,20,190,678,39);
    constexpr int featureHeight=std::size(features)>54?15:std::size(features)>51?16:std::size(features)>45?17:19;
    static_assert(230+featureRows*featureHeight<=518+extraHeight,"Feature grid overlaps footer");
    for(int i=0;i<int(std::size(features));++i){
        auto child=add(h,Feature0+i,L"BUTTON",features[i].title,BS_AUTOCHECKBOX|WS_TABSTOP,
                       20+228*(i%3),230+(i/3)*featureHeight,225,featureHeight);
        SendMessageW(child,BM_SETCHECK,0,0);
    }
    add(h,Monitor,L"BUTTON",L"Записать время отклика окон",BS_AUTOCHECKBOX|WS_TABSTOP,20,520+extraHeight,285,32);
    add(h,Logs,L"BUTTON",L"Папка замеров",WS_TABSTOP,344,518+extraHeight,153,36);
    add(h,Launch,L"BUTTON",L"Запустить",WS_TABSTOP|BS_DEFPUSHBUTTON,512,518+extraHeight,183,36);
    refresh(h);
}
void browse(HWND h){
    std::vector<wchar_t> path(32768);
    OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=h;
    dialog.lpstrFilter=L"StarCraft II\0*.SC2Map;*.SC2Mod\0\0";
    dialog.lpstrFile=path.data();dialog.nMaxFile=DWORD(path.size());
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
    if(GetOpenFileNameW(&dialog)){SetDlgItemTextW(h,Map,path.data());refresh(h);}
}
Plan selected;
bool launch=false;
bool controlsOK(HWND h){
    if(IsWindowVisible(h) || choice(h,Mode)!=0 || choice(h,First)!=3 ||
       choice(h,Workers)!=(W(release)!=L"0.18"?3:CB_ERR) || IsWindowEnabled(GetDlgItem(h,Workers)))return false;
    for(int mode=0;mode<int(modes.size());++mode){
        SendDlgItemMessageW(h,Mode,CB_SETCURSEL,mode,0);refresh(h);
        if(bool(IsWindowEnabled(GetDlgItem(h,Workers)))!=(mode==2))return false;
        if(mode==2 && choice(h,Workers)!=(W(release)!=L"0.18"?3:1))return false;
        if(mode>=3 && widths.at(choice(h,Workers))!=(mode==3?L"8":L"16"))return false;
        for(int i=0;i<int(std::size(features));++i){
            auto child=GetDlgItem(h,Feature0+i);
            if(!child || bool(IsWindowEnabled(child))!=(mode==2))return false;
            RECT r{};GetWindowRect(child,&r);
            RECT footer{};GetWindowRect(GetDlgItem(h,Monitor),&footer);
            if(r.right<=r.left || r.bottom<=r.top || r.bottom>footer.top)return false;
        }
    }
    return SendDlgItemMessageW(h,First,CB_GETCOUNT,0,0)==std::size(modules);
}
void submit(HWND h){
    Plan p;
    std::vector<wchar_t> path(32768);
    GetDlgItemTextW(h,Map,path.data(),int(path.size()));
    p.map=path.data();p.monitor=IsDlgButtonChecked(h,Monitor)==BST_CHECKED;
    p.module=modules[choice(h,First)].name;
    p.mode=modes.at(choice(h,Mode));
    if(p.mode==L"Experimental"){
        p.workers=std::stoi(widths.at(choice(h,Workers)));
        for(unsigned i=0;i<std::size(features);++i)
            if(IsDlgButtonChecked(h,Feature0+i)==BST_CHECKED)p.selected.insert(features[i].name);
    }
    p.validate();
    if(!p.selected.empty() && env(L"SC2_V18_STABLE_HOST")!=L"1"){
        MessageBoxW(h,L"Эксперименты приостановлены до подтверждения стабильности компьютера. Доступны Auto и Original.",
                    (W(release)+L" Preview").c_str(),MB_ICONINFORMATION);return;
    }
    if(!p.extension())preparation.cancel();
    selected=p;launch=true;DestroyWindow(h);
}
LRESULT CALLBACK window(HWND h,UINT message,WPARAM wp,LPARAM lp){
    try{
        switch(message){
        case WM_CREATE:initialize(h);return 0;
        case WM_COMMAND:
            if(LOWORD(wp)==Browse)browse(h);
            if((LOWORD(wp)==Map && HIWORD(wp)==EN_CHANGE) ||
               (LOWORD(wp)>=Feature0 && LOWORD(wp)<Feature0+std::size(features) && HIWORD(wp)==BN_CLICKED))
                prepareForSelection(h);
            if(LOWORD(wp)==Mode && HIWORD(wp)==CBN_SELCHANGE)refresh(h);
            if(LOWORD(wp)==Launch || LOWORD(wp)==IDOK)submit(h);
            if(LOWORD(wp)==IDCANCEL)DestroyWindow(h);
            if(LOWORD(wp)==Logs){
                auto dir=home()/L"observations";fs::create_directories(dir);
                ShellExecuteW(h,L"open",dir.c_str(),nullptr,nullptr,SW_SHOW);
            }
            return 0;
        case WM_DESTROY:PostQuitMessage(0);return 0;
        }
    }catch(const std::exception& e){
        if(!checking)MessageBoxA(h,e.what(),"SC2 Editor Acceleration",MB_ICONERROR);
        return message==WM_CREATE?-1:0;
    }
    return DefWindowProcW(h,message,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){
    auto started=app::Clock::now();
    try{
        int argc=0;auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
        if(!args)return 2;
        app::Words flags(args+1,args+argc);LocalFree(args);
        checking=flags==Words{L"--check-panel"};
        if(!flags.empty() && !checking)return app::run(app::parse(flags),started);
        SetProcessDPIAware();
        auto dc=GetDC(nullptr);dpi=GetDeviceCaps(dc,LOGPIXELSY);ReleaseDC(nullptr,dc);
        RECT desktop{};SystemParametersInfoW(SPI_GETWORKAREA,0,&desktop,0);
        dpi=std::min({dpi,int((desktop.bottom-desktop.top-60)*96/panelHeight),int((desktop.right-desktop.left-30)*96/715)});
        WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=window;cls.lpszClassName=L"SC2Acceleration018";
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.hbrBackground=HBRUSH(COLOR_BTNFACE+1);
        if(!RegisterClassW(&cls))return 2;
        DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
        RECT rect{0,0,px(715),px(panelHeight)};AdjustWindowRect(&rect,style,FALSE);
        HWND h=CreateWindowExW(WS_EX_CONTROLPARENT,cls.lpszClassName,(W(L"SC2 Editor Acceleration · ")+app::release+L" Preview").c_str(),
          style,CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,instance,nullptr);
        if(!h)return 2;
        if(checking){
            bool ok=controlsOK(h);
            DestroyWindow(h);DeleteObject(normal);DeleteObject(headline);
            return ok?0:4;
        }
        ShowWindow(h,SW_SHOWNORMAL);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0){
            if(!IsDialogMessageW(h,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        DeleteObject(normal);DeleteObject(headline);
        return launch?app::run(selected,app::Clock::now(),&preparation):0;
    }catch(const std::exception& e){if(!checking)MessageBoxA(nullptr,e.what(),"SC2 Editor Acceleration",MB_ICONERROR);return 2;}
}
