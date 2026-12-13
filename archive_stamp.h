#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// Read attributes only. The caller retains the path and owns seven uint64s.
// On failure the output is unspecified and callers must perform a full read.
extern "C" __declspec(dllexport) int LocalArchiveStamp(const wchar_t* path,
        uint64_t* output,unsigned length) noexcept {
    if(!path || !output || length!=7 || !path[0] || path[1]!=L':' ||
        (path[2]!=L'\\' && path[2]!=L'/')) return 0;
    wchar_t root[]={path[0],L':',L'\\',0};
    if(GetDriveTypeW(root)!=DRIVE_FIXED) return 0;
    HANDLE h=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE) {
        const auto error=GetLastError();
        return error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND ? -1 : 0;
    }
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO info{};
    FILE_ID_INFO id{};
    wchar_t fs[32]{};
    bool ok=GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof(basic)) &&
        !(basic.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE)) &&
        basic.CreationTime.QuadPart>0 && basic.LastWriteTime.QuadPart>0 && basic.ChangeTime.QuadPart>0 &&
        GetFileInformationByHandleEx(h,FileStandardInfo,&info,sizeof(info)) &&
        !info.Directory && !info.DeletePending && info.EndOfFile.QuadPart>=0 &&
        GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof(id)) && id.VolumeSerialNumber &&
        GetVolumeInformationByHandleW(h,nullptr,0,nullptr,nullptr,nullptr,fs,_countof(fs)) &&
        wcscmp(fs,L"NTFS")==0;
    CloseHandle(h);
    if(!ok) return 0;
    output[0]=id.VolumeSerialNumber;
    std::memcpy(output+1,id.FileId.Identifier,16);
    output[3]=info.EndOfFile.QuadPart;
    output[4]=basic.LastWriteTime.QuadPart;
    output[5]=basic.CreationTime.QuadPart;
    output[6]=basic.ChangeTime.QuadPart;
    return output[1] || output[2];
}
