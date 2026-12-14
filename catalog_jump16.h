#pragma once
// Ctrl + right-click on the Data name filter. All list access is on the
// controller's thread. No filter edits, worker pointers or cross-dialog cache.
namespace jump16 {
struct Row {
    std::wstring name;
    LPARAM key=0;
};
struct Search {
    HWND table;
    std::vector<Row> rows;
    bool russian;
    static bool read(HWND table,int index,Row& row){
        wchar_t label[512]{};
        LVITEMW value{};
        value.mask=LVIF_TEXT|LVIF_PARAM;
        value.iItem=index;
        value.pszText=label;value.cchTextMax=_countof(label);
        if(!ListView_GetItem(table,&value) || value.pszText!=label ||
           wcsnlen_s(label,_countof(label))>=_countof(label)-1)return false;
        row.name.assign(label);
        row.key=value.lParam;
        return true;
    }
    bool load(){
        int count=ListView_GetItemCount(table);
        if(count<1 || count>50000 || ListView_GetSelectedCount(table)>1 ||
           (GetWindowLongW(table,GWL_STYLE)&LVS_OWNERDATA) ||
           ListView_GetEditControl(table))return false;
        rows.resize(count);
        for(int i=0;i<count;++i)if(!read(table,i,rows[i]))return false;
        return ListView_GetItemCount(table)==count;
    }
    bool valid(int i)const{
        Row now;
        return unsigned(i)<rows.size() && IsWindow(table) &&
            ListView_GetItemCount(table)==int(rows.size()) &&
            read(table,i,now) && now.key==rows[i].key && now.name==rows[i].name;
    }
    bool choose(int i)const{
        if(!valid(i) || ListView_GetEditControl(table) || ListView_GetSelectedCount(table)>1)return false;
        int old=ListView_GetNextItem(table,-1,LVNI_SELECTED);
        if(old>=0 && old!=i && !(GetWindowLongW(table,GWL_STYLE)&LVS_SINGLESEL)){
            ListView_SetItemState(table,old,0,LVIS_SELECTED);
            if(!valid(i) || ListView_GetSelectedCount(table))return false;
        }
        auto both=LVIS_SELECTED|LVIS_FOCUSED;
        ListView_SetItemState(table,i,both,both);
        if(!valid(i) || ListView_GetSelectedCount(table)!=1 ||
           !ListView_GetItemState(table,i,LVIS_SELECTED))return false;
        ListView_SetSelectionMark(table,i);
        ListView_EnsureVisible(table,i,FALSE);
        return true;
    }
    void filter(HWND dialog){
        wchar_t text[129]{},status[90]{};
        GetDlgItemTextW(dialog,161,text,_countof(text));
        HWND box=GetDlgItem(dialog,162);
        SendMessageW(box,WM_SETREDRAW,FALSE,0);
        SendMessageW(box,LB_RESETCONTENT,0,0);
        int matches=0,exact=-1;
        if(*text)for(int i=0;i<int(rows.size());++i){
            auto& row=rows[i];
            if(row.name.empty() || FindStringOrdinal(FIND_FROMSTART,row.name.c_str(),-1,
                                                      text,-1,TRUE)<0)continue;
            ++matches;
            if(matches>200)continue;
            auto n=SendMessageW(box,LB_ADDSTRING,0,LPARAM(row.name.c_str()));
            if(n<0 || SendMessageW(box,LB_SETITEMDATA,n,i)==LB_ERR)break;
            if(exact<0 && CompareStringOrdinal(row.name.c_str(),-1,text,-1,TRUE)==CSTR_EQUAL)exact=int(n);
        }
        auto shown=int(SendMessageW(box,LB_GETCOUNT,0,0));
        if(shown>0)SendMessageW(box,LB_SETCURSEL,exact<0?0:exact,0);
        SendMessageW(box,WM_SETREDRAW,TRUE,0);
        InvalidateRect(box,nullptr,TRUE);
        EnableWindow(GetDlgItem(dialog,IDOK),shown>0);
        if(*text)swprintf_s(status,russian?L"Показано %d из %d":L"Showing %d of %d",shown,matches);
        else swprintf_s(status,russian?L"Строк в списке: %d":L"Rows in list: %d",int(rows.size()));
        SetDlgItemTextW(dialog,163,status);
    }
};
static INT_PTR CALLBACK dialog(HWND w,UINT m,WPARAM wp,LPARAM lp){
    auto* p=reinterpret_cast<Search*>(GetWindowLongPtrW(w,DWLP_USER));
    if(m==WM_INITDIALOG){
        p=reinterpret_cast<Search*>(lp);
        SetWindowLongPtrW(w,DWLP_USER,lp);
        if(p->russian){
            SetWindowTextW(w,L"Data · Быстрый переход");
            SetDlgItemTextW(w,IDOK,L"Перейти");
            SetDlgItemTextW(w,IDCANCEL,L"Отмена");
        }
        SendDlgItemMessageW(w,161,EM_SETLIMITTEXT,128,0);
        p->filter(w);
        return TRUE;
    }
    if(!p || m!=WM_COMMAND)return FALSE;
    if(LOWORD(wp)==161 && HIWORD(wp)==EN_CHANGE){p->filter(w);return TRUE;}
    if(LOWORD(wp)==IDCANCEL){EndDialog(w,0);return TRUE;}
    if(LOWORD(wp)==IDOK || (LOWORD(wp)==162 && HIWORD(wp)==LBN_DBLCLK)){
        auto n=SendDlgItemMessageW(w,162,LB_GETCURSEL,0,0);
        if(n!=LB_ERR){
            auto index=SendDlgItemMessageW(w,162,LB_GETITEMDATA,n,0);
            if(index>=0 && index<INT_PTR(p->rows.size()))EndDialog(w,index+1);
        }
        return TRUE;
    }
    return FALSE;
}
static LRESULT CALLBACK edit(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR tag,DWORD_PTR){
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,edit,tag);
    if(m==WM_RBUTTONDOWN && wp==(MK_CONTROL|MK_RBUTTON)){
        catalog::sessionMark("jump16-request",18);
        HWND parent=GetParent(h),table=GetDlgItem(parent,1025);
        HMODULE module=nullptr;
        if(parent && GetDlgItem(parent,18)==h && table && IsWindowVisible(table) &&
           IsWindowEnabled(table) && IsWindowEnabled(parent) &&
           GetWindowThreadProcessId(table,nullptr)==GetCurrentThreadId() &&
           GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(&edit),&module)){
            try{
                wchar_t title[32]{};
                GetWindowTextW(parent,title,_countof(title));
                Search s{table,{},!wcsncmp(title,L"Данные",6)};
                if(s.load()){
                    catalog::sessionMark("jump16-snapshot",int(s.rows.size()));
                    auto result=DialogBoxParamW(module,MAKEINTRESOURCEW(160),parent,dialog,LPARAM(&s));
                    catalog::sessionMark("jump16-close",result>0?1:0,result<0?GetLastError():0);
                    if(result>0 && IsWindow(parent) && GetDlgItem(parent,1025)==table &&
                       IsWindowVisible(table) && IsWindowEnabled(table) && s.choose(int(result-1)))
                        SetFocus(table);
                    if(result>=0)return 0;
                }
            }catch(const std::bad_alloc&){return 0;}
        }
    }
    return DefSubclassProc(h,m,wp,lp);
}
static void attach(HWND frame){
    auto search=GetDlgItem(frame,18);
    if(search && GetWindowThreadProcessId(search,nullptr)==GetCurrentThreadId() &&
       catalog::feature(L"SC2_V16_JUMP") && SetWindowSubclass(search,edit,161,0))
        catalog::sessionMark("jump16-ready",18);
}
}
