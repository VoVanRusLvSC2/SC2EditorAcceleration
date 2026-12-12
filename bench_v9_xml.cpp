// Standalone prototype: only extract IDs. Full saved XML continues to use ElementTree.
#include <windows.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <string>
#pragma comment(lib,"xmllite.lib")
#pragma comment(lib,"shlwapi.lib")
using Microsoft::WRL::ComPtr;
extern "C" __declspec(dllexport) int TestXmlIds(const unsigned char* input,unsigned size,
        int dialect,wchar_t* out,unsigned capacity) noexcept {
    if(!size || size>32*1024*1024 || !out || !capacity || !input || dialect<0 || dialect>2) return -1;
    try {
        ComPtr<IStream> data;data.Attach(SHCreateMemStream(input,size));
        ComPtr<IXmlReader> r;
        if(!data || FAILED(CreateXmlReader(__uuidof(IXmlReader),(void**)r.GetAddressOf(),nullptr))
           || FAILED(r->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit))
           || FAILED(r->SetInput(data.Get()))) return -1;
        UINT pos=0,depth=0;
        XmlNodeType type;HRESULT hr;
        while((hr=r->Read(&type))==S_OK) {
            if(type!=XmlNodeType_Element) continue;
            const wchar_t* tag=nullptr;UINT length=0;
            if(FAILED(r->GetDepth(&depth)) || FAILED(r->GetNamespaceUri(&tag,&length)) || length ||
               FAILED(r->GetLocalName(&tag,&length)) || !tag) return -1;
            if(!depth && wcscmp(tag,dialect==0?L"Catalog":dialect==1?L"Desc":L"TriggerData"))return -1;
            if((dialect==0 && depth!=1) || (dialect==2 && wcscmp(tag,L"Element"))) continue;
            auto rc=r->MoveToAttributeByName(dialect==0?L"id":dialect==1?L"name":L"Id",nullptr);
            if(rc==S_FALSE)continue;
            LPCWSTR text=nullptr;UINT n=0;
            if(rc!=S_OK || r->GetValue(&text,&n)!=S_OK || !text || n>=capacity-pos)return -1;
            memcpy(out+pos,text,n*sizeof(wchar_t));pos+=n;out[pos++]=0;
            if(r->MoveToElement()!=S_OK)return -1;
        }
        return hr==S_FALSE ? (int)pos : -1;
    } catch(...) {return -1;}
}
