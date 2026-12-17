// UNITE's sound: nn::audio::AudioOut (its Wwise mixes everything itself and hands over finished PCM16 buffers) through WASAPI
// shared mode (Windows converts to the device's format), following the default device. nn::audio::AudioIn: no microphone.
// TOTK_AUDIO=0 / null: silent, paced by the clock. UN_AUDIO_WAV=<file>: everything the game plays, as a WAV (silent runs too).
#include "hle.h"
#define NOMINMAX
#include <windows.h>
#include <mmreg.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <avrt.h>
#include <algorithm>
#include <vector>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
void hle_sysevent_init(u64 ev, bool autoclear);
void hle_sysevent_signal(u64 ev);
namespace {
struct OutBuf { u64 next, data, capacity, size, offset; };       // nn::audio::AudioOutBuffer (0x28), only read through the calls below
static_assert(sizeof(OutBuf) == 0x28);
struct Out {
    std::mutex m; std::thread th; std::atomic<bool> quit{false}; HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    u32 rate = 48000; int ch = 2; u64 event = 0; bool started = false;
    struct Q { u64 buf, end; }; std::deque<Q> queued; std::deque<u64> released;
    u64 pushed = 0, played = 0; LARGE_INTEGER t0{}; u64 t0_bytes = 0; u64 nbuf = 0, dry = 0;
    std::vector<u8> fifo; size_t rd = 0;   // PCM not yet given to the device
    IAudioClient* ac = nullptr; IAudioRenderClient* rc = nullptr; UINT32 bufn = 0; std::wstring dev_id; float gain = 1;
    FILE* wav = nullptr; u64 wav_n = 0; u32 peak = 0;
};
std::mutex g_m; std::unordered_map<u64, Out*> g_outs;
Out* get(u64 a) { std::lock_guard<std::mutex> l(g_m); auto it = g_outs.find(a); return it == g_outs.end() ? nullptr : it->second; }
bool null_audio() { static const bool n = [] { const char* e = getenv("TOTK_AUDIO"); return e && (!strcmp(e, "0") || !strcmp(e, "null") || !strcmp(e, "off")); }(); return n; }
double qfreq() { static const double f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return (double)x.QuadPart; }(); return f; }
void wav_head(Out* o) {
    u32 n = (u32)o->wav_n, br = o->rate * o->ch * 2; u16 ba = (u16)(o->ch * 2), bits = 16, fmt = 1, ch = (u16)o->ch; u32 s16_ = 16, riff = 36 + n;
    fseek(o->wav, 0, SEEK_SET); fwrite("RIFF", 1, 4, o->wav); fwrite(&riff, 4, 1, o->wav); fwrite("WAVEfmt ", 1, 8, o->wav); fwrite(&s16_, 4, 1, o->wav);
    fwrite(&fmt, 2, 1, o->wav); fwrite(&ch, 2, 1, o->wav); fwrite(&o->rate, 4, 1, o->wav); fwrite(&br, 4, 1, o->wav); fwrite(&ba, 2, 1, o->wav);
    fwrite(&bits, 2, 1, o->wav); fwrite("data", 1, 4, o->wav); fwrite(&n, 4, 1, o->wav); fseek(o->wav, 0, SEEK_END); fflush(o->wav);
}
void close_dev(Out* o) { if (o->ac) o->ac->Stop(); if (o->rc) { o->rc->Release(); o->rc = nullptr; } if (o->ac) { o->ac->Release(); o->ac = nullptr; } }
std::wstring default_id(IMMDeviceEnumerator* en, IMMDevice** out) {
    IMMDevice* d = nullptr; std::wstring r;
    if (en && SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d))) { LPWSTR id = nullptr; if (SUCCEEDED(d->GetId(&id))) { r = id; CoTaskMemFree(id); } if (out) *out = d; else d->Release(); }
    return r;
}
bool open_dev(Out* o, IMMDeviceEnumerator* en) {
    IMMDevice* d = nullptr; o->dev_id = default_id(en, &d); if (!d) return false;
    HRESULT hr = d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&o->ac); d->Release();
    WAVEFORMATEXTENSIBLE wf{}; wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; wf.Format.nChannels = (WORD)o->ch; wf.Format.nSamplesPerSec = o->rate; wf.Format.wBitsPerSample = 16;
    wf.Format.nBlockAlign = (WORD)(o->ch * 2); wf.Format.nAvgBytesPerSec = o->rate * o->ch * 2; wf.Format.cbSize = sizeof wf - sizeof(WAVEFORMATEX);
    wf.Samples.wValidBitsPerSample = 16; wf.dwChannelMask = o->ch == 6 ? 0x3F : 3; wf.SubFormat = {1, 0, 0x10, {0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}};   // PCM
    if (SUCCEEDED(hr)) hr = o->ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 200000, 0, &wf.Format, nullptr);
    if (SUCCEEDED(hr)) hr = o->ac->SetEventHandle(o->wake);
    if (SUCCEEDED(hr)) hr = o->ac->GetBufferSize(&o->bufn);
    if (SUCCEEDED(hr)) hr = o->ac->GetService(__uuidof(IAudioRenderClient), (void**)&o->rc);
    if (SUCCEEDED(hr)) hr = o->ac->Start();
    if (FAILED(hr)) { static int n = 0; if (n++ < 3) printf("[audio] AudioOut: the device refused (hr %08lx)\n", (unsigned long)hr); close_dev(o); return false; }
    printf("[audio] AudioOut on the default device: %u Hz %d ch, device buffer %u frames\n", o->rate, o->ch, o->bufn);
    return true;
}
bool feed(Out* o) {   // (o->m held) as much as the device has room for; false: the device is gone
    UINT32 pad = 0; if (FAILED(o->ac->GetCurrentPadding(&pad))) return false;
    const size_t fb = o->ch * 2; const UINT32 n = (UINT32)std::min<size_t>(o->bufn - pad, (o->fifo.size() - o->rd) / fb);
    if (!n) return true;
    BYTE* p = nullptr; if (FAILED(o->rc->GetBuffer(n, &p))) return false;
    memcpy(p, o->fifo.data() + o->rd, n * fb);
    if (o->gain != 1) for (size_t i = 0; i < n * (size_t)o->ch; i++) ((s16*)p)[i] = (s16)std::clamp(((s16*)p)[i] * o->gain, -32768.f, 32767.f);
    if (FAILED(o->rc->ReleaseBuffer(n, 0))) return false;
    o->rd += n * fb; o->played += n * fb;
    if (o->rd > 65536) { o->fifo.erase(o->fifo.begin(), o->fifo.begin() + o->rd); o->rd = 0; }
    return true;
}
void run(Out* o) {   // releases each buffer once the device has taken it (or its time has passed, with no device)
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD ti = 0; HANDLE mm = AvSetMmThreadCharacteristicsW(L"Pro Audio", &ti);
    IMMDeviceEnumerator* en = nullptr;
    if (null_audio()) printf("[audio] AudioOut: silent (TOTK_AUDIO), %u Hz %d ch\n", o->rate, o->ch);
    else CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
    const u32 bps = o->rate * o->ch * 2; ULONGLONG checked = 0;
    while (!o->quit) {
        const ULONGLONG now = GetTickCount64();
        if (en && (!checked || now - checked >= 1000)) {   // the first open, a new default device, or a lost one
            checked = now;
            if (o->ac && default_id(en, nullptr) != o->dev_id) close_dev(o);
            if (!o->ac) { open_dev(o, en); std::lock_guard<std::mutex> l(o->m); QueryPerformanceCounter(&o->t0); o->t0_bytes = o->played; }
        }
        WaitForSingleObject(o->wake, o->ac ? 10 : 2);
        bool sig = false;
        {
            std::lock_guard<std::mutex> l(o->m);
            if (o->started && !o->queued.empty()) {
                if (o->ac) { if (!feed(o)) close_dev(o); }
                else {
                    LARGE_INTEGER n; QueryPerformanceCounter(&n);
                    const u64 due = std::min(o->pushed, o->t0_bytes + (u64)((n.QuadPart - o->t0.QuadPart) / qfreq() * bps));
                    if (due > o->played) { o->rd = std::min(o->fifo.size(), o->rd + (size_t)(due - o->played)); o->played = due; }
                    if (o->played == o->pushed) { o->fifo.clear(); o->rd = 0; }
                }
            }
            while (!o->queued.empty() && o->queued.front().end <= o->played) { o->released.push_back(o->queued.front().buf); o->queued.pop_front(); sig = true; }
            if (sig && o->queued.empty()) o->dry++;
        }
        if (sig && o->event) hle_sysevent_signal(o->event);
    }
    close_dev(o); if (en) en->Release(); if (mm) AvRevertMmThreadCharacteristics(mm); CoUninitialize();
}
void open_out(Ctx* c, u64 ev, u64 par) {
    Out* o = new Out; const u32 r = *(u32*)par; const u16 ch = *(u16*)(par + 4);
    if (r) o->rate = r;
    o->ch = ch >= 6 ? 6 : 2; o->event = ev; if (ev) hle_sysevent_init(ev, true);
    if (const char* w = getenv("UN_AUDIO_WAV")) if (*w && (o->wav = fopen(w, "wb"))) wav_head(o);
    if (const char* v = getenv("TOTK_VOLUME")) if (*v) o->gain = (float)atof(v);
    { std::lock_guard<std::mutex> l(g_m); g_outs[c->x[0]] = o; }
    o->th = std::thread(run, o);
    c->x[0] = 0;
}
}  // namespace
HLE_AS(ao_InitParam, "_ZN2nn5audio27InitializeAudioOutParameterEPNS0_17AudioOutParameterE") { *(u64*)c->x[0] = 0; }
HLE_AS(ao_OpenEv, "_ZN2nn5audio19OpenDefaultAudioOutEPNS0_8AudioOutEPNS_2os11SystemEventERKNS0_17AudioOutParameterE") { open_out(c, c->x[1], c->x[2]); }
HLE_AS(ao_Open, "_ZN2nn5audio19OpenDefaultAudioOutEPNS0_8AudioOutERKNS0_17AudioOutParameterE") { open_out(c, 0, c->x[1]); }
HLE_AS(ao_Channels, "_ZN2nn5audio23GetAudioOutChannelCountEPKNS0_8AudioOutE") { Out* o = get(c->x[0]); c->x[0] = o ? (u64)o->ch : 0; }
HLE_AS(ao_Rate, "_ZN2nn5audio21GetAudioOutSampleRateEPKNS0_8AudioOutE") { Out* o = get(c->x[0]); c->x[0] = o ? o->rate : 0; }
HLE_AS(ao_Format, "_ZN2nn5audio23GetAudioOutSampleFormatEPKNS0_8AudioOutE") { c->x[0] = 2; }   // PcmInt16
HLE_AS(ao_State, "_ZN2nn5audio16GetAudioOutStateEPKNS0_8AudioOutE") { Out* o = get(c->x[0]); c->x[0] = o && o->started ? 0 : 1; }   // Started 0, Stopped 1
HLE_AS(ao_SetInfo, "_ZN2nn5audio21SetAudioOutBufferInfoEPNS0_14AudioOutBufferEPvmm") { *(OutBuf*)c->x[0] = {0, c->x[1], c->x[2], c->x[3], 0}; }
HLE_AS(ao_Data, "_ZN2nn5audio28GetAudioOutBufferDataPointerEPKNS0_14AudioOutBufferE") { c->x[0] = ((OutBuf*)c->x[0])->data; }
HLE_AS(ao_Cap, "_ZN2nn5audio27GetAudioOutBufferBufferSizeEPKNS0_14AudioOutBufferE") { c->x[0] = ((OutBuf*)c->x[0])->capacity; }
HLE_AS(ao_Start, "_ZN2nn5audio13StartAudioOutEPNS0_8AudioOutE") {
    Out* o = get(c->x[0]); c->x[0] = 0; if (!o) return;
    std::lock_guard<std::mutex> l(o->m); o->started = true; QueryPerformanceCounter(&o->t0); o->t0_bytes = o->played;
}
HLE_AS(ao_Append, "_ZN2nn5audio20AppendAudioOutBufferEPNS0_8AudioOutEPNS0_14AudioOutBufferE") {
    Out* o = get(c->x[0]); const OutBuf* b = (const OutBuf*)c->x[1]; const u64 ba = c->x[1]; c->x[0] = 0; if (!o) return;   // returns true when taken
    std::lock_guard<std::mutex> l(o->m);
    const void* p = (const void*)(b->data + b->offset);
    o->fifo.insert(o->fifo.end(), (const u8*)p, (const u8*)p + b->size);
    if (o->wav && b->size) { fwrite(p, 1, b->size, o->wav); o->wav_n += b->size; if (!(o->nbuf & 63)) wav_head(o); }
    for (u64 i = 0; i + 2 <= b->size; i += 2) { const int v = ((const s16*)p)[i / 2]; const u32 a = (u32)(v < 0 ? -v : v); if (a > o->peak) o->peak = a; }
    if (o->queued.empty() && !o->ac) { QueryPerformanceCounter(&o->t0); o->t0_bytes = o->pushed; }
    o->pushed += b->size; o->queued.push_back({ba, o->pushed});
    if (!(o->nbuf++ % 5000)) printf("[audio] AudioOut: buffer %llu (%llu bytes), %zu queued, peak %u, ran dry %llu times\n", (unsigned long long)o->nbuf, (unsigned long long)b->size, o->queued.size(), o->peak, (unsigned long long)o->dry);
    c->x[0] = 1;
}
HLE_AS(ao_Released, "_ZN2nn5audio25GetReleasedAudioOutBufferEPNS0_8AudioOutE") {
    Out* o = get(c->x[0]); c->x[0] = 0; if (!o) return;
    std::lock_guard<std::mutex> l(o->m); if (!o->released.empty()) { c->x[0] = o->released.front(); o->released.pop_front(); }
}
HLE_AS(ao_Stop, "_ZN2nn5audio12StopAudioOutEPNS0_8AudioOutE") {
    Out* o = get(c->x[0]); if (!o) return;
    std::lock_guard<std::mutex> l(o->m); o->started = false; o->fifo.clear(); o->rd = 0;
    for (auto& q : o->queued) o->released.push_back(q.buf);
    o->queued.clear(); o->played = o->pushed;
}
HLE_AS(ao_Close, "_ZN2nn5audio13CloseAudioOutEPNS0_8AudioOutE") {
    Out* o = get(c->x[0]); if (!o) return;
    { std::lock_guard<std::mutex> l(g_m); g_outs.erase(c->x[0]); }
    o->quit = true; SetEvent(o->wake); o->th.join(); if (o->wav) { wav_head(o); fclose(o->wav); }
    CloseHandle(o->wake); delete o;
}
// no microphone: "not found" (nn::audio, 153-0001), so voice chat stays off
HLE_AS(ai_Open, "_ZN2nn5audio11OpenAudioInEPNS0_7AudioInEPKcRKNS0_16AudioInParameterE") { c->x[0] = 153 | 1 << 9; }
HLE_AS(ai_OpenDef, "_ZN2nn5audio18OpenDefaultAudioInEPNS0_7AudioInERKNS0_16AudioInParameterE") { c->x[0] = 153 | 1 << 9; }
HLE_AS(ad_Name, "_ZN2nn5audio24GetActiveAudioDeviceNameEPNS0_15AudioDeviceNameE") { memset((void*)c->x[0], 0, 256); strcpy((char*)c->x[0], "AudioTvOutput"); }
HLE_AS(ar_IsValid, "_ZN2nn5audio29IsValidAudioRendererParameterERKNS0_22AudioRendererParameterE") { c->x[0] = 1; }
HLE_AS(ar_State, "_ZN2nn5audio21GetAudioRendererStateENS0_19AudioRendererHandleE") { c->x[0] = 0; }   // Started
HLE_AS(ai_Param, "_ZN2nn5audio26InitializeAudioInParameterEPNS0_16AudioInParameterE") { *(u64*)c->x[0] = 0; }
HLE_AS(ar_CopyPool, "_ZN2nn5audio18CopyMemoryPoolDataEPKNS0_14MemoryPoolTypeEPvPKvm") { memcpy((void*)c->x[1], (const void*)c->x[2], c->x[3]); }
