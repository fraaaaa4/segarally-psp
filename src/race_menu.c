/* Sega Rally PSP - the race's pause menu, see race_menu.h.
 *
 * The original stops a race with a small box, EXIT? NO / YES / RESTART.  This one has the same and what the PSP version adds, in the manner of the game's selection screens: their
 * blue backdrop, a chrome title on a torn red bar, metal name plates, a yellow frame round what is chosen (race_art.h, made by tools/make_race_art.py). */
#include <pspctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspkernel.h>
#include "race_menu.h"
#include "race_gfx.h"
#include "race_art.h"
#include "menu_padcfg.h"

RaceCfg race_cfg = { -1, 0 };
static char cfg_path[256];
static int page, at, ticks, veil, row_now;
static void backdrop_load(const char *base);

void race_cfg_load(const char *base)
{
    int v[8] = { -1, 0, 0, 1, 0, 0, 1, 0 };
    snprintf(cfg_path, sizeof cfg_path, "%s/psp.cfg", base);
    FILE *f = fopen(cfg_path, "r");
    if (f) {
        (void)!fscanf(f, "pedals=%d keyrow=%d time=%d lamps=%d fps30=%d stretch=%d longer=%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
        fclose(f);
    }
    race_cfg.pedals = v[0] >= 0 && v[0] < PC_TYPES ? v[0] : -1; race_cfg.keyrow = v[1];
    rg_set = (RgSet){ .time = v[2] & 3, .lamps = 1, .half = v[4] != 0, .stretch = v[5] != 0, .longer = v[6] != 0 };
    backdrop_load(base);
}
void race_cfg_save(void)
{
    FILE *f = cfg_path[0] ? fopen(cfg_path, "w") : NULL;
    if (!f) return;
    fprintf(f, "pedals=%d\nkeyrow=%d\ntime=%d\nlamps=%d\nfps30=%d\nstretch=%d\nlonger=%d\n", race_cfg.pedals, race_cfg.keyrow, rg_set.time, rg_set.lamps, rg_set.half, rg_set.stretch, rg_set.longer);
    fclose(f);
}
int race_pad_row(int keyrow)
{
    if (race_cfg.pedals >= 0 && race_cfg.keyrow == keyrow) return race_cfg.pedals;
    return keyrow;
}

/* ---- the pages ---- */
enum { M_CONTINUE, M_RESTART, M_LEAVE, M_OPTIONS, M_COUNT };
enum { O_PEDALS, O_TIME, O_FPS, O_SCREEN, O_FAR, O_BACK, O_COUNT };
static const char *const option_words[O_COUNT] = { "CONTROLS", "TIME OF DAY", "FRAME RATE", "SCREEN", "DRAW DISTANCE", "BACK" };
static int keyrow_now;

static const char *value(int o)
{
    static const char *const pedals[PC_TYPES] = { "TYPE A", "TYPE B" }, *const times[4] = { "DAY", "DAWN", "SUNSET", "NIGHT" };
    switch (o) {
    case O_PEDALS: return pedals[row_now % PC_TYPES];
    case O_TIME: return times[rg_set.time & 3];
    case O_FPS: return rg_set.half ? "30" : "60";
    case O_SCREEN: return rg_set.stretch ? "STRETCHED" : "WIDE";
    case O_FAR: return rg_set.longer ? "LONG" : "ORIGINAL";
    }
    return "";
}
static void change(int o, int by)
{
    switch (o) {
    case O_PEDALS: row_now = (row_now + PC_TYPES + by) % PC_TYPES; race_cfg.pedals = row_now; race_cfg.keyrow = keyrow_now; break;
    case O_TIME: rg_set.time = (rg_set.time + 4 + by) & 3; break;
    case O_FPS: rg_set.half ^= 1; break;
    case O_SCREEN: rg_set.stretch ^= 1; break;
    case O_FAR: rg_set.longer ^= 1; break;
    }
}

void race_menu_open(int keyrow)
{
    page = at = ticks = 0; veil = 0x40;
    keyrow_now = keyrow;
    row_now = race_pad_row(keyrow);
    if (row_now < 0 || row_now >= PC_TYPES) row_now = 0;
}
int race_menu_keys(unsigned pe)
{
    const int n = page ? O_COUNT : M_COUNT;
    ticks++;
    if (pe & PSP_CTRL_DOWN) at = (at + 1) % n;
    if (pe & PSP_CTRL_UP) at = (at + n - 1) % n;
    if (page) {
        if (pe & PSP_CTRL_LEFT) change(at, -1);
        if (pe & PSP_CTRL_RIGHT) change(at, 1);
        if (pe & PSP_CTRL_CROSS && at != O_BACK) change(at, 1);
        if (pe & (PSP_CTRL_CIRCLE | PSP_CTRL_START) || (pe & PSP_CTRL_CROSS && at == O_BACK)) { page = 0; at = M_OPTIONS; race_cfg_save(); }
        return RM_NONE;
    }
    if (pe & PSP_CTRL_CIRCLE) return RM_CONTINUE;
    if (pe & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
        if (pe & PSP_CTRL_START && !(pe & PSP_CTRL_CROSS) && at == M_CONTINUE) return RM_CONTINUE;
        switch (at) {
        case M_CONTINUE: return RM_CONTINUE;
        case M_RESTART: return RM_RESTART;
        case M_LEAVE: return RM_LEAVE;
        default: page = 1; at = 0;
        }
    }
    return RM_NONE;
}

/* ---- the backdrop: the blue one of the game's SELECT GAME / CAR SELECT / SELECT COURSE, unpacked from the player's own data (menu/SCRL_SLT.DAT: 40 colours, 181 characters of 8 x 8 dots in byte
 * pairs, a map of 44 x 28).  Its four fields repeat every 176 x 112 dots.  Without the file: plain fields of the same two blues ---- */
#define BD_W 176
#define BD_H 112
static unsigned char __attribute__((aligned(64))) backdrop[256 * 128];
static unsigned __attribute__((aligned(64))) backdrop_clut[256];
static int backdrop_ok;
static int unpack_pairs(const unsigned char *s, const unsigned char *end, unsigned char *out, int max)       /* as bpe_expand of menu_arcade.c, on plain memory */
{
    int n = 0;
    if (end - s < 8) return 0;
    const unsigned size = (unsigned)s[0] << 24 | (unsigned)s[1] << 16 | (unsigned)s[2] << 8 | s[3];
    s += 4;
    if (size > (unsigned)(end - s)) return 0;
    end = s + size;
    while (s < end) {
        unsigned char left[256], right[256], stack[512];
        int run = *s++, c = 0, depth = 0;
        for (int i = 0; i < 256; i++) { left[i] = (unsigned char)i; right[i] = 0; }
        for (;;) {                                  /* the pairs: runs of entries that stand for themselves, runs of pairs */
            if (run > 127) { c += run - 127; run = 0; }
            if (c >= 256) break;
            for (int i = 0; i <= run && c < 256; i++, c++) {
                if (s + 2 > end) return n;
                left[c] = *s++;
                if (left[c] != c) right[c] = *s++;
            }
            if (c >= 256 || s >= end) break;
            run = *s++;
        }
        if (s + 2 > end) break;
        int packed = s[0] << 8 | s[1];
        s += 2;
        while (depth || packed) {
            int b;
            if (depth) b = stack[--depth];
            else { if (s >= end) return n; packed--; b = *s++; }
            if (left[b] == b) { if (n >= max) return n; out[n++] = (unsigned char)b; }
            else { if (depth > 509) return n; stack[depth++] = right[b]; stack[depth++] = left[b]; }
        }
    }
    return n;
}
static void backdrop_load(const char *base)
{
    enum { MAP = 0x2F9C, CHARS = 0x1EFC };
    char path[300];
    if (backdrop_ok) return;
    snprintf(path, sizeof path, "%s/menu/SCRL_SLT.DAT.raw", base);
    FILE *f = fopen(path, "rb");
    unsigned char *d = f ? malloc(MAP + 4 + 44 * 28 * 2 + 16384) : NULL;
    char head[16];                                  /* (the converter's: MBK1, one block, its place, its size) */
    if (d && fread(head, 1, 16, f) == 16 && !memcmp(head, "MBK1", 4) && fread(d, 1, MAP + 4 + 44 * 28 * 2, f) == MAP + 4 + 44 * 28 * 2 && d[MAP + 1] == 44 && d[MAP + 3] == 28) {
        unsigned char *chars = d + MAP + 4 + 44 * 28 * 2;
        const int n = unpack_pairs(d + CHARS, d + MAP, chars, 16384);
        for (int i = 0; i < 40; i++) { const unsigned c = (unsigned)d[2 * i] << 8 | d[2 * i + 1]; backdrop_clut[i] = 0xFF000000u | (c & 31) * 255 / 31 | (c >> 5 & 31) * 255 / 31 << 8 | (c >> 10 & 31) * 255 / 31 << 16; }
        for (int y = 0; y <= BD_H; y++)             /* (one row and one column more, for the smoothing) */
            for (int x = 0; x <= BD_W; x++) {
                const int X = x % BD_W, Y = y % BD_H, m = MAP + 4 + 2 * ((Y >> 3) * 44 + (X >> 3)), at = ((d[m] & 15) << 8 | d[m + 1]) * 32 + (Y & 7) * 8 + (X & 7);
                backdrop[256 * y + x] = at < n ? chars[at] : 0;
            }
        backdrop_ok = n > 8000;
        sceKernelDcacheWritebackRange(backdrop, sizeof backdrop);
        sceKernelDcacheWritebackRange(backdrop_clut, sizeof backdrop_clut);
    }
    free(d);
    if (f) fclose(f);
}

/* ---- drawing ---- */
static void art(int what, float x, float y, unsigned light)
{
    const RgGlyph g = { x, y, art_at[what].w, art_at[what].h, art_at[what].x, art_at[what].y, art_at[what].w, art_at[what].h };
    rg_picture(&g, 1, race_art + 1024, ART_W, ART_H, race_art, light);
}
static float wide(const char *s)
{
    float w = 0;
    for (; *s; s++) w += *s > 32 && *s < 91 ? art_letter[*s - 33].adv : 5.0f;
    return w;
}
static int words(RgGlyph *g, const char *s, float x, float y)
{
    int n = 0;
    for (; *s; s++) {
        if (*s <= 32 || *s >= 91) { x += 5.0f; continue; }
        const int k = *s - 33;
        g[n++] = (RgGlyph){ (float)(int)(x - 1.5f), y, art_letter[k].w, 16, art_letter[k].x, art_letter[k].y, art_letter[k].w, 16 };
        x += art_letter[k].adv;
    }
    return n;
}
static int frame(RgBox *b, float x0, float y0, float x1, float y1)      /* the yellow frame round what is chosen: 4 dots thick, its left side in the shade; it glows slowly, as the game's */
{
    const int k = ticks & 63, v = 190 + 2 * (k < 32 ? k : 63 - k);
    const unsigned lit = 0xFF000000u | (unsigned)v << 8 | (unsigned)v, dim = 0xFF000000u | (unsigned)(v * 11 / 16) << 8 | (unsigned)(v * 11 / 16);
    b[0] = (RgBox){ x0 - 7, y0 - 7, x1 + 7, y0 - 3, lit, lit };
    b[1] = (RgBox){ x0 - 7, y0 - 3, x0 - 3, y1 + 3, dim, dim };
    b[2] = (RgBox){ x1 + 3, y0 - 3, x1 + 7, y1 + 3, dim, lit };
    b[3] = (RgBox){ x0 - 7, y1 + 3, x1 + 7, y1 + 7, lit, lit };
    return 4;
}

void race_menu_draw(void)
{
    const int want = page && (at == O_TIME || at == O_SCREEN || at == O_FAR) ? 0x40 : 0xFF;          /* the backdrop comes in over the race; it thins out for what changes the picture */
    veil += veil < want ? (want - veil > 24 ? 24 : want - veil) : -(veil - want > 24 ? 24 : veil - want);
    const unsigned in = (unsigned)veil;
    if (backdrop_ok) {
        RgGlyph g[4];
        for (int i = 0; i < 4; i++) g[i] = (RgGlyph){ (float)(i & 1) * 240, (float)(i >> 1) * 136, 240, 136, 0, 0, BD_W, BD_H };
        rg_picture(g, 4, backdrop, 256, 128, backdrop_clut, in << 24 | 0xFFFFFF);
    } else {
        RgBox b[16];
        for (int i = 0; i < 16; i++) {
            const unsigned c = in << 24 | (((i >> 2) + i) & 1 ? 0x8C4A29u : 0xA56B4Au);
            b[i] = (RgBox){ (float)(i & 3) * 120, (float)(i >> 2) * 68, (float)(i & 3) * 120 + 120, (float)(i >> 2) * 68 + 68, c, c };
        }
        rg_boxes(b, 16);
    }
    if (!page) {
        for (int i = 0; i < M_COUNT; i++) {         /* the name plates, on chequers of greys: the chosen one lit, the others in the dark */
            const float x0 = 142, x1 = x0 + 196, y0 = 60 + 42 * (float)i, y1 = y0 + 34;
            const int on = i == at;
            RgBox b[32];
            int n = 0;
            for (int k = 0; k < 28; k++) {
                const int c = ((k % 14) + k / 14) & 1;
                const float x = x0 + 14 * (float)(k % 14), y = y0 + 17 * (float)(k / 14);
                const unsigned a = on ? (c ? 0xFF867E80u : 0xFF706868u) : c ? 0xFF000018u : 0xFF000008u;
                b[n++] = (RgBox){ x, y, x + 14, y + 17, a, a };
            }
            if (on) n += frame(b + n, x0, y0, x1, y1);
            rg_boxes(b, n);
            art(ART_PLATE0 + i, x0, y0, on ? 0xFFFFFFFFu : 0xFFA0A0A0u);
        }
        art(ART_PAUSE, 108, 6, 0xFFFFFFFFu);
    } else {
        RgBox b[O_COUNT + 4];
        RgGlyph g[40];
        int n = 0;
        for (int i = 0; i < O_COUNT; i++) {         /* brown fields, the chosen one green, as under the game's plates */
            const float y0 = 59 + 27 * (float)i;
            const unsigned c = i == at ? 0xFF73DE42u : 0xFF004A6Bu;
            b[n++] = (RgBox){ 52, y0, 428, y0 + 20, c, c };
        }
        n += frame(b + n, 52, 59 + 27 * (float)at, 428, 79 + 27 * (float)at);
        rg_boxes(b, n);
        for (int i = 0; i < O_COUNT; i++) {
            const float y0 = 61 + 27 * (float)i;
            const char *v = value(i);
            if (i == O_BACK) n = words(g, option_words[i], 240 - wide(option_words[i]) * 0.5f, y0);
            else { n = words(g, option_words[i], 64, y0); n += words(g + n, v, 416 - wide(v), y0); }
            rg_picture(g, n, race_art + 1024, ART_W, ART_H, race_art, i == at ? 0xFFFFFFFFu : 0xFFD0D0D0u);
        }
        art(ART_OPTIONS, 108, 6, 0xFFFFFFFFu);
    }
    for (int i = 0; i < 2; i++) {
        const int l = ART_LINE0 + 2 * page + i;
        art(l, (float)((480 - art_at[l].w) / 2), 229 + 18 * (float)i, 0xFFFFFFFFu);
    }
}
