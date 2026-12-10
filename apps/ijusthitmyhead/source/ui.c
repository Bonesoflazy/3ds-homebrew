// The surreal look of the bottom screen and the wake screen (phase 4c): colours, words and switches from romfs/ui.txt,
// and the pieces hud.c draws with: a slowly shifting gradient background, soft panels with gently waving edges, text
// that drifts apart now and then, the eye in the corner that looks where you face, and the halo over the heart.
// And falling asleep at the end of a night: the corner eye droops, eyelids close over the top screen.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

UiLook ui = {
	.bg_top = 0x3B2B5E, .bg_bottom = 0x18132C, .panel = 0x251D3C, .edge = 0x6A5A96, .text = 0xF4EEFF, .dim = 0x9C92B8,
	.heart = 0xFF4E6E, .trace = 0x6CFFA8, .halo = 0xFFE9A0, .iris = 0x7046A8, .paper = 0xF2E8D8,
	.bpm = "bpm", .controls = "L/R step   A run   X/B look   SELECT map   START menu",
	.wake_title = "Your chart", .wake_keys = "A: sleep again      START: menu",
	.wave = 1.5f, .drift = 40.0f, .eye = true, .halo_on = true, .glyphs = true, .photo = true, .map_fog = true, .readout = READOUT_FPS,
	.lid = 0x080808, .drain_col = 0xDCD8E6, .dim_secs = 15.0f, .lid_secs = 10.0f,
	.shake_secs = 3.0f, .shake = 1.0f, .lids = true, .drain = true, .blur = true, .timer_numbers = false,
	.show_warnings = false,
	.chat_box = 0x1A1430, .chat_edge = 0x8A78C0, .chat_text = 0xF4EEFF, .chat_name = 0xFFE9A0,
	.chat_prompt = "talk", .chat_speed = 40.0f,
	.loading = true, .load_frames = 2, .load_secs = 0.5f, .load_hold = 1.0f, .load_wobble = 7.0f,
	.load_wobble_secs = 2.0f, .load_scale = 2.0f, .load_back_sky = true, .load_back = 0x000000,
};

static const char* const LABEL_KEYS[4] = { "label_calm", "label_uneasy", "label_bright", "label_dark" };
static const char* const LABEL_DEFAULT[4] = { "calm", "uneasy", "bright", "dark" };
static char s_labels[4][UI_WORDS][UI_WORD_LEN];
static int  s_numLabels[4];
static int  s_tonight[4];   // which word each axis uses tonight

static void copy_word(char* dst, size_t len, const char* src)
{
	strncpy(dst, src, len - 1);
	dst[len - 1] = '\0';
}

static bool on_off(const char* v) { return strcmp(v, "off") && strcmp(v, "no") && strcmp(v, "0"); }

static void setting(const char* key, char* val)
{
	static const struct { const char* name; u32* v; } cols[] = {
		{ "bg_top", &ui.bg_top }, { "bg_bottom", &ui.bg_bottom }, { "panel", &ui.panel }, { "panel_edge", &ui.edge },
		{ "text", &ui.text }, { "dim", &ui.dim }, { "heart", &ui.heart }, { "trace", &ui.trace }, { "halo_colour", &ui.halo },
		{ "eye_iris", &ui.iris }, { "photo_paper", &ui.paper },
		{ "lid_colour", &ui.lid }, { "drain_colour", &ui.drain_col },
		{ "chat_box", &ui.chat_box }, { "chat_edge", &ui.chat_edge }, { "chat_text", &ui.chat_text },
		{ "chat_name", &ui.chat_name },
	};
	for (size_t i = 0; i < sizeof(cols) / sizeof(cols[0]); i++)
		if (!strcmp(key, cols[i].name)) { text_hex(val, cols[i].v); return; }
	for (int a = 0; a < 4; a++) {
		if (strcmp(key, LABEL_KEYS[a])) continue;
		s_numLabels[a] = 0;
		for (char* w = strtok(val, ","); w && s_numLabels[a] < UI_WORDS; w = strtok(NULL, ",")) {
			w = text_skip_ws(w);
			text_trim_end(w);
			if (*w) copy_word(s_labels[a][s_numLabels[a]++], UI_WORD_LEN, w);
		}
		return;
	}
	float f;
	if      (!strcmp(key, "bpm"))        copy_word(ui.bpm, sizeof(ui.bpm), val);
	else if (!strcmp(key, "controls"))   copy_word(ui.controls, sizeof(ui.controls), val);
	else if (!strcmp(key, "wake_title")) copy_word(ui.wake_title, sizeof(ui.wake_title), val);
	else if (!strcmp(key, "wake_keys"))  copy_word(ui.wake_keys, sizeof(ui.wake_keys), val);
	else if (!strcmp(key, "wave")  && text_float(val, &f)) ui.wave  = f < 0 ? 0 : f > 4 ? 4 : f;
	else if (!strcmp(key, "drift") && text_float(val, &f)) ui.drift = f < 0 ? 0 : f;
	else if (!strcmp(key, "eye"))    ui.eye     = on_off(val);
	else if (!strcmp(key, "halo"))   ui.halo_on = on_off(val);
	else if (!strcmp(key, "glyphs")) ui.glyphs  = on_off(val);
	else if (!strcmp(key, "map_fog")) ui.map_fog = on_off(val);
	else if (!strcmp(key, "readout")) ui.readout = !strcmp(val, "off") ? READOUT_OFF : !strcmp(val, "ms") ? READOUT_MS :
	                                             !strcmp(val, "timings") ? READOUT_TIMINGS : READOUT_FPS;
	else if (!strcmp(key, "photo"))  ui.photo   = on_off(val);
	else if (!strcmp(key, "lids"))   ui.lids    = on_off(val);
	else if (!strcmp(key, "drain"))  ui.drain   = on_off(val);
	else if (!strcmp(key, "blur"))   ui.blur    = on_off(val);
	else if (!strcmp(key, "dim_seconds")   && text_float(val, &f)) ui.dim_secs   = f < 0 ? 0 : f > 120 ? 120 : f;
	else if (!strcmp(key, "timer_numbers")) ui.timer_numbers = on_off(val);
	else if (!strcmp(key, "show_warnings")) ui.show_warnings = on_off(val);
	else if (!strcmp(key, "lid_seconds")   && text_float(val, &f)) ui.lid_secs   = f < 0 ? 0 : f > 120 ? 120 : f;
	else if (!strcmp(key, "shake_seconds") && text_float(val, &f)) ui.shake_secs = f < 0 ? 0 : f > 10 ? 10 : f;
	else if (!strcmp(key, "shake")         && text_float(val, &f)) ui.shake      = f < 0 ? 0 : f > 2 ? 2 : f;
	else if (!strcmp(key, "chat_prompt")) copy_word(ui.chat_prompt, sizeof(ui.chat_prompt), val);
	else if (!strcmp(key, "chat_speed")     && text_float(val, &f)) ui.chat_speed = f < 0 ? 0 : f;
	else if (!strcmp(key, "loading")) ui.loading = on_off(val);
	else if (!strcmp(key, "loading_frames") && text_float(val, &f)) ui.load_frames = f < 1 ? 1 : f > 16 ? 16 : (int)f;
	else if (!strcmp(key, "loading_seconds") && text_float(val, &f)) ui.load_secs = f < 0.05f ? 0.05f : f;
	else if (!strcmp(key, "loading_hold")   && text_float(val, &f)) ui.load_hold = f < 0 ? 0 : f > 10 ? 10 : f;
	else if (!strcmp(key, "loading_wobble") && text_float(val, &f)) ui.load_wobble = f < 0 ? 0 : f > 45 ? 45 : f;
	else if (!strcmp(key, "loading_wobble_seconds") && text_float(val, &f)) ui.load_wobble_secs = f < 0.2f ? 0.2f : f;
	else if (!strcmp(key, "loading_scale")  && text_float(val, &f)) ui.load_scale = f < 0.25f ? 0.25f : f > 8 ? 8 : f;
	else if (!strcmp(key, "loading_back")) {
		ui.load_back_sky = !strcmp(val, "sky");
		if (!ui.load_back_sky && !text_hex(val, &ui.load_back)) ui.load_back_sky = true;
	}
}

void ui_init(void)
{
	text_settings("romfs:/ui.txt", setting);
	ui_new_night();
}

void ui_new_night(void)
{
	for (int a = 0; a < 4; a++) s_tonight[a] = s_numLabels[a] ? rand() % s_numLabels[a] : -1;
}

const char* ui_label(int axis)
{
	return s_tonight[axis] >= 0 ? s_labels[axis][s_tonight[axis]] : LABEL_DEFAULT[axis];
}

u32 ui_col(u32 rgb, float alpha)
{
	if (alpha < 0.0f) alpha = 0.0f;
	if (alpha > 1.0f) alpha = 1.0f;
	return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, (u8)(alpha * 255.0f));
}

u32 ui_mix(u32 a, u32 b, float t)
{
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	u32 out = 0;
	for (int sh = 0; sh <= 16; sh += 8) {
		float ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
		out |= (u32)(ca + (cb - ca) * t + 0.5f) << sh;
	}
	return out;
}

// ---- background and panels -------------------------------------------------------------------------

void ui_background(float w, float h, float t)
{
	// Each corner drifts a little between the two colours, slowly and out of step, so the light seems to move.
	u32 tl = ui_mix(ui.bg_top, ui.bg_bottom, 0.12f + 0.12f * sinf(t * 0.21f));
	u32 tr = ui_mix(ui.bg_top, ui.bg_bottom, 0.12f + 0.12f * sinf(t * 0.17f + 2.0f));
	u32 bl = ui_mix(ui.bg_top, ui.bg_bottom, 0.88f + 0.12f * sinf(t * 0.19f + 1.0f));
	u32 br = ui_mix(ui.bg_top, ui.bg_bottom, 0.88f + 0.12f * sinf(t * 0.23f + 4.0f));
	C2D_DrawRectangle(0, 0, 0.1f, w, h, ui_col(tl, 1), ui_col(tr, 1), ui_col(bl, 1), ui_col(br, 1));
}

// A point s along the outline of a rounded rectangle (clockwise from the top-left corner's end), with its outward normal.
static void outline_point(float x, float y, float w, float h, float r, float s, float* px, float* py, float* nx, float* ny)
{
	float sw = w - 2 * r, sh = h - 2 * r, arc = (float)M_PI * r / 2;
	float seg[8] = { sw, arc, sh, arc, sw, arc, sh, arc };
	float cx[4] = { x + w - r, x + w - r, x + r, x + r }, cy[4] = { y + r, y + h - r, y + h - r, y + r };
	for (int i = 0; i < 8; i++) {
		if (s > seg[i] && i < 7) { s -= seg[i]; continue; }
		int c = i / 2;
		if (i % 2 == 0) {   // a straight side
			static const float dir[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
			static const float nrm[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
			float sx[4] = { x + r, x + w, x + w - r, x }, sy[4] = { y, y + r, y + h, y + h - r };
			*px = sx[c] + dir[c][0] * s; *py = sy[c] + dir[c][1] * s;
			*nx = nrm[c][0]; *ny = nrm[c][1];
		} else {            // a corner: from -90 degrees (top) clockwise
			float a = -(float)M_PI / 2 + c * (float)M_PI / 2 + s / r;
			*nx = cosf(a); *ny = sinf(a);
			*px = cx[c] + *nx * r; *py = cy[c] + *ny * r;
		}
		return;
	}
}

#define PANEL_PTS 64

void ui_panel(float x, float y, float w, float h, float t, float seed)
{
	ui_panel_col(x, y, w, h, t, seed, ui_col(ui.panel, 1), ui_col(ui.edge, 0.9f));
}

void ui_panel_col(float x, float y, float w, float h, float t, float seed, u32 fill, u32 edge)
{
	const float r = 9.0f;
	float len = 2 * (w - 2 * r) + 2 * (h - 2 * r) + 2 * (float)M_PI * r;
	float px[PANEL_PTS], py[PANEL_PTS];
	for (int i = 0; i < PANEL_PTS; i++) {
		float s = len * i / PANEL_PTS, nx, ny;
		outline_point(x, y, w, h, r, s, &px[i], &py[i], &nx, &ny);
		float d = ui.wave * (0.6f * sinf(s * 0.11f + t * 1.3f + seed) + 0.4f * sinf(s * 0.047f - t * 0.8f + seed * 2.0f));
		px[i] += nx * d;
		py[i] += ny * d;
	}
	float cx = x + w / 2, cy = y + h / 2;
	for (int i = 0; i < PANEL_PTS; i++) {
		int j = (i + 1) % PANEL_PTS;
		C2D_DrawTriangle(cx, cy, fill, px[i], py[i], fill, px[j], py[j], fill, 0.3f);
	}
	for (int i = 0; i < PANEL_PTS; i++) {
		int j = (i + 1) % PANEL_PTS;
		C2D_DrawLine(px[i], py[i], edge, px[j], py[j], edge, 1.0f, 0.31f);
	}
}

// ---- drifting text ---------------------------------------------------------------------------------

// Centred text. With amount > 0 each letter is drawn on its own and floats away from its place (0..1 = how far).
void ui_drift_text(C2D_TextBuf buf, const char* s, float cx, float y, float size, u32 col, float amount, float t)
{
	const C2D_Text* whole = hud_text(s);   // kept from frame to frame
	if (amount <= 0.01f) {
		C2D_DrawText(whole, C2D_WithColor | C2D_AlignCenter, cx, y, 0.5f, size, size, col);
		return;
	}
	float total;
	C2D_TextGetDimensions(whole, size, size, &total, NULL);
	float x = cx - total / 2;
	int k = 0;
	for (const char* c = s; *c; k++) {
		char one[5] = { 0 };
		int n = 1;
		if ((*c & 0xE0) == 0xC0) n = 2;           // keep UTF-8 letters whole
		else if ((*c & 0xF0) == 0xE0) n = 3;
		else if ((*c & 0xF8) == 0xF0) n = 4;
		for (int i = 0; i < n && c[i]; i++) one[i] = c[i];
		c += strlen(one);
		C2D_Text g;
		C2D_TextParse(&g, buf, one);
		float gw;
		C2D_TextGetDimensions(&g, size, size, &gw, NULL);
		float ox = amount * 3.0f * sinf(t * 1.7f + k * 0.9f);
		float oy = amount * 6.0f * sinf(t * 2.3f + k * 1.3f);
		C2D_DrawText(&g, C2D_WithColor, x + ox, y + oy, 0.5f, size, size, col);
		x += gw;
	}
}

// ---- the eye and the halo -----------------------------------------------------------------------------

static float rnd(void) { return rand() / (float)RAND_MAX; }

// An almond eye of half-width r centred on (x, y). Its iris looks the way you face (north = up) and it blinks now
// and then. It is also the night's clock (ui_sleep): its lids droop as the night goes on and its blinks grow longer
// and further apart; at the end it closes with the eyelids on the top screen.
void ui_eye(float x, float y, float r, float yaw, float t)
{
	static float next_blink = 4.0f, blink_at = -10.0f, blink_len = 0.22f;
	float n = ui_sleep.night;
	if (t > next_blink || next_blink - t > 40.0f) {
		blink_at = t;
		blink_len = 0.22f + 0.45f * n;
		next_blink = t + blink_len + 3.0f + 3.0f * n + rnd() * (6.0f + 4.0f * n);
	}
	float bt = (t - blink_at) / blink_len;
	float open = bt >= 0.0f && bt < 1.0f && !ui_sleep.closing ? fabsf(1.0f - 2.0f * bt) : 1.0f;
	open *= ui_sleep.eye;
	float hh = 0.55f * r * open;

	enum { N = 16 };
	u32 line = C2D_Color32(0x1A, 0x12, 0x24, 0xFF), white = C2D_Color32(0xEE, 0xE8, 0xDE, 0xFF);
	// The lids: an outline almond, then the white inside it.
	for (int pass = 0; pass < 2; pass++) {
		float rx = pass ? r : r + 1.5f, ry = pass ? hh : hh + 1.5f;
		u32 col = pass ? white : line;
		for (int i = 0; i < N; i++) {
			float x0 = -1.0f + 2.0f * i / N, x1 = -1.0f + 2.0f * (i + 1) / N;
			float y0 = ry * (1.0f - x0 * x0), y1 = ry * (1.0f - x1 * x1);
			C2D_DrawTriangle(x + x0 * rx, y - y0, col, x + x1 * rx, y - y1, col, x + x1 * rx, y + y1, col, 0.6f + pass * 0.01f);
			C2D_DrawTriangle(x + x0 * rx, y - y0, col, x + x1 * rx, y + y1, col, x + x0 * rx, y + y0, col, 0.6f + pass * 0.01f);
		}
	}
	if (open > 0.4f) {
		float ir = fminf(0.42f * r, hh * 0.9f);
		float room_x = r * 0.85f - ir, room_y = fmaxf(hh * 0.8f - ir, 0.0f);
		float ix = x + sinf(yaw) * room_x * 0.6f, iy = y - cosf(yaw) * room_y;
		C2D_DrawCircleSolid(ix, iy, 0.62f, ir, ui_col(ui.iris, 1));
		C2D_DrawCircleSolid(ix, iy, 0.63f, ir * 0.5f, C2D_Color32(0x12, 0x0A, 0x18, 0xFF));
		C2D_DrawRectSolid(ix - ir * 0.45f, iy - ir * 0.5f, 0.64f, 1.5f, 1.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
	}
	// Three lashes over the top lid.
	for (int i = -1; i <= 1; i++) {
		float lx = x + i * r * 0.45f, ly = y - (hh + 1.5f) * (1.0f - i * i * 0.2f);
		C2D_DrawLine(lx, ly, line, lx + i * 2.0f, ly - 3.0f, line, 1.0f, 0.6f);
	}
}

// A ring of half-width r floating at (x, y), bobbing gently, with a faint glow.
void ui_halo(float x, float y, float r, float t)
{
	enum { N = 20 };
	y += sinf(t * 1.4f) * 1.2f;
	for (int pass = 0; pass < 2; pass++) {
		u32 col = ui_col(ui.halo, pass ? 0.95f : 0.25f);
		float wdt = pass ? 1.2f : 3.5f;
		for (int i = 0; i < N; i++) {
			float a0 = 2 * (float)M_PI * i / N, a1 = 2 * (float)M_PI * (i + 1) / N;
			C2D_DrawLine(x + cosf(a0) * r, y + sinf(a0) * r * 0.3f, col, x + cosf(a1) * r, y + sinf(a1) * r * 0.3f, col,
			             wdt, 0.62f + pass * 0.01f);
		}
	}
}

// ---- falling asleep -----------------------------------------------------------------------------------
// The user's design (2026-12-06): the eye in the corner is the night's clock, its lids drooping as the night goes on
// and its blinks growing slow. 15 s before the end the top screen darkens around its edges and the colour starts to
// drain; at 10 s your eyelids start closing over it with slow blinks while the world blurs, and in the last 3 s the
// world shakes, lightly at first and violently at the end, until they shut. The lids are only soft darkness (the
// user: a red rim and lashes seen from inside were "kinda gross", nobody notices them; you notice things blurring
// until it's dark).

UiSleep ui_sleep = { .eye = 1.0f };

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

void ui_sleep_update(float elapsed, float total)
{
	static float blink_at = -100.0f, next_blink = 0.0f, blink_len = 1.0f;
	UiSleep* s = &ui_sleep;
	if (total < 1.0f) total = 1.0f;
	float close = fminf(ui.lid_secs, total * 0.5f), dim = fminf(fmaxf(ui.dim_secs, close), total * 0.5f);
	float shake = fminf(ui.shake_secs, close);
	float last = fminf(fmaxf(shake, 1.5f), close);   // the lids' final squeeze shut (the shaking, at least 1.5 s)
	s->left = fmaxf(total - elapsed, 0.0f);
	s->night = clamp01(elapsed / total);
	float u = close > 0.0f ? clamp01(1.0f - s->left / close) : (s->left <= 0.0f ? 1.0f : 0.0f);
	s->closing = u > 0.0f;

	// Slow blinks while they close (none in the final squeeze): each shuts them quickly and they open again slowly,
	// longer and closer together the nearer the end.
	if (elapsed < blink_at || !s->closing) { blink_at = -100.0f; next_blink = elapsed + 1.5f; }
	else if (elapsed >= next_blink && s->left > last + 1.0f) {
		blink_at = elapsed;
		blink_len = 0.5f + 0.9f * u;
		next_blink = elapsed + blink_len + (3.5f - 2.0f * u) * (0.7f + 0.6f * rnd());
	}
	float bt = (elapsed - blink_at) / blink_len, b = 0.0f;
	if (bt >= 0.0f && bt < 1.0f) b = bt < 0.3f ? bt / 0.3f : 1.0f - (bt - 0.3f) / 0.7f;
	b = b * b * (3.0f - 2.0f * b);
	// Half shut when the final squeeze starts (so the shaking is still seen through them), then shut at the end.
	float early = close > last ? clamp01((close - s->left) / (close - last)) : 1.0f;
	float squeeze = clamp01(1.0f - s->left / last);
	float base = 0.5f * early * early + 0.5f * squeeze * squeeze;
	s->lids = s->left <= 0.0f ? 1.0f : base + (1.0f - base) * b;

	// The corner eye: droops to 65% open over the night before the lids start, then closes with them.
	float before = total - close;
	s->eye = s->closing ? 0.65f * (1.0f - s->lids) : 1.0f - 0.35f * (before > 0.0f ? clamp01(elapsed / before) : 1.0f);
	// The edges darken from `dim` seconds before the end, fully by the time the lids start; the colour drains over
	// the same last `dim` seconds; the blur grows while the lids close.
	s->vignette = dim > close ? clamp01((dim - s->left) / (dim - close)) : (s->closing ? 1.0f : 0.0f);
	s->drain = ui.drain && dim > 0.0f ? clamp01(1.0f - s->left / dim) : 0.0f;
	s->blur = ui.blur ? u : 0.0f;
	float a = shake > 0.0f && s->left > 0.0f ? clamp01(1.0f - s->left / shake) : 0.0f;
	s->shake = ui.shake * a * a;   // light at first, violent at the end
}

// A four-cornered shape with a colour at each corner (they blend across it).
static void quad(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2, float x3, float y3, u32 c3)
{
	C2D_DrawTriangle(x0, y0, c0, x1, y1, c1, x2, y2, c2, 0.9f);
	C2D_DrawTriangle(x0, y0, c0, x2, y2, c2, x3, y3, c3, 0.9f);
}

// The screen's edges darkening (0..1): from each side a soft shadow, deeper in the corners where two overlap.
void ui_vignette(float w, float h, float a)
{
	if (a <= 0.001f) return;
	a = a * a * (3.0f - 2.0f * a);
	u32 edge = ui_col(ui.lid, 0.78f * a), mid = ui_col(ui.lid, 0.28f * a), none = ui_col(ui.lid, 0.0f);
	float dx = w * 0.3f, dy = h * 0.32f;
	// Two steps per side (edge -> mid at 40%, mid -> nothing), so it fades out softly rather than in a straight ramp.
	quad(0, 0, edge, dx * 0.4f, 0, mid, dx * 0.4f, h, mid, 0, h, edge);
	quad(dx * 0.4f, 0, mid, dx, 0, none, dx, h, none, dx * 0.4f, h, mid);
	quad(w, 0, edge, w - dx * 0.4f, 0, mid, w - dx * 0.4f, h, mid, w, h, edge);
	quad(w - dx * 0.4f, 0, mid, w - dx, 0, none, w - dx, h, none, w - dx * 0.4f, h, mid);
	quad(0, 0, edge, w, 0, edge, w, dy * 0.4f, mid, 0, dy * 0.4f, mid);
	quad(0, dy * 0.4f, mid, w, dy * 0.4f, mid, w, dy, none, 0, dy, none);
	quad(0, h, edge, w, h, edge, w, h - dy * 0.4f, mid, 0, h - dy * 0.4f, mid);
	quad(0, h - dy * 0.4f, mid, w, h - dy * 0.4f, mid, w, h - dy, none, 0, h - dy, none);
}

// The eyelids over a w x h screen, closure 0 open .. 1 shut: plain darkness (lid_colour, black or very dark grey) with
// a wide, blurry edge, blurrier the more they close. Each lid closes evenly across the whole width (the user asked for
// the closing and opening "done together", not the corners first as in an almond shape, and for no red in them).
void ui_lids(float w, float h, float c)
{
	if (c <= 0.001f) return;
	const float soft = 20.0f + 30.0f * c;
	float e = h * 0.5f * c, s = fmaxf(e - soft * 0.5f, 0.0f);   // the edge, and where its blur begins
	u32 dark = ui_col(ui.lid, 1.0f), mid = ui_col(ui.lid, 0.7f), gone = ui_col(ui.lid, 0.0f);
	for (int lid = 0; lid < 2; lid++) {
		float y0 = lid ? h : 0.0f, sg = lid ? -1.0f : 1.0f;   // y = y0 + sg * (distance from that screen edge)
		quad(0, y0, dark, w, y0, dark, w, y0 + sg * s, dark, 0, y0 + sg * s, dark);
		quad(0, y0 + sg * s, dark, w, y0 + sg * s, dark, w, y0 + sg * e, mid, 0, y0 + sg * e, mid);
		quad(0, y0 + sg * e, mid, w, y0 + sg * e, mid, w, y0 + sg * (e + soft), gone, 0, y0 + sg * (e + soft), gone);
	}
	// The last of the light goes as they shut: everything darkens to the lid colour.
	float shut = clamp01((c - 0.85f) / 0.15f);
	if (shut > 0.0f) C2D_DrawRectSolid(-20.0f, -20.0f, 0.9f, w + 40.0f, h + 40.0f, ui_col(ui.lid, shut));
}
