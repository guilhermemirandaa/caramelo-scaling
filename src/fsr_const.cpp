#include <stdint.h>
#include <math.h>
#define A_CPU 1
#include "../terceiros/ffx_a.h"
#include "../terceiros/ffx_fsr1.h"
void ConstEasu(uint32_t* c, float iw, float ih, float ow, float oh) { FsrEasuCon(c, c+4, c+8, c+12, iw, ih, iw, ih, ow, oh); }
void ConstRcas(uint32_t* c, float paradas) { FsrRcasCon(c, paradas); }
