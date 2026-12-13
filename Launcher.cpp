// Native x64 launcher. No rendering, hooks, file association, or shell parsing.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {
using String=std::wstring;

struct Args {
    int count=0;
    wchar_t** values=CommandLineToArgvW(GetCommandLineW(),&count);
    ~Args(){if(values) LocalFree(values);}
};
bool file(const String& path) {
    auto attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);
}
void folder(const String& path) {
    if(!CreateDirectoryW(path.c_str(),nullptr)){
        auto attr=GetFileAttributesW(path.c_str());
        if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY))
            throw L"Не удалось создать рабочую папку.";
    }
}
void set(const wchar_t* name,const String& value){
    if(!SetEnvironmentVariableW(name,value.c_str())) throw L"Ошибка подготовки параметров запуска.";
}

String argument(const String& value){
    // Windows argv escaping. Escape every run of backslashes before a quote
    // and double the trailing run, including for a directory at a drive root.
    String out=L"\"";
    size_t slash=0;
    for(const auto ch:value){
        if(ch==L'\\'){++slash;continue;}
        out.append(ch==L'"'?2*slash+1:slash,L'\\');
        slash=0;
        out.push_back(ch);
    }
    out.append(2*slash,L'\\');
    out.push_back(L'"');
    return out;
}

String absolute(const wchar_t* value){
    if(!value || !*value || wcschr(value,L'"')) throw L"Не указан корректный путь к карте.";
    DWORD need=GetFullPathNameW(value,0,nullptr,nullptr);
    if(!need || need>=32768) throw L"Слишком длинный путь к карте.";
    String path(need,L'\0');
    DWORD n=GetFullPathNameW(value,need,path.data(),nullptr);
    if(!n || n>=need) throw L"Не удалось определить путь к карте.";
    path.resize(n);
    while(path.size()>3 && path.back()==L'\\') path.pop_back();
    return path;
}

String pythonLauncher(){
    // Only search the inherited executable PATH. Do not select a pyw.exe
    // merely because it was placed in the project's working directory.
    DWORD n=GetEnvironmentVariableW(L"PATH",nullptr,0);
    if(!n) throw L"Не найден путь к Python Launcher.";
    String path(n,L'\0');
    if(!GetEnvironmentVariableW(L"PATH",path.data(),n)) throw L"Не удалось прочитать PATH.";
    String exe(32768,L'\0');
    auto len=SearchPathW(path.c_str(),L"pyw.exe",nullptr,DWORD(exe.size()),exe.data(),nullptr);
    if(!len || len>=exe.size()) throw L"Не найден pyw.exe. Проверьте установку Python Launcher.";
    exe.resize(len);
    return exe;
}
void launch(){
    LARGE_INTEGER entry{},hz{};
    QueryPerformanceCounter(&entry);
    Args args;
    if(!args.values || args.count<1) throw L"Ошибка чтения аргументов.";
    String root(32768,L'\0');
    auto n=GetModuleFileNameW(nullptr,root.data(),DWORD(root.size()));
    if(!n || n>=root.size()) throw L"Невозможно определить путь лаунчера.";
    root.resize(n);
    auto slash=root.find_last_of(L'\\');
    if(slash==String::npos) throw L"Некорректный путь лаунчера.";
    root.resize(slash+1);
    // Resolve only the venv installed next to this launcher. Never search the caller's CWD.
    const auto local=root+L".venv\\Scripts\\pythonw.exe";
    const bool isolated=file(root+L".venv\\pyvenv.cfg") && file(local);
    const String runtime=isolated?L" -X utf8 ":L" -3.13 -X utf8 ";
    int i=1;
#ifdef FAST_EDITOR
#ifdef WARM_START
    bool warm=true;
#else
    bool warm=false;
#endif
    for(;i<args.count;++i){
        String flag=args.values[i];
        if(flag==L"--parallel-catalog") set(L"SC2_ACCEL_PARALLEL_CATALOG",L"1");
        else if(flag==L"--warm") warm=true;
        else if(flag==L"--boost-open") set(L"SC2_ACCEL_BOOST_OPEN",L"1");
        else if(flag==L"--no-boost-open") set(L"SC2_ACCEL_BOOST_OPEN",L"0");
        else break;
    }
#endif
    int left=args.count-i;
    bool direct=left==3 && !wcscmp(args.values[i],L"--module");
#ifdef FAST_EDITOR
    direct=direct || (left==2 && !wcscmp(args.values[i],L"--module"));
    if((left>1 && !direct) || (left==1 && !wcsncmp(args.values[i],L"--",2)))
        throw L"Параметры запуска [--boost-open | --no-boost-open] [--warm] [--module NAME] [MAP].";
    String script=root+L"editor_start.py";
    String options=runtime+argument(script);
    if(warm) options+=L" --warm";
#else
    String script=root+(direct?L"direct_open.py":L"panel.py");
    String options=runtime+argument(script);
#endif
    if(!file(script)) throw L"Скрипт запуска отсутствует. Проверьте распаковку сборки.";
    if(direct){
        String module=args.values[i+1];
        if(module.empty() || !std::all_of(module.begin(),module.end(),[](wchar_t ch){
            return ch==L' ' || (ch>=L'a'&&ch<=L'z') || (ch>=L'A'&&ch<=L'Z');
        })) throw L"Некорректное имя модуля.";
        options+=L" --module "+argument(module);
    }
    if(left && (!direct || left==3)) options+=L" "+argument(absolute(args.values[i+(direct?2:0)]));
    auto temp=root+L".work";
    folder(temp);temp+=L"\\temp";folder(temp);
    set(L"TEMP",temp);set(L"TMP",temp);
    if(GetEnvironmentVariableW(L"SC2_ACCEL_LAUNCH_LOG",nullptr,0)>1 && QueryPerformanceFrequency(&hz)){
        set(L"SC2_ACCEL_LAUNCH_TICKS",std::to_wstring(entry.QuadPart));
        set(L"SC2_ACCEL_LAUNCH_HZ",std::to_wstring(hz.QuadPart));
    }
    auto exe=isolated?local:pythonLauncher();
    auto command=argument(exe)+options;
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION process{};
    if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                       nullptr,root.c_str(),&si,&process)) throw L"Не удалось запустить Python Launcher.";
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    const wchar_t* error=L"Ошибка запуска помощника.";
    try {launch();return 0;}
    catch(const wchar_t* message){error=message;}
    catch(...){}
    MessageBoxW(nullptr,error,L"SC2 Editor Acceleration",MB_OK|MB_ICONERROR);
    return 1;
}
