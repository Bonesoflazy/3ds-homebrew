// I Just Hit My Head - first-person dream wandering.
//
//   main.c    start-up, main loop, linking between dreams (fade out, load, fade in), ending days, exit
//   day.c     days, the mood chart (and its save file), game.txt and wake.txt
//   text.c    helpers for reading the commented text files
//   dream.c   loads a dream from romfs:/dreams/<name>.txt (settings, tile kinds, objects, links, grid)
//   render.c  world art atlas, the dream's 3D mesh, standing objects, the vertex shader, both eyes of the top screen
//   player.c  walking, turning, stepping up and falling, collision, touching things
//   heart.c   the heart monitor: a heart rate driven by the dream's mood, your pace and frights, and its trace
//   hud.c     bottom screen (heart monitor, mood chart or minimap, dream name, warnings, controls), wake-up screens
#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdbool.h>
#include <stddef.h>

#define TOP_W    400
#define TOP_H    240
#define BOTTOM_W 320
#define BOTTOM_H 240

// ---- dream.c ----------------------------------------------------------------------------------
#define MAP_MAX_W     64
#define MAP_MAX_H     64
#define MAX_TILES     64
#define NO_TILE       0xFF
#define MAX_WARNINGS  8
#define WARN_LEN      72
#define MAX_LINKS     8
#define NAME_LEN      24      // dream file names (without .txt)
#define MAX_OBJECTS   256
#define MAX_SPAWNS    32
#define MAX_DREAMS    64
#define PIXELS_PER_TILE 32.0f // object pictures: 32 pixels = one tile
#define MOOD_MAX      10.0f

typedef struct {
	char  ch;           // the character used in the grid
	float height;       // top surface of this column (0 = ground level; negative = sunken)
	int   top;          // texture index for the top surface
	int   side;         // texture index for the sides
	bool  has_ceiling;
	float ceiling;      // height of the ceiling's underside
	int   ceil_tex;
	int   object;       // picture standing in the middle of the tile, -1 = none
	float obj_size;     // multiplies the picture's natural size
	bool  ghost;        // the object can be walked through
	char  links[MAX_LINKS][NAME_LEN];   // touching this tile sends you to one of these ("any" = any dream)
	int   num_links;
} TileDef;

typedef struct {
	float x, z, y;      // bottom centre
	float w, h;         // in tiles
	float r;            // collision radius
	int   tex;
	u8    tile;         // the tile kind it came from (for links and ghost)
} Object;

typedef struct {
	char    file[NAME_LEN];   // e.g. "garden" for romfs:/dreams/garden.txt
	char    name[48];
	u32     sky;        // 0xRRGGBB: background and fog colour
	u32     light;      // 0xRRGGBB: multiplies every surface (FFFFFF = unchanged)
	float   fog_start, fog_end;   // in tiles from the eye
	int     w, h;
	u8      cells[MAP_MAX_H][MAP_MAX_W];   // index into tiles[], NO_TILE = empty (bottomless, can't walk)
	TileDef tiles[MAX_TILES];
	int     num_tiles;
	Object  objects[MAX_OBJECTS];
	int     num_objects;
	u8      spawns[MAX_SPAWNS][2];         // x, z of every spawn cell (you arrive on a random one)
	int     num_spawns;
	float   spawn_yaw;
	float   mood_calm;     // -10 (uneasy) .. 10 (calm)
	float   mood_bright;   // -10 (dark) .. 10 (bright)
	bool    fall_edges;    // empty cells can be walked into, and you fall (which wakes you up)
	float   bottom;     // where the sides of columns next to empty cells stop
	float   min_h, max_h;
	char    warnings[MAX_WARNINGS][WARN_LEN];
	int     num_warnings;
	int     more_warnings;   // count of warnings that didn't fit
} Dream;

// Loads romfs:/dreams/<file>.txt. Problems in the file become warnings (shown on the bottom screen); it only
// fails (returns false, message in err) when the file can't be read or has no map.
bool dream_load(Dream* d, const char* file, char* err, size_t errlen);
// The tile at grid cell (cx, cz), or NULL for empty cells and anything outside the map.
const TileDef* dream_tile(const Dream* d, int cx, int cz);
void dream_warn(Dream* d, const char* fmt, ...);
// Fills names with every romfs:/dreams/*.txt (without .txt); returns how many.
int  dream_list(char names[][NAME_LEN], int max);

// ---- render.c ---------------------------------------------------------------------------------
bool render_init(char* err, size_t errlen);   // shader, top-screen targets, art atlas
int  render_find_texture(const char* name);   // -1 if there's no such PNG in gfx/textures/ or gfx/objects/
void render_texture_size(int tex, int* w, int* h);   // in pixels
bool render_build(const Dream* d);            // (re)build the dream's mesh; false if out of memory
struct Player;
// Both eyes of the top screen. fade (0..1) mixes everything toward fade_rgb (0xRRGGBB) for dream changes.
void render_world(const Dream* d, const struct Player* p, float fade, u32 fade_rgb);
C3D_RenderTarget* render_top_target(int eye);   // 0 = left, 1 = right (for 2D drawing on the top screen)
void render_exit(void);

// ---- player.c ---------------------------------------------------------------------------------
#define EYE_HEIGHT 0.7f

typedef struct Player {
	float x, z;       // position in tiles (cell i spans i..i+1)
	float y;          // feet height
	float vy;         // vertical speed while falling
	float cam_y;      // smoothed feet height for the camera (steps up gently)
	float yaw;        // radians; 0 = north (-z), increasing turns right (east)
	float bob;        // walk cycle for the head bob
	float bob_amt;    // 0..1, fades in while moving
	float effort;     // how hard you're moving: 0 still, 1 walking, 2 running
} Player;

void player_spawn(Player* p, const Dream* d);   // on a random spawn cell
// Moves the player. Returns the tile kind of something with links that was touched this frame (a wall bumped,
// an object touched, a floor stepped on), or -1.
int  player_update(Player* p, const Dream* d, u32 held, circlePosition pad, float dt);

// ---- text.c -----------------------------------------------------------------------------------
char* text_read(const char* path);        // whole file, NUL-terminated (free() it); NULL if missing
char* text_body(char* buf);               // skips a UTF-8 BOM
char* text_next_line(char** cursor);      // cuts the next line (trailing spaces and \r removed); NULL at the end
char* text_skip_ws(char* s);
void  text_trim_end(char* s);
void  text_strip_comment(char* s);        // a '#' at the start or after a space starts a comment
bool  text_float(const char* s, float* out);
bool  text_hex(const char* s, u32* out);  // RRGGBB
bool  text_two_floats(char* val, float* a, float* b);
// Reads a commented "key = value" file, calling fn for each setting. False if the file is missing.
bool  text_settings(const char* path, void (*fn)(const char* key, char* val));

// ---- day.c ------------------------------------------------------------------------------------
// A day is one night of dreaming. It ends after day_minutes (romfs/game.txt) or when you fall out of a dream.
// Each day's point on the mood chart is the time-weighted average of the moods of the dreams you were in.
#define MAX_DAYS 365   // days kept on the chart (older ones drop off)

typedef struct { float calm, bright; } MoodPoint;

void        day_init(void);                // game.txt, wake.txt, every dream's mood, and the saved chart
void        day_begin(void);               // start tracking a new day
const char* day_start_dream(void);         // where tonight's dreaming starts (day 1: first_dream; later: by mood)
float       day_length(void);              // seconds
void        day_track(const Dream* d, float dt);
MoodPoint   day_live_point(void);          // today so far
int         day_number(void);              // today (1 = the first day)
void        day_finish(bool fell);         // records today's point, saves in the background, picks a wake line
const char* day_wake_line(void);
int         day_history(const MoodPoint** pts);   // recorded days, oldest first
bool        day_save_failed(void);
void        day_shutdown(void);            // waits for a save in progress

// ---- heart.c ----------------------------------------------------------------------------------
#define HEART_TRACE_W 132   // trace width in pixels (the monitor in hud.c is this wide plus its border)
void  heart_init(void);    // reads the heart_* numbers from game.txt
void  heart_reset(void);   // a calm heart and a flat trace, at the start of a night
void  heart_jolt(void);    // a fright: falling into another dream
void  heart_update(const Dream* d, const Player* p, float dt);
int   heart_bpm(void);     // the number to show
float heart_pulse(void);   // 1 right at a beat, fading to 0
const float* heart_trace(int* head);   // HEART_TRACE_W heights (1 = the spike's top); head = the column written next

// ---- hud.c ------------------------------------------------------------------------------------
typedef enum { HUD_CHART, HUD_MAP } HudMode;
void hud_init(void);
void hud_draw(C3D_RenderTarget* bottom, const Dream* d, const Player* p, HudMode mode);
// The wake-up screens: "Day N" and the wake line on top (both eyes), the full chart on the bottom.
void hud_draw_wake(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom, float t);
void hud_exit(void);
