#pragma once
// Handshake only for the private fixture. No messages to a desktop owned by a user.
namespace gate {
HANDLE begin{},done{},release{};
static HANDLE event(const wchar_t* name,const wchar_t* suffix,DWORD access) {
    auto key=std::wstring(L"Local\\")+name+suffix;
    auto value=OpenEventW(access,FALSE,key.c_str());
    assert(value);
    return value;
}
static void init(const wchar_t* name) {
    begin=event(name,L"-open",SYNCHRONIZE);
    done=event(name,L"-ready",EVENT_MODIFY_STATE);
    release=event(name,L"-release",SYNCHRONIZE);
}
static void pump(HANDLE signal) {
    auto start=GetTickCount64();
    while(true) {
        assert(GetTickCount64()-start<60000);
        auto result=MsgWaitForMultipleObjectsEx(1,&signal,1000,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(result==WAIT_OBJECT_0) return;
        assert(result==WAIT_OBJECT_0+1 || result==WAIT_TIMEOUT);
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            assert(msg.message!=WM_QUIT);
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}
static void finish() {
    assert(CloseHandle(begin) && CloseHandle(done) && CloseHandle(release));
}
} // namespace gate
