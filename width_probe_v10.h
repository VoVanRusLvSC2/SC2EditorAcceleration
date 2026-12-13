// This UI-thread-owned memory DC never retains the control's font selected.
// Ineligible labels and mismatched or unavailable fonts use the ListView.
struct WidthProbe {
    HDC dc=nullptr;
    HFONT font=nullptr;
    bool blocked=false, acquiring=false;
    unsigned confirmations=0;
    size_t beyond=0;
    WidthProbe()=default;
    WidthProbe(const WidthProbe&)=delete;
    WidthProbe& operator=(const WidthProbe&)=delete;
    ~WidthProbe() {reset();}
    static bool enabled(){
        static const bool allow=[]{
            wchar_t value[2]{};
            return GetEnvironmentVariableW(L"SC2_ACCEL_MEASURE_DC",value,2)!=1 || value[0]!=L'0';
        }();
        return allow;
    }
    void reset() {
        if(dc) DeleteDC(dc);
        dc=nullptr;
        font=nullptr;
        blocked=false;
        confirmations=0;
    }
    int extent(HWND h,const wchar_t* text,size_t length,unsigned long long generation,
               const unsigned long long& epoch) {
        if(!length || blocked || acquiring || !enabled()) return -1;
        for(size_t i=0;i<length;++i) {
            unsigned ch=text[i];
            if(ch<32 || (ch>126 && (ch<0x400 || ch>0x4ff))) return -1;
        }
        if(!dc) {
            struct Guard {
                bool& flag;
                explicit Guard(bool& value):flag(value){flag=true;}
                ~Guard(){flag=false;}
            } guard(acquiring);
            auto current=reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0));
            if(epoch!=generation || !IsWindow(h)) return -1;
            LOGFONTW spec{};
            if(!current || GetObjectW(current,sizeof(spec),&spec)!=sizeof(spec) ||
               spec.lfEscapement || spec.lfOrientation || spec.lfFaceName[0]==L'@') {
                blocked=true;
                return -1;
            }
            HDC screen=GetDC(h);
            if(!screen) return -1;
            auto next=CreateCompatibleDC(screen);
            ReleaseDC(h,screen);
            if(epoch!=generation) {if(next) DeleteDC(next);return -1;}
            if(!next) {blocked=true;return -1;}
            dc=next;
            font=current;
        }
        auto original=SelectObject(dc,font);
        if(!original || original==HGDI_ERROR) {blocked=true;return -1;}
        SIZE result{};
        auto ok=GetTextExtentPoint32W(dc,text,int(length),&result);
        auto restored=SelectObject(dc,original);
        if(!restored || restored==HGDI_ERROR) {reset();blocked=true;return -1;}
        return ok ? result.cx : -1;
    }
};
