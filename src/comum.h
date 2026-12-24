#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <wrl/client.h>
#include <atomic>
#include <string>
#include <vector>
#include <stdexcept>
using Microsoft::WRL::ComPtr;

enum { ESC_NENHUMA, ESC_FSR, ESC_LINEAR, ESC_PIXEL };
enum { FG_OFF, FG_2X, FG_3X, FG_4X, FG_ADAPT };
struct Config { int escala = ESC_FSR, nitidez = 60, fg = FG_ADAPT, qualidade = 1, fps = 1, alvo = 0; /* alvo: FPS da adaptativa, 0 = monitor */ };

void Log(const char* f, ...);
struct Erro : std::runtime_error { using runtime_error::runtime_error; };
inline void HR(HRESULT h, const char* onde) {
    if (FAILED(h)) { char b[200]; snprintf(b, 200, "%s (0x%08lX)", onde, (unsigned long)h); throw Erro(b); }
}
inline double Agora() { // segundos, mesma base do SystemRelativeTime da captura
    static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return double(c.QuadPart / f.QuadPart) + double(c.QuadPart % f.QuadPart) / f.QuadPart;
}
struct Motor { // roda em thread propria
    static bool Iniciar(HWND ui, HWND alvo, Config c, bool demo, double limite = 0);
    static void Parar();
    static bool Rodando();
};
#define WM_MOTOR_FIM (WM_APP + 1)   // wParam = 1 se parou por perda de foco; lParam = std::string* com erro ou null
#define WM_MOTOR_DICA (WM_APP + 3)  // wParam = limite de fps sugerido; 0 = GPU cheia mesmo assim
#define WM_MOTOR_INFO (WM_APP + 2)  // wParam = fps captura*10, lParam = fps saida*10
