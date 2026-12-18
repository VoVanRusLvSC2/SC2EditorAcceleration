#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <memory>
#include <new>
#pragma comment(lib,"bcrypt.lib")

namespace archive_sha {
struct Input {
    HANDLE value;
    ~Input(){if(value!=INVALID_HANDLE_VALUE) CloseHandle(value);}
};
struct Hash {
    BCRYPT_HASH_HANDLE value=nullptr;
    ~Hash(){if(value) BCryptDestroyHash(value);}
};
struct Provider {
    BCRYPT_ALG_HANDLE value=nullptr;
    Provider(){
        if(BCryptOpenAlgorithmProvider(&value,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) value=nullptr;
    }
    ~Provider(){if(value) BCryptCloseAlgorithmProvider(value,0);}
};
inline int file(const wchar_t* path,const unsigned char* prefix,unsigned prefixBytes,
                unsigned char* result,unsigned size,unsigned chunk,int sequential,
                const volatile LONG* cancelled) {
    if(!path || !*path || !result || size!=32 || (!prefix && prefixBytes) ||
        prefixBytes>1024*1024 || chunk<4096 || chunk>4*1024*1024) return 0;
    static const Provider provider;
    if(!provider.value) return 0;
    Hash hash;
    if(BCryptCreateHash(provider.value,&hash.value,nullptr,0,nullptr,0,0)<0) return 0;
    if(prefixBytes && BCryptHashData(hash.value,const_cast<PUCHAR>(prefix),prefixBytes,0)<0) return 0;
    Input input{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,sequential?FILE_FLAG_SEQUENTIAL_SCAN:FILE_ATTRIBUTE_NORMAL,nullptr)};
    if(input.value==INVALID_HANDLE_VALUE || GetFileType(input.value)!=FILE_TYPE_DISK) return 0;
    LARGE_INTEGER before{},after{};
    if(!GetFileSizeEx(input.value,&before) || before.QuadPart<0) return 0;
    auto buffer=std::unique_ptr<unsigned char[]>(new(std::nothrow) unsigned char[chunk]);
    if(!buffer) return 0;
    LONGLONG consumed=0;
    for(;;) {
        if(cancelled && *cancelled) return -1;
        DWORD got=0;
        if(!ReadFile(input.value,buffer.get(),chunk,&got,nullptr)) return 0;
        if(!got) break;
        consumed+=got;
        if(consumed>before.QuadPart || BCryptHashData(hash.value,buffer.get(),got,0)<0) return 0;
    }
    if(consumed!=before.QuadPart || !GetFileSizeEx(input.value,&after) || after.QuadPart!=consumed) return 0;
    return BCryptFinishHash(hash.value,result,size,0)>=0 ? 1:0;
}
}

// The caller owns all buffers for the duration of the synchronous call.
// Prefix is exactly the byte sequence already used by the Python index key.
extern "C" __declspec(dllexport) int ArchiveSha256(const wchar_t* path,const unsigned char* prefix,
        unsigned prefixBytes,unsigned char* output,unsigned length,unsigned chunk,
        int sequential,const volatile LONG* cancelled) noexcept {
    try {return archive_sha::file(path,prefix,prefixBytes,output,length,chunk,sequential,cancelled);}
    catch(...) {return 0;}
}
