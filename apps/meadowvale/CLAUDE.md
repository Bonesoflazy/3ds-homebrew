# Meadowvale

A small farming and reputation game on citro2d. Toolchain, build pipeline, RSF rules and general 3DS gotchas are in the workspace
`CLAUDE.md` (`C:\Users\Jackson\3ds\CLAUDE.md`). This file is only about this app.

- **Build:** `/c/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/meadowvale && make cia"` → `meadowvale.3dsx` and
  `meadowvale.cia` in this folder. The user can also double-click `build_cia.bat` (same command, then pauses; from a terminal: `./build_cia.bat nopause`). UniqueId **0xF9D41**, product code CTR-H-MDWV (never change it: installs would stop overwriting).
- **Keep this file up to date** in the same change that alters behaviour, tuning, save format, file formats, art cells, the map or plans.

## Setting and story
- Set in a colony on **Earth's Moon** (lava instead of water). **The villagers are aliens native to the Moon, not humans**: Earth is a
  faraway curiosity to them, never "home", and nobody has ancestors there. The sky icons are the Sun (day) and Earth (night), not a
  moon; keep new text consistent (e.g. "Earthrise", not "moonrise").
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
  the price). Buy seeds from Mira, the big watering can and the lava rod from Wren, and the south-field lease from Tobin. Shop items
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
- `romfs/dialogue.txt`: every line in the game. `[<npc>.<situation>]` sections, entries split by `---`, one line per text box so an
  entry can run several boxes, `{a|b}` random picks, `{item} {amount} {npc} {fav} {day} {credits} {rocks}` variables; a missing
  `<npc>.X` falls back to `default.X`. Item-specific gift lines: `[<npc>.gift.<item key>]`. A `{var}` must not sit inside a `{a|b}`
  choice (the parser doesn't nest).
- `romfs/items.txt` (forage/fish/special items: name, icon tile, sell price, forage weight + area, fish weight + difficulty),
  `romfs/gifts.txt` (love/like/hate per villager), `romfs/tuning.txt` (pests, nap hours, gift rep values, rod price, fishing timing,
  quest rewards, all reputation numbers), `romfs/ui_colors.txt` (UI text colours).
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
  hookup, the clock, the pause menu, autosave, and the HUD.
- `source/farm.c`: `crop_defs` (key, name, prices, days), till/plant/water/harvest, overnight growth, pests.
- `source/home.c`: house mess (count, scatter new mess on free floor).
- `source/npcs.c`: villagers (name, dialogue key, sprite, position, favorite crop, shop list, `no_money`, `chat_only`, `needs_quest`),
  and reputation tier names, colours and price multipliers. NPC order matters (saves store `met[]` by index); add new NPCs at the end.
  `chat_only` (talk-only, no menu/rep) and `needs_quest` (hidden until a Q_* bit) are currently unused.
- `source/content.c`: the romfs/*.txt parsers, the `talk_*` dialogue API, items/"things", the bag, gift reactions.
- `source/forage.c`, `source/fishing.c`: those features.
- `source/gfx.c`: sprite sheets, text helpers, UI skin, tile drawing (farm state, open gate and leased field are drawn from
  `SaveData`), and lighting. Lighting covers tiles only (night overlay plus lava glow). Characters are drawn **after** it with
  `lighting_actor_tint()`, so lava never draws over sprites.
- `source/save.c`: `sdmc:/3ds/meadowvale/worldN.sav`, a raw `SaveData` struct (~7 KB, mostly the per-tile `farm` grid) with magic and
  version. It writes a temp file and then renames it. **Bump `SAVE_VERSION` and add a migration in `read_file()` whenever `SaveData`
  changes.** Add new fields at the END of the struct: then an older save is a prefix. Current version is **6**; v2/v3/v4/v5 read
  `offsetof(SaveData, map_id)` / `tips` / `bag` / `rep_gained_today` bytes (`SAVE_Vn_SIZE` in save.c) over `save_new()` defaults.
  v1 saves (pre-farm) keep day, time and met flags, x shifts by `LEGACY_MAP_SHIFT_X`, and the intro replays.
  Spare bit-flag fields (`quests` Q_*, `tips` TIP_*, `day_flags` DF_*) can take new flags without a version bump.
- `source/map.c`: the world map as 58×30 strings (legend at the top of the file; the farm is columns 0–17) and the house map;
  `map_set()` picks the current map that `map_tile()`/`map_solid()` read. Also collision, minimap colours (hand-sampled from
  `tiles.png`), rocks, and sign text.

## Map edits
**Change only the cells you mean to (never retype a whole row), then run `sh maps/check_map.sh` from this folder.** It lists every
cell that differs from `maps/reference.txt` (the last approved layout). Once every listed change is intended, run
`sh maps/check_map.sh --approve`. (Retyping row 19 to add Gerald once erased part of the south field and the bottom house.)
New maps must be added to the extract step in `maps/check_map.sh`.

## Art
- **The user hand-edits these PNGs**, so don't run `art/make_art.ps1`, which overwrites them. `art/add_farm_tiles.ps1`,
  `art/add_house_tiles.ps1` and `art/add_daytime_tiles.ps1` only paint empty cells (`-Force` to repaint) and back up to `art/backup/`.
- `gfx/tiles.png` (128×128, ids = `enum` in `game.h`): 0–15 world, 16–20 farm soil/gate/rubble, 21–23 floor/wall/bed, 24–35 crops
  (3 crops × 4 stages, transparent background), 36–39 table/dust/clutter/rug, 40–42 seed packets, 43–46 doormat/shelf/plant/note,
  47 moon-mites, 48–55 item icons (items.txt `icon =`), 56 fishing bobber. **Free cells: 57–63.** Object tiles (tree, rock, fence,
  sign, gate, rubble, bed, table, plant, shelf, doormat, note) have transparent backgrounds, and `map_base_tile()` draws what goes
  underneath.
- `gfx/chars.png` (256×64): 5 characters, each a 48×64 block of 16×16 frames (rows down/left/right/up, columns stand/stepA/stepB).
  It is **full** (240 px used): a 6th character means widening it to 512 px, which the user should do or approve. Then reference the
  new index in `npcs.c`.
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
**Update 2 (after the user tests update 1):** festivals in a new town square (a separate map like the house, so the farm array size
doesn't change): villagers gather, have festival lines, gift each other, and gifts given at a festival count for more. Ideas under
discussion: Gerald's "Election Day" as a festival, one very expensive purchase to save up for, areas that unlock by day number, and
visiting villagers' houses at high reputation.
