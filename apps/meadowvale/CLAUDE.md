# Meadowvale

A small farming and reputation game on citro2d. Toolchain, build pipeline, RSF rules and general 3DS gotchas are in the workspace
`CLAUDE.md` (`C:\Users\Jackson\3ds\CLAUDE.md`). This file is only about this app.

- **Build:** `/c/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/meadowvale && make cia"` → `meadowvale.3dsx` and
  `meadowvale.cia` in this folder. The user can also double-click `build_cia.bat` (same command, then pauses; from a terminal: `./build_cia.bat nopause`).
  The `.3dsx` depends on every file in `romfs/` (`ROMFS_DEPS` in the Makefile, added 2026-12-06), so text edits no longer ship stale in it. UniqueId **0xF9D41**, product code CTR-H-MDWV (never change it: installs would stop overwriting).
- **Keep this file up to date** in the same change that alters behaviour, tuning, save format, file formats, art cells, the map or plans.

## Setting and story
- Set in a colony on **Earth's Moon** (lava instead of water). **The villagers are aliens native to the Moon, not humans**: Earth is a
  faraway curiosity to them, never "home", and nobody has ancestors there. The sky icons are the Sun (day) and Earth (night), not a
  moon; keep new text consistent (e.g. "Earthrise", not "moonrise").
- **Moon life isn't split into plants and animals** (the user's lore, 2026-12-05). The villagers are animal-like themselves,
  but they don't split living things into separate kingdoms the way humans do: to them, an Earth animal is just a plant that
  moves fast and is more complex. Lines written before this don't mention it; nothing contradicts it.
- You were exiled from your colony as "neurotic, shifty, a loose cannon" (villagers keep using insults like these). Intro narration
  plays, then you talk to Elder Tobin, who gives you the locked farm west of the village plus starter seeds and credits
  (`STORY_ARRIVED → NEED_ELDER → FARMING`). Before talking to Tobin, villagers only say `before_elder` (doesn't count as meeting),
  forage and fishing are off, and Tobin has a "!" marker (and a blinking minimap dot).
- Running joke: Gerald the rock is "running for elder"; one line each in the villagers' `neutral` pools and
  `gerald.chatter`, marked `# Gerald for Elder`. The top-left rock (map letter `a`, `map_is_aaron()`) is "Aaron" and can always be
  talked to (`[aaron.rock]`).

## Gameplay
- **Loop:** face a farm tile and press A, which tills, plants the L/R-selected seed, waters, or harvests depending on the tile's state.
  Watered crops grow one stage per day. Sell by talking to villagers (each has a favorite crop that pays 1.5×; reputation tier changes
  the price). In the Sell menu each item row has an amount (`MenuOpt.qty`, shown as "< 3 > of 5", starting at the whole stack):
  Left/Right changes it, holding repeats via `hidKeysDownRepeat()` (`hidSetRepeatParameters` in main.c), and it wraps at both ends.
  `sell_goods(n, item, amount)` uses 0 to mean all. Buy seeds from Mira, the big watering can and the lava rod from Wren, and the south-field lease from Tobin. Shop items
  can require a reputation tier.
- **House, sleep and chores:** A at your front door (`D`, map.c) goes inside: a separate 12×7 map (`MAP_HOME`, `home_rows` in map.c);
  the doormat tile walks you back out. Sleep in the bed after 18:00 (to 06:00); in daytime the bed offers a **nap** (`nap_hours` or
  until 18:00; naps don't cure Tired). Mess (dust/clutter, `home_mess` in `SaveData`) appears daily (`MESS_PER_DAY`, cap `MESS_MAX`);
  face it and press A to clean. Sleeping in a spotless house = **Well rested** (faster next day). Each sunrise you didn't sleep through
  adds to `nights_awake` (**Tired**: slower, villagers use their `tired` lines; the first villager each day lowers reputation by
  `REP_TIRED`, but **tiredness can never take reputation below 0**: they're worried, not scared). Indoors is lamp-lit (lighting
  `strength` `INDOOR_LIGHT`). A heads-up appears at 23:00. The first visit inside shows `[home.intro]` once (`tips` bit `TIP_HOUSE`;
  add new one-time tips as more `TIP_*` bits). The note on the wall (`N`, tile 46) reads `[home.note]`.
- **Daytime activities:** foraged items (walk over to pick up; respawn daily; `forage.c`), **gifts** (one per villager per day,
  `gifted_today`), **moon-mite pests** (once a day at `pest_hour`; a crop with mites doesn't grow that night; A shoos them), **lava
  fishing** (rod from Wren, face lava + A; `fishing.c` timing minigame), **Pip's rock quest** (offered at Friendly: greet every rock on
  the map (`map_rock_count()`, `{rocks}` in dialogue); Gerald, the `G` rock at (53,19), talks and gives a pebble). Items live in
  `SaveData.bag`, keyed by an FNV hash of the items.txt key. "Things" = crops (0..NUM_CROPS-1) then items; the Sell/Gift menus list all
  of them. Y toggles the bag on the bottom screen.
- **Festivals** (update 2): every `festival_every` days (tuning.txt, 5 = days 5, 10, 15...), once you have the farm.
  - **Schedule** (`fest_schedule()` in festival.c, called every frame): the kind is picked at random (weighted `chance`)
    **the day before**. It avoids repeating the last one, and `once` festivals (Election Day) never come back
    (`fest_once[]` in the save). If it's only picked on the day itself, it skips any whose finale is under 2 hours away.
    When a festival day passes, it moves to `fest_last_*` so villagers can mention it the next day.
  - **Grounds:** world rows 30–39, below the festival gate `h` at (26,29), reached by the path south of Tobin's house.
    The gate opens from the festival's `opens` time until midnight. It's one-way: if your feet are on or past it, you can
    always walk out. Villagers move (teleport) to their `spot`s at opening time; after the finale they stay until you leave
    the grounds (`place_villagers()`, which waits if someone would land on you). Forage never spawns on the grounds.
  - **Talking:** on the eve, festival day (before it starts) and the day after, the first talk with each villager plays
    `announce` / `today` / `after` or `missed` instead of the menu (`fest_news()`; per-villager bits `FF_TOLD`/`FF_TOLD_DAY`,
    and `FF_TOLD` on `fest_last_flags`). On the grounds, Chat plays `chat` (or `afterparty`). The host's menu adds the
    activity ("Enter a crop", "Cast your vote") and "I'm ready for the finale!" once the activity is done. Gifts that are liked
    or loved on the grounds give `festival_gift_bonus` extra reputation (not capped). Arriving gives `festival_attend_rep`
    and the host's `welcome` narration. Villagers "swap gifts" (`[festival.swap]` toasts) now and then.
  - **Activities:** `fishing` (catches on the grounds count; Wren lends a rod, `FF_LOANER`), `judging` (enter one crop; score =
    its sell price + 0–10), `hunt` (pickups at fixed per-day spots, `fest_hunt_spot()`, collected into the bag, bits in
    `fest_found`), `campaign` (vote Gerald or Tobin; `votes` sets the other villagers' votes). Rivals get random scores in
    `rival_score`; your place decides `prize` credits and the `trophy` (1st).
  - **Finale:** at `finale` time, or early via the host. An hour before, a `soon` / `soon_here` warning. If you're on the grounds
    it plays the cutscene `<key>.finale.<result>` (win / place / lose / none; Election: gerald / tobin / none), falling back
    to `.lose` then `.finale`. Then prizes and `finale_rep`. If you're not there, `FF_MISSED` and a `missed_now` notice.
    The clock stops during cutscenes. Election Day: Gerald's map spot is empty (`fest_gerald_away()`) and he's a `prop` on stage.
  - The bottom-screen goal line shows the festival (`fest_goal()`), and "Tomorrow: ..." once a villager has told you.
- **Chat** (`chat()` in play.c) picks a random entry from the section that fits: tired > Pip's rock reminder > wary > night > Tobin's
  all_met > friendly/neutral. Notifications (toasts) word-wrap to two lines.
- **Reputation** starts Wary (−9). Design intent from the user: falling into Wary/Distrusted is easy, climbing out takes a few days per
  tier, and Friendly/Trusted take a long while. It goes up when you meet villagers, give gifts, and sell `SALES_GOAL`+ goods in a day
  (the Sell option shows `[+Rep]` when it would). It goes down when you trample Mira's starpetals (`*` tiles) or are in the **village**
  (columns ≥ `VILLAGE_MIN_TX`) between 01:00 and 05:00. Before an action that will cost reputation, a warning prompt ("Do it anyway /
  Never mind") appears (`needs_permission()` in play.c; already in the village at 01:00 = a warning and a grace period until 02:00);
  the starpetal prompt shows once ever (`TIP_TRAMPLE`). Tiers pick dialogue sections and sell prices. Distrusted players can't sell;
  Pip (`no_money` in npcs.c) never buys. **All reputation numbers (tiers, gains, losses, per-tier daily caps on repeatable gains
  `rep_cap_distrusted` / `rep_cap_wary` / `rep_daily_cap`, applied by `gain_rep()`) are in `romfs/tuning.txt`**; the `REP_*` macros in
  game.h point at them.
- **Controls:** Circle Pad/D-pad move, B run, A talk/use, L/R pick seed, Y bag, START pause menu. Boots to a title menu with 3 world
  save slots (A play, X delete with confirmation, touch supported).
- **Time:** `DAY_LENGTH_SEC` = 10 real minutes per full cycle (5 min daytime 06:00–18:00, 5 min night).

## Content text files (user-editable; the user's preferred way to customise)
- `romfs/dialogue.txt`: every line in the game. The user can edit it with the dialogue editor (see PC web tools). `[<npc>.<situation>]` sections, entries split by `---`, one line per text box so an
  entry can run several boxes, `{a|b}` random picks, `{item} {amount} {npc} {fav} {day} {credits} {rocks}` variables; a missing
  `<npc>.X` falls back to `default.X`. Item-specific gift lines: `[<npc>.gift.<item key>]`. A `{var}` must not sit inside a `{a|b}`
  choice (the parser doesn't nest).
- `romfs/festivals.txt`: one `[key]` per festival (name, host, chance, once, opens/finale times, activity, hunt item/count,
  rivals + rival_score, prize, trophy, finale_rep, votes, gerald, villager `spot`s, `prop`s). Documented at the top of the file.
  Saves remember festivals by an FNV hash of the key, so never rename one. Max 8 festivals (`MAX_FESTIVALS`).
- `romfs/cutscenes.txt`: festival finales as scripts, one command per line: `say`, `walk` (optionally `nowait`), `place`,
  `face`, `wait`, `fade out/in`, `camera`, `effect confetti|sparkle|none`, `backdrop earthrise|eclipse|none`. Parsed by `festival.c` into `CsCmd`s;
  run by `cutscene_update()` in play.c. Preview them with the cutscene viewer (see PC web tools). Festival lines in dialogue.txt are `[<key>.<situation>(.<villager>)]`, falling back to
  `[festival.<situation>]` (the list is in the FESTIVALS header in dialogue.txt).
- `romfs/items.txt` (forage/fish/special items: name, icon tile, sell price, forage weight + area, fish weight + difficulty),
  `romfs/gifts.txt` (love/like/hate per villager), `romfs/tuning.txt` (pests, nap hours, gift rep values, rod price, fishing timing,
  quest rewards, all reputation numbers, festival frequency and bonuses), `romfs/ui_colors.txt` (UI text colours).
- Parsed by `content.c` at startup; the first mistake shows as a red bar on the title screen. **Put new game text/content in these
  files, not C tables.**
- To add a tuning value: field in `Tuning` (game.h), default + key in `content.c`, a sanity clamp in `tuning_fix()`, and a commented
  line in tuning.txt (the file's value overrides the C default, so update both).

## Source files
- `source/game.h`: all shared constants (tiles, time, crops, story, `SaveData`, flags) plus cross-file prototypes.
- `source/main.c`: init plus the title ↔ play state machine. It saves on exit if mid-game (including HOME → Close).
- `source/title.c`: the main menu (world slots, showing day, credits and reputation; content-file warnings).
- `source/play.c`: the live `SaveData st` (the whole game state), movement/collision (feet hitbox, corner sliding; `tile_blocks()`
  opens the gate), NPC AI, dialogue (pre-wrapped typewriter text, `DialogueEnd` actions for story beats), the talk/sell/gift/shop
  menus, reputation events (`check_reputation_events()` is where new "shifty" behaviours go; add a matching warning in
  `needs_permission()`), warning prompts, entering/leaving the house (fades), sleep and naps, chores, forage pickup, rocks, fishing
  hookup, the clock, the pause menu, autosave, and the HUD. Also running festivals (section "Festivals": villager lines,
  host activities, gift swaps, the finale), `festival_tick()` (notices, villagers gathering, finale timing), the cutscene
  runner (`cutscene_update()`, walkers, fade, camera), its screen effects (`draw_effects()`), and backdrops (`backdrop_*`).
  A backdrop is a drawn scene that replaces the map on **both screens**, treated as one tall picture: the bottom screen
  sits under the middle of the top one (offset 40, 240). While a cutscene runs, its fade covers the bottom screen too.
  The Earthrise finale uses the only backdrop so far. The Moon's curve runs along the bottom of the top screen, and its
  lower half fills the bottom screen. Earth rises from behind the Moon (`earthrise`), stops, then slides over the Sun
  (`eclipse`): the sky darkens, the stars come out, Earth goes dark with a red ring, and the Moon dims.
- `source/farm.c`: `crop_defs` (key, name, prices, days), till/plant/water/harvest, overnight growth, pests.
- `source/home.c`: house mess (count, scatter new mess on free floor).
- `source/npcs.c`: villagers (name, dialogue key, sprite, position, favorite crop, shop list, `no_money`, `chat_only`, `needs_quest`),
  and reputation tier names, colours and price multipliers. NPC order matters (saves store `met[]` by index); add new NPCs at the end.
  `chat_only` (talk-only, no menu/rep) and `needs_quest` (hidden until a Q_* bit) are currently unused.
- `source/content.c`: the romfs/*.txt parsers, the `talk_*` dialogue API (up to 24 `{variables}` at once, `MAX_VARS`),
  items/"things", the bag, gift reactions. Its parser helpers are shared as `content_parse_ini`, `content_warn` etc.
- `source/festival.c`: parses festivals.txt and cutscenes.txt, and decides when festivals happen (`fest_schedule`,
  `fest_is_today/tomorrow`, `fest_last`, `fest_gate_open`, `fest_gerald_away`, `fest_hunt_spot`). No game-state changes
  except the schedule fields.
- `source/forage.c`, `source/fishing.c`: those features.
- `source/gfx.c`: sprite sheets, text helpers, UI skin, tile drawing (farm state, open gate and leased field are drawn from
  `SaveData`), and lighting. Lighting covers tiles only (night overlay plus lava glow). Characters are drawn **after** it with
  `lighting_actor_tint()`, so lava never draws over sprites.
  **Lamps** (2026-12-06, the user asked for Minecraft-style light): every `T_LANTERN` map tile (`light_source()`) is light level
  `LAMP_LEVEL` (5), one less on each tile next to a lit one (a flood fill, `light_update()`, redone only when the map changes).
  Trees, walls, windows, doors, roofs, eaves, indoor walls and shelves (`light_blocks()`) get lit on their near side but stop it;
  lava, fences and signs don't. `lighting_level_at()` gives 0..1, squared so the light fades fast at the edge. At night a lit tile's
  darkness is cut by `LAMP_CUT` and it gets a white `LAMP_R/G/B/A` wash (white on purpose: no atmosphere on the Moon to colour light; the user makes their lights white); tiles change in whole-tile steps, like Minecraft. The
  lantern itself is redrawn over the dark like lava. Each character's tint uses the light at their feet tile. If nothing on screen
  is lit, it falls back to the single full-screen rectangle. To make something else a light, add its tile to `light_source()`
  (and to the cutscene viewer's `lightGrid()`).
- `source/save.c`: `sdmc:/3ds/meadowvale/worldN.sav`, a raw `SaveData` struct (33,920 bytes, mostly the `farm` grid) with magic and
  version. It writes a temp file and then renames it. **Gameplay saves run on a background thread** (`save_write_async()`), because
  a synchronous SD write froze the game for about a second whenever a text box closed or the autosave ran. The thread has
  slightly lower priority than the game, so it runs while the game waits for the screen. Every other save function calls
  `save_wait()` first. Leaving the game (pause menu → title/quit, closing the app) uses `play_save_now()`, then
  `save_shutdown()` in main.c. A failed background save shows a toast. **Bump `SAVE_VERSION` and add a migration in `read_file()` whenever `SaveData`
  changes.** Add new fields at the END of the struct: an older v7+ save is then a prefix, read over `save_new()` defaults.
  `prefix_size(v)` says how much each version held (v7 = `offsetof(SaveData, fest_day)`); add a case when the version goes up.
  Current version is **8** (v8 added the `fest_*` fields, 56 bytes).
  - **Map size is decoupled from the save:** `farm` and `home_mess` are stored at fixed `SAVE_MAX_MAP_W/H` (128×64) and
    `SAVE_MAX_HOME_W/H` (32×16), not `MAP_W/H`, so maps can be resized within those limits with no save change (`_Static_assert`s
    in game.h enforce the limits). On load, cells outside the current map are cleared, as are forage spots and a player position
    off the map. Raising a SAVE_MAX_* changes the layout: that needs a new version plus a migration.
  - v2–v6 saves are migrated by `upgrade_old()` from `SaveDataV6`. That is a frozen copy of the old layout, with 58×30 / 12×7 grids
    written out as literals and `_Static_assert`s pinning its offsets (measured from the real v6 build). Never edit that struct.
    v1 saves (pre-farm) keep day, time and met flags, x shifts by `LEGACY_MAP_SHIFT_X`, and the intro replays.
  - Tested on the PC: mingw64 gcc at `C:\msys64\mingw64\bin` compiles the real save.c against stub `3ds.h`/`citro2d.h`, with
    `fopen` etc. macro'd so `sdmc:/` maps to a local folder. If save.c changes, re-test the same way. The festival test does
    the same with content.c, festival.c, map.c, npcs.c, farm.c and home.c too, and `romfs:/` mapped to `romfs/`. It loads the
    real text files (no content warnings), checks that every finale has a cutscene, simulates 300 days of scheduling
    (festivals only on multiples of 5, Election Day once, no back-to-back repeats), checks the hunt spots, and checks the
    v7 → v8 migration.
  Spare bit-flag fields (`quests` Q_*, `tips` TIP_*, `day_flags` DF_*) can take new flags without a version bump.
- `source/map.c`: the world map as `MAP_W`×`MAP_H` strings, currently 58×40 (legend at the top of the file; the farm is columns
  0–17; rows 30–39 are the festival grounds below the festival gate `h`: stage `+` at x 30–34 / y 32–33, lanterns `L`,
  sand to fish from at x 46–47), and the house map. `map_fest_gate_row()` / `map_in_fest_area()` find the grounds from
  the gate. The grounds have no rocks, so Pip's rock quest is unchanged. Growing the map to 40 rows made the bottom-screen
  minimap 2 px per tile instead of 3;
  `map_set()` picks the current map that `map_tile()`/`map_solid()` read. Also collision, minimap colours (hand-sampled from
  `tiles.png`), rocks, and sign text.

## Map edits
**Change only the cells you mean to (never retype a whole row), then run `sh maps/check_map.sh` from this folder.** It lists every
cell that differs from `maps/reference.txt` (the last approved layout). Once every listed change is intended, run
`sh maps/check_map.sh --approve`. (Retyping row 19 to add Gerald once erased part of the south field and the bottom house.)
New maps must be added to the extract step in `maps/check_map.sh`.

**PC web tools** live in `tools/`, each opened by a launcher next to it: `tools/map_editor.bat`, `tools/cutscene_viewer.bat`,
`tools/dialogue_editor.bat` (the user wanted them all in tools/; each `PAGE` path is relative to the .bat's own folder). They open
Chrome, or Edge if Chrome is missing. In every tool, "Open folder..." still means apps\meadowvale, not tools. `tools/project.js` is shared by all three: it parses the game's source (below) and handles folder
access, so no tool keeps its own copy of the maps. Its second half (`Object.assign(MVP, ...)`) holds the game-text helpers that the
viewer and the dialogue editor share: festivals.txt/cutscenes.txt parsers, `expandVars` (talk_expand), `wrapText`/`textWidth`
(the PC stand-in for the 3DS font), `drawPanel` (draw_panel's 9-slice) and `parseUiColors`. All three use the same IndexedDB
entry, so a folder chosen in one is remembered by the others.

**PC map editor** (for the user): `tools/map_editor.bat` opens `tools/map_editor.html`. "Open folder..." picks this folder
through the File System Access API, which works in Edge and Chrome but not Firefox; the folder is remembered in IndexedDB.
- It **parses everything from the source**, keeping no copy of its own: legends from the comments above `map_rows`/`home_rows`,
  char→tile from `map_tile_in()`/`home_tile()`, object backgrounds from `map_base_tile()`, solidity from `map_solid()`, sizes,
  `VILLAGE_MIN_TX` and the player start from game.h, villager spots from npcs.c, and signs from `signs[]`. So keep those in the
  same shape: a `case 'x': return T_...;` switch, a `// legend` comment block, and `{ x, y, "text" }` sign entries.
- Saving rewrites only the text inside each row's quotes and the `signs[]` entries; the rest of map.c stays byte-identical.
- **Resize** (Map size panel): grows or shrinks the **right/bottom** edges only, up to SAVE_MAX_*, so no other coordinates change.
  "Keep the outer border" (the default) moves the last row/column out to the new edge: border rows extend with their own material,
  and new rows get the border on both ends. Signs on a moved border follow it. It warns about anything cut off or moved: villager
  spots (npcs.c), PLAYER_START / WORLD_DOOR / HOME_ENTRY (game.h; these do NOT move), doors, farmland, signs. It's undoable. Saving a
  resized map regenerates that array's row lines in the same style (`"...", // N`) and writes the new numbers into game.h's
  `MAP_W/MAP_H/HOME_W/HOME_H`.
- It outlines cells that differ from `maps/reference.txt` and has an **Approve** button, which does the same as `--approve`.
- It warns about villagers or fixed spots on solid tiles or off the map, signs without text, duplicate doors or Geralds, moved
  rocks, and more than 32 rocks (`rocks_greeted` is a u32).
- Parsing is in `project.js` (`MVP.parseProject`, `MVP.writeMapC`, `MVP.writeGameH`, `MVP.resizeRows`), the editor's logic in
  `map_editor.js` and the page in `map_editor.html`. To test after changing it, embed the source files into a copy of the page
  (`window.ME_TEST = true`, then `project.js` and `map_editor.js` by absolute path) and drive it with headless Chrome or Edge
  (`--headless=new --dump-dom` / `--screenshot`). A resized 70×36 / 14×9 map was compiled into the game to confirm it builds.

**Cutscene viewer** (for the user, and for Claude when writing cutscenes): `tools/cutscene_viewer.bat` opens `tools/cutscene_viewer.html`.
It plays any cutscene from cutscenes.txt as the game would: the festival grounds at the festival's finale time (night lighting
included), villagers at that festival's `spot`s and `prop`s, walking, text boxes, fades, effects and backdrops on both screens.
- **Controls:** pick a cutscene, then use Restart, Pause, Step (one frame), speed and Auto-advance. Space or a click is A. Clicking a
  command in the script list jumps there (it fast-forwards, pressing A). Hovering over the top screen shows the tile x,y and whether
  it's solid, which helps when picking where people stand. The `{variables}` panel has example values that match the chosen
  variant (win / place / lose / none, Election's gerald / tobin / none), and they can be edited.
- **Live reload:** it checks the files every 1.5 s, so saving cutscenes.txt (or festivals.txt, the PNGs...) replays the scene.
- **Export GIF...** records the chosen cutscene, with lines advancing at auto-advance pace, and downloads `<name>.gif`. Options:
  both screens or top only, 1x or 2x, 30 or 15 fps, and starting from the start or from the highlighted line. The GIF writer
  is in the same file (no library). Each frame has its own palette (median cut over 256 colours), holds only the rectangle
  that changed, with unchanged pixels transparent, and repeated frames are merged. 30 fps uses delays of 3 and 4 hundredths
  of a second, so it keeps exact time. Sizes for the 66 s Earthrise finale: 3.4 MB (both screens, 30 fps), 2.4 MB (top
  only), 1.8 MB (15 fps), 7.6 MB (2x). The Derby win is 1.2 MB. It takes about 10 s to record. Tested by decoding the
  output in Chrome and in .NET's GIF reader (frame count, total length, sample frames).
- **Checks** over every cutscene: the same parse warnings as the game, `{variables}` the game never fills in, people placed on or
  walking through something solid (walks are straight lines, across then up/down), unknown festivals, and lines that may need
  more than the 3 rows the text box has. The text uses a PC font, so line breaks are close to the 3DS but not exact.
- **It copies play.c's cutscene code** (`cutscene_update`, the dialogue box, `draw_effects`, `backdrop_*`, lighting) in
  `tools/cutscene_viewer.js`. Change both together. It reads the numbers from the source: `TEXT_SPEED`, `BOX_TEXT_*`, `STEP_DIST`,
  `CS_WALK_SPEED`, `BD_*` and `bd_path` (play.c), `GLOW_*`/`NIGHT_*`/`LAMP_*`/`UI_*` and the `grid_cell(cutscene_sheet, ...)` positions
  (gfx.c). A new backdrop or effect needs adding in both places. It only shows the world map (no house or Earth yet).
- **Testing it / previewing a cutscene without a browser window:** build a page that sets `window.MV_FILES` (each file's text, and
  data URLs for the PNGs) before `project.js` and `cutscene_viewer.js`. The page then opens those files, takes
  `?scene=<name>&at=<command index>&frames=<n>`, draws that moment and sets the title to "ready". Take a screenshot with headless
  Chrome (`--screenshot=C:/full/path.png`: forward slashes; a path with escaped backslashes silently wrote nothing).
  The dialogue editor works the same way with `dialogue_editor.js`: it takes `?slot=<section name, or scene:<name>>&entry=&box=`
  (or `&say=<n>`), sets the title to "ready", and saves into memory instead of disk; `DE` exposes the parse/serialize functions.

**Dialogue editor** (for the user): `tools/dialogue_editor.bat` opens `tools/dialogue_editor.html`. It edits `romfs/dialogue.txt` and the
words of the `say` lines in `romfs/cutscenes.txt`.
- **The tree** on the left: each villager → Meeting / Chatting (by reputation tier, night, tired) / Selling / Gifts (love, like,
  neutral, hate, already, per-item reactions, "+ React to one item...") / Quests and special moments (Pip's rocks, Wren's first
  fish) / Festivals (each festival's situations for that villager) / Cutscenes (scenes they speak in). Then Everyone (the
  `[default.*]` lines), Festivals (per festival: narration, what everyone says, each villager, props, finale cutscenes; plus the
  shared `[festival.*]` lines), Gerald and the rocks, Story and your house, and **Other** for sections the game never looks up.
  A filled dot means the situation has lines of its own. A hollow dot means it borrows the fallback, and the page offers to "Write
  lines just for X". `!` marks problems. The search box matches situation names and the text of every line.
- **Which situation reads which section** is copied from play.c in `buildTree()` (npc_say → `[<villager>.X]` then
  `[default.X]`; festival lines → `[<fest>.X.<villager>]`, `[<fest>.X]`, `[festival.X]`; props → `[<fest>.prop.<name>]`). The help
  text quotes the reputation numbers from tuning.txt and the gift lists from gifts.txt. **When play.c gets a new dialogue
  situation, add it to `VS`/`GROUPS`/`FW` in dialogue_editor.js**, or the new section will be listed under Other.
- **Editing:** each version is a text area, one line per text box, with an optional note (saved as a `# ` comment above it).
  Versions can be added, copied, moved and deleted. A section can be removed to fall back to the shared lines.
- **Preview:** the top screen with the real `ui.png` box and name tag, the speaker's sprite, `{variables}` filled from editable
  example values, and `{a|b}` choices stepped one at a time or shown at their longest. `festival.swap` shows as a notification.
- **What you can type** (right panel): a table of `{one|two|three}`, new line = new box, versions and notes, then every
  `{variable}` with what it means, split into the ones that work in the chosen situation and the rest (folded away). Clicking one,
  or Insert, types it at the cursor in the line you were last in.
- **Which `{variables}` each situation gets** is copied from play.c in `villagerVars`/`festVars`/`sceneVars`: npc_say sets
  `npc fav day credits rocks`; selling adds `amount item` (the plural, or "everything"); gifts add `item`; festival lines get
  `festival opens finale host score` (+ `npc` when a villager says it, `item total` for hunts, `entry` for judging); finales add
  `winner best place prize` or the vote counts; gift swaps get `giver receiver item`; story, house, Gerald and rock lines get none.
  **Variables are never cleared in the game**: one used where it isn't set shows its last value (or stays as typed), so the checks
  warn about that too. Update these functions if play.c starts setting variables somewhere new.
- **Checks** (every line in both files): lines starting with `#` or `[`, `---` inside a version, `{variables}` the game never
  fills in (taken from every `talk_var("...")` in play.c and content.c) or doesn't fill in for that situation, a `{var}` inside a `{choice}`, more than 3 rows in the
  box (2 for notifications), over 511 characters, more than `MAX_BOXES` boxes, extra lines where only the first is used, duplicate
  sections, `gift.<key>` for an item that doesn't exist, and content.c's `MAX_SECTIONS`/`MAX_ENTRIES`/`MAX_LINES`.
- **Saving** (Ctrl+S) rewrites only the sections you changed. Untouched sections, comments and banners stay byte for byte, and the
  BOM and line endings are kept. A new section goes after the last one with the same prefix (`[mira.sell]` after Mira's last
  section, ahead of the next banner). Before writing, it checks the files weren't changed by another program since it read them,
  and it reads each file back after saving. When nothing is unsaved, outside edits are picked up by themselves (it checks every 1.5 s).
- Tested headlessly: both files round-trip byte for byte; editing one line changes only that line and keeps the
  `# Gerald for Elder` notes; adding then removing a section gives back the original file; removing a section takes its comment
  with it; a cutscene edit changes one line; save through the page writes the typed text. A deliberately broken section showed
  every expected warning.

## Art
- **The user hand-edits these PNGs**, so don't run `art/make_art.ps1`, which overwrites them. `art/add_farm_tiles.ps1`,
  `art/add_house_tiles.ps1`, `art/add_daytime_tiles.ps1` and `art/add_festival_tiles.ps1` only paint empty cells (`-Force` to repaint) and back up to `art/backup/`.
- `gfx/tiles.png` (128×128, ids = `enum` in `game.h`): 0–15 world, 16–20 farm soil/gate/rubble, 21–23 floor/wall/bed, 24–35 crops
  (3 crops × 4 stages, transparent background), 36–39 table/dust/clutter/rug, 40–42 seed packets, 43–46 doormat/shelf/plant/note,
  47 moon-mites, 48–55 item icons (items.txt `icon =`), 56 fishing bobber, 57 lantern post (object), 58 stage planks,
  59–62 festival item icons (Star-shard, Painted Pebble, Blue Ribbon, Derby Trophy), painted as placeholders by
  `art/add_festival_tiles.ps1`. **Free cell: 63.** Object tiles (tree, rock, fence,
  sign, gate, rubble, bed, table, plant, shelf, doormat, note) have transparent backgrounds, and `map_base_tile()` draws what goes
  underneath.
- `gfx/chars.png` (256×64): 5 characters, each a 48×64 block of 16×16 frames (rows down/left/right/up, columns stand/stepA/stepB).
  It is **full** (240 px used): a 6th character means widening it to 512 px. Then reference the new index in `npcs.c`.
- **Growing the sheets is fine** (the user OK'd it for Update 3): add space to the PNGs, keeping existing cells where they are.
  Sizes must be powers of two (≤ 1024). `tiles.png` 128×128 → 128×256 gives cells 64–127 with no other change: cells are
  read across 8 per row. Then add the ids to the tile `enum` before `T_COUNT`. A separate sheet (e.g. `gfx/earth.png` + `earth.t3s`,
  loaded in `gfx_load()`) is the other option, for Earth's objects.
- `gfx/cutscene.png` (256×256): big pictures for backdrops, drawn at 2x. Moon 160×160 at (0,0), Earth 40×40 at (160,0),
  Sun 24×24 at (208,0); the rest is free. The positions are in `gfx_load()` (`cs_img[CSI_*]`), and the scene layout is the
  `BD_*` defines in play.c. `art/add_cutscene_art.ps1` painted placeholders (only empty areas, `-Force` to repaint).
- **UI skin:** `gfx/ui.png` (128×64, 16×16 cells). Row 0 = boxes `UI_BOX, UI_NAMETAG, UI_SELECT, UI_HUD, UI_SLOT, UI_SLOT_ON,
  UI_WARN, UI_BAR`, drawn 9-slice at 2x by `draw_panel()` (4-px corners fixed, edges/middle stretched). Row 1 = icons `ICON_A,
  ICON_MORE, ICON_SUN, ICON_EARTH, ICON_CURSOR` (2x, over a tile), `ICON_COIN` via `draw_icon()`. Text colours come from
  `romfs/ui_colors.txt` (defaults in gfx.c). Use `draw_panel`/`ui_colors`, not raw rects, for new UI. `art/add_ui.ps1` paints default
  cells only where empty (backs up first).
- **HOME Menu icon and banner** (`meta/icon.png` 48×48, `meta/banner.png` 256×128) are built from the sprite sheets by
  `art/make_banner_icon.ps1`. It reads `gfx/*.png` without writing them, and backs up the old meta images to `art/backup/`.
  The banner shows the house, the farm, the player, Pip, Wren, lava and the title; the icon shows a ripe star crop with Earth behind it.
  Scenes are laid out at 1x, then scaled 2x. `-OutDir <folder>` writes a preview elsewhere without a backup. Rerun it after sprite
  changes, then rebuild. PowerShell gotcha: type function parameters `[int]`, or a negative argument like `-3` arrives as text.
  The author shown on the HOME Menu is `APP_AUTHOR` in the Makefile (Noelle).

## Planned next
**Update 2: festivals only.** Started and built 2026-12-05 (all five festivals, the grounds, save v8, placeholder art).
**The user playtested it through two festivals the same day and is happy with it.** They'll redo the grounds' look and art
themselves later, so don't restyle them unasked. The details are under Gameplay → Festivals. The user's decisions:
- **Every 5 days.** Each festival's kind is picked **at random** from several kinds, each with its own theme.
- Each kind has a **random activity in line with its theme**, and **ends with a cutscene**.
- The festival area is part of the **main world map**, not a separate map. It's closed off normally and opens only on festival day,
  at the end of a short walk. Make room with the editor's Resize if needed. The gate probably works like the farm gate (`g`): a map
  character that's solid except when a condition holds.
- Villagers gather there, have festival lines, and gift each other; gifts given at a festival count for more.
- **Gerald's Election Day** (Gerald running for elder) is one of the random kinds, and happens **only once**. **Gerald can't win.**
  Ending cutscene: Tobin cites a very specific rule in the village rule book, that a village leader must at least be able to move
  a couple of steps forward to be an allowed candidate. (This pays off the "Gerald for Elder" lines already in dialogue.txt.)
- Kinds (all approved): Gerald's Election Day (Tobin hosts; once), Lava Fishing Derby (Wren), Harvest Fair (Mira, crop judging),
  Earthrise Night (evening; find star-shards; watch Earth rise), Rock Day (Pip; pebble hunt; "Rock of the Year").
- **The ending cutscene IS the festival's finale**: Earth rising, winners announced, Tobin's rule book. It plays at each festival's
  own **closing time**, with a warning an hour before, or **early** if you finish the activity and tell the host you're ready.
  If you're not in the festival area at closing time, **you miss it**: the festival ends, villagers mention it the next day, and
  there are no finale rewards.
- **Announced the day before**: the kind is picked the day before, and villagers say which festival it is.
- **Location: out of the village, south of Tobin.** Below the bottom tree line, reached by the path south of Tobin's house.

**Update 3: the big purchase is a rocket to visit Earth for a day** (the user's idea). Notes so far:
- Very expensive, something to save up for (an earlier suggestion was roughly 3,000–5,000 credits, about 15–25 days of good farming).
- Art is complex. Use very basic placeholders at first. The sprite sheets may need to grow; `chars.png` is already full.
- Keep it consistent with the setting: the villagers are Moon natives and Earth is a faraway curiosity, never "home". A day on
  Earth is a trip abroad, not a homecoming.
- **The user's design (2026-12-05):**
  - **The Moon is home, for the player too.** Earth is a first visit to a strange place. The time limit is the reason to go
    back to the Moon: your suit can't keep you alive there for long.
  - **The first trip** opens with a short cutscene: the player looks around for a moment, then an alarm goes off in their suit
    saying they need to return home. **Every trip ends** when time runs out, with a cutscene of you climbing into the rocket and
    it lifting off.
  - **The rocket is bought once.** **Each trip then costs a lot** on its own (e.g. fuel), so trips are rare and planned.
  - **Tech tree:** after you get back from the first trip, a short cutscene plays where **Tobin shows you a workbench**.
    Interacting with it opens the tech tree. Upgrades let you **stay longer and longer** on Earth. Some cost credits
    (relatively expensive), some cost items brought back from Earth.
  - **Earth is a separate map** (like the house). You walk around **sampling** the ground and things there. Finds are **sparse and
    rare**, sometimes nothing spawns at all. They range from **furniture**, **crops** (seeds to grow at home) and **animal
    carcasses**, to **artifacts**.
  - **Animal carcasses count as crops at the Harvest Fair**: villagers don't tell plants and animals apart (see Setting).
  - **Earth crops** need nothing special to grow. (A suggestion to raise with the user, **not required**: carcasses could be used
    as fertiliser.)
  - **Artifacts:**
    - **Sell** for a hefty amount compared to other items.
    - **Display** one at a festival whose theme it matches, for a big edge, maybe a guaranteed win.
    - **Donate** them to a **museum**: a new map in town that unlocks during Update 3.
  - **The ending:** collecting everything from Earth and filling the museum (meant to be hard: trips cost a lot and items are
    rare) **earns the town's trust forever** and **ends the game with a cutscene**. Afterwards, the same save keeps playing so
    you can carry on (e.g. making money for fun).
- Still to decide when Update 3 starts:
  - Rocket price and per-trip cost.
  - The tech-tree steps: how much longer each one lets you stay, and the exact prices.
  - The list of Earth items, and which artifact matches which festival.
  - Where the museum and workbench go on the map.
  - What "trust forever" means in the game (e.g. reputation locked at the top tier).
  - New art: grow `tiles.png` / `chars.png`, or add a separate Earth sheet (see Art; the user approved either).

**Later ideas (not scheduled):** areas that unlock by day number (could reuse the festival gate), and visiting villagers' houses at
high reputation (each needs an interior map).
