#include "gpu.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstring>
void ConstEasu(uint32_t* c, float iw, float ih, float ow, float oh);
void ConstRcas(uint32_t* c, float paradas);

static std::string Recurso(const char* nome) {
    HRSRC r = FindResourceA(nullptr, nome, (LPCSTR)RT_RCDATA);
    if (!r) throw Erro(std::string("Recurso ausente: ") + nome);
    return std::string((const char*)LockResource(LoadResource(nullptr, r)), SizeofResource(nullptr, r));
}
struct Inclusao : ID3DInclude {
    STDMETHOD(Open)(D3D_INCLUDE_TYPE, LPCSTR nome, LPCVOID, LPCVOID* d, UINT* n) override {
        std::string s = Recurso(strstr(nome, "fsr1") ? "FFXFSR1" : "FFXA");
        char* p = new char[s.size()]; memcpy(p, s.data(), s.size());
        *d = p; *n = (UINT)s.size(); return S_OK;
    }
    STDMETHOD(Close)(LPCVOID d) override { delete[] (const char*)d; return S_OK; }
};
static ComPtr<ID3DBlob> Compilar(const char* res, const char* def, const char* alvo) {
    std::string f = Recurso(res); Inclusao inc;
    D3D_SHADER_MACRO m[] = { {def, "1"}, {nullptr, nullptr} };
    ComPtr<ID3DBlob> b, e;
    HRESULT h = D3DCompile(f.data(), f.size(), res, m, &inc, "main", alvo, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e);
    if (FAILED(h)) { if (e) Log("Shader %s: %s", def, (char*)e->GetBufferPointer()); HR(h, "Falha ao compilar shader"); }
    return b;
}
void Gpu::CriarDispositivo() {
    D3D_FEATURE_LEVEL nivel = D3D_FEATURE_LEVEL_11_0;
    HR(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &nivel, 1,
        D3D11_SDK_VERSION, &dev, nullptr, &ctx), "Placa sem suporte a Direct3D 11");
    ComPtr<IDXGIDevice> dx; ComPtr<IDXGIAdapter> ad; DXGI_ADAPTER_DESC d{};
    if (SUCCEEDED(dev.As(&dx))) { dx->SetGPUThreadPriority(7); if (SUCCEEDED(dx->GetAdapter(&ad))) ad->GetDesc(&d); }
    Log("GPU: %ls", d.Description);
    auto cs = [&](const char* r, const char* def, ComPtr<ID3D11ComputeShader>& s) {
        auto b = Compilar(r, def, "cs_5_0"); HR(dev->CreateComputeShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &s), def); };
    double t = Agora();
    cs("SHADERS", "LUMA", csLuma_); cs("SHADERS", "FLUXO", csFluxo_); cs("SHADERS", "MEDIANA", csMed_); cs("SHADERS", "INTERP", csInterp_);
    cs("FSR", "EASU", csEasu_); cs("FSR", "RCAS", csRcas_);
    auto v = Compilar("SHADERS", "VS", "vs_5_0"); HR(dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs_), "VS");
    auto p = Compilar("SHADERS", "PS", "ps_5_0"); HR(dev->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps_), "PS");
    Log("Shaders compilados em %.0f ms", (Agora() - t) * 1000);
    D3D11_SAMPLER_DESC s{}; s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; s.MaxLOD = D3D11_FLOAT32_MAX;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    s.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; HR(dev->CreateSamplerState(&s, &lin_), "sampler");
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; HR(dev->CreateSamplerState(&s, &pto_), "sampler");
    D3D11_BUFFER_DESC b{ 64, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }; HR(dev->CreateBuffer(&b, nullptr, &cb_), "cb");
    D3D11_BLEND_DESC m{}; auto& r = m.RenderTarget[0]; r.BlendEnable = TRUE; r.SrcBlend = D3D11_BLEND_ONE; r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    r.SrcBlendAlpha = D3D11_BLEND_ONE; r.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    r.RenderTargetWriteMask = 15; HR(dev->CreateBlendState(&m, &mistura_), "blend");
}
Tex Gpu::Criar(int w, int h, DXGI_FORMAT f, bool uav, bool mips, bool rt) {
    Tex x; x.w = w; x.h = h;
    D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = mips ? 0 : 1; d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (uav ? D3D11_BIND_UNORDERED_ACCESS : 0) | (mips || rt ? D3D11_BIND_RENDER_TARGET : 0);
    d.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    HR(dev->CreateTexture2D(&d, nullptr, &x.t), "Falha ao criar textura");
    HR(dev->CreateShaderResourceView(x.t.Get(), nullptr, &x.s), "srv");
    if (uav) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{}; u.Format = f; u.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
        HR(dev->CreateUnorderedAccessView(x.t.Get(), &u, &x.u), "uav");
    }
    return x;
}
void Gpu::Preparar(int sw, int sh, int ow, int oh, const Config& c) {
    srcW = sw; srcH = sh; outW = ow; outH = oh; cfg_ = c; n_ = 0; ultA_ = -1; final_ = nullptr;
    bh_ = c.qualidade == 0 ? 256 : c.qualidade == 1 ? 384 : 576;
    bw_ = std::clamp((int)std::lround(double(sw) / sh * bh_ / 64) * 64, 64, 2048);
    bool fg = c.fg != FG_OFF;
    for (auto& q : anel_) {
        q = Quadro();
        q.cor = Criar(sw, sh, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        if (fg) {
            q.luma = Criar(bw_, bh_, DXGI_FORMAT_R16_FLOAT, true, true);
            q.fluxo = Criar(bw_ / 2, bh_ / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, true, true);
        }
    }
    if (fg) {
        for (int l = 0; l < NIV; l++) {
            tmp_[l] = Criar(bw_ >> (l + 1), bh_ >> (l + 1), DXGI_FORMAT_R16G16B16A16_FLOAT, true);
            lim_[l] = Criar(bw_ >> (l + 1), bh_ >> (l + 1), DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        }
        interp_ = Criar(sw, sh, DXGI_FORMAT_R8G8B8A8_UNORM, true);
    }
    if (c.escala == ESC_FSR) {
        easu_ = Criar(ow, oh, DXGI_FORMAT_R8G8B8A8_UNORM, true);
        rcas_ = Criar(ow, oh, DXGI_FORMAT_R8G8B8A8_UNORM, true);
    }
    Log("Entrada %dx%d, saida %dx%d, fluxo %dx%d", sw, sh, ow, oh, bw_, bh_);
}
void Gpu::Rodar(ID3D11ComputeShader* cs, std::initializer_list<ID3D11ShaderResourceView*> e, Tex& s, const void* cb, size_t tam) {
    char b[64] = {}; memcpy(b, cb, std::min<size_t>(tam, 64)); ctx->UpdateSubresource(cb_.Get(), 0, nullptr, b, 0, 0);
    ID3D11SamplerState* sm[] = { lin_.Get(), pto_.Get() };
    ctx->CSSetShader(cs, nullptr, 0); ctx->CSSetConstantBuffers(0, 1, cb_.GetAddressOf()); ctx->CSSetSamplers(0, 2, sm);
    ctx->CSSetUnorderedAccessViews(0, 1, s.u.GetAddressOf(), nullptr); ctx->CSSetShaderResources(0, (UINT)e.size(), e.begin());
    ctx->Dispatch((s.w + 7) / 8, (s.h + 7) / 8, 1);
    ID3D11ShaderResourceView* z[3] = {}; ID3D11UnorderedAccessView* zu = nullptr;
    ctx->CSSetShaderResources(0, 3, z); ctx->CSSetUnorderedAccessViews(0, 1, &zu, nullptr);
}
struct CB { float bw, bh, nw, nh, fw, fh, nivel, topo, fase, p[3]; };
void Gpu::CalcularFluxo(Quadro& a, Quadro& b) {
    for (int l = NIV - 1; l >= 0; l--) {
        CB c{ (float)bw_, (float)bh_, float(bw_ >> l), float(bh_ >> l), (float)tmp_[l].w, (float)tmp_[l].h, (float)l, l == NIV - 1 ? 1.f : 0.f };
        Rodar(csFluxo_.Get(), { a.luma.s.Get(), b.luma.s.Get(), l < NIV - 1 ? lim_[l + 1].s.Get() : nullptr }, tmp_[l], &c, sizeof c);
        Rodar(csMed_.Get(), { tmp_[l].s.Get() }, l ? lim_[l] : b.fluxo, &c, sizeof c);
    }
    ctx->GenerateMips(b.fluxo.s.Get());
}
void Gpu::GarantirFluxo(Quadro& a, Quadro& b) {
    if (b.temFluxo) return;
    for (Quadro* q : { &a, &b }) if (!q->temLuma) {
        CB c{ (float)bw_, (float)bh_ }; Rodar(csLuma_.Get(), { q->cor.s.Get() }, q->luma, &c, sizeof c);
        ctx->GenerateMips(q->luma.s.Get()); q->temLuma = true;
    }
    CalcularFluxo(a, b); b.temFluxo = true; fluxos++;
}
void Gpu::Empurrar(ID3D11Texture2D* o, int x, int y, double tempo) {
    Quadro& q = anel_[n_ % N];
    D3D11_BOX bx{ (UINT)x, (UINT)y, 0, UINT(x + srcW), UINT(y + srcH), 1 };
    ctx->CopySubresourceRegion(q.cor.t.Get(), 0, 0, 0, 0, o, 0, &bx);
    q.tempo = tempo;
    q.temLuma = q.temFluxo = false;
    n_++;
}
ID3D11ShaderResourceView* Gpu::Escalar(ID3D11ShaderResourceView* e) {
    if (cfg_.escala != ESC_FSR) return e;
    uint32_t c[16] = {};
    ConstEasu(c, (float)srcW, (float)srcH, (float)outW, (float)outH);
    Rodar(csEasu_.Get(), { e }, easu_, c, sizeof c);
    if (cfg_.nitidez <= 0) return easu_.s.Get();
    memset(c, 0, sizeof c); ConstRcas(c, 2.0f * (1 - cfg_.nitidez / 100.f));
    Rodar(csRcas_.Get(), { easu_.s.Get() }, rcas_, c, sizeof c);
    return rcas_.s.Get();
}
bool Gpu::Compor(double tempo, bool interpolar) {
    if (!n_) return false;
    long long i = n_ - 1, velho = std::max(0LL, n_ - N);
    double f = 0;
    if (interpolar) {
        while (i > velho && anel_[i % N].tempo > tempo) i--;
        if (i < n_ - 1 && anel_[i % N].tempo <= tempo) {
            double g = anel_[(i + 1) % N].tempo - anel_[i % N].tempo;
            f = g > 0 && g < 0.25 ? (tempo - anel_[i % N].tempo) / g : 0; // pausa longa: nao interpola
            int m = cfg_.fg == FG_ADAPT ? 0 : cfg_.fg + 1;
            if (m) f = std::floor(f * m + 1e-6) / m;
            else if (f < 0.04) f = 0;
            else if (f > 0.96) { f = 0; i++; }
        }
    }
    if (i == ultA_ && std::fabs(f - ultF_) < 1e-4) return false;
    ultA_ = i; ultF_ = f;
    auto* e = anel_[i % N].cor.s.Get();
    if (f > 0) {
        Quadro &a = anel_[i % N], &b = anel_[(i + 1) % N];
        GarantirFluxo(a, b);
        CB c{ (float)bw_, (float)bh_ }; c.fase = (float)f;
        Rodar(csInterp_.Get(), { a.cor.s.Get(), b.cor.s.Get(), b.fluxo.s.Get() }, interp_, &c, sizeof c);
        e = interp_.s.Get();
    }
    final_ = Escalar(e);
    return true;
}
void Gpu::Desenhar(ID3D11ShaderResourceView* s, float x, float y, float w, float h, bool alfa, bool ponto) {
    D3D11_VIEWPORT v{ x, y, w, h, 0, 1 }; ctx->RSSetViewports(1, &v);
    ctx->IASetInputLayout(nullptr); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs_.Get(), nullptr, 0); ctx->PSSetShader(ps_.Get(), nullptr, 0);
    ctx->PSSetSamplers(0, 1, ponto ? pto_.GetAddressOf() : lin_.GetAddressOf());
    ctx->PSSetShaderResources(0, 1, &s); ctx->OMSetBlendState(alfa ? mistura_.Get() : nullptr, nullptr, ~0u);
    ctx->Draw(3, 0);
    ID3D11ShaderResourceView* z = nullptr; ctx->PSSetShaderResources(0, 1, &z);
}
void Gpu::MediaFluxo(float* v) {
    auto& f = anel_[(n_ - 1) % N].fluxo; D3D11_TEXTURE2D_DESC d; f.t->GetDesc(&d); UINT m = d.MipLevels - 1;
    d.Width = d.Height = d.MipLevels = 1; d.Usage = D3D11_USAGE_STAGING; d.BindFlags = d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> t; HR(dev->CreateTexture2D(&d, nullptr, &t), "staging"); ctx->CopySubresourceRegion(t.Get(), 0, 0, 0, 0, f.t.Get(), m, nullptr);
    D3D11_MAPPED_SUBRESOURCE p; HR(ctx->Map(t.Get(), 0, D3D11_MAP_READ, 0, &p), "map"); auto* h = (uint16_t*)p.pData;
    for (int i = 0; i < 4; i++) { int e = (h[i] >> 10) & 31, q = h[i] & 1023; float x = e ? std::ldexp(1.f + q / 1024.f, e - 15) : std::ldexp(q / 1024.f, -14); v[i] = h[i] & 0x8000 ? -x : x; }
    ctx->Unmap(t.Get(), 0);
}
