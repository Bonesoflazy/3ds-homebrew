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
//   ui.c      the look of the HUD from romfs/ui.txt: gradient, waving panels, drifting text, the eye, the halo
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
#define MAX_FRAMES    8       // frames / object_frames: other pictures shown in turn
#define MAX_CAPTIONS  16      // caption lines per dream
#define CAPTION_LEN   48
#define MAX_CAPTION_SPOTS 32  // cells showing a caption
#define MAX_FX_CELLS  128     // cells with wall effects (wall_bob ... wall_fade); the rest stay still
#define MAX_GLOW      15      // light levels, as in Minecraft: a glow N tile lights N, one less on each tile further
#define SOUND_NAME_LEN 32     // a sound's file name in romfs/audio/<folder>/ without .wav
#define STEPS_LEN     96      // a tile's "steps a,b,c" list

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
	// Dreamcore (phase 4b). The top picture (and the sides, if they use the same picture) can be animated by frames
	// or slide (scroll); the object can be animated and can bob, hover, pulse, or vanish when you come close.
	int   frames[MAX_FRAMES];       // the top picture's other frames, shown in turn after it
	int   num_frames;
	int   obj_frames[MAX_FRAMES];   // the object's other frames
	int   num_obj_frames;
	float fps;                      // frames per second for both (default 4)
	bool  has_scroll;
	float scroll[2];                // tiles per second: right (east on floors), down (south on floors)
	float bob;                      // the object floats up and down by this much
	float hover;                    // the object floats this high above the floor
	float pulse;                    // the object grows and shrinks by this fraction
	float shy;                      // the object vanishes when you come this close (and can be walked through)
	float caption_range;            // its caption shows only within this many tiles (0 = as far as the fog allows)
	// The tile itself (its top, sides and roof) can do the same (the user's request, 2026-12-06), only for looks:
	// you still stand on it and bump into it where it really is.
	float wall_bob;                 // floats up and down by this much (3 s)
	float wall_hover;               // drawn this much higher
	float wall_pulse;               // grows and shrinks by this fraction around the middle of its top (2.2 s)
	float wall_shy;                 // fades away (see-through) when you come this close
	float wall_fade;                // fades in and out, down to 1 - this (1 = gone at the low point)...
	float wall_fade_period;         // ...over this many seconds
	int   glow;                     // a light (Minecraft-style, the user's request 2026-12-06): level 1..15, 0 = none
	char  steps[STEPS_LEN];         // footsteps: sounds in romfs/audio/steps/ ("a,b,c", one picked per step), "none",
	                                // or "" = by the floor's picture (romfs/audio/steps.txt)
} TileDef;
// Does the tile kind itself move or fade (so each of its cells is drawn on its own)?
static inline bool tile_has_fx(const TileDef* t)
{
	return t->wall_bob != 0.0f || t->wall_hover != 0.0f || t->wall_pulse > 0.0f || t->wall_shy > 0.0f || t->wall_fade > 0.0f;
}

typedef struct { char ch; char text[CAPTION_LEN]; } Caption;          // caption <ch> words...
typedef struct { float x, y, z, range; u8 caption; } CaptionSpot;    // where one floats (range 0 = no limit)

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
	u32     sky;        // 0xRRGGBB: background and fog colour (with sky_top: the horizon's colour)
	u32     sky_top;    // 0xRRGGBB: the sky's colour straight up (a gradient from sky), if has_sky_top
	bool    has_sky_top;
	u32     light;      // 0xRRGGBB: multiplies every surface (FFFFFF = unchanged)
	int     sky_pic;    // sky_picture: a picture around the horizon (-1 = none), repeated sky_repeat times around
	int     sky_repeat;
	float   breathe;        // breathe: how much the fog and light swell and fade (0 = still)
	float   breathe_period; // seconds per breath
	float   darkness;       // how dark it is away from glowing tiles (0 = no lamp lighting, 1 = black)
	u32     lamp_colour;    // 0xRRGGBB: the colour of lamp light (FFFFFF = white)
	char    music[SOUND_NAME_LEN];     // a song in romfs/audio/music/ ("" = none), looped...
	float   music_vol;                 // ...at this volume (0..1)
	char    ambient[SOUND_NAME_LEN];   // a background loop in romfs/audio/ambient/ ("" = none)
	float   ambient_vol;
	Caption captions[MAX_CAPTIONS];
	int     num_captions;
	CaptionSpot spots[MAX_CAPTION_SPOTS];
	int     num_spots;
	float   fog_start, fog_end;   // in tiles from the eye
	int     w, h;
	u8      cells[MAP_MAX_H][MAP_MAX_W];   // index into tiles[], NO_TILE = empty (bottomless, can't walk)
	TileDef tiles[MAX_TILES];
	int     num_tiles;
	Object  objects[MAX_OBJECTS];
	int     num_objects;
	u8      spawns[MAX_SPAWNS][2];         // x, z of every spawn cell (you arrive on a random one through a link)
	int     num_spawns;
	u8      starts[MAX_SPAWNS][2];         // x, z of every start cell (the night begins on one, if this is its first dream)
	int     num_starts;                    // 0 = the night begins on a spawn cell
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
// Takes a small photograph of the current view (no fade) for the wake screen; render_photo_image gets it (false if none).
void render_photo(const Dream* d, const struct Player* p);
bool render_photo_image(C2D_Image* out);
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

void player_spawn(Player* p, const Dream* d, bool night_start);   // on a random spawn (or, starting a night, start) cell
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
const char* day_start_dream(bool opening); // where tonight's dreaming starts (opening the game or day 1: first_dream;
                                           // later nights: by mood)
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
// The trace's second line, the bottom of a shape it draws after a fright (NAN where there is none), and marks:
// HEART_MARK_* where the shape's centre dot goes.
enum { HEART_MARK_NONE, HEART_MARK_PUPIL, HEART_MARK_BLOOM };
const float* heart_trace_lower(const u8** marks);

// ---- audio.c ----------------------------------------------------------------------------------
// Music, ambient loops, footsteps and the heart monitor. Without the DSP (no sdmc:/3ds/dspfirm.cdc) the game just runs silently.
void audio_init(void);                       // after render_init (footsteps go by picture names)
bool audio_on(void);                         // false: no DSP firmware (or no memory), so no sound at all
bool audio_sound_exists(const char* folder, const char* name);   // romfs:/audio/<folder>/<name>.ogg or .wav
// The dream whose music and ambient should play (NULL = silence). A different song fades out, then the new one fades
// in; the same song in the next dream keeps playing.
void audio_dream(const Dream* d);
// Every frame: volume fades, and footsteps while walking on the ground in d.
void audio_update(const Dream* d, const struct Player* p, float dt);
// The heart monitor (heart.c): a beep at each beat, a hum while the trace draws a flower or an eye. volume_heart.
enum { CUE_BEEP, CUE_HUM_FLOWER, CUE_HUM_EYE };
void audio_cue(int cue);
void audio_exit(void);

// ---- ui.c -------------------------------------------------------------------------------------
// The look of the bottom screen and the wake screen, from romfs/ui.txt (colours RRGGBB, words, switches).
#define UI_WORD_LEN 24
#define UI_WORDS    8     // alternative words per chart label
typedef struct {
	u32   bg_top, bg_bottom, panel, edge, text, dim, heart, trace, halo, iris, paper;
	char  bpm[UI_WORD_LEN], controls[96], wake_title[48], wake_keys[64];
	float wave;     // how far panel edges wave, in pixels
	float drift;    // about every so many seconds the title drifts apart (0 = never)
	bool  eye, halo_on, glyphs, photo;
	// Falling asleep at the end of a night:
	u32   lid, drain_col;            // the eyelids and the darkness (black or very dark grey), the grey the dream drains to
	float dim_secs;                  // the screen's edges start darkening (and the colour draining) this long before the end
	float lid_secs;                  // the lids start closing this long before the end
	float shake_secs, shake;         // the world shakes for this long before they shut, this hard at the end (0..2)
	bool  lids, drain, blur, timer_numbers;
} UiLook;
extern UiLook ui;

// The end of a night, worked out every frame of a night by ui_sleep_update (main.c); read by hud.c and render.c.
typedef struct {
	float night;     // 0..1 of the night gone
	float left;      // seconds left
	float eye;       // how open the corner eye is (it droops over the night)
	float lids;      // the top screen's eyelids: 0 open .. 1 shut (their slow blinks included)
	float vignette;  // 0..1: the top screen's edges darkening
	float drain;     // 0..1 of the colour gone
	float blur;      // 0..1: the world blurring while the lids close
	float shake;     // how hard the world shakes (0 = still)
	bool  closing;   // in the last lid_seconds
} UiSleep;
extern UiSleep ui_sleep;
void ui_sleep_update(float elapsed, float total);
void ui_lids(float w, float h, float closure);   // eyelids over a w x h screen
void ui_vignette(float w, float h, float amount);             // the edges of a w x h screen darkening
void ui_init(void);
void ui_new_night(void);              // picks tonight's words for the chart's labels
const char* ui_label(int axis);       // 0 calm, 1 uneasy, 2 bright, 3 dark
u32  ui_col(u32 rgb, float alpha);    // RRGGBB + alpha as a citro2d colour
u32  ui_mix(u32 a, u32 b, float t);   // RRGGBB
void ui_background(float w, float h, float t);
void ui_panel(float x, float y, float w, float h, float t, float seed);
void ui_drift_text(C2D_TextBuf buf, const char* s, float cx, float y, float size, u32 col, float amount, float t);
void ui_eye(float x, float y, float r, float yaw, float t);
void ui_halo(float x, float y, float r, float t);

// ---- hud.c ------------------------------------------------------------------------------------
typedef enum { HUD_CHART, HUD_MAP } HudMode;
void hud_init(void);
void hud_prepare_2d(void);   // set the GPU up for citro2d after 3D drawing (blending, alpha test, text buffer)
void hud_draw(C3D_RenderTarget* bottom, const Dream* d, const Player* p, HudMode mode);
void hud_draw_lids(void);    // the closing eyelids over the top screen (after render_world)
// The wake-up screens: "Day N" and the wake line on top (both eyes), the full chart on the bottom.
void hud_draw_wake(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom, float t);
void hud_exit(void);
