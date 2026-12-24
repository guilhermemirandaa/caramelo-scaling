#pragma once
#include "comum.h"
// Captura de janela via Windows.Graphics.Capture (Windows 10 1903+)
struct Captura {
    ~Captura() { Fechar(); }
    void Abrir(ID3D11Device* dev, HWND janela);
    // quadro mais recente, ou false. A textura vale ate a proxima chamada.
    bool Pegar(ComPtr<ID3D11Texture2D>& t, double& tempo, int& w, int& h);
    void Fechar();
private:
    ComPtr<IUnknown> dispositivo_, item_, pool_, sessao_, quadro_;
    int w_ = 0, h_ = 0;
};
