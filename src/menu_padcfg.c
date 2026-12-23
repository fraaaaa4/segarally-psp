#include <string.h>
#include "menu_padcfg.h"

unsigned char padcfg_act[PC_TYPES][PC_NBTN];
const char *const padcfg_act_name[PC_NACT] = { "NOT USED", "BRAKE", "ACCEL", "SHIFT UP", "SHIFT DOWN", "CHANGE VIEW", "LIGHTS" };
const char *const padcfg_btn_name[PC_NBTN] = { "L", "D-PAD UP", "D-PAD DOWN", "TRIANGLE", "R", "CIRCLE", "CROSS", "SQUARE" };

/* the Saturn pad bits the PSP buttons stand for in the race (play.c sat_word): L 0x008, up 0x1000, down 0x2000, Triangle = X 0x040, R 0x080, Circle = C 0x200, Cross = B 0x100, Square = A 0x400 */
static const unsigned short sat_bits[PC_NBTN] = { 0x008, 0x1000, 0x2000, 0x040, 0x080, 0x200, 0x100, 0x400 };

unsigned padcfg_sat_mask(int button) { return sat_bits[button]; }

static void __attribute__((constructor)) padcfg_init(void)
{
    memset(padcfg_act, 0, sizeof padcfg_act);
    /* A: L brake, R accelerate, Triangle shift up, Cross shift down, Circle change view, Square the lights at night */
    padcfg_act[0][PCB_L] = PC_BRAKE; padcfg_act[0][PCB_SQUARE] = PC_LIGHTS; padcfg_act[0][PCB_R] = PC_ACCEL;
    padcfg_act[0][PCB_TRIANGLE] = PC_SHIFT_UP; padcfg_act[0][PCB_CROSS] = PC_SHIFT_DOWN; padcfg_act[0][PCB_CIRCLE] = PC_VIEW;
    /* B: L shift down, R shift up, Square brake, Cross accelerate, Triangle change view, Circle the lights at night */
    padcfg_act[1][PCB_L] = PC_SHIFT_DOWN; padcfg_act[1][PCB_R] = PC_SHIFT_UP; padcfg_act[1][PCB_SQUARE] = PC_BRAKE; padcfg_act[1][PCB_CIRCLE] = PC_LIGHTS;
    padcfg_act[1][PCB_CROSS] = PC_ACCEL; padcfg_act[1][PCB_TRIANGLE] = PC_VIEW;
    padcfg_act[0][PCB_UP] = padcfg_act[1][PCB_UP] = PC_LIGHTS;  /* the D-pad's UP: always */
}

void padcfg_rows(int type, unsigned short row[7])
{
    int k;
    if (type < 0 || type >= PC_TYPES) type = 0;
    memset(row, 0, 7 * sizeof row[0]);
    for (k = 0; k < PC_NBTN; k++) {
        switch (padcfg_act[type][k]) {
        case PC_ACCEL: row[0] |= sat_bits[k]; break;
        case PC_BRAKE: row[1] |= sat_bits[k]; break;
        case PC_SHIFT_UP: row[2] |= sat_bits[k]; break;
        case PC_SHIFT_DOWN: row[3] |= sat_bits[k]; break;
        case PC_VIEW: row[4] |= sat_bits[k]; break;
        default: break;
        }
    }
}

unsigned padcfg_lights(int type)                            /* the buttons that switch the lights */
{
    unsigned m = 0;
    int k;
    if (type < 0 || type >= PC_TYPES) type = 0;
    for (k = 0; k < PC_NBTN; k++) if (padcfg_act[type][k] == PC_LIGHTS) m |= sat_bits[k];
    return m;
}
