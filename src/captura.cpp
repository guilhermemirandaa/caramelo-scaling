#include "captura.h"
#include <roapi.h>
#include <winstring.h>
#include <inspectable.h>
// ABI declarada a mao: o MinGW nao traz estas interfaces.
struct Tam { INT32 w, h; };
#define I_(n) struct n : IInspectable
I_(IItem) { STDMETHOD(get_DisplayName)(HSTRING*) = 0; STDMETHOD(get_Size)(Tam*) = 0; };
I_(ISessao) { STDMETHOD(StartCapture)() = 0; };
I_(ISessaoBool) { STDMETHOD(get)(boolean*) = 0; STDMETHOD(put)(boolean) = 0; };     // Session2 e Session3
I_(ISessaoTempo) { STDMETHOD(get)(INT64*) = 0; STDMETHOD(put)(INT64) = 0; };        // Session5
I_(IQuadro) { STDMETHOD(get_Surface)(IInspectable**) = 0; STDMETHOD(get_Tempo)(INT64*) = 0; STDMETHOD(get_Tam)(Tam*) = 0; };
I_(IPool) {
    STDMETHOD(Recreate)(IUnknown*, INT32, INT32, Tam) = 0; STDMETHOD(TryGetNextFrame)(IQuadro**) = 0;
    STDMETHOD(add_)(IUnknown*, INT64*) = 0; STDMETHOD(remove_)(INT64) = 0;
    STDMETHOD(CreateCaptureSession)(IUnknown*, ISessao**) = 0;
};
I_(IPoolEst2) { STDMETHOD(CreateFreeThreaded)(IUnknown*, INT32, INT32, Tam, IPool**) = 0; };
I_(IFechavel) { STDMETHOD(Close)() = 0; };
struct IItemInterop : IUnknown { STDMETHOD(CreateForWindow)(HWND, REFIID, void**) = 0; STDMETHOD(CreateForMonitor)(HMONITOR, REFIID, void**) = 0; };
struct IAcessoDxgi : IUnknown { STDMETHOD(GetInterface)(REFIID, void**) = 0; };
static const GUID G_Item{0x79c3f95b,0x31f7,0x4ec2,{0xa4,0x64,0x63,0x2e,0xf5,0xd3,0x07,0x60}};
static const GUID G_Interop{0x3628e81b,0x3cac,0x4c60,{0xb7,0xf4,0x23,0xce,0x0e,0x0c,0x33,0x56}};
static const GUID G_Pool2{0x589b103f,0x6bbc,0x5df5,{0xa9,0x91,0x02,0xe2,0x8b,0x3b,0x66,0xd5}};
static const GUID G_S2{0x2c39ae40,0x7d2e,0x5044,{0x80,0x4e,0x8b,0x67,0x99,0xd4,0xcf,0x9e}};
static const GUID G_S3{0xf2cdd966,0x22ae,0x5ea1,{0x95,0x96,0x3a,0x28,0x93,0x44,0xc3,0xbe}};
static const GUID G_S5{0x67c0ea62,0x1f85,0x5061,{0x92,0x5a,0x23,0x9b,0xe0,0xac,0x09,0xcb}};
static const GUID G_Fechavel{0x30d5a829,0x7fa4,0x4026,{0x83,0xbb,0xd7,0x5b,0xae,0x4e,0xa9,0x9e}};
static const GUID G_Dxgi{0xa9b3d012,0x3df2,0x4ee3,{0xb8,0xd1,0x86,0x95,0xf4,0x57,0xd3,0xc1}};
static const GUID G_Dispositivo{0xa37624ab,0x8d5f,0x4650,{0x9d,0x3e,0x9e,0xae,0x3d,0x9b,0xc6,0x70}};
static const GUID G_Tex2D{0x6f15aaf2,0xd208,0x4e89,{0x9a,0xb4,0x48,0x95,0x35,0xd3,0x4f,0x9c}};
static const INT32 BGRA8 = 87;

// Carregado em tempo de execucao: assim o app abre mesmo em Windows antigo e avisa.
template <class F> static F Func(const wchar_t* dll, const char* nome) {
    HMODULE m = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    F f = m ? (F)(void*)GetProcAddress(m, nome) : nullptr;
    if (!f) throw Erro("Captura exige Windows 10 1903 ou mais novo");
    return f;
}
static HRESULT Fabrica(const wchar_t* classe, REFIID id, void** p) {
    auto criar = Func<HRESULT(WINAPI*)(PCNZWCH, UINT32, HSTRING*)>(L"combase.dll", "WindowsCreateString");
    auto livrar = Func<HRESULT(WINAPI*)(HSTRING)>(L"combase.dll", "WindowsDeleteString");
    auto obter = Func<HRESULT(WINAPI*)(HSTRING, REFIID, void**)>(L"combase.dll", "RoGetActivationFactory");
    HSTRING s; HRESULT h = criar(classe, (UINT32)wcslen(classe), &s); if (FAILED(h)) return h;
    h = obter(s, id, p); livrar(s); return h;
}
static void FecharObj(ComPtr<IUnknown>& o) {
    if (!o) return;
    IFechavel* f = nullptr;
    if (SUCCEEDED(o->QueryInterface(G_Fechavel, (void**)&f))) { f->Close(); f->Release(); }
    o.Reset();
}
void Captura::Abrir(ID3D11Device* dev, HWND janela) {
    const char* nao = "Captura indisponivel. Exige Windows 10 1903 ou mais novo";
    ComPtr<IDXGIDevice> dx; HR(dev->QueryInterface(__uuidof(IDXGIDevice), (void**)dx.GetAddressOf()), "IDXGIDevice");
    auto conv = Func<HRESULT(WINAPI*)(IDXGIDevice*, IInspectable**)>(L"d3d11.dll", "CreateDirect3D11DeviceFromDXGIDevice");
    ComPtr<IInspectable> insp; HR(conv(dx.Get(), &insp), nao);
    HR(insp->QueryInterface(G_Dispositivo, (void**)dispositivo_.ReleaseAndGetAddressOf()), nao);
    ComPtr<IItemInterop> io; HR(Fabrica(L"Windows.Graphics.Capture.GraphicsCaptureItem", G_Interop, (void**)io.GetAddressOf()), nao);
    IItem* item = nullptr; HR(io->CreateForWindow(janela, G_Item, (void**)&item), "Esta janela nao pode ser capturada");
    item_.Attach(item);
    Tam t{}; HR(item->get_Size(&t), "Tamanho da janela"); w_ = t.w; h_ = t.h;
    ComPtr<IPoolEst2> pe; HR(Fabrica(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", G_Pool2, (void**)pe.GetAddressOf()), nao);
    IPool* pool = nullptr; HR(pe->CreateFreeThreaded(dispositivo_.Get(), BGRA8, 3, t, &pool), "CreateFreeThreaded"); pool_.Attach(pool);
    ISessao* s = nullptr; HR(pool->CreateCaptureSession(item, &s), "CreateCaptureSession"); sessao_.Attach(s);
    ISessaoBool* b; ISessaoTempo* st;
    bool cur = false, borda = false, inter = false;
    if (SUCCEEDED(s->QueryInterface(G_S2, (void**)&b))) { cur = SUCCEEDED(b->put(0)); b->Release(); }
    if (SUCCEEDED(s->QueryInterface(G_S3, (void**)&b))) { borda = SUCCEEDED(b->put(0)); b->Release(); }
    if (SUCCEEDED(s->QueryInterface(G_S5, (void**)&st))) { inter = SUCCEEDED(st->put(10000)); st->Release(); } // 1 ms: libera acima de 60 fps
    HR(s->StartCapture(), "StartCapture");
    Log("Captura %dx%d (sem cursor:%d sem borda:%d intervalo:%d)", w_, h_, cur, borda, inter);
}
bool Captura::Pegar(ComPtr<ID3D11Texture2D>& tex, double& tempo, int& w, int& h) {
    if (!pool_) return false;
    auto* pool = static_cast<IPool*>(pool_.Get());
    IQuadro *q = nullptr, *novo = nullptr;
    while (SUCCEEDED(pool->TryGetNextFrame(&novo)) && novo) { // fica so com o ultimo
        if (q) { ComPtr<IUnknown> v; v.Attach(q); FecharObj(v); }
        q = novo; novo = nullptr;
    }
    if (!q) return false;
    tex.Reset(); FecharObj(quadro_); quadro_.Attach(q);
    INT64 tk = 0; Tam t{}; q->get_Tempo(&tk); q->get_Tam(&t); tempo = tk / 1e7;
    ComPtr<IInspectable> sup; HR(q->get_Surface(&sup), "get_Surface");
    ComPtr<IAcessoDxgi> ac; HR(sup->QueryInterface(G_Dxgi, (void**)ac.GetAddressOf()), "IDirect3DDxgiInterfaceAccess");
    HR(ac->GetInterface(G_Tex2D, (void**)tex.ReleaseAndGetAddressOf()), "textura capturada");
    w = t.w; h = t.h;
    if (t.w != w_ || t.h != h_) { // janela mudou: refaz o pool e espera o proximo quadro
        w_ = t.w; h_ = t.h; tex.Reset(); FecharObj(quadro_);
        if (t.w > 0 && t.h > 0) pool->Recreate(dispositivo_.Get(), BGRA8, 3, t);
        return false;
    }
    return true;
}
void Captura::Fechar() { FecharObj(quadro_); FecharObj(sessao_); FecharObj(pool_); item_.Reset(); dispositivo_.Reset(); }
