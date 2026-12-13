#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <cstdint>
#include <memory>
#include <algorithm>
#include <limits>
#include "archive_names.h"
#include "archive_stamp.h"
using Microsoft::WRL::ComPtr;
#define API extern "C" __declspec(dllexport)
#include "search_rows.h"

// Input strings are immutable UTF-8 normalized by the caller. One output byte per row.
API int SearchRows(const char* const* rows, int count, const char* const* words,
                   int wordCount, unsigned char* matches, int workers) {
    if (!rows || !matches || !words || count < 0 || wordCount < 0 || workers < 1 || workers > 16)
        return 0;
    const int team = (std::min)(workers, (std::max)(1, count / 512));
    row_search::partition(team,[&](int stripe) noexcept {
      const auto last=row_search::boundary(count,stripe+1,team);
      for (int i = row_search::boundary(count,stripe,team); i < last; ++i) {
        bool hit = true;
        for (int j = 0; hit && j < wordCount; ++j)
            hit = std::strstr(rows[i], words[j]) != nullptr;
        matches[i] = hit;
      }
    });
    return 1;
}

// Optional subset iterates local positions; the UTF-8 pool stays with the caller.
// A prior full mask may be supplied only when the query got strictly narrower.
API int SearchRowsSubset(const char* const* rows, int count, const unsigned int* indices,
                         int length, const char* const* words, int wordCount,
                         const unsigned char* previous, unsigned char* matches, int workers) {
    if (!rows || !matches || !words || count < 0 || length < 0 || (!indices && length > count) ||
        wordCount < 0 || workers < 1 || workers > 16) return 0;
    for (int j=0; j<wordCount; ++j) if (!words[j]) return 0;
    const int team=(std::min)(workers,(std::max)(1,length/512));
    int errors[row_search::maxTeam]{};
    row_search::partition(team,[&](int stripe) noexcept {
      int bad=0;
      const auto last=row_search::boundary(length,stripe+1,team);
      for (int i=row_search::boundary(length,stripe,team); i<last; ++i) {
        const unsigned n=indices ? indices[i] : static_cast<unsigned>(i);
        if(n>=static_cast<unsigned>(count) || !rows[n]) {bad=1;continue;}
        bool hit=!previous || previous[i]!=0;
        for(int j=0;hit && j<wordCount;++j) hit=std::strstr(rows[n],words[j])!=nullptr;
        matches[i]=hit;
      }
      errors[stripe]=bad;
    });
    for(int i=0;i<team;++i) if(errors[i]) return 0;
    return 1;
}

// HMAP v101 stores two unsigned height terms per vertex. Display relative relief.
API int DecodeTerrain(const unsigned char* data, size_t bytes, unsigned int* out,
                      unsigned int w, unsigned int h, int workers) {
    if (!data || !out || w == 0 || h == 0 || w > 8192 || h > 8192 || workers < 1 || workers > 16 ||
        bytes != 32ull + 6ull*w*h || std::memcmp(data,"HMAP",4)) return 0;
    uint32_t header[3];
    std::memcpy(header, data+4, sizeof header);
    if (header[0]!=101 || header[1]!=w || header[2]!=h) return 0;
    const int team = (std::min)(workers, (std::max)(1, int(w*h / 8192)));
    #pragma omp parallel for num_threads(team) if(team > 1) schedule(static)
    for (int y=0; y<static_cast<int>(h); ++y) {
        for (unsigned x=0; x<w; ++x) {
            unsigned i=y*w+x;
            const auto* p=data+32+6ull*i;
            out[i]=p[0]+(p[1]<<8)+p[2]+(p[3]<<8);
        }
    }
    return 1;
}

// Offscreen D3D11 terrain relief. Device and shader survive subsequent frames.
struct Renderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
};

API void* CreateRenderer(int software) {
    auto r = std::make_unique<Renderer>();
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(nullptr, software ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
        nullptr, 0, &level, 1, D3D11_SDK_VERSION, &r->device, nullptr, &r->context))) return nullptr;
    const char* program = R"(
        Texture2D<uint> heights : register(t0);
        RWTexture2D<uint> pixels : register(u0);
        [numthreads(8,8,1)] void main(uint3 pos:SV_DispatchThreadID) {
            uint w,h; heights.GetDimensions(w,h);
            if(pos.x>=w || pos.y>=h) return;
            uint2 p=uint2(pos.x,h-1-pos.y);
            float z=heights[p];
            float dx=float(heights[uint2(min(w-1,p.x+1),p.y)])-z;
            float dy=float(heights[uint2(p.x,min(h-1,p.y+1))])-z;
            float shade=saturate(dot(normalize(float3(-dx,-dy,480)),normalize(float3(-0.45,0.65,0.65))));
            uint3 rgb=uint3(lerp(float3(30,40,52),float3(180,206,168),shade));
            pixels[pos.xy]=rgb.r | (rgb.g<<8) | (rgb.b<<16) | 0xff000000;
        })";
    ComPtr<ID3DBlob> code, error;
    if (FAILED(D3DCompile(program, strlen(program), nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&code,&error)) ||
        FAILED(r->device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&r->shader)))
        return nullptr;
    return r.release();
}

API void DestroyRenderer(Renderer* r) { delete r; }

API int DrawTerrain(Renderer* r, const unsigned* heights, unsigned w, unsigned h, unsigned* rgba) {
    if (!r || !heights || !rgba || !w || !h || w>8192 || h>8192) return 0;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w; desc.Height=h; desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R32_UINT; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{heights,w*4,0};
    ComPtr<ID3D11Texture2D> input, output, staging;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
    auto d=r->device.Get();
    if (FAILED(d->CreateTexture2D(&desc,&init,&input)) ||
        FAILED(d->CreateShaderResourceView(input.Get(),nullptr,&srv))) return 0;
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    if (FAILED(d->CreateTexture2D(&desc,nullptr,&output)) ||
        FAILED(d->CreateUnorderedAccessView(output.Get(),nullptr,&uav))) return 0;
    desc.BindFlags=0; desc.Usage=D3D11_USAGE_STAGING; desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if (FAILED(d->CreateTexture2D(&desc,nullptr,&staging))) return 0;
    auto ctx=r->context.Get();
    ctx->CSSetShader(r->shader.Get(),nullptr,0);
    ctx->CSSetShaderResources(0,1,srv.GetAddressOf());
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch((w+7)/8,(h+7)/8,1);
    ctx->ClearState();
    ctx->CopyResource(staging.Get(),output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped))) return 0;
    for (unsigned y=0; y<h; ++y)
        memcpy(rgba+y*w,static_cast<const char*>(mapped.pData)+y*mapped.RowPitch,w*4);
    ctx->Unmap(staging.Get(),0);
    return 1;
}


// Streaming model projection. Each component worker owns its reader and stream.
// No global XML state or borrowed strings survive this call.
#include <xmllite.h>
#include <shlwapi.h>
#include <string>
#pragma comment(lib,"xmllite.lib")
#pragma comment(lib,"shlwapi.lib")

API int ProjectModelXml(const unsigned char* input, unsigned bytes, wchar_t* output,
                        unsigned capacity) noexcept {
    if(!input || !bytes || bytes>32*1024*1024 || !output || !capacity) return -1;
    try {
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(input,bytes));
        ComPtr<IXmlReader> reader;
        if(!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader),
                reinterpret_cast<void**>(reader.GetAddressOf()),nullptr)) ||
           FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) ||
           FAILED(reader->SetInput(stream.Get()))) return -1;
        auto attribute=[&](LPCWSTR name,std::wstring& target) {
            target.clear();
            auto rc=reader->MoveToAttributeByName(name,nullptr);
            if(rc==S_FALSE) return true;
            if(rc!=S_OK) return false;
            const wchar_t* value=nullptr;
            UINT size=0;
            if(reader->GetValue(&value,&size)!=S_OK || !value) return false;
            target.assign(value,size);
            return reader->MoveToElement()==S_OK;
        };
        std::wstring id,label,asset;
        size_t used=0;
        bool gotName=false,gotPath=false;
        auto finish=[&]() {
            if(id.empty()) return;
            for(const auto* field:{&id,&label,&asset}) {
                auto length=field->size()+1;
                if(used+length<=capacity) memcpy(output+used,field->c_str(),length*sizeof(wchar_t));
                used+=length;
            }
            id.clear();
        };
        XmlNodeType type;
        HRESULT hr;
        while((hr=reader->Read(&type))==S_OK) {
            if(type!=XmlNodeType_Element) continue;
            UINT depth=0;
            if(FAILED(reader->GetDepth(&depth))) return -1;
            LPCWSTR raw=nullptr,ns=nullptr;
            UINT len=0,nlen=0;
            if(FAILED(reader->GetNamespaceUri(&ns,&nlen)) || nlen ||
               FAILED(reader->GetLocalName(&raw,&len)) || !raw) return -1;
            const std::wstring tag(raw,len);
            if(depth==0 && tag!=L"Catalog") return -1;
            if(depth==1) {
                // Flush on sibling boundaries. XmlLite reports a different
                // depth for closing tags and omits the close of empty nodes.
                finish();
                label.clear();asset.clear();gotName=gotPath=false;
                if(tag.compare(0,6,L"CModel")==0 &&
                   (!attribute(L"id",id) || !attribute(L"Model",asset))) return -1;
            } else if(depth==2 && !id.empty()) {
                if(tag==L"Name" && !gotName) {
                    if(!attribute(L"value",label)) return -1;
                    gotName=true;
                } else if(tag==L"Model" && !gotPath) {
                    if(!attribute(L"value",asset)) return -1;
                    gotPath=true;
                }
            }
        }
        finish();
        // A short output buffer requests a bounded retry. Errors use the reference parser.
        return hr==S_FALSE && used<=32*1024*1024 ? static_cast<int>(used) : -1;
    } catch(...) {return -1;}
}

#include "xml_records.h"
