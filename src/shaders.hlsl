// Caramelo Scaling - luma, fluxo optico, interpolacao e desenho final
cbuffer CB : register(b0) {
    float2 baseTam;   // tamanho da luma (mip 0)
    float2 nivelTam;  // tamanho da luma neste nivel
    float2 fluxoTam;  // tamanho da grade de fluxo neste nivel
    float  nivel;
    float  topo;
    float  fase;      // 0..1 entre os dois quadros
    float3 pad;
};
SamplerState lin : register(s0);
SamplerState pto : register(s1);

// ---------- luma ----------
#ifdef LUMA
Texture2D<float4> Cor : register(t0);
RWTexture2D<float> Saida : register(u0);
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    float2 px = 1.0 / baseTam, uv = (id.xy + 0.5) * px;
    float3 c = Cor.SampleLevel(lin, uv + px*float2(-.25,-.25), 0).rgb
             + Cor.SampleLevel(lin, uv + px*float2( .25,-.25), 0).rgb
             + Cor.SampleLevel(lin, uv + px*float2(-.25, .25), 0).rgb
             + Cor.SampleLevel(lin, uv + px*float2( .25, .25), 0).rgb;
    Saida[id.xy] = dot(c, float3(.299,.587,.114)) * 0.25;
}
#endif

// ---------- fluxo bilateral, do grosso ao fino ----------
#ifdef FLUXO
Texture2D<float> L0 : register(t0);
Texture2D<float> L1 : register(t1);
Texture2D<float4> Grosso : register(t2);
RWTexture2D<float4> Saida : register(u0);
// v = deslocamento A->B em pixels da base, medido no instante central
float Custo(float2 uv, float2 v) {
    float2 h = 0.5 * v / baseTam, t = 1.0 / nivelTam;
    float s = 0;
    [loop] for (int i = 0; i < 16; i++) {
        float2 o = uv + (float2(i & 3, i >> 2) * 2 - 3) * t;
        s += abs(L0.SampleLevel(lin, o - h, nivel) - L1.SampleLevel(lin, o + h, nivel));
    }
    return s / 16;
}
static const float2 ANEL[8] = { float2(-1,-1),float2(0,-1),float2(1,-1),float2(-1,0),float2(1,0),float2(-1,1),float2(0,1),float2(1,1) };
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    float2 uv = (id.xy + 0.5) / fluxoTam;
    float px = baseTam.y / nivelTam.y;
    float2 melhor = 0; float zero = Custo(uv, 0), mc = zero;
    int i;
    if (topo > 0.5) {
        [loop] for (i = 0; i < 81; i++) {
            float2 v = float2(i % 9 - 4, i / 9 - 4) * px;
            float c = Custo(uv, v) + 0.002 * length(v) / px;
            if (c < mc) { mc = c; melhor = v; }
        }
    } else {
        float2 g = 2.0 / fluxoTam;
        float2 pred = Grosso.SampleLevel(lin, uv, 0).xy;
        float c0 = Custo(uv, pred);
        if (c0 < mc + 0.001) { mc = c0; melhor = pred; }
        [loop] for (i = 0; i < 8; i++) {
            float2 v = Grosso.SampleLevel(pto, uv + ANEL[i] * g, 0).xy;
            float c = Custo(uv, v) + 0.0005 * min(length(v - pred) / px, 4);
            if (c < mc) { mc = c; melhor = v; }
        }
        float passo = 1.0;
        int n = nivel < 0.5 ? 3 : 2;
        [loop] for (int r = 0; r < n; r++) {
            float2 centro = melhor;
            [loop] for (i = 0; i < 8; i++) {
                float2 v = centro + ANEL[i] * passo * px;
                float c = Custo(uv, v) + 0.0005 * min(length(v - pred) / px, 4);
                if (c < mc) { mc = c; melhor = v; }
            }
            passo *= 0.5;
        }
    }
    Saida[id.xy] = float4(melhor, zero, mc);
}
#endif

// ---------- mediana vetorial 3x3 ----------
#ifdef MEDIANA
Texture2D<float4> Ent : register(t0);
RWTexture2D<float4> Saida : register(u0);
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    int2 m = int2(fluxoTam) - 1;
    float4 v[9]; int i, j;
    [unroll] for (i = 0; i < 9; i++) v[i] = Ent[clamp(int2(id.xy) + int2(i % 3 - 1, i / 3 - 1), 0, m)];
    float4 r = v[4]; float md = 1e9;
    [unroll] for (i = 0; i < 9; i++) {
        float d = 0;
        [unroll] for (j = 0; j < 9; j++) d += length(v[i].xy - v[j].xy);
        if (i == 4) d *= 0.95;
        if (d < md) { md = d; r = v[i]; }
    }
    Saida[id.xy] = r;
}
#endif

// ---------- quadro intermediario ----------
#ifdef INTERP
Texture2D<float4> A : register(t0);
Texture2D<float4> B : register(t1);
Texture2D<float4> Fluxo : register(t2);
RWTexture2D<unorm float4> Saida : register(u0);
static const float2 CZ[5] = { float2(0,0), float2(-1,0), float2(1,0), float2(0,-1), float2(0,1) };
float Erro(float2 uv, float2 v, float2 px) {
    float2 a = uv - fase * v, b = uv + (1 - fase) * v;
    float e = 0;
    [unroll] for (int i = 0; i < 5; i++) {
        float2 o = CZ[i] * px;
        e += dot(abs(A.SampleLevel(lin, a + o, 0).rgb - B.SampleLevel(lin, b + o, 0).rgb), 1.0 / 3);
    }
    return e / 5;
}
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint w, h, n; Fluxo.GetDimensions(0, w, h, n);
    float2 tam; Saida.GetDimensions(tam.x, tam.y);
    if (any(id.xy >= uint2(tam))) return;
    float2 uv = (id.xy + 0.5) / tam, ft = 1.0 / float2(w, h), px = 1.0 / tam;
    // corte de cena: erro medio alto demais, nao inventa quadro
    if (Fluxo.SampleLevel(lin, 0.5, n - 1).w > 0.025) {
        Saida[id.xy] = fase < 0.5 ? A[id.xy] : B[id.xy]; return;
    }
    float2 v = Fluxo.SampleLevel(lin, uv, 0).xy / baseTam;
    float2 meio = uv + (0.5 - fase) * v;
    v = Fluxo.SampleLevel(lin, meio, 0).xy / baseTam;
    float me = Erro(uv, v, px);
    // so refina onde o primeiro palpite errou: quase sempre bordas e HUD
    [branch] if (me > 0.008) {
        [loop] for (int i = 1; i < 5; i++) {
            float2 c = Fluxo.SampleLevel(pto, meio + CZ[i] * ft * 1.5, 0).xy / baseTam;
            float e = Erro(uv, c, px) + 0.002;
            if (e < me) { me = e; v = c; }
        }
        float ez = Erro(uv, 0, px); // HUD e areas paradas
        if (ez < 0.004 || ez < me * 0.7) v = 0;
    }
    float2 ua = uv - fase * v, ub = uv + (1 - fase) * v;
    float4 a = A.SampleLevel(lin, ua, 0), b = B.SampleLevel(lin, ub, 0);
    float3 d3 = abs(a.rgb - b.rgb);
    float d = max(d3.r, max(d3.g, d3.b));
    float p = lerp(fase, fase < 0.5 ? 0 : 1, smoothstep(0.12, 0.35, d));
    bool fa = any(ua != saturate(ua)), fb = any(ub != saturate(ub));
    if (fa && !fb) p = 1;
    if (fb && !fa) p = 0;
    Saida[id.xy] = float4(lerp(a.rgb, b.rgb, p), 1);
}
#endif

// ---------- desenho final ----------
#ifdef VS
void main(uint i : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD0) {
    uv = float2((i << 1) & 2, i & 2);
    p = float4(uv * float2(2,-2) + float2(-1,1), 0, 1);
}
#endif
#ifdef PS
Texture2D<float4> T : register(t0);
float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return T.SampleLevel(lin, uv, 0); }
#endif
