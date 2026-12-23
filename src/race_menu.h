/* Sega Rally PSP - the race's pause menu and the player's choices for the PSP (data/psp.cfg) */
#ifndef RACE_MENU_H
#define RACE_MENU_H

typedef struct {
    int pedals;                         /* a type of menu_padcfg.h chosen in the pause, not yet handed to the options' KEY CONFIG (menu_host.c pad_sync); -1: none */
    int keyrow;                         /* what KEY CONFIG said when that was chosen */
} RaceCfg;
extern RaceCfg race_cfg;

void race_cfg_load(const char *base);   /* rg_set too */
void race_cfg_save(void);

enum { RM_NONE, RM_CONTINUE, RM_RESTART, RM_LEAVE };
void race_menu_open(int padrow);
int  race_menu_keys(unsigned pressed);  /* PSP_CTRL_ bits, new ones only; what was chosen */
void race_menu_draw(void);              /* over the picture (rg_draw's `over`) */
int  race_pad_row(int keyrow);          /* the type of buttons that counts */

#endif
