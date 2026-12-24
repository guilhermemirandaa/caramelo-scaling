#include "gpu.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
#include <map>
#include <shellapi.h>
#include <cstdarg>
#include <cstdio>
static std::wstring g_pasta;
void Log(const char* f, ...) {
    static CRITICAL_SECTION cs; static bool ok = (InitializeCriticalSection(&cs), true); (void)ok;
    EnterCriticalSection(&cs);
    static FILE* a = _wfopen((g_pasta + L"caramelo.log").c_str(), L"w");
    char b[2048]; va_list v; va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v);
    if (a) { fprintf(a, "%s\n", b); fflush(a); }
    LeaveCriticalSection(&cs);
}
enum { ID_ESC = 10, ID_NIT, ID_FG, ID_QUAL, ID_FPS, ID_ATIVAR, ID_DEMO, ID_STATUS, ID_NITV, ID_PERFIL, ID_MAIS, ID_MENOS, ID_ALVO, ID_AUTO, ID_ALVOJ, ID_ATALHO };
struct Perfil { std::wstring exe; Config c; bool autom = false; }; // exe vazio = padrao
static std::vector<Perfil> g_p; static size_t g_sel = 0; static bool g_enchendo = false;
static HWND g_w, g_alvo, g_bloq, g_visto, g_ultimo, g_retomar; // g_retomar: pausado por Alt+Tab, volta com o jogo
static wchar_t g_tecla = L'S'; static NOTIFYICONDATAW g_ic{}; // // g_ultimo: ultima janela de outro programa em foco
static int g_conta = 0, g_estavel = 0;
static HFONT g_f, g_ft; static HICON g_logo; static int g_dpi = 96;
enum { TOPO = 92 }; // faixa do logo, em pixels a 96 dpi
static HWND C(int id) { return GetDlgItem(g_w, id); }
static void Status(const wchar_t* s) { SetWindowTextW(C(ID_STATUS), s); }
static std::wstring Ini() { return g_pasta + L"caramelo.ini"; }
static std::wstring Secao(const Perfil& p) { return p.exe.empty() ? L"fluido" : L"perfil:" + p.exe; }
static bool AlvoValido(int v) { return v == 0 || (v >= 30 && v <= 480); }

// O INI precisa ser UTF-16 para aceitar nomes de jogos com acento
static void PrepararIni() {
    CopyFileW((g_pasta + L"fluido.ini").c_str(), Ini().c_str(), TRUE); // opcoes da versao antiga, se houver; nao sobrescreve
    std::string b; if (FILE* f = _wfopen(Ini().c_str(), L"rb")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) b.append(t, n); fclose(f); }
    if (b.size() >= 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE) return;
    std::wstring w(1, wchar_t(0xFEFF));
    int n = MultiByteToWideChar(CP_ACP, 0, b.data(), (int)b.size(), nullptr, 0); std::wstring c(n, 0);
    if (n) MultiByteToWideChar(CP_ACP, 0, b.data(), (int)b.size(), &c[0], n);
    w += c; if (FILE* f = _wfopen(Ini().c_str(), L"wb")) { fwrite(w.data(), 2, w.size(), f); fclose(f); }
}
static void LerPerfil(Perfil& p) {
    std::wstring s = Secao(p);
    auto r = [&](const wchar_t* n, int d, int max) { int v = GetPrivateProfileIntW(s.c_str(), n, d, Ini().c_str()); return v < 0 || v > max ? d : v; };
    p.c.escala = r(L"escala", 1, 3); p.c.nitidez = r(L"nitidez", 60, 100); p.c.fg = r(L"fg", 4, 4); p.c.qualidade = r(L"qualidade", 1, 2); p.c.fps = 1; // contador sempre visivel
    p.c.alvo = r(L"alvo", 0, 480); if (!AlvoValido(p.c.alvo)) p.c.alvo = 0;
    p.autom = r(L"auto", 0, 1);
}
static void GravarPerfil(const Perfil& p) {
    std::wstring s = Secao(p);
    auto w = [&](const wchar_t* n, int v) { WritePrivateProfileStringW(s.c_str(), n, std::to_wstring(v).c_str(), Ini().c_str()); };
    w(L"escala", p.c.escala); w(L"nitidez", p.c.nitidez); w(L"fg", p.c.fg); w(L"qualidade", p.c.qualidade); w(L"alvo", p.c.alvo);
    w(L"auto", p.autom);
}
static void Ler() {
    PrepararIni(); g_p.assign(1, Perfil()); LerPerfil(g_p[0]);
    std::vector<wchar_t> b(65536); GetPrivateProfileSectionNamesW(b.data(), (DWORD)b.size(), Ini().c_str());
    for (wchar_t* s = b.data(); *s; s += wcslen(s) + 1) if (!_wcsnicmp(s, L"perfil:", 7) && s[7]) { Perfil p; p.exe = s + 7; LerPerfil(p); g_p.push_back(p); }
}
static void Habilitar() {
    const Perfil& p = g_p[g_sel];
    EnableWindow(C(ID_NIT), p.c.escala == ESC_FSR); EnableWindow(C(ID_QUAL), p.c.fg != FG_OFF); EnableWindow(C(ID_ALVO), p.c.fg == FG_ADAPT);
    EnableWindow(C(ID_MENOS), g_sel != 0); SetWindowTextW(C(ID_AUTO), g_sel ? L"Ligar sozinho neste jogo" : L"Ligar sozinho nos jogos");
    SetWindowTextW(C(ID_NITV), (std::to_wstring(p.c.nitidez) + L"%").c_str());
}
static void Mostrar() { // perfil -> controles
    g_enchendo = true; const Perfil& p = g_p[g_sel];
    HWND k = C(ID_PERFIL); SendMessageW(k, CB_RESETCONTENT, 0, 0);
    for (auto& q : g_p) SendMessageW(k, CB_ADDSTRING, 0, (LPARAM)(q.exe.empty() ? L"Padr\x00E3o" : q.exe.c_str()));
    SendMessageW(k, CB_SETCURSEL, g_sel, 0); SendMessageW(C(ID_ESC), CB_SETCURSEL, p.c.escala, 0); SendMessageW(C(ID_FG), CB_SETCURSEL, p.c.fg, 0);
    SendMessageW(C(ID_QUAL), CB_SETCURSEL, p.c.qualidade, 0); SendMessageW(C(ID_NIT), TBM_SETPOS, TRUE, p.c.nitidez);
    SendMessageW(C(ID_AUTO), BM_SETCHECK, p.autom ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(C(ID_ALVO), std::to_wstring(p.c.alvo).c_str());
    g_enchendo = false; Habilitar();
}
static void Salvar() { // controles -> perfil -> INI
    if (g_enchendo) return;
    Perfil& p = g_p[g_sel];
    p.c.escala = (int)SendMessageW(C(ID_ESC), CB_GETCURSEL, 0, 0); p.c.fg = (int)SendMessageW(C(ID_FG), CB_GETCURSEL, 0, 0);
    p.c.qualidade = (int)SendMessageW(C(ID_QUAL), CB_GETCURSEL, 0, 0); p.c.nitidez = (int)SendMessageW(C(ID_NIT), TBM_GETPOS, 0, 0);
    p.autom = SendMessageW(C(ID_AUTO), BM_GETCHECK, 0, 0) == BST_CHECKED;
    int v = GetDlgItemInt(g_w, ID_ALVO, nullptr, FALSE); if (AlvoValido(v)) p.c.alvo = v; // valor pela metade nao grava
    GravarPerfil(p); Habilitar();
}
static std::wstring CaminhoDe(HWND h) {
    DWORD p = 0; GetWindowThreadProcessId(h, &p); std::wstring r; wchar_t b[1024]; DWORD n = 1024;
    if (HANDLE q = p ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p) : nullptr) { if (QueryFullProcessImageNameW(q, 0, b, &n)) r = b; CloseHandle(q); }
    return r;
}
static std::wstring ExeDe(HWND h) { std::wstring r = CaminhoDe(h); return r.substr(r.find_last_of(L"\\/") + 1); }

// ---- identificacao de jogos: so olha o caminho do programa e o registro, nunca a memoria do jogo ----
struct Jogo { int pontos = 0; bool anticheat = false; };
static std::wstring Minusculas(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static bool Contem(const std::wstring& s, std::initializer_list<const wchar_t*> l) { for (auto x : l) if (s.find(x) != std::wstring::npos) return true; return false; }
static bool NaListaDoWindows(const std::wstring& caminho) { // jogos que o proprio Windows (Game Bar) reconheceu
    HKEY k; bool ok = false; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &k)) return false;
    wchar_t n[256], v[1024];
    for (DWORD i = 0; !ok; i++) {
        DWORD t = 256; if (RegEnumKeyExW(k, i, n, &t, nullptr, nullptr, nullptr, nullptr)) break;
        DWORD z = sizeof v; if (!RegGetValueW(k, n, L"MatchedExeFullPath", RRF_RT_REG_SZ, nullptr, v, &z) && !_wcsicmp(v, caminho.c_str())) ok = true;
    }
    RegCloseKey(k); return ok;
}
static bool TemAntiCheat(const std::wstring& c) { // c em minusculas
    if (Contem(c, { L"\\riot games\\", L"valorant", L"\\cs2.exe", L"fortniteclient", L"r5apex", L"rainbowsix", L"destiny2", L"\\faceit" })) return true;
    std::wstring p = c;
    for (int n = 0; n < 4; n++) {
        size_t i = p.find_last_of(L'\\'); if (i == std::wstring::npos || i < 3) break; p.resize(i);
        size_t j = p.find_last_of(L'\\'); std::wstring nome = j == std::wstring::npos ? L"" : p.substr(j + 1);
        if (nome == L"common" || nome == L"epic games" || nome == L"xboxgames" || nome == L"program files" || nome == L"program files (x86)") break; // saiu da pasta do jogo
        for (auto x : { L"EasyAntiCheat", L"EasyAntiCheat_EOS", L"BattlEye", L"start_protected_game.exe", L"GameGuard", L"AntiCheatExpert" })
            if (GetFileAttributesW((p + L"\\" + x).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}
static Jogo Avaliar(HWND h) { // 0 = nao e jogo, 1 = talvez, 2 ou mais = jogo
    static std::map<std::wstring, Jogo> memoria; std::wstring c = Minusculas(CaminhoDe(h)); if (c.empty()) return Jogo();
    auto it = memoria.find(c);
    if (it == memoria.end()) {
        Jogo j; std::wstring e = c.substr(c.find_last_of(L'\\') + 1);
        bool programa = Contem(e, { L"chrome", L"msedge", L"firefox", L"opera", L"brave", L"discord", L"claude", L"explorer.exe", L"steam.exe", L"steamwebhelper", L"epicgameslauncher", L"obs64", L"vlc", L"spotify", L"soundpad", L"dsx", L"wallpaper", L"losslessscaling", L"launcher", L"crash", L"blender", L"nvidia" });
        if (!programa) {
            if (Contem(c, { L"\\steamapps\\common\\", L"\\epic games\\", L"\\xboxgames\\", L"\\gog games\\", L"\\gog galaxy\\games\\", L"\\ea games\\", L"\\ubisoft game launcher\\games\\", L"\\rockstar games\\", L"\\riot games\\" })) j.pontos = 1;
            if (NaListaDoWindows(c)) j.pontos += 2;
            if (j.pontos) j.anticheat = TemAntiCheat(c);
        }
        it = memoria.emplace(c, j).first;
    }
    Jogo j = it->second;
    if (j.pontos) { RECT r; MONITORINFO m{}; m.cbSize = sizeof m; if (GetWindowRect(h, &r) && GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m) && r.left <= m.rcMonitor.left && r.top <= m.rcMonitor.top && r.right >= m.rcMonitor.right && r.bottom >= m.rcMonitor.bottom) j.pontos++; }
    return j;
}
static size_t Achar(const std::wstring& exe) { for (size_t i = 1; i < g_p.size(); i++) if (!_wcsicmp(g_p[i].exe.c_str(), exe.c_str())) return i; return 0; }
static HWND EmFoco() { // janela de outro programa em primeiro plano, ou null
    HWND f = GetForegroundWindow(); if (f) f = GetAncestor(f, GA_ROOT);
    DWORD p = 0; if (f) GetWindowThreadProcessId(f, &p);
    wchar_t cl[64] = L""; if (f) GetClassNameW(f, cl, 64);
    return !f || p == GetCurrentProcessId() || f == GetShellWindow() || !wcscmp(cl, L"WorkerW") || !wcscmp(cl, L"Progman") ? nullptr : f;
}
static void Ligar(HWND f) {
    std::wstring exe = ExeDe(f); const Perfil& p = g_p[Achar(exe)];
    Config c = p.c; if (c.escala == ESC_NENHUMA && c.fg == FG_OFF) c.fg = FG_ADAPT; // tudo desligado: usa a adaptativa em vez de nao fazer nada
    char u[600] = ""; WideCharToMultiByte(CP_UTF8, 0, exe.c_str(), -1, u, sizeof u, nullptr, nullptr);
    Log("Ativando em %s, perfil %s", u, p.exe.empty() ? "padrao" : "proprio");
    g_alvo = f; g_bloq = nullptr; g_retomar = nullptr; g_estavel = 0; Status(L"Iniciando..."); Motor::Iniciar(g_w, f, c, false);
}
static ULONGLONG g_fim = 0; // clicar no Caramelo Scaling tira o foco do jogo e ja desliga; o mesmo clique nao pode religar
static bool Serve(HWND h) { RECT r; return h && IsWindow(h) && IsWindowVisible(h) && !IsIconic(h) && GetClientRect(h, &r) && r.right >= 320 && r.bottom >= 200; }
static void LigarUltimo() { // botao: usa o ultimo programa em foco, sem precisar correr para ele
    if (g_retomar) { g_bloq = g_retomar; g_retomar = nullptr; Status(L"Parado."); return; } // estava em pausa: o clique desliga
    if (g_fim && GetTickCount64() - g_fim < 1500) return;
    HWND f = Serve(g_ultimo) && Avaliar(g_ultimo).pontos ? g_ultimo : EmFoco(); if (!Serve(f)) f = g_ultimo; // jogo identificado tem prioridade
    if (!Serve(f)) { Status(L"Clique no jogo uma vez e volte aqui."); return; }
    if (GetForegroundWindow() != f) SetForegroundWindow(f);
    Ligar(f);
}
static void Desligar() { g_bloq = g_alvo; g_retomar = nullptr; Motor::Parar(); } // parada manual: nao religa sozinho nesta janela
static void Alternar() {
    if (Motor::Rodando()) { Desligar(); return; }
    if (HWND f = EmFoco()) Ligar(f); else Status(L"Deixe o jogo em foco antes.");
}
static void Vigiar() { // a cada segundo: ativa sozinho o jogo com perfil automatico
    if (!Motor::Rodando()) {
        HWND u = EmFoco(); if (Serve(u) && _wcsicmp(ExeDe(u).c_str(), L"explorer.exe")) g_ultimo = u;
        struct Melhor { HWND h; Jogo j; int nota; } m{ nullptr, Jogo(), 0 };
        EnumWindows([](HWND h, LPARAM l) -> BOOL {
            auto& m = *(Melhor*)l; DWORD oculta = 0; if (!Serve(h) || GetWindow(h, GW_OWNER)) return TRUE;
            DwmGetWindowAttribute(h, 14 /* DWMWA_CLOAKED */, &oculta, sizeof oculta); if (oculta) return TRUE;
            Jogo j = Avaliar(h); int n = j.pontos ? j.pontos * 2 + (h == GetForegroundWindow()) : 0; if (n > m.nota) m = { h, j, n }; return TRUE; }, (LPARAM)&m);
        if (m.h) g_ultimo = m.h;
        std::wstring b = L"Procurando jogo..."; wchar_t t[64] = L"", a[200] = L"";
        if (Serve(g_ultimo) && GetWindowTextW(g_ultimo, t, 48)) b = m.h ? (m.j.anticheat ? std::wstring(L"Anti-cheat, n\x00E3o ligue: ") : std::wstring(L"Jogo: ")) + t : std::wstring(L"Janela: ") + t;
        GetWindowTextW(C(ID_ALVOJ), a, 200); if (b != a) SetWindowTextW(C(ID_ALVOJ), b.c_str());
    }
    if (Motor::Rodando() || g_conta) { g_estavel = 0; return; }
    if (g_bloq && !IsWindow(g_bloq)) g_bloq = nullptr;
    HWND f = EmFoco(); if (f != g_visto) { g_visto = f; g_estavel = 0; return; }
    if (g_retomar && !IsWindow(g_retomar)) { g_retomar = nullptr; Status(L"Parado."); }
    if (f && f == g_retomar && Serve(f)) { Ligar(f); return; }
    if (!f || f == g_bloq || ++g_estavel < 2) return;
    size_t i = Achar(ExeDe(f)); Jogo j = Avaliar(f); // sem perfil proprio: so liga em jogo reconhecido e sem anti-cheat
    if (Serve(f) && g_p[i].autom && (i || (j.pontos >= 2 && !j.anticheat))) Ligar(f);
}
static void Adicionar() {
    struct Item { std::wstring exe, titulo; bool ac; }; std::vector<Item> v;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& v = *(std::vector<Item>*)l; wchar_t t[128]; DWORD p = 0, oculta = 0; GetWindowThreadProcessId(h, &p);
        DwmGetWindowAttribute(h, 14 /* DWMWA_CLOAKED */, &oculta, sizeof oculta);
        if (!IsWindowVisible(h) || oculta || p == GetCurrentProcessId() || h == GetShellWindow() || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !GetWindowTextW(h, t, 128)) return TRUE;
        std::wstring e = ExeDe(h); if (e.empty()) return TRUE;
        for (auto& i : v) if (!_wcsicmp(i.exe.c_str(), e.c_str())) return TRUE;
        v.push_back({ e, t, TemAntiCheat(Minusculas(CaminhoDe(h))) }); return TRUE; }, (LPARAM)&v);
    v.erase(std::remove_if(v.begin(), v.end(), [](const Item& i) { return Achar(i.exe) != 0; }), v.end());
    if (v.empty()) { Status(L"Abra o jogo primeiro."); return; }
    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < v.size(); i++) { std::wstring s = v[i].exe + L"  (" + v[i].titulo + L")", e; for (wchar_t c : s) { e += c; if (c == L'&') e += c; } AppendMenuW(m, MF_STRING, i + 1, e.c_str()); }
    RECT r; GetWindowRect(C(ID_MAIS), &r);
    int k = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, r.right, r.bottom, 0, g_w, nullptr); DestroyMenu(m);
    if (k <= 0) return;
    Perfil p; p.exe = v[k - 1].exe; p.c = g_p[g_sel].c; p.autom = !v[k - 1].ac; // herda as opcoes atuais
    GravarPerfil(p); g_p.push_back(p); g_sel = g_p.size() - 1; Mostrar(); Status(L"Perfil criado.");
}
static void Remover() {
    if (!g_sel || MessageBoxW(g_w, (L"Remover o perfil de " + g_p[g_sel].exe + L"?").c_str(), L"Caramelo Scaling", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    WritePrivateProfileStringW(Secao(g_p[g_sel]).c_str(), nullptr, nullptr, Ini().c_str());
    g_p.erase(g_p.begin() + g_sel); g_sel = 0; Mostrar(); Status(L"Perfil removido.");
}
// ---- bandeja ----
#define WM_BANDEJA (WM_APP + 4)
enum { M_ABRIR = 100, M_LIGAR, M_WIN, M_MANUAL, M_LOG, M_SAIR };
static const wchar_t* RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool IniciaComWindows() { return !RegGetValueW(HKEY_CURRENT_USER, RUN, L"Caramelo Scaling", RRF_RT_REG_SZ, nullptr, nullptr, nullptr); }
static void AlternarInicio() {
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr)) return;
    if (IniciaComWindows()) RegDeleteValueW(k, L"Caramelo Scaling");
    else { wchar_t c[MAX_PATH]; GetModuleFileNameW(nullptr, c, MAX_PATH); std::wstring v = std::wstring(L"\"") + c + L"\" --bandeja"; RegSetValueExW(k, L"Caramelo Scaling", 0, REG_SZ, (const BYTE*)v.c_str(), DWORD((v.size() + 1) * 2)); }
    RegCloseKey(k);
}
static void Mostrar_(HWND h) { ShowWindow(h, SW_SHOW); ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); }
static void MenuBandeja(HWND h) {
    HMENU m = CreatePopupMenu(); AppendMenuW(m, MF_STRING, M_ABRIR, L"Abrir o Caramelo Scaling"); AppendMenuW(m, MF_STRING, M_LIGAR, L"Ligar / desligar"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (IniciaComWindows() ? MF_CHECKED : 0), M_WIN, L"Iniciar com o Windows"); AppendMenuW(m, MF_STRING, M_MANUAL, L"Abrir o manual"); AppendMenuW(m, MF_STRING, M_LOG, L"Abrir o registro (log)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, M_SAIR, L"Sair");
    POINT p; GetCursorPos(&p); SetForegroundWindow(h); int k = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr); DestroyMenu(m);
    if (k == M_ABRIR) Mostrar_(h); else if (k == M_LIGAR) { if (Motor::Rodando()) Desligar(); else LigarUltimo(); } else if (k == M_WIN) AlternarInicio();
    else if (k == M_MANUAL) ShellExecuteW(h, L"open", (g_pasta + L"Manual do Caramelo Scaling.pdf").c_str(), nullptr, nullptr, SW_SHOW);
    else if (k == M_LOG) ShellExecuteW(h, L"open", (g_pasta + L"caramelo.log").c_str(), nullptr, nullptr, SW_SHOW);
    else if (k == M_SAIR) PostMessageW(h, WM_CLOSE, 0, 0);
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static const UINT recriada = RegisterWindowMessageW(L"TaskbarCreated"); if (m == recriada && g_ic.hWnd) { Shell_NotifyIconW(NIM_ADD, &g_ic); return 0; }
    switch (m) {
    case WM_BANDEJA: if (LOWORD(l) == WM_LBUTTONUP) Mostrar_(h); else if (LOWORD(l) == WM_RBUTTONUP) MenuBandeja(h); return 0;
    case WM_SIZE: if (w == SIZE_MINIMIZED && g_ic.hWnd) ShowWindow(h, SW_HIDE); return 0;
    case WM_COMMAND:
        if (LOWORD(w) == ID_ATIVAR) { if (Motor::Rodando()) Desligar(); else LigarUltimo(); }
        else if (LOWORD(w) == ID_DEMO) { if (!Motor::Rodando()) { Status(L"Espa\x00E7o alterna. Esc fecha."); g_alvo = g_retomar = nullptr; Config c = g_p[g_sel].c; if (c.fg == FG_OFF) c.fg = FG_ADAPT; Motor::Iniciar(h, nullptr, c, true); } }
        else if (LOWORD(w) == ID_MAIS) Adicionar();
        else if (LOWORD(w) == ID_MENOS) Remover();
        else if (LOWORD(w) == ID_PERFIL) { if (HIWORD(w) == CBN_SELCHANGE) { g_sel = (size_t)SendMessageW(C(ID_PERFIL), CB_GETCURSEL, 0, 0); Mostrar(); } }
        else if (LOWORD(w) == ID_ALVO) { if (HIWORD(w) == EN_CHANGE) Salvar(); else if (HIWORD(w) == EN_KILLFOCUS && GetDlgItemInt(h, ID_ALVO, nullptr, FALSE) != (UINT)g_p[g_sel].c.alvo) { SetDlgItemInt(h, ID_ALVO, g_p[g_sel].c.alvo, FALSE); Status(L"FPS alvo: 0 ou de 30 a 480."); } }
        else if (HIWORD(w) == CBN_SELCHANGE || LOWORD(w) == ID_AUTO) Salvar();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); auto S = [](int v) { return MulDiv(v, g_dpi, 96); };
        DrawIconEx(d, S(20), S(16), g_logo, S(72), S(72), 0, nullptr, DI_NORMAL);
        SetBkMode(d, TRANSPARENT); SetTextColor(d, RGB(74, 38, 18)); HGDIOBJ a = SelectObject(d, g_ft);
        RECT r{ S(106), S(16), S(360), S(88) }; DrawTextW(d, L"Caramelo Scaling", -1, &r, DT_SINGLELINE | DT_VCENTER); SelectObject(d, a);
        EndPaint(h, &ps); return 0;
    }
    case WM_HSCROLL: Salvar(); return 0;
    case WM_TIMER:
        if (w == 2) { Vigiar(); return 0; }
        return 0;
    case WM_HOTKEY: Alternar(); return 0;
    case WM_MOTOR_INFO: { wchar_t s[80]; swprintf(s, 80, L"Ativo: %.0f \x2192 %.0f fps, atraso %.0f ms", LOWORD(w) / 10., LOWORD(l) / 10., HIWORD(l) / 10.); if (Motor::Rodando()) Status(s); return 0; }
    case WM_MOTOR_DICA: { wchar_t s[80]; if (w) swprintf(s, 80, L"Limite o jogo a %d fps para render mais", (int)w); else swprintf(s, 80, L"Placa cheia: reduza os gr\x00E1ficos do jogo"); if (Motor::Rodando()) Status(s); return 0; }
    case WM_MOTOR_FIM:
        g_fim = GetTickCount64();
        if (l) { g_bloq = g_alvo; auto* e = (std::string*)l; Status(std::wstring(e->begin(), e->end()).c_str()); delete e; } else if (w) { g_retomar = g_alvo; Status(L"Em pausa. Volta junto com o jogo."); } else Status(L"Parado.");
        return 0;
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_CLOSE: if (g_ic.hWnd) Shell_NotifyIconW(NIM_DELETE, &g_ic); Motor::Parar(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
// (fim da janela)
// ---- modo de teste: interpola/amplia dois BMP e grava o resultado ----
static std::vector<uint32_t> LerBmp(const wchar_t* n, int& w, int& h) {
    HBITMAP b = (HBITMAP)LoadImageW(nullptr, n, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION); if (!b) throw Erro("BMP invalido");
    BITMAP i; GetObjectW(b, sizeof i, &i); w = i.bmWidth; h = i.bmHeight; std::vector<uint32_t> p(w * h);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB }; HDC d = GetDC(nullptr); GetDIBits(d, b, 0, h, p.data(), &bi, DIB_RGB_COLORS); ReleaseDC(nullptr, d);
    for (auto& x : p) x |= 0xFF000000;
    DeleteObject(b); return p;
}
static int Teste(int n, wchar_t** a) { // A B saida fase escala qualidade W H
    if (n < 10) return 2;
    try {
        int w, h, w2, h2; auto p = LerBmp(a[2], w, h), q = LerBmp(a[3], w2, h2); if (w != w2 || h != h2) throw Erro("Tamanhos diferentes");
        Config c; c.escala = _wtoi(a[6]); c.qualidade = _wtoi(a[7]); int W = _wtoi(a[8]), H = _wtoi(a[9]);
        Gpu g; g.CriarDispositivo(); g.Preparar(w, h, W, H, c);
        Tex t = g.Criar(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        g.ctx->UpdateSubresource(t.t.Get(), 0, nullptr, p.data(), w * 4, 0); g.Empurrar(t.t.Get(), 0, 0, 1.0);
        g.ctx->UpdateSubresource(t.t.Get(), 0, nullptr, q.data(), w * 4, 0); g.Empurrar(t.t.Get(), 0, 0, 1.1);
        g.Compor(1.0 + 0.1 * _wtof(a[5]), true);
        Tex s = g.Criar(W, H, DXGI_FORMAT_B8G8R8A8_UNORM, false, false, true); ComPtr<ID3D11RenderTargetView> rt; HR(g.dev->CreateRenderTargetView(s.t.Get(), nullptr, &rt), "rtv");
        g.ctx->OMSetRenderTargets(1, rt.GetAddressOf(), nullptr); g.Desenhar(g.Resultado(), 0, 0, (float)W, (float)H, false, c.escala != ESC_LINEAR);
        D3D11_TEXTURE2D_DESC d; s.t->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ComPtr<ID3D11Texture2D> st; HR(g.dev->CreateTexture2D(&d, nullptr, &st), "staging");
        g.ctx->CopyResource(st.Get(), s.t.Get()); D3D11_MAPPED_SUBRESOURCE m; HR(g.ctx->Map(st.Get(), 0, D3D11_MAP_READ, 0, &m), "map");
        FILE* f = _wfopen(a[4], L"wb"); if (!f) throw Erro("Saida nao gravada");
        BITMAPFILEHEADER fh{ 0x4D42, DWORD(54 + W * H * 4), 0, 0, 54 }; BITMAPINFOHEADER ih{ 40, W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }; fwrite(&fh, 14, 1, f); fwrite(&ih, 40, 1, f);
        for (int y = 0; y < H; y++) fwrite((char*)m.pData + y * m.RowPitch, 4, W, f);
        fclose(f); float mf[4]; g.MediaFluxo(mf); Log("Fluxo medio %.2f %.2f, erro parado %.4f, erro com movimento %.4f", mf[0], mf[1], mf[2], mf[3]); return 0;
    } catch (const std::exception& e) { Log("ERRO: %s", e.what()); return 1; }
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    wchar_t c[MAX_PATH]; GetModuleFileNameW(nullptr, c, MAX_PATH); g_pasta = c; g_pasta.resize(g_pasta.find_last_of(L'\\') + 1);
    int n; wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n);
    if (n > 1 && !wcscmp(a[1], L"--teste")) return Teste(n, a);
    CreateMutexW(nullptr, TRUE, L"CarameloInstancia"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(L"CarameloJanela", nullptr)) Mostrar_(o); return 0; } // ja aberto: mostra a janela
    INITCOMMONCONTROLSEX ic{ sizeof ic, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES }; InitCommonControlsEx(&ic);
    Ler();
    WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = hi; wc.lpszClassName = L"CarameloJanela"; wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW); wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(hi, L"CARAMELO");
    RegisterClassW(&wc);
    HDC dc = GetDC(nullptr); int dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc); g_dpi = dpi; auto S = [&](int v) { return MulDiv(v, dpi, 96); };
    RECT r{ 0, 0, S(380), S(422 + TOPO) }; DWORD est = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; AdjustWindowRect(&r, est, FALSE);
    g_logo = (HICON)LoadImageW(hi, L"CARAMELO", IMAGE_ICON, S(72), S(72), LR_DEFAULTCOLOR);
    g_ft = CreateFontW(-S(28), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_w = CreateWindowW(wc.lpszClassName, L"Caramelo Scaling 1.2", est, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hi, nullptr);
    g_f = CreateFontW(-S(14), 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    auto K = [&](const wchar_t* cl, const wchar_t* t, DWORD s, int x, int y, int w, int h, int id) { HWND k = CreateWindowW(cl, t, WS_CHILD | WS_VISIBLE | s, S(x), S(y + TOPO), S(w), S(h), g_w, (HMENU)(INT_PTR)id, hi, nullptr); SendMessageW(k, WM_SETFONT, (WPARAM)g_f, TRUE); return k; };
    auto combo = [&](const wchar_t* t, int y, int id, std::initializer_list<const wchar_t*> it, int sel) { K(L"STATIC", t, 0, 20, y + 4, 130, 22, 0); HWND k = K(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, y, 200, 200, id); for (auto s : it) SendMessageW(k, CB_ADDSTRING, 0, (LPARAM)s); SendMessageW(k, CB_SETCURSEL, sel, 0); };
    K(L"STATIC", L"Perfil", 0, 20, 24, 130, 22, 0); K(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 20, 136, 240, ID_PERFIL);
    K(L"BUTTON", L"+", WS_TABSTOP, 302, 19, 27, 27, ID_MAIS); K(L"BUTTON", L"\x2212", WS_TABSTOP, 333, 19, 27, 27, ID_MENOS);
    combo(L"Escala", 58, ID_ESC, { L"Nenhuma", L"FSR 1", L"Bilinear", L"Pixel (inteira)" }, 0);
    K(L"STATIC", L"Nitidez", 0, 20, 100, 130, 22, 0); HWND tb = K(TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 152, 96, 166, 28, ID_NIT); SendMessageW(tb, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    K(L"STATIC", L"", SS_RIGHT, 318, 100, 42, 22, ID_NITV);
    combo(L"Gerar quadros", 134, ID_FG, { L"Desligada", L"2x", L"3x", L"4x", L"Adaptativa" }, 0);
    K(L"STATIC", L"FPS alvo", 0, 20, 176, 130, 22, 0); HWND ed = K(L"EDIT", L"0", WS_BORDER | ES_NUMBER | ES_CENTER | WS_TABSTOP, 160, 173, 60, 24, ID_ALVO); SendMessageW(ed, EM_LIMITTEXT, 3, 0);
    K(L"STATIC", L"0 = monitor", 0, 230, 176, 130, 22, 0);
    combo(L"Qualidade", 210, ID_QUAL, { L"Leve", L"M\x00E9" L"dia", L"Alta" }, 0);
    K(L"BUTTON", L"Ligar sozinho nos jogos", BS_AUTOCHECKBOX | WS_TABSTOP, 20, 248, 340, 24, ID_AUTO);
    K(L"BUTTON", L"Ligar / desligar", WS_TABSTOP | BS_DEFPUSHBUTTON, 20, 286, 165, 36, ID_ATIVAR); K(L"BUTTON", L"Demonstra\x00E7\x00E3o", WS_TABSTOP, 195, 286, 165, 36, ID_DEMO);
    K(L"STATIC", L"", 0, 20, 338, 340, 22, ID_ATALHO); K(L"STATIC", L"", SS_ENDELLIPSIS | SS_NOPREFIX, 20, 362, 340, 22, ID_ALVOJ); K(L"STATIC", L"Pronto.", SS_ENDELLIPSIS, 20, 386, 340, 22, ID_STATUS);
    Mostrar(); SetTimer(g_w, 2, 1000, nullptr);
    bool tecla = false; for (wchar_t c : { L'S', L'F', L'D' }) if (RegisterHotKey(g_w, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, c)) { g_tecla = c; tecla = true; break; }
    SetWindowTextW(C(ID_ATALHO), tecla ? (std::wstring(L"Atalho: Ctrl+Alt+") + g_tecla + L" liga e desliga").c_str() : L"Atalho ocupado: use o bot\x00E3o");
    g_ic.cbSize = sizeof g_ic; g_ic.hWnd = g_w; g_ic.uID = 1; g_ic.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; g_ic.uCallbackMessage = WM_BANDEJA;
    g_ic.hIcon = (HICON)LoadImageW(hi, L"CARAMELO", IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0); wcscpy(g_ic.szTip, L"Caramelo Scaling");
    if (!Shell_NotifyIconW(NIM_ADD, &g_ic)) g_ic.hWnd = nullptr; // sem bandeja, minimizar vai para a barra
    if (!(n > 1 && !wcscmp(a[1], L"--bandeja") && g_ic.hWnd)) ShowWindow(g_w, SW_SHOW);
    bool auto_ = n > 2 && !wcscmp(a[1], L"--demo"); if (auto_) Motor::Iniciar(g_w, nullptr, g_p[0].c, true, _wtof(a[2]));
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { if (auto_ && m.message == WM_MOTOR_FIM) break; if (!IsDialogMessageW(g_w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); } }
    Motor::Parar(); return 0;
}
