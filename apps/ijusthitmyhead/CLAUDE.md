# I Just Hit My Head

A first-person dream-wandering game (citro3d for the world, citro2d for the bottom screen). Toolchain, build pipeline, RSF rules
and general 3DS gotchas are in the workspace `CLAUDE.md` (`C:\Users\Jackson\3ds\CLAUDE.md`). This file is only about this app.

- **Build:** `/c/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/ijusthitmyhead && make cia"` →
  `ijusthitmyhead.3dsx` and `ijusthitmyhead.cia` in this folder. The user can also double-click `build_cia.bat` (from a terminal:
  `./build_cia.bat nopause`). UniqueId **0xFA6E2**, product code CTR-H-IJHH, RSF title `HITHEAD` (never change the UniqueId:
  installs would stop overwriting).
- **Test in Azahar** with the workspace's `tools/emu.ps1` (see the workspace CLAUDE.md). Prefer **quiet testing** (the user
  works on the same PC): `-Action quiet -App ijusthitmyhead -Rom <full .3dsx path> -Script <script> -Out <folder>`. The game
  plays `sdmc:/3ds/ijusthitmyhead/autotest.txt` instead of the buttons (`source/input.c`, added 2026-12-07 from Crappy
  Crafty's; commands at its top: wait, hold, circle, tp X Z [YAW], shot, log), writes BMP shots from its framebuffers, logs
  "end" when the script is done and carries on with nothing pressed (never quits). Opening the game starts in
  `first_dream` on its start tiles; `tp` then moves you (the garden's stranger is at cell 19, 12: `tp 18.3 12.5 1.5708`
  faces him from 1.2 tiles). To test a dream change, edit the romfs file, build, run, then put it back with `cp` + `touch`
  (see the workspace gotcha). The old visible actions (hold keys) are only roughly timed.
- **Keep this file up to date** in the same change that alters behaviour, tuning, file formats, art or plans.

## Concept (the user's idea, 2026-12-06)
- A surreal first-person dream game in the spirit of LSD: Dream Emulator. Take only the genre and mechanics (wander strange places,
  touch things to fall into another dream, a mood chart that shapes later dreams). Every dream, piece of art, sound and name is our own.
  The title is the premise: you hit your head, and these are the dreams.
- **Look and feel direction (the user, 2026-12-06):** move toward **surrealism** in both the GUI and the worlds, and after that
  some **weirdcore** (the angel / watching-eyes imagery it often uses). Both come *after* fixes and after settling how things
  should look first; surrealism leads, weirdcore is secondary to it. Keep it in mind when making new dreams, art and HUD pieces.
- **Building approach (agreed):** no 3D modelling. Dreams are commented text grid maps in `romfs/dreams/` (the user prefers content in
  text files), and all art is 2D PNGs: wall/floor textures and standing "billboard" objects that always face you.
- **Phases** (ship each separately, test on hardware between them):
  1. *(done)* walk one dream built from a text map: textures, per-vertex fog, stereoscopic 3D. Checked in Azahar and **on the
     user's 3DS** (2026-12-06): the 3D slider "works amazing", GPU about 3.8 ms on hardware (budget 16.7 ms), walking speed good.
     The fog felt a bit dark; that's Pavilion Garden's dusk `sky = 3A2550`, and each dream sets its own.
  2. Split in two (the user prefers smaller updates):
     - **2a** *(done, checked in Azahar and on the user's 3DS 2026-12-06: GPU about 3.4 ms, "looks good")*: billboard objects,
       links with a fade, taller wall textures (doors), random spawns, two new dreams (hallway, pier).
     - **2b** *(done, checked in Azahar and on the user's 3DS 2026-12-06: GPU about 3.0 ms, "seems to be working")*: nights
       that end (timer or falling), the wake-up screen, the mood chart on the bottom screen that picks the next night's first
       dream, the chart saved to SD. Then, at the user's request, the **heart monitor** (left of the bottom screen, chart made
       smaller on the right); checked in Azahar, not yet on hardware.
  3. The user's request: an easy way to make dreams and set where they lead, then more gateway/link types.
     - **3a** *(done 2026-12-06, tested headlessly; the user is trying it)*: the **Dream Maker** (see below).
     - **Gateways:** `link wake` *(2026-12-06, checked in Azahar: off the pier, into the water, awake)*: touching the tile
       ends the night like a fall (see Links); the pier's water uses it. Floor links now need your feet on the floor.
     - **Next:** more gateway types (the user's idea; to design with them). Possible later: a walkable 3D preview in the
       Dream Maker, rare random events. (Sound is done: see "Sound" under phase 4.)
  4. **The look** (the user agreed to all of Claude's proposal on 2026-12-06, "we can start now"), in small updates:
     - **4a** *(done 2026-12-06; on the user's 3DS it "works good", GPU about 3.1 ms; the warp fix below worked on hardware; the near
       plane fix for the 3D slider (Stereo) is untested there)*: the **old-game look**, switchable in
       game.txt: low resolution, wobble, warping textures, 30 fps option (see Engine). A 16-bit colour (banding) option was
       tried and removed (no hardware-tested project uses a 16-bit screen or target with citro3d). Revisit only with a
       hardware-proven method.
     - **4b** dreamcore worlds, new dream-file words + Dream Maker support. **Done (2026-12-06; the user: "all looks good this update",
       then asked for `caption_range`):** gradient skies (`sky_top`), `start` tiles, then (the user asked for the rest of 4b as one update, "Update
       A") a sky picture that turns with you (`sky_picture`), animated (`frames`) and sliding (`scroll`) textures, strange
       objects (`object_frames`, `bob`, `hover`, `pulse`, `shy`), floating captions (`caption`) and breathing light and fog
       (`breathe`); see Engine. In the shipped dreams: garden has a sliding pond, an eye over the pond and a
       caption on the stranger; the hallway breathes and its lamps flicker; the pier's far chairs are shy. Not done from the
       original list: objects that turn to watch you (every object already faces you), angel art.
     - **4c** ("Update B") *(done 2026-12-06, checked in Azahar; not yet on hardware)*: a surreal HUD, see Engine "The surreal HUD": soft, gently waving panel edges, a drifting gradient background, a title that drifts now and then, colours
       and words in a `ui.txt`; the heart trace drawing an eye or flower at frightening moments; mood-chart labels that change per
       night; the wake screen showing the last view as a faded photograph with the wake line; weirdcore touches (an eye in a
       corner that follows your heading, a halo above the heart).
     - **Wall effects** *(done 2026-12-06, checked in Azahar; not yet on hardware)*: `wall_bob`, `wall_hover`,
       `wall_pulse`, `wall_shy`, `wall_fade` on any tile kind, only for looks (see the dream format and Engine). Not used in
       the shipped dreams yet; tested on the garden's hedges, tower and pillars.
     - **Lamp light** *(done 2026-12-06, checked in Azahar; not yet on hardware)*: the user asked for lamps lit "like
       minecraft lighting like how we did in meadowvale". Tile word `glow N`, dream settings `darkness` and `lamp_colour`
       (see the dream format and Engine "Lamp light"). The garden (darkness 0.6, later set to 0.2 by the user; warm FFE6B8, lamps glow 14), the hallway
       (0.7, FFD8A0, alcove lamps glow 12) and the pier (0.5, white, lamps glow 14) use it. Then (asked the
       same day) flicker: a glowing tile lights only while it shows a `lamp_pictures` picture (game.txt), so the hallway
       lamps flicker their light; and a "light" layer in the Dream Maker map.
     - **Sound** *(done 2026-12-06; checked in Azahar with an on-screen readout, since Claude can't listen: streams open
       and play, footsteps fire, a night's end and the next night switch correctly; not yet heard by the user or on
       hardware)*: the user asked for "specific songs in certain dreams through the editor" and an audio folder with
       footstep sounds per floor and ambient noises Claude makes. Dream settings `music` / `ambient`, tile word `steps`,
       `romfs/audio/steps.txt`, volumes in game.txt, Dream Maker pickers + import (see the dream format, Engine "Sound",
       Dream Maker). Claude's sounds come from `tools/make_sounds.ps1`. Picking music was left to the user, who was
       editing maps: the garden now plays the user's own `lullaby` (0.5) over `night_garden` (0.3); the others have none
       yet (suggested: hallway hallway_hum, pier pier_water). Footsteps work everywhere through steps.txt.
       Then the user found the 9.8 MB CIA "a lot" and chose **Ogg Vorbis** (over trimming only, or the DSP's ADPCM),
       on an **original 3DS**: music and ambient are now `.ogg` (Tremor), Claude's loops mono and shorter; the CIA went
       from 9.8 MB to 1.05 MB (sounds 0.6 MB, of which the footstep WAVs are 0.23 MB). Ogg streaming checked in Azahar
       (decoding a 0.19 s buffer took about 3.3 ms there; not measured on hardware).
       Then (the user: "it runs amazingly", 2026-12-06) **heart monitor sounds**: "a small and quiet beep" at each beat's
       peak, and while the trace draws a shape a quiet hum "matching the meaning of it", light for the flower, deeper for
       the eye; and the **wood footsteps** redone, since the old ones sounded "more like hitting bamboo than walking on
       planks" (the user suggested Minecraft as the reference). Footsteps are Ogg now too. Checked in Azahar with an
       on-screen readout (one beep per beat, played to the end; all short sounds decode); the hums not triggered there
       (same code path as the beep). On the user's 3DS it "runs nice", GPU about 4.1 ms.
     - **Falling asleep** *(done 2026-12-06, checked in Azahar with 1-minute nights; not yet on hardware)*: after the
       sound update ("runs nice", GPU about 4.1 ms on the user's 3DS) the user asked for 4-minute nights (game.txt
       `day_minutes = 4`) with a timer. Claude offered top vs bottom screen; the user agreed with Claude's
       recommendation (a bottom-screen clock plus a top-screen cue near the end) and chose the **sleepy eye** from
       Claude's list (also offered: a melting candle, the name falling apart, a wrong clock, an hourglass of eyes) "because
       it would match well with the eyelids closing slowly over the screen as an end", plus colour draining, plus "the
       world itself (other than eyelids) can shake for the last 3 seconds from a light shake at 1 second to violent at
       3". See Engine "Falling asleep". `timer_numbers` in ui.txt (off) shows the minutes left too. Then, after seeing
       the tests, the user asked for the lids to start only around 10 s before the end, the edges to darken from about
       15 s "to show that blinking is about to start", and for the lids to lose their red rim and lashes ("kinda gross
       and unnerving"; you only notice things blurring until it is dark or very dark red): now soft dark lids, a
       vignette and a blur; then plain black (080808) straight lids that close evenly. Checked in Azahar (1-minute
       nights); not yet on hardware.
     - **Loading picture, chat boxes, heart volumes** *(done 2026-12-07, checked in Azahar with the quiet test; not yet
       on hardware)*: the user found the monitor's beep too loud on its peak, the flower hum right and the eye hum too
       quiet (now game.txt `volume_beep` 0.12, `volume_hum_flower` 0.3, `volume_hum_eye` 0.65; were 0.22 / 0.3 / 0.34 in
       code). They asked for a two-frame **loading picture** in the middle of the top screen between dreams, with the
       loading stretched by about a second "so if in the future we actually need to load a lot of stuff it'll have room"
       (their idea for it: the stranger's head looking down, covering his eyes with big black hands, then looking up a
       little at you with his hands behind his head, switching every 0.5 s and wobbling side to side cleanly), as a
       sprite sheet they can paint: `gfx/loading.png` (Claude's placeholder from `tools/make_loading.ps1`), settings in
       ui.txt (see Engine "Loading picture"). And **chat boxes** "for certain things", because a caption "can cut off or
       not be suitable", keeping captions too: the `chat` line and `chat_name` / `chat_range` / `chat_auto` (see the dream
       format, Engine "Chat boxes", Dream Maker). No shipped dream uses a chat yet (content left to the user).
     - Also offered, not yet agreed: an objects/roofs layer separate from tile kinds (placing objects and roofs anywhere without
       using up tile kinds), and redrawing the objects at 16 px per tile to match the textures.

## Days, the chart and saving (phase 2b)
- **A night** (`main.c` phases): fade in from black (2 s) into tonight's first dream → walk and link → the night ends when
  `day_minutes` (`romfs/game.txt`, 4) runs out (your eyelids close over the dream, see Engine "Falling asleep", then 0.6 s
  of dark; with ui.txt `lids = off` the old 3 s dissolve to black) or, in a dream with `edges = fall`, when you drop 1.5 below its
  lowest floor (flash to white, 1 s; you keep falling, no control), or when you touch a tile that links to `wake` (the same
  white jolt; see Links) → **wake screen**: top "Day N" + a wake line fading in, bottom
  the chart with the new day's dot in yellow; after 1 s, A sleeps again (next night), START quits. The day timer runs during
  walking and fade-ins, not during link fade-outs, the loading picture, or while a chat box is open.
- **Mood:** each dream has `mood = calm bright` (−10..10). `day.c` accumulates (mood × seconds) for the dream you're in; the day's
  point is the time-weighted average. Bottom screen during a night: the chart with past days (the last 30 joined by a line, older
  ones dimmer) and a pulsing pink square for tonight so far. SELECT switches chart ↔ minimap.
- **Next night's first dream:** opening the game (and day 1) = `first_dream`, on its start tiles: the user wants quitting
  to send you back to the pavilion (2026-12-06; `day_start_dream(opening)`). **Every later night does too** while
  game.txt has `night_start = first_dream` (the user's wish, 2026-12-07: "always spawn back at the pavilion not any
  random place"; the Dream Maker then labels it "every night"). With `night_start = mood` (the code's default when
  the line is missing), a night begun from the wake screen (A): target = average of the last 3 days ± up to 4 jitter on each
  axis; every dream gets weight 1 / (1 + dist² / 16) by its mood's distance from the target, and one is drawn by weight. Dreams
  without a `mood` line sit at (0, 0).
- **`romfs/game.txt`:** `first_dream` (default garden), `night_start` (first_dream or mood, above), `day_minutes` (code default 8; game.txt has 4 since the user asked for 4-minute nights, 2026-12-06; fractions OK; set it to 1 to test the end of a night with ui.txt `timer_numbers = on`),
  and the `heart_*` numbers (below). To test something in one dream, delete the emulator's `chart.dat`
  (`%APPDATA%\Azahar\sdmc\3ds\ijusthitmyhead\`) so it's day 1, and set `first_dream` to it; put it back afterwards.
- **Heart monitor** (`heart.c`, drawn by `hud.c`): the heart rate eases toward
  `heart_rest + mood + exertion`, where each mood axis below 0 adds `heart_uneasy` (5) / `heart_dark` (3) per point and
  above 0 takes away `heart_calm` (2) / `heart_bright` (1) per point (the user asked 2026-12-06 for negative areas to be
  harsher, "easier to make an area very high": −10 −10 = 142 standing, the hallway's −4 −5 = 97; before, one weight
  per axis, 2 and 1, gave −10 −10 = 92). Exertion from `Player.effort`: 0 still, 1 walking =
  `heart_walk`, 2 running = `heart_run`; speeds up with rate 0.35/s, calms with 0.12/s). Frights add a "rush" that fades
  (time constant 8 s): `heart_link` when a link starts (`heart_jolt()`), and up to `heart_fall` while falling faster than
  5 tiles/s (full at 15). Clamped 38–175 bpm, ±3% beat-to-beat jitter. The shown number changes once per beat. Defaults: rest
  62, uneasy 5, dark 3, calm 2, bright 1, walk 8, run 22, link 25, fall 60 → garden rests near 48, hallway near 97, pier near 65.
  The trace sweeps at 45 px/s over 132 columns (4 samples per column, the tallest kept, so the narrow spike shows); each beat
  is a P bump, a Q-R-S spike and a T bump, squeezed when a beat is shorter than 0.6 s. Reset at the start of each night;
  not updated on the wake screen. **Sound** (the user's request, 2026-12-06): `audio_cue(CUE_BEEP)` at each beat's
  peak (where `s_pulse` is set), except while a shape is drawn; `start_glyph` calls `audio_cue(CUE_HUM_EYE)` or
  `CUE_HUM_FLOWER`. See Engine "Sound".
- **`romfs/wake.txt`:** one wake line per line; `fall:` lines are used only after falling, the others only after a timed end.
- **`romfs/ui.txt`:** the HUD's colours, words, nightly chart labels, switches (wave, drift, eye, halo, glyphs, photo),
  the end of a night (lids, dim_seconds, lid_seconds, drain, blur, shake, timer_numbers), the chat boxes (chat_box,
  chat_edge, chat_text, chat_name, chat_prompt, chat_speed) and the loading picture (loading, loading_frames,
  loading_seconds, loading_hold, loading_wobble, loading_wobble_seconds, loading_scale, loading_back); see Engine, "The
  surreal HUD", "Chat boxes", "Loading picture".
- **Save:** `sdmc:/3ds/ijusthitmyhead/chart.dat`, written on a background thread (to `chart.tmp`, then renamed) when a night ends.
  Little-endian: u32 magic `0x4A484D49`, u32 version 1, u32 days_total, u32 count, then `count` × (float calm, float bright),
  oldest first. Keeps the last 365 days (days_total keeps counting, so the day number goes on). A bad or missing file = a fresh
  start; a failed write shows a note on the wake screen. `day_shutdown()` waits for a running save before exit.

## Controls
Circle Pad or D-pad: up/down walk, left/right turn (tank-style). L/R sidestep. Hold B to run. SELECT: chart ↔ minimap.
A talks to something with a chat box (when the "A" prompt shows); in the box A shows the rest of the page, then turns it, and B
closes it. On the wake screen A sleeps again. START quits (the chart is saved at the end of each night, not on quitting mid-night).
Opening the game always starts a night in `first_dream` (see Days).

## Dream files (`romfs/dreams/<name>.txt`)
The full format is documented in the comment block at the top of `romfs/dreams/garden.txt`; keep that block the reference and
update it with any format change. The other dream files point there. The user can edit them in the **Dream Maker** (below)
instead of by hand; keep it in step with the format. Summary:
- Settings `name`, `sky` (RRGGBB, also the fog colour and the colour you fade in from), `sky_top` (optional RRGGBB: the
  sky fades from `sky` at the horizon to this overhead; absent or equal to `sky` = a plain sky), `sky_picture PIC [N]` (a
  picture around the horizon N times, 1–8, default 4), `fog start end` (tiles), `light` (RRGGBB
  multiplier), `darkness D` (0–1: how dark away from glowing tiles; 0 or absent = no lamp lighting), `lamp_colour`
  (RRGGBB, default FFFFFF), `breathe how-much seconds` (0–0.8, ≥ 0.5 s), `facing`, `mood calm bright` (−10..10 each, see Days below),
  `edges solid|fall` (fall: empty cells can be walked into, and falling ends the night).
- `tile <char> height H top TEX side TEX [ceiling H TEX] [object PIC] [size S] [ghost] [link a,b,c] [spawn] [start]`: each grid cell is a
  column; its top is the floor. Sides are drawn wherever a neighbour is lower; a space in the map is empty (bottomless,
  unwalkable; sides there go down to `min height - 2`).
- **Objects** stand on the tile's centre at its height: 32 px = 1 tile, times `size`. Solid (collision radius = 0.35 × width,
  clamped 0.12–0.45) unless `ghost`.
- **Links:** comma list of dream file names (no `.txt`); `any` = any other dream in `romfs/dreams/`; `wake` = you jolt awake
  and the night ends, exactly like falling out (white flash, `fall:` wake lines, heart jolt; main.c; the user's request
  2026-12-06 after landing on the pier's water). One is picked at random (`link wake,garden` wakes you half the time). A link
  fires when you bump the tile as a wall, touch its object (within 0.08 of bumping), or stand on it (floors without an
  object, and only once your feet are within 0.05 of that floor: falling past it or walking above it on a higher
  neighbour's edge doesn't count, so stepping off the pier doesn't wake you until you land in the water). `any` and `wake`
  are reserved as dream names. A missing target becomes a bottom-screen warning instead of a link.
- `spawn`: you arrive (through a link) on a random cell of that tile kind (up to 32 counted).
- `start` (the user's request, 2026-12-06): when a night begins in this dream, you start on a random cell of that kind
  instead (`Dream.starts`, `player_spawn(p, d, night_start)`; `start_night` passes true, links false). No start kind = start
  on a spawn cell; only a start kind = link arrivals use it too (copied into `spawns`, no "no spawn" warning). A kind can be
  both. Like `spawn`, only the last tile line with it counts; both face `facing`.
- **Moving textures:** `frames a,b,c` (the top picture, then these in turn, at `fps`, default 4; each the same pixel size as the
  top picture, max 8) or `scroll X Y` (tiles a second; X right = east on a floor, Y down = south; the top picture must be from
  `gfx/textures` with power-of-two sides). Not both (frames are dropped with a warning). Side faces move too when side = top.
- **Strange objects** (need an `object`; warned otherwise): `object_frames a,b` (at `fps`), `bob A` (up and down by A, 3 s
  period), `hover H` (H above the floor), `pulse A` (size × 1 ± A, 2.2 s period, 0–1), `shy D` (shrinks away over the last
  0.75 tiles before D and is gone inside D; shy objects never block). Each object's bob and pulse phase comes from its position.
- **Sound** (`music`, `ambient`, `steps`): `music = NAME [VOLUME]` plays `romfs/audio/music/NAME.ogg` (or `.wav`) in a loop while
  you're in the dream (volume 0–1, default 1; `none` = silence); `ambient = NAME [VOLUME]` the same from
  `romfs/audio/ambient/`, at the same time. A missing file is a warning. The tile word `steps a,b,c` (sounds in
  `romfs/audio/steps/`, or `none`) overrides `romfs/audio/steps.txt`, which maps floor (top) pictures to footstep
  lists (`picture = a, b, c`, plus `default = ...`). Names at most 31 letters, steps lists at most 95.
- **Lamp light:** `glow N` (1–15, Minecraft levels; a torch is 14) makes a tile kind a light. Its cells are level N, each
  tile further one less; a tile more than 1 above the one the light comes from is lit but passes nothing on (walls stop
  light; hedges, steps and drops don't); glowing tiles always pass it on. Only visible with a `darkness` setting.
  A glowing tile that shows a picture from game.txt `lamp_pictures` (default `lamp`) in any of its frames (`object`,
  `object_frames`, `top`, `frames`) gives light only while one of those is showing (its object frame, or its top frame);
  one that never shows one always gives light. The user's wish: "the flickering should just be controlled by if a lamp
  is the current texture", so something turning into a lamp lights up too. All cells of a kind switch together.
- **Wall effects** (the user's request, 2026-12-06: "have a wall look like it fades but still works as such"): the tile
  itself (top, sides and roof) can do the same, **only for looks** (collision and standing height are unchanged):
  `wall_bob A`, `wall_hover H`, `wall_pulse A` (0–1, scaled around the middle of its top), `wall_shy D` (fades away,
  see-through, over the last 0.75 tiles before D; still solid), `wall_fade A S` (fades to 1 − A and back every S seconds,
  0–1, S ≥ 0.5; 1 = gone at the faintest). Same periods and per-cell phase as the object versions. No object needed; an
  object on the tile rides its wall_bob and wall_hover, and a caption over it is lifted by wall_hover + |wall_bob|. Where the
  cell moves, shrinks or fades away you see a copy of the lowest floor next to it, with the neighbours' sides reaching
  down to it (not when no neighbour is lower, e.g. an outer wall's corner); a bobbing cell's sides reach |wall_bob|
  lower, so bobbing never opens a gap under it (hover does, on purpose). At most 128 cells with wall effects per dream
  (counted from the top row; the rest stay still, with a warning).
- `caption <ch> words` (max 47 letters, one per tile kind, 16 per dream, 32 captioned cells): the words float over every
  cell of that kind, 1 tile above the floor, or 0.25 above the object's top (with hover and bob). The tile word
  `caption_range D` (the user's request, 2026-12-06: the pavilion stranger's caption showed from everywhere) shows it only
  within D tiles, fading in over the last tile; 0 or absent = as far as the fog allows. The garden's stranger uses 5.
- `chat <ch> page | page ...` (the user's request, 2026-12-07; max 399 letters, one per tile kind, 16 per dream, 32 cells
  to talk to): the words of a **chat box** for every cell of that kind (see Engine "Chat boxes"). Tile words `chat_name
  NAME` (on the box's tab, `_` for spaces, max 23), `chat_range D` (default 1.5 tiles), `chat_auto` (opens by itself the
  first time you come that close, once per visit). A kind can have both a caption and a chat. A chat line for a missing
  tile kind is a warning.
- `map:` … `end`: rows, north at the top. Comments don't work inside the map (rows may contain `#`).
- Limits: 64×64 cells, 64 tile kinds, 8 links per tile, 256 objects, 64 dream files. Problems (unknown picture/word/char, no
  spawn) become **warnings on the bottom screen** instead of crashing; only a missing first dream or map is fatal (error screen).

### The dreams so far
| File | Name | Mood | What's there | Links |
|---|---|---|---|---|
| `garden` (`first_dream` in game.txt) | Pavilion Garden | 6 2 | the user's `lullaby` over `night_garden`; walled garden, sliding sunken pond with teeth in it (the user's) and an eye hovering over it, hedge garden with a tower, roofed pavilion up two steps with a stranger captioned "You seem to like visiting here quite often..." (seen within 5 tiles; the eye says "Please...", also within 5; both the user's words), lamps glowing warm in the dark (darkness 0.2, glow 14), lilac trees, a chair; start and spawn in a hedge pen | stranger → pier; tower → BrickFlowerTeeth; door in the east wall → hallway; teeth → BrickFlowerTeeth |
| `hallway` | The Long Hallway | −4 −5 | ambient hallway_hum 0.3; 26-tile corridor, warm and dim (fog 1.5–9), breathing (`breathe 0.3 7`), flickering lamps in alcoves lighting the dark (darkness 0.7, glow 12), a chair, a flower | end door → garden; side doors → any; flower → pier |
| `pier` | Pier over Nothing | 3 −3, `edges = fall` | ambient pier_water 0.3; sliding water far below (the user's, height −5, `link wake`: land in it and you wake); lamp-lit plank pier (darkness 0.5, glow 14) over an empty teal sky darkening overhead (`sky_top`), shy chairs at the far end (they vanish as you come near), a flower (the user's) | stranger → garden or hallway; flower → any |
| `BrickFlowerTeeth`, `Water`, `Forest1` | (the user's own) | | made by the user in the Dream Maker; ambient dream_drone, hollow_wind, hollow_wind | |

## Dream Maker (PC dream editor)
`tools/dream_maker.bat` opens `tools/dream_maker.html` (+ `dream_maker.js`, no libraries) in Chrome, or Edge if Chrome is
missing. "Open folder..." takes `apps\ijusthitmyhead` (File System Access API; the handle is remembered in IndexedDB
`ijhh-dream-maker`). It edits `romfs/dreams/*.txt` and `first_dream` in `romfs/game.txt`.
- **Left:** the tile kinds (swatch, letter, short description, cell count, `!` if it has a problem) with "Empty" first; click
  one to paint with it. Below, the selected kind's editor: letter (renaming it renames the map cells), height, top and side
  pictures (a picker with thumbnails from gfx/textures and gfx/objects), roof (ceiling height + texture), object + size +
  ghost, **Leads to** (chips; add any dream, "any other dream" or "wake up"), "you arrive here through a link" and "a night starts here"
  (each made exclusive: the game only uses the last spawn / start line; map arrows white = spawn, gold = start, gold with a
  white edge = both; Problems for several kinds and over 32 cells of either), a note (kept as the line's `# comment`), copy / delete the kind, show it on the map.
  **Moving** (no / takes turns / slides along) shows frame chips + speed, or right/down; an object adds Frames chips (+
  speed) and Bob / Hover / Pulse / Shy (`data-key` on each input). After the roof: Tile bobs / hovers / pulses / is shy
  (`data-key` wall_*) and Tile fades (`#wallFadeAmt` every `#wallFadeTime`; 0 removes `wall_fade`), always shown; a
  Problem when over 128 cells use them. **Glow** (`#glowEdit`, 0–15) above those. Settings: **Darkness** (`#darknessEdit`;
  0 removes the line) and **Lamp light** (colour, `lamp_colour`) after Light. **Caption** is a text box (`#` removed, since it would
  start a comment), with **Seen within** (`caption_range`) once it has words. **Chat box** (`#chatEdit`, a textarea: one
  page per line, written as one `chat` line with ` | ` between pages; `#` and `|` removed), with **Name on it**
  (`#chatName`, spaces become `_`), **Talk within** (`#chatRange`, 1.5 = default, no word) and **opens by itself**
  (`#chatAuto`) once it has words; kinds with a chat get a small dark box with a gold edge at the bottom left of their map
  cells, and the hover text shows "(talk: ...)". Chat lines live on their tile kind like captions (`chat`, `chatLine`,
  `chatComment`, `chatDirty`; a new one goes after its tile's line, after its caption if that's new too). Captioned kinds get a small white bubble at
  the top left of their map cells.
- **Centre, Map:** top-down, top textures shaded by height (`0.22 − 0.07 × h` darkness). Along every edge where render.c
  builds a wall face (a lower neighbour, or empty/outside), a strip of the **side** picture (`drawSideBand`: its bottom
  tile-square, rotated so its foot is on the edge, `0.12 + 0.1 × drop` of the cell, at most 0.4), because the user found the
  top-only view misleading (the garden wall's top is grey stone, but in game you see red brick). Palette swatches of raised kinds
  with their own side picture show it along the bottom. Thick dark lines for walls (height
  difference > 0.4), thin light lines for steps, roof hatching, objects, a pink dot on tiles that lead somewhere, the arrival
  arrow (pointing the `facing` way). Tools: Brush (drag paints lines), Rectangle, Fill (4-way flood), Pick; right-click
  picks with any tool. **Middle-button drag** moves the view (scrolls `#mapWrap`; the user's request, 2026-12-06). Zoom
  6–48 px (Ctrl+wheel, +/-). The map scrolls inside its own column: `main`'s grid row is `minmax(0, 1fr)` and the
  columns have `min-height: 0`; without that a big map (Forest1, 32×32) stretched the whole page past the window and
  the footer lay over it. Layers: walls (the side strips), objects, roofs, light (dreams with darkness: each cell multiplied by its lamp-light colour as the game lights floors, every glowing tile lit, `lightGrid` mirrors light_update; a yellow dot on glowing tiles; the hover text adds "light N"), letters, heights, grid. Rows/columns can be
  added or removed on any side (nothing in a dream file refers to coordinates). Undo/redo per dream (300 steps, cleared on save,
  because steps remember line numbers).
- **Centre, Where dreams lead:** every dream as a box (sky colour swatch, file, name; tags "☾ night 1", "no way out",
  "nothing leads here"), an arrow per link labelled with the picture and letter, dashed arrows to "any other dream", dotted
  gold arrows to a "wake up" box, red boxes for missing targets, a loop for a dream that leads to itself. A label stack
  that would cover another label or a box moves along its arrow (±18 px steps) until it's clear; the graph's height
  stops above the help text (it used to run under it). Drag boxes (positions in localStorage `ijhh-dm-graph`, as
  fractions of the view); click a box to open that dream, or a label to open that tile kind.
- **Pictures:** the picker has "Add a picture..." in each group: it copies a PNG from anywhere on the PC into `gfx/textures`
  or `gfx/objects` (name cleaned to lowercase letters, numbers, `-`, `_`, at most 31; refuses names used in the other folder,
  asks before replacing one in the same folder, refuses images over 1024 px) and picks it for the slot that opened the
  picker. PNGs saved into those folders by a paint program are picked up by the 1.5 s poll (it compares the folders' file
  names and dates) and reloaded. Picture problems (shown for every dream): a space or odd character in a file name (breaks the
  Makefile's wildcard), names over 31 letters (render.c `TEX_NAME_LEN`), more than 128 pictures (`MAX_TEX`), any side over
  1024, the same name in both folders, and the pictures' total area over 75% of one 1024x1024 sheet (tex3ds's largest atlas;
  a problem over 100%).
- **Sound:** settings **Music** and **Ambient** (`#musicPick` / `#ambientPick`: none, the sounds in that folder, a stale
  name marked "(missing)", and "Add one from the PC..."; under it **volume** `#musicVol` / `#ambientVol` and **Play**,
  which plays the file in the browser, looping), a hint on making Ogg in Audacity, and **WAV as** (`#soundQuality`,
  remembered in localStorage `ijhh-dm-quality`: 32 kHz stereo, 22 kHz stereo (default), 22 kHz mono). The tile editor's
  **Footsteps** (after Glow): `#stepsEdit` (comma list, empty = by floor, shown as the "by floor" hint from steps.txt)
  and `#stepsAdd` (add a sound, none, or from the PC) with Play (a random one of its sounds). `importSound`: for music
  and ambient an **Ogg Vorbis** file (`oggKind`: "OggS" + "\x01vorbis" in the first packet) is copied as it is, its
  channels, rate and length read from the headers and last page (`oggInfo`, no decoding); Ogg Opus is refused (Tremor
  can't play it); anything else asks first (OK = add it as a big WAV, Cancel = nothing; the question comes before
  decoding). WAVs: decoded with an `OfflineAudioContext` at the target rate, mixed to mono or copied to both sides,
  written by `wavBlob`. Footsteps are always 22050 Hz mono WAVs cut at 2 s (10 ms fade). Name cleaned like pictures,
  at most 31 letters, not "none", asks before replacing; the other format's file of the same name is removed.
  `S.sounds` (per folder a Map name → `ogg`/`wav`) and `S.stepRules` (steps.txt) load before the
  dreams (the parser warns about missing sounds only when they're known) and are re-read by the 1.5 s poll when the
  folders or steps.txt change.
- **Right:** name, sky, overhead (`sky_top`; shows Sky's colour until set; the links page's swatch shows the gradient),
  sky picture (picker with "none", plus times around), light, fog, breathe (0 = no line), facing, edges, mood (click or
  drag on a 250 px chart that also shows the other dreams; axis words sit in a 16 px margin outside the plot, and each
  name goes right of its dot, or left near the edge, nudged up or down past names already placed, with a faint line
  back to the dot; the user found the names overlapping),
  "night 1 starts here"; Problems; a short how-to.
- **Top:** dream picker (`*` = unsaved, problem counts), New (from a small walled template), Duplicate, Rename (rewrites every
  link to it and `first_dream`; the old file is removed on save), Delete, Undo/Redo, Save (Ctrl+S, saves every changed dream).
  File names: letters, numbers, `-`, `_`, at most 23, not `any`.
- **How it reads and writes:** `parseDream()` copies `dream_load()` / text.c (comments, numbers, tile words, warning wording),
  so its Problems list is what the 3DS would show, plus editor-only checks (links to missing dreams, several spawn kinds,
  > 32 arrival cells, > 64 dreams, duplicate picture names, `first_dream` missing) and the checks that need picture sizes,
  which `checkDream` does since the parser only knows names (frames not the top picture's size, a sliding picture that isn't
  a power of two or isn't in gfx/textures, over 32 captioned cells). Optional settings (`sky_top`, `sky_picture`,
  `breathe`) are `null` when absent; setting one back to `null` deletes its line. Captions live on their tile kind
  (`caption`, `capLine`, `capDirty`): edited in place, a new one goes right after its tile's line, deleting the kind deletes
  it, renaming the letter rewrites it. Problems are found by serializing the model
  and parsing that text. `serializeDream()` changes only edited lines: settings keep their key spacing and `# comment` column;
  an edited tile line is regenerated (`tile X  height H  top T ...`, comment kept at its column, unknown words kept); new
  settings go after the last setting, new tiles after the last tile line; the map block is rewritten only if a row changed (rows
  trimmed on the right). BOM and CRLF are kept. Before writing it checks the file wasn't changed elsewhere since it was read,
  and reads it back after. Files changed outside (text editor) are picked up every 1.5 s if they have no unsaved edits here.
- **When the dream format changes** (new keywords, gateway types), change `parseTile`/`parseSetting`/`formatTile` and the
  tile editor with it, and the tests.
- **Tests:** `sh tools/tests/run_tests.sh` (Git Bash, from this folder): builds pages in `%TMP%\dream_maker_tests` with the real
  dreams, game.txt and pictures in memory (`window.DM_FILES`; nothing on disk changes) and runs headless Chrome. A page that
  never reports (a sound decode outlasting the virtual-time budget, about one run in three) is run again, up to 3 times.
  `file_tests.js` (104 with the current 8 dreams; chat boxes added 2026-12-07): every dream round-trips byte for byte with no warnings, CRLF+BOM, each kind
  of edit changes only its lines, `sky_top` read/added/bad, `start` tiles, the Update A words (read, written, read back,
  bad values), the wall effects (written, read back, no object needed, bad values, over 128 cells), lamp light (glow, darkness, lamp_colour: read, edited, added, cleared, bad values; lightGrid spread, wall, step), sound (music, ambient, steps written and read back, none, missing sounds, bad volume, steps.txt rules) and captions (in place, added, deleted with the kind, orphan/duplicate, `caption_range`), new/deleted tiles, resize + undo, the new-dream template, problem detection, rename (links, old file, game.txt).
  `ui_tests.js` (60; incl. the chat box fields): palette clicks, brush/rectangle/fill/pick with mouse events, middle-drag panning, the tile editor fields (incl. Moving,
  a wrong-size frame problem, caption + Seen within + letter rename, bob, tile bob + fade, glow, darkness, breathe 0), settings, the mood
  chart, new kind, resize, clicking boxes and labels on the links page, importing a picture (name clean-up, copy, refusing a
  name from the other folder) and the picture-name problem, the music / ambient pickers and volume, Footsteps (add from the list, empty = by floor), importing a sound (a 50 ms 44.1 kHz stereo WAV becomes 22 kHz mono; longer clips, or a second decode on the page, outlast headless Chrome's virtual-time budget and the page never reports), an Ogg copied as it is (`tools/tests/tiny.ogg`, 50 ms, made with ffmpeg, as `window.TEST_OGG`), a non-Ogg song refused without a yes, Ogg Opus refused, and Ctrl+S while still typing in a box (it fires the box's change first). `?dream=&sel=&view=graph&layers=` work on a test
  page for screenshots (`--screenshot=C:/full/path.png`). The tests expect the shipped dreams; update them when those change.

## Art
- Every PNG in `gfx/textures/` (walls, floors) and `gfx/objects/` (standing pictures) goes into one atlas
  (`romfs/gfx/textures.t3x`, rgba8888) via a Makefile rule that also writes `romfs/gfx/textures.txt` (names in atlas order).
  Dreams refer to a picture by its file name without `.png`, so names must be unique across both folders. Adding or deleting a
  PNG rebuilds the atlas (the rule depends on the folders too). **Limits:** no spaces in file names (Make's wildcard splits
  them), names at most 31 characters, at most 128 pictures (render.c `MAX_TEX`; more are silently skipped), and all of them
  must pack into one 1024x1024 atlas. Alpha test: pixels with alpha 127 or less are cut out; faces aren't culled, so holes in a
  wall show its far side (fences, windows work).
- **Wall textures** are 1 tile wide and (height ÷ width) tiles tall, whatever their pixel size (16×16 = 1 tile, 16×32 `door` =
  2 tiles). Faces are split into
  texture-sized pieces stacked **from the bottom** (the atlas can't repeat), so doors stand on the floor; the top piece shows the
  lower part of the texture. **Floors** use the whole texture per tile, top edge to the north (keep floor textures square).
  Objects are different: their size comes from pixels (`PIXELS_PER_TILE` 32), so they're drawn at twice the textures' resolution.
- **Texture style** (2026-12-06, the user's): all textures are **16×16** (door 16×32), in the style of the user's hand-painted
  planks: one flat base colour, faint 1-px streaks a shade lighter or darker, a few brighter highlight streaks, dark seams or
  joints, the odd knot/detail pixel; no noise or dithering. Keep new textures in that style. The set (grass, checker, stone,
  brick, hedge, water, boards, plaster, door) was redrawn by Claude from the user's 32×32 planks, keeping each texture's old
  colours; the previous 32×32 set (with the user's original planks) is in `gfx/old_32px/`, which the build ignores.
  Objects (32 px per tile): lamp (16×64), tree (32×64), stranger (32×64, a black figure in a wide hat with pale eyes; the user
  repainted it), chair (32×32), flower (32×32, a sleepy face), teeth (32×32, the user's), eye (32×32, an almond eye with a
  purple iris and lashes), lamp_dim (the lamp with its light colours dimmed: FFECA0 → 9C8252, FFFADC → CCB884; for the
  hallway's flicker). Textures added in 4b: clouds (64×32 lilac clouds on transparency, for `sky_picture`). clouds and eye
  were generated by Claude (a perl script writing pixel grids, then PowerShell); the user can paint over any of them.
- **Single textures for scrolling** (`romfs/gfx/single/<name>.t3x`): the Makefile also converts every PNG in `gfx/textures/`
  to its own texture (`SINGLE_T3X`, `tex3ds -f rgba8888 -z auto`), because a sliding texture must repeat (`GPU_REPEAT`),
  which an atlas can't. render.c loads only the ones a dream scrolls.
- Nearest filtering; UVs are inset half a texel so the atlas never bleeds. Alpha below 50% is cut out (alpha test).
- **The loading picture** `gfx/loading.png` (not in the world atlas; its own `romfs/gfx/loading.t3x`): a sprite sheet with
  its frames side by side, equally wide, any size (`loading_frames` in ui.txt must match). The user paints it; Claude's
  placeholder (2026-12-07, `tools/make_loading.ps1`, System.Drawing, rerunning it overwrites the PNG) was 128 × 64, two
  64 × 64 frames in the stranger's colours (outline 000000, body 0E0A14, eyes F0ECFF; hands 050308 with a 4A3D66 edge so
  they read against his face): his head bowed under the hat with two big hands over his eyes, then chin up, pale eyes
  on you, elbows out and fingertips showing behind his head. The user then repainted both (top hats), and asked for more
  width room for frame 2: the sheet is now **192 × 64, two 96 × 64 frames**, each old frame centred in its new one
  (16 px added each side; frames stay equal widths, and the game centres each, so frame 1 looks the same);
  make_loading.ps1 draws that layout too. `tools/preview_loading.ps1` writes
  `gfx/loading_preview.gif` (the user asked for the preview in the game's files, 2026-12-07): the sheet moving as
  loading.c draws it, from ui.txt's `loading_*` settings (400 × 240 at 2×, 30 fps, a loop that is whole rocks and frame
  cycles), so a repaint can be seen without building; needs ffmpeg. The build ignores the GIF. The user double-clicks
  `tools/preview_loading.bat` (a `.ps1` double-clicked only opens in Notepad): it runs the script and opens the GIF;
  the script deletes the old GIF first and exits 1 (the .bat pauses with the message) if ffmpeg is missing or fails.

## Engine (source map in `game.h`)
- Units: 1 tile = 1 unit, x east, z south (grid row), y up. Yaw 0 = north, increasing turns right.
- **Mesh** (`render.c`): built once per dream into one VBO, drawn group by group (see Mesh groups). Shading by facing (top 1.0, N/S 0.82,
  E/W 0.66, ceiling 0.55) × `light`. **Objects** are a second buffer, rebuilt every frame as upright quads facing the camera's yaw.
- **Texture stages:** 0 texture × vertex colour (vertex colour only for the gradient sky), 1 brightness (`breathe`),
  2 fog, 3 fade; 4 alpha × constant only while `draw_faded` runs (wall effects), otherwise 4–5 pass through.
- **Fog** is per-vertex in `world.v.pica` (distance = view depth, output in the vertex alpha), blended toward the sky colour in
  texture stage 2. Hardware fog was skipped: its LUT is indexed by non-linear depth, so room-scale fog would be a hard step.
- **Mesh groups** (4b): the static mesh is one group; each tile kind with `frames` or `scroll` gets its own group (its top
  faces, and its side faces when side = top), drawn with the shader's `uvoff` uniform added to the texture coordinates.
  Frames: `uvoff` = the atlas offset from the top picture to the current frame (same size, so one offset moves every
  corner); the frame is `(int)(t × fps) % (n + 1)`. Scroll: the group binds the kind's single texture
  (`load_scroll_texture`, corners without the half-texel inset, `GPU_REPEAT`, projection mode when warp is on) and
  `uvoff` = −frac(speed × t) of a picture. Time `s_time` = `osGetTime()` modulo one hour, in seconds.
  **Wall-effect cells** (`tile_has_fx`, the first `MAX_FX_CELLS` 128 in row order, `s_fx`) each get their own groups
  (`Group.x/z`): still faces, and animated ones (`anim`) if the kind moves. `draw_mesh` gives each a model-view =
  view × T(centre, top + lift) × S(pulse) × T(−centre, −top) (`cell_fx`; fog still uses eye depth, so it's right). A cell
  that looks solid (alpha ≥ 0.99) is drawn there; under 0.02 it is skipped; in between it goes to `s_faded` and
  `draw_faded` draws those after the billboards, farthest first, with depth writes off, blending SRC_ALPHA, alpha test
  > 0, and texture stage 4 multiplying the alpha by its constant (the cell's alpha); then restores stage 4 to pass-through
  and the usual state. Every wall-effect cell also puts a `cell_base` in the static group: a floor at its lowest
  neighbour's height with that neighbour's top picture, plus each other neighbour's side (not neighbours with effects)
  from there up to this cell's top. Without it a faded, raised or shrunken cell showed a hole down to the sky colour
  (first on fading hedges, then the user saw it on walls, 2026-12-06). Bobbing cells also get extra side pieces
  |wall_bob| below their usual bottom.
- **Billboards** (rebuilt every frame): `object_frames`, `hover`, `bob` (sin, 3 s), `pulse` (sin, 2.2 s), `shy` (scale ×
  clamp((dist − shy) / 0.75), skipped under 0.02), plus the cell's lift on a wall-effect cell. player.c skips shy and
  ghost objects for collision.
- **Lamp light** (render.c, the user's request 2026-12-06, after Meadowvale's lamps): `light_update` in `render_build`
  floods levels into `s_lit` (sources = `glow`; per round L = 15..2 every cell passing on L gives each neighbour tile
  L − 1 to its light, and to what it passes on only if that neighbour is ≤ 1 higher; a second array holds what each cell
  passes on). Baked into the vertex colours, per face in whole-tile steps: tops, roofs and `cell_base` take their own
  cell's level, sides the level of the neighbour they face (their own if there's no tile there). Colour = `light` ×
  ((1 − darkness) + darkness × curve(L) × `lamp_colour`), with Minecraft's curve: f = 1 − L/15, (1 − f) / (3f + 1)
  (15 = 1, 14 = 0.78, 10 = 0.33, 7 = 0.18). Billboards take their cell's level each frame; a glowing tile's own object
  (the lamp) is drawn at level 15 while it gives light. darkness 0 gives exactly the old colours.
  **Flicker:** `light_setup` (in `render_build`) computes the colour of each level and `s_glowOn` (a bit per tile kind
  lit now, `glow_on`: the shown object frame or top frame is a lamp picture, `s_isLamp` from `find_lamps` after the
  atlas loads). Each mesh vertex records its light cell and shade (`s_vcell` u16, `s_vshade` float, malloc'd beside the
  VBO; if that fails lamps just don't flicker). `light_refresh` (start of `render_world` / `render_photo`, after
  FrameBegin with SYNCDRAW so the GPU is done with the VBO) recomputes the mask; only when it changed: flood again and
  rewrite every vertex colour from the level table (a few thousand vertices; the hallway showed CPU 1.9 ms in Azahar),
  then flush. Skipped when darkness is 0.
- **Sound** (`audio.c`, the user's request 2026-12-06). Music and ambient: **Ogg Vorbis** (`NAME.ogg`, decoded by Tremor,
  devkitPro's `3ds-libvorbisidec` + `3ds-libogg`, linked in the Makefile with `$(PORTLIBS)` in LIBDIRS) or 16-bit PCM WAV
  (`NAME.wav`, `wav_open` walks the RIFF chunks; format 1 or 0xFFFE); `.ogg` is tried first, for every folder.
  Mono or stereo, any rate. **Streams** (ndsp channel 0 music, 1 ambient): read from romfs by a thread, the pattern of
  devkitPro's ogg-vorbis example: `ndspSetCallback` signals a LightEvent every DSP frame, and the thread (main priority
  **+ 1**, i.e. below it, so on the user's original 3DS decoding only uses the main thread's waiting time; core −2,
  32 KB stack) refills each of 3 wave buffers × 4096 frames (0.56 s at 22 kHz) that is FREE/DONE. Ogg: `ogg_read`
  calls `ov_read` until full and `ov_pcm_seek(0)` at the end (sample-exact, so loops have no gap; OV_HOLE skipped, an
  error or an empty file stops it); WAV: seeks back to the data start. Switching: `audio_dream(d)` (main.c: night start, a link
  starting, NULL at a night's end) sets `wanted` under a LightLock; `audio_update` (every frame) fades the playing
  stream out over 0.8 s if `wanted` differs, then sets `go`; the thread closes it (`ndspChnWaveBufClear`), opens the new
  one and sets `playing`; it fades in over 1.5 s to the dream's volume. The same name in the next dream keeps playing.
  Mix = volume × `volume_music` / `volume_ambient` (game.txt). **Short sounds** (`sound_get(folder, name)`, kept by
  "folder/name"): decoded whole into linear memory on first use (`ogg_load`: `ov_pcm_total`, then `ov_read` until
  done; or a WAV read straight in), ≤ 512 KB each, 4 MB total, 48 sounds. **Heart monitor** (`audio_cue`, game.txt
  `volume_heart`): its three sounds (`heart/beep`, `hum_flower`, `hum_eye`) load in `audio_init`; the beep plays on
  channel 8 at `volume_beep` (0.12), the hums on channel 9 at `volume_hum_flower` (0.3) / `volume_hum_eye` (0.65; the
  eye's low chord is mostly below what the 3DS speakers play), all × `volume_heart` (game.txt); a new cue clears its
  channel first. **Footsteps** (channels 2–7, the first whose buffer is
  FREE/DONE, never cleared while playing): per tile kind resolved when the dream changes (`steps_for`: the tile's `steps`, else steps.txt by top
  picture via `render_find_texture`, else `default`). One step per half head-bob (`floor((bob + π/2) / π)` changes) while
  on the ground (`vy == 0`) and moving; a landing after falling faster than 4 tiles/s plays one at full volume. Walk 0.6,
  run 0.85 × `volume_steps` × random 0.85–1; pitch × 0.93–1.07; left/right a little to either side; never the same
  sound twice running. **No DSP firmware** (`ndspInit` fails without `sdmc:/3ds/dspfirm.cdc`, which DSP1 dumps): the
  game runs silent and the first night shows the warning "No sound: sd:/3ds/dspfirm.cdc is missing (run DSP1)".
- **Falling asleep** (the end of a night, the user's design 2026-12-06, revised the same day; `ui.c` "falling asleep",
  ui.txt settings). `ui_sleep_update(day_time, day_length())` (main.c, every frame except on the wake screen) fills
  `ui_sleep`: `night` (0..1), `left` (s), `eye`, `vignette`, `lids`, `drain`, `blur`, `shake`, `closing`.
  close = min(`lid_seconds` 10, half the night); dim = min(max(`dim_seconds` 15, close), half the night); the final
  squeeze = min(max(`shake_seconds` 3, 1.5), close). u = 1 − left / close.
  - **Timeline:** from 15 s the top screen's edges darken (`vignette`, full by 10 s) and the colour drains (`drain`,
    1 − left / dim, linear to the end); from 10 s the lids close (with slow blinks) and the world blurs (`blur` = u);
    the last 3 s it shakes; at 0 all is dark. The user asked for the lids at "around 10 seconds" and the darkening
    edges at "about 15 seconds to show that blinking is about to start".
  - **Corner eye:** open × (1 − 0.35 × elapsed / (night − close)) until the lids start, then 0.65 × (1 − lids).
  - **Vignette** (`ui_vignette`): from each side of the top screen a shadow in `lid_colour` (30% of the width / 32% of
    the height deep, alpha 0.78 at the edge, 0.28 at 40% in, 0 at the end; smoothstepped), deeper in the corners.
  - **Lids** (`ui_lids`, drawn with the vignette by `hud_draw_lids()` after `render_world` on each eye's screen target,
    depth test off, the same on both eyes): 0.5 × e² until the squeeze (e = 0..1 over close − squeeze), + 0.5 × s²
    over the squeeze, so they are half shut when the shaking starts and shut at 0. Slow blinks before the squeeze (not
    inside it or its last second before): length 0.5 + 0.9u s, every (3.5 − 2u) × 0.7–1.3 s after, the first 1.5 s
    in; shut fast (30%), open slowly. Shape: each lid is **straight across the whole width**, reaching half × c from
    its screen edge, solid `lid_colour` (080808) to soft/2 before its edge, 70% at the edge, fading out over `soft`
    beyond it; soft = 20 + 30c px. From c 0.85 a full-screen `lid_colour` layer fades in (whole at 1), so they shut to
    black. History: the first version had a red glowing rim, lashes and an almond opening (corners first); the user
    found the rim and lashes "kinda gross and unnerving" (nobody notices those from inside: you notice things blurring
    until it's dark), then asked for "just black or very dark grey" and for the closing and opening "done together
    not the edges being seperate" (Claude took the edges to mean the almond's corners: now straight lids; the
    `lid_rim` setting and the per-eye 3D shift went with them).
  - **Blur** (`blur`, render.c's stretch): r = round(4 × blur) screen px; after the picture, 4 more copies shifted ±r
    in x and y, each blended with a constant alpha of 1/2, 1/3, 1/4, 1/5 (`C3D_BlendingColor`, `GPU_CONSTANT_ALPHA`;
    the picture's own alpha can't be trusted), which averages the five; `C2D_Flush()` before each, since the blend is
    GPU state used at flush. The same blend as red-viper (hardware-tested). Captions fade out by (1 − blur).
  - **Drain** (`drain`): in `render_world`'s stretch, citro2d's `C2D_TintLuma` with `C2D_PlainImageTint(drain_colour,
    drain)`, i.e. a mix toward greyscale × `drain_colour` (the way SnakeEngine's BWShader desaturates; restored to
    `C2D_TintSolid` after the flush). Drain and blur only with `pixel_size` 2+: the direct path has no picture.
  - **Shake** (render.c `shake_setup`, from `ui_sleep.shake` = `shake` × a², a = 0..1 over the last `shake_seconds`):
    roll 0.13, pitch 0.06, yaw 0.08 rad and lift 0.06 tiles at full strength, each two sines (67–149 rad/s, about
    11–24 Hz) × a random 0.75–1.25 per frame. `make_view` applies them (the world view, the sky's turn, the captions);
    only the camera turns and lifts, never moves across the floor, so it can't be pushed through a wall. The lids
    don't shake (they're 2D). `render_photo` zeroes the shake.
  - **End:** at 0 the lids are shut; main.c then runs `PHASE_DAY_END` for 0.6 s (`LIDS_OUT_TIME`, fading to black behind
    them) and wakes. With `lids = off`: no vignette or lids, the old 3 s dissolve (`DAY_OUT_TIME`) and the photo at the
    end; the eye still droops, and drain, blur and shake still work.
- **Chat boxes** (`chat.c`, the user's request 2026-12-07; dream.c `parse_chat` / `place_chats` → `Dream.chats`,
  `chat_spots`). Each frame `chat_update` (main.c, while walking or fading in; `can_talk` only in PHASE_WALK) finds the
  nearest spot within its range (cell centre, flat distance) that you face (within 1.2 rad, or any way within 0.75)
  with no column taller than your eyes in between (grid steps of 0.2). Then a small prompt (the system font's A button,
  U+E000, then `chat_name` or ui.txt `chat_prompt`) waves at the bottom centre of the top screen; A (or `chat_auto`, once
  per visit: `chat_dream` resets it) opens the box: 380 × 70 px at the bottom (`ui_panel_col`, ui.txt `chat_box` at 90%
  and `chat_edge`), a name tab above its left end (`chat_name` colour), sliding in over 0.15 s. Opening splits the line
  at `|` and wraps each page word by word to the box (measured with `C2D_TextGetDimensions` at 0.52) into screens of 3
  lines (max 32 screens), so a long page carries on over more. Letters type out at `chat_speed` (40/s, UTF-8 aware); A
  shows the rest, then turns the screen (a blinking arrow; a square on the last), and closes after the last; B closes.
  A can't reopen it for 0.5 s after it closes (mashing A doesn't loop it). While open main.c passes no buttons and a
  still pad to `player_update`, ignores links and stops the day timer. Drawn by `chat_draw` after `render_world` on
  both eyes' screen targets (depth test off), before the lids. Closed when a fade, a night's end or a new dream starts.
- **Loading picture** (`loading.c`, the user's request 2026-12-07). `gfx/loading.png` → `romfs/gfx/loading.t3x`
  (Makefile `LOADING_T3X`, `tex3ds --atlas`, so any size works), loaded with `C2D_SpriteSheetLoad`, nearest filtering.
  Frame f of `loading_frames` (2) is a slice of the image's subtexture (u split evenly; tex3ds keeps a lone image
  upright), `f = (int)(t / loading_seconds) % frames`; drawn at the top screen's centre by `C2D_DrawImageAtRotated`,
  scale `loading_scale` (2), turned by `loading_wobble` (7°) × sin(2πt / `loading_wobble_seconds` (2)), alpha by
  `C2D_AlphaImageTint` (fades in over 0.25 s, out over 0.4 s at the fade in). Shown for `loading_hold` (1 s) behind which
  the next dream is built; `loading = off` (or no sheet) skips it (one frame). `loading_back`: `sky` (the next dream's
  sky colour, default) or RRGGBB, the colour the dream fades to and from around it.
- **Breathe:** swell = sin(2πt / period); brightness = 1 − amount × 0.5 × (1 − swell) (stage 1's constant); fog start and range
  × (1 + amount × swell).
- **Sky picture** (`sky_picture`): a band in the same `s_sky` buffer after the gradient, `repeat × 4` segments at radius
  0.98 × 8 from the horizon to the gradient's top height, textured from the atlas (its alpha test cuts the see-through
  parts), drawn after the gradient with the same turn-only view, fog off, warp off, brightness 1.
- **Captions** (`draw_captions`, after the stretch, on the screen targets): each `CaptionSpot` is projected per eye with a
  non-tilted `Mtx_PerspStereo`; drawn as citro2d text (scale 1.6 / w, clamped 0.42–0.75, colour F4ECFF with a dark 1-px
  shadow), alpha from the fog, the fade and the spot's `range` (`caption_range`: × clamp(range − flat distance, 0, 1)),
  hidden when a column taller than the line of sight stands between (`in_sight`
  steps the grid every 0.2 tiles). The caption texts are re-parsed into `s_capBuf` (1024 glyphs) each frame.
- **Fade** (texture stage 3): mixes everything toward a colour by the stage constant's alpha; the clear colour is mixed the same
  way. Linking (`main.c`): touch → load the target into the second `Dream` slot → fade out to its sky colour (0.9 s; or
  ui.txt `loading_back`) → `PHASE_LOADING`: the loading picture (below) from its first frame, and on its second frame swap,
  rebuild the mesh, spawn; it lasts at least `loading_hold` (1 s, counting the build) → fade in (1.1 s, you can already
  walk; the picture fades out over the first 0.4 s). Touches are ignored for 1 s after arriving and during fades.
  `C3D_FrameBegin` runs before the game logic each frame: it waits for the GPU, so freeing the old mesh on a swap is safe.
- **Stereo:** two eyes, `Mtx_PerspStereo` (not Tilt: they're drawn upright into textures, see below), iod = slider / 3,
  screen distance 2.0; the right eye is skipped when the slider is 0. Each eye sits 0.48 × iod to the side (up to 0.16 tiles),
  so the near plane is 0.02: eye shift + the near plane's corner reach (1.5 × near) must stay under the player's radius 0.2,
  or with the slider up you could see through a wall you stand against (the user saw it at 0.05).
- **The old-game look** (phase 4a, `game.txt`, read by `render.c`'s `look_setting`; code defaults are all "off", game.txt
  switches them on). With `pixel_size` 2+, each eye is drawn into its own RGBA8 VRAM texture (power-of-two size, the
  bottom-left `400/pixel_size` × `240/pixel_size` used, viewport set to that), then `render_world` stretches it onto the
  screen target with citro2d (`C2D_TargetClear` on the screen target first, then `C2D_DrawImageAt`, scale = pixel_size,
  nearest filtering, depth test and blending off, `C2D_Flush()` after;
  subtexture top v = used height / texture height, bottom 0: the picture comes out upright). With `pixel_size` 1 (`s_direct`)
  the world is drawn straight onto the screen with `Mtx_PerspStereoTilt`, exactly as before 4a, and no eye textures exist.
  - `wobble` (picture pixels): the vertex shader snaps xy/w to a grid of that many picture pixels (`snap` uniform; 65536 = off;
    in the direct path the grid is 240 × 400, since the tilted projection's x runs along the 240 side).
  - `warp` 0–1: affine texture mapping. The atlas is switched to `GPU_TEX_PROJECTION` (only when warp > 0) and the shader sends
    (uv·k, k) with k = 1 + warp·(max(w, `WARP_MIN_W` 0.25) − 1) as texcoord0 + texcoord0w; the GPU's perspective-correct
    interpolation then divides it back to screen-linear. Subtle on 1-tile floor quads; most visible up close and while moving.
    The floor on w matters: against a wall, looking along it, the user could see through it on hardware (not in Azahar).
    The wall piece beside you has corners behind the eye (w < 0), and near-plane clipping mixes (uv·k, k) with a negative
    weight, extrapolating the coordinate far outside the picture into transparent atlas space, which the alpha test cut out.
  - `frame_rate` 30 or 60 (`C3D_FrameRate`).
  - `lamp_pictures` (comma list, default `lamp`): pictures that make a glowing tile give light while shown (see Lamp light).
  - **History:** the first build hung the user's 3DS on the first frame (lit black screens) while Azahar ran it. Found by
    reading hardware-tested code instead of test builds: the shader wrote `outtc0.xy` and then `outtc0.z` (texcoord0w) in
    two instructions; sms-3ds documents that exact lock-up. Now every output is one whole-register `mov` and texcoord0w has
    its own register (see the workspace CLAUDE.md gotcha). That build started on hardware, but the top screen was garbled
    (black/blue strips, pure cyan, stray cyan text in the right eye). Removing the 16-bit screen didn't change it. The cause:
    the screen targets were no longer cleared (the stretched picture covers them), and VRAM holds old HOME Menu data on a
    real 3DS (Azahar zeroes it), so citro2d's depth test failed against leftover depth values. Now `render_world` clears both
    screen targets with `C2D_TargetClear` and turns the depth test off for the stretch. That works on hardware (3.1 ms).
- **Gradient sky** (`sky_top`, phase 4b): `build_sky` fills `s_sky` (12 sides × 12 vertices): a cylinder of radius 8
  around the eye, `sky` at eye height and below, `sky_top` at 0.6 × radius (31°, about the top of the view, since there is
  no looking up), cones above and below. `draw_eye` draws it first with a turn-only view (it never gets nearer), texture
  stage 0 switched to the vertex colour (`set_stage0(false)`), fog off (fog uniform start 1000), depth test off and no depth
  writes; then restores all three. The fog still fades the world toward `sky`, the horizon's colour. Not drawn when
  `sky_top` is absent or equals `sky`.
- **Player** (`player.c`): eye 0.7 above the feet, radius 0.2, step-up 0.4, headroom 1.0, walk 2.2 / run 4.0 tiles/s, turn 2.4 rad/s,
  gravity 12. Moves one axis at a time (slides along walls); solid objects block as circles. The camera eases up after a step; a
  small head bob while walking. `player_update` returns the touched tile kind with links (or -1).
- **HUD** (`hud.c`): "Day N - dream name"; left: the heart (throbs on each beat), the bpm (pink at 110+), and the green sweep
  trace with a 6-column gap ahead of it; right: a 100-px chart or (SELECT) the minimap (cells brighter = higher, warm = roofed, pale dots =
  objects, a pink arrow for you), up to two warnings in place of the controls line, GPU/CPU ms. `hud_draw_wake` draws the wake
  screen (both eyes on top when the 3D slider is up).
- **The surreal HUD** (phase 4c, `ui.c` + `romfs/ui.txt`, read once by `ui_init()` from `hud_init()`; code defaults =
  the shipped file). Every colour, the HUD's words and the switches are in ui.txt.
  - Background: `C2D_DrawRectangle` with four corner colours, each drifting between `bg_top` and `bg_bottom` (slow sines).
  - Panels (`ui_panel`): a rounded rectangle (radius 9) outlined by 64 points, each pushed along its normal by two sines
    of arc length and time (`wave` pixels); a triangle fan from the centre in `panel`, the outline in `panel_edge`. One
    behind the monitor, one behind the chart/minimap, one behind the wake chart. Depths: background 0.1, panels
    0.3, contents 0.5+.
  - The title drifts apart for 3.5 s about every `drift` seconds (± 40%): `ui_drift_text` parses each letter (whole UTF-8
    characters) and offsets it by sines, amount = sin(π × elapsed / 3.5).
  - The eye (`ui_eye`, bottom-left corner): an almond of triangle strips (dark outline, white), the iris shifted by your yaw
    (north = up, east = right), blinking every 3–9 s (0.22 s). It is also the night's clock (see Falling asleep): its
    opening × `ui_sleep.eye`, and its blinks grow from 0.22 to 0.67 s and from every 3–9 s to every 6–19 s over the
    night. The halo (`ui_halo`): a ring of lines over the heart, bobbing.
  - Chart labels: `label_calm`/`uneasy`/`bright`/`dark` lists, one word each picked per night (`ui_new_night()` in
    `start_night`). On the small chart the left/right labels sit inside the box.
  - Heart shapes (`glyphs`, heart.c): a link's jolt, or a fall reaching 30 bpm of fright (once per fall), makes the sweep
    write a 44-column shape instead of the beat (the beat keeps time underneath): an almond eye or the outline of a
    five-petalled flower (sampled from r = 0.55 + 0.45 |cos 2.5θ|). The bottom line is `heart_trace_lower()` (NAN where
    there is none); the centre column carries a mark (`HEART_MARK_PUPIL` / `BLOOM`) where hud.c draws a dot.
  - **Wake photograph** (`photo`): when a night starts to end (a fall, or with `lids = off` the timer; with lids on, at
    `shake_seconds` before the end, the last steady view, `snapped`), main.c calls `render_photo()` before
    `render_world` that frame: the view without fade into a 256x128 RGBA8 VRAM texture target (200x120 used, linear
    filtering, `Mtx_PerspStereo`, same `draw_view` as the eyes). The wake screen draws it at −2.6° on paper with a shadow
    and two tape strips, tinted 38% toward cream (`C2D_PlainImageTint`, blend 1 − 0.62 × fade-in), with blending off for the picture (as in the
    stretch), fading in from the background over 1.2 s; "Day N" moves above it and the wake line below. Without the
    video memory for it there's no photo (the old layout).
- **Text parsing** helpers shared by dream.c, day.c and heart.c are in the workspace's `shared/text.c` (+ `text.h`; the Makefile adds `../../shared` to SOURCES and INCLUDES, and Crappy Crafty uses it too) (BOM/CRLF-safe line reading, comments, numbers,
  hex, and `text_settings()` for `key = value` files like game.txt: each module reads only its own keys).
- **Building:** the Makefile makes the `.3dsx` depend on every file under `romfs/`, because the template only rebuilds it when the
  code changes (an edited dream would ship stale in the `.3dsx`).
- Every frame the 3D state is fully re-bound (citro2d changes it), and `hud_prepare_2d()` (used by render.c's stretch and by the
  HUD) restores blending, turns off the alpha test and resets texture stages 1–3 after `C2D_Prepare()` (citro2d doesn't set those).

## Sounds (`romfs/audio/`)
- `music/` songs, `ambient/` loops, `steps/` footsteps, `heart/` the monitor's sounds (all `.ogg`), `steps.txt` (floor
  picture → footsteps, commented). Claude's are made with `tools/make_sounds.ps1` (C# compiled by PowerShell's
  Add-Type, fixed seeds, 22050 Hz, written as WAVs to a temp folder, then mono Ogg through ffmpeg's libvorbis: quality
  2 ambient, 3 music, 4 steps and heart; needs ffmpeg on the PATH, installed here with winget as Gyan.FFmpeg); about
  0.45 MB in all (steps 120 KB, heart 24 KB), plus the user's `music/lullaby.ogg` (160 KB): ambient `night_garden` (crickets + breeze,
  16 s), `hallway_hum` (mains hum and buzz with flickering bursts, 12 s), `pier_water` (swells and lapping, 15 s),
  `hollow_wind` (sweeping band-passed wind with a whistle, 15 s), `dream_drone` (an unresolved D–A–F–C chord, beating,
  with a faint shimmer, 16 s); music `music_box` (an original 8-bar A-minor tune at 80 bpm, music-box tines with an
  echo, 24 s); steps `grass1-3`, `stone1-3`, `wood1-3`, `water1-3`, `soft1-3` (0.35 s, about 5 KB each). **wood**
  (redone 2026-12-06: the first version, three clean decaying sine tones, sounded like bamboo): a heel and then a toe
  noise burst (50 ms apart) through six damped band-pass "body modes" (140–880 Hz, Q 3.5–5), a small 85 Hz thump and
  a soft scuff, low-passed at 2.6 kHz: a dull, hollow plank knock. Heart: `beep` (90 ms, 1 kHz with a little 2 kHz),
  `hum_flower` (a high C major chord, C5 E5 G5 C6, few harmonics), `hum_eye` (a low A minor chord, A2 with a beating
  second A, C3 E3, more harmonics, darker), both 1.2 s with a gentle vibrato, swelling in over 0.35 s and fading over
  the last 0.45 (the shape takes about 1 s). Loops are
  seamless: the extra seconds rendered past the end are crossfaded over the start (music: the tail is added onto the
  start), and drone/hum frequencies are whole cycles per loop. The user's own songs: export them as Ogg Vorbis
  (Audacity: File > Export Audio) and add them in the Dream Maker, which copies .ogg files as they are.

## Meta art
- `meta/icon.png` / `meta/banner.png`: placeholder dizzy face (x eyes, red bump, stars) on `#2B1E45`. `meta/banner.wav`: 1.2 s
  falling "bonk" plus a three-note twinkle. Generated by PowerShell; replace freely.
- **Moving banner (2026-12-07, the user's request: "the stranger scrolling to the left" over a background from the
  game).** `meta/banner3d.txt` (commented settings) makes `make cia` build a 3D CGFX banner with the workspace's
  `tools/banner3d.py`: `meta/banner_back.png` (200 × 120, the pier from the spawn looking north, photographed in
  Azahar at pixel_size 2 and halved, so one picture pixel = the game's own 2 × 2) fills the top screen, and
  `gfx/objects/stranger.png` (the dream sprite, so repainting him updates the banner) scrolls right to left as an
  endless row of strangers right next to each other (the user's follow-up: `spacing = touching`, i.e. his painted
  width, 30 px × 2 = 60 screen px; 13 of them, 40 screen px a second, a 4.5 s loop that moves the row three places
  so it joins seamlessly; `spacing = none` brings back the single stranger crossing). 2 screen pixels per sprite
  pixel, feet on row 196, standing 4 units in front with the 3D slider. The row is one mesh on one moving node, the
  same hardware-safe animation as a single sprite. The loop is 10 s (the HOME Menu's spin), and the row's speed is
  rounded so a loop moves it a whole number of places (17 strangers at 42 screen px a second).
  **On the real 3DS (2026-12-07) the HOME Menu spun the whole banner like a 3D title**, through three versions
  (pictures under a COMMON node, no COMMON node, under a billboard node). The fourth copies pokeplatinum-3ds's
  hardware-tested layout: the pier on its own screen-facing billboard bone, the row under an `autorotate` bone
  that turns against the spin (see `tools/banner3d.py`'s docstring): **that one stands still on the user's old 3DS**
  (2026-12-07, sent over a copy that had spun, so CIA Receiver's delete-then-install was enough to refresh it).
  The HOME Menu then cut the edges off in an oval; a ruler picture measured it (see the workspace CLAUDE.md), and
  the banner now has a frame just inside it (`frame = 2B1E45`, a `B8A6E8` rim, 10 px; the app icon's purple)
  that the strangers walk in and out from behind. **The user approved it on the 3DS** (2026-12-07: "the banner is good"). The HOME Menu may keep
  showing an old banner until the title is deleted (System Settings → Data Management) and installed again.
  It also writes `meta/banner_preview.gif` (the top screen at 2×, for looking at). Without the settings file, or
  without Python/pycgfx, the build falls back to the still `banner.png` (with a note). Azahar can't show the HOME Menu; if it
  misbehaves on the 3DS, first set both formats in banner3d.txt to RGBA4
  (pycgfx's own, the most hardware-tested), and failing that delete banner3d.txt to get the still banner back.
