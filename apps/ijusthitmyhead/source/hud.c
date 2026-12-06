// Bottom screen while dreaming: the day and dream name, the heart monitor on the left, the mood chart on the right with
// today's point drifting as you go (SELECT switches it to a minimap, a building aid), any problems found in the dream
// file, the controls, and GPU timings. Also the wake-up screens between days (the full-size chart).
#include <stdio.h>
#include <math.h>
#include "game.h"

#define AREA_Y      30      // the area under the title
#define AREA_H      150
#define CHART_SIZE  140     // the wake screen's chart, in pixels
#define CHART_DAYS  30      // how many past days the chart shows

// While dreaming the area is split: the heart monitor on the left, a smaller chart (or the minimap) on the right.
#define MON_X       8
#define MON_W       (HEART_TRACE_W + 8)
#define MON_TRACE_Y 68      // the trace's box
#define MON_TRACE_H 100
#define MON_GAP     6       // blank columns ahead of the sweep
#define SIDE_X      160     // the right-hand area
#define SIDE_W      (BOTTOM_W - SIDE_X - 4)
#define SMALL_CHART 100
#define SMALL_CX    238
#define SMALL_CY    (AREA_Y + 82)

#define COL_BG      C2D_Color32(0x16, 0x11, 0x22, 0xFF)
#define COL_WHITE   C2D_Color32(0xF4, 0xEE, 0xFF, 0xFF)
#define COL_DIM     C2D_Color32(0x9C, 0x92, 0xB8, 0xFF)
#define COL_YELLOW  C2D_Color32(0xFF, 0xD8, 0x5A, 0xFF)
#define COL_YOU     C2D_Color32(0xFF, 0x6A, 0x8A, 0xFF)
#define COL_HEART   C2D_Color32(0xFF, 0x4E, 0x6E, 0xFF)

static C2D_TextBuf s_buf;

void hud_init(void) { s_buf = C2D_TextBufNew(2048); }
void hud_exit(void) { C2D_TextBufDelete(s_buf); }

static void text(const char* s, float x, float y, float size, u32 color, u32 flags)
{
	C2D_Text t;
	C2D_TextParse(&t, s_buf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0.5f, size, size, color);
}

// C2D_Prepare doesn't touch blending or the alpha test, and the 3D world changes both: put back the normal
// see-through blending that text edges need.
static void prepare_2d(void)
{
	C2D_Prepare();
	for (int i = 1; i < 4; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C2D_TextBufClear(s_buf);
}

// ---- mood chart -------------------------------------------------------------------------------

static void chart_pos(float cx, float cy, float size, MoodPoint m, float* x, float* y)
{
	*x = cx + m.calm / MOOD_MAX * size / 2;
	*y = cy - m.bright / MOOD_MAX * size / 2;
}

// The chart centred on (cx, cy): calm to the right, uneasy to the left, bright up, dark down. Past days are joined
// by a faint line, older ones dimmer. `live` (if not NULL) is today's point so far, drawn pulsing; `newest` lights up
// the last recorded day instead (the wake-up screen).
static void draw_chart(float cx, float cy, float size, const MoodPoint* live, bool newest, float t)
{
	float h = size / 2;
	C2D_DrawRectSolid(cx - h, cy - h, 0.5f, size, size, C2D_Color32(0x22, 0x1A, 0x34, 0xFF));
	u32 grid = C2D_Color32(0x34, 0x2A, 0x4C, 0xFF), axis = C2D_Color32(0x55, 0x48, 0x78, 0xFF);
	for (int i = 1; i < 4; i++) {
		if (i == 2) continue;
		float o = -h + size * i / 4;
		C2D_DrawRectSolid(cx + o, cy - h, 0.5f, 1, size, grid);
		C2D_DrawRectSolid(cx - h, cy + o, 0.5f, size, 1, grid);
	}
	C2D_DrawRectSolid(cx, cy - h, 0.5f, 1, size, axis);
	C2D_DrawRectSolid(cx - h, cy, 0.5f, size, 1, axis);

	text("calm",   cx + h + 4, cy - 6, 0.4f, COL_DIM, 0);
	text("uneasy", cx - h - 4, cy - 6, 0.4f, COL_DIM, C2D_AlignRight);
	text("bright", cx, cy - h - 13, 0.4f, COL_DIM, C2D_AlignCenter);
	text("dark",   cx, cy + h + 1, 0.4f, COL_DIM, C2D_AlignCenter);

	const MoodPoint* days;
	int n = day_history(&days);
	int first = n > CHART_DAYS ? n - CHART_DAYS : 0;
	float px = 0, py = 0;
	for (int i = first; i < n; i++) {
		float x, y;
		chart_pos(cx, cy, size, days[i], &x, &y);
		float age = (float)(n - 1 - i) / CHART_DAYS;          // 0 = newest
		int v = 230 - (int)(age * 150);
		u32 col = C2D_Color32(v, v * 9 / 10, 255 * v / 230, 0xFF);
		if (i > first) C2D_DrawLine(px, py, C2D_Color32(0x80, 0x70, 0xA8, 0x90), x, y, C2D_Color32(0x80, 0x70, 0xA8, 0x90), 1.0f, 0.5f);
		bool lit = newest && i == n - 1;
		float s = lit ? 6.0f + 1.5f * sinf(t * 5) : 3.0f;
		C2D_DrawRectSolid(x - s / 2, y - s / 2, 0.6f, s, s, lit ? COL_YELLOW : col);
		px = x; py = y;
	}
	if (live) {
		float x, y;
		chart_pos(cx, cy, size, *live, &x, &y);
		if (n > first) C2D_DrawLine(px, py, C2D_Color32(0xFF, 0x6A, 0x8A, 0x60), x, y, C2D_Color32(0xFF, 0x6A, 0x8A, 0x60), 1.0f, 0.5f);
		float s = 5.0f + 1.0f * sinf(t * 4);
		C2D_DrawRectSolid(x - s / 2, y - s / 2, 0.65f, s, s, COL_YOU);
	}
}

// ---- minimap ----------------------------------------------------------------------------------

static u32 cell_color(const Dream* d, const TileDef* t)
{
	// Brighter = higher. Cells with a ceiling get a warmer tint.
	float span = d->max_h - d->min_h;
	float k = span > 0.01f ? (t->height - d->min_h) / span : 0.5f;
	int v = 70 + (int)(k * 150);
	if (t->has_ceiling) return C2D_Color32(v, v * 3 / 4, v / 2, 0xFF);
	return C2D_Color32(v * 3 / 4, v * 2 / 3, v, 0xFF);
}

// The dream's map fitted into the box (ax, ay, aw, ah).
static void draw_minimap(const Dream* d, const Player* p, float ax, float ay, float aw, float ah)
{
	float cs = fminf(aw / d->w, ah / d->h);
	if (cs > 10.0f) cs = 10.0f;
	float ox = ax + (aw - cs * d->w) / 2, oy = ay + (ah - cs * d->h) / 2;
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			const TileDef* t = dream_tile(d, x, z);
			if (t) C2D_DrawRectSolid(ox + x * cs, oy + z * cs, 0.5f, cs, cs, cell_color(d, t));
		}
	// Objects: small pale dots.
	float dot = fmaxf(cs * 0.4f, 2.0f);
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		C2D_DrawRectSolid(ox + o->x * cs - dot / 2, oy + o->z * cs - dot / 2, 0.55f, dot, dot, C2D_Color32(0xE8, 0xE0, 0xF8, 0xFF));
	}
	// You: a small arrow pointing where you face.
	float px = ox + p->x * cs, pz = oy + p->z * cs, r = fmaxf(cs * 0.9f, 4.0f);
	float s = sinf(p->yaw), c = cosf(p->yaw);
	C2D_DrawTriangle(px + s * r, pz - c * r, COL_YOU,
	                 px - s * r * 0.6f + c * r * 0.6f, pz + c * r * 0.6f + s * r * 0.6f, COL_YOU,
	                 px - s * r * 0.6f - c * r * 0.6f, pz + c * r * 0.6f - s * r * 0.6f, COL_YOU, 0.6f);
}

// ---- heart monitor ----------------------------------------------------------------------------

// A heart about 2s wide, centred on (x, y).
static void draw_heart(float x, float y, float s, u32 col)
{
	C2D_DrawCircleSolid(x - s * 0.5f, y - s * 0.25f, 0.6f, s * 0.55f, col);
	C2D_DrawCircleSolid(x + s * 0.5f, y - s * 0.25f, 0.6f, s * 0.55f, col);
	C2D_DrawTriangle(x - s * 1.02f, y - s * 0.05f, col, x + s * 1.02f, y - s * 0.05f, col, x, y + s * 1.1f, col, 0.6f);
}

static void draw_monitor(void)
{
	// The heart (throbbing on each beat) and the rate.
	float pulse = heart_pulse();
	int bpm = heart_bpm();
	draw_heart(MON_X + 14, AREA_Y + 20, 7.0f + 2.5f * pulse, COL_HEART);
	char num[8];
	snprintf(num, sizeof(num), "%d", bpm);
	text(num, MON_X + 76, AREA_Y + 4, 1.0f, bpm >= 110 ? COL_HEART : COL_WHITE, C2D_AlignRight);
	text("bpm", MON_X + 80, AREA_Y + 18, 0.45f, COL_DIM, 0);

	// The trace: a dark green screen with a faint grid; the line sweeps left to right, newest brightest, with a
	// small gap ahead of it where the old trace has been wiped.
	float x0 = MON_X, y0 = MON_TRACE_Y;
	C2D_DrawRectSolid(x0, y0, 0.5f, MON_W, MON_TRACE_H, C2D_Color32(0x08, 0x16, 0x10, 0xFF));
	u32 grid = C2D_Color32(0x12, 0x2C, 0x20, 0xFF);
	for (int gx = 20; gx < MON_W; gx += 20) C2D_DrawRectSolid(x0 + gx, y0, 0.5f, 1, MON_TRACE_H, grid);
	for (int gy = 20; gy < MON_TRACE_H; gy += 20) C2D_DrawRectSolid(x0, y0 + gy, 0.5f, MON_W, 1, grid);

	int head;
	const float* tr = heart_trace(&head);
	float base = y0 + MON_TRACE_H * 0.64f, amp = MON_TRACE_H * 0.5f, left = x0 + 4;
	for (int c = 0; c + 1 < HEART_TRACE_W; c++) {
		int age  = (head - 1 - c + HEART_TRACE_W) % HEART_TRACE_W;      // 0 = just written
		int age1 = (head - 2 - c + HEART_TRACE_W) % HEART_TRACE_W;      // column c + 1
		if (age >= HEART_TRACE_W - MON_GAP || age1 >= HEART_TRACE_W - MON_GAP || age1 > age) continue;
		int a = 255 - age * 170 / HEART_TRACE_W;
		u32 col = C2D_Color32(0x6C, 0xFF, 0xA8, a);
		C2D_DrawLine(left + c, base - tr[c] * amp, col, left + c + 1, base - tr[c + 1] * amp, col, 1.5f, 0.55f);
	}
	// A bright dot where the sweep is.
	int last = (head - 1 + HEART_TRACE_W) % HEART_TRACE_W;
	C2D_DrawRectSolid(left + last - 1, base - tr[last] * amp - 1, 0.6f, 3, 3, C2D_Color32(0xD8, 0xFF, 0xE8, 0xFF));
}

// ---- screens ----------------------------------------------------------------------------------

void hud_draw(C3D_RenderTarget* bottom, const Dream* d, const Player* p, HudMode mode)
{
	prepare_2d();
	C2D_TargetClear(bottom, COL_BG);
	C2D_SceneBegin(bottom);

	char title[80];
	snprintf(title, sizeof(title), "Day %d  -  %s", day_number(), d->name);
	text(title, BOTTOM_W / 2, 6, 0.6f, COL_WHITE, C2D_AlignCenter);

	float t = osGetTime() / 1000.0f;
	draw_monitor();
	if (mode == HUD_MAP) draw_minimap(d, p, SIDE_X, AREA_Y + 4, SIDE_W, AREA_H - 8);
	else {
		MoodPoint live = day_live_point();
		draw_chart(SMALL_CX, SMALL_CY, SMALL_CHART, &live, false, t);
	}

	// Problems in the dream file, so they're easy to fix.
	float y = AREA_Y + AREA_H + 6;
	if (d->num_warnings) {
		char line[WARN_LEN + 24];
		int shown = d->num_warnings < 2 ? d->num_warnings : 2;
		for (int i = 0; i < shown; i++, y += 11) text(d->warnings[i], 6, y, 0.4f, COL_YELLOW, 0);
		int more = d->num_warnings - shown + d->more_warnings;
		if (more) { snprintf(line, sizeof(line), "...and %d more", more); text(line, 6, y, 0.4f, COL_YELLOW, 0); }
	} else {
		text("L/R sidestep   B run   SELECT map/chart   START quit", BOTTOM_W / 2, y + 8, 0.42f, COL_DIM, C2D_AlignCenter);
	}

	char perf[48];
	snprintf(perf, sizeof(perf), "GPU %.1f ms  CPU %.1f ms", C3D_GetDrawingTime(), C3D_GetProcessingTime());
	text(perf, BOTTOM_W - 4, BOTTOM_H - 13, 0.38f, COL_DIM, C2D_AlignRight);
}

void hud_draw_wake(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom, float t)
{
	prepare_2d();

	// Top screen (both eyes, flat): the day that just ended and the wake line, fading up.
	float a = fminf(t / 1.2f, 1.0f);
	u8 alpha = (u8)(a * 255);
	char day[24];
	snprintf(day, sizeof(day), "Day %d", day_number() - 1);
	for (int eye = 0; eye < 2; eye++) {
		C3D_RenderTarget* target = eye ? top_right : top_left;
		if (eye && osGet3DSliderState() <= 0.0f) break;
		C2D_TargetClear(target, C2D_Color32(0x08, 0x06, 0x0C, 0xFF));
		C2D_SceneBegin(target);
		text(day, TOP_W / 2, 78, 1.1f, C2D_Color32(0xF4, 0xEE, 0xFF, alpha), C2D_AlignCenter);
		C2D_Text line;
		C2D_TextParse(&line, s_buf, day_wake_line());
		C2D_TextOptimize(&line);
		C2D_DrawText(&line, C2D_WithColor | C2D_AlignCenter | C2D_WordWrap, TOP_W / 2, 130, 0.5f, 0.6f, 0.6f,
		             C2D_Color32(0xB8, 0xAE, 0xD0, alpha), 340.0f);
	}

	C2D_TargetClear(bottom, COL_BG);
	C2D_SceneBegin(bottom);
	text("Your chart", BOTTOM_W / 2, 6, 0.6f, COL_WHITE, C2D_AlignCenter);
	draw_chart(BOTTOM_W / 2, AREA_Y + AREA_H / 2 + 4, CHART_SIZE, NULL, true, t);
	if (day_save_failed()) text("Couldn't save the chart to the SD card.", BOTTOM_W / 2, AREA_Y + AREA_H + 8, 0.42f, COL_YELLOW, C2D_AlignCenter);
	if (t > 1.0f) text("A: sleep again      START: quit", BOTTOM_W / 2, BOTTOM_H - 24, 0.5f, COL_WHITE, C2D_AlignCenter);
}
