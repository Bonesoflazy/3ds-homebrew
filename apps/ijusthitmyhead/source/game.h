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
//   chat.c    chat boxes: words on a box at the bottom of the top screen when you talk to something (A)
//   input.c   buttons and Circle Pad, or a test script (Claude's quiet emulator tests), and screenshots
//   loading.c the loading picture between dreams (gfx/loading.png, a sprite sheet)
//   audio.c   music, ambient loops, footsteps, the heart monitor's sounds
//   model.c   box models from romfs/models/<name>.txt (made in the Dream Maker's model maker)
//   things.c  things placed in a dream (a picture or a model), and how they move: pace, wander, follow, flee, fly, circle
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
#define MAX_IGNORES   16     // "ignore <warning>" lines in a dream file
#define IGNORE_LEN    192
#define MAX_LINKS     8
#define NAME_LEN      24      // dream file names (without .txt)
#define MAX_OBJECTS   (MAP_MAX_W * MAP_MAX_H)   // one per cell, so never reached (1024 until the Orchard grew past it, 256 before that)
#define MAX_SPAWNS    32
#define MAX_DREAMS    64
#define PIXELS_PER_TILE 32.0f // object pictures: 32 pixels = one tile
#define MOOD_MAX      10.0f
#define MAX_FRAMES    16      // frames / object_frames: other pictures shown in turn (also a sprite sheet's most frames)
#define MAX_CAPTIONS  16      // caption lines per dream
#define CAPTION_LEN   48
#define MAX_CAPTION_SPOTS 32  // cells showing a caption
#define MAX_CHATS     16      // chat lines per dream (one per tile kind)
#define CHAT_LEN      400     // one chat line: all its pages, "|" between them
#define CHAT_NAME_LEN 24      // chat_name (the name on the box's tab)
#define MAX_CHAT_SPOTS 32     // cells you can talk to
#define MAX_FX_CELLS  128     // cells with wall effects (wall_bob ... wall_fade); the rest stay still
#define MAX_GLOW      15      // light levels, as in Minecraft: a glow N tile lights N, one less on each tile further
#define SOUND_NAME_LEN 32     // a sound's file name in romfs/audio/<folder>/ without .wav
#define STEPS_LEN     96      // a tile's "steps a,b,c" list
#define MAX_THING_DEFS 32     // "thing" lines per dream
#define MAX_THINGS    64      // "place" lines per dream (copies of things)
#define MAX_MODELS    16      // different models in one dream
#define MAX_BOXES     64      // boxes in one model
#define VIDEO_NAME_LEN 24     // a clip's file name in romfs/video/ without .ijv
#define MAX_DREAM_VIDEOS 4    // different clips shown on tiles and things in one dream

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
	int   side_frames[MAX_FRAMES];  // the side picture's other frames (a sprite sheet as the side, not the top)
	int   num_side_frames;
	float fps;                      // frames per second for both (default 4)
	bool  has_scroll;
	u8    scroll_sheet;   // a sliding sprite sheet (2026-12-09): its frames after the first (0 = not a sheet)
	bool  random_frames;  // random_frames: its pictures change in a random order, not in turn (2026-12-09)
	bool  walk_through;   // walk_through: looks as it is, but you (and things) pass through it (2026-12-09)
	float scroll[2];                // tiles per second: right (east on floors), down (south on floors)
	float bob;                      // the object floats up and down by this much
	float hover;                    // the object floats this high above the floor
	float pulse;                    // the object grows and shrinks by this fraction
	float shy;                      // the object vanishes when you come this close (and can be walked through)
	float caption_range;            // its caption shows only within this many tiles (0 = as far as the fog allows)
	// A chat box (the user's request, 2026-12-07; the "chat" line holds the words): A talks within chat_range.
	float chat_range;               // tiles from the cell's centre (0 = the default, CHAT_RANGE)
	bool  chat_auto;                // it opens by itself the first time you come that close (once per visit)
	char  chat_name[CHAT_NAME_LEN]; // shown on the box's tab ("" = none); underscores become spaces
	// The tile itself (its top, sides and roof) can do the same (the user's request, 2026-12-06), only for looks:
	// you still stand on it and bump into it where it really is.
	float wall_bob;                 // floats up and down by this much (3 s)
	float wall_hover;               // drawn this much higher
	float wall_pulse;               // grows and shrinks by this fraction around the middle of its top (2.2 s)
	float wall_shy;                 // fades away (see-through) when you come this close
	float wall_fade;                // fades in and out, down to 1 - this (1 = gone at the low point)...
	float wall_fade_period;         // ...over this many seconds
	int   video;                    // a clip shown as the object (index into Dream.videos), -1 = none (2026-12-09)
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
typedef struct { char ch; char text[CHAT_LEN]; } Chat;                // chat <ch> page | page | ...
typedef struct { float x, z; u8 chat, tile; } ChatSpot;              // a cell you can talk to
#define CHAT_RANGE 1.5f   // how close you must be to talk, without chat_range

typedef struct {
	float x, z, y;      // bottom centre
	float w, h;         // in tiles
	float r;            // collision radius
	int   tex;
	u8    tile;         // the tile kind it came from (for links and ghost)
} Object;

// A box model (model.c; the user's request, 2026-12-08: "very basic (ps1 kinda quality) 3d models", made in the Dream
// Maker). Units are tiles; x east, y up, z south; (0, 0, 0) is the point it stands on.
enum { FACE_TOP, FACE_BOTTOM, FACE_NORTH, FACE_SOUTH, FACE_EAST, FACE_WEST, FACE_COUNT };
typedef struct {
	float from[3], size[3];   // the box before turning: its north-west-bottom corner and its size (tiles; the file has 16ths)
	float rot[3];             // degrees about x, then y, then z...
	float pivot[3];           // ...around this point
	u32   tint;               // 0xRRGGBB, multiplies its colours
	int   tex[FACE_COUNT];    // a picture per face (-1 = not drawn)
} Box;
typedef struct {
	char  name[NAME_LEN];
	Box   boxes[MAX_BOXES];
	int   num_boxes;
	float radius;             // how far it reaches from its centre line, flat (for bumping into it)
	float height;             // its top
	float foot[4];            // its outline seen from above: x0, x1, z0, z1 (tiles; you bump into this rectangle)
} Model;

// A thing (things.c; the user's request, 2026-12-08: things placed anywhere "on top of things", each a defined item
// with copies, "to prepare for later adding 3d objects"): "thing" lines define them, "place" lines put copies down.
enum { MOVE_STILL, MOVE_PACE, MOVE_WANDER, MOVE_FOLLOW, MOVE_FLEE, MOVE_FLY, MOVE_CIRCLE };
typedef struct {
	char  name[NAME_LEN];
	int   pic;                // a picture standing up and facing you (like an object), or...
	int   model;              // ...a model (index into Dream.models); -1 = neither
	int   video;              // ...or a clip playing on it, like a picture (index into Dream.videos); -1 = none
	float size;               // multiplies its natural size
	bool  ghost;              // you walk through it
	bool  face;               // it turns toward where it goes (a picture flips left / right)
	bool  random_frames;      // a sheet's frames in a random order
	char  links[MAX_LINKS][NAME_LEN];
	int   num_links;
	int   move;               // MOVE_*
	float mx, mz;             // pace: how far east / south it walks before turning back; fly: its heading
	float range;              // wander / follow / flee / circle: how far (tiles)
	float speed;              // tiles a second
	float hover, bob, pulse, shy;   // like an object's
	float spin;               // degrees a second it turns by itself
	float fps;                // a sprite sheet's frames a second
	int   frames[MAX_FRAMES]; // a sprite sheet's frames after its first
	int   num_frames;
} ThingDef;
typedef struct {
	u8    def;
	float home_x, home_z;     // where it was placed
	float turn;               // its own facing there (radians, 0 = north), from the place line
	float x, z, y;            // now (y: the floor under it)
	float yaw;                // which way it faces now (radians, 0 = north)
	float vx, vz;             // how it moved last frame (tiles a second)
	float tx, tz, wait;       // wander: where it's heading, and how long it still stands
	float angle;              // circle: where on the circle
	int   dir;                // pace: 1 = out, -1 = back
	float w, h, r;            // its size (tiles) and how close it lets you come (a picture; a walker's own reach)
	bool  boxed;              // a model: you bump into its outline (foot, at its size, turned with it), not a circle
	float foot[4];            // x0, x1, z0, z1 around its middle, before its turn and pulse
	float lift, scale;        // now: hover + bob, and pulse x shy (things_update; render.c and player.c use them)
} Thing;

// A colour grade (grade.c, the user's request 2026-12-09): out = m (r, g, b, 1), colours 0..1. on = not the identity.
typedef struct {
	float m[3][4];
	bool  on;
} Grade;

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
	// Its colours (2026-12-09): contrast (1 = as painted), saturation (1 = as painted, 0 = grey), hue (degrees the
	// colours turn), invert (0..1 toward a negative). They make `grade`, which dream_load applies to sky, sky_top,
	// light and lamp_colour (the last two only hue and saturation: they multiply) and render_build to the pictures.
	float   contrast, saturation, hue, invert;
	Grade   grade;
	char    music[SOUND_NAME_LEN];     // a song in romfs/audio/music/ ("" = none), looped...
	float   music_vol;                 // ...at this volume (0..1)
	char    ambient[SOUND_NAME_LEN];   // a background loop in romfs/audio/ambient/ ("" = none)
	float   ambient_vol;
	Caption captions[MAX_CAPTIONS];
	int     num_captions;
	CaptionSpot spots[MAX_CAPTION_SPOTS];
	int     num_spots;
	Chat    chats[MAX_CHATS];
	int     num_chats;
	ChatSpot chat_spots[MAX_CHAT_SPOTS];
	int     num_chat_spots;
	float   fog_start, fog_end;   // in tiles from the eye
	int     w, h;
	u8      cells[MAP_MAX_H][MAP_MAX_W];   // index into tiles[], NO_TILE = empty (bottomless, can't walk)
	TileDef tiles[MAX_TILES];
	int     num_tiles;
	Object  objects[MAX_OBJECTS];
	int     num_objects;
	u16     obj_at[MAP_MAX_H][MAP_MAX_W];  // the object on each cell: its index in objects[] + 1, 0 = none
	float   floor_h[MAP_MAX_H][MAP_MAX_W]; // where you stand on each cell: its height, or for walk_through the
	                                       // lowest solid floor next to it (dream_floor; set by dream_load)
	u8      floor_kind[MAP_MAX_H][MAP_MAX_W]; // the tile kind whose top that floor is (render.c draws it inside)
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
	char    ignores[MAX_IGNORES][IGNORE_LEN];   // warnings the file's "ignore" lines dismiss (without "line N: ")
	int     num_ignores;
	ThingDef thing_defs[MAX_THING_DEFS];
	int     num_thing_defs;
	Thing   things[MAX_THINGS];
	int     num_things;
	Model   models[MAX_MODELS];
	int     num_models;
	char    videos[MAX_DREAM_VIDEOS][VIDEO_NAME_LEN];   // the clips its tiles and things show (romfs/video/)
	int     num_videos;
} Dream;

// Loads romfs:/dreams/<file>.txt. Problems in the file become warnings (shown on the bottom screen); it only
// fails (returns false, message in err) when the file can't be read or has no map.
bool dream_load(Dream* d, const char* file, char* err, size_t errlen);
// The tile at grid cell (cx, cz), or NULL for empty cells and anything outside the map.
const TileDef* dream_tile(const Dream* d, int cx, int cz);
float dream_floor(const Dream* d, int cx, int cz);   // where you stand on a cell (walk_through aware); needs a tile
void dream_warn(Dream* d, const char* fmt, ...);
// Fills names with every romfs:/dreams/*.txt (without .txt); returns how many.
int  dream_list(char names[][NAME_LEN], int max);

// ---- model.c ----------------------------------------------------------------------------------
// Reads romfs:/models/<name>.txt into m. Problems go to warn (with line numbers); false if the file can't be read.
bool model_load(Model* m, const char* name, Dream* warn);
// Corner i (bit 0 = east side, bit 1 = top, bit 2 = south side) of box b after its rotation, in model units.
void model_box_corner(const Box* b, int i, float out[3]);

// ---- things.c ---------------------------------------------------------------------------------
#define THING_TOUCHED 1000   // player_update returns this + a thing kind (thing_defs index) for a touched thing
struct Player;
void things_start(Dream* d);                                  // every copy back where it was placed
void things_update(Dream* d, const struct Player* p, float dt);   // moves them, and works out their lift and scale

// ---- render.c ---------------------------------------------------------------------------------
bool render_init(char* err, size_t errlen);   // shader, top-screen targets, art atlas
int  render_find_texture(const char* name);   // -1 if there's no such PNG in gfx/textures/ or gfx/objects/
void render_texture_size(int tex, int* w, int* h);   // in pixels (a sprite sheet's: one frame's)
int  render_sheet_frames(int tex, int* out, int max); // a sprite sheet's frames after its first (0 if not a sheet)
bool render_build(const Dream* d);            // (re)build the dream's mesh; false if out of memory
struct Player;
// Both eyes of the top screen. fade (0..1) mixes everything toward fade_rgb (0xRRGGBB) for dream changes.
void render_world(const Dream* d, const struct Player* p, float fade, u32 fade_rgb);
C3D_RenderTarget* render_top_target(int eye);   // 0 = left, 1 = right (for 2D drawing on the top screen)
// Takes a small photograph of the current view (no fade) for the wake screen; render_photo_image gets it (false if none).
void render_photo(const Dream* d, const struct Player* p);
bool render_photo_image(C2D_Image* out);
// The photo as PIC_W x PIC_H RGB565, top row first (for a save's flashbacks): read back from video memory, so call
// it a frame after render_photo. False if there's none.
bool render_photo_pixels(u16* out);
// The Settings page: the old-game look and brightening. render_set_look only remembers it; render_commit_look
// applies it, and must run outside a frame (before C3D_FrameBegin: it may make new eye pictures).
void render_get_look(float* pixel, float* wobble, float* warp);
void render_set_look(int pixel, float wobble, float warp, float brighten);
void brighten_amounts(float b, float* k, float* k2, float* g);   // render.c: what each brighten level does
void render_commit_look(void);
void render_exit(void);
void render_blocks(int* drawn, int* total);   // culling: the dream's blocks drawn for the last eye, of how many
void render_clip_stats(int* open, int* quads);   // clips open in this dream, quads showing them (test log)

// ---- player.c ---------------------------------------------------------------------------------
#define EYE_HEIGHT 0.7f

typedef struct Player {
	float x, z;       // position in tiles (cell i spans i..i+1)
	float y;          // feet height
	float vy;         // vertical speed while falling
	float cam_y;      // smoothed feet height for the camera (steps up gently)
	float yaw;        // radians; 0 = north (-z), increasing turns right (east)
	float pitch;      // radians; 0 = level, up is positive (X looks up, B down; at most PITCH_MAX either way)
	float bob;        // walk cycle for the head bob
	float bob_amt;    // 0..1, fades in while moving
	float effort;     // how hard you're moving: 0 still, 1 walking, 2 running
} Player;

void player_spawn(Player* p, const Dream* d, bool night_start);   // on a random spawn (or, starting a night, start) cell
// Moves the player. Returns the tile kind of something with links that was touched this frame (a wall bumped,
// an object touched, a floor stepped on), THING_TOUCHED + its kind for a thing, or -1.
int  player_update(Player* p, const Dream* d, u32 held, circlePosition pad, float dt);

// ---- text.c (shared/text.h) --------------------------------------------------------------------
#include "text.h"

// ---- day.c ------------------------------------------------------------------------------------
// A day is one night of dreaming. It ends after day_minutes (romfs/game.txt) or when you fall out of a dream.
// Each day's point on the mood chart is the time-weighted average of the moods of the dreams you were in.
#define MAX_DAYS 365   // days kept on the chart (older ones drop off)

typedef struct { float calm, bright; } MoodPoint;

void        day_init(void);                // game.txt, wake.txt, every dream's mood, and the saved chart
void        day_begin(void);               // start tracking a new day
const char* day_start_dream(bool opening); // where tonight's dreaming starts (opening the game or day 1: first_dream;
                                           // later nights: first_dream too with night_start = first_dream, else by mood)
float       day_length(void);              // seconds
void        day_set_length(float seconds); // the Settings page's night length
void        day_load_slot(int slot);       // a save's chart (save_use_slot)
bool        day_slot_info(int slot, int* days, MoodPoint* last);   // false: an empty slot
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
void audio_get_volumes(float* music, float* ambient, float* steps, float* heart);
void audio_set_volumes(float music, float ambient, float steps, float heart);
void audio_clip(const char* name);   // a clip's sound (romfs/audio/video/NAME.ogg) once; NULL stops it

// ---- ui.c -------------------------------------------------------------------------------------
// The look of the bottom screen and the wake screen, from romfs/ui.txt (colours RRGGBB, words, switches).
#define UI_WORD_LEN 24
#define UI_WORDS    8     // alternative words per chart label
typedef struct {
	u32   bg_top, bg_bottom, panel, edge, text, dim, heart, trace, halo, iris, paper;
	char  bpm[UI_WORD_LEN], controls[96], wake_title[48], wake_keys[64];
	float wave;     // how far panel edges wave, in pixels
	float drift;    // about every so many seconds the title drifts apart (0 = never)
	bool  eye, halo_on, glyphs, photo, map_fog;
	u8    readout;   // READOUT_*: what the bottom-right corner shows (ui.txt `readout`)
	// Falling asleep at the end of a night:
	u32   lid, drain_col;            // the eyelids and the darkness (black or very dark grey), the grey the dream drains to
	float dim_secs;                  // the screen's edges start darkening (and the colour draining) this long before the end
	float lid_secs;                  // the lids start closing this long before the end
	float shake_secs, shake;         // the world shakes for this long before they shut, this hard at the end (0..2)
	bool  lids, drain, blur, timer_numbers;
	bool  show_warnings;   // dream-file problems on the bottom screen (ui.txt; off for playing)
	// Chat boxes:
	u32   chat_box, chat_edge, chat_text, chat_name;   // the box, its waving outline, the words, the name on its tab
	char  chat_prompt[UI_WORD_LEN];                    // next to the A button when you can talk (without a name)
	float chat_speed;                                  // letters a second as the words type out (0 = all at once)
	// The loading picture between dreams:
	bool  loading;
	int   load_frames;                    // frames side by side in gfx/loading.png
	float load_secs;                      // each frame shows this long
	float load_hold;                      // seconds it stays up
	float load_wobble, load_wobble_secs;  // degrees it rocks to each side, seconds for one rock there and back
	float load_scale;                     // screen pixels per picture pixel
	bool  load_back_sky;                  // behind it: the next dream's sky colour...
	u32   load_back;                      // ...or this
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
void ui_panel_col(float x, float y, float w, float h, float t, float seed, u32 fill, u32 edge);   // citro2d colours
void ui_drift_text(C2D_TextBuf buf, const char* s, float cx, float y, float size, u32 col, float amount, float t);
const C2D_Text* hud_text(const char* s);   // s parsed, kept from frame to frame while it's in use (hud.c)
void ui_eye(float x, float y, float r, float yaw, float t);
void ui_halo(float x, float y, float r, float t);

// ---- hud.c ------------------------------------------------------------------------------------
typedef enum { HUD_CHART, HUD_MAP } HudMode;
enum { READOUT_OFF, READOUT_FPS, READOUT_MS, READOUT_TIMINGS };   // ui.txt `readout`: off, fps, ms, timings
void hud_init(void);
void hud_prepare_2d(void);   // set the GPU up for citro2d after 3D drawing (blending, alpha test, text buffer)
// ui.txt `timings` (2026-12-09): the CPU time of a frame's parts, ms averaged over about 20 frames (main.c).
typedef struct {
	float game;    // everything before drawing: walking, things, chats, the heart, sound
	float world;   // the top screen: the world, chats, loading picture, lids
	float hud;     // the bottom screen, of which (hud.c):
	float back;    //   the background and the two panels
	float title;   //   the drifting title
	float heart;   //   the heart monitor
	float map;     //   the minimap or the chart
	float eye;     //   the corner eye (the rest: the lines of text at the bottom)
} CpuSplit;
extern CpuSplit cpu_split;
void cpu_time(float* avg, u64 ticks);
void hud_draw(C3D_RenderTarget* bottom, const Dream* d, const Player* p, HudMode mode);
void hud_draw_lids(void);    // the closing eyelids over the top screen (after render_world)
// The wake-up screens: "Day N" and the wake line on top (both eyes), the full chart on the bottom.
void hud_draw_wake(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom, float t);
void hud_chart(float cx, float cy, float size, float t);   // the loaded save's mood chart (the menu)
void hud_wake_clip(const C2D_Image* img);   // a clip on the wake screen instead of the photo (NULL = the photo)
void hud_exit(void);

// ---- input.c ----------------------------------------------------------------------------------
// The buttons and the Circle Pad, or a test script (sdmc:/3ds/ijusthitmyhead/autotest.txt; commands in input.c).
void in_init(const Player* p);
void in_scan(void);                // once a frame, instead of hidScanInput
u32  in_held(void);
u32  in_down(void);
void in_circle(circlePosition* c);
bool in_autotest(void);
bool in_wants_menu(void);         // start at the main menu (always, unless a test script leaves out "menu")
bool in_take_tp(float* x, float* z, float* yaw);   // a script's "tp", once
void in_frame_start(void);         // after C3D_FrameBegin: a screenshot the script asked for
void in_exit(void);

// ---- chat.c -----------------------------------------------------------------------------------
// Chat boxes (the user's request, 2026-12-07): a box at the bottom of the top screen with words that type out, page
// by page, for things a floating caption can't hold. Captions stay as the other way.
void chat_init(void);
void chat_dream(const Dream* d);   // a new dream: closes the box and forgets which chats opened by themselves
// Every frame. can_talk: you can walk (not during fades or the end of a night). Returns true while the box is open
// (main.c holds you still and pauses the night's clock).
bool chat_update(const Dream* d, const Player* p, u32 down, bool can_talk, float dt);
void chat_close(void);
void chat_draw(const Dream* d);    // the box or the "A" prompt, on the top screen after render_world
void chat_exit(void);

// ---- loading.c --------------------------------------------------------------------------------
// The loading picture between dreams (the user's request, 2026-12-07): a sprite sheet (gfx/loading.png, frames side
// by side) shown in the middle of the top screen, swapping frames and rocking side to side. Settings in ui.txt.
void  loading_init(void);
float loading_hold(void);          // seconds the picture stays up between the fade out and the fade in
u32   loading_back(u32 sky);       // the colour behind it (the next dream's sky, or ui.txt loading_back)
void  loading_draw(float alpha, float t);   // t = seconds since it appeared
void  loading_exit(void);

// ---- grade.c ----------------------------------------------------------------------------------
void grade_make(Grade* g, float contrast, float saturation, float hue_deg, float invert);
u32  grade_rgb(const Grade* g, u32 rgb);                 // 0xRRGGBB through the grade
void grade_texels(const Grade* g, const u32* src, u32* dst, int n);   // RGBA8 texels (0xRRGGBBAA), alpha kept

// ---- video.c ----------------------------------------------------------------------------------
// Short strange clips (the user's request, 2026-12-09, after LSD: Dream Emulator): romfs/video/NAME.ijv, made by
// tools/make_video.bat, with an optional romfs/audio/video/NAME.ogg. Read whole into memory, decoded frame by frame
// into a small RGB565 texture, its palette played with (game.txt video_colours).
#define VIDEO_MAX_FILE (512 * 1024)
enum { VFX_NONE, VFX_DRIFT, VFX_CYCLE, VFX_FLASH, VFX_WRONG };
typedef struct {
	char  name[VIDEO_NAME_LEN];
	u8*   file;               // the whole .ijv
	u32   size, data, pos;    // its size, where frame 0 starts, the next frame to decode
	u8*   idx;                // the frame as palette indices, w x h
	u8    pal[16][3];
	int   w, h, fps, ncol, frames;
	int   frame, shown;       // frames decoded; the one in the texture
	float t;                  // seconds played
	bool  loop, ended, has_tex;
	bool  wrapped;            // set when a looping clip starts over (the caller clears it)
	int   effect;             // VFX_*: picked per play
	float seed;
	const Grade* grade;       // a clip in a dream: the dream's colours, after its effect (NULL = none)
	C3D_Tex tex;
	Tex3DS_SubTexture sub;
	C2D_Image img;            // for citro2d (the picture's top-left part of tex)
} Video;
bool video_open(Video* v, const char* name, bool loop);   // false if missing or broken (v is then empty)
void video_update(Video* v, float dt);   // after C3D_FrameBegin (it writes the texture)
void video_close(Video* v);
bool video_exists(const char* name);
bool video_size(const char* name, int* w, int* h);       // from its header
int  video_list(char names[][VIDEO_NAME_LEN], int max);  // the clips in romfs/video/, sorted
const char* video_pick(const char* list);   // one of a comma list ("any" = any clip; "" or none = NULL)
void video_draw_top(const Video* v, float alpha);       // filling the top screen (both eyes), faded

// ---- save.c -----------------------------------------------------------------------------------
// Save slots, the menu's settings and a background writer for the SD card (2026-12-09, the main menu).
#define SAVE_SLOTS  3
#define MAX_SEEN    64              // clips a save remembers having seen (its flashbacks)
#define PIC_W       100             // a night's photo in a save (its last view, small)
#define PIC_H       60
#define MAX_NIGHT_PICS 60           // the last this many nights keep their photo
typedef struct {
	float brighten;                 // 0..5: lifts the dark parts of the top screen (a 3DS screen is a mirror in the dark)
	float vol_music, vol_ambient, vol_steps, vol_heart;   // 0..1
	float pixel, wobble, warp;      // the old-game look (game.txt's are the defaults)
	float night_minutes;
	bool  fps_counter;
} Settings;
extern Settings opt;
extern int      save_slot;          // 1..SAVE_SLOTS, the save being played
void save_init(void);               // after render_init, audio_init, day_init and hud_init (it reads their defaults)
void settings_apply(void);          // opt → the modules (the look takes effect at the next render_commit_look)
void settings_save(void);
void save_write(const char* path, const void* data, size_t size);   // queued, from a copy
void save_wait(void);               // until every queued write is done
bool save_failed(void);
void save_path(int slot, const char* file, char* out, size_t len);
void save_use_slot(int slot);       // play this save: its chart, its clips seen
void save_delete_slot(int slot);
void save_load_seen(void);
int  save_seen(const char (**names)[VIDEO_NAME_LEN]);
void save_saw(const char* name);    // remembers a clip as seen (written at once)
void save_photo(int day, MoodPoint mood, const u16* px);   // PIC_W x PIC_H RGB565, top row first
int  save_photo_days(int slot, int* days, int max);       // the nights with a photo, oldest first
bool save_load_photo(int slot, int day, MoodPoint* mood, u16* px);
void save_exit(void);

// ---- menu.c -----------------------------------------------------------------------------------
// The main menu (2026-12-09): title, save slots (each with its own page: play, the chart, flashbacks, delete),
// settings. A clip plays behind it.
enum { MENU_STAY, MENU_PLAY, MENU_QUIT, MENU_RESUME };   // MENU_RESUME: back to the night that was paused
void menu_init(void);
void menu_open(bool can_resume);    // shows the title page (and starts a clip); can_resume: a night is waiting
int  menu_update(u32 down, u32 held, float dt);   // MENU_*: MENU_PLAY = play save_slot (save_use_slot done)
void menu_draw(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom);
void menu_close(void);
void menu_exit(void);
