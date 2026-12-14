#pragma once
// The editor creates real TreeView items. Cache only the first synchronous
// construction pass. No substitute handles, notifications or delayed writes.
namespace opening16 {
struct Tree {
    struct Node {
        HTREEITEM parent=nullptr,child=nullptr,next=nullptr,tail=nullptr;
        LPARAM param=0;
        bool known=false;
        std::wstring text;
    };
    WNDPROC original=nullptr;
    bool topology=true;
    Node root;
    std::unordered_map<HTREEITEM,Node> nodes;
    unsigned params=0,labels=0,edges=0,tails=0;
    UINT reason=0;
    bool stopped=false,calling=false;
    Node* find(HTREEITEM id){
        auto it=nodes.find(id);
        return it==nodes.end()?nullptr:&it->second;
    }
    void report(){
        catalog::sessionMark("opening16-stop",int(reason),DWORD(nodes.size()));
        catalog::sessionMark("opening16-read",int(params),labels);
        catalog::sessionMark("opening16-links",int(edges),tails);
    }
    void stop(HWND h);
    LRESULT route(HWND h,UINT m,WPARAM wp,LPARAM lp){
        auto pass=[=](){return CallWindowProcW(original,h,m,wp,lp);};
        reason=m;
        if(calling){
            if(m==TVM_INSERTITEMW || m==TVM_INSERTITEMA || m==TVM_DELETEITEM ||
               m==TVM_SETITEMA || m==TVM_SETITEMW || m==TVM_SORTCHILDREN ||
               m==TVM_SORTCHILDRENCB || m==WM_NCDESTROY || m==TVM_EDITLABELW ||
               m==TVM_EDITLABELA || (m==TVM_EXPAND && (wp&TVE_COLLAPSERESET)))stop(h);
            return pass();
        }
        if(m==TVM_INSERTITEMW && lp){
            auto& in=*reinterpret_cast<const TVINSERTSTRUCTW*>(lp);
            TVINSERTSTRUCTW src{};
            src.hParent=in.hParent;
            src.hInsertAfter=in.hInsertAfter;
            src.item=in.item;
            auto parent=(src.hParent==TVI_ROOT?nullptr:src.hParent);
            Node* group=parent?find(parent):&root;
            auto after=src.hInsertAfter;
            if(nodes.size()>=65536 || src.item.mask!=TVIF_TEXT || after==TVI_SORT){
                catalog::sessionMark("opening16-mask",int(src.item.mask),after==TVI_SORT);
                stop(h);return pass();
            }
            if(!group)topology=false;
            if(topology && (!after || after==TVI_LAST) && group->tail){after=group->tail;++tails;}
            Node* prev=nullptr;
            if(after && after!=TVI_FIRST && after!=TVI_LAST){
                prev=find(after);
                if(!prev || prev->parent!=parent)topology=false;
            }
            Node fresh;
            fresh.parent=parent;
            try{
                if(catalog::validText(src.item.pszText) && wcsnlen_s(src.item.pszText,256)<256)fresh.text=src.item.pszText;
            }catch(...){stop(h);return pass();}
            src.hInsertAfter=after;
            calling=true;
            auto r=CallWindowProcW(original,h,m,wp,LPARAM(&src));
            calling=false;
            if(stopped || !r)return r;
            auto id=HTREEITEM(r);
            if(topology){
                fresh.next=prev?prev->next:group->child;
                if(!fresh.next)group->tail=id;
                if(prev)prev->next=id;else group->child=id;
            }
            try{if(!nodes.emplace(id,std::move(fresh)).second)stop(h);}
            catch(...){stop(h);}
            return r;
        }
        if(topology && m==TVM_GETNEXTITEM){
            if(wp==TVGN_ROOT)return LRESULT(root.child);
            if(auto node=find(HTREEITEM(lp))){
                if(wp==TVGN_CHILD || wp==TVGN_NEXT || wp==TVGN_PARENT){
                    ++edges;
                    return LRESULT(wp==TVGN_CHILD?node->child:wp==TVGN_NEXT?node->next:node->parent);
                }
            }
        }
        if(m==TVM_GETITEMW && lp){
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            if(auto node=find(item.hItem)){
                if(item.mask==TVIF_PARAM && node->known){
                    ++params;item.lParam=node->param;return TRUE;
                }
                if(item.mask==TVIF_TEXT && catalog::validText(item.pszText) &&
                   !node->text.empty() && size_t(item.cchTextMax)>node->text.size() && item.cchTextMax>0){
                    ++labels;
                    std::memcpy(item.pszText,node->text.c_str(),(node->text.size()+1)*sizeof(wchar_t));
                    return TRUE;
                }
            }
        }
        if(m==TVM_SETITEMW && lp){
            const auto& item=*reinterpret_cast<const TVITEMW*>(lp);
            auto node=find(item.hItem);
            if(!node || item.mask&~(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE|TVIF_PARAM|TVIF_HANDLE|TVIF_STATE|TVIF_INTEGRAL)){
                stop(h);return pass();
            }
            if(item.mask&TVIF_TEXT)node->text.clear();
            bool param=(item.mask&TVIF_PARAM)!=0;
            auto data=param?item.lParam:0;
            if(param)node->known=false;
            calling=true;
            auto r=pass();
            calling=false;
            if(r && !stopped && param){node->param=data;node->known=true;}
            return r;
        }
        if(m==WM_PAINT || m==WM_NCDESTROY || m==TVM_DELETEITEM || m==TVM_SETITEMA ||
           m==TVM_INSERTITEMA || m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB ||
           m==TVM_EDITLABELW || m==TVM_EDITLABELA || (m==TVM_EXPAND && (wp&TVE_COLLAPSERESET)) ||
           (m==TVM_GETCOUNT && InSendMessage()) || (m>=WM_KEYFIRST && m<=WM_KEYLAST) ||
           (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))stop(h);
        return pass();
    }
};
using Owner=std::shared_ptr<Tree>;
static constexpr wchar_t prop[]=L"SC2AcceleratorFirstTree16";
static thread_local HWND recent=nullptr;
static thread_local Owner* value=nullptr;
static LRESULT CALLBACK observe(HWND h,UINT m,WPARAM wp,LPARAM lp){
    auto ref=h==recent?value:reinterpret_cast<Owner*>(GetPropW(h,prop));
    if(!ref)return DefWindowProcW(h,m,wp,lp);
    recent=h;value=ref;
    auto owner=*ref;
    if(owner->stopped){
        if(m==WM_NCDESTROY){owner->reason=m;owner->stop(h);}
        return CallWindowProcW(owner->original,h,m,wp,lp);
    }
    return owner->route(h,m,wp,lp);
}
inline void Tree::stop(HWND h){
    if(!stopped)report();
    stopped=true;
    if(GetWindowLongPtrW(h,GWLP_WNDPROC)==LONG_PTR(observe)){
        if(!SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(original)))return;
    }else if(reason!=WM_NCDESTROY)return;
    recent=nullptr;value=nullptr;
    delete reinterpret_cast<Owner*>(RemovePropW(h,prop));
}
static bool attach(HWND h){
    if(GetPropW(h,prop) || TreeView_GetCount(h))return false;
    try{
        auto p=std::make_unique<Owner>(std::make_shared<Tree>());
        (*p)->nodes.reserve(4096);
        if(!SetPropW(h,prop,p.get()))return false;
        auto next=WNDPROC(SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(observe)));
        if(!next){RemovePropW(h,prop);return false;}
        (*p)->original=next;
        p.release();return true;
    }catch(...){return false;}
}
}
