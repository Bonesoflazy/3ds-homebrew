// Bottom screen while dreaming: the day and dream name, the heart monitor on the left, the mood chart on the right with
// today's point drifting as you go (SELECT switches it to a minimap, a building aid), any problems found in the dream
// file, the controls, and GPU timings. Also the wake-up screens between days (the full-size chart, and a faded
// photograph of your last view). The look (colours, words, the waving panels, the eye, the halo) comes from ui.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

#define COL_WHITE   ui_col(ui.text, 1)
#define COL_DIM     ui_col(ui.dim, 1)
#define COL_YELLOW  C2D_Color32(0xFF, 0xD8, 0x5A, 0xFF)
#define COL_YOU     C2D_Color32(0xFF, 0x6A, 0x8A, 0xFF)
#define COL_HEART   ui_col(ui.heart, 1)
#define WAKE_BG     0x08060C

#define DRIFT_TIME  3.5f    // how long the title drifts apart

static C2D_TextBuf s_buf;
static u64 s_fpsStart;                     // the fps counter (ui.txt readout = fps): when this count began,
static int s_fpsFrames, s_fpsShown;        // frames since, and the number shown
static float s_driftAt = -100.0f, s_nextDrift = 20.0f;

// Parsed text kept from frame to frame (2026-12-09: the bottom screen took about 3.3 ms of CPU on the user's 3DS, and
// it parsed every line anew each frame, looking each letter up in the system font). A line is parsed again only
// when its words change (the bpm on each beat, the timings now and then). Each entry has its own buffer, so one can
// be replaced without touching the others; the least recently used goes.
#define TEXT_CACHE     24
#define TEXT_CACHE_LEN 96
typedef struct { char s[TEXT_CACHE_LEN]; C2D_TextBuf buf; C2D_Text t; u32 used; } CachedText;
static CachedText s_cache[TEXT_CACHE];
static u32 s_textClock;

const C2D_Text* hud_text(const char* s)
{
	CachedText* old = &s_cache[0];
	s_textClock++;
	for (int i = 0; i < TEXT_CACHE; i++) {
		CachedText* c = &s_cache[i];
		if (c->buf && !strcmp(c->s, s)) { c->used = s_textClock; return &c->t; }
		if (c->used < old->used) old = c;
	}
	if (!old->buf && !(old->buf = C2D_TextBufNew(TEXT_CACHE_LEN))) {   // no memory: parse it for this frame only
		static C2D_Text once;
		C2D_TextParse(&once, s_buf, s);
		C2D_TextOptimize(&once);
		return &once;
	}
	C2D_TextBufClear(old->buf);
	snprintf(old->s, sizeof(old->s), "%s", s);   // a longer line is cut (warnings are at most WARN_LEN 72)
	C2D_TextParse(&old->t, old->buf, old->s);
	C2D_TextOptimize(&old->t);
	old->used = s_textClock;
	return &old->t;
}

void hud_init(void) { s_buf = C2D_TextBufNew(2048); ui_init(); }
void hud_exit(void)
{
	C2D_TextBufDelete(s_buf);
	for (int i = 0; i < TEXT_CACHE; i++) if (s_cache[i].buf) C2D_TextBufDelete(s_cache[i].buf);
}

static void text(const char* s, float x, float y, float size, u32 color, u32 flags)
{
	C2D_DrawText(hud_text(s), C2D_WithColor | flags, x, y, 0.5f, size, size, color);
}

// C2D_Prepare doesn't touch blending or the alpha test, and the 3D world changes both: put back the normal
// see-through blending that text edges need.
void hud_prepare_2d(void)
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
// the last recorded day instead (the wake-up screen). The labels are tonight's words (ui.txt); `inside` puts the
// left and right ones inside the box, where the small chart has room for longer words.
static void draw_chart(float cx, float cy, float size, const MoodPoint* live, bool newest, float t, bool inside)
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

	if (inside) {
		text(ui_label(0), cx + h - 3, cy - 12, 0.38f, COL_DIM, C2D_AlignRight);
		text(ui_label(1), cx - h + 3, cy - 12, 0.38f, COL_DIM, 0);
	} else {
		text(ui_label(0), cx + h + 4, cy - 6, 0.4f, COL_DIM, 0);
		text(ui_label(1), cx - h - 4, cy - 6, 0.4f, COL_DIM, C2D_AlignRight);
	}
	text(ui_label(2), cx, cy - h - 13, 0.4f, COL_DIM, C2D_AlignCenter);
	text(ui_label(3), cx, cy + h + 1, 0.4f, COL_DIM, C2D_AlignCenter);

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

// With ui.txt `map_fog` (the user's request, 2026-12-09: "like how we cant see it all because of fog"), the map shows
// only what the fog lets you see from where you stand: whole up to the dream's fog start, fading out by its end.
// The fade is in MAP_FOG_STEPS steps so runs of cells can still be drawn as one rectangle. 0 = hidden.
#define MAP_FOG_STEPS 8
static int map_fog(const Dream* d, const Player* p, float x, float z)
{
	if (!ui.map_fog) return MAP_FOG_STEPS;
	float dist = sqrtf((x - p->x) * (x - p->x) + (z - p->z) * (z - p->z));
	float range = d->fog_end - d->fog_start;
	float a = range > 0.01f ? 1.0f - (dist - d->fog_start) / range : (dist <= d->fog_end ? 1.0f : 0.0f);
	if (a <= 0.0f) return 0;
	if (a >= 1.0f) return MAP_FOG_STEPS;
	return (int)(a * MAP_FOG_STEPS) + 1;
}

static u32 fogged(u32 col, int f)   // C2D_Color32 is 0xAABBGGRR
{
	return (col & 0x00FFFFFFu) | ((u32)(255 * f / MAP_FOG_STEPS) << 24);
}

// The dream's map fitted into the box (ax, ay, aw, ah).
static void draw_minimap(const Dream* d, const Player* p, float ax, float ay, float aw, float ah)
{
	float cs = fminf(aw / d->w, ah / d->h);
	if (cs > 10.0f) cs = 10.0f;
	float ox = ax + (aw - cs * d->w) / 2, oy = ay + (ah - cs * d->h) / 2;
	// With the fog on, only the square of cells the fog can reach is looked at (the user's Orchard has 1740 cells).
	int x0 = 0, z0 = 0, x1 = d->w, z1 = d->h;
	if (ui.map_fog) {
		x0 = (int)floorf(p->x - d->fog_end); x1 = (int)ceilf(p->x + d->fog_end);
		z0 = (int)floorf(p->z - d->fog_end); z1 = (int)ceilf(p->z + d->fog_end);
		if (x0 < 0) x0 = 0;
		if (z0 < 0) z0 = 0;
		if (x1 > d->w) x1 = d->w;
		if (z1 > d->h) z1 = d->h;
	}
	// Each row's runs of the same colour (and fog step) are one rectangle, so a big dream stays well inside
	// citro2d's C2D_DEFAULT_MAX_OBJECTS (4096 shapes a frame) along with up to a dot per cell for the objects.
	float dot = fmaxf(cs * 0.4f, 2.0f);
	u8 fog[MAP_MAX_W];
	for (int z = z0; z < z1; z++) {
		for (int x = x0; x < x1; x++)
			fog[x] = dream_tile(d, x, z) ? (u8)map_fog(d, p, x + 0.5f, z + 0.5f) : 0;
		for (int x = x0; x < x1; ) {
			int f = fog[x];
			if (!f) { x++; continue; }
			u32 col = cell_color(d, dream_tile(d, x, z));
			int xe = x + 1;
			while (xe < x1 && fog[xe] == f && cell_color(d, dream_tile(d, xe, z)) == col) xe++;
			C2D_DrawRectSolid(ox + x * cs, oy + z * cs, 0.5f, cs * (xe - x), cs, fogged(col, f));
			x = xe;
		}
		// Objects: small pale dots, faded like their cells (each stands on its cell's centre).
		for (int x = x0; x < x1; x++) {
			if (!fog[x] || !d->obj_at[z][x]) continue;
			const Object* o = &d->objects[d->obj_at[z][x] - 1];
			C2D_DrawRectSolid(ox + o->x * cs - dot / 2, oy + o->z * cs - dot / 2, 0.55f, dot, dot,
			                  fogged(C2D_Color32(0xE8, 0xE0, 0xF8, 0xFF), fog[x]));
		}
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

static void draw_monitor(float t)
{
	// The heart (throbbing on each beat), its halo, and the rate.
	float pulse = heart_pulse();
	int bpm = heart_bpm();
	draw_heart(MON_X + 14, AREA_Y + 22, 7.0f + 2.5f * pulse, COL_HEART);
	if (ui.halo_on) ui_halo(MON_X + 14, AREA_Y + 7, 7.5f, t);
	char num[8];
	snprintf(num, sizeof(num), "%d", bpm);
	text(num, MON_X + 76, AREA_Y + 4, 1.0f, bpm >= 110 ? COL_HEART : COL_WHITE, C2D_AlignRight);
	text(ui.bpm, MON_X + 80, AREA_Y + 18, 0.45f, COL_DIM, 0);

	// The trace: a dark green screen with a faint grid; the line sweeps left to right, newest brightest, with a
	// small gap ahead of it where the old trace has been wiped.
	float x0 = MON_X, y0 = MON_TRACE_Y;
	C2D_DrawRectSolid(x0, y0, 0.5f, MON_W, MON_TRACE_H, C2D_Color32(0x08, 0x16, 0x10, 0xFF));
	u32 grid = C2D_Color32(0x12, 0x2C, 0x20, 0xFF);
	for (int gx = 20; gx < MON_W; gx += 20) C2D_DrawRectSolid(x0 + gx, y0, 0.5f, 1, MON_TRACE_H, grid);
	for (int gy = 20; gy < MON_TRACE_H; gy += 20) C2D_DrawRectSolid(x0, y0 + gy, 0.5f, MON_W, 1, grid);

	int head;
	const float* tr = heart_trace(&head);
	const u8* marks;
	const float* lo = heart_trace_lower(&marks);
	float base = y0 + MON_TRACE_H * 0.64f, amp = MON_TRACE_H * 0.5f, left = x0 + 4;
	for (int c = 0; c + 1 < HEART_TRACE_W; c++) {
		int age  = (head - 1 - c + HEART_TRACE_W) % HEART_TRACE_W;      // 0 = just written
		int age1 = (head - 2 - c + HEART_TRACE_W) % HEART_TRACE_W;      // column c + 1
		if (age >= HEART_TRACE_W - MON_GAP || age1 >= HEART_TRACE_W - MON_GAP || age1 > age) continue;
		u32 col = ui_col(ui.trace, 1.0f - age * (170.0f / 255.0f) / HEART_TRACE_W);
		C2D_DrawLine(left + c, base - tr[c] * amp, col, left + c + 1, base - tr[c + 1] * amp, col, 1.5f, 0.55f);
		// A shape's second line, and its centre dot.
		if (!isnan(lo[c]) && !isnan(lo[c + 1]))
			C2D_DrawLine(left + c, base - lo[c] * amp, col, left + c + 1, base - lo[c + 1] * amp, col, 1.5f, 0.55f);
		if (marks[c] == HEART_MARK_PUPIL) C2D_DrawCircleSolid(left + c, base, 0.56f, 5.0f, col);
		else if (marks[c] == HEART_MARK_BLOOM) {
			C2D_DrawCircleSolid(left + c, base, 0.56f, 4.0f, col);
			C2D_DrawCircleSolid(left + c, base, 0.57f, 2.0f, C2D_Color32(0x08, 0x16, 0x10, 0xFF));
		}
	}
	// A bright dot where the sweep is.
	int last = (head - 1 + HEART_TRACE_W) % HEART_TRACE_W;
	C2D_DrawRectSolid(left + last - 1, base - tr[last] * amp - 1, 0.6f, 3, 3, C2D_Color32(0xD8, 0xFF, 0xE8, 0xFF));
}

// ---- screens ----------------------------------------------------------------------------------

void hud_draw(C3D_RenderTarget* bottom, const Dream* d, const Player* p, HudMode mode)
{
	hud_prepare_2d();
	C2D_TargetClear(bottom, ui_col(ui.bg_bottom, 1));
	C2D_SceneBegin(bottom);
	float t = (osGetTime() % 3600000ULL) / 1000.0f;
	u64 tick = svcGetSystemTick(), tick2;
	ui_background(BOTTOM_W, BOTTOM_H, t);
	ui_panel(MON_X - 5, AREA_Y - 2, MON_W + 10, AREA_H - 4, t, 0.0f);
	ui_panel(SIDE_X - 2, AREA_Y - 2, BOTTOM_W - SIDE_X - 1, AREA_H - 4, t, 2.7f);
	tick2 = svcGetSystemTick(); cpu_time(&cpu_split.back, tick2 - tick); tick = tick2;

	// The title drifts apart now and then (ui.txt "drift"), and settles back.
	if (ui.drift > 0.0f && (t > s_nextDrift || s_nextDrift - t > ui.drift * 2.0f)) {
		s_driftAt = t;
		s_nextDrift = t + ui.drift * (0.6f + 0.8f * rand() / (float)RAND_MAX);
	}
	float since = t - s_driftAt;
	float drift = since >= 0.0f && since < DRIFT_TIME ? sinf((float)M_PI * since / DRIFT_TIME) : 0.0f;
	char title[80];
	snprintf(title, sizeof(title), "Day %d  -  %s", day_number(), d->name);
	ui_drift_text(s_buf, title, BOTTOM_W / 2, 6, 0.6f, COL_WHITE, drift, t);
	tick2 = svcGetSystemTick(); cpu_time(&cpu_split.title, tick2 - tick); tick = tick2;

	draw_monitor(t);
	tick2 = svcGetSystemTick(); cpu_time(&cpu_split.heart, tick2 - tick); tick = tick2;
	if (mode == HUD_MAP) draw_minimap(d, p, SIDE_X, AREA_Y + 4, SIDE_W, AREA_H - 8);
	else {
		MoodPoint live = day_live_point();
		draw_chart(SMALL_CX, SMALL_CY, SMALL_CHART, &live, false, t, true);
	}
	tick2 = svcGetSystemTick(); cpu_time(&cpu_split.map, tick2 - tick); tick = tick2;
	if (ui.eye) ui_eye(17, BOTTOM_H - 13, 10.0f, p->yaw, t);
	tick2 = svcGetSystemTick(); cpu_time(&cpu_split.eye, tick2 - tick); tick = tick2;
	if (ui.timer_numbers) {   // the night's time left as numbers too (ui.txt)
		char left[16];
		int s = (int)ceilf(ui_sleep.left);
		snprintf(left, sizeof(left), "%d:%02d", s / 60, s % 60);
		text(left, 32, BOTTOM_H - 13, 0.38f, COL_DIM, 0);
	}

	// Problems in the dream file, so they're easy to fix.
	float y = AREA_Y + AREA_H + 6;
	if (d->num_warnings && ui.show_warnings) {
		char line[WARN_LEN + 24];
		int shown = d->num_warnings < 2 ? d->num_warnings : 2;
		for (int i = 0; i < shown; i++, y += 11) text(d->warnings[i], 6, y, 0.4f, COL_YELLOW, 0);
		int more = d->num_warnings - shown + d->more_warnings;
		if (more) { snprintf(line, sizeof(line), "...and %d more", more); text(line, 6, y, 0.4f, COL_YELLOW, 0); }
	} else if (ui.readout == READOUT_TIMINGS) {   // the bottom screen's own time split up, in place of the controls
		char split[96];
		float rest = cpu_split.hud - cpu_split.back - cpu_split.title - cpu_split.heart - cpu_split.map - cpu_split.eye;
		snprintf(split, sizeof(split), "bottom: back %.1f  title %.1f  heart %.1f  %s %.1f  eye %.1f  rest %.1f",
		         cpu_split.back, cpu_split.title, cpu_split.heart, mode == HUD_MAP ? "map" : "chart", cpu_split.map,
		         cpu_split.eye, rest > 0.0f ? rest : 0.0f);
		text(split, BOTTOM_W / 2, y + 8, 0.38f, COL_DIM, C2D_AlignCenter);
	} else {
		text(ui.controls, BOTTOM_W / 2, y + 8, 0.42f, COL_DIM, C2D_AlignCenter);
	}

	// The bottom-right corner (ui.txt `readout`): frames a second, GPU / CPU ms, those with the CPU split up, or nothing.
	char perf[96];
	if (ui.readout == READOUT_FPS) {
		// Frames counted over half a second (the user's request, 2026-12-09: "just a small fps counter").
		u64 now = osGetTime();
		s_fpsFrames++;
		if (now - s_fpsStart >= 500) {
			s_fpsShown = (int)(s_fpsFrames * 1000.0f / (now - s_fpsStart) + 0.5f);
			s_fpsStart = now;
			s_fpsFrames = 0;
		}
		snprintf(perf, sizeof(perf), "%d fps", s_fpsShown);
		text(perf, BOTTOM_W - 4, BOTTOM_H - 13, 0.38f, COL_DIM, C2D_AlignRight);
		return;
	}
	if (ui.readout == READOUT_TIMINGS) {   // the CPU split up, on a line above (averages, see CpuSplit)
		snprintf(perf, sizeof(perf), "CPU: game %.1f  top %.1f  bottom %.1f", cpu_split.game, cpu_split.world,
		         cpu_split.hud);
		text(perf, BOTTOM_W - 4, BOTTOM_H - 24, 0.38f, COL_DIM, C2D_AlignRight);
	}
	if (ui.readout != READOUT_OFF) {
		snprintf(perf, sizeof(perf), "GPU %.1f ms  CPU %.1f ms", C3D_GetDrawingTime(), C3D_GetProcessingTime());
		text(perf, BOTTOM_W - 4, BOTTOM_H - 13, 0.38f, COL_DIM, C2D_AlignRight);
	}
}

// The edges darkening and the eyelids closing over the top screen at the end of a night, on both eyes when the 3D
// slider is up (the same on both: straight, full-width lids look the same at any depth).
void hud_draw_lids(void)
{
	if (!ui.lids || (ui_sleep.lids <= 0.001f && ui_sleep.vignette <= 0.001f)) return;
	float slider = osGet3DSliderState();
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	for (int eye = 0; eye < (slider > 0.0f ? 2 : 1); eye++) {
		C2D_SceneBegin(render_top_target(eye));
		ui_vignette(TOP_W, TOP_H, ui_sleep.vignette);
		ui_lids(TOP_W, TOP_H, ui_sleep.lids);
	}
	C2D_Flush();
}

// A filled rectangle of size w x h centred on (cx, cy), turned by angle radians.
static void turned_rect(float cx, float cy, float w, float h, float angle, u32 col, float depth)
{
	float c = cosf(angle), s = sinf(angle), hx = w / 2, hy = h / 2;
	float x[4], y[4];
	static const float sx[4] = { -1, 1, 1, -1 }, sy[4] = { -1, -1, 1, 1 };
	for (int i = 0; i < 4; i++) {
		x[i] = cx + sx[i] * hx * c - sy[i] * hy * s;
		y[i] = cy + sx[i] * hx * s + sy[i] * hy * c;
	}
	C2D_DrawTriangle(x[0], y[0], col, x[1], y[1], col, x[2], y[2], col, depth);
	C2D_DrawTriangle(x[0], y[0], col, x[2], y[2], col, x[3], y[3], col, depth);
}

// The last view as an old photograph: a print on pale paper, a little crooked, faded toward cream, with two strips of
// tape. a (0..1) fades it in from the background.
static void draw_photo(C2D_Image img, float cx, float cy, float a, float s)
{
	const float angle = -0.045f;
	float pw = img.subtex->width * s + 14.0f, ph = img.subtex->height * s + 22.0f;
	turned_rect(cx + 4, cy + 5, pw, ph, angle, C2D_Color32(0, 0, 0, (u8)(110 * a)), 0.3f);
	turned_rect(cx, cy, pw, ph, angle, ui_col(ui_mix(WAKE_BG, ui.paper, a), 1), 0.31f);
	// The picture sits a little above the paper's middle (a wider margin below, like an instant photo). Blending off:
	// its alpha is whatever the cut-out textures left (see render_world).
	float ox = sinf(-angle) * 4.0f, oy = -cosf(angle) * 4.0f;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, ui_col(ui_mix(WAKE_BG, 0xE8D8C0, a), 1), 1.0f - 0.62f * a);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	C2D_DrawImageAtRotated(img, cx + ox, cy + oy, 0.32f, angle, &tint, s, s);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	u32 tape = C2D_Color32(0xF8, 0xF0, 0xD8, (u8)(120 * a));
	turned_rect(cx - pw * 0.42f, cy - ph * 0.47f, 38, 11, angle - 0.6f, tape, 0.33f);
	turned_rect(cx + pw * 0.42f, cy - ph * 0.47f, 38, 11, angle + 0.6f, tape, 0.33f);
}

// A clip shown on the wake screen in place of the photo (main.c, game.txt wake_video_chance); NULL = the photo.
static const C2D_Image* s_wakeClip;
void hud_wake_clip(const C2D_Image* img) { s_wakeClip = img; }

void hud_draw_wake(C3D_RenderTarget* top_left, C3D_RenderTarget* top_right, C3D_RenderTarget* bottom, float t)
{
	hud_prepare_2d();

	// Top screen (both eyes, flat): the day that just ended, the photograph of your last view, and the wake line,
	// fading up.
	float a = fminf(t / 1.2f, 1.0f);
	u8 alpha = (u8)(a * 255);
	char day[24];
	snprintf(day, sizeof(day), "Day %d", day_number() - 1);
	C2D_Image photo;
	bool has_photo = ui.photo && render_photo_image(&photo);
	float scale = 1.0f;
	if (s_wakeClip) {   // a clip instead, the size of the photo
		photo = *s_wakeClip;
		has_photo = true;
		scale = fminf(200.0f / photo.subtex->width, 120.0f / photo.subtex->height);
	}
	for (int eye = 0; eye < 2; eye++) {
		C3D_RenderTarget* target = eye ? top_right : top_left;
		if (eye && osGet3DSliderState() <= 0.0f) break;
		C2D_TargetClear(target, ui_col(WAKE_BG, 1));
		C2D_SceneBegin(target);
		if (has_photo) draw_photo(photo, TOP_W / 2, 104, a, scale);
		text(day, TOP_W / 2, has_photo ? 6 : 78, has_photo ? 0.8f : 1.1f, ui_col(ui.text, a), C2D_AlignCenter);
		C2D_Text line;
		C2D_TextParse(&line, s_buf, day_wake_line());
		C2D_TextOptimize(&line);
		C2D_DrawText(&line, C2D_WithColor | C2D_AlignCenter | C2D_WordWrap, TOP_W / 2, has_photo ? 186 : 130, 0.5f, 0.6f, 0.6f,
		             C2D_Color32(0xB8, 0xAE, 0xD0, alpha), 340.0f);
	}

	C2D_TargetClear(bottom, ui_col(ui.bg_bottom, 1));
	C2D_SceneBegin(bottom);
	ui_background(BOTTOM_W, BOTTOM_H, t);
	ui_panel(BOTTOM_W / 2 - CHART_SIZE / 2 - 56, AREA_Y - 10, CHART_SIZE + 112, CHART_SIZE + 46, t, 1.3f);
	text(ui.wake_title, BOTTOM_W / 2, 6, 0.6f, COL_WHITE, C2D_AlignCenter);
	draw_chart(BOTTOM_W / 2, AREA_Y + AREA_H / 2 + 4, CHART_SIZE, NULL, true, t, false);
	if (day_save_failed()) text("Couldn't save the chart to the SD card.", BOTTOM_W / 2, AREA_Y + AREA_H + 8, 0.42f, COL_YELLOW, C2D_AlignCenter);
	if (t > 1.0f) text(ui.wake_keys, BOTTOM_W / 2, BOTTOM_H - 24, 0.5f, COL_WHITE, C2D_AlignCenter);
}

// The mood chart of the save loaded now (the menu's save page), centred at (cx, cy).
void hud_chart(float cx, float cy, float size, float t)
{
	draw_chart(cx, cy, size, NULL, false, t, false);
}
