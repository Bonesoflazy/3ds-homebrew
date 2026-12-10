// The main menu (the user's request, 2026-12-09): a title page over a strange clip, three saves (each with its own
// page: play on, its mood chart, its flashbacks, the clips it has seen, delete it) and a Settings page (brightening
// the dark for the 3DS's mirror-like screen, volumes, the old-game look, night length, the fps counter).
//
// Buttons: up / down choose, A goes in, B goes back; left / right change a setting (and look through flashbacks).
// The top screen shows the clip (game.txt menu_videos), the photo of a past night, or a clip being watched again.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"

enum { P_TITLE, P_SLOTS, P_SLOT, P_CHART, P_FLASH, P_CLIPS, P_SETTINGS, P_DELETE };
enum { A_RESUME, A_PLAY, A_SETTINGS, A_QUIT, A_SLOT, A_CONTINUE, A_CHART, A_FLASH, A_CLIPS, A_DELETE, A_KEEP,
       A_REALLY_DELETE, A_CLIP, A_SET, A_BACK };

#define MAX_ITEMS 16
typedef struct { char label[48]; char value[24]; int act, arg; } Item;

static Item        s_items[MAX_ITEMS];
static int         s_n, s_page, s_sel, s_slot = 1;
static int         s_back[8], s_depth;            // the selected row on the pages behind this one
static bool        s_canResume;
static int         s_resumeSlot;
static float       s_t, s_pageT;
static C2D_TextBuf s_buf;
static Video       s_vid;                          // the menu's clip, or a seen clip being watched
static bool        s_watching;                     // s_vid is a seen clip (the Clips seen page)
static char        s_menuVids[128] = "any";
// The saves, read when the save list opens.
static bool        s_has[SAVE_SLOTS + 1];
static int         s_days[SAVE_SLOTS + 1], s_pics[SAVE_SLOTS + 1];
static MoodPoint   s_last[SAVE_SLOTS + 1];
// Flashbacks: the nights with a photo, the one shown.
static int         s_nights[MAX_NIGHT_PICS], s_numNights, s_night = -1, s_shown = -1;
static float       s_nightT;
static MoodPoint   s_picMood;
static u16         s_pic[PIC_W * PIC_H];
static C3D_Tex     s_picTex;
static bool        s_picOk, s_picLoaded;
static Tex3DS_SubTexture s_picSub;

static void menu_setting(const char* key, char* val)
{
	if (!strcmp(key, "menu_videos")) snprintf(s_menuVids, sizeof(s_menuVids), "%s", val);
}

void menu_init(void)
{
	s_buf = C2D_TextBufNew(512);
	text_settings("romfs:/game.txt", menu_setting);
	s_picOk = C3D_TexInit(&s_picTex, 128, 64, GPU_RGB565);
	if (s_picOk) {
		C3D_TexSetFilter(&s_picTex, GPU_NEAREST, GPU_NEAREST);
		C3D_TexSetWrap(&s_picTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		s_picSub = (Tex3DS_SubTexture){ PIC_W, PIC_H, 0.0f, 1.0f, (float)PIC_W / 128, 1.0f - (float)PIC_H / 64 };
	}
}

static void play_menu_clip(void)
{
	video_close(&s_vid);
	s_watching = false;
	const char* name = video_pick(s_menuVids);
	if (name && video_open(&s_vid, name, true)) audio_clip(name);
}

void menu_open(bool can_resume)
{
	s_page = P_TITLE;
	s_sel = 0;
	s_depth = 0;
	s_canResume = can_resume;
	s_resumeSlot = save_slot;
	s_pageT = 0.0f;
	play_menu_clip();
}

void menu_close(void)
{
	audio_clip(NULL);
	video_close(&s_vid);
	s_watching = false;
}

static void refresh_slots(void)
{
	save_wait();   // a chart or photo still being written
	for (int s = 1; s <= SAVE_SLOTS; s++) {
		s_has[s] = day_slot_info(s, &s_days[s], &s_last[s]);
		int days[MAX_NIGHT_PICS];
		s_pics[s] = save_photo_days(s, days, MAX_NIGHT_PICS);
		if (s_pics[s]) s_has[s] = true;
	}
}

static void go(int page)
{
	if (s_depth < 8) s_back[s_depth++] = s_sel;
	s_page = page;
	s_sel = 0;
	s_pageT = 0.0f;
}

static void back(int page)
{
	s_page = page;
	s_sel = s_depth ? s_back[--s_depth] : 0;
	s_pageT = 0.0f;
}

static Item* add(const char* label, int act, int arg)
{
	if (s_n >= MAX_ITEMS) return &s_items[MAX_ITEMS - 1];
	Item* it = &s_items[s_n++];
	snprintf(it->label, sizeof(it->label), "%s", label);
	it->value[0] = '\0';
	it->act = act;
	it->arg = arg;
	return it;
}

static const char* mood_words(MoodPoint m)
{
	static char w[32];
	snprintf(w, sizeof(w), "%s, %s", m.calm >= 0 ? "calm" : "uneasy", m.bright >= 0 ? "bright" : "dark");
	return w;
}

// The Settings rows: what each shows and how left / right change it.
enum { S_BRIGHT, S_MUSIC, S_AMBIENT, S_STEPS, S_HEART, S_PIXEL, S_WOBBLE, S_WARP, S_NIGHT, S_FPS, S_COUNT };
static const char* const SET_NAMES[S_COUNT] = {
	"Brighten dark places", "Music", "Ambient sounds", "Footsteps", "Heart monitor",
	"Pixel size", "Wobble", "Texture warp", "Night length", "fps counter",
};

static void set_value(int row, char* out, size_t len)
{
	switch (row) {
	case S_BRIGHT:  if (opt.brighten < 0.5f) snprintf(out, len, "off"); else snprintf(out, len, "%d", (int)(opt.brighten + 0.5f)); break;
	case S_MUSIC:   snprintf(out, len, "%d", (int)(opt.vol_music * 10 + 0.5f)); break;
	case S_AMBIENT: snprintf(out, len, "%d", (int)(opt.vol_ambient * 10 + 0.5f)); break;
	case S_STEPS:   snprintf(out, len, "%d", (int)(opt.vol_steps * 10 + 0.5f)); break;
	case S_HEART:   snprintf(out, len, "%d", (int)(opt.vol_heart * 10 + 0.5f)); break;
	case S_PIXEL:   snprintf(out, len, "%d%s", (int)(opt.pixel + 0.5f), opt.pixel < 1.5f ? " (sharp)" : ""); break;
	case S_WOBBLE:  if (opt.wobble < 0.5f) snprintf(out, len, "off"); else snprintf(out, len, "%d", (int)(opt.wobble + 0.5f)); break;
	case S_WARP:    if (opt.warp < 0.05f) snprintf(out, len, "off"); else snprintf(out, len, "%d", (int)(opt.warp * 10 + 0.5f)); break;
	case S_NIGHT:   snprintf(out, len, "%g min", (double)opt.night_minutes); break;
	case S_FPS:     snprintf(out, len, "%s", opt.fps_counter ? "on" : "off"); break;
	}
}

static float step(float v, float by, float lo, float hi)
{
	v = roundf((v + by) * 10.0f) / 10.0f;   // whole tenths: no creeping
	return v < lo ? lo : v > hi ? hi : v;
}

static void change(int row, int dir)
{
	switch (row) {
	case S_BRIGHT:  opt.brighten = step(opt.brighten, dir, 0, 10); break;
	case S_MUSIC:   opt.vol_music = step(opt.vol_music, 0.1f * dir, 0, 1); break;
	case S_AMBIENT: opt.vol_ambient = step(opt.vol_ambient, 0.1f * dir, 0, 1); break;
	case S_STEPS:   opt.vol_steps = step(opt.vol_steps, 0.1f * dir, 0, 1); break;
	case S_HEART:   opt.vol_heart = step(opt.vol_heart, 0.1f * dir, 0, 1); break;
	case S_PIXEL:   opt.pixel = step(roundf(opt.pixel), dir, 1, 4); break;
	case S_WOBBLE:  opt.wobble = step(roundf(opt.wobble), dir, 0, 8); break;
	case S_WARP:    opt.warp = step(opt.warp, 0.1f * dir, 0, 1); break;
	case S_NIGHT: {   // the lengths offered; from one that isn't among them, the nearest
		static const float L[] = { 0.5f, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30 };
		const int n = sizeof(L) / sizeof(L[0]);
		int i = 0;
		for (int j = 1; j < n; j++) if (fabsf(L[j] - opt.night_minutes) < fabsf(L[i] - opt.night_minutes)) i = j;
		i += dir;
		opt.night_minutes = L[i < 0 ? 0 : i >= n ? n - 1 : i];
		break;
	}
	case S_FPS:     opt.fps_counter = !opt.fps_counter; break;
	}
	settings_apply();
}

static void build_items(void)
{
	s_n = 0;
	char line[48];
	switch (s_page) {
	case P_TITLE:
		if (s_canResume) add("Back to the dream", A_RESUME, 0);
		add("Play", A_PLAY, 0);
		add("Settings", A_SETTINGS, 0);
		add("Quit", A_QUIT, 0);
		break;
	case P_SLOTS:
		for (int s = 1; s <= SAVE_SLOTS; s++) {
			snprintf(line, sizeof(line), "Save %d", s);
			Item* it = add(line, A_SLOT, s);
			if (!s_has[s]) snprintf(it->value, sizeof(it->value), "empty");
			else snprintf(it->value, sizeof(it->value), "%d night%s", s_days[s], s_days[s] == 1 ? "" : "s");
		}
		break;
	case P_SLOT:
		if (!s_has[s_slot]) { add("Begin", A_CONTINUE, 0); break; }
		snprintf(line, sizeof(line), "Sleep (night %d)", s_days[s_slot] + 1);
		add(line, A_CONTINUE, 0);
		add("Mood chart", A_CHART, 0);
		snprintf(add("Flashbacks", A_FLASH, 0)->value, 24, "%d", s_pics[s_slot]);
		{
			const char (*seen)[VIDEO_NAME_LEN];
			snprintf(add("Clips seen", A_CLIPS, 0)->value, 24, "%d", save_seen(&seen));
		}
		add("Delete this save", A_DELETE, 0);
		break;
	case P_DELETE:
		add("No, keep it", A_KEEP, 0);
		snprintf(line, sizeof(line), "Yes, delete save %d", s_slot);
		add(line, A_REALLY_DELETE, 0);
		break;
	case P_CLIPS: {
		const char (*seen)[VIDEO_NAME_LEN];
		int n = save_seen(&seen);
		for (int i = 0; i < n && s_n < MAX_ITEMS; i++) add(seen[i], A_CLIP, i);
		break;
	}
	case P_SETTINGS:
		for (int r = 0; r < S_COUNT; r++) set_value(r, add(SET_NAMES[r], A_SET, r)->value, 24);
		add("Back", A_BACK, 0);
		break;
	}
	if (s_sel >= s_n) s_sel = s_n ? s_n - 1 : 0;
}

// The flashback photo into its texture (8 x 8 tiles, Morton order inside each; memory row 0 = the picture's top).
static void show_night(int i)
{
	s_shown = i;
	s_picLoaded = false;
	if (!s_picOk || i < 0 || i >= s_numNights) return;
	if (!save_load_photo(s_slot, s_nights[i], &s_picMood, s_pic)) return;
	u16* tex = s_picTex.data;
	memset(tex, 0, 128 * 64 * 2);
	for (int y = 0; y < PIC_H; y++)
		for (int x = 0; x < PIC_W; x++) {
			int mx = x & 7, my = y & 7;
			u32 k = ((y >> 3) * 16 + (x >> 3)) * 64 +
			        ((mx & 1) | ((my & 1) << 1) | ((mx & 2) << 1) | ((my & 2) << 2) | ((mx & 4) << 2) | ((my & 4) << 3));
			tex[k] = s_pic[y * PIC_W + x];
		}
	GSPGPU_FlushDataCache(tex, 128 * 64 * 2);
	s_picLoaded = true;
}

static void act(const Item* it, int* result)
{
	switch (it->act) {
	case A_RESUME:   *result = MENU_RESUME; break;
	case A_PLAY:     refresh_slots(); go(P_SLOTS); break;
	case A_SETTINGS: go(P_SETTINGS); break;
	case A_QUIT:     *result = MENU_QUIT; break;
	case A_SLOT:
		s_slot = it->arg;
		// Looking at another save drops a paused night (its chart would be the wrong one).
		if (s_slot != s_resumeSlot) s_canResume = false;
		save_use_slot(s_slot);
		go(P_SLOT);
		break;
	case A_CONTINUE: *result = MENU_PLAY; break;
	case A_CHART:    go(P_CHART); break;
	case A_FLASH:
		s_numNights = save_photo_days(s_slot, s_nights, MAX_NIGHT_PICS);
		s_night = s_numNights - 1;   // the latest first
		s_nightT = 0.0f;
		s_shown = -1;
		go(P_FLASH);
		break;
	case A_CLIPS:    go(P_CLIPS); break;
	case A_DELETE:   go(P_DELETE); break;
	case A_KEEP:     back(P_SLOT); break;
	case A_REALLY_DELETE:
		save_delete_slot(s_slot);
		if (s_slot == s_resumeSlot) s_canResume = false;
		save_use_slot(s_slot);   // its chart and clips, now empty
		refresh_slots();
		s_depth = s_depth >= 2 ? s_depth - 2 : 0;
		s_page = P_SLOTS;
		s_sel = s_slot - 1;
		break;
	case A_CLIP: {
		video_close(&s_vid);
		const char (*seen)[VIDEO_NAME_LEN];
		int n = save_seen(&seen);
		if (it->arg < n && video_open(&s_vid, seen[it->arg], false)) { audio_clip(seen[it->arg]); s_watching = true; }
		else play_menu_clip();
		break;
	}
	case A_BACK:     settings_save(); back(P_TITLE); break;
	}
}

int menu_update(u32 down, u32 held, float dt)
{
	(void)held;
	s_t += dt;
	s_pageT += dt;
	int result = MENU_STAY;
	if (s_vid.file) {
		video_update(&s_vid, dt);
		if (s_vid.wrapped) {   // a looping clip's sound starts over with it (the user, 2026-12-09: it went quiet)
			s_vid.wrapped = false;
			audio_clip(s_vid.name);
		}
		if (s_watching && s_vid.ended && s_pageT > 0.0f && s_vid.t > (float)s_vid.frames / s_vid.fps + 1.0f)
			play_menu_clip();   // a watched clip has ended (a second on its last frame): the menu's clip again
	}
	build_items();

	if (s_page == P_FLASH) {
		if (s_numNights) {
			s_nightT += dt;
			int dir = (down & KEY_RIGHT) ? 1 : (down & KEY_LEFT) ? -1 : 0;
			if (!dir && s_nightT > 4.0f) dir = 1;   // a slideshow, one night every 4 s
			if (dir) { s_night = (s_night + dir + s_numNights) % s_numNights; s_nightT = 0.0f; }
			if (s_night != s_shown) show_night(s_night);
		}
		if (down & KEY_B) back(P_SLOT);
		return result;
	}
	if (s_page == P_CHART) {
		if (down & (KEY_B | KEY_A)) back(P_SLOT);
		return result;
	}

	if (s_n) {
		if (down & KEY_UP) s_sel = (s_sel + s_n - 1) % s_n;
		if (down & KEY_DOWN) s_sel = (s_sel + 1) % s_n;
	}
	const Item* it = s_n ? &s_items[s_sel] : NULL;
	if (s_page == P_SETTINGS && it && it->act == A_SET) {
		if (down & KEY_LEFT) change(it->arg, -1);
		if (down & KEY_RIGHT) change(it->arg, 1);
	}
	if ((down & KEY_A) && it) act(it, &result);
	else if (down & KEY_B) {
		switch (s_page) {
		case P_SLOTS:    back(P_TITLE); break;
		case P_SLOT:     refresh_slots(); back(P_SLOTS); break;
		case P_DELETE:   back(P_SLOT); break;
		case P_CLIPS:    if (s_watching) play_menu_clip(); back(P_SLOT); break;
		case P_SETTINGS: settings_save(); back(P_TITLE); break;
		}
	}
	return result;
}

// ---- drawing ------------------------------------------------------------------------------------------------------

static void words(const char* s, float x, float y, float size, u32 col, u32 flags)
{
	C2D_DrawText(hud_text(s), C2D_WithColor | flags, x, y, 0.5f, size, size, col);
}

// What brightening does to a grey (0..1), as the stretch's two blends do it (render.c).
static float brightened(float c)
{
	if (opt.brighten <= 0.0f) return c;
	float k, k2, g;
	brighten_amounts(opt.brighten, &k, &k2, &g);
	float d = c + k * c * (1.0f - c);
	d = d + k2 * c * (1.0f - d);
	return d + g * (1.0f - d);
}

static void draw_top(void)
{
	if (s_page == P_FLASH) {
		if (!s_numNights) {
			words("No nights remembered yet.", TOP_W / 2, 110, 0.6f, ui_col(ui.text, 1), C2D_AlignCenter);
			return;
		}
		if (s_picLoaded) {
			// The photo, big and a little wrong: a hue that drifts, a slow sway, a flicker as it changes.
			C2D_Image img = { &s_picTex, &s_picSub };
			float h = s_t * 0.6f;
			u32 tint = C2D_Color32f(0.6f + 0.4f * sinf(h), 0.6f + 0.4f * sinf(h + 2.1f), 0.6f + 0.4f * sinf(h + 4.2f), 1.0f);
			C2D_ImageTint it;
			C2D_PlainImageTint(&it, tint, 0.28f + (s_nightT < 0.15f ? 0.5f : 0.0f));
			float sway = 0.025f * sinf(s_t * 0.7f);
			C2D_DrawImageAtRotated(img, TOP_W / 2, 118, 0.5f, sway, &it, 3.0f, 3.0f);
		}
		char line[48];
		snprintf(line, sizeof(line), "Night %d", s_nights[s_night]);
		words(line, TOP_W / 2, 4, 0.7f, ui_col(ui.text, 1), C2D_AlignCenter);
		if (s_picLoaded) words(mood_words(s_picMood), TOP_W / 2, 214, 0.5f, ui_col(ui.dim, 1), C2D_AlignCenter);
		return;
	}
	if (s_vid.file) {   // the clip, filling the screen, darkened behind the words (not while you watch one)
		float s = fmaxf((float)TOP_W / s_vid.w, (float)TOP_H / s_vid.h);
		C2D_ImageTint it;
		C2D_PlainImageTint(&it, C2D_Color32(0, 0, 0, 255), s_watching ? 0.0f : 0.35f);
		C2D_DrawImageAt(s_vid.img, (TOP_W - s_vid.w * s) / 2, (TOP_H - s_vid.h * s) / 2, 0.5f, &it, s, s);
	}
	if (s_watching) return;
	float drift = fmaxf(0.0f, sinf(s_t * 0.35f)) * 0.6f;   // the title comes apart now and then
	ui_drift_text(s_buf, "I Just Hit My Head", TOP_W / 2, 26, 1.1f, ui_col(ui.text, 1), drift * drift, s_t);
	if (s_page == P_SETTINGS) {
		// How the dark will look: a ramp of greys, brightened as the world would be.
		const int n = 16;
		float w = 320.0f / n;
		for (int i = 0; i < n; i++) {
			float c = brightened(i / (float)(n - 1) * 0.6f);   // the darker part, where it matters
			C2D_DrawRectSolid(40 + i * w, 196, 0.5f, w + 0.5f, 22, C2D_Color32f(c, c, c, 1.0f));
		}
		words("dark places will look like this", TOP_W / 2, 178, 0.45f, ui_col(ui.text, 1), C2D_AlignCenter);
	}
}

void menu_draw(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom)
{
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C2D_TextBufClear(s_buf);
	for (int eye = 0; eye < (osGet3DSliderState() > 0.0f ? 2 : 1); eye++) {
		C3D_RenderTarget* target = eye ? top_right : top_left;
		C2D_TargetClear(target, C2D_Color32(0x08, 0x06, 0x10, 0xFF));
		C2D_SceneBegin(target);
		draw_top();
		C2D_Flush();
	}

	C2D_TargetClear(bottom, ui_col(ui.bg_bottom, 1));
	C2D_SceneBegin(bottom);
	ui_background(BOTTOM_W, BOTTOM_H, s_t);
	u32 white = ui_col(ui.text, 1), dim = ui_col(ui.dim, 1);
	static const char* const TITLES[] = { "", "Saves", "", "Mood chart", "Flashbacks", "Clips seen", "Settings", "Delete?" };
	char title[32];
	snprintf(title, sizeof(title), "%s", TITLES[s_page]);
	if (s_page == P_SLOT || s_page == P_CHART) snprintf(title, sizeof(title), "Save %d", s_slot);
	if (title[0]) words(title, BOTTOM_W / 2, 6, 0.6f, white, C2D_AlignCenter);

	if (s_page == P_CHART) {
		ui_panel(BOTTOM_W / 2 - 100, 30, 200, 180, s_t, 1.3f);
		hud_chart(BOTTOM_W / 2, 120, 150, s_t);
		words("\xEE\x80\x81 back", BOTTOM_W / 2, BOTTOM_H - 20, 0.45f, dim, C2D_AlignCenter);
		return;
	}
	if (s_page == P_FLASH) {
		char line[48];
		if (s_numNights) snprintf(line, sizeof(line), "%d of %d", s_night + 1, s_numNights);
		else snprintf(line, sizeof(line), "Nothing yet: sleep a night first.");
		words(line, BOTTOM_W / 2, 100, 0.6f, white, C2D_AlignCenter);
		words("< > look through   \xEE\x80\x81 back", BOTTOM_W / 2, BOTTOM_H - 20, 0.45f, dim, C2D_AlignCenter);
		return;
	}

	float rowh = s_page == P_SETTINGS ? 17.0f : 24.0f;
	float top = s_page == P_TITLE ? 70.0f : 30.0f;
	float h = s_n * rowh + 12;
	ui_panel(24, top - 6, BOTTOM_W - 48, h, s_t, 2.1f);
	for (int i = 0; i < s_n; i++) {
		const Item* it = &s_items[i];
		float y = top + i * rowh;
		bool on = i == s_sel;
		float sz = s_page == P_SETTINGS ? 0.48f : 0.58f;
		if (on) C2D_DrawRectSolid(30, y - 1, 0.5f, BOTTOM_W - 60, rowh - 2, ui_col(ui.edge, 0.35f));
		words(it->label, 40, y, sz, on ? white : dim, 0);
		if (it->value[0]) {
			char v[32];
			if (s_page == P_SETTINGS && on) snprintf(v, sizeof(v), "< %s >", it->value);
			else snprintf(v, sizeof(v), "%s", it->value);
			words(v, BOTTOM_W - 40, y, sz, on ? white : dim, C2D_AlignRight);
		}
	}
	if (!s_n) words(s_page == P_CLIPS ? "No clips seen yet." : "", BOTTOM_W / 2, 100, 0.55f, dim, C2D_AlignCenter);
	const char* keys = s_page == P_TITLE ? "\xEE\x80\x80 choose" :
	                   s_page == P_SETTINGS ? "< > change   \xEE\x80\x81 back" :
	                   s_page == P_CLIPS ? "\xEE\x80\x80 watch   \xEE\x80\x81 back" : "\xEE\x80\x80 choose   \xEE\x80\x81 back";
	words(keys, BOTTOM_W / 2, BOTTOM_H - 20, 0.45f, dim, C2D_AlignCenter);
	if (s_page == P_DELETE) {
		char line[64];
		snprintf(line, sizeof(line), "Save %d's nights, chart and flashbacks go.", s_slot);
		words(line, BOTTOM_W / 2, 140, 0.45f, ui_col(0xFFD85A, 1), C2D_AlignCenter);
	}
	if (save_failed()) words("Couldn't write to the SD card.", BOTTOM_W / 2, BOTTOM_H - 36, 0.42f, ui_col(0xFFD85A, 1), C2D_AlignCenter);
}

void menu_exit(void)
{
	video_close(&s_vid);
	if (s_picOk) C3D_TexDelete(&s_picTex);
	if (s_buf) C2D_TextBufDelete(s_buf);
	s_buf = NULL;
}
