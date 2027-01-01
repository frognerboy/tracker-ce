#pragma once
// The Cortex-M instructions of utility/dspinst.h in plain C, for the parts the tests run.
#define dspinst_h_
#include <cstdint>
static inline int32_t hostSat(int64_t v, int bits)
{
    const int64_t top = (1ll << (bits - 1)) - 1;
    return v > top ? top : v < -top - 1 ? -top - 1 : v;
}
static inline int32_t hostB(uint32_t v) { return (int16_t)v; }
static inline int32_t hostT(uint32_t v) { return (int16_t)(v >> 16); }
static inline uint32_t hostPack(int32_t t, int32_t b) { return ((uint32_t)t << 16) | (b & 0xffff); }
static inline int32_t signed_saturate_rshift(int32_t v, int bits, int shift) { return hostSat(v >> shift, bits); }
static inline int16_t saturate16(int32_t v) { return hostSat(v, 16); }
static inline int32_t signed_multiply_32x16b(int32_t a, uint32_t b) { return ((int64_t)a * hostB(b)) >> 16; }
static inline int32_t signed_multiply_32x16t(int32_t a, uint32_t b) { return ((int64_t)a * hostT(b)) >> 16; }
static inline int32_t multiply_32x32_rshift32(int32_t a, int32_t b) { return ((int64_t)a * b) >> 32; }
static inline int32_t multiply_32x32_rshift32_rounded(int32_t a, int32_t b) { return ((int64_t)a * b + 0x80000000ll) >> 32; }
static inline int32_t multiply_accumulate_32x32_rshift32_rounded(int32_t s, int32_t a, int32_t b) { return s + multiply_32x32_rshift32_rounded(a, b); }
static inline int32_t multiply_subtract_32x32_rshift32_rounded(int32_t s, int32_t a, int32_t b) { return (((int64_t)s << 32) - (int64_t)a * b + 0x80000000ll) >> 32; }
static inline uint32_t pack_16t_16t(int32_t a, int32_t b) { return hostPack(hostT(a), hostT(b)); }
static inline uint32_t pack_16t_16b(int32_t a, int32_t b) { return hostPack(hostT(a), hostB(b)); }
static inline uint32_t pack_16b_16b(int32_t a, int32_t b) { return hostPack(a, b); }
static inline uint32_t signed_add_16_and_16(uint32_t a, uint32_t b) { return hostPack(hostSat(hostT(a) + hostT(b), 16), hostSat(hostB(a) + hostB(b), 16)); }
static inline int32_t signed_subtract_16_and_16(int32_t a, int32_t b) { return hostPack(hostSat(hostT(a) - hostT(b), 16), hostSat(hostB(a) - hostB(b), 16)); }
static inline int32_t signed_halving_add_16_and_16(int32_t a, int32_t b) { return hostPack((hostT(a) + hostT(b)) >> 1, (hostB(a) + hostB(b)) >> 1); }
static inline int32_t signed_halving_subtract_16_and_16(int32_t a, int32_t b) { return hostPack((hostT(a) - hostT(b)) >> 1, (hostB(a) - hostB(b)) >> 1); }
static inline int32_t signed_multiply_accumulate_32x16b(int32_t s, int32_t a, uint32_t b) { return s + signed_multiply_32x16b(a, b); }
static inline int32_t signed_multiply_accumulate_32x16t(int32_t s, int32_t a, uint32_t b) { return s + signed_multiply_32x16t(a, b); }
static inline int32_t multiply_16bx16b(uint32_t a, uint32_t b) { return hostB(a) * hostB(b); }
static inline int32_t multiply_16bx16t(uint32_t a, uint32_t b) { return hostB(a) * hostT(b); }
static inline int32_t multiply_16tx16b(uint32_t a, uint32_t b) { return hostT(a) * hostB(b); }
static inline int32_t multiply_16tx16t(uint32_t a, uint32_t b) { return hostT(a) * hostT(b); }
static inline int32_t multiply_16tx16t_add_16bx16b(uint32_t a, uint32_t b) { return hostT(a) * hostT(b) + hostB(a) * hostB(b); }
static inline int32_t multiply_16tx16b_add_16bx16t(uint32_t a, uint32_t b) { return hostT(a) * hostB(b) + hostB(a) * hostT(b); }
static inline int32_t substract_32_saturate(uint32_t a, uint32_t b) { return hostSat((int64_t)(int32_t)a - (int32_t)b, 32); }
static inline int32_t multiply_32x32_rshift(int32_t x, int32_t y, int z) { return ((int64_t)x * y) >> z; }
