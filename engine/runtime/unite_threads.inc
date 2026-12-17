// UNITE: POSIX threads and the nn::os calls TotK never used. Included at the end of hle_os_thread.cpp (its objects are static).
struct PMutex { SRWLOCK l = SRWLOCK_INIT; std::atomic<DWORD> owner{0}; int depth = 0, type = 0; };   // type: 0 normal, 1 recursive, 2 errorcheck
struct PCond { CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT; };
struct PRw { SRWLOCK l = SRWLOCK_INIT; std::atomic<DWORD> writer{0}; };
static Registry<PMutex> g_pm; static Registry<PCond> g_pc; static Registry<PRw> g_prw;
static const int kEBUSY = 16, kETIMEDOUT = 110, kEAGAIN = 11, kEINVAL = 22, kEPERM = 1, kESRCH = 3;
static int pm_lock(PMutex* m, bool wait) {
    DWORD me = GetCurrentThreadId();
    if (m->owner.load(std::memory_order_relaxed) == me) { if (m->type == 1 || (wait && m->type == 0)) { m->depth++; return 0; } return wait ? 35 : kEBUSY; }
    if (wait) AcquireSRWLockExclusive(&m->l); else if (!TryAcquireSRWLockExclusive(&m->l)) return kEBUSY;
    m->owner.store(me, std::memory_order_relaxed); m->depth = 1; return 0;
}
static int pm_unlock(PMutex* m) {
    if (m->owner.load(std::memory_order_relaxed) != GetCurrentThreadId()) return kEPERM;
    if (--m->depth == 0) { m->owner.store(0, std::memory_order_relaxed); ReleaseSRWLockExclusive(&m->l); }
    return 0;
}
HLE(pthread_mutexattr_init) { *(u32*)c->x[0] = 0; c->x[0] = 0; }
HLE(pthread_mutexattr_destroy) { c->x[0] = 0; }
HLE(pthread_mutexattr_settype) { *(u32*)c->x[0] = (u32)c->x[1] & 3; c->x[0] = 0; }
HLE(pthread_mutex_init) { PMutex* m = g_pm.reset(c->x[0]); m->type = c->x[1] ? (int)(*(u32*)c->x[1] & 3) : 0; c->x[0] = 0; }
HLE(pthread_mutex_destroy) { c->x[0] = 0; }
HLE(pthread_mutex_lock) { c->x[0] = pm_lock(g_pm.get(c->x[0]), true); }
HLE(pthread_mutex_trylock) { c->x[0] = pm_lock(g_pm.get(c->x[0]), false); }
HLE(pthread_mutex_unlock) { c->x[0] = pm_unlock(g_pm.get(c->x[0])); }
HLE_AS(cs_ctor, "_ZN2nn2os6detail36InternalCriticalSectionImplByHorizonC1Ev") { g_pm.reset(c->x[0]); }
HLE_AS(cs_init, "_ZN2nn2os6detail36InternalCriticalSectionImplByHorizon10InitializeEv") { g_pm.reset(c->x[0]); }
HLE_AS(cs_enter, "_ZN2nn2os6detail36InternalCriticalSectionImplByHorizon5EnterEv") { pm_lock(g_pm.get(c->x[0]), true); }
HLE_AS(cs_leave, "_ZN2nn2os6detail36InternalCriticalSectionImplByHorizon5LeaveEv") { pm_unlock(g_pm.get(c->x[0])); }

static s64 real_ns() { FILETIME f; GetSystemTimePreciseAsFileTime(&f); return (s64)((((u64)f.dwHighDateTime << 32) | f.dwLowDateTime) - 116444736000000000ull) * 100; }
static int pc_wait(PCond* q, PMutex* m, s64 ns) {          // ns < 0: no limit
    int d = m->depth; m->depth = 0; m->owner.store(0, std::memory_order_relaxed);
    DWORD ms = ns < 0 ? INFINITE : (DWORD)std::min<s64>((ns + 999999) / 1000000, 0x7ffffffe);
    BOOL ok = SleepConditionVariableSRW(&q->cv, &m->l, ms, 0);
    m->owner.store(GetCurrentThreadId(), std::memory_order_relaxed); m->depth = d;
    return ok ? 0 : kETIMEDOUT;
}
HLE(pthread_cond_init) { g_pc.reset(c->x[0]); c->x[0] = 0; }
HLE(pthread_cond_destroy) { c->x[0] = 0; }
HLE(pthread_cond_signal) { WakeConditionVariable(&g_pc.get(c->x[0])->cv); c->x[0] = 0; }
HLE(pthread_cond_broadcast) { WakeAllConditionVariable(&g_pc.get(c->x[0])->cv); c->x[0] = 0; }
HLE(pthread_cond_wait) { c->x[0] = pc_wait(g_pc.get(c->x[0]), g_pm.get(c->x[1]), -1); }
HLE(pthread_cond_timedwait) { s64* t = (s64*)c->x[2]; c->x[0] = pc_wait(g_pc.get(c->x[0]), g_pm.get(c->x[1]), std::max<s64>(0, t[0] * 1000000000 + t[1] - real_ns())); }
HLE(pthread_rwlock_init) { g_prw.reset(c->x[0]); c->x[0] = 0; }
HLE(pthread_rwlock_destroy) { c->x[0] = 0; }
HLE(pthread_rwlock_rdlock) { AcquireSRWLockShared(&g_prw.get(c->x[0])->l); c->x[0] = 0; }
HLE(pthread_rwlock_wrlock) { PRw* r = g_prw.get(c->x[0]); AcquireSRWLockExclusive(&r->l); r->writer = GetCurrentThreadId(); c->x[0] = 0; }
HLE(pthread_rwlock_unlock) {
    PRw* r = g_prw.get(c->x[0]);
    if (r->writer == GetCurrentThreadId()) { r->writer = 0; ReleaseSRWLockExclusive(&r->l); } else ReleaseSRWLockShared(&r->l);
    c->x[0] = 0;
}
HLE(pthread_once) {
    static std::recursive_mutex om; u32* o = (u32*)c->x[0]; u64 fn = c->x[1], lr = c->x[30];
    if (std::atomic_ref<u32>(*o).load(std::memory_order_acquire) != 2) {
        std::lock_guard<std::recursive_mutex> l(om);
        if (*o == 0) { *o = 1; c->x[30] = 0; call_ind(c, fn); c->x[30] = lr; std::atomic_ref<u32>(*o).store(2, std::memory_order_release); }
    }
    c->x[0] = 0;
}

// keys: their own table, the nn::os slots have 64
static const int kKeys = 1024;
static std::atomic<u32> g_key_next{1}; static u64 g_key_dtor[kKeys]; static thread_local u64 t_key[kKeys];
HLE(pthread_key_create) { u32 k = g_key_next++; if (k >= kKeys) { c->x[0] = kEAGAIN; return; } g_key_dtor[k] = c->x[1]; *(u32*)c->x[0] = k; c->x[0] = 0; }
HLE(pthread_key_delete) { g_key_dtor[(u32)c->x[0] % kKeys] = 0; c->x[0] = 0; }
HLE(pthread_getspecific) { c->x[0] = t_key[(u32)c->x[0] % kKeys]; }
HLE(pthread_setspecific) { t_key[(u32)c->x[0] % kKeys] = c->x[1]; c->x[0] = 0; }

struct PThread { u64 fn, arg, ret = 0; bool detached = false; HThread* t = nullptr; };
static std::mutex g_ptm; static std::unordered_map<u64, PThread*> g_pt; static thread_local PThread* t_pt;
static void pt_finish(Ctx* c) {
    for (int pass = 0; pass < 4; pass++) {
        bool any = false; u32 n = std::min<u32>(g_key_next.load(), kKeys);
        for (u32 i = 1; i < n; i++) if (t_key[i]) { u64 v = t_key[i]; t_key[i] = 0; if (g_key_dtor[i]) { any = true; c->x[0] = v; c->x[30] = 0; call_ind(c, g_key_dtor[i]); } }
        if (!any) break;
    }
}
static DWORD WINAPI pt_entry(LPVOID p) {
    PThread* pt = (PThread*)p; HThread* t = pt->t; t_pt = pt; t_self = t;
    Ctx* c = rt_new_ctx(t->stack + t->stack_size, nullptr, nullptr); rt_bind_thread(c);
    if (rt_fpcr_mxcsr()) { c->fpcr = t->fpcr; rt_fpcr_apply(c->fpcr); }
    c->x[0] = pt->arg; c->x[30] = 0; call_ind(c, pt->fn); pt->ret = c->x[0];
    pt_finish(c); rt_unbind_thread(); return 0;
}
HLE(pthread_attr_init) { memset((void*)c->x[0], 0, 56); c->x[0] = 0; }
HLE(pthread_attr_destroy) { c->x[0] = 0; }
HLE(pthread_attr_setstacksize) { *(u64*)c->x[0] = c->x[1]; c->x[0] = 0; }
HLE(pthread_attr_setdetachstate) { ((u32*)c->x[0])[4] = (u32)c->x[1]; c->x[0] = 0; }
HLE(pthread_create) {
    u64 out = c->x[0], attr = c->x[1], sz = attr ? *(u64*)attr : 0; sz = (std::max<u64>(sz, 1u << 20) + 0xffff) & ~0xffffull;
    u64 ty = (u64)_aligned_malloc(0x200, 16); memset((void*)ty, 0, 0x200);
    HThread* t = g_threads.reset(ty); t->type = ty; t->fn = c->x[2]; t->arg = c->x[3]; t->stack_size = sz; t->fpcr = c->fpcr; t->name = "pthread";
    t->stack = (u64)VirtualAlloc(nullptr, sz, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!t->stack) { c->x[0] = kEAGAIN; return; }
    PThread* pt = new PThread{ t->fn, t->arg }; pt->t = t; pt->detached = attr && ((u32*)attr)[4];
    { std::lock_guard<std::mutex> l(g_ptm); g_pt[ty] = pt; }
    *(u64*)out = ty;
    t->h = CreateThread(nullptr, 256ull << 20, pt_entry, pt, STACK_SIZE_PARAM_IS_A_RESERVATION, &t->tid);
    printf("[os] pthread_create fn=%llx arg=%llx lr=%llx\n", t->fn, t->arg, c->x[30]);
    c->x[0] = t->h ? 0 : kEAGAIN;
}
HLE(pthread_join) {
    PThread* pt = nullptr; { std::lock_guard<std::mutex> l(g_ptm); auto i = g_pt.find(c->x[0]); if (i != g_pt.end()) { pt = i->second; g_pt.erase(i); } }
    if (!pt) { c->x[0] = kESRCH; return; }
    WaitForSingleObject(pt->t->h, INFINITE); CloseHandle(pt->t->h); pt->t->h = nullptr;
    if (c->x[1]) *(u64*)c->x[1] = pt->ret;
    VirtualFree((void*)pt->t->stack, 0, MEM_RELEASE); pt->t->stack = 0; delete pt; c->x[0] = 0;
}
HLE(pthread_detach) { std::lock_guard<std::mutex> l(g_ptm); auto i = g_pt.find(c->x[0]); if (i != g_pt.end()) i->second->detached = true; c->x[0] = 0; }
HLE(pthread_exit) { if (t_pt) t_pt->ret = c->x[0]; pt_finish(c); rt_unbind_thread(); ExitThread(0); }
HLE(pthread_self) { c->x[0] = t_self ? t_self->type : 0; }
HLE(pthread_equal) { c->x[0] = c->x[0] == c->x[1]; }
HLE(pthread_getaffinity_np) { if (c->x[1] >= 8) { memset((void*)c->x[2], 0, c->x[1]); *(u64*)c->x[2] = g_threads.get(c->x[0])->core_mask; } c->x[0] = 0; }
HLE(pthread_setaffinity_np) { if (c->x[1] >= 8) g_threads.get(c->x[0])->core_mask = *(u64*)c->x[2]; c->x[0] = 0; }
HLE(sem_init) { sema_init(c->x[0], (int)c->x[2], 0x7fffffff); c->x[0] = 0; }
HLE(sem_destroy) { c->x[0] = 0; }
HLE(sem_post) { sema_release(g_sema.get(c->x[0]), 1); c->x[0] = 0; }
HLE(sem_wait) { sema_acquire(g_sema.get(c->x[0])); c->x[0] = 0; }
static bool sema_timed(HSema* s, s64 ns) { std::unique_lock<std::mutex> l(s->m); if (ns > 0) s->cv.wait_for(l, std::chrono::nanoseconds(ns), [&] { return s->count > 0; }); if (s->count <= 0) return false; s->count--; return true; }
HLE(sem_trywait) { c->x[0] = sema_timed(g_sema.get(c->x[0]), 0) ? 0 : (u64)-1; }

HLE(clock_gettime) { s64* t = (s64*)c->x[1], n = (int)c->x[0] == 0 ? real_ns() : now_ns(); t[0] = n / 1000000000; t[1] = n % 1000000000; c->x[0] = 0; }
HLE(gettimeofday) { if (c->x[0]) { s64* t = (s64*)c->x[0], n = real_ns(); t[0] = n / 1000000000; t[1] = n % 1000000000 / 1000; } c->x[0] = 0; }
HLE(nanosleep) { s64* t = (s64*)c->x[0]; guest_sleep_ns(t[0] * 1000000000 + t[1]); c->x[0] = 0; }
HLE(usleep) { guest_sleep_ns((s64)(u32)c->x[0] * 1000); c->x[0] = 0; }
HLE(sleep) { guest_sleep_ns((s64)(u32)c->x[0] * 1000000000); c->x[0] = 0; }
HLE(sched_yield) { SwitchToThread(); c->x[0] = 0; }

HLE_AS(os_SemaTry, "_ZN2nn2os19TryAcquireSemaphoreEPNS0_13SemaphoreTypeE") { c->x[0] = sema_timed(g_sema.get(c->x[0]), 0); }
HLE_AS(os_SemaTimed, "_ZN2nn2os21TimedAcquireSemaphoreEPNS0_13SemaphoreTypeENS_8TimeSpanE") { c->x[0] = sema_timed(g_sema.get(c->x[0]), timespan_ns(c->x[1])); }
HLE_AS(os_SemaRelease1, "_ZN2nn2os16ReleaseSemaphoreEPNS0_13SemaphoreTypeE") { sema_release(g_sema.get(c->x[0]), 1); }
HLE_AS(os_CreateSystemEvent, "_ZN2nn2os17CreateSystemEventEPNS0_15SystemEventTypeENS0_14EventClearModeEb") { ev_init(c->x[0], false, (int)c->x[1]); c->x[0] = 0; }
HLE_AS(os_SignalSystemEvent, "_ZN2nn2os17SignalSystemEventEPNS0_15SystemEventTypeE") { ev_signal(g_event.get(c->x[0])); }
HLE_AS(os_StopTimerEvent, "_ZN2nn2os14StopTimerEventEPNS0_14TimerEventTypeE") { HEvent* e = g_event.get(c->x[0]); std::lock_guard<std::mutex> l(e->m); e->timer_next = e->timer_period = 0; }
HLE_AS(os_TryWaitThread, "_ZN2nn2os13TryWaitThreadEPNS0_10ThreadTypeE") { HThread* t = g_threads.get(c->x[0]); c->x[0] = !t->h || WaitForSingleObject(t->h, 0) == WAIT_OBJECT_0; }
HLE_AS(os_SetMemoryPermission, "_ZN2nn2os19SetMemoryPermissionEmmNS0_16MemoryPermissionE") { }   // guest memory stays read / write: no page faults on it
HLE_AS(os_IsVamEnabled, "_ZN2nn2os29IsVirtualAddressMemoryEnabledEv") { c->x[0] = 0; }
HLE_AS(os_GetHostArgc, "_ZN2nn2os11GetHostArgcEv") { c->x[0] = 1; }
HLE_AS(os_GetHostArgv, "_ZN2nn2os11GetHostArgvEv") { static char n[] = "main"; static char* v[2] = { n, nullptr }; c->x[0] = (u64)v; }

// the sdk library's private locks and slots: the same host objects (the stock code needs the console's thread list and kernel)
HLE_AS(sdk_AllocTls, "_ZN2nn2os18SdkAllocateTlsSlotEPNS0_7TlsSlotEPFvmE") { hle_os_AllocateTlsSlot(c); }
static void sm_init(Ctx* c) { g_pm.reset(c->x[0]); }
static void sm_lock(Ctx* c) { pm_lock(g_pm.get(c->x[0]), true); }
static void sm_unlock(Ctx* c) { pm_unlock(g_pm.get(c->x[0])); }
static void sm_try(Ctx* c) { c->x[0] = pm_lock(g_pm.get(c->x[0]), false) == 0; }
static void sm_held(Ctx* c) { c->x[0] = g_pm.get(c->x[0])->owner.load(std::memory_order_relaxed) == GetCurrentThreadId(); }
static void sc_init(Ctx* c) { g_pc.reset(c->x[0]); }
static void sc_signal(Ctx* c) { WakeConditionVariable(&g_pc.get(c->x[0])->cv); }
static void sc_broadcast(Ctx* c) { WakeAllConditionVariable(&g_pc.get(c->x[0])->cv); }
static void sc_wait(Ctx* c) { pc_wait(g_pc.get(c->x[0]), g_pm.get(c->x[1]), -1); }
static void sc_timed(Ctx* c) { c->x[0] = pc_wait(g_pc.get(c->x[0]), g_pm.get(c->x[1]), std::max<s64>(0, timespan_ns(c->x[2]))) == 0; }
static HleReg k_sdk_sync[] = {
    {"_ZN2nn2os12SdkMutexType10InitializeEv", sm_init}, {"_ZN2nn2os12SdkMutexType4LockEv", sm_lock}, {"_ZN2nn2os12SdkMutexType6UnlockEv", sm_unlock},
    {"_ZN2nn2os12SdkMutexType7TryLockEv", sm_try}, {"_ZNK2nn2os12SdkMutexType23IsLockedByCurrentThreadEv", sm_held},
    {"_ZN2nn2os21SdkRecursiveMutexType10InitializeEv", sm_init}, {"_ZN2nn2os21SdkRecursiveMutexType4LockEv", sm_lock}, {"_ZN2nn2os21SdkRecursiveMutexType6UnlockEv", sm_unlock},
    {"_ZN2nn2os21SdkRecursiveMutexType7TryLockEv", sm_try}, {"_ZNK2nn2os21SdkRecursiveMutexType23IsLockedByCurrentThreadEv", sm_held},
    {"_ZN2nn2os24SdkConditionVariableType10InitializeEv", sc_init}, {"_ZN2nn2os24SdkConditionVariableType6SignalEv", sc_signal},
    {"_ZN2nn2os24SdkConditionVariableType9BroadcastEv", sc_broadcast}, {"_ZN2nn2os24SdkConditionVariableType4WaitERNS0_12SdkMutexTypeE", sc_wait},
    {"_ZN2nn2os24SdkConditionVariableType9TimedWaitERNS0_12SdkMutexTypeENS_8TimeSpanE", sc_timed},
};
HLE_AS(os_FlushDataCache, "_ZN2nn2os14FlushDataCacheEPKvm") { }
HLE_AS(os_GetThreadCurrentPriority, "_ZN2nn2os24GetThreadCurrentPriorityEPKNS0_10ThreadTypeE") { c->x[0] = (u64)g_threads.get(c->x[0])->prio; }

// ---------------------------------------------------------------- stopping threads for the garbage collector
// It marks the registers GetThreadContext returns and the whole guest stack [+0x50, +0x58). A recompiled function also
// keeps guest values in host registers and on the host stack: those are copied to the unused bottom of the guest stack.
extern std::atomic<int> g_world_paused;   // rt_main.cpp: no import logging while threads are stopped
HLE_AS(os_SuspendThread, "_ZN2nn2os13SuspendThreadEPNS0_10ThreadTypeE") {
    HThread* t = g_threads.find_fast(c->x[0]);
    if (!t || !t->tid || t == t_self) return;
    g_world_paused.fetch_add(1);
    if (t->susp.fetch_add(1)) return;
    if (!t->sh) t->sh = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t->tid);
    // the host locks the collector may need while the thread is stopped: never stop it inside one
    _lock_file(stdout); _lock_file(stderr); HeapLock(GetProcessHeap());
    if (t->sh && SuspendThread(t->sh) != (DWORD)-1) { t->hc.ContextFlags = CONTEXT_FULL; if (!GetThreadContext(t->sh, &t->hc)) t->hc.Rsp = 0; }
    else t->hc.Rsp = 0;
    HeapUnlock(GetProcessHeap()); _unlock_file(stderr); _unlock_file(stdout);
}
HLE_AS(os_ResumeThread, "_ZN2nn2os12ResumeThreadEPNS0_10ThreadTypeE") {
    HThread* t = g_threads.find_fast(c->x[0]);
    if (!t || t == t_self || t->susp.load() <= 0) return;
    if (t->susp.fetch_sub(1) == 1 && t->sh) ResumeThread(t->sh);
    g_world_paused.fetch_sub(1);
}
HLE_AS(os_GetThreadSuspendCount, "_ZN2nn2os21GetThreadSuspendCountEPKNS0_10ThreadTypeE") {
    HThread* t = g_threads.find_fast(c->x[0]); c->x[0] = t ? (u64)t->susp.load() : 0;
}
HLE_AS(os_GetThreadContext, "_ZN2nn2os16GetThreadContextEPNS0_24ThreadContextInfoAarch64EPKNS0_10ThreadTypeE") {
    u64* o = (u64*)c->x[0]; HThread* t = g_threads.find_fast(c->x[1]); memset(o, 0, 0x320);   // x0-x28, fp, lr, sp, pc, pstate, v0-v31
    if (!t || !t->cx) return;
    const Ctx* g = t->cx; for (int i = 0; i < 31; i++) o[i] = g->x[i];
    o[31] = g->sp; memcpy((u8*)o + 0x110, g->v, 0x200);
    u64 sp = t->hc.Rsp; if (!sp || sp >= t->host_hi || !t->stack_size) return;
    u64 room = g->sp > t->stack + 0x1000 && g->sp <= t->stack + t->stack_size ? (g->sp - t->stack) / 2 & ~15ull : 0;
    const u64 regs = 16 * 8 + 16 * 16;   // rax..r15, xmm0..15
    if (room < regs) return;
    u8* d = (u8*)t->stack; memcpy(d, &t->hc.Rax, 16 * 8); memcpy(d + 16 * 8, &t->hc.Xmm0, 16 * 16);
    u64 n = std::min<u64>({t->host_hi - sp & ~7ull, room - regs, 256 << 10}); memcpy(d + regs, (void*)sp, n); n += regs;
    if (t->gc_host_len > n && t->gc_host_len <= room) memset(d + n, 0, t->gc_host_len - n);   // last time's leftovers
    t->gc_host_len = n;
}
