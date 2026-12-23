/* Sega Rally PSP - what a car's lamps throw on the road at night (race_gfx.c).
 *
 * The light is worked out in the car's own space: x to the side, y the height above the ground, z the way before the nose.  Two dipped beams that widen with the way, soft at their sides and
 * cut off above, what spills to the sides near the car, and the tail lamps' red behind it.  The numbers below are what rv_glow (race_vfpu.S) takes; lamps_c is the same in C. */
#ifndef RACE_LAMPS_H
#define RACE_LAMPS_H

typedef struct { float nose, tail, ground, headx, heady, tailx, taily, dir; } Lamp;     /* where a car's lamps are (its model's units); dir: 1 = z runs forwards */

#define LAMP_REACH 80.0f
#define LAMP_SOME (1u << 13)            /* the point gets some light */
#define LAMP_NOT_BEAMS 0xFFu            /* bits that say where a point lies about the beams ... */
#define LAMP_NOT_TAIL 0x1F00u           /* ... and about the tail lamps: a polygon with one of them common to its corners gets nothing */
typedef struct { float k[88] __attribute__((aligned(16))); unsigned dark; } Glow;

/* m: the car's space to the camera's; hour: the light of the hour (1 = day) for red, green, blue */
void glow_set(Glow *g, const float *m, const Lamp *l, int lit, float brake, const float hour[3]);
void lamps_c(const float *in, unsigned *out, int fours, const float *k);
#endif
