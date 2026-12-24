#pragma once
#include "comum.h"
struct Tex {
    ComPtr<ID3D11Texture2D> t; ComPtr<ID3D11ShaderResourceView> s; ComPtr<ID3D11UnorderedAccessView> u;
    int w = 0, h = 0;
};
struct Gpu {
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
    int srcW = 0, srcH = 0, outW = 0, outH = 0;

    void CriarDispositivo();
    void Preparar(int sw, int sh, int ow, int oh, const Config& c);
    void Empurrar(ID3D11Texture2D* origem, int x, int y, double tempo); // novo quadro real
    // monta a imagem do instante 'tempo'; devolve true se mudou
    bool Compor(double tempo, bool interpolar);
    ID3D11ShaderResourceView* Resultado() { return final_; }
    void Desenhar(ID3D11ShaderResourceView* s, float x, float y, float w, float h, bool alfa, bool ponto);
    Tex Criar(int w, int h, DXGI_FORMAT f, bool uav, bool mips = false, bool rt = false);
    long long fluxos = 0; // quantas analises de movimento foram feitas
    void MediaFluxo(float* v); // diagnostico: {vx, vy, erro parado, erro com movimento}
    double UltimoTempo() const { return n_ ? anel_[(n_ - 1) % N].tempo : 0; }
private:
    enum { N = 5, NIV = 6 };
    struct Quadro { Tex cor, luma, fluxo; double tempo = 0; bool temLuma = false, temFluxo = false; } anel_[N];
    long long n_ = 0;
    Config cfg_;
    int bw_ = 0, bh_ = 0;
    Tex tmp_[NIV], lim_[NIV], interp_, easu_, rcas_;
    ID3D11ShaderResourceView* final_ = nullptr;
    long long ultA_ = -1; double ultF_ = -1;
    ComPtr<ID3D11ComputeShader> csLuma_, csFluxo_, csMed_, csInterp_, csEasu_, csRcas_;
    ComPtr<ID3D11VertexShader> vs_; ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11SamplerState> lin_, pto_; ComPtr<ID3D11Buffer> cb_; ComPtr<ID3D11BlendState> mistura_;
    void Rodar(ID3D11ComputeShader*, std::initializer_list<ID3D11ShaderResourceView*>, Tex& saida, const void* cb, size_t tam);
    void GarantirFluxo(Quadro& a, Quadro& b); // so calcula quando um quadro vai mesmo ser gerado
    void CalcularFluxo(Quadro& a, Quadro& b);
    ID3D11ShaderResourceView* Escalar(ID3D11ShaderResourceView* e);
};
