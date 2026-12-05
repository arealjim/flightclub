# Flight Club for Playdate

A port of Dan Burton's *Flight Club*, the arcade cross-country gliding game, to the
[Playdate](https://play.date). Ride thermals up to cloudbase, then race nine AI pilots
(paragliders, hang gliders and sailplanes) round a 49 km triangle.

The game is written in C against the Playdate C API. Each frame is software 3D, about 200 to
340 depth-sorted, dithered polygons and lines, on top of a thermal and AI model ticking 30
times a second. C leaves headroom for that on the Playdate's 168 MHz CPU; Lua would not.

**Download:** [`dist/FlightClub.pdx.zip`](dist/FlightClub.pdx.zip). Unzip it, then sideload the
`.pdx` at [play.date/account/sideload](https://play.date/account/sideload), or open it in the
Playdate Simulator.

## How to play

You launch at 1,100 m, a little below cloudbase (1,500 m), and glide toward the first turn point.
Every cumulus cloud is fed by a thermal, a column of rising air under it, leaning downwind. Fly
into one and the vario beeps; circle to stay in it and climb back to cloudbase. Then push on to
the next cloud. Round each turn point by flying into its sector (the orange triangle in the
original, a black one here), and cross the finish line back at the start.

Clouds grow, mature and decay. A dying cloud's thermal weakens and then turns to sink, so don't
stay too long.

| control | does |
|---|---|
| d-pad left / right | bank while held |
| crank | set a bank and keep it: a quarter turn is a full bank. Good for circling in a thermal |
| d-pad up / down | fast speed / best-glide speed (the two points on your polar) |
| A | change camera: chase, pilot, plan (a map from above), gaggle (watch the AI) |
| B (hold) | time runs 4× faster |
| menu | camera, vario sound on/off, new flight |

The HUD shows distance flown along the course, height, flight time, your place in the race and
the speed setting. The vario bar on the right shows climb in m/s. Bottom left, the compass needle
is your heading and the black dot is the bearing to the next turn point. The bar beside it shows
your bank.

Wings: the **paraglider** turns tightest but is slow (7:1 glide), the **hang glider** sits in
the middle (8:1), and the **sailplane** is fast and flat (12:1) but turns wide.

## Building

You need the [Playdate SDK](https://play.date/dev/) (tested with 3.1.2).

```sh
cd playdate
make            # simulator + device build -> FlightClub.pdx
make test       # model tests on the host; no SDK needed
```

`tests/frame_dump.c` runs the real game code against a stand-in Playdate API and writes frames
as PNG, for checking rendering without the Simulator. It also generates the launcher art
(`frame_dump --art Source/images`). Build line:

```sh
cc -O2 -std=c11 -Wno-typedef-redefinition -DTARGET_EXTENSION=1 -I $PLAYDATE_SDK_PATH/C_API \
   -o frame_dump tests/frame_dump.c src/main.c src/render.c src/sim.c -lz -lm
./frame_dump /tmp/frames "w30 A w90 sflying hR10 w30 sturning"
```

## Layout

| file | what |
|---|---|
| `src/sim.c` | the world model: task, thermal triggers, cloud life cycle, glider physics, AI pilots. No Playdate dependency |
| `src/render.c` | camera, flat-shaded 1-bit 3D with ordered dither, painter's algorithm |
| `src/main.c` | game states, controls, HUD, vario sound, system menu |
| `tests/sim_test.c` | thermals exist, AI pilots climb and finish, determinism, glide ratio, turn direction |
| `tests/frame_dump.c` | headless frame renderer and launcher-art generator |

## Faithful to the original, and where it isn't

`sim.c` follows the Java classes method by method (`Cloud`, `Trigger`, `Glider`, `GliderAI`,
`MovementManager`, `TurnPoint`…), keeps the original units (1 unit = 0.5 km; one model second
= 30 s of flying, so a 4-minute race is a 2-hour flight), and uses the default task: the
triangle, the hexagonal "flatland" thermal field, the two roads and a 0.1 wind.

The changes are marked `PORT CHANGE` in the source:

- **AI pilots search nearer.** The original would pick any cloud within its full glide, so
  pilots often arrived at the ground. Here they keep half their height in reserve, widen the
  search when nothing lies on track, and stop to circle when they fly into strong lift. Without
  this, most AI pilots landed within two minutes.
- **The finish time is stamped once.** The original re-stamped it every tick while the glider
  was in the finish sector.
- **The chase camera looks less steeply down**, so the clouds stay in view on a 400×240 screen,
  and gliders are drawn 1.6× larger so they read in 1-bit.
- Network play, the task designer, the balloon and hills are not ported. Hill lift was a stub
  in v3.02 anyway.

## Credits and license

*Flight Club* was written by the late **Dan Burton** (2001–2003). The networking code and
the paraglider and pilot shapes are by **Artem Nikulchev**. The game was resurrected by
**Wingman4l7** at [github.com/Wingman4l7/flightclub](https://github.com/Wingman4l7/flightclub).
Dan released the source under the GNU General Public License v2, and this port is GPL v2 too
(see `COPYING`).

The Playdate SDK is not included and is not needed to read or test the model. Playdate is a
trademark of Panic Inc.; this is an unofficial fan port.

Made with help from Claude.
