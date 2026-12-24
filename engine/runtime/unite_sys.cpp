// UNITE: the Switch services TotK never used, answered for a console whose only network is this PC.
#include "hle.h"
#include <windows.h>
#include <bcrypt.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
void hle_sysevent_init(u64 ev, bool autoclear);
void hle_sysevent_signal(u64 ev);
static const u32 kOffline = 110 | 300 << 9;        // nn::Result: module 110 (nifm), a failure
static const int kENETDOWN = 100;
static thread_local int t_err;
static void neg(Ctx* c) { t_err = kENETDOWN; c->x[0] = (u64)-1; }
static void zero(Ctx* c) { c->x[0] = 0; }
static void one(Ctx* c) { c->x[0] = 1; }
static void nothing(Ctx*) {}
static void offline(Ctx* c) { c->x[0] = kOffline; }
static void ready(Ctx* c) { u64 e = c->x[1]; hle_sysevent_init(e, false); hle_sysevent_signal(e); c->x[0] = 0; }
static void swap32(Ctx* c) { c->x[0] = __builtin_bswap32((u32)c->x[0]); }
static void swap16(Ctx* c) { c->x[0] = __builtin_bswap16((u16)c->x[0]); }
static void getlast(Ctx* c) { c->x[0] = (u64)t_err; }
static void setlast(Ctx* c) { t_err = (int)c->x[0]; }
#define NS "_ZN2nn6socket"
static void my_ip(Ctx* c) { *(u32*)c->x[0] = 0x0100007f; c->x[0] = 0; }
static HleReg k_regs[] = {
    // network state
    {"_ZN2nn4nifm18IsNetworkAvailableEv", one}, {"_ZN2nn4nifm22IsNetworkRequestOnHoldEv", zero}, {"_ZN2nn4nifm31HandleNetworkRequestErrorResultEv", zero},
    {"_ZN2nn4nifm26GetCurrentPrimaryIpAddressEP7in_addr", my_ip}, {"_ZN2nn4nifm10InitializeEv", zero}, {"_ZN2nn4nifm20SubmitNetworkRequestEv", zero}, {"_ZN2nn4nifm27SubmitNetworkRequestAndWaitEv", zero}, {"_ZN2nn4nifm20CancelNetworkRequestEv", zero}, {"_ZN2nn3nsd9ResolveExEPNS0_4FqdnERKS1_", offline},
    // accounts and friends: no Nintendo Account service, requests complete at once with a failure
    {"_ZN2nn7account36EnsureNetworkServiceAccountAvailableERKNS0_10UserHandleE", zero}, {"_ZN2nn7account12AsyncContext9GetResultEv", zero},
    {"_ZN2nn7account44EnsureNetworkServiceAccountIdTokenCacheAsyncEPNS0_12AsyncContextERKNS0_10UserHandleE", zero},
    {"_ZN2nn7account12AsyncContext14GetSystemEventEPNS_2os11SystemEventE", ready}, {"_ZN2nn7friends12AsyncContext14GetSystemEventEPNS_2os11SystemEventE", ready},
    {"_ZN2nn7account42NintendoAccountAuthorizationRequestContext14GetSystemEventEPNS_2os11SystemEventE", ready},
    {"_ZN2nn7account42NintendoAccountAuthorizationRequestContext34GetResultWithInteractionIfRequiredEv", zero},
    {"_ZN2nn7account41CreateNintendoAccountAuthorizationRequestEPNS0_42NintendoAccountAuthorizationRequestContextERKNS0_10UserHandleERKNS0_45NintendoAccountAuthorizationRequestParametersEPvm", zero},
    {"_ZN2nn7account42NintendoAccountAuthorizationRequestContextD1Ev", nothing}, {"_ZNK2nn7friends12AsyncContext9GetResultEv", offline},
    {"_ZN2nn2ec19ShopServiceAccessor13AsyncResponse7TryWaitEv", one},
    {"_ZN2nn2ec19ShopServiceAccessor13AsyncResponse7GetSizeEPm", offline}, {"_ZN2nn2ec19ShopServiceAccessor13AsyncResponse3GetEPvm", offline},   // no online store
    {"_ZNK2nn2ec19ShopServiceAccessor13AsyncResponse12GetErrorCodeEv", zero},
    {"_ZN2nn4pctl25TryBeginFreeCommunicationEb", one}, {"_ZN2nn4pctl28IsFreeCommunicationAvailableEv", one},
    // on-screen keyboard: cancelled
    
    {"_ZN2nn2oe42SetOperationModeChangedNotificationEnabledEb", nothing}, {"_ZN2nn2oe21IsCpuOverclockEnabledEv", zero},
    {"_ZN2nn5audio13ListAudioOutsEPNS0_12AudioOutInfoEi", zero}, {"_ZN2nn5audio12ListAudioInsEPNS0_11AudioInInfoEi", zero},
};
static void empty_list(Ctx* c) { *(int*)c->x[0] = 0; c->x[0] = 0; }
static HleReg k_lists[] = {
    {"_ZN2nn7friends13GetFriendListEPiPNS0_6FriendERKNS_7account3UidEiiRKNS0_12FriendFilterE", empty_list}, {"_ZN2nn7friends13GetFriendListEPiPNS0_6FriendEiiRKNS0_12FriendFilterE", empty_list} };
// the game deletes these objects through their vtable, so give them one whose entries are an empty game function
static u64 k_vt[8] = {0x7100533270, 0x7100533270, 0x7100533270, 0x7100533270, 0x7100533270, 0x7100533270, 0x7100533270, 0x7100533270};
static void ctor_vt(Ctx* c) { *(u64*)c->x[0] = (u64)k_vt; }
static HleReg k_ctor[] = {{"_ZN2nn3ngc15ProfanityFilterC1Ev", ctor_vt}, {"_ZN2nn3ngc15ProfanityFilter10InitializeEPvmb", zero}, {"_ZN2nn3ngc46MaskProfanityWordsInTextForPlatformRegionChinaEPc", zero},
    {"_ZN2nn7account12AsyncContextC1Ev", ctor_vt}, {"_ZN2nn7friends12AsyncContextC1Ev", ctor_vt}, {"_ZN2nn7account42NintendoAccountAuthorizationRequestContextC1Ev", ctor_vt}};
HLE_AS(ngc_check, "_ZN2nn3ngc47CheckProfanityWordsInTextForPlatformRegionChinaEPbPKc") { *(u8*)c->x[0] = 0; c->x[0] = 0; }
HLE_AS(acc_HasDone, "_ZN2nn7account12AsyncContext7HasDoneEPb") { *(u8*)c->x[1] = 1; c->x[0] = 0; }
HLE_AS(acc_ListAllUsers, "_ZN2nn7account12ListAllUsersEPiPNS0_3UidEi") {     // hle_account.cpp's one user
    int n = (int)c->x[2] > 0; *(int*)c->x[0] = n;
    if (n) { u64* u = (u64*)c->x[1]; u[0] = 0x0123456789ABCDEFull; u[1] = 0x0FEDCBA987654321ull; }
    c->x[0] = 0;
}
HLE_AS(acc_NsaId, "_ZN2nn7account26GetNetworkServiceAccountIdEPNS0_23NetworkServiceAccountIdERKNS0_10UserHandleE") { *(u64*)c->x[0] = 0x5a1c0de000000001ull; c->x[0] = 0; }   // a made-up local account number
// Who logs in: at home always the same one. At a friend's (UN_SERVER_IP) every PC needs its own, or all would be the host's trainer: a random
// one, made once and kept with this PC's user data.
static const char* account() {
    static char t[40] = "5a1c0de0-0000-4000-8000-000000000001"; static bool done = false; if (done) return t; done = true; const char *ip = getenv("UN_SERVER_IP"), *u = getenv("TOTK_USERDATA"); if (!ip || !*ip || !u) return t;
    const std::string f = std::string(u) + "/friend-account.txt"; char r[40] = {}; if (FILE* i = fopen(f.c_str(), "rb")) { size_t n = fread(r, 1, 36, i); fclose(i); if (n == 36 && r[8] == '-' && r[23] == '-') { memcpy(t, r, 36); return t; } }
    std::random_device d; snprintf(t, sizeof t, "%08x-%04x-4%03x-8%03x-%08x%04x", d(), d() & 0xffff, d() & 0xfff, d() & 0xfff, d(), d() & 0xffff); if (FILE* o = fopen(f.c_str(), "wb")) { fwrite(t, 1, 36, o); fclose(o); }
    return t;
}
// a made-up code the local server accepts; it means nothing to anybody else
HLE_AS(acc_AuthCode, "_ZN2nn7account42NintendoAccountAuthorizationRequestContext20GetAuthorizationCodeEPmPcm") { const char* t = account(); u64 n = 36; if (c->x[3] > n) memcpy((void*)c->x[2], t, n + 1); *(u64*)c->x[1] = n; c->x[0] = 0; }
HLE_AS(acc_LoadToken, "_ZN2nn7account37LoadNetworkServiceAccountIdTokenCacheEPmPcmRKNS0_10UserHandleE") { static const char t[] = "local.this-pc-only.unite"; u64 n = sizeof t - 1; if (c->x[2] >= n) memcpy((void*)c->x[1], t, n); *(u64*)c->x[0] = n; c->x[0] = 0; }
static bool parse_ip(const char* s, u32* out) { unsigned a, b, d, e; char x; if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &d, &e, &x) != 4 || (a | b | d | e) > 255) return false; *out = a | b << 8 | d << 16 | e << 24; return true; }
HLE_AS(so_pton, "_ZN2nn6socket8InetPtonEiPKcPv") { c->x[0] = (int)c->x[0] == 2 && parse_ip((const char*)c->x[1], (u32*)c->x[2]); }
HLE_AS(so_aton, "_ZN2nn6socket8InetAtonEPKcPNS0_6InAddrE") { c->x[0] = parse_ip((const char*)c->x[0], (u32*)c->x[1]); }
HLE_AS(so_ntop, "_ZN2nn6socket8InetNtopEiPKvPcj") { if ((int)c->x[0] != 2) { c->x[0] = 0; return; } const u8* a = (const u8*)c->x[1]; snprintf((char*)c->x[2], (u32)c->x[3], "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); c->x[0] = c->x[2]; }
HLE_AS(so_ntoa, "_ZN2nn6socket8InetNtoaENS0_6InAddrE") { static thread_local char b[16]; u32 a = (u32)c->x[0]; snprintf(b, sizeof b, "%u.%u.%u.%u", a & 255, a >> 8 & 255, a >> 16 & 255, a >> 24); c->x[0] = (u64)b; }

HLE_AS(oe_DisplayVersion, "_ZN2nn2oe17GetDisplayVersionEPNS0_14DisplayVersionE") { memset((void*)c->x[0], 0, 16); strcpy((char*)c->x[0], "1.17.2"); }
HLE_AS(oe_DefaultRes, "_ZN2nn2oe27GetDefaultDisplayResolutionEPiS1_") { *(int*)c->x[0] = 1920; *(int*)c->x[1] = 1080; }
HLE_AS(oe_DeviceId, "_ZN2nn2oe17GetPseudoDeviceIdEPNS_4util4UuidE") { for (int i = 0; i < 16; i++) ((u8*)c->x[0])[i] = (u8)(0x5a + i * 7); }
HLE_AS(cr_random, "_ZN2nn6crypto36GenerateCryptographicallyRandomBytesEPvm") { BCryptGenRandom(nullptr, (PUCHAR)c->x[0], (ULONG)c->x[1], BCRYPT_USE_SYSTEM_PREFERRED_RNG); }
HLE_AS(cr_sha256, "_ZN2nn6crypto18GenerateSha256HashEPvmPKvm") { if (c->x[1] >= 32) BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)c->x[2], (ULONG)c->x[3], (PUCHAR)c->x[0], 32); }
HLE_AS(cs_isnan, "_ZN2nn4cstd5IsNanEf") { u32 b = c->v[0].s[0] & 0x7fffffff; c->x[0] = b > 0x7f800000; }
HLE_AS(cs_isinf, "_ZN2nn4cstd5IsInfEf") { c->x[0] = (c->v[0].s[0] & 0x7fffffff) == 0x7f800000; }
HLE_AS(fs_FreeSpace, "_ZN2nn2fs16GetFreeSpaceSizeEPlPKc") { *(s64*)c->x[0] = 8ll << 30; c->x[0] = 0; }
HLE_AS(sk_work, "_ZN2nn5swkbd25GetRequiredWorkBufferSizeEb") { c->x[0] = 0xd000; }
HLE_AS(sk_str, "_ZN2nn5swkbd27GetRequiredStringBufferSizeEv") { c->x[0] = 0x7d4; }
HLE_AS(sk_chk, "_ZN2nn5swkbd34GetRequiredTextCheckWorkBufferSizeEv") { c->x[0] = 0x1000; }
HLE_AS(hid_styleEvent, "_ZN2nn3hid27BindNpadStyleSetUpdateEventERKjPNS_2os15SystemEventTypeENS3_14EventClearModeE") { hle_sysevent_init(c->x[1], (int)c->x[2] == 1); hle_sysevent_signal(c->x[1]); }
