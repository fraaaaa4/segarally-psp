# The race on the PSP's screen

How a race is painted since version 1.10. The game's rules are untouched: `drive.c`, `camera.c`, `opp.c` and the rest still run 30 times a second, pass by pass, as on the Saturn.

| | |
|---|---|
| `src/race_gfx.c`, `race_gfx.h` | the picture: display, models, sky, text layers, lamps, pace |
| `src/race_vfpu.S` | its two hot loops on the vector unit: a model's corners into the camera's space, the lamps' light on points |
| `src/race_lamps.c`, `race_lamps.h` | the lamps' light in C, and the numbers both versions take |
| `src/race_menu.c`, `race_menu.h` | the pause menu and the player's choices (`data/psp.cfg`) |
| `src/race_art.bin`, `race_art.h`, `race_art.S` | the menu's pictures and letters, made by `tools/make_race_art.py` |
| `src/lines.h` | two instructions of the data cache |
| `src/play.c` | the race loop: fills an `RgPass` each pass and asks for one or two pictures of it |
| `tests/psp/` | a race without the game: a stand-in car on a ring road made by a script |

The menus still use `render.c`.

## 60 pictures from 30 passes

`play.c` describes each pass as a list of models with their matrices. `rg_pass_done` finds each model again in the pass before: a car's parts by a number (`RG_KEY`), everything else by its
place, had it stood still or moved with the camera. `rg_draw(0.5)` paints the picture between the two passes, `rg_draw(1)` the pass itself. A model that turned a long way in one pass, such as a wheel, gets only its place in
between. When the camera jumps, nothing is mixed.

`rg_pass_time` watches the pace. When pictures come late for two seconds a pass gets one picture, 30 a second, until there is time for two again. FRAME RATE 30 in the pause menu keeps it there.

## The picture

- Three buffers of 480 x 272 dots, 16 bits each. The chip paints one while the CPU prepares the next, and nothing is copied.
- **WIDE** shows more to the left and right than the original (square dots); **STRETCHED** pulls the original's view to the screen's width.
- The course's and the objects' textures are copied into the chip's own memory at the start of a race, as far as they fit.
- The painter's order is the original's: a depth for each polygon by its own rule, 1/32 m fine, sorted in two passes of seven bits.
- Each polygon becomes a strip of four corners in cached memory, and the chip's list is written word by word (`emit`), not through pspgu.
- A polygon that reaches behind the camera or far out of the picture is cut to size (`cut_quad`): the chip leaves out a triangle with a corner more than 2048 dots from the middle.
- Near polygons grow by about half a dot to every side (`grow`). The Saturn's chip closes the seams of the land with its thick lines; here single dots of the sky would show.
- The text layers are put together once a pass at their own 352 x 224 dots, then brought to the screen through the chip's filter, only where there is something.

## Fades

- Between 200 and 255 m, where the painter's order ends, polygons fade into the sky.
- A block of the course that comes into the list more than 50 m away grows out of the distance over 14 passes. Models do the same beyond 60 m.
- **DRAW DISTANCE LONG** draws all the blocks the course's own lists name (up to 2600 polygons). ORIGINAL stops at 1500, as the Saturn had to. The game's rules see the original's list either way.

## The hour and the lamps

DAWN, SUNSET and NIGHT change the palettes of the course, the cars and the sky (`tones`), not the text.

At night the player's lamps light what they reach. The light is worked out at points in the car's space (`race_lamps.h`): two dipped beams, what spills to the sides, the tail lamps' red. A large polygon near the
beams is divided, so that the light can change across it. The chip multiplies the daylight texture by it, with dithering. About two in three of the other cars drive with their lamps lit, drawn anew each race; their light on the road is one
additive strip. Brake lights glow when a car brakes. Where the lamps are is measured on the models: the brake lights are a part of their own.

## The pause menu

It follows the game's selection screens. The blue backdrop is the game's own, unpacked from `data/menu/SCRL_SLT.DAT.raw` when a race starts (`backdrop_load`; plain squares when the file is not there). The title, the name
plates and the letters are drawn by `tools/make_race_art.py` from a free font. The backdrop thins out over the race on the rows that change the picture.

## Speed

At the start the vector routines are tried against the C ones, and the C ones stay if they disagree (SELECT shows `vfpu 1` or `0`). In a cost simulator (not a real PSP) the race with the real
data, sound left out, takes at most about 3.2 million of the 5.5 million cycles a picture has at 60 a second by day. The fullest stretch of the four courses has 1100 polygons.

`data/perf.txt` is now written only if there is a file `data/dbglog`: a write to the memory stick stops a race for a moment.

## The test without the game

```bash
python tests/psp/make_data.py build-test/data
psp-cmake -S tests/psp -B build-test -DSEGA_BASE=ms0:/PSP/GAME/RALLY/data && make -C build-test
```

It runs the real `play.c`, `race_gfx.c` and `race_menu.c`, with stand-ins for the driving, the camera, the other cars and the text. It shows what the PSP's side does, and nothing about the game's rules or its data.
