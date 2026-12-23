/* Sega Rally PSP - the race's picture, see race_gfx.h and docs/PSP_RACE.md */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspdebug.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "race_gfx.h"
#include "race_lamps.h"
#include "lines.h"

#define u32 unsigned int                            /* (the SDK's is a long: the same, but another type to the compiler) */

RgSet rg_set = { 0, 1, 0, 0, 1 };
RgStats rg_stats;

/* ---- memory: the chip's (three pictures, the text layers, then textures) and what a picture is made in (two sets: the chip reads one while the CPU fills the other) ---- */
#define STRIDE 512
#define FB_BYTES (STRIDE * 272 * 2)
#define FB(i) ((unsigned)(i) * FB_BYTES)
#define HUD_STRIDE 384
#define HUD_VRAM (3u * FB_BYTES)
#define TEX_VRAM (HUD_VRAM + HUD_STRIDE * 224u * 2u)
#define VRAM_BYTES 0x200000u
#define MAX_ENT 4096
#define POOL_BYTES (384 << 10)
#define WORDS (20 << 10)

static char __attribute__((aligned(64))) pool[2][POOL_BYTES];
static u32 __attribute__((aligned(64))) words[2][WORDS];
static u32 __attribute__((aligned(64))) lists[2][16 << 10];
static int half;                                    /* the set being filled */
static char *vp, *vline, *vend;                     /* the pool: the next corner, the lines made so far, the end */

typedef struct { u32 v; u16 tex; u8 how, strips; u16 count, day; } Ent;       /* corners; texture; format | mix << 2; strips of `count` corners, one after the other; the palette of the day */
static Ent __attribute__((aligned(64))) ent[MAX_ENT];
static u32 __attribute__((aligned(64))) keys[2][MAX_ENT];
static int nent;
enum { F_TEX, F_TEXCOL, F_COL };                    /* corners: texture + place (16 bytes), texture + colour + place (20), colour + place (16) */
enum { MIX_NONE, MIX_FADE, MIX_LIT, MIX_LITFADE, MIX_GLOW, MIX_POOL };
enum { T_NONE = 0xFFFF, T_GLOW = 0xFFFE, T_POOL = 0xFFFD };

/* ---- the packs: the course and the objects ---- */
typedef struct { u32 image[3], clut[2][2]; u16 u, v; } Tex;          /* the chip's words for the image; the palette at the hour, and as it is by day; the texture's far corner */
typedef struct { float x, y, z, r; } Ball;                          /* a sphere round a part */
static const Course *packs[2];
static Tex *tex;
static u16 *cluts;
static Ball *ball[2];
static int base_tex[2], ntex;
static const CarData *carlist;
static Lamp lamp[16];
static const Sky *sky;
static u16 __attribute__((aligned(64))) sky_clut[256];
static u32 sky_back;
static const Hud *hud;
static const HudEnd *hud_end;
static u8 part_age[128];
#define GROWN 14                                    /* passes a part takes to come out of the distance */
static int opened, vec;                             /* vec: the vector unit's routines are good */

/* ---- the hour ---- */
typedef struct { u8 gain[3], lift[3], sky[4][3]; } Tone;            /* gains of 64; added, of 31; the sky from its darkest colour to its lightest */
static const Tone tones[5] = {
    { { 64, 64, 64 }, { 0, 0, 0 }, { { 0 } } },
    { { 62, 55, 62 }, { 2, 1, 2 }, { { 11, 12, 20 }, { 20, 16, 21 }, { 29, 22, 20 }, { 31, 28, 25 } } },    /* dawn: mauve to rose */
    { { 68, 50, 38 }, { 2, 0, 0 }, { { 12, 6, 12 }, { 25, 11, 8 }, { 31, 19, 7 }, { 31, 27, 16 } } },       /* sunset: purple to orange */
    { { 24, 29, 44 }, { 0, 0, 1 }, { { 0, 1, 4 }, { 2, 3, 8 }, { 5, 7, 13 }, { 11, 13, 19 } } },            /* night */
    { { 17, 21, 33 }, { 0, 0, 0 }, { { 0, 1, 3 }, { 1, 2, 7 }, { 4, 6, 11 }, { 9, 11, 16 } } },             /* night with the player's lamps lit: darker around them */
};
static int tone_is = -1;
static u32 land[3][32];                             /* a channel of a flat colour at the hour, in its place in ABGR */
static float hour[3];

static int tone_now(void) { return rg_set.time == 3 && rg_set.lamps ? 4 : rg_set.time & 3; }
static unsigned tone_ch(const Tone *t, int k, unsigned v) { v = (v * t->gain[k] >> 6) + t->lift[k]; return v > 31 ? 31 : v; }
static u16 tone_land(const Tone *t, unsigned w)
{
    return (u16)((w & 0x8000u) | tone_ch(t, 0, w & 31) | tone_ch(t, 1, w >> 5 & 31) << 5 | tone_ch(t, 2, w >> 10 & 31) << 10);
}
static u16 tone_sky(const Tone *t, unsigned w)
{
    int l = (int)((w & 31) * 5 + (w >> 5 & 31) * 3) - 40, i, f;     /* brightness with the blue left out: a clear sky is dark in red and green, a cloud light in all */
    unsigned o = w & 0x8000u;
    l = l < 0 ? 0 : l > 191 ? 191 : l;
    i = l >> 6; f = l & 63;
    for (int k = 0; k < 3; k++) o |= (unsigned)((t->sky[i][k] * (64 - f) + t->sky[i + 1][k] * f + 32) >> 6) << (5 * k);
    return (u16)o;
}
static u32 abgr(unsigned c)
{
    unsigned r = (c & 31) << 3, g = (c >> 5 & 31) << 3, b = (c >> 10 & 31) << 3;
    r |= r >> 5; g |= g >> 5; b |= b >> 5;
    return 0xFF000000u | b << 16 | g << 8 | r;
}
static void set_tone(void)
{
    const int n = tone_now();
    const Tone *t = &tones[n];
    if (n == tone_is) return;
    rg_finish();                                    /* (the chip reads the palettes) */
    tone_is = n;
    for (unsigned i = 0; i < 32; i++)
        for (int k = 0; k < 3; k++) { unsigned v = tone_ch(t, k, i) << 3; land[k][i] = (v | v >> 5) << (8 * k); }
    for (int k = 0; k < 3; k++) hour[k] = (float)t->gain[k] / 64.0f;
    for (int p = 0; p < 2; p++)
        for (unsigned i = 0; packs[p] && i < packs[p]->ntex; i++) {
            const u16 *s = (const u16 *)(packs[p]->file + packs[p]->tex[i].co);
            u16 *d = cluts + 16 * (base_tex[p] + (int)i);
            for (int k = 0; k < 16; k++) d[k] = n ? tone_land(t, s[k]) : s[k];
        }
    sceKernelDcacheWritebackRange(cluts, (unsigned)ntex * 32u);
    if (sky && sky->file) {
        const u16 *s = (const u16 *)(sky->file + sky->clut_off);
        for (int k = 0; k < 256; k++) sky_clut[k] = n ? tone_sky(t, s[k]) : s[k];
        sky_back = abgr(n ? tone_sky(t, sky->back) : sky->back);
        sceKernelDcacheWritebackRange(sky_clut, sizeof sky_clut);
    }
}

/* ---- opening ---- */
static u32 vram_at;
static u32 log2u(u32 v) { u32 n = 0; while ((1u << n) < v) n++; return n; }

/* The textures go into the chip's own memory as far as they fit (it reads the PSP's much slower), each image once however many polygons colour it differently. */
static void load_textures(int p)
{
    enum { SEEN = 4096 };
    typedef struct { u32 po, at; } Place;
    const Course *c = packs[p];
    Place *seen = (Place *)calloc(SEEN, sizeof(Place));
    for (unsigned i = 0; i < c->ntex; i++) {
        const RcpTex *t = &c->tex[i];
        Tex *o = &tex[base_tex[p] + (int)i];
        const u32 bytes = (u32)t->tw * t->th / 2;
        u32 at = (u32)(c->file + t->po), h = (t->po >> 4) * 2654435761u >> 20, tries = 0;
        while (seen && seen[h].at && seen[h].po != t->po && tries < SEEN) h = (h + 1) & (SEEN - 1), tries++;
        if (seen && seen[h].at && seen[h].po == t->po) at = seen[h].at;
        else {
            const u32 room = (bytes + 63) & ~63u;
            if (vram_at + room <= VRAM_BYTES) {
                memcpy((void *)(0x44000000u + vram_at), c->file + t->po, bytes);
                at = 0x04000000u + vram_at;
                vram_at += room;
            }
            if (seen && tries < SEEN) seen[h].po = t->po, seen[h].at = at;
        }
        o->image[0] = 0xA0000000u | (at & 0xFFFFFFu);
        o->image[1] = 0xA8000000u | (at >> 8 & 0x0F0000u) | t->tw;
        o->image[2] = 0xB8000000u | log2u(t->th) << 8 | log2u(t->tw);
        for (int k = 0; k < 2; k++) {
            const u32 a = k ? (u32)(c->file + t->co) : (u32)(cluts + 16 * (base_tex[p] + (int)i));
            o->clut[k][0] = 0xB0000000u | (a & 0xFFFFFFu);
            o->clut[k][1] = 0xB1000000u | (a >> 8 & 0x0F0000u);
        }
        o->u = (u16)(t->tw ? (u32)t->w * 32768u / t->tw : 0);
        o->v = (u16)(t->th ? (u32)t->h * 32768u / t->th : 0);
    }
    free(seen);
}

static void part_box(const Course *c, int part, float lo[3], float hi[3])
{
    const RcpPart *q = &c->part[part];
    const float *v = c->vert + 3 * q->first_vert;
    for (int k = 0; k < 3; k++) lo[k] = 1e9f, hi[k] = -1e9f;
    for (int i = 0; i < q->nverts; i++, v += 3)
        for (int k = 0; k < 3; k++) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
}

/* Where a car's lamps are, from its models: the brake lights are a part of their own, the rest is the body's size. */
static void find_lamps(void)
{
    const Course *c = packs[1];
    for (int t = 0; t < 16; t++) {
        Lamp *l = &lamp[t];
        *l = (Lamp){ 2.0f, -2.0f, -0.3f, 0.6f, 0.35f, 0.6f, 0.45f, 1.0f };
        if (!carlist || !c || t >= carlist->ntypes) continue;
        const CarDesc *d = &carlist->desc[t * 4];
        float lo[3], hi[3], g = 1e9f;
        if (d->body < 0 || (unsigned)d->body >= c->nparts || !c->part[d->body].nverts) continue;
        part_box(c, d->body, lo, hi);
        l->dir = d->wheel[0][2] >= d->wheel[2][2] ? 1.0f : -1.0f;
        l->nose = l->dir > 0 ? hi[2] : -lo[2];
        l->tail = l->dir > 0 ? lo[2] : -hi[2];
        l->headx = l->tailx = 0.36f * (hi[0] - lo[0]);
        l->taily = lo[1] + 0.55f * (hi[1] - lo[1]);
        for (int i = 0; i < 4; i++)
            if (d->tyre[i] >= 0 && (unsigned)d->tyre[i] < c->nparts && c->part[d->tyre[i]].nverts) {
                float a[3], b[3];
                part_box(c, d->tyre[i], a, b);
                if (d->wheel[i][1] + a[1] < g) g = d->wheel[i][1] + a[1];
            }
        l->ground = g < 1e8f ? g : lo[1] - 0.2f;
        if (d->br_on >= 0 && (unsigned)d->br_on < c->nparts && c->part[d->br_on].nverts) {
            const RcpPart *q = &c->part[d->br_on];
            const float *v = c->vert + 3 * q->first_vert;
            float x = 0, y = 0;
            for (int i = 0; i < q->nverts; i++) x += fabsf(v[3 * i]), y += v[3 * i + 1];
            l->tailx = x / (float)q->nverts; l->taily = y / (float)q->nverts;
        }
        l->heady = l->taily - 0.1f;
        l->taily -= l->ground; l->heady -= l->ground;          /* heights above the ground from here on */
    }
}

/* the same as race_vfpu.S's rv_points, in C */
void points_c(const float *in, float *out, int fours, const float *k)
{
    for (int n = 4 * fours; n > 0; n--, in += 3, out += 4) {
        const float x = in[0], y = in[1], z = in[2];
        const float X = k[0] * x + k[1] * y + k[2] * z + k[3], Y = k[4] * x + k[5] * y + k[6] * z + k[7], Z = k[8] * x + k[9] * y + k[10] * z + k[11];
        const float a = Z * k[12], b = Z * k[13], d = Z * k[15];
        int i = (int)d, w;
        if ((float)i > d) i--;
        w = i * 32 + (X > a) + (X < -a) * 2 + (Y > b) * 4 + (Y < -b) * 8 + (Z < k[14]) * 16;
        out[0] = X; out[1] = Y; out[2] = Z;
        memcpy(out + 3, &w, 4);
    }
}
#ifdef __PSP__
void rv_points(const float *in, float *out, int fours, const float *k);
void rv_glow(const float *in, unsigned *out, int fours, const float *k);
static int vector_trial(void)                       /* whether the vector unit gives what the C gives */
{
    static float in[48 + 4], a[64] __attribute__((aligned(16))), b[64] __attribute__((aligned(16)));
    static float k[24] __attribute__((aligned(16))) = { 1.06f, 0.1f, 0.2f, 3, 0.1f, 1, 0.1f, -2, -0.2f, 0.1f, 1, 5, 0.88f, 0.5f, 0.5f, 32, 1, 2, 4, 8, 16, 0, 0, 0 };
    static unsigned c[32] __attribute__((aligned(16))), d[32] __attribute__((aligned(16)));
    static Glow g;
    const Lamp l = { 2.1f, -1.9f, -0.3f, 0.6f, 0.5f, 0.6f, 0.6f, 1 };
    const float h[3] = { 0.27f, 0.33f, 0.52f };
    unsigned s = 4711;
    for (int i = 0; i < 48; i++) { s = s * 1103515245u + 12345u; in[i] = (float)(int)(s >> 12 & 1023) * 0.1f - 51.2f; }
    rv_points(in, a, 4, k);
    points_c(in, b, 4, k);
    for (int i = 0; i < 16; i++) {
        int p, q;
        for (int j = 0; j < 3; j++) if (fabsf(a[4 * i + j] - b[4 * i + j]) > 0.01f) return 0;
        memcpy(&p, a + 4 * i + 3, 4); memcpy(&q, b + 4 * i + 3, 4);
        if ((p & 31) != (q & 31) || (p >> 5) - (q >> 5) > 1 || (p >> 5) - (q >> 5) < -1) return 0;
    }
    glow_set(&g, k, &l, 1, 0.8f, h);
    for (int i = 0; i < 16; i++) b[4 * i] *= 0.3f, b[4 * i + 1] = b[4 * i + 1] * 0.03f - 2;
    rv_glow(b, c, 4, g.k);
    lamps_c(b, d, 4, g.k);
    for (int i = 0; i < 32; i++) {
        if (i & 4) { if ((c[i] ^ d[i]) & ~LAMP_SOME) return 0; continue; }
        for (int j = 0; j < 24; j += 8) { int e = (int)(c[i] >> j & 255) - (int)(d[i] >> j & 255); if (e > 3 || e < -3) return 0; }
    }
    return 1;
}
#else
#define rv_points points_c
#define rv_glow lamps_c
static int vector_trial(void) { return 0; }
#endif
static void points(const float *in, float *out, int fours, const float *k) { if (vec) rv_points(in, out, fours, k); else points_c(in, out, fours, k); }
static void glow(const float *in, unsigned *out, int fours, const float *k) { if (vec) rv_glow(in, out, fours, k); else lamps_c(in, out, fours, k); }

/* ---- the display ---- */
static int fb, handed;                /* the buffer painted last; a picture is on its way */
static unsigned due;                                /* the field (vcount) it should be seen at */
static volatile unsigned ge_done;                   /* when the chip was last finished */
static unsigned ge_from, waited_us, work_from, late_now;
static char text[8][64];
static int ntext;
static void ge_finished(int id) { (void)id; ge_done = sceKernelGetSystemTimeLow(); }
static unsigned now_us(void) { return sceKernelGetSystemTimeLow(); }

static void show(void)                              /* the picture on its way: wait until it is painted and due, then let it be seen from the next field on */
{
    unsigned t = now_us();
    if (!handed) return;
    sceGeDrawSync(0);
    rg_stats.wait_ms = (float)(now_us() - t) * 0.001f;
    rg_stats.ge_ms = (float)(ge_done - ge_from) * 0.001f;
    if (ntext) {
        pspDebugScreenSetBase((void *)(0x44000000u + FB(fb)));
        for (int i = 0; i < ntext; i++) { pspDebugScreenSetXY(0, i); pspDebugScreenPuts(text[i]); }
    }
    t = now_us();
    int early = 0;
    while ((int)((unsigned)sceDisplayGetVcount() - (due - 1)) < 0) { early = 1; sceDisplayWaitVblankStart(); }
    waited_us += now_us() - t;
    if (!early && (int)((unsigned)sceDisplayGetVcount() - (due - 1)) > 0) { late_now++; rg_stats.late++; due = (unsigned)sceDisplayGetVcount() + 1; }
    sceDisplaySetFrameBuf((void *)(0x04000000u + FB(fb)), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
    handed = 0;
    rg_stats.pictures++;
}
void rg_finish(void)
{
    if (!opened) return;
    show();
    sceGeDrawSync(0);
}

void rg_text(const char *line, int row)
{
    if (row < 0 || row >= 8) return;
    snprintf(text[row], sizeof text[row], "%s", line);
}
void rg_text_rows(int n) { ntext = n > 8 ? 8 : n; }

/* ---- passes ---- */
static RgPass passes[2];
static int cur, have_last;
static float back[12];                              /* from this pass's camera to the last one's: where what stands still was */

RgPass *rg_pass(void)
{
    cur ^= 1;
    RgPass *p = &passes[cur];
    p->n = p->nworld = p->ncars = 0;
    memset(p->key, 0, sizeof p->key);
    p->cut = 0; p->pers = 224; p->have_view = p->have_sky = 0; p->fade = 0;
    return p;
}

static void mul34(float *o, const float *a, const float *b)         /* a after b */
{
    for (int r = 0; r < 3; r++) {
        const float *w = a + 4 * r;
        for (int c = 0; c < 4; c++) o[4 * r + c] = w[0] * b[c] + w[1] * b[4 + c] + w[2] * b[8 + c] + (c == 3 ? w[3] : 0.0f);
    }
}
static void inverse34(float *o, const float *m)                     /* of a turn with rows of any length, and a move */
{
    for (int r = 0; r < 3; r++) {
        const float *w = m + 4 * r, s = 1.0f / (w[0] * w[0] + w[1] * w[1] + w[2] * w[2] + 1e-12f);
        for (int i = 0; i < 3; i++) o[4 * i + r] = w[i] * s;
    }
    for (int i = 0; i < 3; i++) o[4 * i + 3] = -(o[4 * i] * m[3] + o[4 * i + 1] * m[7] + o[4 * i + 2] * m[11]);
}

/* Finds each model of this pass in the last one: a car's by its number, others of the same kind by their place, had they stood still or moved with the camera.  One that is new was there already,
 * standing still; if it comes into sight far away it grows out of the distance. */
void rg_pass_done(void)
{
    RgPass *p = &passes[cur], *q = &passes[cur ^ 1];
    static short head[256], next[RG_ITEMS + 8], known[1024];
    float inv[12];
    int still = have_last && !p->cut && p->have_view && q->have_view;
    if (still) {
        inverse34(inv, p->view);
        mul34(back, q->view, inv);
        const float turn = back[0] + back[5] + back[10], move = back[3] * back[3] + back[7] * back[7] + back[11] * back[11];
        if (turn < 2.5f || move > 64.0f) still = 0;                 /* the camera jumped */
    }
    p->cut = !still;
    have_last = 1;
    memset(head, -1, sizeof head);
    memset(known, -1, sizeof known);
    if (still) for (int i = q->n - 1; i >= 0; i--) {
        if (q->key[i]) { known[q->key[i] & 1023] = (short)i; continue; }
        const int h = (q->item[i].part * 7 + (q->item[i].c == packs[0] ? 0 : 1)) & 255;
        next[i] = head[h]; head[h] = (short)i;
    }
    u8 seen[128];
    memset(seen, 0, sizeof seen);
    for (int i = 0; i < p->n; i++) {
        const SceneItem *a = &p->item[i];
        const int h = (a->part * 7 + (a->c == packs[0] ? 0 : 1)) & 255;
        const float *m = a->m;
        const float x = back[0] * m[3] + back[1] * m[7] + back[2] * m[11] + back[3], y = back[4] * m[3] + back[5] * m[7] + back[6] * m[11] + back[7],
                    z = back[8] * m[3] + back[9] * m[7] + back[10] * m[11] + back[11];
        float best = 9.0f;                                          /* (3 m a pass: faster than any car, seen from another) */
        int k = -1;
        if (p->key[i]) {
            k = known[p->key[i] & 1023];
            if (k >= 0 && (p->key[i] & 31) != 1 && (q->item[k].part != a->part || q->item[k].c != a->c)) k = -1;     /* (the body, the first, may have changed to a simpler one) */
        } else if (still) for (int j = head[h]; j >= 0; j = next[j]) {
            const SceneItem *b = &q->item[j];
            if (b->part != a->part || b->c != a->c || (j >= q->nworld) != (i >= p->nworld)) continue;
            const float dx = b->m[3] - x, dy = b->m[7] - y, dz = b->m[11] - z, ex = b->m[3] - m[3], ey = b->m[7] - m[7], ez = b->m[11] - m[11];
            float d = dx * dx + dy * dy + dz * dz, e = 0.01f + ex * ex + ey * ey + ez * ez;           /* (standing still is the likelier of two as good) */
            if (e < d) d = e;
            if (d < best || i >= p->nworld) { best = d; k = j; if (d < 1e-3f) break; }
        }
        p->from[i] = (short)(k < 0 && p->key[i] && still ? -2 : k);
        if (k < 0 && p->key[i]) k = known[((p->key[i] - 1) & ~31) + 1];                                /* one of a car's that is new is as old as its body */
        if (a->c == packs[0]) {
            const int n = a->part & 127;
            const Ball *b = &ball[0][n];
            const float far = m[8] * b->x + m[9] * b->y + m[10] * b->z + m[11] - b->r;
            seen[n] = 1;
            if (!still || far < 50.0f) part_age[n] = GROWN;
            else if (part_age[n] < GROWN) part_age[n]++;
            p->age[i] = part_age[n];
        } else p->age[i] = k >= 0 ? (q->age[k] < GROWN ? (u8)(q->age[k] + 1) : GROWN) : (!still || m[11] < 60.0f) ? GROWN : 1;
    }
    for (int n = 0; n < 128; n++) if (!seen[n]) part_age[n] = 0;
}

/* ---- the scene ---- */
static float view_hw = 176.0f, focal = 224.0f;      /* half the view's width, in dots of the original's; its perspective */
#define VIEW_WIDE (240.0f * 224.0f / 272.0f)        /* square dots across the whole screen */
static Glow own_glow;
static int own_lit;                                 /* the player's lamps (or brakes) light something in this picture */
static int polys_in, draws;
static int by_day;                                  /* the models now are not part of the world: they keep their colours at any hour */

static inline char *room(int bytes)                 /* corners to be written now */
{
    char *p = vp;
    if (p + bytes > vend) return NULL;
    vp = p + bytes;
    if (vline < p) vline = (char *)(((u32)p + 63) & ~63u);
    for (; vline < vp; vline += 64) LINE_NEW(vline);
    return p;
}
static inline void enter(const void *v, int key, unsigned t, int how, int strips, int count)
{
    Ent *e = &ent[nent];
    if (!(nent & 15)) { /* (sixteen entries are three lines) */
        LINE_NEW((char *)e); LINE_NEW((char *)e + 64); LINE_NEW((char *)e + 128);
    }
    key = key < 0 ? 0 : key > 8191 ? 8191 : key;
    e->v = (u32)v; e->tex = (u16)t; e->how = (u8)how; e->strips = (u8)strips; e->count = (u16)count; e->day = (u16)(by_day || (how >> 2) == MIX_LIT || (how >> 2) == MIX_LITFADE);
    keys[0][nent] = (u32)key << 16 | (u32)nent;
    nent++;
}

typedef struct { u16 u, v; float x, y, z; } CTex;
typedef struct { u16 u, v; u32 c; float x, y, z; } CTexCol;
typedef struct { u32 c; float x, y, z; } CCol;

static inline u32 land_colour(unsigned c) { return 0xFF000000u | land[0][c & 31] | land[1][c >> 5 & 31] | land[2][c >> 10 & 31]; }
static inline u32 times(u32 a, u32 light)           /* a flat colour in the light (half its strength a channel, as the chip's textures take it) */
{
    u32 o = a & 0xFF000000u;
    for (int k = 0; k < 24; k += 8) { u32 v = (a >> k & 255) * (light >> k & 255) >> 7; o |= (v > 255 ? 255 : v) << k; }
    return o;
}

static inline float maxf(float a, float b) { return a > b ? a : b; }

/* A polygon that reaches behind the camera or far out of the picture.  The chip leaves out a whole triangle when one of its corners is more than 2048 dots from the middle, so these are cut
 * here: at the near distance and at OUT times the distance to every side (well out of sight, and well within the 2048). */
#define OUT 6.4f
typedef struct { float x, y, z, u, v, c[4]; } Cut;
static int cut_side(const Cut *in, int n, Cut *out, int side, float near)
{
    float d[10];
    int m = 0, all = 1;
    for (int i = 0; i < n; i++) {
        const Cut *a = &in[i];
        d[i] = side == 0 ? a->z - near : OUT * a->z + (side == 1 ? a->x : side == 2 ? -a->x : side == 3 ? a->y : -a->y);
        all &= d[i] >= 0.0f;
    }
    if (all) return 0;                              /* nothing to do: the corners stay where they are */
    for (int i = 0; i < n; i++) {
        const int j = i + 1 == n ? 0 : i + 1;
        if (d[i] >= 0.0f) out[m++] = in[i];
        if ((d[i] >= 0.0f) != (d[j] >= 0.0f)) {
            const int a = d[i] >= 0.0f ? i : j, b = i + j - a;      /* always from the inside out: two polygons that share the edge get the very same corner, and no gap between them */
            const float t = d[a] / (d[a] - d[b]), *f = (const float *)&in[a], *g = (const float *)&in[b];
            float *o = (float *)&out[m++];
            for (int k = 0; k < 9; k++) o[k] = f[k] + (g[k] - f[k]) * t;
        }
    }
    return m ? m : -1;
}
static void cut_quad(const Cut *q, int textured, unsigned ti, int mix, int key, float near)
{
    const float kx = view_hw / focal, ky = 112.0f / focal;
    int all = 31, bad = 0;
    for (int i = 0; i < 4; i++) {
        const float x = q[i].x, y = q[i].y, z = q[i].z, ax = fabsf(x), ay = fabsf(y);
        all &= (x > kx * z) | (x < -kx * z) << 1 | (y > ky * z) << 2 | (y < -ky * z) << 3 | (z < near) << 4;
        bad |= z < near || ax > OUT * z || ay > OUT * z;
    }
    if (all) return;                                /* beyond one side */
    static const u8 whole[4] = { 1, 0, 2, 3 }, tri[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
    for (int k = 0; k < (bad ? 2 : 1); k++) {
        Cut b[2][10];
        int n = bad ? 3 : 4, w = 0;
        for (int i = 0; i < n; i++) b[0][i] = q[bad ? tri[k][i] : whole[i]];
        if (bad) {
            for (int side = 0; side < 5 && n > 0; side++) {
                const int m = cut_side(b[w], n, b[w ^ 1], side, near);
                if (m) { n = m; w ^= 1; }
            }
            if (n < 3) continue;
        }
        char *o = room(n * (textured ? 20 : 16));
        if (!o || nent >= MAX_ENT) return;
        enter(o, key, textured ? ti : T_NONE, (textured ? F_TEXCOL : F_COL) | mix << 2, 1, n);
        for (int i = 0; i < n; i++) {               /* round the edge -> a strip: 0, 1, last, 2, last - 1 ... */
            const Cut *a = &b[w][!bad ? i : i == 0 ? 0 : i & 1 ? (i + 1) >> 1 : n - (i >> 1)];
            const u32 c = (u32)a->c[0] | (u32)a->c[1] << 8 | (u32)a->c[2] << 16 | (u32)a->c[3] << 24;
            if (textured) { CTexCol *d = (CTexCol *)o + i; d->u = (u16)a->u; d->v = (u16)a->v; d->c = c; d->x = a->x; d->y = a->y; d->z = a->z; }
            else { CCol *d = (CCol *)o + i; d->c = c; d->x = a->x; d->y = a->y; d->z = a->z; }
        }
    }
}
static inline void cut_corner(Cut *o, const float *p, float u, float v, u32 c)
{
    o->x = p[0]; o->y = p[1]; o->z = p[2]; o->u = u; o->v = v;
    o->c[0] = (float)(c & 255); o->c[1] = (float)(c >> 8 & 255); o->c[2] = (float)(c >> 16 & 255); o->c[3] = (float)(c >> 24);
}

/* The original's chip draws a polygon as thick lines, which close the seams of the land; exact polygons leave single dots of the sky open where an edge meets the corner of a neighbour.
 * So a near polygon grows by well under a dot to every side: each corner goes outwards along both of its edges, as far as moves it 0.6 dots on the screen (at most a 40th of the edge). */
static void grow(const float *const q[4], float *o)
{
    const float px = 0.6f * view_hw / (240.0f * focal);
    for (int i = 0; i < 4; i++, o += 4) {
        const float *a = q[i];
        const float z = a[2] > 1.25f ? a[2] : 1.25f, want = px * z * z;
        o[0] = a[0]; o[1] = a[1]; o[2] = a[2];
        for (int k = 1; k < 4; k += 2) {
            const float *b = q[(i + k) & 3];
            const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2], v = maxf(fabsf(dx * z - a[0] * dz), fabsf(dy * z - a[1] * dz));
            const float e = want > 0.025f * v ? 0.025f : want / v;
            o[0] += dx * e; o[1] += dy * e; o[2] += dz * e;
        }
    }
}

/* a polygon as nx x ny smaller ones: its corners p0 .. p3 round it.  Near the lamps its light changes across it.  With `near` (not 0) each of them is cut as above */
static void grid(const float *p0, const float *p1, const float *p2, const float *p3, const Tex *t, int ti, unsigned flags, u32 flat, u32 alpha[4], int lit, int nx, int ny, int key, int mesh, float near)
{
    static float at[64 * 4 + 16] __attribute__((aligned(16)));
    static u32 light[2 * 64 + 8] __attribute__((aligned(16)));
    static const float inv[8] = { 0, 1, 1 / 2.0f, 1 / 3.0f, 1 / 4.0f, 1 / 5.0f, 1 / 6.0f, 1 / 7.0f };
    const float sx = inv[nx], sy = inv[ny];
    const int w = nx + 1, n = w * (ny + 1);
    const int same = alpha[0] == 255 && alpha[1] == 255 && alpha[2] == 255 && alpha[3] == 255 && !mesh;
    float *o = at;
    u32 any = 0;
    for (int j = 0; j <= ny; j++) {
        const float s = (float)j * sy;
        const float ax = p0[0] + (p3[0] - p0[0]) * s, ay = p0[1] + (p3[1] - p0[1]) * s, az = p0[2] + (p3[2] - p0[2]) * s;
        const float dx = (p1[0] + (p2[0] - p1[0]) * s - ax) * sx, dy = (p1[1] + (p2[1] - p1[1]) * s - ay) * sx, dz = (p1[2] + (p2[2] - p1[2]) * s - az) * sx;
        for (int i = 0; i <= nx; i++, o += 4) o[0] = ax + dx * (float)i, o[1] = ay + dy * (float)i, o[2] = az + dz * (float)i;
    }
    if (lit) {
        glow(at, light, (n + 3) >> 2, own_glow.k);
        for (int i = 0; i < n; i++) any |= light[(i & ~3) * 2 + (i & 3)] ^ own_glow.dark;
        if (!any) lit = 0;                          /* nothing of it falls here after all */
    }
    int u0 = 0, u1 = t ? t->u : 0, v0 = 0, v1 = t ? t->v : 0;
    if (flags & 0x1000) { u0 = u1; u1 = 0; }
    if (flags & 0x2000) { v0 = v1; v1 = 0; }
    const int mix = lit ? (same ? MIX_LIT : MIX_LITFADE) : same ? MIX_NONE : MIX_FADE;
    if (near > 0.0f) {
        Cut q[4];
        static const u8 di[4] = { 0, 1, 1, 0 }, dj[4] = { 0, 0, 1, 1 };
        for (int j = 0; j < ny; j++)
            for (int i = 0; i < nx; i++) {
                for (int e = 0; e < 4; e++) {
                    const int a = i + di[e], b = j + dj[e], k = b * w + a;
                    const float r = (float)a * sx, z = (float)b * sy;
                    const float l = (float)alpha[0] + ((float)alpha[3] - (float)alpha[0]) * z, m = (float)alpha[1] + ((float)alpha[2] - (float)alpha[1]) * z;
                    const u32 col = lit ? light[(k & ~3) * 2 + (k & 3)] : 0xFFFFFFu, op = same ? 255u : (u32)(l + (m - l) * r) >> (mesh ? 1 : 0);
                    cut_corner(&q[e], at + 4 * k, (float)u0 + (float)(u1 - u0) * r, (float)v0 + (float)(v1 - v0) * z, ((t ? col : lit ? times(flat, col) : flat) & 0xFFFFFFu) | op << 24);
                }
                cut_quad(q, t != NULL, (unsigned)ti, mix, key, near);
            }
        return;
    }
    const int bytes = t ? 20 : 16;
    char *c = room(2 * w * ny * bytes);
    if (!c) return;
    enter(c, key, t ? (unsigned)ti : T_NONE, (t ? F_TEXCOL : F_COL) | mix << 2, ny, 2 * w);
    const float fu = (float)(u1 - u0) * sx, fv = (float)(v1 - v0) * sy;
    for (int j = 0; j < ny; j++)
        for (int i = 0; i <= nx; i++)
            for (int e = 1; e >= 0; e--) {
                const int k = (j + e) * w + i;
                const float *q = at + 4 * k;
                u32 col = lit ? light[(k & ~3) * 2 + (k & 3)] : 0xFFFFFFu, a = 255;
                if (!same) {
                    const float s = (float)(j + e) * sy, r = (float)i * sx;
                    const float l = (float)alpha[0] + ((float)alpha[3] - (float)alpha[0]) * s, m = (float)alpha[1] + ((float)alpha[2] - (float)alpha[1]) * s;
                    a = (u32)(l + (m - l) * r);
                    if (mesh) a >>= 1;
                }
                if (t) {
                    CTexCol *d = (CTexCol *)c;
                    d->u = (u16)(u0 + (int)(fu * (float)i)); d->v = (u16)(v0 + (int)(fv * (float)(j + e)));
                    d->c = col | a << 24; d->x = q[0]; d->y = q[1]; d->z = q[2];
                } else {
                    CCol *d = (CCol *)c;
                    d->c = ((lit ? times(flat, col) : flat) & 0xFFFFFFu) | a << 24; d->x = q[0]; d->y = q[1]; d->z = q[2];
                }
                c += bytes;
            }
}

static float span(const float *a, const float *b) { return maxf(fabsf(a[0] - b[0]), maxf(fabsf(a[1] - b[1]), fabsf(a[2] - b[2]))); }

/* a model at matrix m */
static void model(const SceneItem *it, const float *m, int grown, int world)
{
    static float vv[4 * 1028] __attribute__((aligned(16)));
    static u32 vl[2 * 1028] __attribute__((aligned(16)));
    static float k[24] __attribute__((aligned(16)));
    const Course *c = it->c;
    const int pack = c == packs[0] ? 0 : 1;
    if ((c != packs[0] && c != packs[1]) || (unsigned)it->part >= c->nparts) return;
    const RcpPart *pt = &c->part[it->part];
    const Ball *b = &ball[pack][it->part];
    const float near = c->kind ? 0.5f : 1.25f, kx = view_hw / focal, ky = 112.0f / focal;
    if (!pt->npolys || pt->nverts > 1024) return;
    const float sz = m[8] * m[8] + m[9] * m[9] + m[10] * m[10], z = m[8] * b->x + m[9] * b->y + m[10] * b->z + m[11], r = b->r * (sz > 0.98f && sz < 1.02f ? 1.07f : 1.07f * sqrtf(sz));
    if (z + r < near || z - r > 256.0f) return;
    const float x = m[0] * b->x + m[1] * b->y + m[2] * b->z + m[3], y = m[4] * b->x + m[5] * b->y + m[6] * b->z + m[7];
    if (fabsf(x) - kx * z > r * (1.0f + kx * 0.6f) || fabsf(y) - ky * z > r * (1.0f + ky * 0.6f)) return;       /* (a little more than the exact root) */
    memcpy(k, m, 48);
    k[12] = kx; k[13] = ky; k[14] = near; k[15] = 32; k[16] = 1; k[17] = 2; k[18] = 4; k[19] = 8; k[20] = 16;
    points(c->vert + 3 * pt->first_vert, vv, (pt->nverts + 3) >> 2, k);

    /* the lamps: does the light reach it? */
    int lit = 0;
    if (own_lit && world) {
        const float *g = own_glow.k;
        const float lx = g[48] * x + g[49] * y + g[50] * z + g[51], ly = g[52] * x + g[53] * y + g[54] * z + g[55], lz = g[56] * x + g[57] * y + g[58] * z + g[59];
        lit = ly - r < 12.0f && ((g[32] > 0 && lz + r > -0.4f && lz - r < LAMP_REACH && fabsf(lx) - r * 1.1f < 2.6f + 0.42f * (lz > 0 ? lz : 0)) ||
                                 (g[33] > 0.04f && lz - r < g[20] + 0.3f && lz + r > g[20] - 8.0f && fabsf(lx) - r < 3.6f));
        if (lit) glow(vv, (unsigned *)vl, (pt->nverts + 3) >> 2, g);
    }
    const u32 age = grown >= GROWN ? 255u : (u32)grown * 255u / GROWN;
    const int fade_from = 6400;                     /* 200 m: from there to 255 m, where the painter's order ends, polygons fade away */
    const RcpPoly *p = c->poly + pt->first_poly, *end = p + pt->npolys;
    const int whole = c->kind && !it->clip;         /* a polygon of an object that reaches behind the camera is left out, one of the course is cut */
    for (; p != end; p++) {
        if (((u32)p & 63) < 24) LINE_SOON((const char *)p + 64);
        const float *a0 = vv + 4 * p->kv[0], *a1 = vv + 4 * p->kv[1], *a2 = vv + 4 * p->kv[2], *a3 = vv + 4 * p->kv[3];
        const int w0 = ((const int *)a0)[3], w1 = ((const int *)a1)[3], w2 = ((const int *)a2)[3], w3 = ((const int *)a3)[3];
        const int some = w0 | w1 | w2 | w3;
        if (w0 & w1 & w2 & w3 & 31) continue;       /* all of it beyond one side */
        if (whole && some & 16) continue;
        int lo = w0, hi = w0, key;
        if (w1 < lo) lo = w1;
        if (w1 > hi) hi = w1;
        if (w2 < lo) lo = w2;
        if (w2 > hi) hi = w2;
        if (w3 < lo) lo = w3;
        if (w3 > hi) hi = w3;
        lo >>= 5; hi >>= 5;
        switch (p->flags >> 1 & 3) {                /* the original's depth of a polygon: the mean, the nearest, the farthest corner, or 4 m behind it */
        case 0: key = ((w0 >> 5) + (w1 >> 5) + (w2 >> 5) + (w3 >> 5)) >> 2; break;
        case 1: key = lo; break;
        case 2: key = hi; break;
        default: key = hi + 128; break;
        }
        if (key > 8160) continue;
        if (p->flags & 0x10 && !(some & 16)) {      /* one-sided, seen from behind (the sign of the projected area without its divisions) */
            const float det = a0[2] * (a1[0] * a2[1] - a1[1] * a2[0]) - a0[0] * (a1[2] * a2[1] - a1[1] * a2[2]) + a0[1] * (a1[2] * a2[0] - a1[0] * a2[2]);
            if (det <= 0.0f) continue;
        }
        if (nent >= MAX_ENT - 16) return;
        polys_in++;
        const float *q[4] = { vv + 4 * p->cv[0], vv + 4 * p->cv[1], vv + 4 * p->cv[2], vv + 4 * p->cv[3] };
        float grew[16];
        const int textured = p->tex != 0xFFFF, ti = base_tex[pack] + p->tex, mesh = (p->flags >> 5 & 15) == 8;
        const Tex *t = textured ? &tex[ti] : NULL;
        u32 alpha[4] = { 255, 255, 255, 255 };
        int solid = !mesh;
        if (age < 255 || hi > fade_from) {
            for (int i = 0; i < 4; i++) {
                const int zi = ((const int *)q[i])[3] >> 5, d = 8160 - zi;
                alpha[i] = zi <= fade_from ? age : d <= 0 ? 0 : (u32)d * 37u * age >> 16;
            }
            solid = 0;
        }
        int shone = 0;
        if (lit) {
            const u32 at0 = vl[(p->cv[0] & ~3) * 2 + 4 + (p->cv[0] & 3)], at1 = vl[(p->cv[1] & ~3) * 2 + 4 + (p->cv[1] & 3)], at2 = vl[(p->cv[2] & ~3) * 2 + 4 + (p->cv[2] & 3)],
                      at3 = vl[(p->cv[3] & ~3) * 2 + 4 + (p->cv[3] & 3)], all = at0 & at1 & at2 & at3;
            shone = !(all & LAMP_NOT_BEAMS) || !(all & LAMP_NOT_TAIL);
        }
        if (world && lo < 1600) { grow(q, grew); for (int i = 0; i < 4; i++) q[i] = grew + 4 * i; }
        int wild = some & 16;                       /* to be cut: see cut_quad */
        if (some & 15 && lo < 640)
            for (int i = 0; i < 4; i++) wild |= fabsf(q[i][0]) > OUT * q[i][2] || fabsf(q[i][1]) > OUT * q[i][2];
        if (shone || wild) {
            int nx = 1, ny = 1;
            if (shone) {
                const float lx = maxf(span(q[0], q[1]), span(q[3], q[2])), ly = maxf(span(q[0], q[3]), span(q[1], q[2]));
                const float zn = lo > 40 ? (float)lo * (1.0f / 32.0f) : 1.25f, step = 1.0f + 0.14f * zn;
                nx = 1 + (int)(lx / step); ny = 1 + (int)(ly / step);
                nx = nx > 7 ? 7 : nx; ny = ny > 7 ? 7 : ny;
            }
            if (wild || nx > 1 || ny > 1) {
                const u32 flat = textured ? 0 : shone || by_day ? abgr(p->colr) : land_colour(p->colr);
                grid(q[0], q[1], q[2], q[3], t, ti, p->flags, flat, alpha, shone, nx, ny, key, mesh, wild ? near : 0.0f);
                continue;
            }
        }
        /* four corners, as a strip whose two triangles share the diagonal of the original's converter */
        static const u8 order[4] = { 1, 0, 2, 3 };
        if (textured) {
            u16 u[2] = { 0, t->u }, v[2] = { 0, t->v };
            if (p->flags & 0x1000) { u[0] = t->u; u[1] = 0; }
            if (p->flags & 0x2000) { v[0] = t->v; v[1] = 0; }
            if (solid && !shone) {
                CTex *o = (CTex *)room(64);
                if (!o) return;
                enter(o, key, (unsigned)ti, F_TEX | MIX_NONE << 2, 1, 4);
                o[0].u = u[1]; o[0].v = v[0]; o[0].x = q[1][0]; o[0].y = q[1][1]; o[0].z = q[1][2];
                o[1].u = u[0]; o[1].v = v[0]; o[1].x = q[0][0]; o[1].y = q[0][1]; o[1].z = q[0][2];
                o[2].u = u[1]; o[2].v = v[1]; o[2].x = q[2][0]; o[2].y = q[2][1]; o[2].z = q[2][2];
                o[3].u = u[0]; o[3].v = v[1]; o[3].x = q[3][0]; o[3].y = q[3][1]; o[3].z = q[3][2];
                continue;
            }
            CTexCol *o = (CTexCol *)room(80);
            if (!o) return;
            enter(o, key, (unsigned)ti, F_TEXCOL | (shone ? (solid ? MIX_LIT : MIX_LITFADE) : MIX_FADE) << 2, 1, 4);
            for (int i = 0; i < 4; i++, o++) {
                const int e = order[i];
                const u32 a = mesh ? alpha[e] >> 1 : alpha[e];
                o->u = u[e == 1 || e == 2]; o->v = v[e >> 1];
                o->c = (shone ? vl[(p->cv[e] & ~3) * 2 + (p->cv[e] & 3)] : 0xFFFFFFu) | a << 24;
                o->x = q[e][0]; o->y = q[e][1]; o->z = q[e][2];
            }
        } else {
            CCol *o = (CCol *)room(64);
            const u32 flat = shone || by_day ? abgr(p->colr) : land_colour(p->colr);
            if (!o) return;
            enter(o, key, T_NONE, F_COL | (solid ? MIX_NONE : MIX_FADE) << 2, 1, 4);
            for (int i = 0; i < 4; i++, o++) {
                const int e = order[i];
                const u32 a = mesh ? alpha[e] >> 1 : alpha[e];
                o->c = ((shone ? times(flat, vl[(p->cv[e] & ~3) * 2 + (p->cv[e] & 3)]) : flat) & 0xFFFFFFu) | a << 24;
                o->x = q[e][0]; o->y = q[e][1]; o->z = q[e][2];
            }
        }
    }
}

/* a model's matrix `t` of the way from the last pass to this one */
static void between(float *o, const RgPass *p, const RgPass *q, int i, float t)
{
    const float *b = p->item[i].m;
    float was[12];
    const float *a = was;
    if (t >= 1.0f || p->cut || p->from[i] == -2) { memcpy(o, b, 48); return; }
    if (p->from[i] >= 0) a = q->item[p->from[i]].m;
    else if (i < p->nworld) mul34(was, back, b);
    else a = b;
    float same = 0, len = 0;                        /* a wheel may turn most of the way round in a pass: then only its place is in between */
    for (int k = 0; k < 11; k++) if ((k & 3) != 3) same += a[k] * b[k], len += b[k] * b[k];
    if (same > 0.9f * len) for (int k = 0; k < 12; k++) o[k] = a[k] + (b[k] - a[k]) * t;
    else {
        memcpy(o, b, 48);
        for (int k = 3; k < 12; k += 4) o[k] = a[k] + (b[k] - a[k]) * t;
    }
}

/* ---- the lamps as they are seen: soft spots of light on the cars, and other cars' light on the road ---- */
static u32 __attribute__((aligned(16))) glow_dots[32 * 32], pool_dots[32 * 32];
static const float pool_way[] = { 1.2f, 3, 6, 10, 15, 21, 28 };
#define POOL_ROWS 7
static float pool_wide(float d) { return 1.5f + 0.4f * d; }
static void make_dots(void)
{
    static Glow g;
    static const float m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }, dark[3] = { 0, 0, 0 };
    const Lamp l = { 0, -4.3f, 0, 0.66f, 0.6f, 0.6f, 0.7f, 1 };
    glow_set(&g, m, &l, 1, 0, dark);
    g.k[35] = 0;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            const float dx = ((float)x - 15.5f) / 16.0f, dy = ((float)y - 15.5f) / 16.0f, d = 1.0f - sqrtf(dx * dx + dy * dy);
            const u32 v = d > 0 ? (u32)(255.0f * d * d * (0.55f + 0.45f * d)) : 0;
            glow_dots[y * 32 + x] = 0xFF000000u | v * 0x010101u;
            const float s = ((float)y + 0.5f) / 32.0f, w = s * s * pool_way[POOL_ROWS - 1], edge = (1.0f - s) * 4.0f;
            float in[16] = { ((float)x - 15.5f) / 16.0f * pool_wide(w), 0, w, 0 };
            unsigned out[8];
            lamps_c(in, out, 1, g.k);
            u32 c = 0;
            for (int k = 0; k < 24; k += 8) c |= (u32)((float)(out[0] >> k & 255) * 1.6f * (edge < 1 ? edge : 1) * 0.6f) << k;
            pool_dots[y * 32 + x] = 0xFF000000u | c;
        }
    sceKernelDcacheWritebackRange(glow_dots, sizeof glow_dots);
    sceKernelDcacheWritebackRange(pool_dots, sizeof pool_dots);
}
static void in_view(float *o, const float *m, float x, float y, float z)
{
    for (int r = 0; r < 3; r++, m += 4) o[r] = m[0] * x + m[1] * y + m[2] * z + m[3];
}
static void spot(const float *at, float size, float r, float g, float b, int key)
{
    CTexCol *o;
    const float least = 1.4f * at[2] / focal;
    if (at[2] < 0.8f || nent >= MAX_ENT - 16 || !(o = (CTexCol *)room(80))) return;
    if (size < least) size = least;
    const u32 c = 0xFF000000u | (u32)(r > 255 ? 255 : r) | (u32)(g > 255 ? 255 : g) << 8 | (u32)(b > 255 ? 255 : b) << 16;
    enter(o, key, T_GLOW, F_TEXCOL | MIX_GLOW << 2, 1, 4);
    for (int i = 0; i < 4; i++, o++) {
        o->u = i & 1 ? 32768 : 0; o->v = i & 2 ? 32768 : 0; o->c = c;
        o->x = at[0] + (i & 1 ? size : -size); o->y = at[1] + (i & 2 ? size : -size); o->z = at[2] - 0.05f;
    }
}
static void lamps_of(const RgCar *c, const float *m)
{
    const Lamp *l = &lamp[c->type >= 0 && c->type < 16 ? c->type : 0];
    const float d = sqrtf(m[3] * m[3] + m[7] * m[7] + m[11] * m[11]), s = sqrtf(m[2] * m[2] + m[6] * m[6] + m[10] * m[10]) + 1e-6f;
    const float away = l->dir * (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) / (d * s + 1e-6f);          /* 1: right behind it, -1: right before it */
    const float half_way = (l->nose > -l->tail ? l->nose : -l->tail) + 0.25f;
    const int key = (int)((m[11] - half_way) * 32.0f);                                              /* over the car itself, under what stands before it */
    float at[3];
    if (m[11] < -3 || m[11] > 200 || d < 0.5f || !c->seen) return;
    if (away > 0.05f) {
        const float k = away * 1.5f < 1 ? away * 1.5f : 1, b = c->brake ? 1.0f : 0.0f, base = c->lit ? 0.62f : 0.0f;
        if (base + b > 0.05f) for (int i = -1; i <= 1; i += 2) {
            in_view(at, m, l->dir * (float)i * l->tailx, l->ground + l->taily, l->dir * (l->tail - 0.04f));
            spot(at, 0.42f + 0.22f * b, 118 * k * (base + b), 12 * k * (base + b), 6 * k, key);
            spot(at, 0.15f + 0.05f * b, 190 * k * (base + b > 1.1f ? 1.1f : base + b), 60 * k * (0.55f * base + 0.9f * b), 34 * k * (0.55f * base + 0.9f * b), key);
        }
    } else if (away < -0.05f && c->lit) {
        const float k = -away * 1.5f < 1 ? -away * 1.5f : 1, dazzle = -away > 0.8f ? (-away - 0.8f) * 5 : 0;
        for (int i = -1; i <= 1; i += 2) {
            in_view(at, m, l->dir * (float)i * l->headx, l->ground + l->heady, l->dir * (l->nose + 0.04f));
            spot(at, 0.9f + 0.9f * dazzle, 96 * k, 88 * k, 66 * k, key);
            spot(at, 0.2f, 235 * k, 228 * k, 200 * k, key);
        }
    }
    if (c->lit && !c->own && m[11] < 90 && m[11] > 1.5f) {                                             /* its light on the road, under everything nearer */
        float p[POOL_ROWS][3][3];
        int n = 0;
        for (; n < POOL_ROWS; n++) {
            const float w = pool_wide(pool_way[n]);
            int ok = 1;
            for (int i = 0; i < 3; i++) {
                in_view(p[n][i], m, l->dir * w * (float)(i - 1), l->ground + 0.03f, l->dir * (l->nose + pool_way[n]));
                ok &= p[n][i][2] > 1.0f;
            }
            if (!ok) break;
        }
        CTexCol *o;
        if (n < 2 || nent >= MAX_ENT - 16 || !(o = (CTexCol *)room(2 * 2 * n * 20))) return;
        enter(o, (int)((m[11] + 3.5f) * 32.0f), T_POOL, F_TEXCOL | MIX_POOL << 2, 2, 2 * n);
        for (int i = 0; i < 2; i++)
            for (int j = 0; j < n; j++)
                for (int e = 0; e < 2; e++, o++) {
                    const float *q = p[j][i + e];
                    const float v = sqrtf(pool_way[j] / pool_way[POOL_ROWS - 1]);
                    o->u = (u16)((i + e) * 16383); o->v = (u16)(v * 32700.0f); o->c = 0xFFFFFFFFu; o->x = q[0]; o->y = q[1]; o->z = q[2];
                }
    }
}

/* ---- the chip's words ---- */
static u32 *wp, *wline, *wend, *wstart;
#define PUT(op, arg) (*wp++ = (u32)(op) << 24 | ((u32)(arg) & 0xFFFFFFu))

static void words_begin(void)
{
    wstart = wp;
}
static void words_call(void)                        /* the words since then, from the main list */
{
    if (wp == wstart) return;
    PUT(0x0B, 0);
    sceKernelDcacheWritebackRange(wstart, (unsigned)((char *)wp - (char *)wstart));
    sceGuCallList(wstart);
    wp = (u32 *)(((u32)wp + 63) & ~63u);
}

static int mix_is;
static void set_mix(int m)
{
    if (m == mix_is) return;
    mix_is = m;
    PUT(0x20, m >= MIX_LIT);                        /* dithering, for smooth light in 16 bits a dot */
    PUT(0x21, m != MIX_NONE && m != MIX_LIT);
    PUT(0x50, m == MIX_NONE ? 0 : 1);
    PUT(0xC9, m == MIX_NONE || m == MIX_POOL ? 0x100 | 3 : m == MIX_LIT || m == MIX_LITFADE ? 0x10100 : 0x100);       /* the texture as it is; times the colour; and that twice */
    if (m == MIX_FADE || m == MIX_LITFADE) PUT(0xDF, 2 | 3 << 4), PUT(0xE0, 0), PUT(0xE1, 0);
    else if (m == MIX_GLOW) PUT(0xDF, 10 | 10 << 4), PUT(0xE0, 0xFFFFFF), PUT(0xE1, 0xFFFFFF);
}

static void emit(void)                              /* far to near; within a depth, last in first out, as the original's chains */
{
    static u16 count[2][128];
    static const u32 vtype[3] = { GU_TEXTURE_16BIT | GU_VERTEX_32BITF | GU_TRANSFORM_3D, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D };
    const int n = nent;
    memset(count, 0, sizeof count);
    for (int i = 0; i < n; i++) { const u32 k = keys[0][i] >> 16; count[0][k & 127]++; count[1][k >> 7]++; }
    for (int j = 0; j < 2; j++) { u32 at = 0; for (int i = 0; i < 128; i++) { const u32 c = count[j][i]; count[j][i] = (u16)at; at += c; } }
    for (int i = 0; i < n; i++) { const u32 k = keys[0][i]; keys[1][count[0][k >> 16 & 127]++] = k; }
    for (int i = 0; i < n; i++) { const u32 k = keys[1][i]; keys[0][count[1][k >> 23]++] = k; }

    int tex_is = -1, on = -1, type = -1, day_is = -1;
    u32 base = ~0u;
    mix_is = -1;
    PUT(0xC2, 0); PUT(0xC5, GU_PSM_5551 | 0xFF << 8); PUT(0xC3, GU_PSM_T4);
    PUT(0xC6, 0); PUT(0xC7, 0x101);                 /* nearest dot; no repeats */
    PUT(0x48, 0x3F800000u >> 8); PUT(0x49, 0x3F800000u >> 8); PUT(0x4A, 0); PUT(0x4B, 0);        /* texture places as they come (32768 = 1) */
    for (int i = n - 1; i >= 0; i--) {
        const Ent *e = &ent[keys[0][i] & 0xFFFF];
        const int f = e->how & 3, m = e->how >> 2;
        if (wp + 48 > wend) break;
        for (; wline < wp + 48; wline += 16) LINE_NEW(wline);
        if (i > 1) LINE_SOON(&ent[keys[0][i - 2] & 0xFFFF]);
        set_mix(m);
        if ((f != F_COL) != on) PUT(0x1E, on = f != F_COL);
        if (f != F_COL) {
            const int day = e->day;
            if (e->tex >= T_POOL) {
                const u32 a = (u32)(e->tex == T_GLOW ? glow_dots : pool_dots);
                PUT(0xC3, GU_PSM_8888); PUT(0xC6, 0x101);
                PUT(0xA0, a); PUT(0xA8, (a >> 8 & 0x0F0000u) | 32); PUT(0xB8, 0x505); PUT(0xCB, 0);
            } else if (e->tex != tex_is || day != day_is) {
                const Tex *t = &tex[e->tex];
                if (e->tex != tex_is) { wp[0] = t->image[0]; wp[1] = t->image[1]; wp[2] = t->image[2]; wp += 3; PUT(0xCB, 0); }
                wp[0] = t->clut[day][0]; wp[1] = t->clut[day][1]; wp += 2; PUT(0xC4, 2);
                tex_is = e->tex; day_is = day;
            }
        }
        if (f != type) PUT(0x12, vtype[type = f]);
        if ((e->v >> 8 & 0x0F0000u) != base) PUT(0x10, base = e->v >> 8 & 0x0F0000u);
        if (m == MIX_POOL) {                        /* what is there once more by the light; and a little light of its own */
            for (int k = 0; k < 2; k++) {
                PUT(0xDF, (k ? 10 : 0) | 10 << 4); PUT(0xE0, 0x343434); PUT(0xE1, 0xFFFFFF);
                PUT(0x01, e->v); PUT(0x04, GU_TRIANGLE_STRIP << 16 | e->count); PUT(0x04, GU_TRIANGLE_STRIP << 16 | e->count);
            }
        } else {
            PUT(0x01, e->v);
            for (int k = 0; k < e->strips; k++) PUT(0x04, GU_TRIANGLE_STRIP << 16 | e->count);
        }
        if (e->tex >= T_POOL && f != F_COL) { PUT(0xC3, GU_PSM_T4); PUT(0xC6, 0); tex_is = day_is = -1; }
        draws++;
    }
    set_mix(MIX_NONE);
    PUT(0x20, 0);
}

static void projection(float hw)                    /* the camera's space to the screen: hw dots of the original to each side */
{
    static ScePspFMatrix4 __attribute__((aligned(16))) p, one;
    float *a = (float *)&p, *b = (float *)&one;
    const float n = 0.5f, f = 300.0f;
    memset(&p, 0, sizeof p); memset(&one, 0, sizeof one);
    a[0] = focal / hw; a[5] = focal / 112.0f; a[10] = (f + n) / (f - n); a[11] = 1; a[14] = -2 * f * n / (f - n);
    b[0] = b[5] = b[10] = b[15] = 1;
    sceGuSetMatrix(GU_PROJECTION, &p);
    sceGuSetMatrix(GU_VIEW, &one);
    sceGuSetMatrix(GU_MODEL, &one);
}

/* ---- the sky ---- */
typedef struct { float u, v; u32 c; float x, y, z; } Vtx2;
static void draw_sky(float px, float ct, float st)  /* as render.c's, across the view's own width */
{
    const float ua = px + 176.0f - ct * 176.0f - st * 112.0f, va = sky->base_y + 112.0f + st * 176.0f - ct * 112.0f, sx = 240.0f / view_hw, sy = 272.0f / 224.0f;
    const float cx[4] = { 176 - view_hw, 176 + view_hw, 176 + view_hw, 176 - view_hw }, cy[4] = { 0, 0, 224, 224 };
    Vtx2 *q = (Vtx2 *)sceGuGetMemory(2 * sizeof(Vtx2));
    memset(q, 0, 2 * sizeof(Vtx2));
    q[0].c = q[1].c = sky_back; q[1].x = 480; q[1].y = 272;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, q);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuClutMode(GU_PSM_5551, 0, 0xFF, 0);
    sceGuClutLoad(32, sky_clut);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    for (int i = 0; i < 2; i++) {
        sceGuTexImage(0, 512, 512, 512, sky->file + sky->tex_off[i]);
        for (int k = -1; k <= 2; k++) {             /* the panorama of 1024 dots repeats */
            const float lo = 1024.0f * (float)k + 512.0f * (float)i;
            float ox[16], oy[16];
            const int n = sky_strip(cx, cy, 4, ua, ct, st, lo, lo + 512.0f, ox, oy);
            if (n < 3) continue;
            Vtx2 *f = (Vtx2 *)sceGuGetMemory((int)((unsigned)n * sizeof(Vtx2)));
            for (int j = 0; j < n; j++) {
                f[j].u = ua + ct * ox[j] + st * oy[j] - lo; f[j].v = va - st * ox[j] + ct * oy[j]; f[j].c = 0xFFFFFFFFu;
                f[j].x = 240.0f + (ox[j] - 176.0f) * sx; f[j].y = oy[j] * sy; f[j].z = 0;
            }
            sceGuDrawArray(GU_TRIANGLE_FAN, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, f);
        }
    }
}

/* ---- the text layers: put together at their own size in the chip's memory once a pass, then brought to the screen with smooth edges, only where there is something ---- */
typedef struct { u16 u, v; short x, y, z; } Cell2;
typedef struct { short first, count; u8 pal, atlas; } Batch;
#define MAX_CELLS 3400
static Cell2 __attribute__((aligned(64))) cells[2][MAX_CELLS * 2];
static Batch batch[2][32];
static int nbatch[2], ncells[2], hud_set, hud_new;
static u16 tile_bits[16];                           /* rows of 14 dots, a bit for each 22 */

static void hud_cells(int atlas, const u16 *top, const u16 *bottom, int sup, const unsigned *two, int scx, int scy)
{
    typedef struct { short x, y, cell; u8 pal, flip; } C;
    static C found[45 * 29];
    int n = 0, per[8] = { 0 };
    const int ox = scx & 7, oy = scy & 7;
    for (int r = 0; r <= 28; r++) {
        const int row = ((scy >> 3) + r) & 127, y = r * 8 - oy;
        if (y >= 224) break;
        if (!two) {
            const u16 *page = row < 64 ? top : bottom;
            if (!page) continue;
            page += (row & 63) * 64;
            for (int c = 0; c <= 44; c++) {
                const unsigned pn = page[((scx >> 3) + c) & 63];
                if (!pn) continue;
                const int cell = (int)(((((pn & 0x3FF) | (unsigned)sup << 10) * 0x20u) - 0x18000u) >> 6);
                if (cell < 0 || cell >= 768) continue;
                found[n++] = (C){ (short)(c * 8 - ox), (short)y, (short)cell, (u8)(pn >> 12 & 7), 0 };
            }
        } else for (int c = 0; c <= 44; c++) {
            const int col = ((scx >> 3) + c) & 127;
            const unsigned pn = two[((((row >> 6) << 1) | (col >> 6)) ^ 1) * HUD_CELLS + (row & 63) * 64 + (col & 63)];
            const int cell = (int)((pn & 0x7FFF) >> 1);
            if (!pn || cell >= 1536) continue;
            found[n++] = (C){ (short)(c * 8 - ox), (short)y, (short)cell, (u8)(pn >> 20 & 7), (u8)(pn >> 30 & 3) };
        }
    }
    for (int i = 0; i < n; i++) per[found[i].pal]++;
    for (int p = 0; p < 8; p++) {
        if (!per[p] || nbatch[hud_set] >= 32 || ncells[hud_set] + per[p] > MAX_CELLS) continue;
        Cell2 *q = &cells[hud_set][2 * ncells[hud_set]];
        batch[hud_set][nbatch[hud_set]++] = (Batch){ (short)ncells[hud_set], (short)per[p], (u8)p, (u8)atlas };
        for (int i = 0; i < n; i++) {
            const C *f = &found[i];
            if (f->pal != p) continue;
            const u16 u = (u16)(f->cell % 32 * 8), v = (u16)(f->cell / 32 * 8);
            q[0] = (Cell2){ (u16)(f->flip & 1 ? u + 8 : u), (u16)(f->flip & 2 ? v + 8 : v), f->x, f->y, 0 };
            q[1] = (Cell2){ (u16)(f->flip & 1 ? u : u + 8), (u16)(f->flip & 2 ? v : v + 8), (short)(f->x + 8), (short)(f->y + 8), 0 };
            q += 2;
            const int x0 = f->x < 0 ? 0 : f->x, x1 = f->x + 7 > 351 ? 351 : f->x + 7, y0 = f->y < 0 ? 0 : f->y, y1 = f->y + 7 > 223 ? 223 : f->y + 7;
            if (x1 < 0 || y1 < 0 || x0 > 351) continue;
            const u16 bits = (u16)(1u << x0 / 22 | 1u << x1 / 22);
            tile_bits[y0 / 14] |= bits; tile_bits[y1 / 14] |= bits;
        }
        ncells[hud_set] += per[p];
    }
}
void rg_hud(const u16 *nt2, const u16 *nt3a, const u16 *nt3b, const int scr[4], const unsigned *nt0, int scx0, int scy0)
{
    hud_set ^= 1;
    nbatch[hud_set] = ncells[hud_set] = 0;
    memset(tile_bits, 0, sizeof tile_bits);
    if (hud && hud->atlas) {
        if (nt3a) hud_cells(0, nt3a, nt3b, 4, NULL, scr[2], scr[3]);
        if (nt2) hud_cells(0, nt2, nt2, 3, NULL, scr[0], scr[1]);
        if (nt0 && hud_end && hud_end->atlas) hud_cells(1, NULL, NULL, 0, nt0, scx0, scy0);
    }
    sceKernelDcacheWritebackRange(cells[hud_set], (unsigned)ncells[hud_set] * 2u * sizeof(Cell2));
    hud_new = 1;
}
static void hud_compose(void)
{
    Cell2 *q = (Cell2 *)sceGuGetMemory(2 * 12 * sizeof(Cell2));
    sceGuDrawBufferList(GU_PSM_5551, (void *)HUD_VRAM, HUD_STRIDE);
    sceGuScissor(0, 0, 352, 224);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuSendCommandi(0x55, 0); sceGuSendCommandi(0x58, 0);
    sceGuSendCommandi(0xD3, 3 << 8 | 1);            /* cleared, opacity too, in narrow strips */
    for (int i = 0; i < 11; i++) { q[2 * i] = (Cell2){ 0, 0, (short)(32 * i), 0, 0 }; q[2 * i + 1] = (Cell2){ 0, 0, (short)(32 * i + 32), 224, 0 }; }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 22, 0, q);
    sceGuSendCommandi(0xD3, 0);
    if (nbatch[hud_set]) {
        sceGuEnable(GU_TEXTURE_2D);
        sceGuEnable(GU_ALPHA_TEST);
        sceGuEnable(GU_STENCIL_TEST);               /* (what is written there becomes the dot's opacity) */
        sceGuStencilFunc(GU_ALWAYS, 0xFF, 0xFF);
        sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
        sceGuTexFilter(GU_NEAREST, GU_NEAREST);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuClutMode(GU_PSM_5551, 0, 0xFF, 0);
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        for (int i = 0, is = -1; i < nbatch[hud_set]; i++) {
            const Batch *b = &batch[hud_set][i];
            if (b->atlas != is) { is = b->atlas; sceGuTexImage(0, 256, is ? 512 : 256, 256, is ? hud_end->atlas : hud->atlas); }
            sceGuClutLoad(256 / 8, hud->clut + 256 * b->pal);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2 * b->count, 0, cells[hud_set] + 2 * b->first);
        }
        sceGuDisable(GU_STENCIL_TEST);
    }
    hud_new = 0;
}
static void hud_over(void)
{
    int n = 0;
    for (int r = 0; r < 16; r++) n += __builtin_popcount(tile_bits[r]);
    if (!n) return;
    Cell2 *q = (Cell2 *)sceGuGetMemory((int)((unsigned)n * 2u * sizeof(Cell2)));
    n = 0;
    for (int c = 0; c < 16; c++)                    /* 22 x 14 dots make 30 x 17 of the screen's */
        for (int r = 0; r < 16; r++)
            if (tile_bits[r] >> c & 1) {
                q[n++] = (Cell2){ (u16)(22 * c), (u16)(14 * r), (short)(30 * c), (short)(17 * r), 0 };
                q[n++] = (Cell2){ (u16)(22 * c + 22), (u16)(14 * r + 14), (short)(30 * c + 30), (short)(17 * r + 17), 0 };
            }
    sceGuTexFlush();
    sceGuTexSync();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xFFFFFF, 0);          /* (what is empty is black: the edges come out right) */
    sceGuTexMode(GU_PSM_5551, 0, 0, 0);
    sceGuTexImage(0, 512, 256, HUD_STRIDE, (void *)(0x04000000u + HUD_VRAM));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, n, 0, q);
    sceGuDisable(GU_BLEND);
}

/* ---- painting over the picture ---- */
static void over_state(void)
{
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuShadeModel(GU_SMOOTH);
}
void rg_boxes(const RgBox *b, int n)
{
    CCol *q = (CCol *)room(6 * n * (int)sizeof(CCol)), *o = q;               /* (not in the list, which is short) */
    if (!q || n <= 0) return;
    for (int i = 0; i < n; i++, b++) {
        static const u8 order[6] = { 0, 1, 2, 1, 3, 2 };
        for (int k = 0; k < 6; k++, o++) { const int c = order[k]; o->c = c & 2 ? b->bottom : b->top; o->x = c & 1 ? b->x1 : b->x0; o->y = c & 2 ? b->y1 : b->y0; o->z = 0; }
    }
    sceKernelDcacheWritebackRange(q, 6u * (unsigned)n * sizeof(CCol));
    over_state();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6 * n, 0, q);
}
void rg_picture(const RgGlyph *g, int n, const void *t, int tw, int th, const void *clut, unsigned light)
{
    CTexCol *q = (CTexCol *)room(2 * n * (int)sizeof(CTexCol)), *o = q;
    if (!q || n <= 0) return;
    int same = 1;                                   /* dot for dot: no smoothing */
    for (int i = 0; i < n; i++, g++) {
        same &= g->w == g->uw && g->h == g->vh;
        for (int k = 0; k < 2; k++, o++) {
            o->u = (u16)(g->u + (k ? g->uw : 0)); o->v = (u16)(g->v + (k ? g->vh : 0)); o->c = light;
            o->x = g->x + (k ? g->w : 0); o->y = g->y + (k ? g->h : 0); o->z = 0;
        }
    }
    sceKernelDcacheWritebackRange(q, 2u * (unsigned)n * sizeof(CTexCol));
    over_state();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(32, clut);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, tw, th, tw, t);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(same ? GU_NEAREST : GU_LINEAR, same ? GU_NEAREST : GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2 * n, 0, q);
}

/* ---- a picture ---- */
void rg_draw(float t, int fields, void (*over)(void))
{
    const RgPass *p = &passes[cur], *q = &passes[cur ^ 1];
    const unsigned t0 = now_us();
    set_tone();
    half ^= 1;
    vp = vline = pool[half]; vend = vp + POOL_BYTES - 65536;     /* (the rest is for what is painted over the picture) */
    wp = wline = words[half]; wend = wp + WORDS - 64;
    polys_in = draws = 0;
    sceGuStart(GU_SEND, lists[half]);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_CLIP_PLANES);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
    sceGuShadeModel(GU_FLAT);
    if (hud_new) hud_compose();
    const int to = (fb + 1) % 3;
    sceGuDrawBufferList(GU_PSM_5650, (void *)FB(to), STRIDE);
    sceGuScissor(0, 0, 480, 272);
    focal = (float)p->pers;
    view_hw = rg_set.stretch ? 176.0f : VIEW_WIDE;
    if (p->have_view) {
        if (p->have_sky && sky && sky->file) {
            int mx = p->sky_mx & 0x03FFFFFF, a = p->sky_a, b = p->sky_b;
            if (t < 1.0f && !p->cut && q->have_sky) {
                int d = (p->sky_mx - q->sky_mx) & 0x03FFFFFF;
                if (d & 0x02000000) d -= 0x04000000;                /* (the short way round) */
                mx = (p->sky_mx - (int)((float)d * (1.0f - t))) & 0x03FFFFFF;
                a = q->sky_a + (int)((float)(p->sky_a - q->sky_a) * t); b = q->sky_b + (int)((float)(p->sky_b - q->sky_b) * t);
            }
            draw_sky((float)mx / 65536.0f, (float)a / 65536.0f, (float)b / 65536.0f);
        }
        own_lit = 0;
        RgCar car[RG_CARS];
        const int night = rg_set.time == 3;
        for (int i = 0; i < p->ncars; i++) {                    /* where the cars are now: they move with their bodies */
            car[i] = p->car[i];
            if (t < 1.0f && !p->cut) {
                const RgCar *was = NULL;
                for (int j = 0; j < q->ncars; j++) if (q->car[j].who == p->car[i].who) was = &q->car[j];
                if (was) for (int k = 0; k < 12; k++) car[i].m[k] = was->m[k] + (p->car[i].m[k] - was->m[k]) * t;
            }
            if (car[i].own && night && (car[i].lit || car[i].brake)) {
                glow_set(&own_glow, car[i].m, &lamp[car[i].type & 15], car[i].lit, car[i].brake ? 1.0f : 0.0f, hour);
                own_lit = 1;
            }
        }
        nent = 0;
        for (int i = 0; i < p->nworld; i++) {
            float m[12];
            between(m, p, q, i, t);
            model(&p->item[i], m, p->age[i], 1);
        }
        if (night) for (int i = 0; i < p->ncars; i++) lamps_of(&car[i], car[i].m);
        sceGuEnable(GU_CLIP_PLANES);
        sceGuEnable(GU_ALPHA_TEST);
        projection(view_hw);
        words_begin();
        emit();
        words_call();
        if (p->n > p->nworld) {                                 /* the needle and the count-down lie on the text layers: at their scale */
            nent = 0;
            by_day = 1;
            view_hw = 176.0f;
            for (int i = p->nworld; i < p->n; i++) {
                float m[12];
                between(m, p, q, i, t);
                model(&p->item[i], m, GROWN, 0);
            }
            by_day = 0;
            projection(view_hw);
            words_begin();
            emit();
            words_call();
        }
        sceGuDisable(GU_CLIP_PLANES);
        sceKernelDcacheWritebackRange(pool[half], (unsigned)(vp - pool[half]));
        /* what the words changed behind pspgu's back */
        sceGuDisable(GU_BLEND);
        sceGuDisable(GU_DITHER);
        sceGuEnable(GU_TEXTURE_2D);
        sceGuShadeModel(GU_FLAT);
        sceGuTexScale(1.0f, 1.0f);
        sceGuTexOffset(0.0f, 0.0f);
    } else {
        sceGuDisable(GU_TEXTURE_2D);
        { const RgBox all = { 0, 0, 480, 272, 0xFF000000u, 0xFF000000u }; rg_boxes(&all, 1); }
        sceGuDisable(GU_BLEND);
    }
    hud_over();
    if (p->fade) {
        const unsigned v = (unsigned)(p->fade < 0 ? (p->fade < -255 ? 255 : -p->fade) : p->fade > 255 ? 255 : p->fade), c = 0xFF000000u | v << 16 | v << 8 | v;
        Vtx2 *f = (Vtx2 *)sceGuGetMemory(2 * sizeof(Vtx2));
        memset(f, 0, 2 * sizeof(Vtx2));
        f[0].c = f[1].c = c; f[1].x = 480; f[1].y = 272;
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(p->fade < 0 ? GU_REVERSE_SUBTRACT : GU_ADD, GU_FIX, GU_FIX, 0xFFFFFF, 0xFFFFFF);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, f);
        sceGuDisable(GU_BLEND);
    }
    vend = pool[half] + POOL_BYTES;
    if (over) over();
    sceGuFinish();
    rg_stats.cpu_ms = (float)(now_us() - t0) * 0.001f;
    rg_stats.polys = polys_in; rg_stats.draws = draws;
    if (handed) show(), due += (unsigned)fields;    /* (show() moves `due` when it was late) */
    else due = (unsigned)sceDisplayGetVcount() + 1;
    fb = to;
    ge_from = now_us();
    handed = 1;
    sceGuSendList(GU_TAIL, lists[half], NULL);
}

/* ---- two pictures a pass, or one ---- */
static int slow, calm;
static float pic_ms;
int rg_sixty(void) { return !slow && !rg_set.half; }
void rg_pass_time(void)
{
    const unsigned t = now_us();
    static int window, bad, held;
    if (work_from) {
        const float b = (float)(t - work_from - waited_us) * 0.001f;
        rg_stats.busy_ms += (b - rg_stats.busy_ms) * 0.1f;
        pic_ms += (rg_stats.cpu_ms - pic_ms) * 0.1f;
    }
    work_from = t; waited_us = 0;
    if (++window >= 30) {                           /* once a second */
        bad = !slow && !rg_set.half && late_now >= 4 ? bad + 1 : 0;
        window = 0; late_now = 0;
        if (bad >= 2) { slow = 1; held = 90; calm = 0; }
    }
    if (slow) {
        if (held > 0) held--;
        const float ge = rg_stats.ge_ms;
        calm = rg_stats.busy_ms + pic_ms < 27.0f && ge < 14.0f ? calm + 1 : 0;
        if (!held && calm > 60) slow = 0, bad = 0;
    }
    rg_stats.half = !rg_sixty();
}

/* ---- in and out ---- */
void rg_open(const Course *course, const Course *objects, const CarData *cars, const Sky *s, const Hud *h, const HudEnd *end)
{
    packs[0] = course; packs[1] = objects && objects->file ? objects : NULL;
    carlist = cars && cars->file ? cars : NULL; sky = s; hud = h; hud_end = end;
    base_tex[0] = 0; base_tex[1] = (int)course->ntex;
    ntex = (int)course->ntex + (packs[1] ? (int)packs[1]->ntex : 0);
    tex = (Tex *)memalign(64, ((unsigned)ntex + 1) * sizeof(Tex));
    cluts = (u16 *)memalign(64, ((unsigned)ntex + 2) * 32u);
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    memset((void *)0x44000000, 0, 3 * FB_BYTES);
    sceDisplaySetFrameBuf((void *)(0x04000000u + FB(2)), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
    vram_at = TEX_VRAM;
    for (int p = 0; p < 2; p++) {
        ball[p] = NULL;
        if (!packs[p]) continue;
        load_textures(p);
        ball[p] = (Ball *)calloc(packs[p]->nparts + 1, sizeof(Ball));
        for (unsigned i = 0; i < packs[p]->nparts; i++) {
            float lo[3], hi[3], r = 0;
            Ball *b = &ball[p][i];
            const float *v = packs[p]->vert + 3 * packs[p]->part[i].first_vert;
            if (!packs[p]->part[i].nverts) continue;
            part_box(packs[p], (int)i, lo, hi);
            b->x = 0.5f * (lo[0] + hi[0]); b->y = 0.5f * (lo[1] + hi[1]); b->z = 0.5f * (lo[2] + hi[2]);
            for (int k = 0; k < packs[p]->part[i].nverts; k++, v += 3) {
                const float dx = v[0] - b->x, dy = v[1] - b->y, dz = v[2] - b->z, d = dx * dx + dy * dy + dz * dz;
                if (d > r) r = d;
            }
            b->r = sqrtf(r);
        }
    }
    rg_stats.vram_free = VRAM_BYTES - vram_at;
    sceKernelDcacheWritebackAll();
    vec = vector_trial();
    rg_stats.vec = vec;
    find_lamps();
    make_dots();
    tone_is = -1; have_last = 0; cur = 0; fb = 2; handed = 0; due = (unsigned)sceDisplayGetVcount() + 1;
    memset(part_age, 0, sizeof part_age);
    memset(passes, 0, sizeof passes);
    slow = calm = 0; rg_stats.busy_ms = pic_ms = 0; late_now = 0; work_from = 0; ntext = 0;
    rg_stats.late = rg_stats.pictures = 0;
    nbatch[0] = nbatch[1] = 0; hud_new = 1;
    memset(tile_bits, 0, sizeof tile_bits);
    ge_done = ge_from = now_us();
    sceGuSetCallback(GU_CALLBACK_FINISH, ge_finished);
    pspDebugScreenInitEx((void *)(0x44000000u + FB(0)), PSP_DISPLAY_PIXEL_FORMAT_565, 0);
    pspDebugScreenSetBackColor(0xFF000000u);
    sceDisplaySetFrameBuf((void *)(0x04000000u + FB(2)), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
    opened = 1;
}

void rg_close(int draw_off)
{
    static u32 __attribute__((aligned(64))) l[512];
    if (!opened) return;
    rg_finish();
    sceDisplayWaitVblankStart();
    sceGuSetCallback(GU_CALLBACK_FINISH, NULL);
    /* The menus' two buffers, black.  The one on the screen now lies across them: it is black at once, and the change of mode cannot be seen. */
    memset((void *)0x44000000, 0, 2 * 512 * 272 * 4);
    pspDebugScreenInitEx((void *)0x44000000, PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
    sceGuStart(GU_DIRECT, l);
    sceGuDrawBuffer(GU_PSM_8888, (void *)(u32)draw_off, 512);
    sceGuDispBuffer(480, 272, (void *)(u32)(draw_off ^ (512 * 272 * 4)), 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuFinish();
    sceGuSync(0, 0);
    sceGuDisplay(GU_TRUE);
    free(tex); free(cluts); free(ball[0]); free(ball[1]);
    tex = NULL; cluts = NULL; ball[0] = ball[1] = NULL; packs[0] = packs[1] = NULL;
    opened = 0;
}
