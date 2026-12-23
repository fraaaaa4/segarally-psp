/* The race loop (src/play.c), its picture and its pause menu without the game: a car that runs round a ring road of our own (make_data.py) in place of drive.c, camera.c, opp.c, event.c and
 * the rest.  For looking at what the PSP's side does in an emulator or on a PSP; it says nothing about the game's own rules.  Build: see CMakeLists.txt here. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <psppower.h>
#include <pspdebug.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "play.h"
#include "fx.h"
#include "opp.h"
#include "spray.h"
#include "hudgen.h"
#include "mat.h"
#include "devauto.h"
#include "race_gfx.h"

PSP_MODULE_INFO("RallyTest", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

#define R 420.0f
#define TURN 6.2831853f
static float hill(float a) { return 3.0f * sinf(3 * a) + 1.5f * sinf(7 * a); }
static float pos, speed, side, steer;               /* the player: the way round (m), m a pass, m from the middle */
static int pass_no;
static int fx_of(float v) { return (int)(v * 65536.0f); }

/* ---- drive.c */
int phys_load(Phys *p, const char *path) { (void)path; memset(p, 0, sizeof *p); return 0; }
void phys_free(Phys *p) { (void)p; }
int coli_load(Coli *c, const char *path) { (void)path; memset(c, 0, sizeof *c); return 0; }
void coli_free(Coli *c) { (void)c; }
static void put_car(unsigned char *c, float way, float off, float yaw, int type)
{
    const float a = way / R, y = hill(a) + 0.3f;
    p32(c, 0x0C, fx_of((hill(a + 0.004f) - hill(a - 0.004f)) / (0.008f * R) * -1.0f)); p32(c, 0x10, fx_of(yaw)); p32(c, 0x14, 0);
    p32(c, 0x18, fx_of((R + off) * sinf(a))); p32(c, 0x1C, fx_of(y)); p32(c, 0x20, fx_of((R + off) * cosf(a)));
    for (int k = 0; k < 4; k++) { p32(c, 0x3C + 4 * k, 0); p32(c, 0x4C + 4 * k, fx_of(y - 0.02f)); }
    c[0x5C] = (unsigned char)type;
}
void drive_init(Drive *d, const Phys *phys, const Coli *coli, const DriveCfg *cfg)
{
    memset(d, 0, sizeof *d); d->phys = phys; d->coli = coli; d->cfg = *cfg; d->g803 = 0x40;
    pos = 0; speed = 0; side = 1.5f; steer = 0; pass_no = 0;
}
void drive_move(Drive *d, const DriveIn *in)
{
    unsigned char *c = d->car;
    pass_no++;
    if (in->accel) speed += (1.6f - speed) * 0.02f;
    else speed *= 0.99f;
    if (in->brake) speed *= 0.93f;
    steer += ((float)(in->axis - 127) / 128.0f - steer) * 0.3f;
    side += steer * speed * 0.12f;
    side = side > 14 ? 14 : side < -14 ? -14 : side;
    pos += speed;
    if (pos > R * TURN) pos -= R * TURN;
    put_car(c, pos, side, -(pos / R) - 1.5707963f + 0, 0);
    p32(c, 0x10, fx_of(-(pos / R) - 1.5707963f - steer * 0.12f));
    p32(c, 0x30, fx_of(-steer * 0.4f)); p32(c, 0x38, fx_of(fmodf(pos / 0.3f, TURN)));
    c[0x5D] = (unsigned char)(in->brake != 0);
    c[0xF0] = (unsigned char)((int)(pos / (R * TURN) * 128.0f) & 127); c[0xF1] = 0; c[0xC7] = 0;
    p32(c, 0x8C, fx_of(800 + fmodf(speed * 9000, 7000)));
    if (in->view) d->g1b ^= 2;
    d->cam_mode = d->g1b ? 1 : 0;
    d->cd_size = pass_no < 60 ? 0x10000 : 0; d->cd_idx = 3 - pass_no / 15;
}
void drive_present(Drive *d) { (void)d; }
void drive_calc_dispang(Drive *d) { (void)d; }
int drive_part_limit(const Drive *d) { (void)d; return 16; }
void drive_ghost_init(Drive *g, const Drive *p) { *g = *p; }
void drive_ghost_move(Drive *g, const Drive *p) { (void)g; (void)p; }
int drive_ghost_present(Drive *g) { (void)g; return -1; }
void drive_p2sync(Drive *p, Drive *g) { (void)p; (void)g; }
void drive_dummy_init(Drive *d, const Drive *s) { *d = *s; }

/* ---- camera.c: behind the car, or in it */
void camera_init(Camera *c) { memset(c, 0, sizeof *c); c->fade = -1; c->pers = 224; }
void camera_replay_setup(Camera *c, const CamDat *d, Drive *u) { (void)c; (void)d; (void)u; }
void camera_replay_keys(Camera *c, Drive *d, int a, int x) { (void)c; (void)d; (void)a; (void)x; }
void camera_pass(Camera *cam, Drive *d)
{
    static float yaw;
    const float a = pos / R, want = -a - 1.5707963f - steer * 0.05f;
    if (pass_no <= 1) yaw = want;
    while (yaw - want > 3.14159f) yaw -= TURN;
    while (want - yaw > 3.14159f) yaw += TURN;
    yaw += (want - yaw) * 0.25f;
    const float back = d->g1b ? 6.0f : 0.0f, up = d->g1b ? 2.1f : 1.1f, pitch = d->g1b ? 0.14f : 0.02f;
    const float s = sinf(yaw), c = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    const float f[3] = { -s, 0, c }, x = (R + side) * sinf(a) - f[0] * back, z = (R + side) * cosf(a) - f[2] * back, y = hill(a) + up;
    const float rgt[3] = { c, 0, s };
    const float m[3][3] = { { rgt[0] * 1.0625f, 0, rgt[2] * 1.0625f }, { f[0] * sp, cp, f[2] * sp }, { f[0] * cp, -sp, f[2] * cp } };
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) cam->view[4 * r + k] = fx_of(m[r][k]);
        cam->view[4 * r + 3] = fx_of(-(m[r][0] * x + m[r][1] * y + m[r][2] * z));
    }
    cam->sky[4] = (int)(fmodf(yaw / TURN * 1024.0f + 4096.0f, 1024.0f) * 65536.0f);
    const float roll = steer * 0.05f;
    cam->sky[0] = fx_of(cosf(roll)); cam->sky[1] = fx_of(sinf(roll));
}
void camera_sky_init(Camera *c, int k) { (void)c; (void)k; }
void camera_sky_pass(Camera *c, const Drive *d) { (void)c; (void)d; }

/* ---- opp.c: nine cars at their own speeds */
#define OTHERS 8
static float ow[OTHERS];
void opp_init(Opp *o) { memset(o, 0, sizeof *o); for (int k = 0; k < OTHERS; k++) ow[k] = 18.0f + 13.0f * (float)k; }
void opp_spawn(Opp *o, Drive *d) { (void)o; (void)d; }
void opp_move(Opp *o, Drive *d) { (void)o; (void)d; }
void opp_map(Opp *o, const Drive *d) { (void)o; (void)d; }
void opp_other_ctrl(Opp *o, Drive *d) { (void)o; (void)d; }
void opp_pass(Opp *o, Drive *d)
{
    (void)d;
    for (int k = 0; k < OTHERS; k++) {
        ow[k] += pass_no < 60 ? 0 : k == 7 ? -0.8f : 0.75f + 0.03f * (float)k;                       /* (the last one comes the other way) */
        put_car(o->car[k], ow[k], (float)(k % 3) * 3.0f - 3.0f, -(ow[k] / R) - 1.5707963f + (k == 7 ? 3.14159f : 0), k & 3);
        p32(o->car[k], 0x38, fx_of(fmodf(ow[k] / 0.3f, TURN)));
        o->car[k][0x5D] = (unsigned char)((pass_no + 40 * k) % 150 < 25);
    }
}
int opp_visible(const Opp *o, int k) { (void)o; return k < OTHERS; }

/* ---- spray.c, event.c: spectators by the road, a needle, the count-down */
void spray_init(Spray *s, unsigned e) { (void)s; (void)e; }
void spray_spawn(Spray *s, Drive *d, unsigned *r) { (void)s; (void)d; (void)r; }
void spray_spawn_car(Spray *s, const Phys *p, unsigned char *c, unsigned *r) { (void)s; (void)p; (void)c; (void)r; }
int spray_frame(Spray *s, const float v[12], const Course *o, int a, int b, SceneItem *q, int m) { (void)s; (void)v; (void)o; (void)a; (void)b; (void)q; (void)m; return 0; }
void ev_set_collision(Events *e, const Coli *c) { (void)e; (void)c; }
void ev_start(Events *e, int c, int g) { (void)c; (void)g; memset(&e->snd, 0, sizeof e->snd); }
int ev_part_sand(const Events *e) { (void)e; return -1; }
int ev_part_water(const Events *e) { (void)e; return -1; }
static int needle_part, man_part;
int ev_frame(Events *e, EvWorld *w, const unsigned char *b, int nb, SceneItem *out, int max)
{
    int n = 0;
    w->push_x = w->push_z = 0;
    for (int i = 0; i < nb; i++)
        for (int k = 0; k < 3 && n < max; k++) {
            const float a = ((float)b[i] + 0.3f * (float)k) * TURN / 128.0f, r = R + 9.0f + (float)(k & 1);
            Mat m;
            memcpy(m.m, w->view, sizeof m.m);
            m_translate(&m, r * sinf(a), hill(a) + 0.2f, r * cosf(a));
            if (!m_visible(&m, 1.0f)) continue;
            m_rot(&m, 1, -a - 1.57f);
            out[n].c = e->objects; out[n].part = man_part; out[n].clip = 0;
            memcpy(out[n++].m, m.m, sizeof m.m);
        }
    return n;
}
int ev_hud(Events *e, int rpm, int idx, int size, SceneItem *out, int max)
{
    (void)idx; (void)size; (void)max;
    Mat m;
    memset(&m, 0, sizeof m);
    m.m[0] = m.m[5] = m.m[10] = 1; m.m[11] = 0.5f;
    m_rot(&m, 2, 2.2f - (float)rpm / 65536.0f / 8000.0f * 4.4f);
    m_scale(&m, 1 / 16.0f, 1 / 16.0f, 1 / 16.0f);
    m.m[3] += -124.0f * 0.5f / 224.0f; m.m[7] += -72.0f * 0.5f / 224.0f;
    out[0].c = e->objects; out[0].part = needle_part; out[0].clip = 0;
    memcpy(out[0].m, m.m, sizeof m.m);
    return 1;
}

/* ---- hudgen.c: a few words */
static void words(HudGen *h, int page, int c, int r, int pal, const char *s)
{
    for (; *s; s++, c++) h->w[page * 0x1000 + r * 64 + c] = *s == ' ' ? 0 : (unsigned short)(pal << 12 | (*s - 32) * 2);
}
int hudgen_load(HudGen *h, const char *p, int g, int c) { (void)p; (void)g; (void)c; memset(h, 0, sizeof *h); h->bgon = 0x1C; return 0; }
void hudgen_pass(HudGen *h, Drive *d, unsigned f)
{
    char t[40];
    (void)d;
    snprintf(t, sizeof t, "TIME %02d'%02d\"%02d", (int)(f / 1800), (int)(f / 30 % 60), (int)(f % 30 * 100 / 30));
    words(h, 0, 2, 1, 0, t); words(h, 0, 30, 1, 1, "POSITION 7/15");
    snprintf(t, sizeof t, "%3d KM/H", (int)(speed * 108)); words(h, 0, 33, 25, 0, t);
    words(h, 0, 17, 5, 2, f / 60 & 1 ? "CHECK POINT" : "           ");
}
void hudgen_ta_init(HudGen *h, const Drive *d) { (void)h; (void)d; }
void hudgen_replay_init(HudGen *h, const Drive *d) { (void)h; (void)d; }
void sndev_init(SndEv *s) { (void)s; }

/* ---- the unattended tests' helpers */
int devauto_pilot_mode, devauto_turbo, devauto_race_shots;
void devauto_pilot_init(DevPilot *p, const Phys *ph, int c) { (void)p; (void)ph; (void)c; }
void devauto_pilot(DevPilot *p, const unsigned char *c, DriveIn *in) { (void)p; (void)c; (void)in; }
void devauto_cheats(Drive *d) { (void)d; }
void devauto_shot(const char *b, const char *n) { (void)b; (void)n; }

static unsigned int __attribute__((aligned(16))) list[4096];
int main(void)
{
    static Course objects;
    static CarData cars;
    static Events events;
    static Hud hud;
    static PlayAssets as;
    static PlayCfg pc;
    int draw_off = 0;
    FILE *f;
    scePowerSetClockFrequency(333, 333, 166);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
    sceGuDispBuffer(480, 272, (void *)(512 * 272 * 4), 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuFinish();
    sceGuSync(0, 0);
    sceGuDisplay(GU_TRUE);
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    if (rcp_load(&objects, SEGA_BASE "/course/object.rcp")) pspDebugScreenPrintf("no objects\n");
    as.objects = &objects; as.cars = &cars; as.events = &events; as.hud = &hud; as.gu_list = list;
    as.cars_ok = cars_load(&cars, SEGA_BASE "/course/cars.dat") == 0;
    as.hud_ok = hud_load(&hud, SEGA_BASE "/course/hud.dat") == 0;
    as.events_ok = 1; events.objects = &objects;
    f = fopen(SEGA_BASE "/course/test_parts.txt", "r");
    if (f) { (void)!fscanf(f, "%d %d", &needle_part, &man_part); fclose(f); }
    pc.game_type = 0; pc.view = 2; pc.from_menu = 1; pc.hold = -1; pc.padrow = 1;
    for (int n = 1;; n++) {
        PlayOut out;
        memset(&out, 0, sizeof out);
        play_run(&pc, &as, SEGA_BASE, &out, &draw_off);
        for (int i = 0; i < (out.retire == 2 ? 20 : 120); i++) {                                     /* a page as the menus make theirs: is the display theirs again? */
            struct V { unsigned c; float x, y, z; } *q;
            sceGuStart(GU_DIRECT, list);
            sceGuDrawBuffer(GU_PSM_8888, (void *)(unsigned long)draw_off, 512);
            sceGuClearColor(0xFF402010);
            sceGuClear(GU_COLOR_BUFFER_BIT);
            sceGuDisable(GU_TEXTURE_2D);
            sceGuShadeModel(GU_SMOOTH);
            q = sceGuGetMemory(4 * sizeof *q);
            for (int k = 0; k < 4; k++) { q[k].c = k & 1 ? 0xFF20C0FF : 0xFFFF4020; q[k].x = k & 1 ? 440 : 40; q[k].y = k & 2 ? 232 : 40; q[k].z = 0; }
            sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, q);
            sceGuFinish();
            sceGuSync(0, 0);
            pspDebugScreenSetBase((void *)(0x44000000 + draw_off));
            pspDebugScreenSetXY(12, 4);
            pspDebugScreenPrintf("race %d left: %s", n, out.retire == 2 ? "RESTART" : out.retire == 1 ? "MAIN MENU" : "end");
            sceDisplayWaitVblankStart();
            sceGuSwapBuffers();
            draw_off ^= 512 * 272 * 4;
        }
    }
}
