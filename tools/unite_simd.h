// AArch64 vector / crypto instructions UNITE uses and the stock recompiler lacks. Zen 3: AES-NI + PCLMUL.
#pragma once
#include "rt.h"
#include <immintrin.h>
RT_INLINE __m128i un_x(const V128& v) { return _mm_loadu_si128((const __m128i*)&v); }
RT_INLINE V128 un_v(__m128i x) { V128 r; _mm_storeu_si128((__m128i*)&r, x); return r; }
RT_INLINE u32 un_rol(u32 x, int n) { return x << n | x >> (32 - n); }
RT_INLINE u32 un_ror(u32 x, int n) { return x >> n | x << (32 - n); }
RT_INLINE V128 un_aese(const V128& d, const V128& n) { return un_v(_mm_aesenclast_si128(_mm_xor_si128(un_x(d), un_x(n)), _mm_setzero_si128())); }
RT_INLINE V128 un_aesd(const V128& d, const V128& n) { return un_v(_mm_aesdeclast_si128(_mm_xor_si128(un_x(d), un_x(n)), _mm_setzero_si128())); }
RT_INLINE V128 un_aesmc(const V128& n) { __m128i z = _mm_setzero_si128(); return un_v(_mm_aesenc_si128(_mm_aesdeclast_si128(un_x(n), z), z)); }
RT_INLINE V128 un_aesimc(const V128& n) { return un_v(_mm_aesimc_si128(un_x(n))); }
RT_INLINE V128 un_pmull(u64 a, u64 b) { return un_v(_mm_clmulepi64_si128(_mm_cvtsi64_si128((long long)a), _mm_cvtsi64_si128((long long)b), 0)); }
RT_INLINE V128 un_sha256h(V128 x, V128 y, const V128& w, bool p1) {
    for (int e = 0; e < 4; e++) {
        u32 a = x.s[0], b = x.s[1], g = x.s[2], f = y.s[0];
        u32 t = y.s[3] + (un_ror(f, 6) ^ un_ror(f, 11) ^ un_ror(f, 25)) + (((y.s[1] ^ y.s[2]) & f) ^ y.s[2]) + w.s[e];
        u32 x3 = t + x.s[3], y3 = t + (un_ror(a, 2) ^ un_ror(a, 13) ^ un_ror(a, 22)) + ((a & b) | ((a | b) & g));
        x.s[3] = g; x.s[2] = b; x.s[1] = a; x.s[0] = y3; y.s[3] = y.s[2]; y.s[2] = y.s[1]; y.s[1] = f; y.s[0] = x3;
    }
    return p1 ? x : y;
}
RT_INLINE V128 un_sha256su0(const V128& d, const V128& n) {
    u32 t[4] = {d.s[1], d.s[2], d.s[3], n.s[0]}; V128 r;
    for (int e = 0; e < 4; e++) r.s[e] = (un_ror(t[e], 7) ^ un_ror(t[e], 18) ^ t[e] >> 3) + d.s[e];
    return r;
}
RT_INLINE V128 un_sha256su1(const V128& d, const V128& n, const V128& m) {
    u32 t[4] = {n.s[1], n.s[2], n.s[3], m.s[0]}; V128 r;
    for (int e = 0; e < 4; e++) { u32 k = e < 2 ? m.s[e + 2] : r.s[e - 2]; r.s[e] = (un_ror(k, 17) ^ un_ror(k, 19) ^ k >> 10) + d.s[e] + t[e]; }
    return r;
}
RT_INLINE V128 un_sha1(V128 x, u32 y, const V128& w, int k) {   // k 0: choose, 1: parity, 2: majority
    for (int e = 0; e < 4; e++) {
        u32 b = x.s[1], c = x.s[2], d = x.s[3], f = k == 0 ? (((c ^ d) & b) ^ d) : k == 1 ? (b ^ c ^ d) : ((b & c) | ((b | c) & d));
        u32 t = y + un_rol(x.s[0], 5) + f + w.s[e];
        y = d; x.s[3] = c; x.s[2] = un_rol(b, 30); x.s[1] = x.s[0]; x.s[0] = t;
    }
    return x;
}
RT_INLINE V128 un_sha1su0(const V128& d, const V128& n, const V128& m) { V128 r; r.d[0] = d.d[1] ^ d.d[0] ^ m.d[0]; r.d[1] = n.d[0] ^ d.d[1] ^ m.d[1]; return r; }
RT_INLINE V128 un_sha1su1(const V128& d, const V128& n) {
    u32 t[4] = {d.s[0] ^ n.s[1], d.s[1] ^ n.s[2], d.s[2] ^ n.s[3], d.s[3]}; V128 r;
    for (int e = 0; e < 4; e++) r.s[e] = un_rol(t[e], 1);
    r.s[3] ^= un_rol(t[0], 2); return r;
}
template <class N> RT_INLINE N un_sat(__int128 x) {
    constexpr bool sg = (N)-1 < (N)0; constexpr int b = sizeof(N) * 8;
    const __int128 hi = sg ? ((__int128)1 << (b - 1)) - 1 : ((__int128)1 << b) - 1, lo = sg ? -((__int128)1 << (b - 1)) : 0;
    return (N)(x > hi ? hi : x < lo ? lo : x);
}
template <class S> RT_INLINE S un_sqshl(S x, int sh) {
    constexpr int b = sizeof(S) * 8;
    if (sh >= 0) return x == 0 ? (S)0 : sh >= b ? un_sat<S>(x > 0 ? (__int128)1 << 100 : -((__int128)1 << 100)) : un_sat<S>((__int128)x * ((__int128)1 << sh));
    return (S)(-sh >= b ? (x < 0 ? -1 : 0) : x >> -sh);
}
template <class S> RT_INLINE S un_srshl(S x, int sh) {
    constexpr int b = sizeof(S) * 8; typedef typename std::make_unsigned<S>::type U;
    if (sh >= 0) return sh >= b ? (S)0 : (S)((U)x << sh);
    return -sh > b ? (S)0 : (S)(((__int128)x + ((__int128)1 << (-sh - 1))) >> -sh);
}

// unite_eh.cpp: exception re-entry (gen_eh.py)
extern "C" int un_eh_filter(void* info, u64 cfa, u64 lo, u64 hi);
extern "C" u64 un_eh_pad(void);
RT_INLINE void un_lsi_all(Ctx* __restrict r, LCtx& l) { LANES(0, 31, l.x[i] = r->x[i]); l.sp = r->sp; l.n = r->n; l.z = r->z; l.c = r->c; l.vf = r->vf; }   // every register: a landing pad
