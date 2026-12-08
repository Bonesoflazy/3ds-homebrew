// citro2d: the crosshair, hotbar, hearts and air over the world (top screen); the bottom screen's status page,
// death panel, and the helpers ui.c uses to draw stacks and text.
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"

static C2D_TextBuf s_buf;
static char s_msg[96];
static float s_msgTime;
static int s_lastSel = -1;
static float s_nameTime;

// Pictures in ui.t3x, by name (romfs:/gfx/ui.txt lists them in the sheet's order).
static int s_heartFull = -1, s_heartHalf = -1, s_heartEmpty = -1, s_bubble = -1;
static int ui_index(const char* name)
{
	char* buf = text_read("romfs:/gfx/ui.txt");
	if (!buf) return -1;
	char* cur = text_body(buf);
	char* line;
	int i = 0, found = -1;
	while ((line = text_next_line(&cur))) {
		if (!strcmp(text_skip_ws(line), name)) { found = i; break; }
		i++;
	}
	free(buf);
	return found;
}

// Recent pickups ("+3 Coal"), shown above the hotbar.
#define PICKUPS 4
static struct { int id, count; float time; } s_pick[PICKUPS];

void hud_init(void)
{
	s_buf = C2D_TextBufNew(4096);
	s_heartFull = ui_index("heart_full");
	s_heartHalf = ui_index("heart_half");
	s_heartEmpty = ui_index("heart_empty");
	s_bubble = ui_index("bubble");
}
void hud_exit(void) { C2D_TextBufDelete(s_buf); }

void hud_message(const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(s_msg, sizeof(s_msg), fmt, ap);
	va_end(ap);
	s_msgTime = 4.0f;
}

void hud_pickup(int id, int count)
{
	for (int i = 0; i < PICKUPS; i++)                     // the same thing again: add to its line
		if (s_pick[i].time > 0 && s_pick[i].id == id) { s_pick[i].count += count; s_pick[i].time = 3.0f; return; }
	for (int i = PICKUPS - 1; i > 0; i--) s_pick[i] = s_pick[i - 1];
	s_pick[0].id = id; s_pick[0].count = count; s_pick[0].time = 3.0f;
}

// After 3D drawing: citro2d's own state, plus what C2D_Prepare leaves alone (blending, alpha test, texture
// stages 1-5), and no depth test (the world's depth is still in the buffer).
void hud_prepare_2d(void)
{
	C2D_Prepare();
	for (int i = 1; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_CullFace(GPU_CULL_NONE);
}

void hud_text(float x, float y, float size, u32 colour, int flags, const char* fmt, ...)
{
	char s[160];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(s, sizeof(s), fmt, ap);
	va_end(ap);
	C2D_Text t;
	C2D_TextParse(&t, s_buf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0.5f, size, size, colour);
}

static void shadow_text(float x, float y, float size, u32 colour, int flags, const char* s)
{
	hud_text(x + 1, y + 1, size, C2D_Color32(0, 0, 0, (colour >> 24) * 160 / 255), flags, "%s", s);
	hud_text(x, y, size, colour, flags, "%s", s);
}

static void ui_pic(int index, float x, float y, float scale)
{
	if (index < 0) return;
	C2D_Image img = C2D_SpriteSheetGetImage(ui_sheet, index);
	C2D_DrawImageAt(img, x, y, 0.5f, NULL, scale, scale);
}

void hud_draw_stack(const Stack* s, float x, float y, float size)
{
	if (stack_empty(s)) return;
	const ItemDef* it = &items[s->id];
	C2D_Image img;
	if (render_block_image(it->tex, &img)) C2D_DrawImageAt(img, x, y, 0.5f, NULL, size / 16.0f, size / 16.0f);
	if (it->uses && s->used) {                       // wear: a bar from green to red
		float left = 1.0f - (float)s->used / it->uses;
		u8 r = (u8)(255 * (1 - left)), g = (u8)(255 * left);
		C2D_DrawRectSolid(x + 1, y + size - 3, 0.5f, size - 2, 2, C2D_Color32(0, 0, 0, 255));
		C2D_DrawRectSolid(x + 1, y + size - 3, 0.5f, (size - 2) * left, 1, C2D_Color32(r, g, 0, 255));
	}
	if (s->count > 1) {
		char n[8];
		snprintf(n, sizeof(n), "%d", s->count);
		shadow_text(x + size + 1, y + size - 10, 0.4f, C2D_Color32(255, 255, 255, 255), C2D_AlignRight, n);
	}
}

// ---- top screen ------------------------------------------------------------------------------------------
void hud_draw_top(C3D_RenderTarget* t, float eye_offset)
{
	C2D_SceneBegin(t);
	if (!player.spawned) return;
	const float half = eye_offset * 0.5f;

	// Hurt: a red flash; burning: an orange glow from below.
	if (player.hurt > 0) C2D_DrawRectSolid(0, 0, 0.5f, 400, 240, C2D_Color32(200, 0, 0, (u8)(player.hurt * 9)));
	if (player.fire > 0) {
		u32 a = C2D_Color32(255, 120, 20, 110), b = C2D_Color32(255, 120, 20, 0);
		C2D_DrawRectangle(0, 120, 0.5f, 400, 120, b, b, a, a);
	}
	if (player.sleep > 0) {                                     // falling asleep, and waking
		float a = player.sleep < 1.5f ? player.sleep / 1.5f : (3.0f - player.sleep) / 1.5f;
		C2D_DrawRectSolid(0, 0, 0.5f, 400, 240, C2D_Color32(4, 4, 12, (u8)(255 * (a < 0 ? 0 : a > 1 ? 1 : a))));
		return;
	}
	if (player.dead) {
		C2D_DrawRectSolid(0, 0, 0.5f, 400, 240, C2D_Color32(60, 0, 0, 160));
		shadow_text(200 + half, 80, 1.0f, C2D_Color32(255, 230, 230, 255), C2D_AlignCenter, "You died");
		if (player.death) shadow_text(200 + half, 118, 0.55f, C2D_Color32(255, 220, 220, 255), C2D_AlignCenter, player.death);
		shadow_text(200 + half, 150, 0.5f, C2D_Color32(230, 210, 210, 255), C2D_AlignCenter, "Press A or touch Wake up");
		return;
	}

	const float cx = 200 + eye_offset, cy = 120;
	// Crosshair: a small plus, light with a dark edge so it shows on snow and in caves.
	u32 dark = C2D_Color32(0, 0, 0, 140), light = C2D_Color32(240, 240, 240, 230);
	C2D_DrawRectSolid(cx - 6, cy - 1.5f, 0.5f, 12, 3, dark);
	C2D_DrawRectSolid(cx - 1.5f, cy - 6, 0.5f, 3, 12, dark);
	C2D_DrawRectSolid(cx - 5, cy - 0.5f, 0.5f, 10, 1, light);
	C2D_DrawRectSolid(cx - 0.5f, cy - 5, 0.5f, 1, 10, light);

	// Hotbar: 9 slots along the bottom.
	const float slot = 22, w = slot * 9 + 2, x0 = 200 - w / 2 + half, y0 = 240 - slot - 3;
	C2D_DrawRectSolid(x0, y0, 0.5f, w, slot + 2, C2D_Color32(20, 18, 24, 170));
	for (int i = 0; i < 9; i++) {
		float x = x0 + 1 + i * slot;
		C2D_DrawRectSolid(x + 1, y0 + 2, 0.5f, slot - 2, slot - 2, C2D_Color32(70, 66, 78, 150));
		hud_draw_stack(&player.inv[i], x + 3, y0 + 3, 16);
	}
	float sx = x0 + 1 + player.hotbar_sel * slot;
	u32 sel = C2D_Color32(250, 236, 190, 255);
	C2D_DrawRectSolid(sx - 1, y0 - 1, 0.5f, slot + 2, 2, sel);
	C2D_DrawRectSolid(sx - 1, y0 + slot + 1, 0.5f, slot + 2, 2, sel);
	C2D_DrawRectSolid(sx - 1, y0 - 1, 0.5f, 2, slot + 4, sel);
	C2D_DrawRectSolid(sx + slot - 1, y0 - 1, 0.5f, 2, slot + 4, sel);

	// Hearts above its left end, air bubbles above its right end while your head is under water.
	for (int i = 0; i < MAX_HEALTH / 2; i++) {
		int hp = player.health - i * 2;
		bool shake = player.health <= 4 && ((osGetTime() / 80 + i) & 1);   // low health: they tremble
		ui_pic(hp >= 2 ? s_heartFull : hp == 1 ? s_heartHalf : s_heartEmpty, x0 + 1 + i * 9, y0 - 11 + (shake ? 1 : 0), 1.0f);
	}
	if (player.head_in_water) {
		int bubbles = (player.air * 10 + MAX_AIR - 1) / MAX_AIR;
		for (int i = 0; i < bubbles; i++) ui_pic(s_bubble, x0 + w - 10 - i * 9, y0 - 11, 1.0f);
	}

	// What's in your hand, for a moment after choosing it; recent pickups above that.
	if (player.hotbar_sel != s_lastSel) { s_lastSel = player.hotbar_sel; s_nameTime = 2.0f; }
	const Stack* h = &player.inv[player.hotbar_sel];
	if (s_nameTime > 0 && h->count)
		shadow_text(200 + half, y0 - 28, 0.5f, C2D_Color32(255, 255, 255, (u8)(255 * clampf(s_nameTime, 0, 1))), C2D_AlignCenter, items[h->id].title);
	for (int i = 0; i < PICKUPS; i++) {
		if (s_pick[i].time <= 0) continue;
		char line[48];
		snprintf(line, sizeof(line), "+%d %s", s_pick[i].count, items[s_pick[i].id].title);
		shadow_text(6 + half, 6 + i * 14, 0.45f, C2D_Color32(240, 240, 220, (u8)(255 * clampf(s_pick[i].time, 0, 1))), 0, line);
	}
}

// ---- bottom screen ------------------------------------------------------------------------------------------
static float s_cpu, s_gpu;

void hud_draw_status(void)
{
	u32 dim = C2D_Color32(170, 166, 186, 255), bright = C2D_Color32(235, 232, 245, 255);
	C2D_DrawRectSolid(0, 0, 0.5f, 320, 22, C2D_Color32(44, 40, 54, 255));
	hud_text(8, 3, 0.6f, C2D_Color32(250, 236, 190, 255), 0, "Crappy Crafty");
	int h = (int)((world.time % DAY_TICKS + 6000) % DAY_TICKS * 24 / DAY_TICKS), m = (int)((world.time % 1000) * 60 / 1000);
	hud_text(312, 5, 0.45f, C2D_Color32(200, 196, 214, 255), C2D_AlignRight, "Day %d  %02d:%02d", (int)(world.time / DAY_TICKS) + 1, h, m);

	if (!player.spawned || !world_ready_at((int)floor(player.x), (int)floor(player.z))) {
		int loaded, lit, meshed, queued;
		int total = world_stats(&loaded, &lit, &meshed, &queued);
		hud_text(160, 90, 0.7f, bright, C2D_AlignCenter, "Shaping the world...");
		hud_text(160, 116, 0.5f, dim, C2D_AlignCenter, "%d / %d chunks", lit, total);
	} else {
		static const char* dirs[4] = { "north", "east", "south", "west" };
		int dir = (int)floorf(player.yaw / ((float)M_PI / 2) + 0.5f) & 3;
		hud_text(10, 30, 0.5f, bright, 0, "x %.1f   y %.1f   z %.1f   facing %s", player.x, player.y, player.z, dirs[dir]);
		if (player.has_target) {
			u8 id = world_block(player.tx, player.ty, player.tz);
			hud_text(10, 48, 0.5f, dim, 0, "Looking at: %s", blocks[id].title);
			if (player.break_progress > 0)
				hud_text(310, 48, 0.5f, C2D_Color32(255, 220, 150, 255), C2D_AlignRight, "digging %d%%", (int)(player.break_progress * 100));
		}
		const Stack* held = &player.inv[player.hotbar_sel];
		if (held->count) {
			const ItemDef* it = &items[held->id];
			if (it->uses) hud_text(10, 66, 0.45f, dim, 0, "In hand: %s (%d uses left)", it->title, it->uses - held->used);
			else hud_text(10, 66, 0.45f, dim, 0, "In hand: %s x%d", it->title, held->count);
		} else hud_text(10, 66, 0.45f, dim, 0, "In hand: nothing");
		int loaded, lit, meshed, queued;
		int total = world_stats(&loaded, &lit, &meshed, &queued);
		hud_text(10, 84, 0.4f, C2D_Color32(130, 126, 146, 255), 0, "chunks %d/%d   sections drawn %d   jobs %d   saving %d",
		         lit, total, render_drawn_sections, queued, save_queue_len());
	}
	hud_text(10, 146, 0.42f, dim, 0, "Circle Pad: move     A B X Y: look (or drag here)");
	hud_text(10, 160, 0.42f, dim, 0, "hold R: dig     L: place, open, eat, till, sleep");
	hud_text(10, 174, 0.42f, dim, 0, "D-pad up: jump    down: sneak    left/right: hotbar");
	hud_text(10, 188, 0.42f, dim, 0, "SELECT: inventory and crafting    START: save, to the title");
	if (s_msgTime > 0) hud_text(160, 116, 0.5f, C2D_Color32(255, 220, 150, 255), C2D_AlignCenter, "%s", s_msg);
	hud_text(10, 222, 0.4f, C2D_Color32(120, 116, 136, 255), 0, "CPU %.1f ms   GPU %.1f ms", s_cpu, s_gpu);
}

// The death panel: one big button.
#define WAKE_X 90
#define WAKE_Y 100
#define WAKE_W 140
#define WAKE_H 44
bool hud_wake_touched(int x, int y) { return x >= WAKE_X && x < WAKE_X + WAKE_W && y >= WAKE_Y && y < WAKE_Y + WAKE_H; }

static void draw_death_panel(void)
{
	hud_text(160, 50, 0.7f, C2D_Color32(255, 220, 220, 255), C2D_AlignCenter, "You died");
	C2D_DrawRectSolid(WAKE_X, WAKE_Y, 0.5f, WAKE_W, WAKE_H, C2D_Color32(120, 60, 60, 255));
	C2D_DrawRectSolid(WAKE_X + 2, WAKE_Y + 2, 0.5f, WAKE_W - 4, WAKE_H - 4, C2D_Color32(170, 90, 80, 255));
	hud_text(160, WAKE_Y + 12, 0.65f, C2D_Color32(255, 245, 235, 255), C2D_AlignCenter, "Wake up");
	hud_text(160, 160, 0.45f, C2D_Color32(200, 180, 180, 255), C2D_AlignCenter, "What you carried lies where you fell.");
}

// The bottom screen with no window open: the map, or the status and help page ("i" on the map).
enum { PAGE_MAP, PAGE_INFO };
static int s_page = PAGE_MAP;
#define INFO_BTN_X 254
#define INFO_BTN_Y 214
#define INFO_BTN_W 60
#define INFO_BTN_H 22
static void info_button(void)
{
	C2D_DrawRectSolid(INFO_BTN_X, INFO_BTN_Y, 0.5f, INFO_BTN_W, INFO_BTN_H, C2D_Color32(18, 17, 24, 255));
	C2D_DrawRectSolid(INFO_BTN_X + 1, INFO_BTN_Y + 1, 0.5f, INFO_BTN_W - 2, INFO_BTN_H - 2, C2D_Color32(60, 56, 76, 255));
	hud_text(INFO_BTN_X + INFO_BTN_W / 2, INFO_BTN_Y + 4, 0.45f, C2D_Color32(235, 232, 245, 255), C2D_AlignCenter, "Map");
}

void hud_draw_bottom(float cpu_ms, float gpu_ms)
{
	static u64 last;
	u64 now = osGetTime();
	float dt = last ? (now - last) / 1000.0f : 0;
	last = now;
	s_nameTime -= dt;
	s_msgTime -= dt;
	for (int i = 0; i < PICKUPS; i++) s_pick[i].time -= dt;
	s_cpu = cpu_ms; s_gpu = gpu_ms;

	C2D_TargetClear(bottom, C2D_Color32(28, 26, 34, 255));
	C2D_SceneBegin(bottom);
	if (player.dead) draw_death_panel();
	else if (ui_mode() != UI_NONE) {
		ui_draw();
		if (s_msgTime > 0) hud_text(160, 224, 0.45f, C2D_Color32(255, 220, 150, 255), C2D_AlignCenter, "%s", s_msg);
	} else if (s_page == PAGE_MAP && player.spawned && world_ready_at((int)floor(player.x), (int)floor(player.z))) {
		map_draw();
		if (s_msgTime > 0) hud_text(160, 190, 0.5f, C2D_Color32(255, 220, 150, 255), C2D_AlignCenter, "%s", s_msg);
	} else {
		hud_draw_status();
		if (s_page == PAGE_INFO) info_button();
	}
	C2D_TextBufClear(s_buf);
}

bool hud_bottom_button_at(int x, int y)
{
	if (player.dead || ui_mode() != UI_NONE) return false;
	if (s_page == PAGE_MAP) return map_button_at(x, y) >= 0;
	return x >= INFO_BTN_X - 2 && x < INFO_BTN_X + INFO_BTN_W + 2 && y >= INFO_BTN_Y - 4 && y < INFO_BTN_Y + INFO_BTN_H + 4;
}

void hud_bottom_tap(int x, int y)
{
	if (!hud_bottom_button_at(x, y)) return;
	if (s_page == PAGE_INFO) { s_page = PAGE_MAP; return; }
	int b = map_button_at(x, y);
	if (b == 0) map_zoom(-1);
	else if (b == 1) map_zoom(1);
	else if (b == 2) s_page = PAGE_INFO;
}
