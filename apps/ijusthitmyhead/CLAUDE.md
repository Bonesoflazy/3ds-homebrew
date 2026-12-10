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
  Crafty's; commands at its top: wait, hold, circle, tp X Z [YAW], shot, log, menu), writes BMP shots from its framebuffers, logs
  "end" when the script is done and carries on with nothing pressed (never quits). A script without a `menu` line
  skips the main menu and starts a night in save 1, in `first_dream` on its start tiles (with `menu` it starts on the
  title page; `log` also prints the clips open and their quads); `tp` then moves you (the garden's stranger is at cell 19, 12: `tp 18.3 12.5 1.5708`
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
- **Building approach (agreed):** dreams are commented text grid maps in `romfs/dreams/` (the user prefers content in
  text files), and the art is 2D PNGs: wall/floor textures and standing "billboard" objects that always face you. Since
  2026-12-08 also simple box models (PS1-style, made of textured boxes in the Dream Maker's Models tab, saved as text in
  `romfs/models/`), at the user's request; still no outside 3D modelling program.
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
     - **Next:** more gateway types (the user's idea; to design with them). Possible later: rare random events. (Sound
       is done: see "Sound" under phase 4; the walkable preview is the Dream Maker's 3DS view, 2026-12-08.)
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
     - **Sprite sheets** *(done 2026-12-08, checked in Azahar and headlessly; not yet on hardware)*: the user asked, after
       watching a playthrough of LSD: Dream Emulator, for "moving objects and textures that move with sprite sheets (like
       the loading gif)" as two updates worked on together. Update 1 is the sheets: they chose to mark them in the file
       name (`candle_x4.png`, over a tile word or a sheets.txt); see the dream format "Moving textures" and Engine
       "Sprite sheets".
     - **Things and box models** *(update 2, done 2026-12-08; checked in Azahar (picture things pacing and circling,
       tables wandering and spinning, with the wobble) and headlessly; not yet on hardware)*: the user wanted moving
       objects as **separate things placed anywhere "on top of things"**, not tied to tile kinds, "to prepare for later
       adding 3d objects and making cool new ideas", "a defined item" (defined once, copies placed), each movement its
       own choice (back and forth, wander, toward / away from you, fly across; circle added). Then: "very basic (ps1 kinda
       quality) 3d models that can be used with these (Like LSD: Dream Emulator)", made **in the Dream Maker** ("made as
       good as blockbench i hope", chosen over Blockbench/Blender files), **whole-model motion** only (no pose frames),
       both in one update. See the dream format "Things", Engine "Things" / "Box models", Dream Maker "Things" / "Models".
       Example model `romfs/models/table.txt`; no shipped dream uses things yet (content left to the user). Possible
       later: pose frames (a model per pose, flipped like a sheet), models as tile objects.
     - **Main menu, saves, settings and clips** *(2026-12-09, one update at the user's choice; checked in Azahar with the
       quiet test; not yet on hardware)*: after watching LSD: Dream Emulator the user asked for "short, weird pixelated
       videos from the real world with weird colours or flashbacks on a main menu", a main menu with **save files that
       have their own menu** (options about that save, its flashbacks), and **settings**, above all one to brighten
       dark places ("the 3ds screen kinda just becomes a mirror in dark areas", hard to show a friend at school);
       "efficiently and not too much to take out of the experience and just enough to feel weird", the clips their own,
       as small as possible ("it's kinda just cool to see how small it is"). Their choices: clips play **behind the
       menu, rarely between dreams, on things in dreams and on the wake screen**; flashbacks = **both** past nights'
       photos and the clips seen; settings **brighten, the four volumes, the old-game look, the fps counter, night
       length**. See Engine "Main menu", "Saves", "Settings", "Video clips", the dream format's `video`, Dream Maker,
       and "Video clips" under Tools. Placeholder clip: `fan` (a ceiling fan from below, Claude's,
       `tools/make_placeholder_video.py`).
     - **Dream colours and gentler clip effects** *(2026-12-09, checked in Azahar and headlessly; not yet on
       hardware)*: the user asked to put effects "at certain degrees set in a map (contrast, saturating etc...)" and
       found the clip effects too strong ("barely noticable so it feels like something is off"). Per-dream
       `contrast`, `saturation`, `hue`, `invert` (Engine "Colours"); clip effects scaled by `video_colour_amount`
       (Engine "Video clips"). Effects that move over time on the world (like a clip's drift) weren't done: grading
       is once per dream; a moving one would need a GPU colour matrix with no hardware-tested pattern found yet.
     - Also offered, not yet agreed: an objects/roofs layer separate from tile kinds (placing objects and roofs anywhere without
       using up tile kinds), and redrawing the objects at 16 px per tile to match the textures.

## Days, the chart and saving (phase 2b)
- **A night** (`main.c` phases): fade in from black (2 s) into tonight's first dream → walk and link → the night ends when
  `day_minutes` (`romfs/game.txt`, 4) runs out (your eyelids close over the dream, see Engine "Falling asleep", then 0.6 s
  of dark; with ui.txt `lids = off` the old 3 s dissolve to black) or, in a dream with `edges = fall`, when you drop 1.5 below its
  lowest floor (flash to white, 1 s; you keep falling, no control), or when you touch a tile that links to `wake` (the same
  white jolt; see Links) → **wake screen**: top "Day N" + a wake line fading in, bottom
  the chart with the new day's dot in yellow; after 1 s, A sleeps again (next night), START opens the main menu. The day timer runs during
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
- **`romfs/ui.txt`:** the HUD's colours, words, nightly chart labels, switches (wave, drift, eye, halo, glyphs, photo, map_fog), the corner readout (readout),
  the end of a night (lids, dim_seconds, lid_seconds, drain, blur, shake, timer_numbers), show_warnings (off), the chat boxes (chat_box,
  chat_edge, chat_text, chat_name, chat_prompt, chat_speed) and the loading picture (loading, loading_frames,
  loading_seconds, loading_hold, loading_wobble, loading_wobble_seconds, loading_scale, loading_back); see Engine, "The
  surreal HUD", "Chat boxes", "Loading picture".
- **Saves** (since 2026-12-09, three of them, picked in the main menu): `sdmc:/3ds/ijusthitmyhead/saveN/chart.dat`
  (N = 1..3), written through save.c's background writer (to `chart.dat.tmp`, then renamed) when a night ends.
  Little-endian: u32 magic `0x4A484D49`, u32 version 1, u32 days_total, u32 count, then `count` × (float calm, float bright),
  oldest first. Keeps the last 365 days (days_total keeps counting, so the day number goes on). A bad or missing file = a fresh
  start; a failed write shows a note on the wake screen (and the menu). A `chart.dat` in the folder itself (from before the
  menu) becomes save 1's the first time the game starts. Each save's folder also holds `seen.txt` (the clips it has seen)
  and `night0001.pic` ... (its flashbacks); see Engine "Saves". `day_shutdown()` / `save_exit()` wait for writes before exit.

## Controls
Circle Pad or D-pad: up/down walk, left/right turn (tank-style). L/R sidestep. Hold A to run. X looks up, B looks down
(at most 60° either way, 1.5 rad/s; level again on every arrival). The user's request, 2026-12-08 (run was on B before).
A talks to something with a chat box (when the "A" prompt shows: a fresh press opens it, so running into range while
already holding A doesn't); in the box A shows the rest of the page, then turns it, and B closes it. On the wake screen A sleeps again. START opens the **main menu** (it quit the game before 2026-12-09): from a night it offers "Back to the dream"; Quit is there. The chart is saved at the end of each night, not when you leave one.
The game opens on the main menu; playing a save starts a night in `first_dream` (see Days). In the menu: up / down
choose, A goes in, B goes back, left / right change a setting or look through flashbacks.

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
- **Colours** (2026-12-09, the user's request: "put certain effects at certain degrees set in a map (contrast,
  saturating etc...)", after the clip effects): settings `contrast` (0–3, 1 = as painted), `saturation` (0–3),
  `hue` (−360..360 degrees), `invert` (0–1). Warnings `contrast must be 0 to 3 (like 1.2)` and so on. See Engine
  "Colours".
- **Moving textures:** `frames a,b,c` (the top picture, then these in turn, at `fps`, default 4; each the same pixel size as the
  top picture, max 16) or `scroll X Y` (tiles a second; X right = east on a floor, Y down = south; the top picture must be from
  `gfx/textures` with power-of-two sides). Not both (frames are dropped with a warning). Side faces move too when side = top.
- **Sprite sheets** (2026-12-08): a picture whose name ends in `_xN` (N 2–16, e.g. `candle_x4.png`) holds N frames side by
  side, equally wide; the width must split evenly, or it's an ordinary picture (the Dream Maker lists a problem). Wherever
  it's used it is one frame's size and plays its frames at the tile's `fps`: as the top (before any `frames` list; it
  can also `scroll` since 2026-12-09, the user's `Binary_x2`: `TileDef.scroll_sheet`, see Engine "Sprite sheets"; a
  frames list is still dropped with scroll), as the object (before `object_frames`), as
  a side that isn't the top (on its own, `side_frames`), as `sky_picture` (4 a second); in a `frames` / `object_frames`
  list it adds all its frames. Lists stay at 16 frames (`MAX_FRAMES`, was 8); over that: "frames: more than 16
  pictures". A roof shows the first frame, unless it uses the top's picture: since 2026-12-09 it then moves with the top (it joins the `ANIM_TOP` group, `ceil_anim` in build; the user's 1010101 roofs stayed still) and with random_frames picks by `piece_variant(x, z, x + 1, z + 1, ceiling)`, apart from the floor. A lamp sheet (`lamp_pictures`) is a lamp in every frame.
- **Video clips** (2026-12-09): the tile word `video CLIP` shows `romfs/video/CLIP.ijv` playing as the tile's object
  (with an `object` too, the clip takes its place), and `thing NAME video CLIP` makes a thing one (a picture, a model or a
  clip; a clip and a model: "thing "a" has a video and a model; the video is left out"). Sized 1 tile wide × `size`, as
  tall as the clip's shape (`object_size` in dream.c, things.c), at full light (a screen), looping; bob, hover, pulse,
  shy, ghost and links work as for objects. At most 4 different clips a dream (`MAX_DREAM_VIDEOS`; "more than 4 clips
  in one dream"), 64 objects or things showing each (`VID_QUADS`). A missing clip: `no clip "x" in video/`; one that
  won't open: `clip "x" couldn't be opened (too big or broken?)`. A thing needs `picture`, `model` or `video`
  ("thing "a" needs a picture, a model or a video").
- **`random_frames`** (2026-12-09, the user's request: switch "in the sheet or out of chosen textures randomly"): a
  tile word (every picture the kind switches between: frames, a sheet top / side / sliding sheet, object_frames) and
  a thing word (its sheet's frames). Each step (1 / fps) render.c `frame_pick` takes a hash of the step number and a
  salt (the tile's letter, or 1000 + 31 × a thing name's first letter + its second) instead of step % n: both eyes
  agree, repeats can happen (with 2 pictures, "in turn" would be the only no-repeat order). **Each cell its own**
  (the user: "a room of binary ... all kinds of different number"): render_build splits such a kind's moving faces
  into `VARIANTS` (8) groups by `cell_variant(x, z)` (a scattered hash), each with salt letter + 256 × (variant + 1)
  (`variant_frame`); a floor goes in its cell's variant, but **each picture-sized wall piece in its own**
  (`piece_variant` from the face's middle and the piece's bottom, checked in `wall()` through `Emit.pick`: the user
  saw 2-high walls make columns of one number); a cell with wall effects uses its own cell's variant for all its
  faces; a tile object salts by its cell, a thing
  by its index (+ 7919 × i). So 8 different pictures at most at once across a floor, which reads as random. Ranges:
  `MAX_RANGES` doubled; a kind is left whole (variant -1) if splitting would overflow it. Lamp flicker (`glow_on`)
  still follows the kind as a whole. The Dream Maker: "in a random order" under Moving (`#randomFrames`,
  when the tile switches pictures at all; a sliding sheet now also gets a Speed box) and on a picture thing with a
  sheet (`#thingRandomFrames`); the view's `framePick` copies the hash (`Math.imul`). Fixed with it: editing a tile
  whose only animation was a sheet dropped its `fps`.
- **`walk_through`** (2026-12-09, the user's request: "is it possible to make walk through walls"): a tile word; the
  tile is drawn as usual but doesn't block. Where you stand on each cell is `Dream.floor_h` (`dream_floor`; set by
  dream.c `set_floors` after `place_objects`): a tile's height, or for a walk_through cell the lowest floor of the
  solid tiles next to it, spread through thick walk_through walls (passes until nothing changes; none near = its own
  height). player.c (`cell_ok`, `ground`, the standing-on link check, `player_spawn`), things.c (`floor_at`,
  `can_go`) and main.c's test `tp` use it, so things walk through too; sight lines (captions, chats) still treat it
  as a wall. A link on it fires once you're inside (no bump). The Dream Maker: "you can walk through it (a fake
  wall)" (`#walkThrough`, after the sides), "walk-through" in the kind's description; the view's `floorsOf` /
  `floorOf` copy set_floors. Checked in Azahar: walking east through a 2-high fake brick wall to the far side at
  floor height. **Its inside** (the user walked in and found no floor or walls): render.c `walk_inside` (in the
  static group, like `cell_base`) draws a floor at `floor_h` with the top picture of the tile it came from
  (`Dream.floor_kind`, spread with floor_h) and each solid neighbour's side facing in, from that floor up to this
  cell's top; open toward other walk_through cells and wall-effect cells. The view's `walkInside` copies it
  (`W.floorTile`). Checked in Azahar: inside a fake wall line you see brick on both sides, the end wall and the
  grass under you.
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
- **Things** (2026-12-08; dream.c `parse_thing` / `parse_place`, resolved after the chats): `thing NAME [picture PIC |
  model MODEL] [size S] [ghost] [face] [link a,b] [move still|pace X Z|wander R|follow R|flee R|fly X Z|circle R]
  [speed V] [hover H] [bob A] [pulse A] [shy D] [spin DEG] [fps N]` defines one (defaults size 1, speed 1, fps 4);
  `place NAME X Z [TURN]` puts a copy there (free tile coordinates from the map's top-left, TURN degrees, 0 = north).
  Both a picture and a model: the picture is dropped with a warning. A picture thing is sized like an object (32 px a
  tile, sheets play); `face` mirrors it while it heads left across your view, so paint them facing right. Links work
  as a tile's (`wake`, `any`). Limits: 32 things (`MAX_THING_DEFS`), 64 places (`MAX_THINGS`), 16 models a dream
  (`MAX_MODELS`). Warnings: `thing "a" needs a picture or a model`, `thing "a": no model "x"`, `move needs still, pace
  X Z, wander R, follow R, flee R, fly X Z or circle R`, `pace needs X and Z, not both 0`, `wander needs a distance
  above 0`, `thing "a" is defined twice`, `no thing "x"`, `place 9 0.5 is outside the map`, `place needs a thing's name
  and where (X Z)`, `thing "a" has a picture and a model; the picture is left out`.
- **Box models** (`romfs/models/NAME.txt`, model.c; format notes at the top of `table.txt`): lines `box X Y Z W H D
  [rotate RX RY RZ] [pivot PX PY PZ] [tint RRGGBB] [all|top|bottom|north|south|east|west PIC|none]...` in sixteenths of
  a tile (Blockbench's unit), x east, y up, z south; the model stands on 0 0 0 and faces north (-z); rotation x, then
  y, then z about the pivot (default the box's middle). Each face shows its whole picture (a sheet's first frame).
  64 boxes a model (`MAX_BOXES`). Warnings name the model and line (`model w line 2: no picture "x"`, `unknown word`,
  `box needs a corner and a size (6 numbers)`, `rotate/pivot needs 3 numbers`, `tint must be 6 hex digits`, `model x:
  more than 64 boxes`, `model x has no boxes`). Only models a dream's things use are loaded.
- `map:` … `end`: rows, north at the top. Comments don't work inside the map (rows may contain `#`).
- Limits: 64×64 cells, 64 tile kinds, 8 links per tile, one object per cell (`MAX_OBJECTS` = 64 × 64; 256 until 2026-12-08, when the user's Orchard with 630 trees lost its lower rows, then 1024 until it grew to 1074, 2026-12-09), 64 dream files. Problems (unknown picture/word/char, no
  spawn) become **warnings on the bottom screen** instead of crashing; only a missing first dream or map is fatal (error screen).
  Since 2026-12-07 they show only with ui.txt `show_warnings = on` (off: the user wants no warnings in the game as it moves
  from making to playing; the Dream Maker lists them). A dream line `ignore <warning words>` (written by the Dream
  Maker's dismiss button) drops that warning: `dream.c read_ignores` reads them all first (16, 191 letters each), and
  `dream_warn` compares the words without the `line N: ` in front (line numbers move) to each, exactly. Numbers in
  warnings must be written as the Dream Maker writes them (`%g`, not `%.2f`) or the match fails.

### The dreams so far
| File | Name | Mood | What's there | Links |
|---|---|---|---|---|
| `garden` (`first_dream` in game.txt) | Pavilion Garden | 6 2 | the user's `lullaby` over `night_garden`; walled garden, sliding sunken pond with teeth in it (the user's) and an eye hovering over it, hedge garden with a tower, roofed pavilion up two steps with a stranger captioned "You seem to like visiting here quite often..." (seen within 5 tiles; the eye says "Please...", also within 5; both the user's words), lamps glowing warm in the dark (darkness 0.2, glow 14), lilac trees, a chair; start and spawn in a hedge pen | stranger → pier; tower → BrickFlowerTeeth; door in the east wall → hallway; teeth → BrickFlowerTeeth |
| `hallway` | The Long Hallway | −4 −5 | ambient hallway_hum 0.3; 26-tile corridor, warm and dim (fog 1.5–9), breathing (`breathe 0.3 7`), flickering lamps in alcoves lighting the dark (darkness 0.7, glow 12), a chair, a flower | end door → garden; side doors → any; flower → pier |
| `pier` | Pier over Nothing | 3 −3, `edges = fall` | ambient pier_water 0.3; sliding water far below (the user's, height −5, `link wake`: land in it and you wake); lamp-lit plank pier (darkness 0.5, glow 14) over an empty teal sky darkening overhead (`sky_top`), shy chairs at the far end (they vanish as you come near), a flower (the user's) | stranger → garden or hallway; flower → any |
| `BrickFlowerTeeth`, `Water`, `Forest1`, `PierMaze`, `Wobbly1`, `Stone1` | (the user's own) | | made by the user in the Dream Maker (the first three: ambient dream_drone, hollow_wind, hollow_wind) | |

## Dream Maker (PC dream editor)
`tools/dream_maker.bat` opens `tools/dream_maker.html` (+ `dream_maker.js`, no libraries) in Chrome, or Edge if Chrome is
missing. "Open folder..." takes `apps\ijusthitmyhead` (File System Access API; the handle is remembered in IndexedDB
`ijhh-dream-maker`). It edits `romfs/dreams/*.txt`, `romfs/models/*.txt` and `first_dream` in `romfs/game.txt`.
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
  fractions of the view); click a box to open that dream, or a label to open that tile kind. **Middle-button drag**
  moves the whole graph (the user's request, 2026-12-09; `S.gpan` in pixels, kept in localStorage
  `ijhh-dm-graph-pan`; drawing is translated by it and the hit tests subtract it; a dragged box stays inside what
  you can see at the time).
- **Pictures:** the picker has "Add a picture..." in each group: it copies a PNG from anywhere on the PC into `gfx/textures`
  or `gfx/objects` (name cleaned to lowercase letters, numbers, `-`, `_`, at most 31; refuses names used in the other folder,
  asks before replacing one in the same folder, refuses images over 1024 px) and picks it for the slot that opened the
  picker. PNGs saved into those folders by a paint program are picked up by the 1.5 s poll (it compares the folders' file
  names and dates) and reloaded. Picture problems (shown for every dream): a space or odd character in a file name (breaks the
  Makefile's wildcard), names over 31 letters (render.c `TEX_NAME_LEN`), more than 128 pictures (`MAX_TEX`), any side over
  1024, the same name in both folders, and the pictures' total area over 75% of one 1024x1024 sheet (tex3ds's largest atlas;
  a problem over 100%). **Sprite sheets:** `picEntry` keeps `w` as one frame's width (everything sizes by it), `fullW` and
  `n`; `drawPic` draws the first frame; the picker labels them `x4`; a name ending in `_xN` that can't be cut is a
  (yellow) problem; `sheetExtra(name)`. The parser counts a sheet as all its frames in frames lists
  (`t.nFrames` / `t.nObjFrames`) and gives the game's sheet warnings without changing the words it keeps. The tile
  editor shows **Speed** when Moving is "no" but the top or side is a sheet (it plays by itself), and for an object
  sheet. The 3DS view plays sheets: a frame is `"name#j"` there (`corners` gives its slice), `framesOf` /
  `objFramesOf` / `sideFramesOf` expand them, and the shader's `uUvXf` (scale + offset, since pictures there aren't
  in one atlas) moves a face from its picture's corners to the frame's.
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
- **3DS view** (`tools/dream_view.js`, `window.DV`; the user's request 2026-12-08, the first of their list of ideas:
  "see what the map would look like on the 3ds in the editor"). The "3DS view" button in the map toolbar opens
  `#viewWrap` under the map: a WebGL 2 copy of the game's top screen (no 3D slider, HUD, chats or end-of-night
  effects), walkable, following edits. It ports, and must be kept in step with: render.c's mesh and groups
  (`buildGroup`: columns, walls stacked from the bottom in picture-sized pieces, roofs, the shades, `cell_base`,
  bobbing cells' longer sides), lamp light (`lightUpdate`, `glowOn` with `lamp_pictures`, rebuilt when a lamp
  switches), frames / scroll (`uvoff`; a scrolling picture gets its own repeating texture), wall effects
  (`cellFx`: lift, pulse, shy, fade; faded cells last, farthest first, blended), billboards, the gradient sky and
  sky picture, breathe, captions (`drawCaptions`, canvas text sized and letter-spaced to match the 3DS font);
  world.v.pica's wobble snap, warp (uv·k, k divided in the fragment shader) and per-vertex fog; game.txt's
  `pixel_size` (the canvas is 400/pixel × 240/pixel, stretched pixelated), `wobble`, `warp`, `lamp_pictures`
  (not `frame_rate`: see the speed limits below); player.c's walking (`updatePlayer`, `canStand`, `ground`). Pictures are separate
  textures (no atlas), each with the atlas's half-texel inset; a missing one is magenta and black. Controls (the
  picture must have focus; its keys don't reach the editor's tool keys, Ctrl/Alt ones do): W/S or up/down walk,
  A/D or left/right turn, Q/E sidestep, R/F look up / down (`pitch`, `lookOf`), Shift runs; Alt+click on the map
  stands there (`DV.standAt`); "Start again"
  spawns like a night (start tiles, else spawn tiles, else the first tile; `facing`). Touching a tile with links
  only says where it would lead (in `#view3dInfo`); falling 30 below the lowest floor starts again. The map shows
  you as a pink arrow (`DV.mapDrawn`, called at the end of `drawMap`). `sync()` rebuilds everything when
  JSON of the dream, game.txt or the picture count changes. **Kept light** (the user, 2026-12-08: it lagged a video
  playing beside it, and it only needs to show whether things look and work right): 30 frames a second while the
  picture has focus, 8 otherwise (`FPS_ACTIVE` / `FPS_IDLE`); edits looked for every 250 ms (at once on a dream
  switch); the arrow and the things' live spots drawn on a see-through canvas over the map (`#mapTop` in
  `#mapStack`, `drawTop()` in dream_maker.js, which also draws the hover square), never by redrawing the map:
  the user found the pier lagging (2026-12-08) and the full map took 8.5 ms there against 0.01 ms for the layer
  (timed on the real clock, see the workspace CLAUDE.md); the mouse moving over the map redraws only that layer too;
  the mesh in one WebGL buffer per picture batch, uploaded once per build (`buildMesh`, freed by `freeBuffers`),
  only the objects and sky streamed each frame; the sky mesh cached; the caption layer untouched in dreams without
  captions; `powerPreference: 'low-power'`, no `preserveDrawingBuffer`. 2× size by default when the centre
  column has room for it and the map, else 1×. Checked against the game in Azahar (2026-12-08, the same four
  garden spots: the start, the pavilion from 3 and 6 tiles, the pond diagonally): the same picture, apart from the
  font, which was then matched.
- **Things** (2026-12-08; the left panel's Tiles / Things switch, `setMode`, `#tilesPane` / `#thingsPane`): the list
  (`#thingList`: icon, name, what it is and does, copies), `#newThingBtn`, and the editor (`#thingEditor`: name, which
  renames its places; Looks picture / a 3D model (`#thingLooks`, `#thingModel` with "New model..." and Edit); size;
  ghost; turns toward where it goes; Moves (`#thingMove`, then `#thingMx` / `#thingMz` or `#thingRange`, `#thingSpeed`);
  spin / hover / bob / pulse / shy / fps (`data-key`); Leads to (`#thingLink`); a note; Copy, Delete). With a thing
  picked, a click on the map places a copy (snapped to half tiles, Shift = eighths), dragging one moves it,
  right-click or Delete removes it; "This copy" sets X, Z and its turn (±45°), and **R** turns the picked copy 45°
  right, Shift+R left (in Things mode only; elsewhere R is still the Rectangle tool). The map draws copies (picture or model
  icon, a gold tick for its turn, a pink dot if it leads somewhere) and their movement in cyan dashes (path, range
  circle); layer `things`. Model: `parseThing` / `parsePlace` / `formatThing` / `formatPlace` like the tile lines
  (`d.things`, `d.places`, edited in place, new ones after the last thing / place line, else after the tiles).
  Problems: the game's warnings, a thing leading to a missing dream, a thing never placed (yellow). The links page
  labels a thing's links `thing NAME`.
- **Models tab** (`tools/model_maker.js`, `window.MM`; `tools/models.js`, `window.MD`, reads and writes the files like
  the dream files: only edited box lines change, comments kept). Left: model picker, New / Copy / Rename (rewrites
  things in every dream) / Delete (removes the file); the box list (a name is the line's comment); the box editor
  (corner, size, turn with ±15° and none, pivot "its middle" or 3 numbers, tint, a picture per face and "all", Duplicate,
  Delete, Up / Down). Centre: a WebGL 2 view (orbit by dragging empty space or right-drag, Shift/middle-drag pans,
  wheel zooms; Front / Side / Top / Reset, spin), the one-tile square, a 4-unit grid, the N (front) arrow and a "you"
  outline for size; click a box to pick it; **Move** (world-axis arrows) and **Resize** (an arrow out of each face, the
  opposite face stays put) snap to `#snapPick`; **Rotate** (the user asked for "a easy rotate tool", 2026-12-08):
  three rings round the pivot, one per number of `rotate` (`rings()`: z about the world's z, y about y turned by z, x
  about x turned by y and z, matching boxCorner's x-then-y-then-z order, so a ring changes only its own number);
  dragging one goes round with the mouse (`ringAngle`, the ray on the ring's plane; seen edge-on, sideways drags at
  0.5° a pixel), 15° steps or 1° with Shift, the angle shown over the box, kept in −180..180; where rings cross the
  nearest is taken; **Paint** (`#paintPick` brush: click a face, Shift = whole box,
  Ctrl = clear, Alt = pick up). Keys: arrows / PageUp / PageDown nudge, Delete, Ctrl+D, F looks at the box, G/S/R/P tools.
  Undo is per model (300 steps). Right: its size in tiles, which dreams use it, its problems. Save writes models
  first. The poll reloads model files changed outside (unless edited here).
- **Clips in the Dream Maker** (2026-12-09): the tile editor's **Video** picker (`#tileVideo`, after Object; the
  object's Size / ghost / bob... rows show for a clip too) and the thing editor's Looks "a video clip" with **Clip**
  (`#thingVideo`). `S.videos` (name → the file's bytes) loads with the sounds (`soundFiles` lists `romfs/video`,
  so a new clip is picked up by the poll; `readBytes` in both file providers). The parser copies dream.c's
  `video_index` (`videoIndex`: 4 clips a dream, missing-clip warning only when the clips are known); `formatTile`
  writes `video` after `object`. The 3DS view decodes and plays clips (`clipOf` / `clipTex` in dream_view.js: a
  texture per clip, refilled when its frame changes; picture name `@NAME`; no colour effects), sized and lit as the
  game does.
- **Colours in the Dream Maker** (2026-12-09): settings Contrast / Saturation / Hue turn / Invert (`#contrastEdit`
  ...; the "as painted" value removes the line; `GRADE` holds each range). The 3DS view grades the same way:
  `gradeOf` copies grade.c, the fragment shader multiplies each picture by `uGrade` (3 rows), and the sky, light,
  lamp and box tints are graded in `buildWorld` / `buildModels`.
- **The 3DS view** plays things too (`thingsStart` / `thingsUpdate` / `canGo` copy things.c; models built once per
  sync into their own buffers, drawn per thing with `uTint` = the cell's light; pictures as billboards; things block
  and touch like player.c, and say `"name" would take you to ...`); the map shows their live spots as cyan dots.
- **Right:** name, sky, overhead (`sky_top`; shows Sky's colour until set; the links page's swatch shows the gradient),
  sky picture (picker with "none", plus times around), light, fog, breathe (0 = no line), facing, edges, mood (click or
  drag on a 250 px chart that also shows the other dreams; axis words sit in a 16 px margin outside the plot, and each
  name goes right of its dot, or left near the edge, nudged up or down past names already placed, with a faint line
  back to the dot; the user found the names overlapping),
  "night 1 starts here"; Problems (a yellow one has ✕ to dismiss it: undoable, saved as an `ignore <words>` line with
  the settings, so the 3DS drops it too; "N dismissed: show them" lists them with ↺ to bring one back, which deletes its
  line; red ones can't be dismissed: the user's choice, 2026-12-07); a short how-to.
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
- **Tests:** `sh tools/tests/run_tests.sh` (Git Bash, from this folder): builds pages in `%TMP%\dream_maker_tests` with
  files in memory (`window.DM_FILES`; nothing on disk changes) and runs headless Chrome (with
  SwiftShader, `--use-angle=swiftshader --enable-unsafe-swiftshader`, for WebGL 2). A page that
  never reports (a sound decode outlasting the virtual-time budget, about one run in three) is run again, up to 3 times.
  **The tests don't use the user's content** (their wish, 2026-12-09, "so that i can change them later", after
  deleting `music_box` and the `fan` clip broke some): they read their own copies in `tools/tests/fixtures/`
  (laid out like the app: `romfs/dreams`, `romfs/game.txt`, `romfs/models`, `romfs/audio/steps.txt`, `gfx/textures`,
  `gfx/objects`, all as they were on 2026-12-09, plus `romfs/video/fan.ijv`, 100 × 60, 10 frames of stripes) and
  pretend the sounds in `fixtures/sounds.txt` exist (names only, plus `music_box`). The test descriptions below
  ("the garden", "the pier", the stranger at x 19...) mean those copies. The only check on the real files: every
  dream in `romfs/dreams` reads and writes back byte for byte (`REAL_DREAMS`, file_tests.js), whatever is in it.
  Change the fixtures only to test something new; never to follow the user's edits.
  `view_tests.js` (67 with the fixtures; incl. a sliding sheet, random_frames (read, written, every frame turns up, not in turn, steady within a step, a floor and a sliding floor show several frames at once, a tall wall's pieces differ up the column, a roof plays its sheet in turn and, random, shows several frames; walk_through read, written, walked through, a floor inside it, and without it the wall stops you); incl. the dream's colours: saturation 0 gives a grey view, models
  included, hue / contrast / invert change it, the lines written and removed, undo, bad values warned): the 3DS view draws (WebGL 2, mesh size, start tile and facing, looking down / up with F / R, game.txt look, 200 × 120 at
  pixel_size 2), walking (a wall stops you, forward, turning, up the pavilion steps, the stranger blocks), the
  stranger's caption, an edit rebuilds it, sprite sheets (a made-up red/green/blue/white `test_x4` drawn in the page:
  its frame size, a bad `odd_x3` and its problem, the parser's sheet warnings, and the view showing only the right
  frame's colour at 0.1, 0.3 and 0.8 s), every dream draws. `QUERY='?shots=1' sh tools/tests/run_tests.sh` makes it
  also print `IMG name <png data URL> <caption layer data URL>` lines (in `view_tests.out`), including the four
  Azahar comparison spots (`cmp_*`; the matching game script: `tp 16.5 12.5 1.5708`, `tp 13.5 12.5 1.5708`,
  `tp 5.5 8.5 0.7854`, shots after 60 frames).
  `things_tests.js` (74; incl. the clips: tile and thing `video` read and written back, an edited tile keeps it, a clip
  thing's size, the warnings, the placeholder known, a thing switched to a clip in the panel and the view drawing it decoded; incl. R / Shift+R on a copy and the rotate rings: a quarter drag of the y ring = 90°, Shift
  = 1° steps, undo; its map and view part works on a copy of the garden with any thing / place lines taken out,
  since the user puts their own there): thing / place lines read, written back byte for byte, edited, added, and every warning;
  models.js (the table round-trips, an edited box, extent, a y turn matching model.c, warnings); the Things panel
  (new, place by click, drag, move pace, rename, right-click remove, undo, a model, a link on the links page); the 3DS
  view (pacing at its speed, a table stops you at its flat side and its link speaks, walking close along its side and
  into either corner slides you past, it's drawn, ghost, follow stops short); the model
  maker (click picks a box, add on top, typed size, ray picking, painting, undo). With `?shots=1` it prints IMG lines
  (map, view, model maker, icon).
  `file_tests.js` (120 with the fixtures; chat boxes and ignore lines added 2026-12-07): every dream round-trips byte for byte with no warnings (dismissed ones and "isn't placed anywhere" reminders aside), CRLF+BOM, each kind
  of edit changes only its lines, `sky_top` read/added/bad, `start` tiles, the Update A words (read, written, read back,
  bad values), the wall effects (written, read back, no object needed, bad values, over 128 cells), lamp light (glow, darkness, lamp_colour: read, edited, added, cleared, bad values; lightGrid spread, wall, step), sound (music, ambient, steps written and read back, none, missing sounds, bad volume, steps.txt rules) and captions (in place, added, deleted with the kind, orphan/duplicate, `caption_range`), new/deleted tiles, resize + undo, the new-dream template, problem detection, rename (links, old file, game.txt).
  `ui_tests.js` (72; incl. the chat box fields and dismissing a problem): palette clicks, brush/rectangle/fill/pick with mouse events, middle-drag panning, the tile editor fields (incl. Moving,
  a wrong-size frame problem, caption + Seen within + letter rename, bob, tile bob + fade, glow, darkness, breathe 0), settings, the mood
  chart, new kind, resize, clicking boxes and labels on the links page (also after middle-drag panning it), importing a picture (name clean-up, copy, refusing a
  name from the other folder) and the picture-name problem, the music / ambient pickers and volume, Footsteps (add from the list, empty = by floor), importing a sound (a 50 ms 44.1 kHz stereo WAV becomes 22 kHz mono; longer clips, or a second decode on the page, outlast headless Chrome's virtual-time budget and the page never reports), an Ogg copied as it is (`tools/tests/tiny.ogg`, 50 ms, made with ffmpeg, as `window.TEST_OGG`), a non-Ogg song refused without a yes, Ogg Opus refused, and Ctrl+S while still typing in a box (it fires the box's change first). `?dream=&sel=&view=graph&layers=` work on a test
  page for screenshots (`--screenshot=C:/full/path.png`).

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
  repainted it; stays the single still picture, since the moving HOME Menu banner slides it), **stranger_x4**
  (128 × 64, the user's 4-frame animation of him, frame 3 dipping his head; 2026-12-08 it had been saved over
  stranger.png and an identical-frames `Stranger_x4.png` sat unused, so Claude moved it here, put the still back and,
  at the user's choice, switched every stranger in the dreams to it, except Forest1's `~`, whose own
  `object_frames stranger,stranger,eye` flicker was left as it was), chair (32×32), flower (32×32, a sleepy face), teeth (32×32, the user's), eye (32×32, an almond eye with a
  purple iris and lashes), lamp_dim (the lamp with its light colours dimmed: FFECA0 → 9C8252, FFFADC → CCB884; for the
  hallway's flicker). Textures added in 4b: clouds (64×32 lilac clouds on transparency, for `sky_picture`). clouds and eye
  were generated by Claude (a perl script writing pixel grids, then PowerShell); the user can paint over any of them.
- **Single textures for scrolling** (`romfs/gfx/single/<name>.t3x`): the Makefile also converts every PNG in `gfx/textures/`
  to its own texture (`SINGLE_T3X`, `tex3ds -f rgba8888 -z auto`), because a sliding texture must repeat (`GPU_REPEAT`),
  which an atlas can't. render.c loads only the ones a dream scrolls.
- Nearest filtering; UVs are inset half a texel so the atlas never bleeds. Alpha below 50% is cut out (alpha test).
- **Sprite sheets** (`name_xN.png`, see the dream format): paint the frames left to right, each the same width, in either
  folder. The atlas packs the whole sheet; the game cuts it (Engine "Sprite sheets").
- **Box models** (`romfs/models/*.txt`, see the dream format) use the same pictures as everything else; 16×16 textures
  give one pixel per model unit. `table.txt` (Claude's, 2026-12-08: a 16 × 12 × 16 table of `boards`) is the example.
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
- **Fog** is per-vertex in `world.v.pica` (output in the vertex alpha), blended toward the sky colour in
  texture stage 2. Its distance is how far ahead **along the ground**: `dot(fogDir, eye-space position)`, with
  `fogDir` = (0, sin t, −cos t) for the eye's tilt t (`draw_view` sets it; t = shake pitch − `Player.pitch`), which is
  the view depth when you look level. Plain view depth shrank as you looked up, bringing far walls out of the fog.
  Hardware fog was skipped: its LUT is indexed by non-linear depth, so room-scale fog would be a hard step.
- **Mesh groups** (4b): the static mesh is one group; each tile kind with `frames` or `scroll` gets its own group (its top
  faces, and its side faces when side = top), drawn with the shader's `uvoff` uniform added to the texture coordinates.
  Frames: `uvoff` = the atlas offset from the top picture to the current frame (same size, so one offset moves every
  corner); the frame is `(int)(t × fps) % (n + 1)`. Scroll: the group binds the kind's single texture
  (`load_scroll_texture`, corners without the half-texel inset, `GPU_REPEAT`, projection mode when warp is on) and
  `uvoff` = −frac(speed × t) of a picture. Time `s_time` = `osGetTime()` modulo one hour, in seconds.
  `Group.anim`: `ANIM_NONE`, `ANIM_TOP` (the top's frames / scroll, and the sides' when side = top) or `ANIM_SIDE` (a
  sprite sheet as a side that isn't the top: its own group per kind, and per wall-effect cell, with `side_frames`;
  `side_anim()` picks the group of a kind's sides).
- **Sprite sheets** (render.c `load_textures`, the user's request 2026-12-08): after the atlas's pictures are read, each
  whose name ends in `_xN` (`sheet_frames_in_name`: N 2..`MAX_FRAMES`, the width divisible by N) is cut: its own entry
  becomes frame 0 (corners of the first slice, `s_size` one frame wide), and frames 1..N−1 are appended after all the
  pictures as nameless entries (`MAX_PICS` = 128 + 256; `s_sheetFirst` / `s_sheetExtra`). Each slice is cut from the
  sheet's raw corners along its top and bottom edges (so a rotated atlas entry works) and then inset half a texel.
  `render_sheet_frames(tex, out, max)` lists a sheet's extra frames; dream.c `add_sheet` puts them into `frames` /
  `obj_frames` (in front) and `side_frames`, so the existing frames path (`uvoff` from the top picture to the frame)
  plays them. **A sliding sheet** (2026-12-09; the user found their `Binary_x2` wouldn't slide, which used to be a
  warning): the GPU repeats only whole textures, so `load_scroll_texture` loads the sheet's single texture and
  `cut_scroll_sheet` copies each frame texel by texel into its own frame-sized, repeating RGBA8 texture
  (`s_scrollFrames[kind]`, graded like the atlas), frees the sheet, and sets the scroll corners to a whole frame;
  `draw_group` binds frame `frame_now(fps, scroll_sheet)` and slides as before. The frames don't go into `frames`.
  Each frame's sides must be powers of two, 8 or more (the scroll check uses one frame's size). Checked in Azahar
  (a test dream with `Binary_x2` floors and walls sliding: whole 1 / 0 frames, switching) and in the Dream Maker's
  view (`texOf("name#j", true)` cuts the frame; test_x4 sliding shows one whole frame's colour at a time).
  The sky band takes a `uvoff` for its frame (4 a second). Checked in Azahar with made-up sheets on the
  garden's path (floor), wall sides and trees (object): one whole frame each, changing, no colour from the next frame
  at the edges.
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
- **Culling** (render.c, the user's request 2026-12-08: "cull things outside of fog cleanly", after the 52 × 55 pier
  lagged in the Dream Maker). The map is cut into 8 × 8-cell **blocks** (`CHUNK`); every group except a wall-effect
  cell's keeps its faces block by block (`Range` {start, count, chunk}, `Group.first` / `nranges`, built by calling
  `build` per block), and each block has a box (its cells, from the lowest to the highest vertex in it). Per eye,
  `chunk_visibility` (from `draw_view`, after the view is made) marks a block drawn unless its box is wholly outside
  one side plane of proj × view (0.25 margin, for the wobble) or wholly past the fog's end along the ground (eye at
  the player, direction = yaw + shake yaw; fog end = start + 1 / scale, so breathing counts). Past the fog a block
  only goes when the sky behind it is the fog colour: with `sky_top` or a `sky_picture`, only blocks wholly below
  the eye. `draw_group` draws each run of consecutive visible blocks in one call. A wall-effect cell is tested on its
  own (its cell ± 0.5, any height). game.txt `cull = off` turns it off. The pier from its middle: 12 or 13 of 49
  blocks drawn, 1 looking up; Azahar's pictures with culling on and off were the same (only the scrolling water
  had moved between runs). Azahar's GPU readout didn't change (0.7 ms; it doesn't time the GPU like hardware);
  on the user's 3DS (2026-12-09, the build with the minimap fog) GPU about 4.3 ms, 6.3 ms with the 3D slider up, CPU about 12 ms; "culling is nice". The test script's `log` prints "N of M blocks drawn" (`render_blocks`).
  Standing objects follow the same rule in `build_billboards` (called after `bind_state`, which works out the fog):
  one wholly past the fog's end ahead (its distance ahead minus its width) is left out, if the sky is plain or its
  top (with hover, bob and pulse) is below the eye. Added for the user's Orchard (over a thousand trees).
  Since 2026-12-09 an object is also left out when its box (half its width around its spot, from its lowest to its
  highest with hover, bob, pulse and its tile's wall_hover / wall_bob) is outside each eye's view (`view_planes` from
  the same `Mtx_PerspStereo` as `draw_eye`, ±iod; `box_in_planes`, 0.25 margin): on the user's 3DS the Orchard's top
  screen took 4.7 ms of CPU against the garden's 1.2, from trees behind and beside you. Bob and pulse skip their
  `sinf` when they're 0. Checked in Azahar: the same pictures with `cull` on and off, looking level and up.
- **Billboards** (rebuilt every frame): `object_frames`, `hover`, `bob` (sin, 3 s), `pulse` (sin, 2.2 s), `shy` (scale ×
  clamp((dist − shy) / 0.75), skipped under 0.02), plus the cell's lift on a wall-effect cell. player.c skips shy and
  ghost objects for collision.
- **Things** (`things.c`, 2026-12-08): `things_start` (end of dream_load) sizes each copy: a model uses w = 2 ×
  radius × size, h = height × size, collision r = clamp(0.8 × radius × size, 0.12, 1.5); a picture w = px / 32 × size,
  r = clamp(0.35 w, 0.12, 0.45). `things_update(d, player, dt)` (main.c, every frame except while loading): pace walks
  to home + (X, Z) and back (turns when it arrives or is stuck); wander picks a point on a tile within R and rests
  0.5–2 s there; follow walks to you within R, stopping r + 0.35 away, else home; flee walks away (else sideways)
  within R, home at half speed beyond R + 0.5; fly moves straight and wraps 2 tiles past the map's edges; circle goes
  round home at radius R. Walkers move one axis at a time and only onto cells that exist and are within 0.4 of their
  height, never into you (unless ghost or shy); their y eases to the floor. `face` turns toward the velocity at 6
  rad/s; `spin` adds degrees a second; lift = hover + bob sin, scale = pulse sin × shy, phases from the home position.
  player.c: things are solid like objects (`thing_level`: only when they overlap your body's height) unless ghost or
  shy, and their links fire on touching (`THING_TOUCHED` 1000 + the thing's index; main.c `pick_link`). A model
  thing is solid as its **outline from above** (`Model.foot`, the rotated boxes' x / z extent; `Thing.boxed` and
  `foot` × size, × pulse at the time, turned by its yaw), a picture thing as a circle of radius r.
- **Box models** (render.c `build_models` in `render_build`): every model the dream loads becomes triangles in one
  linear VBO (`s_models`, per model `s_modelStart` / `s_modelCount`), corners from `model_box_corner`, UVs the
  picture's atlas corners (inset half a texel), vertex colour = tint × face shade (top 1, bottom 0.55, N/S 0.82, E/W
  0.66). `draw_models` (after `draw_mesh`): per thing a model-view = view × T(x, y + lift, z) × RotY(−yaw) × S(size ×
  scale), the cell's lamp light × breathe in texture stage 1's constant, same shader (wobble, warp, fog). Freed in
  `render_exit` and on a rebuild.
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
    in the direct path the grid is 240 × 400, since the tilted projection's x runs along the 240 side). Only further
    out: none nearer than `WOBBLE_NEAR` 1.5 tiles (depth w), all from 2.5 (`WOBBLE_RAMP`; the shader blends by
    clamp((w − 1.5) / 1, 0, 1), passed in `warp.zw`). Added 2026-12-08 when the user found looking up and down
    "doing crazy things": a tile reaching behind you is cut where it meets the eye, and a snap of its far corner
    jumped a lot there; looking down put those tiles on screen.
  - `warp` 0–1: affine texture mapping. The atlas is switched to `GPU_TEX_PROJECTION` (only when warp > 0) and the shader sends
    (uv·k, k) with k = 1 + warp·(max(w, `WARP_MIN_W` 1.0) − 1) as texcoord0 + texcoord0w; the GPU's perspective-correct
    interpolation then divides it back to screen-linear. Subtle on 1-tile floor quads; most visible up close and while moving.
    `WARP_MIN_W` was 0.25 until 2026-12-08: looking down fills the screen with floor within a tile of your feet,
    where it bent the boards at every triangle and swam as you tilted; at 1.0 they stay straight there (the
    dream's middle distance still warps).
    The floor on w matters: against a wall, looking along it, the user could see through it on hardware (not in Azahar).
    The wall piece beside you has corners behind the eye (w < 0), and near-plane clipping mixes (uv·k, k) with a negative
    weight, extrapolating the coordinate far outside the picture into transparent atlas space, which the alpha test cut out.
  - `frame_rate` 30 or 60 (`C3D_FrameRate`).
  - `cull` on (default) / off: see Culling.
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
  around the eye, `sky` at eye height and below, `sky_top` at 0.6 × radius (31°, where the top of a level view is), cones above and below (sky_top above, sky below). `draw_eye` draws it first with a turn-only view (it never gets nearer), texture
  stage 0 switched to the vertex colour (`set_stage0(false)`), fog off (fog uniform start 1000), depth test off and no depth
  writes; then restores all three. The fog still fades the world toward `sky`, the horizon's colour. Not drawn when
  `sky_top` is absent or equals `sky`.
- **Player** (`player.c`): eye 0.7 above the feet, radius 0.2, step-up 0.4, headroom 1.0, walk 2.2 / run 4.0 tiles/s, turn 2.4 rad/s,
  gravity 12. Looking up / down: `Player.pitch` (X / B, `PITCH_SPEED` 1.5 rad/s, `PITCH_MAX` 1.05), reset in
  `player_spawn`; render.c `make_view` turns by it after the yaw (`Mtx_RotateX(shake pitch − pitch)`), so the
  world, sky, captions and the wake photo all tilt. Moves one axis at a time (slides along walls; `can_stand` checks only the cells). Solid objects and
  things don't stop you dead but **push you out sideways** (`push_out`, 3 passes, before the walls are checked:
  `circle_out` for objects and picture things, `box_out` for a model's turned outline, out through the nearest side
  if you're inside it), so you slide around them; each frame starts with a push from where you stand, for a thing
  that moved, turned or grew onto you. Objects are looked up by cell (`Dream.obj_at`, index + 1 per cell, set in
  `place_objects`; `near_objects` gives the 3 × 3 cells around you, in list order), not by going through all of them:
  the Orchard's 1074 trees made that about 10,000 checks a frame (2026-12-09). Changed 2026-12-08: the user got caught on a table's corner when solids were
  circles that stopped a move outright. A push touches what pushed (links fire as on a bump). The camera eases up after a step; a
  small head bob while walking. `player_update` returns the touched tile kind with links, `THING_TOUCHED` + a thing's
  index, or -1.
- **HUD** (`hud.c`): "Day N - dream name"; left: the heart (throbs on each beat), the bpm (pink at 110+), and the green sweep
  trace with a 6-column gap ahead of it; right: a 100-px chart or (SELECT) the minimap (cells brighter = higher, warm = roofed; each row's runs of one colour are one rectangle (and fog step), so with a dot per
  object a big dream stays inside citro2d's 4096 shapes a frame; pale dots =
  objects, a pink arrow for you), up to two warnings in place of the controls line, the readout (fps by default, see Readout). `hud_draw_wake` draws the wake
  screen (both eyes on top when the 3D slider is up).
- **Minimap fog** (`hud.c` `map_fog`, ui.txt `map_fog = on`; the user's request, 2026-12-09: "make it so that you cant
  see everything, like how we cant see it all because of fog"): a cell or object dot shows whole within the dream's
  `fog_start` of you (flat distance to its centre), fades out by `fog_end` in 8 alpha steps (so row runs still merge),
  and is hidden beyond; your arrow always shows. Not breathing with `breathe`. Off = the whole dream, as before.
  Checked in Azahar in the Orchard (fog 4–14): a soft round patch that follows you. On the user's 3DS: "the map looks amazing" (2026-12-09).
  It looks only at the square of cells within `fog_end` of you (the fog levels of a row worked out once), and the
  object dots come from `Dream.obj_at` cell by cell, not from the whole object list.
- **Readout** (ui.txt `readout`, bottom-right corner): `fps` (the default since the user asked, 2026-12-09, to "turn off
  all those readouts for now for just a small fps counter": frames counted over half a second), `ms` (GPU and CPU
  ms a frame, the old readout), `timings` (below) or `off`.
- **CPU timings** (ui.txt `readout = timings`, 2026-12-09): a line above the GPU / CPU readout, "CPU: game G  top T
  bottom B (map M)", ms averaged over about 20 frames (`CpuSplit cpu_split`, `cpu_time()` in main.c, ticks from
  `svcGetSystemTick`): game = after `C3D_FrameBegin` up to drawing (walking, things, chats, heart, sound), top =
  `render_world` + chats + loading picture + lids, bottom = `hud_draw`, and in brackets its minimap or chart part.
  Added because the user's 3DS showed CPU about 12 ms in the Orchard, where it had been about 4 ms back when the bottom
  screen had only the map and chart (before the surreal HUD, heart monitor and eye), so the HUD is the first suspect.
  Their first readings: garden game 0.2, top 1.2, bottom 3.3 (chart 0.4); Orchard game 0.1, top 4.7, bottom 3.7
  (chart 0.4). The bottom screen's own split ("bottom: back, title, heart, map/chart, eye, rest" = background and
  panels, the title, the heart monitor, the minimap or chart, the corner eye, the text lines) replaces the controls
  line with `readout = timings` (warnings, when shown, still win).
- **Text kept between frames** (`hud_text` in hud.c, 2026-12-09): the bottom screen's lines (and the title when it
  isn't drifting apart) are parsed once and kept, 24 lines in their own buffers, the least recently used replaced; a
  line is parsed again only when its words change. Before, every line was parsed every frame.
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
- **Main menu** (`menu.c`, 2026-12-09). The game opens on it (`PHASE_MENU` in main.c; a test script starts there only
  if it has a `menu` line, else straight in a night in save 1: `in_wants_menu`); START opens it from a night or the
  wake screen (not during a link's fade or loading). Top screen: the menu clip (game.txt `menu_videos`, looping,
  darkened 35%, its sound once) under the title drifting apart now and then (`ui_drift_text`). Bottom: the HUD's
  background and a waving panel with the rows; up / down, A, B. Pages: **title** ("Back to the dream" when a night
  was left with START, Play, Settings, Quit), **saves** (3 rows: "N nights" or empty; reading them waits for queued
  writes), a **save's page** (Sleep (night N) or Begin, Mood chart, Flashbacks N, Clips seen N, Delete this save;
  choosing a save calls `save_use_slot`, and choosing another save than the paused night's drops "Back to the
  dream"), **mood chart** (`hud_chart`), **flashbacks** (top: the night's photo at 3×, a hue that drifts, a slow
  sway, a flicker on each change, "Night N" and its mood words; it moves on every 4 s, left / right step; bottom "k of
  n"), **clips seen** (A watches one on the top screen, with its sound; when it ends the menu clip comes back),
  **delete** (No / Yes), **settings** (below). `menu_update` returns `MENU_PLAY` (main.c starts a night with
  `start_night(opening = true)`), `MENU_RESUME` or `MENU_QUIT`.
- **Settings** (`save.c` `opt`, the menu's page, 2026-12-09): brighten dark places (off, 1–10; was 1–5 until the user asked for higher the same day), music, ambient sounds,
  footsteps, heart monitor (0–10), pixel size (1–4), wobble (off, 1–8), texture warp (off, 1–10), night length (0.5,
  1, 2, ... 30 min), fps counter (on / off). Left / right change a row at once (`settings_apply`: `audio_set_volumes`,
  `day_set_length`, `ui.readout`, `render_set_look`); leaving the page writes `sdmc:/3ds/ijusthitmyhead/settings.txt`
  (`key = value`, commented; delete it to go back to game.txt's). game.txt and ui.txt give the defaults
  (`save_init` reads them from the modules, then settings.txt). The page's top screen shows a ramp of dark greys
  brightened the way the world will be. **The look changes while running:** `render_set_look` only remembers it and
  `render_commit_look` (main.c, before `C3D_FrameBegin`, i.e. outside a frame) remakes the eye pictures (`eyes_setup`)
  when pixel size or brighten-on/off changed, and sets every texture's mode for warp as it's bound (`tex_mode`); out
  of video memory it falls back to the size before.
- **Brighten** (render.c's stretch, the user's request 2026-12-09): after the picture (and the blur), with blending
  `GPU_ONE_MINUS_DST_COLOR, GPU_ONE` (out = d + s (1 − d)): the picture again tinted × k (`C2D_TintMult`) gives
  d + k d (1 − d), lifting darks and middles while white stays, then a grey g over everything gives d + g (1 − d), so
  black lifts too. `brighten_amounts(b)`: k = min(1, 0.22 b); above 5 a second pass of the picture × k2 = min(1,
  0.2 (b − 5)); g = 0.025 min(b, 5) + 0.015 max(b − 5, 0) (0.2 at 10). menu.c's sample ramp uses the same function.
  Checked in Azahar in the hallway at 0, 5 and 10: each clearly lighter. Only the grey while the colour drains (its tint
  mode is in use). Brighten needs the eye pictures, so pixel size 1 with brighten on draws through them too
  (`s_direct` = pixel 1 and brighten off). Checked in Azahar in the hallway: level 5 makes the dark corridor easy to
  read. Only the world: the HUD, menu and wake screen are already bright.
- **Saves** (`save.c`, 2026-12-09). One background thread writes every file in the order asked (queue of 8, each
  from a copy; `NAME.tmp`, then renamed; a full queue waits). `save_slot` is the save being played; `save_use_slot`
  waits for the writes, makes the folder, loads its chart (`day_load_slot`) and its clips seen. `seen.txt`: one clip
  name a line (64, `MAX_SEEN`), rewritten whenever a new clip plays (`save_saw`, from main.c's `clip_start`). Night
  photos: `nightNNNN.pic` = u32 magic `IJHP`, u32 day, float calm, float bright, then 100 × 60 RGB565, top row first
  (12 KB); written when a night ends (main.c, from `render_photo_pixels`) and the one 60 nights older removed
  (`MAX_NIGHT_PICS`). `render_photo_pixels` reads the wake photo's VRAM texture straight from the CPU (a frame after
  `render_photo` drew it; tiled, Morton order, the picture's top at memory row 128 − 120) and halves it by
  averaging 2 × 2. Deleting a save removes its folder's files and the folder.
- **Video clips** (`video.c`, the user's request 2026-12-09). Format `.ijv` (made by tools/make_video.py, which
  documents it): "IJV1", u16 width, u16 height, u8 fps, u8 colours (≤ 16), u16 frames, u32 0, the palette (colours ×
  RGB, darkest first), then per frame a u32 byte count and tokens: 0x00–0x7F skip n + 1 pixels (unchanged from the
  frame before), 0x80–0xBF n − 0x7F pixels of the next byte's colour, 0xC0–0xFF n − 0xBF pixels packed two a byte,
  high nibble first. Frame 0 is drawn over colour 0. The whole file is read into memory (≤ 512 KB); each frame due is
  decoded into a byte per pixel, and every game frame those are written through the palette into a small RGB565
  texture (power-of-two sides, 8 × 8 tiles, Morton order; the clip's picture at its top-left), so the colour effects
  move between the clip's own frames. Colour effect per play (game.txt `video_colours`, one picked at random), all
  scaled by game.txt `video_colour_amount` a (0.12): drift (the hue swings ± a × 180° over about 11 s), cycle (each
  colour leans up to a toward the one half the palette away, and back), flash (a toward the negative for 0.12 s, once
  at an uneven moment in each 4.5 s), wrong (the hue turned a × 180° either way), none. The user found the first
  version (full hue turns, palette swaps 3 a second, full negative flashes) "a little to much, i need it barely
  noticable so it feels like something is off" (2026-12-09). `video_draw_top` fills the top screen (cover) for the clips between
  dreams; the menu and the wake screen draw `Video.img` themselves. Where they play: **behind the menu**
  (`menu_videos`); **between dreams** (main.c `clip_start` when the loading picture would show, chance
  `link_video_chance` 0.12 from `link_videos`: it plays to its end, at least `loading_hold`, A skips after 0.5 s;
  fades out like the loading picture); **on the wake screen** (`wake_video_chance` 0.25 from `wake_videos`: in the
  photo's place, scaled to its size, looping; `hud_wake_clip`); **on tiles and things** (the dream format's `video`:
  render.c opens each dream's clips in `render_build`, plays them in `render_world`, and `build_billboards` puts their
  quads in a run per clip (`s_bbv`) drawn after the other billboards with the clip's texture bound). A clip's sound:
  `romfs/audio/video/NAME.ogg`, played when it starts and again each time a looping clip starts over (`Video.wrapped`; the
  menu clip went quiet after one loop on hardware, 2026-12-09) (`audio_clip`, ndsp channel 10, × 0.8 × the music
  volume); not for clips on tiles and things. Every clip played between dreams or on the wake screen goes into the
  save's clips seen. The placeholder `fan` (100 × 60, 10 fps, 8 s, 16 colours): 73 KB + 32 KB of sound. Checked in
  Azahar: the menu, a clip between dreams (in the "wrong" colours), on the wake screen, on a thing in the garden,
  watched again from the menu; flashbacks show the night's photo upright.
- **Colours** (`grade.c`, 2026-12-09): a dream's `contrast`, `saturation`, `hue`, `invert` make one affine colour
  matrix (`Grade`; hue turns about the grey axis in YIQ like video.c, then saturation toward luma, then contrast
  about 0.5, then invert; `on` when not the identity). Applied **once per dream on the CPU**, not per frame:
  dream_load grades `sky` and `sky_top` (so fog, fades and the clear colour follow) and, with hue and saturation only
  (they multiply; white stays white), `light` and `lamp_colour`; `render_build` grades the atlas from a copy of it
  as loaded (`s_atlasOrig`, made the first time a dream grades, 4 bytes a texel; ungraded dreams copy it back, so
  grades never pile up; see-through texels skipped; integer maths, 8 fractional bits), each sliding picture as it
  loads, box tints (`build_models`, hue and saturation), and clips in the dream (`Video.grade`, after their own
  effect). The HUD, menu, captions and loading picture keep their colours. Checked in Azahar (hue 120, contrast
  1.3, invert 0.1 in the garden): the same picture as the Dream Maker's view. Not timed on hardware: grading the
  atlas happens behind the loading picture.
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

## Video clips (`romfs/video/`, the user's request 2026-12-09)
- **Making one:** drop any video file on `tools/make_video.bat` (several at once is fine). It runs
  `tools/make_video.py` (Python 3.12 at its full path, else `python`; standard library only; needs ffmpeg and ffprobe
  on the PATH) with the commented settings in `tools/make_video.txt` (width 100, height 60, fps 10, colours 16,
  seconds 8, start 0, dither none / bayer / sierra, contrast 1.1, saturation 0.9, keep 48, sound on, sound_quality 0).
  ffmpeg cuts, scales to cover the size, crops, adjusts and picks one palette for the whole clip (`palettegen` /
  `paletteuse`); the script sorts it darkest first and stores each frame as what changed (`keep`: a pixel keeps its
  colour until the new one differs by more than this RGB distance, so grain and flicker cost nothing; not on the
  first frame, which must be whole). Writes `romfs/video/NAME.ijv` and, if the video has sound, a mono 22 kHz
  `romfs/audio/video/NAME.ogg` (an old one is removed when there's none). NAME: lowercase letters, numbers, `-`, `_`,
  at most 23. The format is in make_video.py's header and Engine "Video clips".
- **The placeholder** `fan`: `tools/make_placeholder_video.py` draws a ceiling fan seen from below (200 × 120, 24 fps,
  8 s, shaking, the bulb dipping, grain, a pull chain) with Pillow (`tools/bin/pylibs`) and a mains hum, then runs
  make_video on it. 100 × 60, 80 frames: 73 KB + 32 KB of sound.
- The user makes their own; they play wherever game.txt's lists say (`menu_videos`, `link_videos`, `wake_videos`:
  names with commas, `any` or none) and on tiles and things with the dream word `video`.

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
