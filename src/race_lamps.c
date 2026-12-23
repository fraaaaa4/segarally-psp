/* Sega Rally PSP - the lamps' light, see race_lamps.h */
#include <string.h>
#include "race_lamps.h"

void glow_set(Glow *g, const float *m, const Lamp *l, int lit, float brake, const float hour[3])
{
    float *k = g->k;
    const float s = 127.5f, red = (lit ? 0.55f : 0.0f) + 1.1f * brake;
    const int no_red = !lit && brake < 0.05f;
    const float a[28] = { 0.95f, 0.31f, l->headx, 1.45f, 1 / 38.0f, -0.35f, 0.75f, 0.055f, LAMP_REACH / 40.0f, -1 / 40.0f, 0.3f, 0.14f, 2.6f, 0.42f, 0.42f, 0.3f,
                          0.5f, 0.25f, 1 / 26.0f, 2.9f, l->tail - l->nose, 1.25f, 0.35f, 1 / 8.0f, 0.4f, -0.4f, -0.3f, 0.17f };
    const float b[16] = { lit ? 1.0f : 0.0f, red, (float)LAMP_SOME, 0.012f, hour[0] * s + 0.5f, hour[1] * s + 0.5f, hour[2] * s + 0.5f, 0, s, 0.93f * s, 0.765f * s, 0, s, 0.07f * s, 0.05f * s, 0 };
    const float c[16] = { -0.4f, LAMP_REACH, 3.6f, -3.6f, -0.3f, 8.0f, no_red ? 1e9f : 0.46f, (float)((lit ? 0 : 1 << 4) | (no_red ? 1 << 12 : 0)), 1, 2, 4, 8, 256, 512, 1024, 2048 };
    memset(k, 0, sizeof g->k);
    memcpy(k, a, sizeof a);
    memcpy(k + 32, b, sizeof b);
    memcpy(k + 72, c, sizeof c);
    for (int i = 0; i < 3; i++) {                   /* the matrix turned round: its rows are at right angles, each of its own length (the view is a little wider than high) */
        float t = 0, dir = i == 1 ? 1.0f : l->dir;
        for (int r = 0; r < 3; r++) {
            const float *w = m + 4 * r;
            float v = dir * w[i] / (w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            k[48 + 4 * i + r] = v;
            t -= v * w[3];
        }
        k[51 + 4 * i] = t - (i == 1 ? l->ground : i == 2 ? l->nose : 0.0f);
    }
    g->dark = (unsigned)b[4] | (unsigned)b[5] << 8 | (unsigned)b[6] << 16;
}

static float in01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

void lamps_c(const float *in, unsigned *out, int fours, const float *k)
{
    for (; fours > 0; fours--, in += 16, out += 8)
        for (int i = 0; i < 4; i++) {
            const float *p = in + 4 * i, *c = k + 72;
            float q[3], beam = 0, red = 0;
            for (int j = 0; j < 3; j++) q[j] = k[48 + 4 * j] * p[0] + k[49 + 4 * j] * p[1] + k[50 + 4 * j] * p[2] + k[51 + 4 * j];
            const float x = q[0], h = q[1], d = q[2], e = k[20] - d, wide = k[12] + k[13] * d;
            unsigned where = (unsigned)c[7];
            where |= d < c[0] ? 1u : 0u; where |= d > c[1] ? 2u : 0u; where |= x > wide ? 4u : 0u; where |= x < -wide ? 8u : 0u;
            where |= e < c[4] ? 256u : 0u; where |= e > c[5] ? 512u : 0u; where |= x > c[2] ? 1024u : 0u; where |= x < c[3] ? 2048u : 0u; where |= h > c[6] ? 4096u : 0u;
            if (d >= k[25] && d < LAMP_REACH) {
                float w = 1 / (k[0] + k[1] * d), l = (x + k[2]) * w, r = (x - k[2]) * w, up = h + k[5] > 0 ? (h + k[5]) / (k[6] + k[7] * d) : 0, way = d * k[4], u;
                l = in01(1 - l * l); r = in01(1 - r * r);
                beam = (l * l + r * r) * in01(k[10] + k[11] * d) * in01(k[8] + k[9] * d) * k[3] / ((1 + way * way) * (1 + up * up));
                u = x / wide;
                u = in01(1 - u * u);
                beam += u * u * in01(1 - k[18] * d) * in01(k[16] + k[17] * d) * k[14] / (1 + (h - k[15] > 0 ? h - k[15] : 0));
                beam *= k[32];
            }
            if (e >= k[26]) {
                float u = x / (k[21] + k[22] * e), f = in01(1 - k[23] * e), t = k[24] - (h > 0 ? h : 0);
                if (t > 0) red = in01(1 - u * u) * f * f * t * k[33];
            }
            float sum = beam + red, s = 1 - k[27] * (sum < k[19] ? sum : k[19]);
            unsigned col = 0;
            for (int j = 0; j < 3; j++) {
                float v = k[36 + j] + (k[40 + j] * beam + k[44 + j] * red) * s;
                col |= (unsigned)(v > 255 ? 255 : v) << (8 * j);
            }
            out[i] = col;
            out[4 + i] = where + (sum >= k[35] ? LAMP_SOME : 0);
        }
}
