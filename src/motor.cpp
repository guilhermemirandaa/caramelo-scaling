#include "gpu.h"
#include "captura.h"
#include <dwmapi.h>
#include <thread>
#include <cmath>
#include <algorithm>
#include <memory>

static std::atomic<bool> g_parar{false}, g_rodando{false}, g_fgLigado{true}, g_semFoco{false};
static std::thread g_thread;

static LRESULT CALLBACK ProcSobre(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { g_parar = true; return 0; }
    if (m == WM_KEYDOWN && w == VK_SPACE) { g_fgLigado = !g_fgLigado; return 0; }
    if (m == WM_CLOSE) { g_parar = true; return 0; }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}
struct Janela { HWND h = nullptr; ~Janela() { if (h) DestroyWindow(h); } };

// Imagem 32 bits desenhada por GDI e enviada para a GPU (cursor e contador)
struct Tela {
    HDC dc; HBITMAP bmp; HGDIOBJ antes; uint32_t* px; int w, h;
    Tela(int w_, int h_) : w(w_), h(h_) {
        BITMAPINFO b{}; b.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
        dc = CreateCompatibleDC(nullptr); bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void**)&px, nullptr, 0); antes = SelectObject(dc, bmp);
    }
    ~Tela() { SelectObject(dc, antes); DeleteObject(bmp); DeleteDC(dc); }
};
struct Cursor {
    Tex tex; HCURSOR atual = nullptr; int hx = 0, hy = 0;
    bool Atualizar(Gpu& g, HCURSOR c) {
        if (c == atual) return tex.t != nullptr;
        atual = c; tex = Tex(); ICONINFO ii{};
        if (!c) return false;
        if (!GetIconInfo(c, &ii)) { c = LoadCursorW(nullptr, IDC_ARROW); if (!GetIconInfo(c, &ii)) return false; } // sem acesso ao icone: usa a seta
        BITMAP bm{}; GetObjectW(ii.hbmMask, sizeof bm, &bm);
        int w = bm.bmWidth, h = ii.hbmColor ? bm.bmHeight : bm.bmHeight / 2;
        hx = ii.xHotspot; hy = ii.yHotspot;
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        DeleteObject(ii.hbmMask);
        if (w <= 0 || h <= 0 || w > 512 || h > 512) return false;
        // desenha sobre preto e sobre branco; a diferenca revela o alfa
        Tela p(w, h), b(w, h); std::fill(b.px, b.px + w * h, 0xFFFFFF); std::fill(p.px, p.px + w * h, 0);
        DrawIconEx(p.dc, 0, 0, c, w, h, 0, nullptr, DI_NORMAL); DrawIconEx(b.dc, 0, 0, c, w, h, 0, nullptr, DI_NORMAL); GdiFlush();
        std::vector<uint32_t> o(w * h);
        for (int i = 0; i < w * h; i++) {
            int a = 255 - (int((b.px[i] >> 8) & 255) - int((p.px[i] >> 8) & 255));
            o[i] = (uint32_t)std::clamp(a, 0, 255) << 24 | (p.px[i] & 0xFFFFFF);
        }
        tex = g.Criar(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        g.ctx->UpdateSubresource(tex.t.Get(), 0, nullptr, o.data(), w * 4, 0);
        return true;
    }
};
struct Contador {
    Tex tex; enum { H = 26 }; int W = 0;
    void Atualizar(Gpu& g, double ent, double sai, int dica) { // dica: -1 nada, 0 GPU cheia, >0 limite sugerido
        int w = dica < 0 ? 190 : 400; if (w != W) { W = w; tex = Tex(); }
        Tela t(W, H); std::fill(t.px, t.px + W * H, 0);
        HFONT f = CreateFontW(-18, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        HGDIOBJ a = SelectObject(t.dc, f); SetBkMode(t.dc, TRANSPARENT); SetTextColor(t.dc, 0xFFFFFF);
        wchar_t s[96]; int n = swprintf(s, 96, L"%.0f \x2192 %.0f fps", ent, sai);
        if (dica > 0) swprintf(s + n, 96 - n, L"  |  limite o jogo a %d", dica); else if (dica == 0) swprintf(s + n, 96 - n, L"  |  placa sobrecarregada");
        RECT r{ 8, 0, W, H }; DrawTextW(t.dc, s, -1, &r, DT_SINGLELINE | DT_VCENTER); GdiFlush();
        for (int i = 0; i < W * H; i++) { uint32_t v = t.px[i] & 255; t.px[i] = std::max<uint32_t>(v, 170) << 24 | v * 0x010101; }
        SelectObject(t.dc, a); DeleteObject(f);
        if (!tex.t) tex = g.Criar(W, H, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        g.ctx->UpdateSubresource(tex.t.Get(), 0, nullptr, t.px, W * 4, 0);
    }
};
// Esconde o cursor do sistema enquanto a imagem esta ampliada. Volta sozinho se o app fechar.
struct Oculta {
    BOOL(WINAPI* ini)() = nullptr; BOOL(WINAPI* fim)() = nullptr; BOOL(WINAPI* mostra)(BOOL) = nullptr; bool on = false, preso = false;
    Oculta() {
        if (HMODULE m = LoadLibraryExW(L"Magnification.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            ini = (decltype(ini))(void*)GetProcAddress(m, "MagInitialize"); fim = (decltype(fim))(void*)GetProcAddress(m, "MagUninitialize");
            mostra = (decltype(mostra))(void*)GetProcAddress(m, "MagShowSystemCursor");
        }
        if (ini && !ini()) mostra = nullptr;
    }
    void Definir(bool v) { if (mostra && v != on && mostra(!v)) on = v; }
    void Prender(const RECT& r) { ClipCursor(&r); preso = true; }
    ~Oculta() { Definir(false); if (preso) ClipCursor(nullptr); if (fim) fim(); }
};
// Cena de teste a 30 fps
struct Demo {
    enum { W = 640, H = 360 }; Tex tex; std::vector<uint32_t> px = std::vector<uint32_t>(W * H); double prox = 0; long long n = 0;
    bool Pegar(Gpu& g, double& t) {
        double a = Agora(); if (a < prox) return false;
        prox = prox == 0 || a - prox > 0.1 ? a + 1 / 30. : prox + 1 / 30.;
        double s = n++ / 30.; int rol = int(s * 180);
        double bx = W / 2 + sin(s * 2) * 230, by = H / 2 + cos(s * 3) * 110;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            int u = x + rol; uint32_t hsh = uint32_t((u >> 5) * 73856093) ^ uint32_t((y >> 5) * 19349663); hsh ^= hsh >> 13;
            int v = 40 + (hsh & 63) + ((u & 31) < 2 || (y & 31) < 2 ? 60 : 0);
            uint32_t c = v << 16 | (v + 10) << 8 | (v + 40);
            double dx = x - bx, dy = y - by, d = dx * dx + dy * dy;
            if (d < 40 * 40) c = d < 30 * 30 ? (int(dx + 200) / 10 + int(dy + 200) / 10) & 1 ? 0xFFB020 : 0xE04030 : 0xFFFFFF;
            px[y * W + x] = c | 0xFF000000;
        }
        if (!tex.t) tex = g.Criar(W, H, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        g.ctx->UpdateSubresource(tex.t.Get(), 0, nullptr, px.data(), W * 4, 0);
        t = a; return true;
    }
};
static bool AreaCliente(HWND h, RECT& tela, POINT& recorte) {
    RECT c, b; POINT o{ 0, 0 };
    if (!GetClientRect(h, &c) || !ClientToScreen(h, &o) || c.right <= 0 || c.bottom <= 0) return false;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &b, sizeof b))) GetWindowRect(h, &b);
    tela = { o.x, o.y, o.x + c.right, o.y + c.bottom };
    recorte = { std::max(0L, o.x - b.left), std::max(0L, o.y - b.top) };
    return true;
}
// Devolve true para reiniciar (tamanho da janela mudou)
static bool Sessao(Gpu& gpu, HWND ui, HWND alvo, const Config& cfg, bool demo, double fimEm) {
    RECT area{ 0, 0, Demo::W, Demo::H }; POINT rec{ 0, 0 };
    if (!demo && !AreaCliente(alvo, area, rec)) throw Erro("Janela sem area visivel");
    int sw = area.right - area.left, sh = area.bottom - area.top;
    if (sw < 64 || sh < 64) throw Erro("Janela pequena demais");
    MONITORINFOEXW mi{}; mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(demo ? ui : alvo, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT jan = cfg.escala == ESC_NENHUMA ? area : mi.rcMonitor;
    if (demo) { jan = { 0, 0, 1280, 720 }; OffsetRect(&jan, (mi.rcMonitor.left + mi.rcMonitor.right - 1280) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom - 720) / 2); }
    int jw = jan.right - jan.left, jh = jan.bottom - jan.top;
    double k = std::min(double(jw) / sw, double(jh) / sh);
    if (cfg.escala == ESC_PIXEL && k >= 1) k = std::floor(k);
    if (cfg.escala == ESC_NENHUMA) k = 1;
    int ow = std::max(1, (int)std::lround(sw * k)), oh = std::max(1, (int)std::lround(sh * k)), ox = (jw - ow) / 2, oy = (jh - oh) / 2;
    Config cf = cfg; if (cf.escala == ESC_FSR && k <= 1.0) cf.escala = ESC_LINEAR; // FSR 1 so amplia
    bool mapear = !demo && (ow != sw || oh != sh || jan.left + ox != area.left || jan.top + oy != area.top);

    WNDCLASSW wc{}; wc.lpfnWndProc = ProcSobre; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"CarameloSobreposicao"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    Janela j; DWORD ex = demo ? 0 : WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
    j.h = CreateWindowExW(ex, wc.lpszClassName, demo ? L"Caramelo Scaling - demonstra\x00E7\x00E3o" : L"Caramelo Scaling", WS_POPUP, jan.left, jan.top, jw, jh, nullptr, nullptr, wc.hInstance, nullptr);
    if (!j.h) throw Erro("Falha ao criar a sobreposicao");
    if (!demo) SetLayeredWindowAttributes(j.h, 0, 255, LWA_ALPHA);

    ComPtr<IDXGIDevice> dx; ComPtr<IDXGIAdapter> ad; ComPtr<IDXGIFactory2> fab; ComPtr<IDXGISwapChain1> sc;
    HR(gpu.dev.As(&dx), "IDXGIDevice"); HR(dx->GetAdapter(&ad), "GetAdapter"); HR(ad->GetParent(__uuidof(IDXGIFactory2), (void**)fab.GetAddressOf()), "IDXGIFactory2");
    DXGI_SWAP_CHAIN_DESC1 d{}; d.Width = jw; d.Height = jh; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 3; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; d.Scaling = DXGI_SCALING_NONE; d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    HR(fab->CreateSwapChainForHwnd(gpu.dev.Get(), j.h, &d, nullptr, nullptr, &sc), "CreateSwapChain");
    fab->MakeWindowAssociation(j.h, DXGI_MWA_NO_ALT_ENTER);
    HANDLE espera = nullptr; ComPtr<IDXGISwapChain2> sc2;
    if (SUCCEEDED(sc.As(&sc2))) { sc2->SetMaximumFrameLatency(1); espera = sc2->GetFrameLatencyWaitableObject(); }
    std::unique_ptr<void, void(*)(void*)> guarda(espera, [](void* h) { if (h) CloseHandle(h); });

    DEVMODEW dm{}; dm.dmSize = sizeof dm; EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm);
    double hz = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60, vsync = 1 / hz;
    double passo = cfg.fg == FG_ADAPT && cfg.alvo > 0 && cfg.alvo < hz ? 1.0 / cfg.alvo : 0; // 0 = todo quadro do monitor
    Log("Opcoes: escala %d nitidez %d fg %d alvo %d qualidade %d", cfg.escala, cfg.nitidez, cfg.fg, cfg.alvo, cfg.qualidade);
    Log("Monitor %.0f Hz, sobreposicao %dx%d, mapear cursor %d", hz, jw, jh, mapear);

    gpu.Preparar(sw, sh, ow, oh, cf);
    Demo dem; Captura cap; if (!demo) cap.Abrir(gpu.dev.Get(), alvo);
    Cursor cur; Contador cont; std::unique_ptr<Oculta> oc; if (mapear) oc.reset(new Oculta);
    double T = 1 / 60., atraso = 0.004, ultimo = 0, ini = Agora(), medIni = ini, foraDesde = 0, checar = 0; int nEnt = 0, nSai = 0, ruins = 0; bool visivel = false;
    ComPtr<ID3D11Texture2D> tx;
    while (!g_parar) {
        if (espera) WaitForSingleObjectEx(espera, 100, FALSE);
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        double ag = Agora();
        if (fimEm > 0 && ag > fimEm) { g_parar = true; break; }
        if (!demo && ag > checar) {
            checar = ag + 0.05;
            if (!IsWindow(alvo) || IsIconic(alvo)) { g_parar = true; break; }
            HWND fg = GetForegroundWindow(); DWORD pa = 0, pf = 0; GetWindowThreadProcessId(alvo, &pa); if (fg) GetWindowThreadProcessId(fg, &pf);
            if (pa != pf) { if (!foraDesde) foraDesde = ag; else if (ag - foraDesde > 0.3) { Log("Alvo perdeu o foco"); g_semFoco = true; g_parar = true; break; } } else foraDesde = 0;
            RECT a2; POINT r2;
            if (AreaCliente(alvo, a2, r2)) {
                if (a2.right - a2.left != sw || a2.bottom - a2.top != sh) return true;
                if (!EqualRect(&a2, &area) && cfg.escala == ESC_NENHUMA) SetWindowPos(j.h, HWND_TOPMOST, a2.left, a2.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                area = a2; rec = r2;
            }
            if (oc && visivel && !foraDesde) oc->Prender(area);
        }
        double t; int cw = sw, ch = sh; bool novo;
        if (demo) { novo = dem.Pegar(gpu, t); tx = dem.tex.t; } else novo = cap.Pegar(tx, t, cw, ch);
        if (novo && rec.x + sw <= cw && rec.y + sh <= ch && t > ultimo) {
            gpu.Empurrar(tx.Get(), rec.x, rec.y, t);
            double dt = t - ultimo; if (ultimo > 0 && dt < 0.25) T += (dt - T) * 0.1;
            // sobe na hora, desce devagar: evita perder quadros gerados
            double at = std::clamp(Agora() - t, 0.0, 0.05) + vsync * 0.25; atraso = at > atraso ? at : atraso + (at - atraso) * 0.02; ultimo = t; nEnt++;
        }
        // mostra o passado proximo: so assim o quadro seguinte ja existe
        bool inter = cf.fg != FG_OFF && g_fgLigado && T > std::max(vsync, passo) * 1.15;
        double ct = Agora() - (T * 1.05 + atraso); if (passo > 0) ct = std::floor(ct / passo) * passo;
        if (gpu.Compor(ct, inter)) nSai++;
        if (!gpu.Resultado()) { if (ag - ini > 4) throw Erro("Nenhum quadro capturado. Use o jogo em janela ou janela sem borda"); if (!espera || !visivel) Sleep(1); 
            // sem Present o objeto de espera nao renova
            sc->Present(1, 0); continue; }
        ComPtr<ID3D11Texture2D> bb; HR(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)bb.GetAddressOf()), "GetBuffer");
        ComPtr<ID3D11RenderTargetView> rt; HR(gpu.dev->CreateRenderTargetView(bb.Get(), nullptr, &rt), "rtv");
        float preto[4] = { 0, 0, 0, 1 }; gpu.ctx->ClearRenderTargetView(rt.Get(), preto);
        gpu.ctx->OMSetRenderTargets(1, rt.GetAddressOf(), nullptr);
        gpu.Desenhar(gpu.Resultado(), (float)ox, (float)oy, (float)ow, (float)oh, false, cf.escala != ESC_LINEAR);
        if (mapear) {
            CURSORINFO ci{}; ci.cbSize = sizeof ci;
            if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && cur.Atualizar(gpu, ci.hCursor))
                gpu.Desenhar(cur.tex.s.Get(), float(ox + std::lround((ci.ptScreenPos.x - area.left) * double(ow) / sw) - cur.hx),
                    float(oy + std::lround((ci.ptScreenPos.y - area.top) * double(oh) / sh) - cur.hy), (float)cur.tex.w, (float)cur.tex.h, true, true);
        }
        if (cfg.fps && cont.tex.t) gpu.Desenhar(cont.tex.s.Get(), 12, 12, (float)cont.W, Contador::H, true, true);
        HR(sc->Present(1, 0), "Present");
        if (!visivel) { visivel = true; ShowWindow(j.h, demo ? SW_SHOW : SW_SHOWNOACTIVATE); if (demo) SetForegroundWindow(j.h); if (oc) oc->Definir(true); }
        double p = Agora() - medIni;
        if (p >= 1) {
            double e = nEnt / p, s = nSai / p; nEnt = nSai = 0; medIni = Agora();
            int mult = cf.fg == FG_ADAPT || cf.fg == FG_OFF ? 2 : cf.fg + 1; double teto = passo > 0 ? cfg.alvo : hz; int lim = int(teto / mult);
            bool gera = cf.fg != FG_OFF && g_fgLigado && !demo, folga = e > lim * 1.08;
            double meta = cf.fg == FG_ADAPT ? teto : std::min(teto, e * mult);
            bool ruim = gera && (!inter ? folga : s < meta * 0.85); ruins = ruim ? ruins + 1 : 0; // 2 s seguidos: nao e um engasgo
            // ainda sem folga: sugere um limite abaixo do FPS atual; com jogo ja lento, so reduzir graficos resolve
            int dica = ruins < 2 ? -1 : folga ? lim : e > 50 ? int(std::min<double>(lim, e * 0.7) / 5) * 5 : 0; bool rapido = dica >= 0; cont.Atualizar(gpu, e, s, dica); PostMessageW(ui, WM_MOTOR_INFO, WPARAM(e * 10), MAKELPARAM(WORD(s * 10), WORD(std::min(6000.0, (T * 1.05 + atraso) * 10000))));
            static int linhas = 0; linhas++; if (rapido) PostMessageW(ui, WM_MOTOR_DICA, dica, LPARAM(e)); if (linhas < 121 && rapido) Log("Placa disputada: limite sugerido %d fps (0 = reduzir graficos)", dica);
            if (linhas < 121) Log("captura %.1f fps, saida %.1f fps, intervalo %.1f ms, atraso %.1f ms", e, s, T * 1000, (T * 1.05 + atraso) * 1000);
        }
    }
    Log("Analises de movimento: %lld", gpu.fluxos);
    gpu.ctx->ClearState(); gpu.ctx->Flush();
    return false;
}
bool Motor::Rodando() { return g_rodando; }
void Motor::Parar() { g_parar = true; if (g_thread.joinable()) g_thread.join(); }
bool Motor::Iniciar(HWND ui, HWND alvo, Config c, bool demo, double limite) {
    if (g_rodando) return false;
    if (g_thread.joinable()) g_thread.join();
    g_parar = false; g_semFoco = false; g_rodando = true; g_fgLigado = true;
    g_thread = std::thread([=] {
        std::string* erro = nullptr;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        try {
            Gpu g; g.CriarDispositivo(); double fim = limite > 0 ? Agora() + limite : 0;
            while (Sessao(g, ui, alvo, c, demo, fim)) { Log("Janela mudou de tamanho, reiniciando"); g.ctx->ClearState(); g.ctx->Flush(); Sleep(200); }
        } catch (const std::exception& e) { Log("ERRO: %s", e.what()); erro = new std::string(e.what()); }
        CoUninitialize(); g_rodando = false;
        PostMessageW(ui, WM_MOTOR_FIM, g_semFoco && !erro, (LPARAM)erro);
    });
    return true;
}
