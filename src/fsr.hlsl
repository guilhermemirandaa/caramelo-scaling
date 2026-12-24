// Usa o FSR 1 da AMD (licenca MIT, pasta terceiros)
cbuffer CB : register(b0) { uint4 c0, c1, c2, c3; };
SamplerState lin : register(s0);
Texture2D<float4> Ent : register(t0);
RWTexture2D<unorm float4> Saida : register(u0);
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
#ifdef EASU
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return Ent.GatherRed(lin, p); }
AF4 FsrEasuGF(AF2 p) { return Ent.GatherGreen(lin, p); }
AF4 FsrEasuBF(AF2 p) { return Ent.GatherBlue(lin, p); }
#else
#define FSR_RCAS_F 1
AF4 FsrRcasLoadF(ASU2 p) { uint w, h; Ent.GetDimensions(w, h); return Ent.Load(int3(clamp(p, 0, int2(w, h) - 1), 0)); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#endif
#include "ffx_fsr1.h"
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    AF3 c;
#ifdef EASU
    FsrEasuF(c, id.xy, c0, c1, c2, c3);
#else
    FsrRcasF(c.r, c.g, c.b, id.xy, c0);
#endif
    Saida[id.xy] = float4(c, 1);
}
