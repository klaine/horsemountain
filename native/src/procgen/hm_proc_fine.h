#ifndef HM_PROC_FINE_H
#define HM_PROC_FINE_H

#include <stdint.h>

/*
 * The land about the pistes at twice the points: what its slice holds at four metres, laid on a smooth curve through them at two, and
 * its steep faces carved finer than four metres can hold (beds, chutes, ribs, and teeth along the crests). Worked out as the game is
 * opened, the same in the browser (through WebAssembly) and here, so that nothing more is fetched for it.
 *
 * `in`: nx by nz heights, NaN where there is no land; (x0, z0) and `cell` where they lie in the world. `held`: as many, 1 where the
 * land is to be left as it is (the pistes' own snow at a metre). `deeper`: how many metres more snow lies over it, filling its hollows.
 * `out`: (2 nx - 1) by (2 nz - 1).
 */
void hm_proc_fine_land(const float *in, const uint8_t *held, int nx, int nz, float x0, float z0, float cell, float deeper, float *out);

/*
 * A surveyed land at half its step, its rock broken as such rock is between points so far apart: blocks, ledges and notched crests, on
 * steep ground and along sharp crests only (asked, of the Lyngen Alps: "bring back some more lifelikeness then to the 4m area with the
 * smoothed peaks"). `held`: as above, or none (NULL): then the land is a tile of a larger, broken alike wherever two of them meet but for
 * its two outermost points. `out`: (2 nx - 1) by (2 nz - 1).
 */
void hm_proc_fine_rock(const float *in, const uint8_t *held, int nx, int nz, float x0, float z0, float cell, float *out);

#endif
