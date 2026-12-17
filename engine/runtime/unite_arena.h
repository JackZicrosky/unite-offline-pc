// UNITE: the guest's StandardAllocator memory from ONE 8 GB range (two 4 GB regions). Unity's DynamicHeapAllocator
// tracks its blocks by the address's upper 32 bits in FIVE slots; the Windows heap spreads blocks over more 4 GB
// regions than that, and the sixth was a null dereference (f_cb36b0, 2026-12-16 23:02, the result screen after a
// 10-minute match).
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <set>
namespace unite_arena {
constexpr uint64_t SIZE = 8ull << 30, PAGE = 65536, SLAB = 4 * PAGE, SMALL = 32768;
inline uint8_t* base; inline uint8_t kind[SIZE / PAGE];      // per page: 0 none, 1..60 small class + 1, 0xff a large block's first page
struct Cls { SRWLOCK l = SRWLOCK_INIT; void* free = nullptr; uint8_t *at = nullptr, *end = nullptr; };
inline Cls cls[64]; inline SRWLOCK big = SRWLOCK_INIT;
inline std::map<uint64_t, uint64_t> by_addr, used; inline std::set<std::pair<uint64_t, uint64_t>> by_size; inline uint64_t high;
inline int cls_of(uint64_t n) {                              // 16-byte steps to 128, then four to a doubling
    if (n <= 128) return n ? (int)((n + 15) / 16) - 1 : 0;
    int b = 63 - __builtin_clzll(n - 1); return 8 + (b - 7) * 4 + (int)(((n - 1) >> (b - 2)) & 3);
}
inline uint64_t cls_size(int c) { if (c < 8) return (c + 1) * 16; int b = (c - 8) / 4 + 7; return (1ull << b) + ((uint64_t)((c - 8) % 4 + 1) << (b - 2)); }
inline void init() {
    for (uint64_t a = 0x2000000000ull; a < 0x8000000000ull && !base; a += 0x400000000ull) base = (uint8_t*)VirtualAlloc((void*)a, SIZE, MEM_RESERVE, PAGE_READWRITE);
    if (!base) { fprintf(stderr, "[arena] no room for the game's memory\n"); abort(); }
    by_addr[0] = SIZE; by_size.insert({SIZE, 0}); printf("[arena] game memory at %p + 8 GB\n", (void*)base);
}
inline uint8_t* large(uint64_t n, uint8_t k) {
    n = (n + PAGE - 1) & ~(PAGE - 1); AcquireSRWLockExclusive(&big); if (!base) init();
    auto f = by_size.lower_bound({n, 0}); if (f == by_size.end()) { ReleaseSRWLockExclusive(&big); return nullptr; }
    uint64_t sz = f->first, at = f->second; by_size.erase(f); by_addr.erase(at);
    if (sz > n) by_addr[at + n] = sz - n, by_size.insert({sz - n, at + n});
    used[at] = n; if (at + n > high) high = at + n;
    ReleaseSRWLockExclusive(&big);
    if (!VirtualAlloc(base + at, n, MEM_COMMIT, PAGE_READWRITE)) { fprintf(stderr, "[arena] Windows has no memory left (%llu MB asked)\n", (unsigned long long)(n >> 20)); abort(); }
    if (k == 0xff) kind[at / PAGE] = k; else for (uint64_t i = 0; i < n / PAGE; i++) kind[at / PAGE + i] = k;
    return base + at;
}
inline void* alloc(uint64_t n) {
    if (n > SMALL) return large(n, 0xff);
    const int c = cls_of(n); Cls& k = cls[c]; const uint64_t s = cls_size(c); AcquireSRWLockExclusive(&k.l);
    void* p = k.free;
    if (p) k.free = *(void**)p;
    else {
        if (k.at + s > k.end || !k.at) { k.at = large(SLAB, (uint8_t)(c + 1)); k.end = k.at ? k.at + SLAB : nullptr; }
        if ((p = k.at)) k.at += s;
    }
    ReleaseSRWLockExclusive(&k.l); return p;
}
inline void release(void* p) {
    const uint64_t at = (uint8_t*)p - base; const uint8_t k = kind[at / PAGE];
    if (at >= SIZE || !k) { fprintf(stderr, "[arena] free of a foreign block %p\n", p); return; }
    if (k != 0xff) { Cls& q = cls[k - 1]; AcquireSRWLockExclusive(&q.l); *(void**)p = q.free; q.free = p; ReleaseSRWLockExclusive(&q.l); return; }
    AcquireSRWLockExclusive(&big);
    auto u = used.find(at); uint64_t n = u->second, a = at; used.erase(u); kind[at / PAGE] = 0;
    if (n >= (1 << 20)) VirtualFree(base + at, n, MEM_DECOMMIT);
    auto nx = by_addr.lower_bound(a);
    if (nx != by_addr.end() && nx->first == a + n) { n += nx->second; by_size.erase({nx->second, nx->first}); nx = by_addr.erase(nx); }
    if (nx != by_addr.begin()) { auto pv = std::prev(nx); if (pv->first + pv->second == a) { a = pv->first; n += pv->second; by_size.erase({pv->second, pv->first}); by_addr.erase(pv); } }
    by_addr[a] = n; by_size.insert({n, a}); ReleaseSRWLockExclusive(&big);
}
}
