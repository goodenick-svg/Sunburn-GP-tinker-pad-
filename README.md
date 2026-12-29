# Sunburn GP for Tinker Pad

An 80s-style superbike race against the clock, ported from the browser game Sunburn GP to the
Tinker Pad handheld (480 x 320 screen, joystick, SET and RST buttons).

Race through five stages (Desert, Canyon, Coast, Night and Alps), pass the rival riders, and reach
each check point before the time runs out.

**Status:** tested and working on a Tinker Pad with an RP2350 board, using the firmware file in this repo.

## Play it

### Put it on the board

You need [`firmware/sunburn_gp_rp2350.uf2`](firmware/sunburn_gp_rp2350.uf2). Nothing has to be built.

1. Unplug the board. Hold **BOOT** while you plug it into the computer, then let go.
2. A USB drive named `RP2350` appears.
3. Drag `sunburn_gp_rp2350.uf2` onto the drive. The board restarts and the game begins.

To go back to another game, flash its `.uf2` the same way.

> This firmware is for RP2350 boards only. If the drive is named `RPI-RP2`, the board is an RP2040
> and this file will not run on it. You would need to build an RP2040 version from the source.

### Controls

| Control | What it does |
| --- | --- |
| LEFT / RIGHT | Steer. On the title screen, switch between EASY and NORMAL |
| DOWN | Brake (the throttle is automatic) |
| MID | Start, or carry on when paused |
| SET | Pause, or carry on |
| RST | Back to the title screen |

### How it works

- You start with 52 seconds. Each check point adds more time.
- EASY gives you 12 extra seconds at the start, 8 more at each check point, and 50 rivals instead of 90.
- Running wide slows you down, and hitting something at the roadside makes you crash. Running into the
  back of a rival costs you speed.
- Finishing all five stages earns 10,000 points for each whole second left on the clock.
- The top score is kept until the board is powered off.

### Screen problems

Hold **MID** while powering on to show a display test (colour bands and a white border) instead of the game.
Reset or unplug the board to leave it.

## What's in the repo

| Path | Contents |
| --- | --- |
| `firmware/sunburn_gp_rp2350.uf2` | Ready-to-flash firmware for RP2350 boards |
| `src/game.c` | The game: track, physics, rivals, scoring and drawing |
| `src/main.c` | Start-up, the main loop and sending the picture to the screen |
| `src/sunburn_art.h` | Sprites and colour palette, converted from the browser game |
| `LICENSE` | MIT licence from the `tinker_pad` starter kit |

## Change it

The source here is not a complete project by itself. It replaces files in the `tinker_pad` starter kit,
which supplies the screen, input and LED drivers, the font and the CMake build files.

1. Get the `release` branch of `tinker_pad`.
2. Copy the three files in `src/` over the ones there.
3. Build with CMake, following the `tinker_pad` instructions.

The easy things to change are at the top of `src/game.c`: the time on the clock, the number of rivals and
the top speed shown. The stage colours are in the `STAGES` table just below.

`main.c` differs from the starter kit's version: it sends only the parts of the screen that changed, and
catches up on missed ticks so the race runs at true speed.

## Licence

`tinker_pad` is MIT licensed, copyright 2026 Kumar Bala. See [LICENSE](LICENSE).
