// The title screen: the name over a still night landscape on top, the list of worlds on the bottom.
//
// Worlds are the folders in sdmc:/3ds/crappycrafty/worlds/, newest played first (level.txt's date), each with its
// day count. Up/Down (or a tap) choose, A (or Play, or a tap on the chosen one) plays, X (New) makes a world:
// the system keyboard asks for a name and a seed (empty = random; a number is used as it is, other text is hashed).
// Y (Delete) asks first: press it again to delete. START quits. title_run returns the chosen world's folder
// name and seed (for a new one), or false to quit the app.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <math.h>
#include "game.h"

#define WORLDS_DIR "sdmc:/3ds/crappycrafty/worlds"
#define MAX_WORLDS 32
#define ROW_H      24
#define LIST_Y     30
#define LIST_ROWS  6
#define BTN_Y      200

typedef struct { char name[32]; int day; time_t played; } Entry;
static Entry s_w[MAX_WORLDS];
static int s_n, s_sel, s_scroll, s_confirm = -1;
static C2D_TextBuf s_buf;
static char s_note[64];
static float s_noteTime;

static void text(float x, float y, float size, u32 colour, int flags, const char* s)
{
	C2D_Text t;
	C2D_TextParse(&t, s_buf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0.5f, size, size, colour);
}

static void note(const char* s) { snprintf(s_note, sizeof(s_note), "%s", s); s_noteTime = 3; }

static int by_played(const void* a, const void* b)
{
	const Entry *x = a, *y = b;
	if (x->played != y->played) return x->played < y->played ? 1 : -1;
	return strcmp(x->name, y->name);
}

static void scan(void)
{
	s_n = 0;
	DIR* d = opendir(WORLDS_DIR);
	if (!d) return;
	struct dirent* e;
	while ((e = readdir(d)) && s_n < MAX_WORLDS) {
		if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof(s_w[0].name)) continue;
		char path[128];
		snprintf(path, sizeof(path), WORLDS_DIR "/%s/level.txt", e->d_name);
		struct stat st;
		if (stat(path, &st) != 0) continue;                 // not a world (or never saved)
		Entry* w = &s_w[s_n++];
		snprintf(w->name, sizeof(w->name), "%s", e->d_name);
		w->played = st.st_mtime;
		w->day = 1;
		FILE* f = fopen(path, "r");
		if (f) {
			char line[96];
			while (fgets(line, sizeof(line), f)) {
				long long t;
				if (sscanf(line, " time = %lld", &t) == 1) { w->day = (int)(t / 24000) + 1; break; }
			}
			fclose(f);
		}
	}
	closedir(d);
	qsort(s_w, s_n, sizeof(Entry), by_played);
}

static bool exists(const char* name)
{
	char path[128];
	struct stat st;
	snprintf(path, sizeof(path), WORLDS_DIR "/%s", name);
	return stat(path, &st) == 0;
}

static bool delete_world(const char* name)
{
	char dir[128], path[400];
	snprintf(dir, sizeof(dir), WORLDS_DIR "/%s", name);
	DIR* d = opendir(dir);
	if (!d) return false;
	struct dirent* e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		remove(path);
	}
	closedir(d);
	return rmdir(dir) == 0;
}

// The system keyboard (outside a frame). False if cancelled.
static bool ask(const char* hint, const char* initial, char* out, int len, bool allow_empty)
{
	SwkbdState kb;
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, len - 1);
	swkbdSetHintText(&kb, hint);
	if (initial) swkbdSetInitialText(&kb, initial);
	swkbdSetValidation(&kb, allow_empty ? SWKBD_ANYTHING : SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	return swkbdInputText(&kb, out, len) == SWKBD_BUTTON_CONFIRM;
}

static u32 seed_from(const char* s)
{
	if (!*s) return (u32)osGetTime() ^ 0x5DEECE66u;
	char* end;
	unsigned long v = strtoul(s, &end, 10);
	if (!*end) return (u32)v;
	u32 h = 2166136261u;                                       // FNV-1a of the text
	for (; *s; s++) h = (h ^ (u8)*s) * 16777619u;
	return h;
}

// A new world: a free name (asked for, unless a test is running), and its seed.
static bool new_world(char* name, int len, u32* seed)
{
	char def[32];
	for (int i = 1; ; i++) { snprintf(def, sizeof(def), "World %d", i); if (!exists(def)) break; }
	char typed[32] = "", seedtext[24] = "";
	if (!in_autotest()) {
		if (!ask("Name of the new world", def, typed, sizeof(typed), false)) return false;
		if (!ask("Seed (leave empty for a random one)", NULL, seedtext, sizeof(seedtext), true)) return false;
	} else snprintf(typed, sizeof(typed), "%s", def);
	// Folder-safe: letters, digits, spaces, - and _.
	char clean[32];
	int k = 0;
	for (const char* p = typed; *p && k < (int)sizeof(clean) - 4; p++)
		if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == ' ' || *p == '-' || *p == '_')
			clean[k++] = *p;
	while (k > 0 && clean[k - 1] == ' ') k--;
	clean[k] = '\0';
	if (!k) snprintf(clean, sizeof(clean), "%s", def);
	snprintf(name, len, "%s", clean);
	for (int i = 2; exists(name); i++) snprintf(name, len, "%.24s %d", clean, i);
	*seed = seed_from(seedtext);
	return true;
}

// ---- drawing ---------------------------------------------------------------------------------------------
static inline u32 hash(u32 x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16; return x; }

static void draw_top(C3D_RenderTarget* t, float time)
{
	C2D_TargetClear(t, C2D_Color32(10, 10, 22, 255));
	C2D_SceneBegin(t);
	// Sky: deep blue fading to a dull violet at the horizon; stars that slowly twinkle.
	u32 hi = C2D_Color32(8, 10, 26, 255), lo = C2D_Color32(52, 40, 70, 255);
	C2D_DrawRectangle(0, 0, 0.5f, 400, 170, hi, hi, lo, lo);
	for (int i = 0; i < 70; i++) {
		u32 h = hash(i * 7 + 1);
		float x = h % 400, y = (h >> 9) % 140;
		int a = 90 + (int)(80 * (0.5f + 0.5f * sinf(time * (0.5f + (h >> 20) % 5 * 0.3f) + i)));
		C2D_DrawRectSolid(x, y, 0.5f, (h >> 28) & 1 ? 2 : 1, 1, C2D_Color32(220, 220, 255, a));
	}
	// The moon, and a faint ring of haze round it.
	C2D_DrawCircleSolid(318, 48, 0.5f, 26, C2D_Color32(80, 74, 110, 60));
	C2D_DrawCircleSolid(318, 48, 0.5f, 15, C2D_Color32(226, 222, 236, 255));
	C2D_DrawCircleSolid(323, 44, 0.5f, 4, C2D_Color32(196, 192, 210, 255));
	// Two rows of blocky hills (8 px columns), the near one darker, and a lone empty house with no light.
	for (int row = 0; row < 2; row++) {
		u32 c = row ? C2D_Color32(14, 12, 22, 255) : C2D_Color32(30, 26, 44, 255);
		for (int x = 0; x < 400; x += 8) {
			int k = x / 8;
			float h = row ? 26 + 10 * sinf(k * 0.21f) + (hash(k + 99) % 4) * 3 : 52 + 18 * sinf(k * 0.11f + 1) + (hash(k) % 5) * 3;
			C2D_DrawRectSolid(x, 240 - h, 0.5f, 8, h, c);
		}
	}
	u32 house = C2D_Color32(14, 12, 22, 255);
	C2D_DrawRectSolid(84, 186, 0.5f, 32, 24, house);
	for (int i = 0; i < 5; i++) C2D_DrawRectSolid(80 + i * 4, 186 - i * 4, 0.5f, 40 - i * 8, 4, house);
	C2D_DrawRectSolid(104, 196, 0.5f, 5, 6, C2D_Color32(40, 36, 52, 255));   // a dark window
	// The name.
	text(201, 63, 1.5f, C2D_Color32(0, 0, 0, 170), C2D_AlignCenter, "Crappy Crafty");
	text(200, 61, 1.5f, C2D_Color32(232, 226, 210, 255), C2D_AlignCenter, "Crappy Crafty");
	text(200, 104, 0.5f, C2D_Color32(170, 160, 190, 255), C2D_AlignCenter, "an empty world of blocks");
}

static const char* const s_btn[4] = { "Play", "New", "Delete", "Quit" };

static void draw_bottom(void)
{
	C2D_TargetClear(bottom, C2D_Color32(28, 26, 34, 255));
	C2D_SceneBegin(bottom);
	text(10, 6, 0.6f, C2D_Color32(232, 226, 210, 255), 0, "Worlds");
	text(310, 9, 0.42f, C2D_Color32(150, 144, 164, 255), C2D_AlignRight, "A play  X new  Y delete  START quit");
	if (!s_n) text(160, 90, 0.5f, C2D_Color32(170, 160, 190, 255), C2D_AlignCenter, "No worlds yet. Make one with New.");
	for (int r = 0; r < LIST_ROWS && s_scroll + r < s_n; r++) {
		int i = s_scroll + r;
		float y = LIST_Y + r * ROW_H;
		bool sel = i == s_sel;
		C2D_DrawRectSolid(8, y, 0.5f, 304, ROW_H - 2, sel ? C2D_Color32(70, 62, 92, 255) : C2D_Color32(40, 37, 50, 255));
		if (sel) C2D_DrawRectSolid(8, y, 0.5f, 3, ROW_H - 2, C2D_Color32(232, 200, 120, 255));
		text(18, y + 4, 0.5f, C2D_Color32(240, 236, 226, 255), 0, s_w[i].name);
		char d[24];
		snprintf(d, sizeof(d), "Day %d", s_w[i].day);
		text(304, y + 5, 0.45f, C2D_Color32(180, 172, 196, 255), C2D_AlignRight, d);
	}
	if (s_scroll > 0) text(160, LIST_Y - 9, 0.4f, C2D_Color32(180, 172, 196, 255), C2D_AlignCenter, "more above");
	if (s_scroll + LIST_ROWS < s_n) text(160, LIST_Y + LIST_ROWS * ROW_H - 3, 0.4f, C2D_Color32(180, 172, 196, 255), C2D_AlignCenter, "more below");
	for (int b = 0; b < 4; b++) {
		bool warn = b == 2 && s_confirm >= 0;
		bool off = (b == 0 || b == 2) && !s_n;
		u32 bg = warn ? C2D_Color32(150, 50, 50, 255) : off ? C2D_Color32(40, 37, 50, 255) : C2D_Color32(64, 58, 82, 255);
		C2D_DrawRectSolid(8 + b * 77, BTN_Y, 0.5f, 73, 30, bg);
		text(8 + b * 77 + 36, BTN_Y + 7, 0.5f, off ? C2D_Color32(110, 104, 120, 255) : C2D_Color32(240, 236, 226, 255), C2D_AlignCenter,
		     warn ? "Sure?" : s_btn[b]);
	}
	if (s_noteTime > 0) text(160, 182, 0.45f, C2D_Color32(255, 220, 150, 255), C2D_AlignCenter, s_note);
}

// ---- the loop ----------------------------------------------------------------------------------------------
static void keep_visible(void)
{
	if (s_sel < 0) s_sel = 0;
	if (s_sel >= s_n) s_sel = s_n - 1;
	if (s_sel < 0) s_sel = 0;
	if (s_sel < s_scroll) s_scroll = s_sel;
	if (s_sel >= s_scroll + LIST_ROWS) s_scroll = s_sel - LIST_ROWS + 1;
}

bool title_run(char* world, int len, u32* seed)
{
	if (!s_buf) s_buf = C2D_TextBufNew(2048);
	scan();
	s_sel = 0; s_scroll = 0; s_confirm = -1;
	for (int i = 0; i < s_n; i++) if (!strcmp(s_w[i].name, world)) s_sel = i;   // the last one played
	keep_visible();
	bool touching = false;
	touchPosition last = { 0 };
	u64 t0 = osGetTime(), prev = t0;
	while (aptMainLoop()) {
		in_scan();
		if (in_script_over()) return false;
		u32 down = in_down(), held = in_held();
		u64 now = osGetTime();
		float dt = (now - prev) / 1000.0f;
		prev = now;
		s_noteTime -= dt;
		audio_update(dt, false);

		// Touch: act on release, where the stylus last was.
		int act = -1;                                         // 0 play, 1 new, 2 delete, 3 quit
		if (held & KEY_TOUCH) { in_touch(&last); touching = true; }
		else if (touching) {
			touching = false;
			if (last.py >= BTN_Y && last.py < BTN_Y + 30) act = (last.px - 8) / 77;
			else if (last.py >= LIST_Y && last.py < LIST_Y + LIST_ROWS * ROW_H) {
				int i = s_scroll + (last.py - LIST_Y) / ROW_H;
				if (i < s_n) { if (i == s_sel) act = 0; else { s_sel = i; s_confirm = -1; } }
			}
		}
		if (down & (KEY_DUP | KEY_CPAD_UP)) { s_sel--; s_confirm = -1; }
		if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) { s_sel++; s_confirm = -1; }
		keep_visible();
		if (down & KEY_A) act = 0;
		if (down & KEY_X) act = 1;
		if (down & KEY_Y) act = 2;
		if (down & KEY_START) act = 3;

		if (act == 3) return false;
		if (act != 2) { if (act >= 0) s_confirm = -1; }
		if (act == 0 && s_n) { snprintf(world, len, "%s", s_w[s_sel].name); *seed = 0; return true; }
		bool keyboard = false;
		if (act == 1) {
			if (new_world(world, len, seed)) return true;
			keyboard = true;
		}
		if (act == 2 && s_n) {
			if (s_confirm != s_sel) { s_confirm = s_sel; note("Press Delete (Y) again to delete it for good"); }
			else {
				char msg[64];
				snprintf(msg, sizeof(msg), delete_world(s_w[s_sel].name) ? "Deleted %.40s" : "Couldn't delete %.40s", s_w[s_sel].name);
				note(msg);
				s_confirm = -1;
				scan();
				keep_visible();
			}
		}
		if (keyboard) { prev = osGetTime(); continue; }        // the keyboard took a while: no frame time to catch up

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		in_frame_start();
		hud_prepare_2d();
		float tm = (now - t0) / 1000.0f;
		draw_top(top_left, tm);
		draw_top(top_right, tm);
		draw_bottom();
		C3D_FrameEnd(0);
		C2D_TextBufClear(s_buf);
	}
	return false;
}
