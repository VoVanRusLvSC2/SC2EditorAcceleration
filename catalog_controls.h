#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <cstdio>

// Shared by the launcher extension and the private Toolkit worker.
// All state is per control, owned by its UI thread.
namespace catalog {
static thread_local HWND lastTree=nullptr, lastTable=nullptr;

static void trace(HWND h, const char* event, size_t count=0, size_t detail=0) {
    wchar_t file[MAX_PATH]{};
    DWORD length=GetEnvironmentVariableW(L"SC2_CATALOG_LOG", file, MAX_PATH);
    if (!length || length>=MAX_PATH) return;
    FILE* log=nullptr;
    if (_wfopen_s(&log,file,L"a")) return;
    fprintf(log,"%llu %p %d %s %zu %zu\n",GetTickCount64(),h,GetDlgCtrlID(h),event,count,detail);
    fclose(log);
}

struct Row {
    LPARAM data;
    std::wstring cells[2];
};
struct Table {
    std::vector<Row> rows;
    bool pending=true;
    WNDPROC original=nullptr;

    int selectionMark=-1;
    size_t writes=0;

    // Filtering often removes almost every row, in descending order.
    // Preserve the owner's item-data lifetime even without native rows.
    LRESULT notifyRemoval(HWND h,int index) {
        NMLISTVIEW event{};
        event.hdr.hwndFrom=h;
        event.hdr.idFrom=static_cast<UINT_PTR>(GetDlgCtrlID(h));
        event.hdr.code=index<0 ? LVN_DELETEALLITEMS : LVN_DELETEITEM;
        event.iItem=index;
        if (index>=0) event.lParam=rows[index].data;
        return SendMessageW(GetParent(h),WM_NOTIFY,event.hdr.idFrom,reinterpret_cast<LPARAM>(&event));
    }

    void reset(HWND h) {
        if (rows.empty()) return;
        trace(h,"discard",rows.size(),writes);
        if (!notifyRemoval(h,-1)) {
            for (int i=static_cast<int>(rows.size())-1;i>=0;--i) notifyRemoval(h,i);
        }
        rows.clear();
        selectionMark=-1;
    }

    void show(HWND h) {
        if (!pending) return;
        pending=false;

        trace(h,"materializing",rows.size(),writes);
        ListView_SetItemCount(h,static_cast<int>(rows.size()));
        int index=0;
        for (auto& row : rows) {
            LVITEMW item{};
            item.mask=LVIF_PARAM|LVIF_TEXT;
            item.iItem=index;
            item.lParam=row.data;
            item.pszText=row.cells[0].data();
            if (ListView_InsertItem(h,&item)!=index) {
                trace(h,"insert-failed",index);
                break;
            }
            ListView_SetItemText(h,index,1,row.cells[1].data());
            ++index;
        }
        ListView_SetSelectionMark(h,selectionMark);
        if (index && GetEnvironmentVariableW(L"SC2_CATALOG_LOG",nullptr,0)) {
            int matched=0;
            for (int i : {0,index/2,index-1}) for(int col=0;col<2;++col) {
                wchar_t text[2048]{};
                ListView_GetItemText(h,i,col,text,2048);
                if (rows[i].cells[col]==text) ++matched;
            }
            trace(h,"checked-cells",matched,6);
        }
        trace(h,"materialized",index,ListView_GetItemCount(h));
        std::vector<Row>().swap(rows);

    }
};

static bool validText(LPWSTR text) {
    return text && text!=LPSTR_TEXTCALLBACKW;
}

static LRESULT CALLBACK tableProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    auto& table=*reinterpret_cast<Table*>(GetPropW(h,L"SC2AccelCatalogTable"));
    WNDPROC original=table.original;
    auto& rows=table.rows;

    if (msg==WM_NCDESTROY) {
        if (lastTable==h) lastTable=nullptr;
        SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
        RemovePropW(h,L"SC2AccelCatalogTable");
        delete &table;
        return CallWindowProcW(original,h,msg,wp,lp);
    }
    if (!table.pending) return CallWindowProcW(original,h,msg,wp,lp);
    if (msg==WM_DESTROY) {
        table.reset(h);
        table.pending=false;
    } else if ((msg==WM_SHOWWINDOW && wp) ||
        (msg==WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS*>(lp)->flags & SWP_SHOWWINDOW))) {
        trace(h,"switch",rows.size(),CallWindowProcW(original,h,LVM_GETITEMCOUNT,0,0));
        table.show(h);
    } else if (msg>=LVM_FIRST && msg<LVM_FIRST+256) {
        switch(msg) {
        case LVM_DELETEITEM: {
            if (wp>=rows.size()) return FALSE;
            int index=static_cast<int>(wp);
            if (rows.size()==1 || rows.size()%4096==0) trace(h,"remove",index,rows.size());
            table.notifyRemoval(h,index);
            rows.erase(rows.begin()+index);
            if (table.selectionMark==index) table.selectionMark=-1;
            else if (table.selectionMark>index) --table.selectionMark;
            return TRUE;
        }
        case LVM_DELETEALLITEMS:
            table.reset(h);
            return TRUE;
        case LVM_SETITEMCOUNT:
            if (wp<1000000) rows.reserve(wp);
            return TRUE;
        case LVM_GETITEMCOUNT:
            return rows.size();
        case LVM_INSERTITEMW: {
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (!item || item->mask!=LVIF_PARAM || static_cast<size_t>(item->iItem)>rows.size()) break;
            rows.insert(rows.begin()+item->iItem,Row{item->lParam,{}});
            if (table.selectionMark>=item->iItem) ++table.selectionMark;

            return item->iItem;
        }
        case LVM_GETITEMSTATE:
            if (wp<rows.size()) return 0;
            break;
        case LVM_SETITEMW:
        case LVM_GETITEMW: {
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (!item || static_cast<size_t>(item->iItem)>=rows.size() || static_cast<unsigned>(item->iSubItem)>1) break;
            auto& row=rows[item->iItem];
            if (msg==LVM_GETITEMW && item->mask==LVIF_PARAM) {
                item->lParam=row.data;
                return TRUE;
            }
            if (item->mask!=LVIF_TEXT || !validText(item->pszText)) break;
            auto& text=row.cells[item->iSubItem];
            if (msg==LVM_SETITEMW) {
                text=item->pszText;
                ++table.writes;
            } else {
                if (item->cchTextMax<=0) break;
                wcsncpy_s(item->pszText,item->cchTextMax,text.c_str(),_TRUNCATE);
            }
            return TRUE;
        }
        case LVM_SETITEMSTATE: {
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (item && !(item->state & item->stateMask) && (static_cast<int>(wp)==-1 || wp<rows.size())) return TRUE;

            break;
        }
        case LVM_SETSELECTIONMARK: {
            int before=table.selectionMark;
            table.selectionMark=static_cast<int>(lp);
            return before;
        }
        case LVM_GETSELECTIONMARK:
            return table.selectionMark;
        case LVM_GETSTRINGWIDTHW:
        case LVM_GETCOLUMNW:
        case LVM_GETHEADER:
        case LVM_GETCOLUMNWIDTH:
        case LVM_SETCOLUMNWIDTH:
        case LVM_GETEXTENDEDLISTVIEWSTYLE:
        case LVM_GETSELECTEDCOUNT:
        case LVM_GETIMAGELIST:
        case LVM_GETNEXTITEM:
            return CallWindowProcW(original,h,msg,wp,lp);
        default: break;
        }
        trace(h,"fallback",msg,wp);
        // Fall back before operations that require real native rows (e.g. sorting).
        table.show(h);
    }
    return CallWindowProcW(original,h,msg,wp,lp);
}

struct Branch {
    std::wstring text;
    int image=0,selected=0;
    bool icons=false;
};
struct Tree {
    HWND h;
    // Stable HTREEITEMs and editor-owned lParams are needed immediately for
    // filtering and selection. Only a collapsed node's presentation is deferred.
    std::unordered_map<HTREEITEM,Branch> pending;
    // Terrain has two hidden palettes whose root is expanded programmatically.
    bool hidden=false;
    void reveal(HTREEITEM first) {
        for(auto item=first;item;item=TreeView_GetNextSibling(h,item)) {
            bind(item);
            if (TreeView_GetItemState(h,item,TVIS_EXPANDED)&TVIS_EXPANDED)
                reveal(TreeView_GetChild(h,item));
        }
    }

    void visible() {
        if (!hidden) return;
        hidden=false;
        trace(h,"palette-show",pending.size());
        if (!pending.empty()) reveal(TreeView_GetRoot(h));
    }

    void bind(HTREEITEM item) {
        auto it=pending.find(item);
        if (it==pending.end()) return;
        auto branch=std::move(it->second);
        pending.erase(it);
        TVITEMW update{};
        update.hItem=item;
        update.mask=TVIF_TEXT;
        update.pszText=branch.text.data();
        if (branch.icons) {
            update.mask|=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            update.iImage=branch.image;
            update.iSelectedImage=branch.selected;
        }
        TreeView_SetItem(h,&update);
    }

    void expand(HTREEITEM parent) {
        if (hidden || !parent || pending.empty()) return;
        size_t before=pending.size();
        bind(parent);
        for (auto item=TreeView_GetChild(h,parent);item;item=TreeView_GetNextSibling(h,item)) bind(item);
        if (before!=pending.size()) trace(h,"branch",before-pending.size(),pending.size());
    }

    void erase(HTREEITEM item) {
        if (!item || item==TVI_ROOT) {
            pending.clear();
            return;
        }
        pending.erase(item);
        for (auto child=TreeView_GetChild(h,item);child;child=TreeView_GetNextSibling(h,child)) erase(child);
    }
};

static LRESULT CALLBACK treeOwner(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto* tree=reinterpret_cast<Tree*>(data);
    if (msg==WM_NOTIFY && lp) {
        auto* n=reinterpret_cast<NMTREEVIEWW*>(lp);
        if (n->hdr.hwndFrom==tree->h && (n->hdr.code==TVN_ITEMEXPANDINGW || n->hdr.code==TVN_ITEMEXPANDINGA)
            && (n->action&TVE_EXPAND)) tree->expand(n->itemNew.hItem);
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,treeOwner,id);
    return DefSubclassProc(h,msg,wp,lp);
}

static LRESULT CALLBACK treeProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& tree=*reinterpret_cast<Tree*>(data);
    if (msg==WM_NCDESTROY) {
        if (lastTree==h) lastTree=nullptr;
        RemoveWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h));
        RemoveWindowSubclass(h,treeProc,id);
        trace(h,"tree-end",tree.pending.size(),tree.hidden);
        delete &tree;
    } else if ((msg==WM_SHOWWINDOW && wp) || (msg==WM_WINDOWPOSCHANGING && lp &&
                (reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW)) || msg==WM_PAINT) {
        tree.visible();
    } else if (msg==TVM_INSERTITEMW && lp) {
        auto* src=reinterpret_cast<TVINSERTSTRUCTW*>(lp);
        auto parent=src->hParent;
        bool child=parent && parent!=TVI_ROOT;
        if (src->hInsertAfter==TVI_LAST && src->item.mask==TVIF_TEXT && validText(src->item.pszText) &&
            (tree.hidden || (child && !(TreeView_GetItemState(h,parent,TVIS_EXPANDED)&TVIS_EXPANDED)))) {
            Branch branch;
            branch.text=src->item.pszText;
            TVINSERTSTRUCTW insert{};
            insert.hParent=parent;
            insert.hInsertAfter=TVI_LAST;
            insert.item.mask=TVIF_TEXT;
            wchar_t empty[]=L"";
            insert.item.pszText=empty;
            auto result=DefSubclassProc(h,msg,wp,reinterpret_cast<LPARAM>(&insert));
            if (result) tree.pending.emplace(reinterpret_cast<HTREEITEM>(result),std::move(branch));
            return result;
        }
    } else if (msg==TVM_DELETEITEM) {
        if (!lp || reinterpret_cast<HTREEITEM>(lp)==TVI_ROOT)
            trace(h,"reset",tree.pending.size(),tree.hidden);
        tree.erase(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_EXPAND && (wp&TVE_EXPAND)) {
        tree.expand(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_SORTCHILDREN) {
        // The common control compares its own label storage.
        auto parent=reinterpret_cast<HTREEITEM>(lp);
        if (!parent || parent==TVI_ROOT) {
            for (auto item=TreeView_GetRoot(h);item;item=TreeView_GetNextSibling(h,item)) tree.bind(item);
        } else {
            for (auto item=TreeView_GetChild(h,parent);item;item=TreeView_GetNextSibling(h,item)) tree.bind(item);
        }
    } else if (msg==TVM_SELECTITEM || msg==TVM_ENSUREVISIBLE) {
        tree.bind(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_MAPHTREEITEMTOACCID) {
        tree.bind(reinterpret_cast<HTREEITEM>(wp));
    } else if ((msg==TVM_SETITEMA || msg==TVM_GETITEMA) && lp) {
        tree.bind(reinterpret_cast<TVITEMA*>(lp)->hItem);
    } else if (msg==TVM_GETITEMRECT && lp) {
        auto item=*reinterpret_cast<HTREEITEM*>(lp);
        if (tree.pending.count(item)) return FALSE;
    } else if ((msg==TVM_GETITEMW || msg==TVM_SETITEMW) && lp) {
        auto& item=*reinterpret_cast<TVITEMW*>(lp);
        if (msg==TVM_SETITEMW && (item.mask&TVIF_STATE) &&
            (item.stateMask&item.state&TVIS_EXPANDED)) tree.expand(item.hItem);
        if (!(item.mask&(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE))) return DefSubclassProc(h,msg,wp,lp);
        auto it=tree.pending.find(item.hItem);
        if (it!=tree.pending.end()) {
            auto& branch=it->second;
            if (item.mask==TVIF_TEXT && validText(item.pszText)) {
                if (msg==TVM_SETITEMW) {
                    branch.text=item.pszText;

                } else if (item.cchTextMax>0) wcsncpy_s(item.pszText,item.cchTextMax,branch.text.c_str(),_TRUNCATE);
                return TRUE;
            }
            if (item.mask==(TVIF_IMAGE|TVIF_SELECTEDIMAGE)) {
                if (msg==TVM_SETITEMW) {
                    branch.image=item.iImage;
                    branch.selected=item.iSelectedImage;
                    branch.icons=true;
                    return TRUE;
                }
                if (branch.icons) {
                    item.iImage=branch.image;
                    item.iSelectedImage=branch.selected;
                    return TRUE;
                }
            }
            if (item.mask&(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE)) tree.bind(item.hItem);
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static void observe(const CWPSTRUCT& m) {
    if (m.message!=TVM_INSERTITEMW && m.message!=LVM_SETITEMCOUNT && m.message!=LVM_INSERTITEMW) return;
    static const bool enabled=[] {
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(L"SC2_ACCEL_CATALOG",flag,2)!=1 || flag[0]!=L'0';
    }();
    if (!enabled) return;
    HWND h=m.hwnd;
    if (!h || h==lastTree || h==lastTable) return;
    auto id=GetDlgCtrlID(h);
    if (id!=25 && id!=26 && id!=1442 && id!=1642) return;
    bool list=id==26;
    if (list==(m.message==TVM_INSERTITEMW)) return;
    if (GetPropW(h,L"SC2AccelIgnore")) return;
    DWORD_PTR data=0;
    if (list ? GetPropW(h,L"SC2AccelCatalogTable")!=nullptr : GetWindowSubclass(h,treeProc,1,&data)) return;
    wchar_t cls[64]{};
    GetClassNameW(h,cls,64);
    if (_wcsicmp(cls,list?WC_LISTVIEWW:WC_TREEVIEWW)) return;
    auto style=GetWindowLongW(h,GWL_STYLE);
    struct Signature {
        bool assets=false, table=false, edit=false, add=false, viewport=false, terrain=false;
    } signature;
    EnumChildWindows(GetAncestor(h,GA_ROOT),[](HWND child,LPARAM data)->BOOL {
        auto& controls=*reinterpret_cast<Signature*>(data);
        auto id=GetDlgCtrlID(child);
        wchar_t cls[64]{};
        GetClassNameW(child,cls,64);
        if (id==25 && !_wcsicmp(cls,WC_TREEVIEWW)) controls.assets=true;
        if (id==26 && !_wcsicmp(cls,WC_LISTVIEWW)) controls.table=true;
        if (id==38 && !_wcsicmp(cls,L"Button")) controls.add=true;
        if (id==40 && !_wcsicmp(cls,L"Edit")) controls.edit=true;
        if (id==22 && !_wcsicmp(cls,L"GfxViewClass")) controls.viewport=true;
        if ((id==1442||id==1642) && !_wcsicmp(cls,WC_TREEVIEWW)) controls.terrain=true;
        return TRUE;
    },reinterpret_cast<LPARAM>(&signature));
    bool scene=signature.assets && signature.table && signature.edit && signature.add;
    bool terrain=signature.assets && signature.terrain;
    trace(h,"signature",signature.assets+signature.table*2+signature.edit*4+signature.add*8+signature.viewport*16+signature.terrain*32,style);
    if ((!scene && !terrain) || (list && !scene)) {
        SetPropW(h,L"SC2AccelIgnore",HANDLE(1));
        return;
    }
    if (list) {
        // A visible, sorted or already populated list must remain entirely native.
        if ((style&(WS_VISIBLE|LVS_OWNERDATA|LVS_SORTASCENDING|LVS_SORTDESCENDING)) ||
            (style&LVS_TYPEMASK)!=LVS_REPORT || ListView_GetItemCount(h)!=0) {
            SetPropW(h,L"SC2AccelIgnore",HANDLE(1));
            return;
        }
        auto table=std::make_unique<Table>();
        if (!SetPropW(h,L"SC2AccelCatalogTable",table.get())) return;
        table->original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(tableProc)));
        if (!table->original) RemovePropW(h,L"SC2AccelCatalogTable");
        else {
            table.release();
            lastTable=h;
            trace(h,"attached-list",style,ListView_GetItemCount(h));
        }
    } else {
        auto tree=std::make_unique<Tree>();
        tree->h=h;
        tree->hidden=terrain && id!=25 && !(style&WS_VISIBLE);
        auto ref=reinterpret_cast<DWORD_PTR>(tree.get());
        if (!SetWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h),ref)) return;
        if (!SetWindowSubclass(h,treeProc,1,ref)) {
            RemoveWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h));
            return;
        }
        tree.release();
        lastTree=h;
        trace(h,"attached-tree",style);
    }
}
}
