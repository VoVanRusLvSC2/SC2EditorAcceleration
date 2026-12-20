#pragma once
#include "catalog_grid16.h"
#ifdef SC2_V20
#include "column020.h"
#include "tree020.h"
#endif
#include "catalog_jump16.h"
#include "catalog_opening16.h"
#include "catalog_links16.h"
#ifdef SC2_V17
#include "catalog_tree17.h"
#endif
namespace first16 {
static thread_local HHOOK hook=nullptr;
static thread_local HWND candidate=nullptr;
static thread_local DWORD tick=0;
static bool is(HWND root,int id,LPCWSTR type){
    wchar_t cls[64]{};
    auto h=GetDlgItem(root,id);
    return h && GetClassNameW(h,cls,64) && !_wcsicmp(cls,type);
}
static bool optedIn(LPCWSTR variable){
    wchar_t text[2]{};
    return GetEnvironmentVariableW(variable,text,2)==1 && text[0]==L'1';
}
static bool readyGrid(HWND root,bool early=false){
    if(!root || !catalog::feature(L"SC2_V16_GRID") || !catalog::feature(L"SC2_V11_DATA") ||
       !catalog::feature(L"SC2_ACCEL_DATA") || !catalog::feature(L"SC2_ACCEL_CATALOG"))return false;
    auto h=GetDlgItem(root,1025);
    if(!h || GetPropW(h,grid16::prop))return h!=nullptr;
    if(GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId() ||
       GetParent(h)!=root || !is(root,1025,WC_LISTVIEWW))return false;
    if(!is(root,18,L"Edit") || !is(root,2020,L"Edit") || !GetDlgItem(root,13) ||
       !is(root,2025,WC_LISTVIEWW) || !is(root,2026,WC_LISTVIEWW))return false;
    if(early && (IsWindowVisible(h) || ListView_GetItemCount(h)!=0))return false;
    bool first=early && optedIn(L"SC2_V16_FIRST_GRID");
#ifdef SC2_V20
    if(optedIn(L"SC2_V20_COLUMN")){
        if(opening020::ColumnBinding::attached(h))return false;
        if(!opening020::Column::supported(h) || !opening020::ColumnBinding::install(h))return false;
        catalog::sessionMark("column20-attached",1025,first?1:0);
        return true;
    }
#endif
    if(!grid16::attach(h,first))return false;
    jump16::attach(root);
    catalog::sessionMark("grid16-attached",1025,first?1:0);
    return true;
}
// During CBT creation the new child may not yet be a member of its parent.
// The recorded Data order includes list 2026 followed by 2023 and 2022.
// Check only previously created siblings. No callback on every sent message.
[[maybe_unused]] static void sibling(HWND parent,UINT_PTR id){
    if(!parent || (id!=2023 && id!=2022 && id!=2029 && id!=1030))return;
    if(!optedIn(L"SC2_V16_FIRST_GRID") || GetWindowThreadProcessId(parent,nullptr)!=GetCurrentThreadId() ||
       GetAncestor(parent,GA_ROOT)!=parent)return;
#ifdef SC2_V17
    // Blizzard can populate the menu after creating the report. Require
    // the complete sibling signature, GUI thread, hidden state and zero rows.
    auto table=GetDlgItem(parent,1025);
    if(!table || GetPropW(table,grid16::prop))return;
#ifdef SC2_V18
    // A verified, empty, hidden report is enough. Do not scan the menu or
    // enumerate every sibling twice. A later sibling may complete the shape.
    if(optedIn(L"SC2_V18_DATA_LOCAL")){
        if(readyGrid(parent,true)){
            catalog::sessionMark("grid18-local",1025,id);
            command16::attach(parent);
        }
        return;
    }
#endif
    unsigned shape=(command16::modules(parent)?1u:0u) | (is(parent,18,L"Edit")?2u:0u) |
        (is(parent,2020,L"Edit")?4u:0u) | (GetDlgItem(parent,13)?8u:0u) |
        (is(parent,2025,WC_LISTVIEWW)?16u:0u) | (is(parent,2026,WC_LISTVIEWW)?32u:0u) |
        (IsWindowVisible(table)?64u:0u);
    catalog::sessionMark("grid17-signature",int(id),shape);
    if(!(shape&1) && ((shape&126)!=62 || !is(parent,1025,WC_LISTVIEWW)))return;
#else
    if(!command16::modules(parent))return;
#endif
    readyGrid(parent,true);
}
static LRESULT CALLBACK begin(int c,WPARAM wp,LPARAM lp){
    if(c==HC_ACTION && hook && lp){
        const auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
        bool disable=m.message==WM_SETREDRAW && !m.wParam && m.hwnd==candidate && GetDlgCtrlID(m.hwnd)==1025 &&
            GetDlgItem(GetAncestor(m.hwnd,GA_ROOT),2026);
        if(disable || (m.hwnd==candidate && (m.message==TVM_INSERTITEMW || m.message==LVM_SETITEMCOUNT || m.message==WM_NCDESTROY)) || GetTickCount()-tick>8000){
            UnhookWindowsHookEx(hook);hook=nullptr;
            int id=GetDlgCtrlID(m.hwnd);
            auto root=GetAncestor(m.hwnd,GA_ROOT);
            if(m.hwnd==candidate && root && GetDlgItem(root,id)==m.hwnd &&
               GetWindowThreadProcessId(root,nullptr)==GetCurrentThreadId()){
                command16::attach(root);
                if(m.message==TVM_INSERTITEMW && m.lParam && id==18 && is(root,18,WC_TREEVIEWW)){
                    bool layout=is(root,19,L"Scintilla") && is(root,15,L"Edit") && is(root,16,L"ComboBox");
                    bool triggers=is(root,28,WC_TREEVIEWW) && is(root,38,WC_TREEVIEWW);
                    auto& x=*reinterpret_cast<const TVINSERTSTRUCTW*>(m.lParam);
                    catalog::sessionMark("opening16-profile",int(layout)+2*int(triggers),!x.hInsertAfter?0:x.hInsertAfter==TVI_LAST?1:2);
                    if(layout!=triggers && ((layout && catalog::feature(L"SC2_ACCEL_UI") && catalog::feature(L"SC2_V11_UI")) ||
                       (triggers && catalog::feature(L"SC2_ACCEL_TRIGGERS") && catalog::feature(L"SC2_V11_TRIGGERS")))){
#ifdef SC2_V17
                        if(tree17::enabled(layout)){
                            tree17::attach(m.hwnd,layout);
#ifdef SC2_V19
                            if(triggers && optedIn(L"SC2_V19_OPENING") && optedIn(L"SC2_V17_TRIGGER_INDEX")){
                                // All three sibling classes and the root were checked above.
                                // Never retrofit an index onto a populated tree.
                                for(int child:{28,38}){
                                    auto siblingTree=GetDlgItem(root,child);
                                    if(siblingTree && GetParent(siblingTree)==root)
                                        tree17::attach(siblingTree,false);
                                }
                            }
#endif
                        }
                        else
#endif
                        if(optedIn(L"SC2_V16_LINKS")){
                            if(links16::attach(m.hwnd))catalog::sessionMark("links16-attached",layout?1:2);
                        }else if(catalog::feature(L"SC2_V16_TREE") && opening16::attach(m.hwnd))
                            catalog::sessionMark("opening16-attached",layout?1:2);
                    }
                }
                if(id==1025 && (disable || m.message==LVM_SETITEMCOUNT))readyGrid(root,true);
            }
        }
    }
    return CallNextHookEx(nullptr,c,wp,lp);
}
#if defined(SC2_V18) && defined(SC2_SCENE15)
// The CBT callback already tells us which child is being created. Observe
// only its first insertion. An idle or unrelated tree with the same control
// ID must not intercept every SendMessage on the editor thread.
static LRESULT CALLBACK firstInsert(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR){
    if(msg==WM_NCDESTROY || msg==TVM_INSERTITEMA || msg==TVM_INSERTITEMW){
        if(!RemoveWindowSubclass(h,firstInsert,key) || msg!=TVM_INSERTITEMW || !lp)
            return DefSubclassProc(h,msg,wp,lp);
        if(GetDlgCtrlID(h)!=18)return DefSubclassProc(h,msg,wp,lp);
        HWND root=GetAncestor(h,GA_ROOT);
        DWORD_PTR ref=0;
        if(!root || GetParent(h)!=root || GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId() ||
           GetDlgItem(root,18)!=h || !is(root,18,WC_TREEVIEWW) ||
           !IsWindowUnicode(h) || GetWindowSubclass(h,catalog::treeProc,1,&ref)){
            catalog::sessionMark("tree18-local-owner",18);
            return DefSubclassProc(h,msg,wp,lp);
        }
        const bool layout=is(root,19,L"Scintilla") && is(root,15,L"Edit") && is(root,16,L"ComboBox");
        const bool triggers=is(root,28,WC_TREEVIEWW) && is(root,38,WC_TREEVIEWW);
        if(layout==triggers || !optedIn(layout?L"SC2_V17_LAYOUT_TREE":L"SC2_V17_TRIGGER_TREE") ||
           !catalog::feature(layout?L"SC2_ACCEL_UI":L"SC2_ACCEL_TRIGGERS") ||
           !catalog::feature(layout?L"SC2_V11_UI":L"SC2_V11_TRIGGERS")){
            catalog::sessionMark("tree18-local-signature",int(layout),int(triggers));
            return DefSubclassProc(h,msg,wp,lp);
        }
        command16::attach(root);
        tree17::attach(h,layout);
        if(GetWindowSubclass(h,catalog::treeProc,1,&ref) && ref){
            catalog::sessionMark(layout?"layout18-local":"trigger18-local",18);
            // The new handler wasn't present at entry. Dispatch exactly once
            // inside this existing subclass chain, without re-sending the input.
            return catalog::treeProc(h,msg,wp,lp,1,ref);
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}
#endif
[[maybe_unused]] static void created(HWND h,UINT_PTR id){
    wchar_t cls[64]{};
    if(!GetClassNameW(h,cls,64) || _wcsicmp(cls,id==18?WC_TREEVIEWW:WC_LISTVIEWW))return;
#if defined(SC2_V18) && defined(SC2_SCENE15)
    if(id==18 && optedIn(L"SC2_V18_TREE_LOCAL")){
        if(!SetWindowSubclass(h,firstInsert,1819,0))catalog::sessionMark("tree18-local-unavailable",18);
        return;
    }
#endif
    if(!hook){
        candidate=h;tick=GetTickCount();hook=SetWindowsHookExW(WH_CALLWNDPROC,begin,nullptr,GetCurrentThreadId());
    }
}
static bool control(HWND h,const CREATESTRUCTW& create){
    auto id=reinterpret_cast<UINT_PTR>(create.hMenu);
    sibling(create.hwndParent,id);
#ifdef SC2_V20
    if(opening020::observeTree(h,id,create.hwndParent))return true;
#endif
#ifdef SC2_V18
    // 2022..2026 remain native. Looking them up for identification does
    // not require running the legacy message tracker on their contents.
    if(id>=2022 && id<=2026 && optedIn(L"SC2_V18_DATA_LOCAL"))return true;
#endif
#if defined(SC2_V18) && defined(SC2_SCENE15)
    // An initially unnumbered tree can receive GWLP_ID after CreateWindow.
    // Its very first insertion must still pass every ownership and shape check.
    if(!id && optedIn(L"SC2_V18_TREE_LOCAL") && catalog::feature(L"SC2_ACCEL_CATALOG") &&
       create.hwndParent && GetWindowThreadProcessId(create.hwndParent,nullptr)==GetCurrentThreadId()){
        wchar_t cls[64]{};
        if(GetClassNameW(h,cls,64) && !_wcsicmp(cls,WC_TREEVIEWW)){
            if(!SetWindowSubclass(h,firstInsert,1819,0))catalog::sessionMark("tree18-local-unavailable",0);
            else catalog::sessionMark("tree18-unnumbered",0);
        }
        return false;
    }
#endif
    if(id!=18 && id!=1025)return false;
    if(!catalog::feature(L"SC2_ACCEL_CATALOG"))return false;
    if(id==1025){
        if(!catalog::feature(L"SC2_V16_GRID") || !catalog::feature(L"SC2_ACCEL_DATA") ||
           !catalog::feature(L"SC2_V11_DATA"))return false;
#ifdef SC2_V18
        // Use the sibling signal only. Never arm a thread-wide message
        // observer when the selected report can be found during creation.
        if(optedIn(L"SC2_V18_DATA_LOCAL"))return true;
#endif
        if(catalog::feature(L"SC2_V16_CELLS"))created(h,id);
    }else{
        if(!catalog::feature(L"SC2_V16_TREE") && !optedIn(L"SC2_V16_LINKS")
#ifdef SC2_V17
            && !tree17::enabled(true) && !tree17::enabled(false)
#endif
            )return false;
        created(h,id);
    }
    return true;
}
}
