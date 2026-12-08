# Crappy Crafty

An original block-building survival game for the **old 3DS** (citro3d world + citro2d HUD). The user asked for "very close
to how beta 1.7.3 was but some originality": it plays like that era's block games (movement numbers, mining, the survival
loop, food that heals directly with no hunger bar), but every name, block, recipe, creature, texture, sound, terrain shape
and screen layout is our own. **Never copy that game's assets, names, recipes or screens**, and don't add its block or
item names. The user wants to give little input during development, so pick sensible defaults and keep going.

The user named it **Crappy Crafty** (its working title was Delve; the region files still start with "DLVR"). UniqueId
0xFB5D3, product code CTR-H-CRCF, RSF Title `CCRAFTY`. Saves go in `sdmc:/3ds/crappycrafty/`.

## Plan (phases; the user checks each phase on real hardware)
1. **World (done, accepted on hardware 2026-12-07):** terrain and biomes, caves and ores, chunk streaming on a
   worker thread, lighting, walking/swimming physics, breaking and placing, day/night, saving.
2. **Survival (done, accepted on hardware 2026-12-07):** health, damage, death and respawn, an inventory, dropped
   items, crafting, tools, a kiln, crates and food. See "Survival" below.
3. **The map and abandoned villages (written and tested in Azahar 2026-12-07, waiting for a hardware check):** the
   bottom-screen map (asked for by the user, "like the New 3DS edition had") and villages nobody lives in.
4. **The original "later" list (written and tested in Azahar 2026-12-07, waiting for a hardware check):** sound
   and music (Ogg, as I Just Hit My Head does it), flowing water and lava, farming, straw beds, wall torches, a title
   screen with world select. The same session reworked the villages (winding worn roads, six new building kinds),
   after the user found the straight paths unnatural and asked for more house types.

**No creatures, ever (the user's decision, 2026-12-07):** no monsters and no animals. They'd cost performance on the
old 3DS, and an empty world keeps the eerie, lonely mood of the old beta. Don't add mobs or plan for them; food comes
from plants and loot. Abandoned villages fit that mood: built, then left.

## Controls (old 3DS: no right stick)
Circle Pad moves; A/B/X/Y look (X up, B down, Y left, A right; they speed up the longer you hold); dragging on the
bottom screen also looks. R breaks (hold). L opens a workbench, kiln or crate you look at, or sleeps on a straw bed
(sneak + L places against it instead), otherwise eats the held food, tills with a held hoe, otherwise places the held
block or what the held item places (seeds; repeats while held). D-pad up jumps, down
sneaks (keeps you from walking off edges), left/right choose the hotbar slot. SELECT opens and closes the inventory.
START saves and goes back to the title screen (START there quits). New 3DS: C-stick looks, ZL jumps, ZR sneaks. While a window is open, R and L do nothing.
With no window open the bottom screen is the map (see "The map").
player_actions reads sneak from the buttons itself: `player.sneaking` is set in the 20 Hz tick, so down + L pressed
in the same frame used to see the old value and opened the workbench instead of placing.

Movement details: a pressed jump and auto-jump (walking into a one-block step) both set vy = 0.42 *before* that
tick's move, peaking at 1.25 blocks (auto-jump first set it after the move, so gravity ate a tick and it peaked at
0.83: it could never climb a step on hardware; a Perl copy of the tick confirmed both). Swimming into a ledge sets
vy = 0.3 after the water drag, lifting you out. Breaking darkens the block as it goes (`player.break_progress`) and
the bottom screen shows "breaking N%" or "R held".

## Source map (see `source/game.h`)
| File | What |
|---|---|
| main.c | start-up, title → world → title loop (`play_world`), the frame loop, autosave (every 120 s) |
| title.c | the title screen and world list (play, new with the system keyboard, delete) |
| audio.c | ndsp: four streamed channels (music from the SD music folder: Ogg/MP3/WAV; wind, cave, eerie) and decoded short sounds |
| input.c | buttons/touch/sticks, or a test script (autotest, see "Testing in Azahar") |
| fluid.c | flowing water and lava: an update queue, levels in meta |
| farm.c | tilling, random ticks (crops grow, tilled soil wets/dries) |
| blocks.c | block kinds from `romfs/blocks.txt` (format documented at its top); fills the `B_*` ids by name |
| noise.c | seeded Perlin noise (2D/3D, fbm) |
| gen.c | terrain: height, 5 biomes, beaches, caves (trilinear 3D noise lattice), ore veins, trees, plants |
| world.c | the chunk pool, streaming, get/set block, job hand-out, edits |
| light.c | exact chunk lighting (worker) and incremental relight after an edit (main thread) |
| mesh.c | section meshes: cubes, crosses, liquids; face culling |
| worker.c | the worker thread and its job queues |
| save.c | region files and level.txt (a growing text buffer, `tb_printf`), written by a background thread |
| render.c | citro3d: sky, sun/moon, world passes, block outline, dropped items (`render_item_quad`) |
| player.c | looking, 20-tick movement, hazards (falls, air, lava, fire, suffocation), digging, placing, eating, death |
| items.c | item table: blocks are items 1–255, `romfs/items.txt` adds 256+; stack text for saves |
| inventory.c | `inv_add`, recipes.txt (shaped/shapeless matching, smelting, fuel), block entities (kilns, crates) |
| entity.c | dropped items: physics, pickup, drawing, saving |
| ui.c | the bottom-screen touch windows (inventory, workbench, kiln, crate) |
| hud.c | top: crosshair, hotbar, hearts, air bubbles, hurt/fire/death overlays, pickup list; bottom: map or info page, death panel |
| map.c | the bottom-screen map (a wrapping 256 × 256 texture, one texel per block) |
| village.c | abandoned villages: layout per cell, roads, buildings, decay; keeps trees out of them |
| settings.c | `romfs/settings.txt`, overridden by `sdmc:/3ds/crappycrafty/settings.txt` |
| world.v.pica | the vertex shader (light curve, per-vertex fog) |
| `../../shared/text.c` | the workspace's text-file helpers |

## World engine
- **Chunks** 16 × 16 × 128 (`BIDX = x<<11 | z<<7 | y`, a column is contiguous), 8 sections of 16³. Per chunk: blocks,
  meta and light (sky << 4 | block), 96 KB. Sea level 63, anchorstone (unbreakable) at y 0–3.
- **Pool:** W × W slots with W = 2(radius + 2) + 1, slot = (cx mod W, cz mod W). Radius 4 → 169 chunks ≈ 16 MB; radius
  6 (the maximum) → 289 ≈ 27 MB. States FREE → LOADING → GENERATED → LIGHTING (needs its 8 neighbours GENERATED) →
  LIT; a section is meshed when its chunk and the 8 neighbours are LIT. `busy` stops a slot being reused while a job
  reads it. Jobs are handed out nearest first (load out to radius + 2, light to radius + 1, mesh to radius).
- **Sections** carry `want`/`have` version numbers: an edit bumps `want`; a worker mesh built for an older number is
  thrown away.
- **Worker thread** (Craftus Reloaded's hardware-tested pattern): `APT_SetAppCpuTimeLimit(30)` then
  `threadCreate(prio - 1, core 1)` (core 2 on a New 3DS), falling back to prio + 1 on core -2.
- **Lighting:** a worker lights a whole chunk exactly from a 46 × 46 region (the chunk plus 15 blocks of each
  neighbour): sky straight down, then a flood from the edges of the sky columns; block light from glowing blocks.
  After an edit the main thread relights incrementally (removal flood, then refill; full sky light passes straight
  down unchanged) and remeshes every section in the changed box right away (after `C3D_FrameBegin`, which waits for
  the GPU, so old meshes can be freed).
- **Generation:** 13 noises. Biomes by temperature/humidity: tundra (snow turf, ice), desert (sand over sandrock),
  ashwood (pale trees), forest, plains. Height = 67 + continent × 30 + hills × (3 + 20 · roughness) + ridges.
  Trees come from a 3 × 3 chunk neighbourhood so they cross chunk edges. Ores: coal (y 5–110), iron (5–62), gold
  (5–30), azure (5–15). Lava pools at y ≤ 10 in caves.
- **Saving:** only modified chunks, RLE-coded, in region files `r.<rx>.<rz>.bin` of 32 × 32 chunks ("DLVR" v1, a
  1024-entry offset/size table). `level.txt` (written as level.tmp, then renamed) holds `seed`, `time`, `spawn = x z`,
  `player`, `look`, `hotbar_slot`, `health`, `fire`, `dead`, `bed = x y z`, `death_at = x z`, `inv = <slot>:<stack> ...` (slots 0–8 are the hotbar),
  one `drop = x y z <stack> <age>` per dropped item, `kiln = x y z burn burn_max cook <in> <fuel> <out>` and
  `crate = x y z <27 stacks>`. A stack is `name*count` or `name*count*used` (tool wear), `-` for empty; items are
  saved by name, so renumbering items.txt doesn't break saves (an unknown name is dropped). All writing happens on a background thread on core -2 (prio + 1, the workspace's SD-card rule);
  loading checks the pending queue first so a chunk that left and came back gets its newest copy.
  **Test trick** (test scripts now do most of this, see "Testing in Azahar"): edit `%APPDATA%\Azahar\sdmc\3ds\crappycrafty\worlds\world1\level.txt` while Azahar is closed (time 14500 is
  night; a low `player` y lands you in the first cave above, since the spawn settles upward into open space; a high y
  tests fall damage; `inv = 0:iron_ore*3 1:coal*6` hands out items; `look = <yaw> <pitch>` aims exactly, which beats
  steering with the look buttons, since they speed up while held. Yaw π/2 faces east.) Quit with START first so the game's own save
  doesn't overwrite the edit. `player = x 127 z` drops you onto the ground anywhere (a new-spawn settle). To find a
  village while testing, a temporary readout calling `layout()` for the cells around you (removed again) worked well.

## Survival (phase 2)
- **Content files:** `romfs/items.txt` (items 256–511: picture, stack size, tool kind/tier/speed/uses/damage, heal,
  `returns` e.g. broth → bowl), `romfs/recipes.txt` (`make` shaped/shapeless, `smelt`, `fuel`; `a|b` means either;
  shapes may sit anywhere in the grid and be mirrored; 2×2 shapes also work in the inventory), and new blocks.txt keys
  `drop_count`, `rare <item> <chance>` (leaves → wildpear 4 %), `front <picture>` (kiln/crate front, faces the player
  when placed: meta = FACE_*), `ui bench|kiln|crate`. All formats are documented at the top of each file.
- **Items and stacks:** `Stack {id, count, used}`; ids 0–255 are blocks. 36 inventory slots, 0–8 the hotbar.
  `inv_add` fills matching stacks first, then empty slots, and returns what didn't fit.
- **Mining (the old rule):** progress per tick = speed / hardness / (30 if the block can be harvested, else 100);
  speed is the tool's when it fits the block, else 1. ÷ 5 with the head under water, ÷ 5 off the ground. A 5-tick pause
  after each block. A block needing a tool (`tool`/`tier` in blocks.txt) drops nothing without one. Tools wear 1 per
  block (2 for a sword) and break at `uses`. Breaking a block also drops a plant standing on it.
- **Health:** 20 half-hearts, no regeneration, no hunger: food heals at once (wildpear 4, broth 10). Falls hurt
  ceil(distance − 3). Air 300 ticks under water, then 2 damage each time it reaches −20. Lava 4 damage and sets you
  on fire for 300 ticks (1 damage per 20 ticks; water puts it out). Inside a solid block: 1. 10 ticks of immunity
  after a hit. Hearts shake at ≤ 4. **Death** drops everything where you fell and shows a panel; A or the Wake up button
  respawns at the world spawn (on the highest block of that column, so a shaft dug at spawn lands you at its bottom,
  as in the old games).
- **Dropped items** (entity.c, max 128): gravity 0.04, ground friction 0.588, bounce, float in water, burn in lava,
  vanish after 6000 ticks. Picked up within 1.3 blocks after a 10-tick delay (40 when thrown with Drop hand). Blocks
  draw as small turning cubes, items as a picture facing the camera; both come from the block atlas.
- **Windows** (ui.c, bottom screen, touch): slots of 24 px; rows at y 22 (crafting/kiln), 100 (inventory), 178
  (hotbar); right panel at x 228 with the Hand slot, Take (All / Half / One: how much a touch picks up or puts down;
  on a crafting output, All crafts as many as possible), Drop hand and Close. **A touch acts when the stylus lifts**, at
  the last position read while held (acting on the KEY_TOUCH down frame did nothing in Azahar). Closing returns the
  grid and hand to the inventory or throws what doesn't fit. Workbench/kiln/crate windows close past 7 blocks or when
  the block goes.
- **Block entities** (inventory.c, max 256): kilns (cook 200 ticks per item; fuel ticks from recipes.txt; the block
  switches between kiln and kiln_lit, which gives light 13) and crates (27 slots). Breaking one drops its contents.

## The map (map.c)
- With no window open, the bottom screen shows the map: north up, you in the middle as an arrow, the spawn point as
  a little house and your last death as a red cross (both clamp to the edge when off the map). Header: day, time,
  your block position. Buttons: − / + (2, 3 or 4 pixels per block) and **i**, which switches to the old status and
  help page (it has a Map button to come back). Dragging anywhere else on the map still looks around; a touch that
  *starts* on a button never turns the view (player.c), and a button acts on release (ui.c → `hud_bottom_tap`).
- A 256 × 256 RGB565 texture in linear memory, `GPU_REPEAT`, one texel per block: block (x, z) is texel
  (x & 255, z & 255), memory row z (row 0 is the top, v = 1). Drawing picks the window around the player with a
  subtexture whose top > bottom (top < bottom means "rotated" to citro2d: it drew the map transposed, which looked
  like a mirror image plus dark strips) and lets the coordinates run past 1.
- Each 16 × 16 tile remembers which chunk it shows. `map_update` (after `C3D_FrameBegin`, nearest first, 2 tiles a
  frame) maps loaded chunks in view and darkens tiles whose chunk isn't loaded; `world_set_block` redoes one column.
  Per texel it keeps the top block, height and water depth; colours come from the **average of each block's top
  picture** (`render_texture_average`, opaque pixels only), so art changes recolour the map. Plants and torches
  are seen through. Shading: brighter if higher than the block to the north, darker if lower; water darkens with
  depth (checker-dithered). The whole map is tinted darker at night.
- The death mark is saved as `death_at = x z` in level.txt.

## Abandoned villages (village.c)
- The world is cut into cells of 20 × 20 chunks; about two cells in three get a village at a seeded spot, if the
  ground there is above sea level and fairly level (within 7 blocks over a radius of 20).
- **Layout (reworked 2026-12-07: the user found straight paths from the well unnatural, "as if built by some village
  before then got run down", and asked for more house types):** a winding main road crosses the village through
  the well (two sines across a straight line, both zero at the well), and 55 % of villages get a branch road. The
  well stands on a cobbled square (radius about 4.6). Buildings line the roads, 2–5 blocks off (fields and towers
  4–7), doors facing the road, each with a curving lane (a cubic Bézier) to the nearest road point. 6–11 buildings
  wanted, 150 placement tries (clashes with buildings, roads, the square, or ground more than 4 off level are
  rejected; 60 tries often gave only 6).
- **Roads on the ground:** `pave()` mixes shingle, bare soil and rubble with wear that fades toward the edges and
  the village's rim (verges where grass comes back; desert: sand and sandrock). Width wobbles along the road.
- **Kinds** (most per village / weight): cottage 6/30 (5–7 × 5–7), L-house 2/12 (a wing behind the main block; the
  walls and roof follow the union of both rectangles), two-storey 2/9 (7 high, an upper floor at +4 with holes, four
  stairs along the back wall, a crate upstairs), hall 1/8 (7 × 9), chapel 1/6 (stone, tall windows, a steep roof,
  stone gable ends, a 3 × 3 bell tower 9 high at the far end with an empty belfry), smithy 1/7 (open front, log
  posts, a cold kiln and a crate), shed 2/9 (two crates, storehouse loot), ruin 3/10 (low broken walls, grass inside,
  maybe a crate), watchtower 1/5, field 2/8. 20 % of villages still have one torch burning (cottage, L-house, ruin or
  two-storey). 40 % of cottages, L-houses and two-storey houses have an old straw bed.
- Like trees, a village is a pure function of the seed: every chunk works out the layouts of nearby cells (cached,
  6 cells, worker thread only, keyed by cell and world seed since the title screen switches worlds) and writes only
  its own part. Decay is hashed per block (`bh`), never sequential random. `village_clearing` keeps trees off
  buildings, the square (radius 8) and roads (within 3.5), and drops 70 % of the rest inside a village.
- Timber houses: log corners (outer and inner corners of an L), board walls (45 % weathered planks, gaps more common
  higher up), windows (half broken), a stepped gable roof with a log ridge and boarded gable ends, 30 % fallen in
  (boards lying below). Style by biome: plains/forest planks + oak logs, tundra pine corners, ashwood grey boards +
  ash logs, desert all sandrock with a flat roof. Fields: old furrows (55 % wet tilled soil, the rest soil), wild grain
  at any stage on 30 % of cells (it grows slowly without care), dry shrubs, water channels every third row, a broken
  low wall. The well: a mossy ring, water 4 deep, log posts, half a roof.
- **Crates and loot:** a village crate is a crate block whose meta is `front face | table << 3` (the mesher masks the
  front with `& 7`). It has no block entity until it's first opened or broken (`be_ensure`), when it's filled from
  `romfs/loot.txt` (tables cottage, hall, tower, chapel, smithy, storehouse; seeded by the world seed and the
  position; "worn" tools come 40–90 % used).
- Blocks made for them: `mossy_rubble` and `weathered_planks` (usable wherever rubble and planks are in recipes).
- Villages only appear in chunks that were never saved: old worlds get them in places you haven't changed.
- Test commands: `village`, `buildings` (see "Testing in Azahar"). Seed 12345 has villages at (182, −223) (chapel,
  two-storey, smithy, tower, two fields) and (−1114, 214) (chapel, hall, ruin, two-storey, three cottages).

## Sound (audio.c, tools/make_sounds.ps1)
- ndsp, like I Just Hit My Head: Ogg Vorbis decoded with Tremor (`-lvorbisidec -logg`), and for music also MP3
  (devkitPro's `3ds-mpg123`, `-lmpg123`, opened the way the hardware-tested player ctrmus does it: `mpg123_open`,
  `mpg123_getformat`, then `mpg123_format_none` + `mpg123_format(rate, ch, MPG123_ENC_SIGNED_16)`) and 16-bit PCM
  WAV (read straight from its data chunk). Four **streamed** channels
  (0 music, 1 wind, 2 cave, 3 eerie; 3 wave buffers × 4096 frames each, stereo-sized), refilled by a thread at main priority
  + 1 on core −2 that the ndsp frame callback wakes. Short sounds (steps, digging, effects) are decoded whole into
  linear memory at start (about 540 KB) and played on channels 4–13 with pitch and pan; `place()` gives a 16-block
  distance falloff and a pan from the player's right-hand vector.
- Ambient: wind = sky^1.5 × a height factor (louder up high and at night), cave = (1 − sky) × how far below y 60;
  both fade at 0.8/s. Eerie sounds (groan,
  knock, sigh, rumble, drip; streamed): every 1.5–4 minutes deep in caves, at night now and then, never by day.
- Each block has a `sound` material (blocks.txt) for footsteps (every 1.6 blocks, not while sneaking), landing,
  digging (every 0.25 s), breaking and placing; glass shatters. Effects: splash (into water fast), hurt, eat, pop
  (pickup), fizz (lava, and lava meeting water), sleep.
- **Music (the user, 2026-12-07: "play at random like old minecraft", and "a file i can drag and drop any song and
  see other songs in there"):** the songs are whatever is in **`sd:/3ds/crappycrafty/music/`** (.ogg, .mp3, .wav;
  any rate, mono or stereo). On the first start the game makes that folder, copies its own three pieces from
  `romfs/audio/music/` into it and writes a README.txt; deleting the folder brings them back. The folder is read again
  each time a song is due, so added files count without a restart. Like beta: the first song comes at a random
  moment within `music_first` minutes (10), then `music_gap` minutes of quiet after each (random between `10 20`).
  Songs are shuffled: each plays once before any repeats, and a new round doesn't start with the last one. Music also
  plays on the title screen. A file that can't be read ends at once and counts as played. In Azahar the folder is
  `%APPDATA%\Azahar\sdmc\3ds\crappycrafty\music\`.
- Volumes in settings.txt: `music_volume`, `ambient_volume`, `sound_volume`. Without `sd:/3ds/dspfirm.cdc` the game
  runs silent and says so.
- Every sound is generated by `tools/make_sounds.ps1` (C# synthesis at 22050 Hz mono, then ffmpeg to Ogg): the
  three piano pieces (hollow, lanterns, old_roads; 45–54 s), wind, cave, the eerie set, steps per material, effects.
  About 750 KB in `romfs/audio/`. Verified in Azahar only by readouts (`audio` test command), not by ear: a stereo
  Ogg, a 44.1 kHz stereo MP3 (with a space in its name) and a 48 kHz stereo WAV each played through to the end.
  Not yet checked on hardware: how much CPU decoding a 44.1 kHz stereo MP3 takes on an old 3DS.

## Liquids (fluid.c)
- A liquid's meta: bits 0–2 its level (0 = source, 1–7 flowing), bit 3 falling. World generation makes only
  sources, which sit still until something next to them changes: `world_set_block` calls `fluid_changed`, which
  queues the liquid there and its 6 neighbours (water after 5 ticks, lava after 30). One FIFO ring per liquid (the
  delay is fixed, so due times stay in order) plus a hash set so a place waits only once; at most 96 updates a tick.
  A linear search of one big list froze the game during a flood.
- An update: lava touching water hardens (a source into **cinderstone**, a new block that needs an azure pick;
  flowing lava into rubble). A flowing block takes its level from its neighbours (lowest + 1, lava + 2), becomes
  falling under the same liquid, dries up past 7; water with two source neighbours over ground becomes a source.
  Then it falls if it can, and flowing liquid that falls or rests on its own kind goes no further (spreading
  sideways at every height of a waterfall flooded the whole area). Otherwise it spreads sideways toward the nearest
  drop within 4 blocks (lava 2), or every way if there's none. Water washes plants and torches away (dropping them);
  lava burns them.
- Changes go through `world_set_block_soft` (relit at once, remeshed by the worker). Pending updates aren't saved.
- Drawing: height = 16 · (8 − level) / 9 sixteenths (a source 14, as before), full under more of the same liquid;
  the side step to a lower neighbour of the same liquid is drawn. Swimming counts only when the surface is above
  your shins (lava: touching it); breath only when the eye is below the surface.

## Farming (farm.c)
- Hoes (wood, stone, iron, gold, azure; `rows MS/.S`, works in the 2 × 2 grid): L on turf or soil (or on the grass
  standing on it) makes tilled soil, wet if water is within 4 blocks at its level or one up. Seeds come from tall
  grass (12.5 %) and ripe grain; L with seeds plants `grain_1` on tilled soil only (`crop` in blocks.txt). Items can
  place blocks with `places` in items.txt.
- **Random ticks:** every tick, 3 random cells of every section of every chunk within the view radius get a look
  (about once a minute per block). A block with `grows` moves to the next stage with chance 1/2 on wet tilled soil,
  1/5 on dry, 1/30 elsewhere (wild village grain), with light ≥ 9. Grain: grain_1 → 2 → 3 → ripe, about 7 minutes
  wet, 17 dry. Tilled soil follows its water; dry and empty, it goes back to soil (1 look in 4); buried, it turns to soil.
- Ripe grain drops one grain and two seeds (`drop seeds  drop_count 2  rare grain 1`); unripe drops a seed. Food: `dough` (three grain,
  shapeless) smelts into a `loaf` (heals 8).

## Beds, sleeping and wall torches
- **Straw bed** (grain over planks, `rows GGG/PPP`): a `shape low` block (a cube cut to `height` 5/16, not solid;
  its sides show the bottom of their picture, unsquashed). L on it: it becomes the place you wake after dying
  (`bed = x y z` in level.txt; if it's gone when you die: "Your bed was gone" and the world spawn). At night (from tick
  12600 to 23400 of the day) you sleep: the top screen fades to black over 1.5 s, the clock jumps to sunrise
  ("Morning, day N"), and fades back in. You can't sleep while burning. Input is ignored while asleep.
- **Wall torches:** a torch placed on the side of an opaque solid block hangs on it (meta = the direction of that
  wall, FACE_NORTH..EAST); the mesher draws the crossed picture leaning out from the wall, foot against it. Breaking
  the wall drops it; a wall torch doesn't fall when the block under it goes. Not on ceilings.

## Title screen (title.c)
- Top: the name over a still night (stars that twinkle, the moon, blocky hills, a dark empty house). Bottom: the
  worlds in `sdmc:/3ds/crappycrafty/worlds/` that have a level.txt, newest played first (level.txt's date), each
  with its day count. Up/Down or a tap choose; A, Play or a second tap plays; X/New asks for a name and a seed with
  the system keyboard (empty seed = random, a number is used as is, other text is hashed); Y/Delete asks once
  ("Sure?"), then removes the folder's files; START quits.
- START in a world saves it (`world_shutdown`) and comes back here; `play_world` resets the player, dropped items,
  block entities, the map and the liquid queue before `world_init`. settings.txt's `world` only picks which world is
  selected first (and the world a test script plays).

## Testing in Azahar (input.c, tools/emu.ps1 -Action quiet)
- The game reads `sdmc:/3ds/crappycrafty/autotest.txt` at start (renamed to autotest.ran, so it runs once) and plays
  it instead of the real buttons; the commands are listed at the top of input.c (wait, hold, circle, touch, drag, tp,
  village, look, time, give, slot, clearinv, shot, log, block, audio, buildings, fill, fluids, grow, heal, god,
  freeze, quit, title). Shots are taken from the framebuffers (400 × 480 BMP: top screen over the bottom one,
  centred). It logs to autotest.log; at the end it logs "end" and then idles forever, because an app that exits
  makes Azahar bring its window to the front.
- A script skips the title screen and plays settings.txt's world (Azahar's SD has `world = vtest`, seed 12345),
  unless its first line is `title`.
- `powershell -ExecutionPolicy Bypass -File tools/emu.ps1 -Action quiet -App crappycrafty -Rom <full .3dsx path>
  -Script <script> -Out <folder for PNGs> -TimeoutSec N` runs Azahar on a hidden desktop, so the user's screen is
  never touched ("took focus: no"), waits for "end", closes Azahar and converts the shots.
- `fill`, `tp` and `give` edit the test world for good (it autosaves): pick fresh spots, or a torch left over from
  an earlier run gets in the way.

## Rendering
- **Cave culling** (render.c `find_visible`, mesh.c `section_connections`): when a section is meshed, a flood
  over its open (non-opaque) cells records which of its 6 faces see which others (`Section.conn`). Each frame a
  walk goes outward from the camera's section: a step is taken only if the next section is in the frustum, doesn't
  go back against a direction already taken on that path, and the face entered through connects to the face left
  by. Unmeshed sections count as open. On hardware, looking straight down took the GPU to 22 ms (44 with 3D),
  because every cave wall under the ground was in the view cone; that view now draws about 10 sections instead of
  dozens. The bottom screen shows "sections drawn".
- One shared index buffer; `C3D_DrawElements` per section and pass. Passes: solid, cutout (alpha test > 0x7F),
  translucent (blended, sorted far to near, no depth writes).
- Vertex: position s16 × 4 in 1/16 block from the section corner, atlas UV s16 × 2 (× 32767), light u8 × 4
  (sky, block, face shade, -). Face shades: top 255, sides 204/153, bottom 128; plants 230.
- **Shader light:** `l = max(sky - daySub, block) / 15`, `b = l / (4 - 3l) · 0.95 + 0.05`, × face shade.
  daySub = 11 × (1 - daylight), so day and night need no remeshing. Per-vertex fog in the colour alpha; texture stage
  1 mixes toward the sky colour.
- Day = 24000 ticks (20 a second → 20 minutes), tick 0 = sunrise; the HUD clock shows tick 0 as 06:00.
- Stereo: `Mtx_PerspStereoTilt` per eye; HUD drawn on both eyes. Near plane 0.05 (see render.c for why).
- The sun, moon and outline are "dynamic quads" appended to `s_dyn` for both eyes, flushed once per frame (the GPU
  reads them at `C3D_FrameEnd`). The outline uses 1/256-block units so its thin bars aren't rounded away.

## Art
Everything is generated by `tools/make_textures.ps1` (blocks 16 × 16, workbench/kiln/crate faces, mossy rubble,
weathered planks, item pictures in
`gfx/items/` including the 25 tools from one palette per material, cinderstone, tilled soil, the grain stages, the
straw bed, seeds/grain/dough/loaf, sun, moon, hearts, air bubble), `tools/make_sounds.ps1` (every sound, see
"Sound") and `tools/make_meta.ps1`
(icon, banner, banner jingle), from fixed seeds. Run them from Git Bash with `powershell -ExecutionPolicy Bypass -File
tools/<script>.ps1` (`make_textures.ps1 -Only <name>` remakes matching pictures only). Hand-painted replacements are
welcome: drop a PNG over the generated one and stop regenerating it. The Makefile packs `gfx/blocks/*.png` and
`gfx/items/*.png` into `blocks.t3x` (one atlas, so dropped items draw with the world shader) and `gfx/ui/*.png` into `ui.t3x` (sorted by name) and writes the name lists next to them, so adding a
picture needs no code change; blocks.txt refers to pictures by file name.

## Status and open questions
- Phase 1 tested in Azahar 2127.1: terrain, walking, breaking/placing, the outline, torches lighting at night, a cave,
  saving and reloading (2026-12-07).
- **First hardware report (2026-12-07):** it runs and the world draws correctly (culling winding fine, worker thread
  fine). Problems: couldn't climb a block (auto-jump bug, fixed), GPU 22 ms looking down (cave culling added:
  **6 ms with 3D on** looking down, confirmed on hardware; phase 1 accepted by the user),
  and "breaking with R doesn't work": the user was tapping R, not holding it (the help text said only "R: break";
  it now says "hold R: break", and the block darkens while breaking).
- **The map and villages tested in Azahar (2026-12-07):** the map matches the world (checked facing north and east),
  zoom and info buttons, drag-look on the map, the night tint, spawn and death marks; a forest village (cottages
  with gable roofs, a hall with debris and two crates, the tower, the well, the field, paths); a hall crate filled
  with hall loot on first open. CPU stays about 4.7–5.4 ms. Not yet seen: desert, tundra and ashwood villages.
- **Phase 2 tested in Azahar (2026-12-07)**, driven with `tools/emu.ps1 -Action tap`: digging by hand and pickup,
  planks/sticks/workbench in the 2×2 grid, a stone pick on the workbench, a kiln (placed, lit, smelted iron, saved
  and reloaded mid-burn), fall damage, death (everything dropped, saved, picked up again), eating a pear and broth
  (the bowl came back). Not yet exercised: crates, drowning, lava and fire, tool wear to breaking.
- The D-pad (jump, sneak) shares the left thumb with the Circle Pad, so jumping while walking relies on auto-jump.
- **The "later" list tested in Azahar (2026-12-07)**, all through quiet test scripts: the new villages (fly-over and
  close-ups of the chapel, two-storey stairs, smithy, L-house, ruins), wall torches (placed, dropped with their
  wall), water spreading, falling through a hole and spreading below, flowing lava hardening to rubble, tilling under
  tall grass, planting, growth, crop art, sleeping at 21:09 to 06:00 of day 2, the title screen (new world made and
  played, back to the title with START, delete's "Sure?"). Sound only by readout. **Not on hardware yet**, and not
  yet tried: the system keyboard (tests skip it), cinderstone from a lava source, a bed respawn after death,
  desert/tundra/ashwood villages since the rework, frame time during a big flood.
- Night is as dark as the old games (sky light 4 at night); raise the 0.05 ambient in world.v.pica if it's too dark on
  the small screen.
