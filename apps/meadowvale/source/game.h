#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>

// World units are "art pixels": one tile = 16, drawn at SCALE x on screen.
#define TILE   16
#define SCALE  2
#define MAP_W  58               // the outdoor world (the farm grid in SaveData uses these)
#define MAP_H  30
#define LEGACY_MAP_SHIFT_X 18   // v1 saves were made before the farm was added on the west side of the map

// Maps. map.c has one "current" map that map_tile()/map_solid()/etc. read from.
enum { MAP_WORLD, MAP_HOME };
#define HOME_W 12               // inside your house
#define HOME_H 7
#define HOME_ENTRY_TX  5        // where you appear inside, just above the doormat
#define HOME_ENTRY_TY  5
#define WORLD_DOOR_TX  5        // where you appear outside, just below your front door
#define WORLD_DOOR_TY  7
#define VILLAGE_MIN_TX 19       // columns >= this are the village (east of the farm's tree line)

#define TOP_W  400
#define TOP_H  240
#define BOT_W  320
#define BOT_H  240

#define MAX_NPCS   8
#define MAX_CHARS  8

// Row order in gfx/chars.png
enum { DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_UP };

// Tile ids = cell index in gfx/tiles.png (8 cells per row).
enum {
	T_GRASS, T_FLOWERS, T_PATH, T_SAND, T_LAVA0, T_LAVA1, T_BRIDGE, T_TREE,       //  0- 7
	T_ROCK, T_FENCE, T_SIGN, T_WALL, T_WINDOW, T_DOOR, T_ROOF, T_EAVE,           //  8-15
	T_FARMLAND, T_TILLED, T_TILLED_WET, T_GATE, T_RUBBLE,                        // 16-20
	T_FLOOR = 21, T_IWALL = 22, T_BED = 23,                                      // 21-23 house interior
	T_CROP_FIRST = 24,   // crop c at growth stage s = T_CROP_FIRST + c * CROP_STAGES + s   (24-35)
	T_TABLE = 36, T_MESS_DUST = 37, T_MESS_CLUTTER = 38, T_RUG = 39,             // 36-39 house interior
	T_SEED_FIRST = 40,   // seed packet icon for crop c = T_SEED_FIRST + c                   (40-42)
	T_EXIT = 43, T_SHELF = 44, T_PLANT = 45, T_NOTE = 46,                        // 43-46 house interior
	T_PEST       = 47,   // moon-mites, drawn over a crop
	                     // 48-55: item icons (whatever items.txt points at; defaults use these)
	T_BOBBER     = 56,   // fishing bobber floating on the lava
	T_COUNT      = 64    // every cell of the 128x128 sheet is loadable, so items.txt can use any of them
};

// ---- Time of day --------------------------------------------------------------------------------
// The clock runs in in-game minutes (0..1440). One full day+night takes DAY_LENGTH_SEC real seconds.
#define DAY_LENGTH_SEC     600                                   // 10 real minutes: 5 of daytime (06-18), 5 of night
#define MINUTES_PER_FRAME  (1440.0f / (DAY_LENGTH_SEC * 60.0f))  // at 60 fps
#define SUNRISE            (6 * 60)
#define SUNSET             (18 * 60)
#define START_MINUTES      (8 * 60)
static inline bool is_daytime(float minutes) { return minutes >= SUNRISE && minutes < SUNSET; }

// ---- Crops (farm.c) -----------------------------------------------------------------------------
#define NUM_CROPS   3
#define CROP_STAGES 4    // seed, sprout, growing, ripe
typedef struct {
	const char* key;        // "glowberry" (used in gifts.txt)
	const char* name;       // "Glowberry"
	const char* plural;     // "Glowberries"
	int         seed_price; // what Mira charges per seed
	int         sell_price; // base price villagers pay per crop
	int         days;       // watered days needed to ripen
} CropDef;
extern const CropDef crop_defs[NUM_CROPS];

// ---- Reputation (npcs.c) ------------------------------------------------------------------------
// All reputation numbers live in romfs/tuning.txt. Reputation changes dialogue, sell prices, and what shops will sell you.
#define REP_START          tuning.rep_start
#define REP_MIN            tuning.rep_min
#define REP_MAX            tuning.rep_max
#define REP_MEET           tuning.rep_meet          // meeting a villager for the first time
#define REP_DAILY_SALES    tuning.rep_daily_sales   // selling at least SALES_GOAL goods in one day
#define SALES_GOAL         tuning.sales_goal
#define REP_TRAMPLE        tuning.rep_trample       // walking through Mira's starpetals (once per day)
#define REP_NIGHT_WANDER   tuning.rep_night         // in the village between 01:00 and 05:00 (once per night; your farm is fine)
#define REP_TIRED          tuning.rep_tired         // a villager notices you haven't slept (once per day). Never takes reputation
                                                    // below 0: they're worried about you, not scared of you.
#define NIGHT_START        (1 * 60)   // "dead of night" window for REP_NIGHT_WANDER
#define NIGHT_END          (5 * 60)
#define NIGHT_GRACE_END    (2 * 60)   // already in the village at 01:00? you have until 02:00 to leave
#define LATE_WARNING       (23 * 60)  // when you get the "staying up has consequences" heads-up

// ---- Sleep & chores (home.c / play.c) -----------------------------------------------------------
#define TIRED_SLOWDOWN     0.12f      // walk speed lost per night without sleep...
#define TIRED_MIN_SPEED    0.60f      // ...down to this fraction
#define RESTED_SPEEDUP     1.15f      // slept in a spotless house: faster all next day
#define MESS_PER_DAY       3          // new messes in your house each day
#define MESS_MAX           8
#define MESS_START         4
enum { TIER_DISTRUSTED, TIER_WARY, TIER_NEUTRAL, TIER_FRIENDLY, TIER_TRUSTED };
int         rep_tier(int rep);            // thresholds: tuning.txt (wary_at, neutral_at, friendly_at, trusted_at)
const char* rep_tier_name(int tier);
u32         rep_tier_color(int tier);
float       rep_price_mult(int tier);     // how much villagers pay, relative to the base price

// ---- Story / upgrades / once-a-day flags --------------------------------------------------------
enum { STORY_ARRIVED, STORY_NEED_ELDER, STORY_FARMING };
#define UPG_BIG_CAN  1    // watering also waters the two plants beside the one you face
#define UPG_FIELD2   2    // the overgrown field south of your house becomes usable
#define UPG_ROD      4    // heat-proof fishing rod (Wren)
#define DF_TRAMPLED      1     // starpetal penalty already applied today
#define DF_NIGHT         2     // night-wandering penalty already applied tonight
#define DF_SALES         4     // daily sales bonus already given
#define DF_TRAMPLE_OK    8     // you chose "Do it anyway" at the starpetal warning
#define DF_NIGHT_OK      16    // you chose "Do it anyway" at the night-village warning
#define DF_NIGHT_WARNED  32    // told you to head home (you were already in the village at 01:00)
#define DF_LATE_WARNED   64    // got the 23:00 "staying up" heads-up
#define DF_TIRED_SEEN    128   // a villager already noticed you're tired today

#define DF_PESTS         256   // today's moon-mites have already shown up

#define TIP_HOUSE    1   // saw the "this place is a mess" explanation
#define TIP_TRAMPLE  2   // was warned once about Mira's starpetals (no more prompts after that)

// Quest / one-time story flags (SaveData.quests)
#define Q_ROCKS_OFFERED  1     // Pip asked you to say hi to the rocks
#define Q_ROCKS_DONE     2     // ...and you told Pip you did
#define Q_GERALD_MET     4     // Gerald has spoken to you
#define Q_WREN_FISH      8     // showed Wren your first fish
#define Q_FIRST_FISH     16    // saw the "your first lava fish" message

// ---- UI skin (gfx/ui.png + romfs/ui_colors.txt) -------------------------------------------------
// gfx/ui.png is a 16x16 grid like tiles.png. Row 0 = boxes ("panels"), drawn 9-slice at 2x: the 4x4 corners stay
// crisp and the edges/middle stretch to any size. Row 1 = icons.
enum {
	UI_BOX,        // dialogue box, talk/shop menu, pause menu, warning prompt, delete confirmation
	UI_NAMETAG,    // speaker's name above the dialogue box
	UI_SELECT,     // highlight behind the selected menu option
	UI_HUD,        // bottom-screen panel: minimap frame, two-line notifications
	UI_SLOT,       // inventory slot / world slot on the title screen
	UI_SLOT_ON,    // selected slot
	UI_WARN,       // header strip of the "could affect your reputation" prompt
	UI_BAR,        // reputation bar background
	UI_PANEL_COUNT
};
enum {
	ICON_A = 8,    // "press A" bubble over things you can use (16x16, drawn 1x)
	ICON_MORE,     // blinking "more text" arrow in the dialogue box (1x)
	ICON_SUN,      // daytime: the Sun (1x)
	ICON_EARTH,    // night: Earth, as seen from the Moon (1x)
	ICON_CURSOR,   // frame around the farm tile / mess you're facing (drawn 2x, over a whole tile)
	ICON_COIN,     // next to your credits (1x)
	UI_CELL_COUNT
};

// Text colours, loaded from romfs/ui_colors.txt (these are the defaults if it's missing).
typedef struct {
	u32 box_text, name_text, select_text, disabled_text, warn_text, danger_text;   // text on the top-screen boxes
	u32 hud_text, hud_dim, accent, bottom_bg;                                     // bottom screen / general
} UiColors;
extern UiColors ui_colors;

#define COL_INK    C2D_Color32( 34,  28,  40, 255)   // outlines (minimap markers, shadows) - not skinnable
#define COL_PAPER  ui_colors.hud_text
#define COL_GOLD   ui_colors.accent
#define COL_DIM    ui_colors.hud_dim
#define COL_BOTTOM ui_colors.bottom_bg

// ---- map.c --------------------------------------------------------------------------------------
void        map_set(int map);               // MAP_WORLD / MAP_HOME
int         map_current(void);
int         map_w(void);                    // size of the current map, in tiles
int         map_h(void);
int         map_tile_in(int map, int tx, int ty);
char        map_char_in(int map, int tx, int ty);
char        map_char(int tx, int ty);
int         map_tile(int tx, int ty);       // out of bounds -> T_TREE outside, T_IWALL indoors
int         map_base_tile(int tile);        // tile to draw underneath an object tile, or -1 if none
bool        map_solid(int tx, int ty);      // static collision (the gate counts as closed)
bool        map_is_farmland(int tx, int ty);
bool        map_is_field2(int tx, int ty);
bool        map_is_gate(int tx, int ty);
bool        map_is_home_door(int tx, int ty);
bool        map_is_garden(int tx, int ty);
bool        map_is_gerald(int tx, int ty);
bool        map_is_aaron(int tx, int ty);    // the top-left rock: you can always read about him
int         map_rock(int tx, int ty);     // index of a rock for Pip's quest (village ones first, then the farm's), or -1
int         map_rock_count(void);
u32         map_minimap_color(int tile);
const char* map_sign_text(int tx, int ty);  // NULL if no sign there

// ---- save.c -------------------------------------------------------------------------------------
#define NUM_WORLDS   3
#define SAVE_MAGIC   0x5644574D   // "MWDV"
#define SAVE_VERSION 6            // bump whenever SaveData changes (and add a migration in save.c)

#define FARM_TILLED  1
#define FARM_WATERED 2
#define FARM_PEST    4            // moon-mites: no growth tonight unless you shoo them
typedef struct {
	u8 flags;    // FARM_TILLED | FARM_WATERED | FARM_PEST
	u8 crop;     // 0 = nothing planted, otherwise crop index + 1
	u8 growth;   // watered days so far
	u8 pad;
} FarmCell;

#define BAG_SLOTS  32
typedef struct { u32 hash; u32 count; } BagSlot;          // hash of the item's key in items.txt
#define MAX_FORAGE 24
typedef struct { u32 hash; u8 x, y, active, pad; } ForageSpot;

// Everything that persists. play.c keeps one of these as the live game state and saves it as-is.
typedef struct {
	u32   magic, version;
	u32   day;           // 1-based
	float minutes;       // time of day, 0..1440
	float px, py;        // player position (art pixels)
	u32   facing;
	u32   play_frames;   // total time played, in frames
	u8    met[MAX_NPCS];
	// ---- added in version 2 ----
	u32   story;         // STORY_*
	s32   money;
	s32   reputation;
	u32   seeds[NUM_CROPS];
	u32   crops[NUM_CROPS];
	u32   upgrades;      // UPG_* bits
	u32   seed_sel;      // which seed L/R has selected
	u32   sold_today;
	u32   day_flags;     // DF_* bits, cleared at midnight
	u32   total_sold;
	FarmCell farm[MAP_H][MAP_W];
	// ---- added in version 3 (new fields go at the END so older saves are a prefix of this struct) ----
	u32   map_id;        // MAP_WORLD / MAP_HOME: where the player is
	u32   nights_awake;  // nights in a row without sleeping (makes you Tired)
	u32   well_rested;   // slept in a spotless house: faster until the next day starts
	u8    home_mess[HOME_H][HOME_W];   // 0 = clean, 1 = dust, 2 = clutter
	// ---- added in version 4 ----
	u32   tips;          // TIP_* bits: one-time explanations already shown
	// ---- added in version 5 ----
	BagSlot    bag[BAG_SLOTS];        // items from items.txt (crops/seeds are counted separately above)
	ForageSpot forage[MAX_FORAGE];    // today's forage lying around the world
	u32   forage_day;    // day the forage above was spawned for
	u32   gifted_today;  // bit per villager: already gave them a gift today
	u32   quests;        // Q_* bits
	u32   rocks_greeted; // bit per village rock (Pip's quest)
	u32   fish_caught;
	// ---- added in version 6 ----
	s32   rep_gained_today;   // repeatable reputation gains so far today (capped by tuning.rep_daily_cap)
} SaveData;

void save_new(SaveData* out);
bool save_load(int slot, SaveData* out);       // false if the slot is empty or unreadable
bool save_write(int slot, const SaveData* in);
void save_delete(int slot);

// ---- farm.c -------------------------------------------------------------------------------------
int  farm_stage(const FarmCell* c);            // 0..CROP_STAGES-1
bool farm_is_ripe(const FarmCell* c);
bool farm_field_open(const SaveData* st, int tx, int ty);
void farm_use(SaveData* st, int tx, int ty, int facing, char* msg, size_t n);   // till / plant / water / harvest
void farm_new_day(SaveData* st);               // watered crops grow (unless mites), soil dries out
int  farm_spawn_pests(SaveData* st);           // returns how many crops got mites

// ---- forage.c -----------------------------------------------------------------------------------
void forage_spawn(SaveData* st);               // replace yesterday's forage with today's
int  forage_at(const SaveData* st, int tx, int ty);   // index into st->forage, or -1

// ---- content.c: the editable text files in romfs/ -----------------------------------------------
typedef struct {
	int pests, pest_chance, pest_hour;
	int nap_hours;
	int gift_love, gift_like, gift_neutral, gift_hate;
	int rod_price, fish_wait_min, fish_wait_max, fish_react_ms, fish_hits, fish_misses, wren_fish_rep;
	int rocks_quest_money, rocks_quest_rep;
	int rep_start, rep_min, rep_max, wary_at, neutral_at, friendly_at, trusted_at;
	int rep_meet, rep_daily_sales, sales_goal, rep_trample, rep_night, rep_tired, rep_daily_cap, rep_cap_wary, rep_cap_distrusted;
} Tuning;
extern Tuning tuning;

enum { AREA_ANYWHERE, AREA_FARM, AREA_VILLAGE };
typedef struct {
	const char* key;
	const char* name;
	const char* plural;
	u32         hash;
	int         icon, sell, forage, area, fish, difficulty;
} ItemDef;
#define MAX_ITEM_DEFS 32
extern ItemDef items[MAX_ITEM_DEFS];
extern int     item_count;

void content_load(void);
extern char content_warning[128];   // first problem found in the text files ("" if none)
extern int  content_warnings;

// Dialogue (dialogue.txt)
int  talk_find(const char* name);                              // section index, or -1
int  talk_pick(int section);                                   // random entry (never the last one picked, if possible)
int  talk_lines(int section, int entry, const char** out, int max);
void talk_var(const char* name, const char* fmt, ...);         // sets {name} for lines shown from now on
void talk_expand(const char* in, char* out, size_t cap);       // fills in {vars} and {a|b|c} choices

// "Things" = everything you can carry and give: 0..NUM_CROPS-1 are crops, then items[].
int         thing_total(void);
int         thing_find(const char* key);                       // -1 if unknown
const char* thing_key(int t);
const char* thing_name(int t);
const char* thing_plural(int t);
int         thing_icon(int t);                                 // tile cell
int         thing_sell(int t);                                 // base price (0 = can't sell)
u32         thing_have(const SaveData* st, int t);
bool        thing_add(SaveData* st, int t, int n);             // n < 0 removes; false if the bag is full
int         item_by_hash(u32 hash);                            // index into items[], or -1
int         gift_reaction(const char* npc_key, int t);         // 2 love, 1 like, 0 neutral, -1 hate

// ---- home.c -------------------------------------------------------------------------------------
int  home_mess_count(const SaveData* st);
void home_add_mess(SaveData* st, int count);   // scatter new dust/clutter on free floor tiles (up to MESS_MAX)

// ---- npcs.c -------------------------------------------------------------------------------------
typedef enum { SHOP_SEEDS, SHOP_UPGRADE } ShopKind;
typedef struct {
	ShopKind    kind;
	int         id;          // crop index (SHOP_SEEDS) or UPG_* bit (SHOP_UPGRADE)
	int         price;
	int         min_tier;    // reputation tier needed to buy it
	const char* label;
} ShopItem;

typedef struct {
	const char*        name;
	const char*        key;        // dialogue.txt sections are "<key>.<situation>"; gifts.txt uses [key]
	int                sheet;      // character column-block in chars.png
	int                tx, ty;     // starting tile
	int                facing;
	bool               wanders;
	int                favorite_crop;   // pays 50% more for this one
	const ShopItem*    shop;
	int                shop_count;
	bool               no_money;   // can't buy your goods (Pip is a kid)
	bool               chat_only;  // just talks: no shop, selling, gifts or reputation
	u32                needs_quest;   // Q_* bit that must be set before they appear (0 = always there)
} NpcDef;

extern const NpcDef      npc_defs[];
extern const int         npc_count;
#define ELDER_INDEX 0
#define PIP_INDEX   2
#define WREN_INDEX  3
#define GIFT_SEEDS  6
#define GIFT_MONEY  20

#define PLAYER_SHEET 0
#define PLAYER_START_TX 55     // you arrive from the east, over the bridge
#define PLAYER_START_TY 15

// ---- gfx.c --------------------------------------------------------------------------------------
extern C2D_Image tile_img[T_COUNT];
extern C2D_Image char_img[MAX_CHARS][4][3];
extern int       char_count;

bool  gfx_load(void);
void  gfx_free(void);
void  gfx_begin_frame(void);                   // clears the per-frame text buffer
void  draw_text(const char* s, float x, float y, float scale, u32 color, u32 flags);
float text_width(const char* s, float scale);
void  draw_panel(int panel, float x, float y, float w, float h);   // UI_* box from ui.png, stretched to w x h
void  draw_icon(int icon, float x, float y, float scale, const C2D_ImageTint* tint);
void  draw_tiles(int camx, int camy, int frame, const SaveData* st);   // st = NULL: bare map (title screen)
float night_amount(float minutes);             // 0 = full day, 1 = full night
void  draw_lighting(int camx, int camy, int frame, float minutes, float strength);   // strength 1 = outdoors
bool  lighting_actor_tint(float minutes, float strength, C2D_ImageTint* out);         // false = no tint needed
void  draw_sky_icon(float cx, float cy, float minutes);              // Sun (day) or Earth (night) icon centred on (cx, cy)
void  format_clock(char* out, size_t n, float minutes);               // "14:05"

// ---- fishing.c ----------------------------------------------------------------------------------
typedef enum { FISH_RUNNING, FISH_CAUGHT, FISH_ESCAPED, FISH_CANCELLED } FishResult;
void       fishing_start(void);
bool       fishing_active(void);
void       fishing_cancel(void);
FishResult fishing_update(u32 down, int* caught_item, char* msg, size_t n);   // caught_item = index into items[]
void       fishing_draw(float bob_x, float bob_y, float rod_x, float rod_y, int frame);   // screen coords

// ---- play.c -------------------------------------------------------------------------------------
typedef enum { PLAY_CONTINUE, PLAY_TO_TITLE, PLAY_QUIT } PlayResult;
void       play_start(int slot, const SaveData* s);
PlayResult play_update(u32 down, u32 held);
void       play_draw_top(void);
void       play_draw_bottom(void);
void       play_save(void);

// ---- title.c ------------------------------------------------------------------------------------
typedef enum { TITLE_STAY, TITLE_PLAY, TITLE_QUIT } TitleResult;
void        title_enter(void);
TitleResult title_update(u32 down, int* slot_out);
void        title_draw_top(void);
void        title_draw_bottom(void);
