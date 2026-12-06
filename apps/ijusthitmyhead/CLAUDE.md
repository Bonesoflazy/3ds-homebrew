# I Just Hit My Head

A first-person dream-wandering game (citro3d for the world, citro2d for the bottom screen). Toolchain, build pipeline, RSF rules
and general 3DS gotchas are in the workspace `CLAUDE.md` (`C:\Users\Jackson\3ds\CLAUDE.md`). This file is only about this app.

- **Build:** `/c/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/ijusthitmyhead && make cia"` →
  `ijusthitmyhead.3dsx` and `ijusthitmyhead.cia` in this folder. The user can also double-click `build_cia.bat` (from a terminal:
  `./build_cia.bat nopause`). UniqueId **0xFA6E2**, product code CTR-H-IJHH, RSF title `HITHEAD` (never change the UniqueId:
  installs would stop overwriting).
- **Test in Azahar** with the workspace's `tools/emu.ps1` (see the workspace CLAUDE.md). Holding keys is only roughly timed, so
  walks overshoot by a step or two; take a screenshot before relying on a position.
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
     - **Next:** more gateway types (the user's idea; to design with them). Possible later: a walkable 3D preview in the
       Dream Maker, rare random events, sound.

## Days, the chart and saving (phase 2b)
- **A night** (`main.c` phases): fade in from black (2 s) into tonight's first dream → walk and link → the night ends when
  `day_minutes` (`romfs/game.txt`) runs out (dissolve to black, 3 s) or, in a dream with `edges = fall`, when you drop 1.5 below its
  lowest floor (flash to white, 1 s; you keep falling, no control) → **wake screen**: top "Day N" + a wake line fading in, bottom
  the chart with the new day's dot in yellow; after 1 s, A sleeps again (next night), START quits. The day timer runs during
  walking and fade-ins, not during link fade-outs.
- **Mood:** each dream has `mood = calm bright` (−10..10). `day.c` accumulates (mood × seconds) for the dream you're in; the day's
  point is the time-weighted average. Bottom screen during a night: the chart with past days (the last 30 joined by a line, older
  ones dimmer) and a pulsing pink square for tonight so far. SELECT switches chart ↔ minimap.
- **Next night's first dream:** day 1 = `first_dream`. After that, target = average of the last 3 days ± up to 4 jitter on each
  axis; every dream gets weight 1 / (1 + dist² / 16) by its mood's distance from the target, and one is drawn by weight. Dreams
  without a `mood` line sit at (0, 0).
- **`romfs/game.txt`:** `first_dream` (default garden), `day_minutes` (default 8, fractions OK; set it to 0.25 to test the timer),
  and the `heart_*` numbers (below). To test something in one dream, delete the emulator's `chart.dat`
  (`%APPDATA%\Azahar\sdmc\3ds\ijusthitmyhead\`) so it's day 1, and set `first_dream` to it; put it back afterwards.
- **Heart monitor** (`heart.c`, drawn by `hud.c`): the heart rate eases toward
  `heart_rest − calm × heart_uneasy − bright × heart_dark + exertion` (exertion from `Player.effort`: 0 still, 1 walking =
  `heart_walk`, 2 running = `heart_run`; speeds up with rate 0.35/s, calms with 0.12/s). Frights add a "rush" that fades
  (time constant 8 s): `heart_link` when a link starts (`heart_jolt()`), and up to `heart_fall` while falling faster than
  5 tiles/s (full at 15). Clamped 38–175 bpm, ±3% beat-to-beat jitter. The shown number changes once per beat. Defaults: rest
  62, uneasy 2, dark 1, walk 8, run 22, link 25, fall 60 → garden rests near 48, hallway near 75, pier near 59.
  The trace sweeps at 45 px/s over 132 columns (4 samples per column, the tallest kept, so the narrow spike shows); each beat
  is a P bump, a Q-R-S spike and a T bump, squeezed when a beat is shorter than 0.6 s. Reset at the start of each night;
  not updated on the wake screen.
- **`romfs/wake.txt`:** one wake line per line; `fall:` lines are used only after falling, the others only after a timed end.
- **Save:** `sdmc:/3ds/ijusthitmyhead/chart.dat`, written on a background thread (to `chart.tmp`, then renamed) when a night ends.
  Little-endian: u32 magic `0x4A484D49`, u32 version 1, u32 days_total, u32 count, then `count` × (float calm, float bright),
  oldest first. Keeps the last 365 days (days_total keeps counting, so the day number goes on). A bad or missing file = a fresh
  start; a failed write shows a note on the wake screen. `day_shutdown()` waits for a running save before exit.

## Controls
Circle Pad or D-pad: up/down walk, left/right turn (tank-style). L/R sidestep. Hold B to run. SELECT: chart ↔ minimap.
On the wake screen A sleeps again. START quits (the chart is saved at the end of each night, not on quitting mid-night).

## Dream files (`romfs/dreams/<name>.txt`)
The full format is documented in the comment block at the top of `romfs/dreams/garden.txt`; keep that block the reference and
update it with any format change. The other dream files point there. The user can edit them in the **Dream Maker** (below)
instead of by hand; keep it in step with the format. Summary:
- Settings `name`, `sky` (RRGGBB, also the fog colour and the colour you fade in from), `fog start end` (tiles), `light` (RRGGBB
  multiplier), `facing`, `mood calm bright` (−10..10 each, see Days below), `edges solid|fall` (fall: empty cells can be walked
  into, and falling ends the night).
- `tile <char> height H top TEX side TEX [ceiling H TEX] [object PIC] [size S] [ghost] [link a,b,c] [spawn]`: each grid cell is a
  column; its top is the floor. Sides are drawn wherever a neighbour is lower; a space in the map is empty (bottomless,
  unwalkable; sides there go down to `min height - 2`).
- **Objects** stand on the tile's centre at its height: 32 px = 1 tile, times `size`. Solid (collision radius = 0.35 × width,
  clamped 0.12–0.45) unless `ghost`.
- **Links:** comma list of dream file names (no `.txt`); `any` = any other dream in `romfs/dreams/`. One is picked at random. A link
  fires when you bump the tile as a wall, touch its object (within 0.08 of bumping), or stand on it (floors without an object).
  A missing target becomes a bottom-screen warning instead of a link.
- `spawn`: you arrive on a random cell of that tile kind (up to 32 counted).
- `map:` … `end`: rows, north at the top. Comments don't work inside the map (rows may contain `#`).
- Limits: 64×64 cells, 64 tile kinds, 8 links per tile, 256 objects, 64 dream files. Problems (unknown picture/word/char, no
  spawn) become **warnings on the bottom screen** instead of crashing; only a missing first dream or map is fatal (error screen).

### The dreams so far
| File | Name | Mood | What's there | Links |
|---|---|---|---|---|
| `garden` (`first_dream` in game.txt) | Pavilion Garden | 6 2 | walled garden, sunken pond with flowers, hedge garden with a tower, roofed pavilion up two steps with a stranger, lamps, lilac trees, a chair; spawn in a hedge pen | stranger → pier; tower → hallway; door in the east wall → any |
| `hallway` | The Long Hallway | −4 −5 | 26-tile corridor, warm and dim (fog 1.5–9), lamps in alcoves, a chair, a flower | end door → garden; side doors → any; flower → pier |
| `pier` | Pier over Nothing | 3 −3, `edges = fall` | lamp-lit plank pier over an empty teal sky, chairs at the far end | stranger → garden or hallway |

## Dream Maker (PC dream editor)
`tools/dream_maker.bat` opens `tools/dream_maker.html` (+ `dream_maker.js`, no libraries) in Chrome, or Edge if Chrome is
missing. "Open folder..." takes `apps\ijusthitmyhead` (File System Access API; the handle is remembered in IndexedDB
`ijhh-dream-maker`). It edits `romfs/dreams/*.txt` and `first_dream` in `romfs/game.txt`.
- **Left:** the tile kinds (swatch, letter, short description, cell count, `!` if it has a problem) with "Empty" first; click
  one to paint with it. Below, the selected kind's editor: letter (renaming it renames the map cells), height, top and side
  pictures (a picker with thumbnails from gfx/textures and gfx/objects), roof (ceiling height + texture), object + size +
  ghost, **Leads to** (chips; add any dream or "any other dream"), "you arrive here" (made exclusive: the game only uses the
  last spawn line), a note (kept as the line's `# comment`), copy / delete the kind, show it on the map.
- **Centre, Map:** top-down, top textures shaded by height (`0.22 − 0.07 × h` darkness), thick dark lines for walls (height
  difference > 0.4), thin light lines for steps, roof hatching, objects, a pink dot on tiles that lead somewhere, the arrival
  arrow (pointing the `facing` way). Tools: Brush (drag paints lines), Rectangle, Fill (4-way flood), Pick; right-click
  picks with any tool. Zoom 6–48 px (Ctrl+wheel, +/-). Layers: objects, roofs, letters, heights, grid. Rows/columns can be
  added or removed on any side (nothing in a dream file refers to coordinates). Undo/redo per dream (300 steps, cleared on save,
  because steps remember line numbers).
- **Centre, Where dreams lead:** every dream as a box (sky colour swatch, file, name; tags "☾ night 1", "no way out",
  "nothing leads here"), an arrow per link labelled with the picture and letter, dashed arrows to "any other dream", red boxes
  for missing targets, a loop for a dream that leads to itself. Drag boxes (positions in localStorage `ijhh-dm-graph`, as
  fractions of the view); click a box to open that dream, or a label to open that tile kind.
- **Pictures:** the picker has "Add a picture..." in each group: it copies a PNG from anywhere on the PC into `gfx/textures`
  or `gfx/objects` (name cleaned to lowercase letters, numbers, `-`, `_`, at most 31; refuses names used in the other folder,
  asks before replacing one in the same folder, refuses images over 1024 px) and picks it for the slot that opened the
  picker. PNGs saved into those folders by a paint program are picked up by the 1.5 s poll (it compares the folders' file
  names and dates) and reloaded. Picture problems (shown for every dream): a space or odd character in a file name (breaks the
  Makefile's wildcard), names over 31 letters (render.c `TEX_NAME_LEN`), more than 128 pictures (`MAX_TEX`), any side over
  1024, the same name in both folders, and the pictures' total area over 75% of one 1024x1024 sheet (tex3ds's largest atlas;
  a problem over 100%).
- **Right:** name, sky, light, fog, facing, edges, mood (click or drag on a small chart that also shows the other dreams),
  "night 1 starts here"; Problems; a short how-to.
- **Top:** dream picker (`*` = unsaved, problem counts), New (from a small walled template), Duplicate, Rename (rewrites every
  link to it and `first_dream`; the old file is removed on save), Delete, Undo/Redo, Save (Ctrl+S, saves every changed dream).
  File names: letters, numbers, `-`, `_`, at most 23, not `any`.
- **How it reads and writes:** `parseDream()` copies `dream_load()` / text.c (comments, numbers, tile words, warning wording),
  so its Problems list is what the 3DS would show, plus editor-only checks (links to missing dreams, several spawn kinds,
  > 32 arrival cells, > 64 dreams, duplicate picture names, `first_dream` missing). Problems are found by serializing the model
  and parsing that text. `serializeDream()` changes only edited lines: settings keep their key spacing and `# comment` column;
  an edited tile line is regenerated (`tile X  height H  top T ...`, comment kept at its column, unknown words kept); new
  settings go after the last setting, new tiles after the last tile line; the map block is rewritten only if a row changed (rows
  trimmed on the right). BOM and CRLF are kept. Before writing it checks the file wasn't changed elsewhere since it was read,
  and reads it back after. Files changed outside (text editor) are picked up every 1.5 s if they have no unsaved edits here.
- **When the dream format changes** (new keywords, gateway types), change `parseTile`/`parseSetting`/`formatTile` and the
  tile editor with it, and the tests.
- **Tests:** `sh tools/tests/run_tests.sh` (Git Bash, from this folder): builds pages in `%TMP%\dream_maker_tests` with the real
  dreams, game.txt and pictures in memory (`window.DM_FILES`; nothing on disk changes) and runs headless Chrome.
  `file_tests.js` (36): every dream round-trips byte for byte with no warnings, CRLF+BOM, each kind of edit changes only its
  lines, new/deleted tiles, resize + undo, the new-dream template, problem detection, rename (links, old file, game.txt).
  `ui_tests.js` (28): palette clicks, brush/rectangle/fill/pick with mouse events, the tile editor fields, settings, the mood
  chart, new kind, resize, clicking boxes and labels on the links page, importing a picture (name clean-up, copy, refusing a
  name from the other folder) and the picture-name problem. `?dream=&sel=&view=graph&layers=` work on a test
  page for screenshots (`--screenshot=C:/full/path.png`). The tests expect the shipped dreams; update them when those change.

## Art
- Every PNG in `gfx/textures/` (walls, floors) and `gfx/objects/` (standing pictures) goes into one atlas
  (`romfs/gfx/textures.t3x`, rgba8888) via a Makefile rule that also writes `romfs/gfx/textures.txt` (names in atlas order).
  Dreams refer to a picture by its file name without `.png`, so names must be unique across both folders. Adding or deleting a
  PNG rebuilds the atlas (the rule depends on the folders too). **Limits:** no spaces in file names (Make's wildcard splits
  them), names at most 31 characters, at most 128 pictures (render.c `MAX_TEX`; more are silently skipped), and all of them
  must pack into one 1024x1024 atlas. Alpha test: pixels with alpha 127 or less are cut out; faces aren't culled, so holes in a
  wall show its far side (fences, windows work).
- **Wall textures** are 1 tile wide and (height ÷ width) tiles tall (32×32 = 1 tile, 32×64 `door` = 2 tiles). Faces are split into
  texture-sized pieces stacked **from the bottom** (the atlas can't repeat), so doors stand on the floor; the top piece shows the
  lower part of the texture. **Floors** use the whole texture per tile, top edge to the north (keep floor textures square).
- Textures (32×32 unless noted): grass, checker, stone, brick, hedge, water, boards, plaster, door (32×64).
  Objects: lamp (16×64), tree (32×64), stranger (32×64, a black figure in a wide hat with pale eyes), chair (32×32), flower (32×32,
  a sleepy face). All placeholders generated by PowerShell scripts (not kept); the user can paint over any of them.
- Nearest filtering; UVs are inset half a texel so the atlas never bleeds. Alpha below 50% is cut out (alpha test).

## Engine (source map in `game.h`)
- Units: 1 tile = 1 unit, x east, z south (grid row), y up. Yaw 0 = north, increasing turns right.
- **Mesh** (`render.c`): built once per dream into one VBO; one `C3D_DrawArrays` per eye. Shading by facing (top 1.0, N/S 0.82,
  E/W 0.66, ceiling 0.55) × `light`. **Objects** are a second buffer, rebuilt every frame as upright quads facing the camera's yaw.
- **Fog** is per-vertex in `world.v.pica` (distance = view depth, output in the vertex alpha), blended toward the sky colour in
  texture stage 1. Hardware fog was skipped: its LUT is indexed by non-linear depth, so room-scale fog would be a hard step.
- **Fade** (texture stage 2): mixes everything toward a colour by the stage constant's alpha; the clear colour is mixed the same
  way. Linking (`main.c`): touch → load the target into the second `Dream` slot → fade out to its sky colour (0.9 s) → swap,
  rebuild the mesh, spawn → fade in (1.1 s, you can already walk). Touches are ignored for 1 s after arriving and during fades.
  `C3D_FrameBegin` runs before the game logic each frame: it waits for the GPU, so freeing the old mesh on a swap is safe.
- **Stereo:** two top targets, `Mtx_PerspStereoTilt`, iod = slider / 3, screen distance 2.0; the right eye is skipped when the slider is 0.
- **Player** (`player.c`): eye 0.7 above the feet, radius 0.2, step-up 0.4, headroom 1.0, walk 2.2 / run 4.0 tiles/s, turn 2.4 rad/s,
  gravity 12. Moves one axis at a time (slides along walls); solid objects block as circles. The camera eases up after a step; a
  small head bob while walking. `player_update` returns the touched tile kind with links (or -1).
- **HUD** (`hud.c`): "Day N - dream name"; left: the heart (throbs on each beat), the bpm (pink at 110+), and the green sweep
  trace with a 6-column gap ahead of it; right: a 100-px chart or (SELECT) the minimap (cells brighter = higher, warm = roofed, pale dots =
  objects, a pink arrow for you), up to two warnings in place of the controls line, GPU/CPU ms. `hud_draw_wake` draws the wake
  screen (both eyes on top when the 3D slider is up).
- **Text parsing** helpers shared by dream.c, day.c and heart.c are in `text.c` (BOM/CRLF-safe line reading, comments, numbers,
  hex, and `text_settings()` for `key = value` files like game.txt: each module reads only its own keys).
- **Building:** the Makefile makes the `.3dsx` depend on every file under `romfs/`, because the template only rebuilds it when the
  code changes (an edited dream would ship stale in the `.3dsx`).
- Every frame the 3D state is fully re-bound (citro2d changes it), and `hud_draw` restores blending, turns off the alpha test and
  resets texture stages 1–3 after `C2D_Prepare()` (citro2d doesn't set those).

## Meta art
- `meta/icon.png` / `meta/banner.png`: placeholder dizzy face (x eyes, red bump, stars) on `#2B1E45`. `meta/banner.wav`: 1.2 s
  falling "bonk" plus a three-note twinkle. Generated by PowerShell; replace freely.
