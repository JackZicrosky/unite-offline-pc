// HD texture packs (Pokemon UNITE): included by runtime/nvn/vulkan/textures.c, before upload_texture_.
//
// The game's UI pictures (icons, portraits, emblems, item art) are small single-level 2D textures. Each one's guest
// bytes are hashed when they are first uploaded (and again when they change); the hash, size and format name it:
//   textures/dump/<hash>_<w>x<h>.tga      written when UNITE_TEX_DUMP=1 (setting graphics.texture_dump), RGBA, top-left
//   textures/replace/<hash>[_anything].tga   when present, drawn instead, at its own (bigger) size
// (both under the game's run folder). A replacement is an RGBA8 image of the original's colour space with one level;
// the game samples with normalised coordinates, so a 2x or 4x picture fills the same place sharper. When the texture's
// bytes change (a reused atlas, a rewritten picture) the replacement is dropped and the game's own texels shown again.
// UNITE_TEX_REPLACE=0 (setting graphics.hd_textures off): no replacements. Tools: tools/texpack.py (upscale the dump).
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define tp_mkdir(p) _mkdir(p)
#define tp_icmp _stricmp
#else
#include <dirent.h>
#include <strings.h>
#define tp_mkdir(p) mkdir(p, 0755)
#define tp_icmp strcasecmp
#endif

typedef struct { uint64_t key; char *path; } TpEntry;
static TpEntry *tp_tab;
static int tp_n, tp_cap;
static int tp_rep = -1, tp_dump = -1;
static uint64_t *tp_dumped;   // keys dumped this run (open addressing, 0 = empty)
static uint32_t tp_dumped_cap;
static uint64_t tp_stat_rep, tp_stat_dump, tp_stat_skipfmt;

static uint64_t tp_hash(const uint8_t *p, uint64_t n, uint64_t seed) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ seed ^ (n * 0xff51afd7ed558ccdull), i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, p + i, 8);
        h = (h ^ v) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    for (; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull; h ^= h >> 33;
    return h ? h : 1;
}

static void tp_add(const char *name) {
    size_t L = strlen(name);
    if (L < 20 || tp_icmp(name + L - 4, ".tga")) return;
    char hex[17];
    memcpy(hex, name, 16);
    hex[16] = 0;
    char *end;
    uint64_t k = strtoull(hex, &end, 16);
    if (*end || !k) return;
    if (tp_n == tp_cap) { tp_cap = tp_cap ? tp_cap * 2 : 256; tp_tab = realloc(tp_tab, tp_cap * sizeof *tp_tab); }
    tp_tab[tp_n].key = k;
    tp_tab[tp_n].path = malloc(L + 18);
    snprintf(tp_tab[tp_n].path, L + 18, "textures/replace/%s", name);
    tp_n++;
}

static void tp_scan(void) {
    const char *e = getenv("UNITE_TEX_REPLACE");
    tp_rep = !(e && *e == '0');
    e = getenv("UNITE_TEX_DUMP");
    tp_dump = e && *e && *e != '0';
    if (tp_dump) {
        tp_mkdir("textures");
        tp_mkdir("textures/dump");
    }
    if (!tp_rep) return;
#ifdef _WIN32
    struct _finddata_t fd;
    intptr_t hf = _findfirst("textures/replace/*.tga", &fd);
    if (hf == -1) { tp_rep = 0; return; }
    do { tp_add(fd.name); } while (!_findnext(hf, &fd));
    _findclose(hf);
#else
    DIR *d = opendir("textures/replace");
    if (!d) { tp_rep = 0; return; }
    struct dirent *de;
    while ((de = readdir(d))) tp_add(de->d_name);
    closedir(d);
#endif
    if (!tp_n) tp_rep = 0;
    LOG("[texpack] %d replacement pictures in textures/replace%s\n", tp_n, tp_dump ? "; dumping new UI pictures to textures/dump" : "");
}

static int tp_index(uint64_t k) {
    for (int i = 0; i < tp_n; i++) if (tp_tab[i].key == k) return i;
    return -1;
}
static const char *tp_find(uint64_t k) {
    const int i = tp_index(k);
    return i < 0 ? NULL : tp_tab[i].path;
}

static bool tp_dumped_add(uint64_t k) {   // true: new
    if (!tp_dumped) { tp_dumped_cap = 1 << 14; tp_dumped = calloc(tp_dumped_cap, 8); }
    if (!tp_dumped) return false;
    uint32_t i = (uint32_t)(k * 0x9E3779B97F4A7C15ull >> 40) & (tp_dumped_cap - 1);
    for (uint32_t p = 0; p < tp_dumped_cap; p++, i = (i + 1) & (tp_dumped_cap - 1)) {
        if (tp_dumped[i] == k) return false;
        if (!tp_dumped[i]) { tp_dumped[i] = k; return true; }
    }
    return false;
}

// 32-bit TGA, top-left origin; px RGBA
static bool tp_write_tga(const char *path, const uint8_t *px, uint32_t w, uint32_t h) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint8_t hd[18] = {0, 0, 2};
    hd[12] = w & 255; hd[13] = w >> 8; hd[14] = h & 255; hd[15] = h >> 8; hd[16] = 32; hd[17] = 0x28;
    fwrite(hd, 1, 18, f);
    uint8_t *row = malloc((size_t)w * 4);
    for (uint32_t y = 0; row && y < h; y++) {
        const uint8_t *s = px + (size_t)y * w * 4;
        for (uint32_t x = 0; x < w; x++) row[x * 4] = s[x * 4 + 2], row[x * 4 + 1] = s[x * 4 + 1], row[x * 4 + 2] = s[x * 4], row[x * 4 + 3] = s[x * 4 + 3];
        fwrite(row, 1, (size_t)w * 4, f);
    }
    free(row);
    fclose(f);
    return true;
}

// uncompressed 24 / 32-bit TGA (either origin) -> RGBA
static uint8_t *tp_read_tga(const char *path, uint32_t *ow, uint32_t *oh) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t hd[18];
    uint8_t *px = NULL;
    if (fread(hd, 1, 18, f) == 18 && hd[2] == 2 && (hd[16] == 32 || hd[16] == 24) && !hd[1]) {
        uint32_t w = hd[12] | hd[13] << 8, h = hd[14] | hd[15] << 8, bpp = hd[16] / 8;
        bool top = hd[17] & 0x20;
        fseek(f, 18 + hd[0], SEEK_SET);
        uint8_t *raw = w && h && w <= 16384 && h <= 16384 ? malloc((size_t)w * h * bpp) : NULL;
        if (raw && fread(raw, 1, (size_t)w * h * bpp, f) == (size_t)w * h * bpp && (px = malloc((size_t)w * h * 4))) {
            for (uint32_t y = 0; y < h; y++) {
                const uint8_t *s = raw + (size_t)(top ? y : h - 1 - y) * w * bpp;
                uint8_t *d = px + (size_t)y * w * 4;
                for (uint32_t x = 0; x < w; x++)
                    d[x * 4] = s[x * bpp + 2], d[x * 4 + 1] = s[x * bpp + 1], d[x * 4 + 2] = s[x * bpp], d[x * 4 + 3] = bpp == 4 ? s[x * bpp + 3] : 255;
            }
            *ow = w; *oh = h;
        }
        free(raw);
    }
    fclose(f);
    return px;
}

static int tp_fmt4(VkFormat vf) {   // 1 RGBA8, 2 BGRA8, 0 other
    if (vf == VK_FORMAT_R8G8B8A8_UNORM || vf == VK_FORMAT_R8G8B8A8_SRGB) return 1;
    if (vf == VK_FORMAT_B8G8R8A8_UNORM || vf == VK_FORMAT_B8G8R8A8_SRGB) return 2;
    return 0;
}

static bool tp_candidate(NvnTexture *t, TexBackend *b) {
    return (t->target == 1 || t->target == 5) && (t->levels <= 1) && t->layout.levels <= 1 && t->layout.layers <= 1 &&
           t->layout.depth <= 1 && t->samples <= 1 && !(t->flags & 8) && !b->scalable && !b->gpu_owned && t->width >= 8 &&
           t->height >= 8 && t->width <= 2048 && t->height <= 2048 && !(b->aspect & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT));
}

// level 0 as RGBA (malloc), or NULL for formats not handled
static uint8_t *tp_decode(NvnTexture *t, TexBackend *b, const uint8_t *mem) {
    LevelLayout l = tegra_level(&t->layout, 0);
    bool linear = nvn_flags_linear(t->flags);
    const uint8_t *src = mem + l.offset;
    uint8_t *out = malloc((uint64_t)l.w * l.h * 4);
    if (!out) return NULL;
    if (b->astc_bw && !b->astc_hdr) {
        if (astc_decode_par_src(src, linear, t->stride, l.wb, l.hb, l.block_height_log2, l.block_depth_log2, l.w, l.h, b->astc_bw,
                                b->astc_bh, b->astc_srgb, out))
            return out;
        uint8_t *blocks = malloc((uint64_t)l.wb * l.hb * 16);
        if (!blocks) { free(out); return NULL; }
        if (linear) for (uint32_t y = 0; y < l.hb; y++) memcpy(blocks + (uint64_t)y * l.wb * 16, src + (uint64_t)y * t->stride, l.wb * 16);
        else tegra_deswizzle(src, blocks, l.wb, l.hb, 1, 16, l.block_height_log2, l.block_depth_log2);
        astc_decode_par(blocks, l.w, l.h, b->astc_bw, b->astc_bh, b->astc_srgb, out);
        free(blocks);
        return out;
    }
    if (fmt_of(t->format).vf == VK_FORMAT_R8_UNORM && t->layout.fmt && t->layout.fmt->bpb == 1) {   // (font atlases, masks: grey)
        uint8_t *g = malloc((uint64_t)l.wb * l.hb);
        if (!g) { free(out); return NULL; }
        if (linear) for (uint32_t y = 0; y < l.hb; y++) memcpy(g + (uint64_t)y * l.wb, src + (uint64_t)y * t->stride, l.wb);
        else tegra_deswizzle(src, g, l.wb, l.hb, 1, 1, l.block_height_log2, l.block_depth_log2);
        for (uint64_t i = 0; i < (uint64_t)l.w * l.h; i++) { uint8_t v = g[(i / l.w) * l.wb + i % l.w]; out[i * 4] = out[i * 4 + 1] = out[i * 4 + 2] = v; out[i * 4 + 3] = 255; }
        free(g);
        return out;
    }
    int k = tp_fmt4(fmt_of(t->format).vf);
    if (!k || !t->layout.fmt || t->layout.fmt->bpb != 4) { free(out); return NULL; }
    if (linear) for (uint32_t y = 0; y < l.hb; y++) memcpy(out + (uint64_t)y * l.wb * 4, src + (uint64_t)y * t->stride, l.wb * 4);
    else tegra_deswizzle(src, out, l.wb, l.hb, 1, 4, l.block_height_log2, l.block_depth_log2);
    if (k == 2) for (uint64_t i = 0; i < (uint64_t)l.w * l.h; i++) { uint8_t c = out[i * 4]; out[i * 4] = out[i * 4 + 2]; out[i * 4 + 2] = c; }
    return out;
}

// a replacement's pixels in the layout of the original: BGRA swapped; a one-channel (R8) original reads (r, 0, 0, 1)
static void tp_fix(NvnTexture *t, uint8_t *px, uint32_t w, uint32_t h) {
    VkFormat vf = fmt_of(t->format).vf;
    if (tp_fmt4(vf) == 2)
        for (uint64_t i = 0; i < (uint64_t)w * h; i++) { uint8_t c = px[i * 4]; px[i * 4] = px[i * 4 + 2]; px[i * 4 + 2] = c; }
    else if (vf == VK_FORMAT_R8_UNORM)
        for (uint64_t i = 0; i < (uint64_t)w * h; i++) { px[i * 4 + 1] = px[i * 4 + 2] = 0; px[i * 4 + 3] = 255; }
}

static bool texpack_srgb(NvnTexture *t, TexBackend *b) {
    if (b->astc_bw) return b->astc_srgb;
    VkFormat vf = fmt_of(t->format).vf;
    return vf == VK_FORMAT_R8G8B8A8_SRGB || vf == VK_FORMAT_B8G8R8A8_SRGB;
}

// create_image_ for a replaced texture: its size, one level, RGBA8 / BGRA8 of the original's colour space
static void texpack_extent(NvnTexture *t, TexBackend *b, uint32_t *tw, uint32_t *th, uint32_t *levels, VkFormat *vf) {
    if (!b->rp_w) return;
    *tw = b->rp_w; *th = b->rp_h; *levels = 1;
    bool s = texpack_srgb(t, b);
    if (tp_fmt4(*vf) == 2) *vf = s ? VK_FORMAT_B8G8R8A8_SRGB : VK_FORMAT_B8G8R8A8_UNORM;
    else *vf = s ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    b->astc_bc3 = false;
}

// upload_texture_ with new bytes in t: true when it uploaded a replacement (nothing else to do)
static bool texpack_upload(NvnTexture *t, TexBackend *b, const uint8_t *mem, uint64_t total) {
    if (tp_rep < 0) tp_scan();
    if (!tp_rep && !tp_dump && !b->rp_w) return false;
    uint64_t key = 0;
    if (b->rp_w || tp_candidate(t, b)) key = tp_hash(mem, total, (uint64_t)t->format << 40 ^ (uint64_t)t->width << 20 ^ t->height);
    if (b->rp_w && key != b->rp_key) {   // new bytes: the game's own picture again
        extern uint32_t vk_view_gen;
        free(b->rp_px);
        b->rp_px = NULL;
        b->rp_w = b->rp_h = 0;
        destroy_image(b);
        create_image(t, b);
        vk_view_gen++;
    }
    if (!key || b->rp_w) goto up;
    if (tp_dump && tp_dumped_add(key)) {
        char path[96];
        snprintf(path, sizeof path, "textures/dump/%016llx_%ux%u.tga", (unsigned long long)key, t->width, t->height);
        struct stat st;
        if (stat(path, &st)) {
            uint8_t *px = tp_decode(t, b, mem);
            if (px) { tp_write_tga(path, px, t->width, t->height); tp_stat_dump++; free(px); }
            else if (tp_stat_skipfmt++ < 40) LOG("[texpack] not dumped: nvn fmt %#x %ux%u (format not handled)\n", t->format, t->width, t->height);
        }
    }
    if (tp_rep && (!b->astc_hdr)) {
        const char *p = tp_find(key);
        uint32_t w, h;
        uint8_t *px = p ? tp_read_tga(p, &w, &h) : NULL;
        if (px) {
            extern uint32_t vk_view_gen;
            tp_fix(t, px, w, h);
            b->rp_px = px; b->rp_w = w; b->rp_h = h; b->rp_key = key; b->rp_idx = tp_index(key) + 1;
            destroy_image(b);
            create_image(t, b);
            vk_view_gen++;
            if (tp_stat_rep++ < 2000) LOG("[texpack] %ux%u nvn fmt %#x -> %s (%ux%u)\n", t->width, t->height, t->format, p, w, h);
        }
    }
up:
    if (!b->rp_w) return false;
    if (!b->rp_px) {   // (pixels are freed after each upload; a re-made image (VRAM residency) reads the file again)
        uint32_t w = 0, h = 0;
        uint8_t *px = b->rp_idx > 0 && b->rp_idx <= tp_n ? tp_read_tga(tp_tab[b->rp_idx - 1].path, &w, &h) : NULL;
        if (!px || w != b->rp_w || h != b->rp_h) {   // (gone or changed on disk: the game's own picture)
            extern uint32_t vk_view_gen;
            free(px);
            b->rp_w = b->rp_h = 0;
            destroy_image(b);
            create_image(t, b);
            vk_view_gen++;
            return false;
        }
        tp_fix(t, px, w, h);
        b->rp_px = px;
    }
    if (b->width != b->rp_w || b->height != b->rp_h) {   // (made again elsewhere at the guest size: once more with ours)
        extern uint32_t vk_view_gen;
        destroy_image(b);
        create_image(t, b);
        vk_view_gen++;
    }
    bool inl;
    VkCommandBuffer cb = up_cmd(b, &inl);
    // (in bands of at most 8 MB: one 64 MB span for a 4096 x 4096 picture is a whole ring chunk)
    const uint32_t row = b->rp_w * 4, band = row ? ((8u << 20) / row ? (8u << 20) / row : 1) : 1;
    for (uint32_t y = 0; y < b->rp_h; y += band) {
        const uint32_t n = b->rp_h - y < band ? b->rp_h - y : band;
        vk_up_kind = 4; VkSpan s = vk_transient((uint64_t)row * n, 16); vk_up_kind = 0;
        memcpy(s.ptr, (const uint8_t *)b->rp_px + (size_t)y * row, (size_t)row * n);
        VkBufferImageCopy rg = {.bufferOffset = s.off, .bufferRowLength = b->rp_w, .bufferImageHeight = n,
                                .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageOffset = {0, (int32_t)y, 0},
                                .imageExtent = {b->rp_w, n, 1}};
        vkCmdCopyBufferToImage(cb, s.buf, b->image, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    }
    if (inl) vk_full_barrier(cb);
    free(b->rp_px);   // (copied into the staging ring: not kept in RAM)
    b->rp_px = NULL;
    return true;
}
