/* Sega Rally PSP - the race's picture on the PSP's graphics chip.
 *
 * play.c runs the game 30 times a second, as the original does, and describes each pass here: models with their matrices (as scene_draw takes them), the sky, the text layers, the cars whose
 * lamps shine.  rg_draw() paints a picture at any time between the last pass and this one, so 60 pictures a second need no change to the game's rules.  Three buffers of 16 bits a dot, the whole
 * screen, no copy; the chip paints one picture while the CPU prepares the next.  See docs/PSP_RACE.md. */
#ifndef RACE_GFX_H
#define RACE_GFX_H
#include "render.h"
#include "car.h"
#include "hud.h"

#define RG_ITEMS 512
#define RG_CARS 16

#define RG_KEY(car, n) (1 + (car) * 32 + ((n) & 31))

typedef struct {                        /* a car as the lamps see it */
    float m[12];                        /* its space to the camera's */
    int type, brake, lit, own, who;     /* who: the same number every pass */
    int seen;                           /* its body is drawn (not from the driver's seat): so are its lamps */
} RgCar;

typedef struct {
    SceneItem item[RG_ITEMS + 8];
    int n, nworld;                      /* items; from nworld on: the needle and the count-down, painted flat over the rest */
    short key[RG_ITEMS + 8];            /* RG_KEY(car, n): the car's n-th model, so that it is found again in the next pass; 0: found by its place */
    short from[RG_ITEMS + 8];           /* rg_pass_done: the same model in the last pass, or -1 */
    unsigned char age[RG_ITEMS + 8];    /* passes since it came into sight in the distance (kGrown: whole) */
    float view[12];
    int pers;                           /* the perspective distance (224 in a race) */
    int sky_mx, sky_a, sky_b;           /* the sky's rotation parameters (camera.c) */
    int have_view, have_sky, cut;       /* cut: the camera jumped, nothing in between */
    int fade;                           /* the VDP2's colour offset, -255 .. 255 */
    RgCar car[RG_CARS];
    int ncars;
} RgPass;

typedef struct {                        /* what the player chose (race_menu.c) */
    int time;                           /* 0 day, 1 dawn, 2 sunset, 3 night */
    int lamps;                          /* the player's own, at night */
    int half;                           /* 30 pictures a second */
    int stretch;                        /* the original's view pulled to the screen's width; else the view is wider */
    int longer;                         /* the course as far as the time allows, not only as far as the Saturn could */
} RgSet;
extern RgSet rg_set;

typedef struct {                        /* numbers for SELECT */
    float cpu_ms, wait_ms, ge_ms;       /* of a picture: making it, waiting for the chip, the chip's own time */
    float game_ms, busy_ms;             /* of a pass: the game, and all the work (averages) */
    int pictures, late, polys, draws, vec, half;
    unsigned vram_free;
} RgStats;
extern RgStats rg_stats;

void rg_open(const Course *course, const Course *objects, const CarData *cars, const Sky *sky, const Hud *hud, const HudEnd *end);
void rg_close(int draw_off);            /* back to the menus' display: two buffers of 512 x 272 x 4, `draw_off` the one drawn next */

RgPass *rg_pass(void);                  /* the pass to fill; the one before becomes the last */
void rg_pass_done(void);
/* the text layers of this pass (hud_draw's and hud_draw_end's parameters; NULL: that layer is off) */
void rg_hud(const unsigned short *nt2, const unsigned short *nt3a, const unsigned short *nt3b, const int scr[4], const unsigned *nt0, int scx0, int scy0);

/* Paints the picture `t` of the way from the last pass to this one (0 < t <= 1), over it what `over` paints, and hands it to the chip.  `fields`: display fields after the last picture it is due. */
void rg_draw(float t, int fields, void (*over)(void));
int  rg_sixty(void);                    /* are there two pictures a pass now? */
void rg_pass_time(void);                /* once a pass: decides that */
void rg_finish(void);                   /* waits until everything handed over is on the screen */

/* for what is painted over the picture (race_menu.c): dots of the 480 x 272 screen */
typedef struct { float x0, y0, x1, y1; unsigned top, bottom; } RgBox;               /* colours ABGR; the alpha counts */
void rg_boxes(const RgBox *b, int n);
typedef struct { float x, y, w, h, u, v, uw, vh; } RgGlyph;                         /* where on the screen; where in the texture */
void rg_picture(const RgGlyph *g, int n, const void *tex, int tw, int th, const void *clut, unsigned light);     /* tex: 8 bits a dot, clut: 256 colours of 8888, light: every dot times this */
void rg_text(const char *line, int row); /* a line of the numbers page ... */
void rg_text_rows(int n);               /* ... and how many are shown */

#endif
