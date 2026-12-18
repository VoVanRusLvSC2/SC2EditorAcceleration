#pragma once
// Included inside catalog::dispatch. Used only with the explicit, bounded lab page.
// Each sample is a cumulative total over completed outer insertions on this one tree.
// This includes the host's synchronous callbacks, nested work and the native control.
// Never combine totals from overlapping trees or sum successive cumulative samples.
namespace milestone {
using diagnostic::Tick;
// Only count message kinds. Never copy a path or a control's message payload.
struct Traffic {
    Tick total=0,next=0,item=0,count=0,rect=0,insert=0,update=0;
    unsigned boundaries=0,early=0;
    void sample(HWND h) const noexcept {
        auto& p=diagnostic::session;
        if(!p.page || !total) return;
        p.record(h,"tree-volume",total,next+item+count+rect);
        p.record(h,"tree-reads",next,item);
        p.record(h,"tree-size",count,rect);
        p.record(h,"tree-writes",insert,update);
    }
    void note(HWND h,UINT code) noexcept {
        ++total;
        unsigned bit=0;
        switch(code) {
            case TVM_GETNEXTITEM: ++next;break;
            case TVM_GETITEMA: case TVM_GETITEMW: ++item;break;
            case TVM_GETCOUNT: ++count;break;
            case TVM_GETITEMRECT: ++rect;break;
            case TVM_INSERTITEMA: case TVM_INSERTITEMW: ++insert;break;
            case TVM_SETITEMA: case TVM_SETITEMW: ++update;break;
            case WM_PAINT: bit=1;break;
            case TVM_SELECTITEM: bit=2;break;
            case WM_SETFOCUS: bit=4;break;
            default: break;
        }
        // Preserve the later filled boundary. Paint or focus can precede population.
        if(bit && !insert && !(early&bit)) {
            early|=bit;
            diagnostic::session.record(h,"tree-before-fill",total,code);
        }
        if(bit && !(boundaries&bit) && insert) {
            boundaries|=bit;
            sample(h);
        } else if(total>=1024 && !(total&(total-1)))
            diagnostic::session.record(h,"tree-progress",total,next+item+count+rect);
    }
};
struct Fill {
    Tick total=0,maximum=0,complete=0,nested=0,last=0;
    unsigned emitted=0,marks=0;
    bool running=false;

    void snapshot(HWND h,const char* tag,Tick detail=0) noexcept {
        if(!diagnostic::session.page || emitted>=80) return;
        ++emitted;
        diagnostic::session.record(h,tag,complete,detail,total,0);
    }
    void mark(HWND h,UINT code) noexcept {
        // Mark only first boundaries. A long-lived visible control can repaint indefinitely.
        unsigned bit=0;
        switch(code) {
            case WM_PAINT: bit=1;break;
            case WM_SHOWWINDOW: bit=2;break;
            case TVM_SELECTITEM: bit=4;break;
            case TVM_EXPAND: bit=8;break;
            case TVM_DELETEITEM: bit=16;break;
            case TVM_SORTCHILDREN: case TVM_SORTCHILDRENCB: bit=32;break;
            default:return;
        }
        if(!(marks&bit) && complete) {
            marks|=bit;
            snapshot(h,"fill-mark",code);
        }
    }
    void stop(HWND h,Tick start) noexcept {
        auto end=diagnostic::now();
        auto elapsed=end-start;
        last=end;
        total+=elapsed;
        if(elapsed>maximum) maximum=elapsed;
        running=false;
        ++complete;
        if(complete==1 || complete==64 || complete==256 || complete==1024 ||
           (!(complete%4096) && emitted<60)) snapshot(h,"fill-step",nested);
    }
    void close(HWND h) noexcept {
        auto& profile=diagnostic::session;
        if(!complete || !profile.page) return;
        snapshot(h,"fill-total",nested);
        // Keep the time of the last completed insertion separate from detach time.
        profile.record(h,"fill-last",complete,diagnostic::now()-last,maximum,0);
    }
};
} // namespace milestone
