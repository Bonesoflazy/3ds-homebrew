// Crappy Crafty - an original block survival game for the old 3DS.
//
// Source map:
//   main.c    start-up, the main loop, autosaving
//   blocks.c  the block kinds, read from romfs/blocks.txt
//   noise.c   seeded Perlin noise (2D and 3D)
//   gen.c     terrain generation: height, biomes, caves, ores, trees, plants
//   world.c   the chunks around the player: the pool, streaming, block get/set, the job queues
//   light.c   sky light and block light: whole-chunk lighting (worker) and updates after an edit (main thread)
//   mesh.c    building a section's vertices
//   worker.c  the worker thread (core 1 on an old 3DS): generates, lights and meshes chunks
//   save.c    region files on the SD card, written by a background thread
//   render.c  citro3d: the world, the sky, the block outline
//   player.c  movement (fixed 20 ticks a second), looking, reaching, breaking and placing
//   hud.c     citro2d: the crosshair and hotbar on top, the bottom screen
//   map.c     the map on the bottom screen
//   items.c, inventory.c, entity.c, ui.c   items, crafting and kilns, dropped items, the touch windows
//   settings.c  romfs/settings.txt
//   audio.c   sound: ambient loops, music, eerie sounds, footsteps, effects
//   input.c   the buttons and touch screen, or a test script from the SD card (with screenshots)
//   ../../shared/text.c  reading commented text files
#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdbool.h>
#include <stdint.h>
#include "text.h"

// ---- sizes ----------------------------------------------------------------------------------------
#define CHUNK_W        16
#define CHUNK_H        128
#define SECTION_H      16
#define SECTIONS       (CHUNK_H / SECTION_H)
#define CHUNK_VOL      (CHUNK_W * CHUNK_W * CHUNK_H)
#define SEA_LEVEL      63
#define BIDX(x, y, z)  (((x) << 11) | ((z) << 7) | (y))   // a column's blocks are next to each other
#define MAX_RADIUS     6        // largest render distance (chunks)
#define TICKS_PER_SEC  20
#define DAY_TICKS      24000

static inline int floordiv16(int v) { return v >> 4; }      // arithmetic shift: rounds toward -infinity
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
// Where texel (x, y) of a w-wide GPU texture is stored: 8 x 8 tiles, Morton order inside each. Row 0 is the
// picture's top (v = 1), so a texel at v is in row (1 - v) * h (checked in Azahar with the atlas colours).
static inline u32 tex_tiled_index(int x, int y, int w)
{
	u32 m = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
	return (u32)(((y >> 3) * (w >> 3) + (x >> 3)) * 64) + m;
}

// ---- blocks.c --------------------------------------------------------------------------------------
enum { SHAPE_NONE, SHAPE_CUBE, SHAPE_CROSS, SHAPE_LIQUID, SHAPE_LOW };   // low: a cube cut to `height`
enum { PASS_SOLID, PASS_CUTOUT, PASS_TRANSLUCENT };
#define MAX_BLOCKS 256
#define BLOCK_NAME_LEN 24
enum { FACE_DOWN, FACE_UP, FACE_NORTH, FACE_SOUTH, FACE_WEST, FACE_EAST };   // -y +y -z +z -x +x

typedef struct {
	char  name[BLOCK_NAME_LEN];   // the word blocks.txt uses ("stone")
	char  title[BLOCK_NAME_LEN];  // what the HUD shows ("Stone")
	u8    shape;
	u8    pass;
	bool  defined;
	bool  solid;                  // you collide with it
	bool  opaque;                 // hides the faces of blocks behind it, blocks all light
	u8    opacity;                // how much light it takes away passing through (opaque = 15)
	u8    light;                  // light it gives off (0-15)
	bool  replaceable;            // placing a block here replaces it (water, tall grass)
	bool  needs_ground;           // breaks when the block under it goes (plants)
	bool  crop;                   // planted only on tilled soil; grows there (see farm.c)
	u8    height;                 // shape low: its height in 1/16 block
	u8    grows;                  // the next growth stage (0 = none)
	float hardness;               // digging: ticks = hardness x 30 / speed (x 100 when it can't be harvested)
	int   front_tex;              // a front picture (kiln, crate): faces the way meta says (FACE_*), -1 none
	u8    ui;                     // UI_BENCH / UI_KILN / UI_CRATE: L opens it (0 = none)
	u8    sound;                  // MAT_*: its footsteps and digging sounds
	u8    drop_count;             // how many it drops (default 1)
	char  rare[BLOCK_NAME_LEN];   // a rare extra drop ("" = none)
	float rare_chance;            // 0-1
	char  tool[12];               // pick, axe, shovel or "" (any)
	u8    tool_tier;              // the lowest tool tier that gets a drop (0 = hand is fine)
	char  drop[BLOCK_NAME_LEN];    // what breaking it gives (a block or item name; "" = itself, "none" = nothing)
	int   tex[6];                 // atlas picture per face (FACE_*)
} BlockDef;

extern BlockDef blocks[MAX_BLOCKS];
extern int block_count;           // highest id + 1
bool blocks_init(char* err, size_t errlen);   // reads romfs/blocks.txt; needs render_init's atlas names first
int  block_by_name(const char* name);         // -1 if unknown
// Block ids the code itself needs (looked up by name in blocks_init).
extern u8 B_AIR, B_STONE, B_TURF, B_SOIL, B_RUBBLE, B_ANCHOR, B_WATER, B_LAVA, B_SAND, B_SHINGLE, B_SANDROCK,
          B_LOG, B_LEAVES, B_PINE_LOG, B_PINE_NEEDLES, B_ASH_LOG, B_ASH_LEAVES, B_SNOW_TURF, B_ICE, B_CLAY,
          B_COAL_ORE, B_IRON_ORE, B_GOLD_ORE, B_AZURE_ORE, B_TALL_GRASS, B_EMBERBLOOM, B_DEWCUP, B_THORNSTALK,
          B_DRY_SHRUB, B_CAPMUSHROOM, B_PLANKS, B_TORCH, B_GLASS, B_WORKBENCH, B_KILN, B_KILN_LIT, B_CRATE,
          B_MOSSY_RUBBLE, B_WEATHERED_PLANKS, B_CINDERSTONE, B_TILLED, B_TILLED_WET, B_GRAIN_1, B_GRAIN_RIPE,
          B_STRAW_BED;

// ---- noise.c ---------------------------------------------------------------------------------------
typedef struct { u8 perm[512]; float ox, oy, oz; } Noise;
void  noise_init(Noise* n, u32 seed);
float noise2(const Noise* n, float x, float y);              // about -1..1
float noise3(const Noise* n, float x, float y, float z);
float fbm2(const Noise* n, float x, float y, int octaves);   // fractal sum, about -1..1

// ---- gen.c -----------------------------------------------------------------------------------------
typedef struct Chunk Chunk;
void gen_init(u32 seed);
void gen_chunk(Chunk* c);                  // fills blocks + meta from the seed (worker thread)
int  gen_surface_height(int x, int z);     // the terrain's top before caves (used for spawning)
enum { BIOME_PLAINS, BIOME_FOREST, BIOME_DESERT, BIOME_TUNDRA, BIOME_ASHWOOD };
int  gen_biome(int x, int z);
u32  gen_hash(int a, int b, u32 salt);     // a hash of the world seed and (a, b)

// ---- village.c -------------------------------------------------------------------------------------
void village_gen(Chunk* c);                // worker, at the end of gen_chunk: the parts of nearby villages in c
bool village_clearing(int x, int z);       // worker: no tree here (inside a village)
bool village_find(int x, int z, int* vx, int* vz);   // tests: the nearest village well
void village_describe(int x, int z, char* out, int n);   // tests: its buildings, a line each

// ---- world.c ---------------------------------------------------------------------------------------
enum { CH_FREE, CH_LOADING, CH_GENERATED, CH_LIGHTING, CH_LIT };

typedef struct {
	void* vbo;               // linear memory: the passes' vertices one after another (NULL if empty)
	u16   quads[3];          // quads per pass (PASS_*)
	u32   want;              // bumped when the section changes; a mesh is built for this number
	u32   have;              // the number the uploaded mesh was built for
	bool  queued;            // a worker job for it is waiting or running
	bool  empty;             // the last mesh had nothing in it
	bool  vis_ok;            // conn is known (the section has been meshed at least once)
	u8    conn[6];           // cave culling: conn[a] has bit b if face a can see face b through open blocks (FACE_*)
} Section;

struct Chunk {
	int  cx, cz;
	volatile int state;
	volatile int busy;       // worker jobs reading it (the pool won't reuse it while > 0)
	bool modified;           // changed since loaded: save it when it goes
	u8   blocks[CHUNK_VOL];
	u8   meta[CHUNK_VOL];    // per-block extra (water level, growth...)
	u8   light[CHUNK_VOL];   // sky << 4 | block
	Section sec[SECTIONS];
};

typedef struct {
	char name[32];
	char path[64];           // sdmc:/3ds/crappycrafty/worlds/<name>
	u32  seed;
	s64  time;               // ticks since the world began
	int  radius;             // render distance in chunks
	int  center_cx, center_cz;
	bool has_spawn;
	int  spawn_x, spawn_z;   // where you start and wake again
	bool has_bed;
	int  bed_x, bed_y, bed_z;   // the straw bed last slept in: you wake there instead, while it's still there
} World;
extern World world;

bool   world_init(const char* name, u32 seed_if_new, char* err, size_t errlen);
void   world_shutdown(void);                     // saves everything and waits for the save thread
Chunk* world_chunk(int cx, int cz);              // loaded (generated or better), or NULL
Chunk* world_chunk_lit(int cx, int cz);          // lit, or NULL
u8     world_block(int x, int y, int z);         // air outside the world / unloaded chunks
u8     world_meta(int x, int y, int z);
u8     world_light(int x, int y, int z);         // sky << 4 | block; 15 sky outside the loaded area above ground
void   world_set_block(int x, int y, int z, u8 id, u8 meta);   // main thread: relights and remeshes
void   world_set_block_soft(int x, int y, int z, u8 id, u8 meta);   // the same, but the worker remeshes (floods)
bool   world_ready_at(int x, int z);             // the chunk here and its neighbours are lit (safe to walk)
void   world_update(float px, float pz);         // main thread, every frame: streaming, jobs, results
void   world_mark_dirty(int x0, int y0, int z0, int x1, int y1, int z1);  // remesh sections in this box
void   world_save_all(void);
int    world_stats(int* loaded, int* lit, int* meshed, int* queued);
Chunk* world_pool(int* count);                   // every slot (the renderer walks them)

// ---- light.c ---------------------------------------------------------------------------------------
void light_chunk(Chunk* c);                      // worker: full lighting (needs the 8 neighbours generated)
void light_block_changed(int x, int y, int z, int bx0[3], int bx1[3]);   // main: fixes light; returns the box touched

// ---- mesh.c ----------------------------------------------------------------------------------------
typedef struct {
	s16 pos[4];              // x, y, z in 1/16 block from the section corner; w unused
	s16 uv[2];               // atlas coordinate * 32767
	u8  lt[4];               // sky light, block light (0-15), face shade (0-255), unused
} Vertex;
typedef struct { Vertex* v[3]; int quads[3]; u8 conn[6]; } MeshOut;
void mesh_section(Chunk* c, int sy, MeshOut* out, Vertex* scratch, int scratch_quads);   // per pass, into scratch

// ---- worker.c --------------------------------------------------------------------------------------
enum { JOB_LOAD, JOB_LIGHT, JOB_MESH };
typedef struct {
	int    type;
	Chunk* c;
	int    sy;                // JOB_MESH: section
	u32    version;           // JOB_MESH: the section's want when queued
	Vertex* verts;            // JOB_MESH result: malloc'd, passes one after another
	int    quads[3];
	u8     conn[6];           // JOB_MESH result: the section's face connections (cave culling)
	bool   loaded;            // JOB_LOAD result: came from the save file (else generated)
} Job;
void worker_start(void);
void worker_stop(void);
bool worker_push(const Job* j);   // false when the queue is full
bool worker_pop(Job* j);          // finished jobs (main thread)
int  worker_pending(void);

// ---- save.c ----------------------------------------------------------------------------------------
void save_start(void);
void save_stop(void);                            // finishes every queued write
void save_chunk(const Chunk* c);                 // copies the blocks now; written in the background
bool load_chunk(Chunk* c);                       // worker: from a pending write or the region file
bool save_level(void);                           // level.txt: seed, time, player, inventory, drops, kilns, crates
void tb_printf(char** buf, int* len, int* cap, const char* fmt, ...);   // appends to a growing text buffer
bool load_level(void);
int  save_queue_len(void);

// ---- items.c ---------------------------------------------------------------------------------------
// Item ids: 0-255 are the blocks (an item that places that block), 256 and up come from romfs/items.txt.
// Saved worlds store item *names*, so item ids can change freely (block ids can't: chunks store them).
#define ITEM_FIRST 256
#define MAX_ITEMS  512
enum { TOOL_NONE, TOOL_PICK, TOOL_AXE, TOOL_SHOVEL, TOOL_SWORD, TOOL_HOE };
typedef struct {
	char  name[BLOCK_NAME_LEN];
	char  title[BLOCK_NAME_LEN];
	bool  defined;
	int   tex;                    // atlas picture (a block's side picture)
	u8    max_stack;              // 64, tools 1
	u8    tool;                   // TOOL_*
	u8    tier;                   // harvest tier: 1 wood/gold, 2 stone, 3 iron, 4 azure
	float speed;                  // digging speed with the right tool (hand = 1)
	u16   uses;                   // durability
	u8    damage;                 // hit damage (half hearts)
	u8    heal;                   // health restored when eaten (half hearts)
	u16   returns;                // item left after eating (broth leaves its bowl)
	u16   fuel;                   // kiln ticks it burns for (recipes.txt)
	u16   smelt;                  // what the kiln turns it into (recipes.txt), 0 = nothing
	u8    places;                 // a block L puts down (seeds plant grain_1), 0 = none
} ItemDef;
extern ItemDef items[MAX_ITEMS];
bool items_init(char* err, size_t errlen);       // after blocks_init: blocks become items, then items.txt
int  item_by_name(const char* name);             // -1 if unknown

typedef struct { u16 id; u8 count; u16 used; } Stack;   // used = durability spent; count 0 = empty
static inline bool stack_empty(const Stack* s) { return s->count == 0; }
static inline Stack stack_of(int id, int count) { Stack s = { (u16)id, (u8)count, 0 }; return s; }
void stack_text(const Stack* s, char* out, size_t n);     // "name*count*used" or "-"
bool stack_parse(const char* t, Stack* out);

// ---- inventory.c -----------------------------------------------------------------------------------
#define INV_SLOTS 36             // 0-8 the hotbar, 9-35 the rest
int  inv_add(Stack* inv, int slots, Stack s);    // fills matching stacks, then empty slots; returns what's left over
bool recipes_init(char* err, size_t errlen);     // romfs/recipes.txt: crafting, smelting, fuel
bool craft_match(const Stack* grid, int w, Stack* out);  // grid w x w; out = the result if a recipe fits
void craft_take(Stack* grid, int w);             // uses up one of each item in the grid (after craft_match)

// Kilns and crates: blocks that hold items. Kept in one list for the whole world, saved in level.txt.
enum { BE_KILN = 1, BE_CRATE };
#define KILN_IN 0
#define KILN_FUEL 1
#define KILN_OUT 2
#define CRATE_SLOTS 27
#define COOK_TICKS 200
typedef struct {
	int   x, y, z;
	u8    kind;                  // BE_*, 0 = free
	s16   burn, burn_max, cook;  // kiln: fire left, the fire's full length, cooking progress (ticks)
	Stack slot[CRATE_SLOTS];
} BlockEnt;
BlockEnt* be_at(int x, int y, int z);            // NULL if none
BlockEnt* be_create(int x, int y, int z, int kind);
void      be_remove(int x, int y, int z);        // drops what it holds
void      be_tick(void);                         // kilns burn and cook (20 a second)
int       be_count(void);
BlockEnt* be_get(int i);                         // i < be_count(), may be free (kind 0)
void      be_save(char** buf, int* len, int* cap);   // "kiln = ..." / "crate = ..." lines for level.txt
void      be_load_line(int kind, char* val);
void      be_clear(void);
BlockEnt* be_ensure(int x, int y, int z, int kind);   // be_at, or a new one (a village crate gets its loot now)
bool      loot_init(char* err, size_t errlen);  // romfs/loot.txt
int       loot_table(const char* name);         // 1-15, 0 = no such table (crate meta: face | table << 3)

// ---- entity.c --------------------------------------------------------------------------------------
// Dropped items: they fall, settle, bob, and the player picks them up by walking over them.
void ents_spawn(double x, double y, double z, Stack s, double vx, double vy, double vz, int pickup_delay);
void ents_drop_block(int x, int y, int z, Stack s);   // out of a broken block, with a little hop
void ents_throw(Stack s);                        // from the player, forward
void ents_tick(void);
void ents_draw(float partial);                   // render.c, in its eye loop (model-view set per item)
void ents_save(char** buf, int* len, int* cap);  // "drop = ..." lines for level.txt
void ents_load_line(char* val);
void ents_clear(void);

// ---- player.c --------------------------------------------------------------------------------------
#define MAX_HEALTH 20            // half hearts
#define MAX_AIR    300           // ticks of breath
typedef struct {
	double x, y, z;          // feet, middle of the box
	double px, py, pz;       // last tick's position (drawing interpolates)
	double vx, vy, vz;       // blocks per tick
	float  yaw, pitch;       // radians; yaw 0 looks toward -z (north), pitch up is positive
	bool   on_ground, in_water, in_lava, sneaking, head_in_water;
	int    hotbar_sel;
	Stack  inv[INV_SLOTS];   // 0-8 the hotbar
	int    health;           // half hearts, 0-20
	int    air;              // ticks of breath left
	int    fire;             // ticks still burning
	int    hurt;             // ticks of the red flash / no-more-damage pause after a hit
	float  fall;             // blocks fallen since last on the ground
	bool   dead;
	float  sleep;            // seconds into a night's sleep (0 = awake): the screen fades out, morning comes, fades in
	bool   has_death;        // where you last died (a mark on the map)
	int    death_x, death_z;
	const char* death;       // what killed you (the death screen's line)
	bool   need_settle;      // put on the ground once the chunk is ready (new world, respawn)
	bool   has_target;
	int    tx, ty, tz, tface; // the block looked at and which face
	float  break_progress;   // 0-1 of the way to breaking it (drawn as the block darkening)
	bool   spawned;
} Player;
extern Player player;
void player_init(void);
void player_spawn(void);                         // finds ground at the spawn point (needs it loaded)
void player_input(float dt);                     // looking (every frame)
void player_tick(void);                          // movement (20 a second)
void player_actions(float dt);                   // reaching, breaking, placing (every frame)
void player_eye(float partial, float out[3]);
void player_damage(int amount, const char* cause);
void player_respawn(void);
Stack* player_held(void);                        // the selected hotbar slot

// ---- render.c --------------------------------------------------------------------------------------
bool render_init(char* err, size_t errlen);
void render_exit(void);
int  render_texture(const char* name);           // atlas picture index, -1 if missing
void render_texture_uv(int tex, float* u0, float* v0, float* u1, float* v1);   // u0,v0 = top left
void render_frame(float partial, float iod);     // the world on the top screen (both eyes when iod > 0)
void render_upload(Section* s, const Job* j);    // main thread, after FrameBegin: replaces the section's mesh
void render_free_section(Section* s);
bool render_block_image(int tex, C2D_Image* out);
bool render_texture_average(int tex, u8 rgb[3]);  // average colour of a picture's opaque pixels (the map's colours)
extern int render_drawn_sections;          // sections drawn last frame (after cave culling)
// Items in the world (entity.c): a quad from the dynamic buffer; corners in 1/256 block, model-view set by the caller.
void render_item_quad(const float c[4][3], int tex, u8 light, u8 shade);
void render_set_model(float x, float y, float z);    // model-view at this world point, 1/256-block units
void render_item_flush(void);                        // draws the quads queued since the last flush
extern float render_cam_yaw;                         // for items that face the camera
extern C3D_RenderTarget* top_left;
extern C3D_RenderTarget* top_right;
extern C3D_RenderTarget* bottom;
extern C2D_SpriteSheet ui_sheet;
float sky_daylight(void);                        // 0 (night) .. 1 (noon)
u32   sky_colour(void);                          // 0xRRGGBB

// ---- hud.c -----------------------------------------------------------------------------------------
void hud_init(void);
void hud_exit(void);
void hud_prepare_2d(void);                       // after 3D drawing: citro2d plus the state it doesn't set
void hud_draw_top(C3D_RenderTarget* t, float eye_offset);
void hud_draw_bottom(float cpu_ms, float gpu_ms);
void hud_message(const char* fmt, ...);          // a line on the bottom screen for a few seconds
void hud_draw_stack(const Stack* s, float x, float y, float size);   // icon, count, wear bar (citro2d)
void hud_draw_status(void);                      // the bottom screen's status page (when no window is open)
void hud_pickup(int id, int count);              // "+3 Coal" for a moment
void hud_text(float x, float y, float size, u32 colour, int flags, const char* fmt, ...);
bool hud_wake_touched(int x, int y);             // the death panel's Wake up button
void hud_bottom_tap(int x, int y);               // a tap on the bottom screen with no window open (map buttons)
bool hud_bottom_button_at(int x, int y);         // a button is there (touch-look leaves such touches alone)

// ---- map.c: the bottom screen's map -------------------------------------------------------------------
void map_init(void);                             // after render_init and blocks_init
void map_reset(void);                            // forget everything mapped (another world)
void map_exit(void);
void map_update(void);                           // main thread, after C3D_FrameBegin: fills in tiles
void map_block_changed(int x, int z);            // world_set_block: redo that column
void map_draw(void);
int  map_button_at(int x, int y);                // 0 zoom out, 1 zoom in, 2 info, -1 none
void map_zoom(int step);

// ---- ui.c: windows on the bottom screen (touch) -------------------------------------------------------
enum { UI_NONE, UI_INVENTORY, UI_BENCH, UI_KILN, UI_CRATE };
void ui_open(int mode, int x, int y, int z);     // x, y, z: the block it belongs to (bench, kiln, crate)
void ui_close(void);
int  ui_mode(void);                              // UI_NONE when closed (the touch screen then looks around)
void ui_update(void);                            // SELECT, touches; every frame
void ui_draw(void);                              // the bottom screen while open

// ---- audio.c: ambient loops, music, eerie sounds, footsteps and effects (romfs/audio/*.ogg) ------------------
enum { MAT_NONE, MAT_GRASS, MAT_STONE, MAT_WOOD, MAT_GRAVEL, MAT_SAND, MAT_SNOW, MAT_GLASS, MAT_COUNT };
enum { SND_STEP, SND_LAND, SND_DIG, SND_BREAK, SND_PLACE };
enum { FX_SPLASH, FX_HURT, FX_EAT, FX_POP, FX_FIZZ, FX_SLEEP, FX_COUNT };
void audio_init(void);                           // after blocks_init and hud_init; silent without DSP firmware
bool audio_on(void);
void audio_update(float dt, bool active);        // every frame; active = in a world (the loops follow the player)
void audio_block(u8 block, int what, float x, float y, float z);   // SND_*: the block's material sound there
void audio_fx(int fx, float vol, float pitch);
void audio_fx_at(int fx, float vol, float x, float y, float z);
void audio_exit(void);
void audio_status(char* out, int n);             // what is playing (tests)
void audio_test(const char* what);               // "music" / "eerie": start one now (tests)

// ---- farm.c: tilling, crops, random growth -------------------------------------------------------------------------
void farm_tick(void);                            // 20 a second: random ticks in the loaded chunks
bool farm_till(int x, int y, int z);             // a hoe on (x, y, z): true if it became tilled soil
bool farm_wet(int x, int y, int z);              // water within 4 blocks of tilled soil at (x, y, z)

// ---- fluid.c: flowing water and lava (meta = level 0-7, | 8 falling) --------------------------------------------
void fluid_changed(int x, int y, int z);         // world_set_block: wake the liquids at and around (x, y, z)
void fluid_schedule(int x, int y, int z);
void fluid_tick(void);                           // 20 a second
void fluid_clear(void);
int  fluid_pending(void);
static inline int liquid_height(u8 meta)         // in 1/16 block, of a liquid block with nothing of it above
{
	if (meta & 8) return 16;
	return 16 * (8 - (meta & 7)) / 9;            // source 14, level 7 1
}

// ---- input.c: buttons, touch and sticks, or a test script (sdmc:/3ds/crappycrafty/autotest.txt) ---------------
void in_init(void);                              // starts the script if there is one
void in_scan(void);                              // once a frame, in place of hidScanInput
u32  in_held(void);
u32  in_down(void);
void in_touch(touchPosition* t);
void in_circle(circlePosition* c);
void in_cstick(circlePosition* c);
bool in_autotest(void);
bool in_script_over(void);                       // a test script has finished: quit
bool in_title_test(void);                        // the script starts with "title": show the title screen

// ---- title.c: the title screen and world list ---------------------------------------------------------------
bool title_run(char* world, int len, u32* seed); // the world to play (seed: for a new one, else 0); false = quit
extern bool test_god, test_freeze;               // test script: no damage / the player hangs still
void in_frame_start(void);                       // after C3D_FrameBegin: a screenshot the script asked for
void in_exit(void);

// ---- settings.c ------------------------------------------------------------------------------------
typedef struct {
	int   radius;            // render distance (chunks)
	float look_speed;        // radians a second at full turn (buttons)
	float touch_speed;       // radians per touch-screen pixel
	bool  invert_y;
	bool  auto_jump;
	int   frame_rate;        // 30 or 60
	float fov;               // vertical, degrees
	char  world[32];         // the world to open
	float music_volume, ambient_volume, sound_volume;   // 0-1
	float music_first;                       // minutes: the first song comes within this after starting
	float music_gap_min, music_gap_max;      // minutes of quiet between songs (random in between)
} Settings;
extern Settings settings;
void settings_load(void);
