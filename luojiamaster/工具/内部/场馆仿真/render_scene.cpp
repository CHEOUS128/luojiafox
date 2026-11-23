// Offline venue renderer. The source mesh stays on the authoring PC.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <fcntl.h>
#include <io.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
using Microsoft::WRL::ComPtr;
using namespace DirectX;
namespace fs = std::filesystem;
constexpr unsigned width = 640, height = 360;
void check(HRESULT result, const char *name) {
    if (FAILED(result))
        throw std::runtime_error(std::string(name) + " hr " + std::to_string(result));
}
void read(std::istream &input, void *data, size_t count) {
    if (!input.read(static_cast<char *>(data), count))
        throw std::runtime_error("truncated source data");
}
struct Mesh {
    ComPtr<ID3D11Buffer> vertices, indices;
    ComPtr<ID3D11ShaderResourceView> tex;
    UINT count{};
};
struct Pose {
    float eye[3], yaw, pitch, actor[8][4];
};
struct Params {
    XMFLOAT4X4 viewProjection;
    XMFLOAT4 move, flags;
    XMFLOAT4 carts[8];
};
const char *shader = R"(
cbuffer Matrices:register(b0) { row_major float4x4 vp; float4 move; float4 flags; float4 carts[8];}
Texture2D<float4> atlas:register(t0); SamplerState samp:register(s0);
struct Vary{float4 clip:SV_Position;float4 tint:COLOR;float2 uv:TEXCOORD;float3 world:TEXCOORD1;float3 local:TEXCOORD2;};
Vary VS(int4 xyz:POSITION,float4 tint:COLOR,float2 uv:TEXCOORD){
    Vary o;float3 p=xyz.xyz/1024.;
    float a=move.w;float2 xz=float2(p.x*cos(a)-p.z*sin(a),p.x*sin(a)+p.z*cos(a));
    p=float3(xz.x,p.y,xz.y)+move.xyz;
    o.clip=mul(float4(p,1),vp);o.tint=tint;o.uv=uv;o.world=p;o.local=xyz.xyz/1024.;return o;
}
float4 PS(Vary v):SV_Target{
    float3 c=v.tint.rgb;
    if(v.tint.a>.5)c*=atlas.Sample(samp,v.uv).rgb;
    if(flags.x>.5 && c.r>c.b*2.0)c=c.bgr*float3(.95,1.25,1.15);
    if(flags.y>0 && abs(v.local.z)>.210 && abs(v.local.z)<.227 && abs(v.local.x)<.062 && abs(v.local.y-.29)<.067) {
        float2 p=float2(v.local.x*8,(v.local.y-.29)*8);
        if(v.local.z<0)p.x=-p.x;
        bool left=p.x<-.17 && p.x>-.30, right=p.x>.15 && p.x<.28;
        bool horizontal=abs(p.x)<.26, top=abs(p.y-.40)<.055;
        bool mid=abs(p.y)<.055, bottom=abs(p.y+.40)<.055;
        bool ink=(right && abs(p.y)<.43) || (horizontal && ((top && flags.y!=1 && flags.y!=4) || (mid && (flags.y==3 || flags.y==4)) || (bottom && flags.y==3))) || (left && flags.y==4 && p.y>=0 && p.y<.45);
        if(ink)c=float3(.94,.94,.91);
    }
    if(flags.z>.5){
        float shade=1;
        [unroll]for(int i=0;i<8;i++){
            float2 delta=v.world.xz-carts[i].xz;
            float contact=(1.0-smoothstep(.06,.57,length(delta)))*(1.0-smoothstep(.02,.35,abs(v.world.y-carts[i].y)));
            shade=min(shade,1.0-.52*contact);
        }
        c*=shade;
        // Fine pavement grain is distance-faded to stay quiet in motion.
        float2 cell=floor(v.world.xz*42);
        float grain=frac(sin(dot(cell,float2(17.41,73.27)))*3542.53)-.5;
        c+=grain*.024*saturate(v.clip.w*1.6);
    }
    // Subtle distance haze separates the real mesh's layers from the hall.
    c=lerp(c,float3(.70,.76,.79),saturate(v.clip.w>0 ? (.0008/max(v.clip.w,.0001)) : 0));
    return float4(saturate(c),1);
}
)";
class Scene {
  public:
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> dc;
    ComPtr<ID3D11Texture2D> target, resolved, staging, depth;
    UINT samples = 1;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11SamplerState> sampler;
    Mesh venue, hall, cart;
    Scene(const fs::path &source, const fs::path &work) {
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                       D3D11_SDK_VERSION, &device, nullptr, &dc);
        if (FAILED(hr))
            check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                    D3D11_SDK_VERSION, &device, nullptr, &dc),
                  "WARP device");
        std::cerr << (SUCCEEDED(hr) ? "Hardware" : "WARP") << " D3D11 renderer\n";
        D3D11_TEXTURE2D_DESC td{};
        td.Width = width;
        td.Height = height;
        td.MipLevels = td.ArraySize = 1;
        UINT colorLevels = 0, depthLevels = 0;
        device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, 4, &colorLevels);
        device->CheckMultisampleQualityLevels(DXGI_FORMAT_D32_FLOAT, 4, &depthLevels);
        samples = colorLevels && depthLevels ? 4 : 1;
        td.SampleDesc.Count = samples;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.BindFlags = D3D11_BIND_RENDER_TARGET;
        check(device->CreateTexture2D(&td, nullptr, &target), "color target");
        check(device->CreateRenderTargetView(target.Get(), nullptr, &rtv), "rtv");
        td.SampleDesc.Count = 1;
        td.BindFlags = 0;
        check(device->CreateTexture2D(&td, nullptr, &resolved), "resolve buffer");
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&td, nullptr, &staging), "readback");
        td.SampleDesc.Count = samples;
        td.Format = DXGI_FORMAT_D32_FLOAT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.CPUAccessFlags = 0;
        check(device->CreateTexture2D(&td, nullptr, &depth), "depth");
        check(device->CreateDepthStencilView(depth.Get(), nullptr, &dsv), "dsv");
        ID3D11RenderTargetView *views[] = {rtv.Get()};
        dc->OMSetRenderTargets(1, views, dsv.Get());
        D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
        dc->RSSetViewports(1, &viewport);
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        rs.MultisampleEnable = TRUE;
        check(device->CreateRasterizerState(&rs, &raster), "raster");
        dc->RSSetState(raster.Get());
        auto compile = [](const char *entry, const char *profile) {
            ComPtr<ID3DBlob> blob, errors;
            auto r = D3DCompile(shader, strlen(shader), nullptr, nullptr, nullptr, entry, profile,
                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
            if (errors)
                std::cerr << static_cast<char *>(errors->GetBufferPointer()) << "\n";
            check(r, entry);
            return blob;
        };
        auto vertex = compile("VS", "vs_5_0"), pixel = compile("PS", "ps_5_0");
        check(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(),
                                         nullptr, &vs),
              "vs");
        check(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr,
                                        &ps),
              "ps");
        D3D11_INPUT_ELEMENT_DESC input[] = {
            {"POSITION", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R16G16_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}};
        check(device->CreateInputLayout(input, 3, vertex->GetBufferPointer(),
                                        vertex->GetBufferSize(), &layout),
              "layout");
        dc->IASetInputLayout(layout.Get());
        dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        dc->VSSetShader(vs.Get(), nullptr, 0);
        dc->PSSetShader(ps.Get(), nullptr, 0);
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(Params);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check(device->CreateBuffer(&bd, nullptr, &cb), "cb");
        dc->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
        dc->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        check(device->CreateSamplerState(&sd, &sampler), "sampler");
        dc->PSSetSamplers(0, 1, sampler.GetAddressOf());
        venue = load(source);
        hall = load(work / L"hall.mesh");
        cart = load(work / L"cart.mesh");
    }
    Mesh load(const fs::path &path) {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            throw std::runtime_error("missing mesh");
        struct H {
            char magic[8];
            uint32_t n, k, w, h;
        } h;
        read(file, &h, sizeof(h));
        if (memcmp(h.magic, "RMUF27V1", 8) || !h.n || h.n > 9000000 || !h.k || h.k > 28000000 ||
            !h.w || h.w > 4096 || !h.h || h.h > 4096)
            throw std::runtime_error("bad mesh header");
        if (fs::file_size(path) != sizeof(h) + 16ull * h.n + 4ull * h.k + 4ull * h.w * h.h)
            throw std::runtime_error("bad mesh length");
        Mesh m;
        m.count = h.k;
        auto buffer = [&](UINT len, UINT bind, ComPtr<ID3D11Buffer> &output) {
            std::vector<char> bytes(len);
            read(file, bytes.data(), len);
            D3D11_BUFFER_DESC desc{};
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = bind;
            desc.ByteWidth = len;
            D3D11_SUBRESOURCE_DATA init{bytes.data(), 0, 0};
            check(device->CreateBuffer(&desc, &init, &output), "GPU buffer");
        };
        buffer(h.n * 16, D3D11_BIND_VERTEX_BUFFER, m.vertices);
        buffer(h.k * 4, D3D11_BIND_INDEX_BUFFER, m.indices);
        std::vector<char> tex(size_t(h.w) * h.h * 4);
        read(file, tex.data(), tex.size());
        D3D11_TEXTURE2D_DESC d{};
        d.Width = h.w;
        d.Height = h.h;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA initial{tex.data(), h.w * 4, 0};
        ComPtr<ID3D11Texture2D> t;
        check(device->CreateTexture2D(&d, &initial, &t), "texture");
        check(device->CreateShaderResourceView(t.Get(), nullptr, &m.tex), "shader texture");
        return m;
    }
    void drawMesh(const Mesh &mesh, const Params &params) {
        dc->UpdateSubresource(cb.Get(), 0, nullptr, &params, 0, 0);
        UINT stride = 16, offset = 0;
        dc->IASetVertexBuffers(0, 1, mesh.vertices.GetAddressOf(), &stride, &offset);
        dc->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
        dc->PSSetShaderResources(0, 1, mesh.tex.GetAddressOf());
        dc->DrawIndexed(mesh.count, 0, 0);
    }
    void frame(const Pose &p, int cameraActor) {
        const float clear[4] = {.72f, .76f, .78f, 1};
        dc->ClearRenderTargetView(rtv.Get(), clear);
        dc->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        const float cp = cosf(p.pitch);
        auto view =
            XMMatrixLookToRH(XMVectorSet(p.eye[0], p.eye[1], p.eye[2], 1),
                             XMVectorSet(cp * cosf(p.yaw), sinf(p.pitch), cp * sinf(p.yaw), 0),
                             XMVectorSet(0, 1, 0, 0));
        Params params{};
        XMStoreFloat4x4(&params.viewProjection,
                        view * XMMatrixPerspectiveFovRH(.99f, float(width) / height, .10f, 65.f));
        for (int i = 0; i < 8; i++) {
            auto a = p.actor[i];
            params.carts[i] = {a[0], a[1], a[2], 0};
        }
        drawMesh(hall, params);
        params.flags.z = 1;
        drawMesh(venue, params);
        params.flags.z = 0;
        constexpr int numbers[] = {1, 3, 4, 7, 1, 3, 4, 7};
        for (int i = 0; i < 8; i++) {
            if (i == cameraActor || p.actor[i][1] < -20.f)
                continue;
            auto a = p.actor[i];
            params.move = {a[0], a[1], a[2], a[3]};
            params.flags.x = i >= 4;
            params.flags.y = float(numbers[i]);
            drawMesh(cart, params);
        }
        if (samples > 1) {
            dc->ResolveSubresource(resolved.Get(), 0, target.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
            dc->CopyResource(staging.Get(), resolved.Get());
        } else
            dc->CopyResource(staging.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read frame");
        const char *row = static_cast<char *>(mapped.pData);
        for (unsigned y = 0; y < height; y++, row += mapped.RowPitch)
            if (fwrite(row, 4, width, stdout) != width)
                throw std::runtime_error("encoder pipe closed");
        dc->Unmap(staging.Get(), 0);
    }
};
int wmain(int argc, wchar_t **argv) {
    try {
        if (argc != 5 || std::wstring(argv[3]) != L"--camera")
            throw std::runtime_error("usage: render_scene venue.mesh work-dir --camera actor-index");
        const int cameraActor = std::stoi(argv[4]);
        if (cameraActor < 0 || cameraActor >= 8)
            throw std::runtime_error("camera actor index outside scene");
        const fs::path work = argv[2];
        const fs::path posePath = work / L"poses.bin";
        const auto length = fs::file_size(posePath);
        if (!length || length % sizeof(Pose) || length > sizeof(Pose) * 20000)
            throw std::runtime_error("invalid pose file size");
        std::vector<Pose> poses(static_cast<size_t>(length / sizeof(Pose)));
        std::ifstream f(posePath, std::ios::binary);
        read(f, poses.data(), static_cast<size_t>(length));
        const auto last = static_cast<int>(poses.size());
        Scene scene(argv[1], work);
        _setmode(_fileno(stdout), _O_BINARY);
        setvbuf(stdout, nullptr, _IOFBF, 1 << 20);
        for (int i = 0; i < last; ++i) {
            scene.frame(poses[i], cameraActor);
            if (!(i % 640))
                std::cerr << "frame " << i << "/" << last << "\n";
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 2;
    }
}
