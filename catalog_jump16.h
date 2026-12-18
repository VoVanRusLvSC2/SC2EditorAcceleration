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
#ifdef SC2_V18
    std::shared_ptr<const accel17::DataCatalogIndex17> display;
    ULONGLONG nextPoll=0;
    unsigned lag=0;
#endif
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
        if(ListView_GetItemCount(table)!=count)return false;
#ifdef SC2_V18
        if(auto grid=reinterpret_cast<grid16::Grid*>(GetPropW(table,grid16::prop))){
            if(grid->capture){
                display=grid->display.verified(rows);
                if(display)catalog::sessionMark("display18-verified",count,display->byName.size());
                // Only search unique keys when there is meaningful repetition.
                if(display && display->byName.size()*2>rows.size())display.reset();
            }
        }
#endif
        return true;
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
#ifdef SC2_V17
    using Names=std::vector<std::wstring>;
    std::shared_ptr<const Names> names;
    accel17::Epoch version;
    using Matches=std::vector<int>;
    std::future<Matches> pending;
    std::vector<std::future<Matches>> extra;
    // The modal dialog owns an immutable snapshot. Reuse an earlier
    // substring result only if the new literal extends the previous one.
    std::shared_ptr<const Matches> candidates;
    std::wstring previous,current;
    static constexpr UINT_PTR timer=1703;
    void cancel(HWND box){
        KillTimer(box,timer);
        if(version)++*version;
        pending={};
        extra.clear();current.clear();
    }
    void request(HWND box){
        cancel(box);
        wchar_t query[129]{};
        GetDlgItemTextW(box,161,query,_countof(query));
        if(*query && rows.size()>=2048 && accel17::option(L"SC2_V17_JUMP")){
            try{
                if(!names){
                    auto copy=std::make_shared<Names>();
                    copy->reserve(rows.size());
                    for(auto& row:rows)copy->push_back(row.name);
                    names=std::move(copy);
                }
                if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
                accel17::Ticket ticket{version,version->load()};
                if(auto pool=accel17::runtime()){
                    current=query;
                    // Reuse is safe for exact UTF-16 prefix extension. Avoid
                    // splitting a surrogate pair at the old string boundary.
                    auto limit=(candidates && !previous.empty() &&
                                !(previous.back()>=0xd800 && previous.back()<=0xdbff) &&
                                current.compare(0,previous.size(),previous)==0)?candidates:nullptr;
                    const size_t count=limit?limit->size():names->size();
                    accel17::samplePressure(*pool);
#ifdef SC2_V18
                    if(display && !limit){
                        pending=pool->submit(ticket,true,[data=display,text=current,ticket]{
                            Matches result;
                            for(auto& entry:data->byName){
                                if(ticket.stale())break;
                                if(!entry.first.empty() && FindStringOrdinal(FIND_FROMSTART,entry.first.c_str(),-1,
                                         text.c_str(),-1,TRUE)>=0)
                                    for(auto i:entry.second)result.push_back(int(i));
                            }
                            std::sort(result.begin(),result.end());
                            return result;
                        });
                    }else if(count>=512 && accel17::option(L"SC2_V17_DATA_PARALLEL")){
                        pending=pool->blocks(ticket,true,count,256,
                            [data=names,text=current,limit](size_t first,size_t end){
                                Matches matches;
                                for(auto j=first;j<end;++j){
                                    int i=limit?(*limit)[j]:int(j);
                                    auto& name=(*data)[i];
                                    if(!name.empty() && FindStringOrdinal(FIND_FROMSTART,name.c_str(),-1,
                                        text.c_str(),-1,TRUE)>=0)matches.push_back(i);
                                }
                                return matches;
                            },[](std::vector<Matches> chunks){
                                Matches result;
                                size_t n=0;
                                for(auto& c:chunks)n+=c.size();
                                result.reserve(n);
                                for(auto& c:chunks)result.insert(result.end(),c.begin(),c.end());
                                return result;
                            });
                    }else
#endif
                    {
                    unsigned parts=accel17::option(L"SC2_V17_DATA_PARALLEL")?
                        (std::min)({4u,accel17::workers(),1u+unsigned(count/2048)}):1;
                    for(unsigned k=0;k<parts;++k){
                        auto job=pool->submit(ticket,true,[data=names,text=current,ticket,limit,
                                            first=count*k/parts,end=count*(k+1)/parts]{
                            Matches matches;
                            for(auto j=first;j<end;++j){
                                if(!(j%128) && ticket.stale())break;
                                int i=limit?(*limit)[j]:int(j);
                                auto& name=(*data)[i];
                                if(!name.empty() && FindStringOrdinal(FIND_FROMSTART,name.c_str(),-1,
                                        text.c_str(),-1,TRUE)>=0)matches.push_back(i);
                            }
                            return matches;
                        });
                        if(!job.valid()){cancel(box);break;}
                        if(!k)pending=std::move(job);
                        else extra.push_back(std::move(job));
                    }
                    }
                    if(pending.valid() && SetTimer(box,timer,10,nullptr)){
#ifdef SC2_V18
                        lag=0;nextPoll=GetTickCount64()+10;
#endif
                        EnableWindow(GetDlgItem(box,IDOK),FALSE);
                        SendDlgItemMessageW(box,162,LB_RESETCONTENT,0,0);
                        SetDlgItemTextW(box,163,russian?L"Поиск…":L"Searching…");
                        return;
                    }
                }
            }catch(...){}
            cancel(box);
        }
        filter(box);
    }
    void receive(HWND box){
#ifdef SC2_V18
        auto now=GetTickCount64();
        if(nextPoll && now>nextPoll)
            lag=(std::max)(lag,unsigned((std::min)(now-nextPoll,60000ull)));
        nextPoll=now+10;
#endif
        if(!pending.valid() || pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        for(auto& job:extra)if(job.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        KillTimer(box,timer);
#ifdef SC2_V18
        if(lag>50)if(auto pool=accel17::runtime())pool->adapt(0,lag,false,false);
        if(accel17::option(L"SC2_V18_METRICS"))catalog::sessionMark("jump18-poll-lag-ms",int(lag));
#endif
        try{
            auto result=std::make_shared<Matches>(pending.get());
            for(auto& job:extra){
                auto slice=job.get();
                result->insert(result->end(),slice.begin(),slice.end());
            }
            extra.clear();
            if(accel17::option(L"SC2_V17_DATA_INDEX")){
                previous=current;candidates=result;
            }
            filter(box,result.get());
        }catch(...){cancel(box);filter(box);}
    }
#endif
    void filter(HWND dialog,const std::vector<int>* found=nullptr){
        wchar_t text[129]{},status[90]{};
        GetDlgItemTextW(dialog,161,text,_countof(text));
        HWND box=GetDlgItem(dialog,162);
        SendMessageW(box,WM_SETREDRAW,FALSE,0);
        SendMessageW(box,LB_RESETCONTENT,0,0);
        int matches=0,exact=-1;
        const int count=found?int(found->size()):int(rows.size());
        if(*text)for(int j=0;j<count;++j){
            int i=found?(*found)[j]:j;
            auto& row=rows[i];
            if(!found && (row.name.empty() || FindStringOrdinal(FIND_FROMSTART,row.name.c_str(),-1,
                                                      text,-1,TRUE)<0))continue;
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
#ifdef SC2_V17
    if(p && m==WM_DESTROY)p->cancel(w);
    if(p && m==WM_TIMER && wp==Search::timer){p->receive(w);return TRUE;}
#endif
    if(!p || m!=WM_COMMAND)return FALSE;
    if(LOWORD(wp)==161 && HIWORD(wp)==EN_CHANGE){
#ifdef SC2_V17
        p->request(w);
#else
        p->filter(w);
#endif
        return TRUE;
    }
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
