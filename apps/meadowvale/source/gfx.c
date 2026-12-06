// Shared graphics: sprite sheets, text, world tiles, and day/night lighting.
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "game.h"

static C2D_SpriteSheet   tiles_sheet, chars_sheet, cutscene_sheet;
static Tex3DS_SubTexture tile_sub[T_COUNT];
static Tex3DS_SubTexture cs_sub[CSI_COUNT];
static Tex3DS_SubTexture char_sub[MAX_CHARS][4][3];
static C2D_TextBuf       text_buf, measure_buf;

C2D_Image tile_img[T_COUNT];
C2D_Image cs_img[CSI_COUNT];
C2D_Image char_img[MAX_CHARS][4][3];
int       char_count;

// Cut a cell out of a sheet's (single) image. Works on the texture's own UVs, so padding added by tex3ds is fine.
static void grid_cell(C2D_SpriteSheet sheet, int px, int py, int w, int h, Tex3DS_SubTexture* sub, C2D_Image* img)
{
	C2D_Image base = C2D_SpriteSheetGetImage(sheet, 0);
	const Tex3DS_SubTexture* s = base.subtex;
	float du = (s->right - s->left) / s->width;
	float dv = (s->bottom - s->top) / s->height;
	sub->width  = w;
	sub->height = h;
	sub->left   = s->left + px * du;
	sub->right  = s->left + (px + w) * du;
	sub->top    = s->top + py * dv;
	sub->bottom = s->top + (py + h) * dv;
	img->tex    = base.tex;
	img->subtex = sub;
}


// ------------------------------------------------------------------------------------------------
// UI skin: gfx/ui.png boxes and icons, romfs/ui_colors.txt text colours
// ------------------------------------------------------------------------------------------------
#define UI_CELL    16
#define UI_CORNER  4      // corner size in ui.png pixels (these never stretch)
#define UI_SCALE   2

// Same packing as C2D_Color32, but usable in a static initializer
#define RGBA_CONST(r, g, b, a) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))

UiColors ui_colors = {
	.box_text      = RGBA_CONST( 34,  28,  40, 255),
	.name_text     = RGBA_CONST( 34,  28,  40, 255),
	.select_text   = RGBA_CONST( 34,  28,  40, 255),
	.disabled_text = RGBA_CONST(150, 140, 150, 255),
	.warn_text     = RGBA_CONST( 34,  28,  40, 255),
	.danger_text   = RGBA_CONST(170,  40,  40, 255),
	.hud_text      = RGBA_CONST(255, 250, 235, 255),
	.hud_dim       = RGBA_CONST(170, 190, 170, 255),
	.accent        = RGBA_CONST(250, 214, 110, 255),
	.bottom_bg     = RGBA_CONST( 36,  40,  56, 255),
};

static C2D_SpriteSheet   ui_sheet;
static Tex3DS_SubTexture ui_piece_sub[UI_PANEL_COUNT][9];
static C2D_Image         ui_piece[UI_PANEL_COUNT][9];   // 9-slice: TL T TR / L M R / BL B BR
static Tex3DS_SubTexture ui_icon_sub[UI_CELL_COUNT];
static C2D_Image         ui_icon[UI_CELL_COUNT];

// "name = R G B [A]" per line; # starts a comment. Unknown names are ignored.
static void load_ui_colors(void)
{
	FILE* f = fopen("romfs:/ui_colors.txt", "r");
	if (!f) return;
	static const struct { const char* name; size_t off; } keys[] = {
		{ "box_text",      offsetof(UiColors, box_text) },
		{ "name_text",     offsetof(UiColors, name_text) },
		{ "select_text",   offsetof(UiColors, select_text) },
		{ "disabled_text", offsetof(UiColors, disabled_text) },
		{ "warn_text",     offsetof(UiColors, warn_text) },
		{ "danger_text",   offsetof(UiColors, danger_text) },
		{ "hud_text",      offsetof(UiColors, hud_text) },
		{ "hud_dim",       offsetof(UiColors, hud_dim) },
		{ "accent",        offsetof(UiColors, accent) },
		{ "bottom_bg",     offsetof(UiColors, bottom_bg) },
	};
	char line[160], name[40];
	while (fgets(line, sizeof(line), f)) {
		char* hash = strchr(line, '#');
		if (hash) *hash = '\0';
		int r, g, b, a = 255;
		int n = sscanf(line, " %39[a-z_] = %d %d %d %d", name, &r, &g, &b, &a);
		if (n < 4) continue;
		for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			if (strcmp(name, keys[i].name) == 0)
				*(u32*)((u8*)&ui_colors + keys[i].off) = C2D_Color32(r & 255, g & 255, b & 255, a & 255);
	}
	fclose(f);
}

static bool load_ui(void)
{
	load_ui_colors();
	ui_sheet = C2D_SpriteSheetLoad("romfs:/gfx/ui.t3x");
	if (!ui_sheet) return false;
	C2D_Image u = C2D_SpriteSheetGetImage(ui_sheet, 0);
	C3D_TexSetFilter(u.tex, GPU_NEAREST, GPU_NEAREST);
	int per_row = u.subtex->width / UI_CELL;

	const int c = UI_CORNER, m = UI_CELL - 2 * UI_CORNER;
	const int xs[3] = { 0, c, UI_CELL - c }, ws[3] = { c, m, c };
	for (int p = 0; p < UI_PANEL_COUNT; p++) {
		int px = (p % per_row) * UI_CELL, py = (p / per_row) * UI_CELL;
		for (int r = 0; r < 3; r++)
			for (int k = 0; k < 3; k++)
				grid_cell(ui_sheet, px + xs[k], py + xs[r], ws[k], ws[r], &ui_piece_sub[p][r * 3 + k], &ui_piece[p][r * 3 + k]);
	}
	for (int i = 0; i < UI_CELL_COUNT; i++)
		grid_cell(ui_sheet, (i % per_row) * UI_CELL, (i / per_row) * UI_CELL, UI_CELL, UI_CELL, &ui_icon_sub[i], &ui_icon[i]);
	return true;
}

void draw_panel(int panel, float x, float y, float w, float h)
{
	if (panel < 0 || panel >= UI_PANEL_COUNT || w <= 0 || h <= 0) return;
	// Corners at 2x; if the box is too small for that, 1x; if still too small, squash them.
	float s = UI_SCALE;
	if (w < 2 * UI_CORNER * s || h < 2 * UI_CORNER * s) s = 1;
	float cw = fminf(UI_CORNER * s, w / 2), ch = fminf(UI_CORNER * s, h / 2);
	float sx = cw / UI_CORNER, sy = ch / UI_CORNER;
	float mw = w - 2 * cw, mh = h - 2 * ch;
	float mx = mw / (UI_CELL - 2 * UI_CORNER), my = mh / (UI_CELL - 2 * UI_CORNER);
	const float col_x[3] = { x, x + cw, x + w - cw }, row_y[3] = { y, y + ch, y + h - ch };
	const float col_s[3] = { sx, mx, sx },            row_s[3] = { sy, my, sy };
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++)
			if (col_s[k] > 0 && row_s[r] > 0)
				C2D_DrawImageAt(ui_piece[panel][r * 3 + k], col_x[k], row_y[r], 0, NULL, col_s[k], row_s[r]);
}

void draw_icon(int icon, float x, float y, float scale, const C2D_ImageTint* tint)
{
	if (icon < 0 || icon >= UI_CELL_COUNT) return;
	C2D_DrawImageAt(ui_icon[icon], x, y, 0, tint, scale, scale);
}

bool gfx_load(void)
{
	text_buf    = C2D_TextBufNew(4096);
	measure_buf = C2D_TextBufNew(1024);

	tiles_sheet = C2D_SpriteSheetLoad("romfs:/gfx/tiles.t3x");
	chars_sheet = C2D_SpriteSheetLoad("romfs:/gfx/chars.t3x");
	cutscene_sheet = C2D_SpriteSheetLoad("romfs:/gfx/cutscene.t3x");
	if (!tiles_sheet || !chars_sheet || !cutscene_sheet || !load_ui()) return false;

	C2D_Image t = C2D_SpriteSheetGetImage(tiles_sheet, 0);
	C2D_Image c = C2D_SpriteSheetGetImage(chars_sheet, 0);
	C3D_TexSetFilter(t.tex, GPU_NEAREST, GPU_NEAREST);   // crisp pixels when scaled
	C3D_TexSetFilter(c.tex, GPU_NEAREST, GPU_NEAREST);

	int tiles_per_row = t.subtex->width / TILE;
	for (int i = 0; i < T_COUNT; i++)
		grid_cell(tiles_sheet, (i % tiles_per_row) * TILE, (i / tiles_per_row) * TILE, TILE, TILE, &tile_sub[i], &tile_img[i]);

	// Each character is a 48x64 block: columns = frames (stand, step A, step B), rows = down/left/right/up
	char_count = c.subtex->width / (3 * TILE);
	if (char_count > MAX_CHARS) char_count = MAX_CHARS;
	for (int ch = 0; ch < char_count; ch++)
		for (int d = 0; d < 4; d++)
			for (int f = 0; f < 3; f++)
				grid_cell(chars_sheet, ch * 3 * TILE + f * TILE, d * TILE, TILE, TILE, &char_sub[ch][d][f], &char_img[ch][d][f]);

	// Cutscene pictures: where each one sits in cutscene.png (art/add_cutscene_art.ps1 paints placeholders)
	C3D_TexSetFilter(C2D_SpriteSheetGetImage(cutscene_sheet, 0).tex, GPU_NEAREST, GPU_NEAREST);
	grid_cell(cutscene_sheet,   0, 0, 160, 160, &cs_sub[CSI_MOON],  &cs_img[CSI_MOON]);
	grid_cell(cutscene_sheet, 160, 0,  40,  40, &cs_sub[CSI_EARTH], &cs_img[CSI_EARTH]);
	grid_cell(cutscene_sheet, 208, 0,  24,  24, &cs_sub[CSI_SUN],   &cs_img[CSI_SUN]);
	return true;
}

void gfx_free(void)
{
	if (tiles_sheet) C2D_SpriteSheetFree(tiles_sheet);
	if (chars_sheet) C2D_SpriteSheetFree(chars_sheet);
	if (cutscene_sheet) C2D_SpriteSheetFree(cutscene_sheet);
	if (ui_sheet)    C2D_SpriteSheetFree(ui_sheet);
	C2D_TextBufDelete(text_buf);
	C2D_TextBufDelete(measure_buf);
}

void gfx_begin_frame(void)
{
	C2D_TextBufClear(text_buf);
}

void draw_text(const char* s, float x, float y, float scale, u32 color, u32 flags)
{
	C2D_Text t;
	C2D_TextParse(&t, text_buf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0, scale, scale, color);
}

float text_width(const char* s, float scale)
{
	C2D_Text t;
	float w = 0;
	C2D_TextBufClear(measure_buf);
	C2D_TextParse(&t, measure_buf, s);
	C2D_TextGetDimensions(&t, scale, scale, &w, NULL);
	return w;
}

static bool is_lava(int id) { return id == T_LAVA0 || id == T_LAVA1; }

// First/last visible tile on an axis (camera can be negative when a small map is centred on screen)
static int first_tile(int cam)      { int ts = TILE * SCALE; return cam < 0 ? -((-cam + ts - 1) / ts) : cam / ts; }
static int last_tile(int cam, int n){ int ts = TILE * SCALE; return (cam + n) / ts; }

void draw_tiles(int camx, int camy, int frame, const SaveData* st)
{
	const int ts = TILE * SCALE;
	bool lava_alt = (frame / 40) % 2;
	bool world = map_current() == MAP_WORLD;
	for (int ty = first_tile(camy); ty <= last_tile(camy, TOP_H); ty++) {
		for (int tx = first_tile(camx); tx <= last_tile(camx, TOP_W); tx++) {
			if (tx < 0 || ty < 0 || tx >= map_w() || ty >= map_h()) continue;   // nothing outside the map
			int id = map_tile(tx, ty);
			int overlay = -1, overlay2 = -1;
			if (id == T_LAVA0 && lava_alt) id = T_LAVA1;
			if (st && world) {
				// Game state changes how some tiles look
				if (id == T_GATE && map_is_fest_gate(tx, ty)) { if (fest_gate_open(st)) id = T_PATH; }   // festival day
				else if (id == T_GATE && st->story >= STORY_FARMING) id = T_PATH;    // farm gate unlocked
				if (id == T_ROCK && map_is_gerald(tx, ty) && fest_gerald_away(st)) id = T_GRASS;   // he went to the festival
				if (id == T_RUBBLE && (st->upgrades & UPG_FIELD2)) id = T_FARMLAND;       // field leased
				if (id == T_FARMLAND) {
					const FarmCell* c = &st->farm[ty][tx];
					if (c->flags & FARM_TILLED) id = (c->flags & FARM_WATERED) ? T_TILLED_WET : T_TILLED;
					if (c->crop) overlay = T_CROP_FIRST + (c->crop - 1) * CROP_STAGES + farm_stage(c);
					if (c->crop && (c->flags & FARM_PEST)) overlay2 = T_PEST;
				}
			} else if (st && st->home_mess[ty][tx]) {
				overlay = st->home_mess[ty][tx] == 1 ? T_MESS_DUST : T_MESS_CLUTTER;
			}
			float x = tx * ts - camx, y = ty * ts - camy;
			int base = map_base_tile(id);
			if (base >= 0) C2D_DrawImageAt(tile_img[base], x, y, 0, NULL, SCALE, SCALE);
			C2D_DrawImageAt(tile_img[id], x, y, 0, NULL, SCALE, SCALE);
			if (overlay >= 0) C2D_DrawImageAt(tile_img[overlay], x, y, 0, NULL, SCALE, SCALE);
			if (overlay2 >= 0) C2D_DrawImageAt(tile_img[overlay2], x, y, 0, NULL, SCALE, SCALE);
		}
	}
}

// 0 during the day, ramps to 1 over dusk (17:00-19:00), back to 0 over dawn (5:00-7:00).
float night_amount(float minutes)
{
	float h = minutes / 60.0f;
	if (h >= 7 && h < 17)  return 0;
	if (h >= 17 && h < 19) return (h - 17) / 2;
	if (h >= 5 && h < 7)   return 1 - (h - 5) / 2;
	return 1;
}

// Lighting is drawn over the tiles only. Characters are drawn afterwards with a matching tint
// (lighting_actor_tint), so the glowing lava never ends up on top of them.
// strength scales the whole effect: 1 outdoors, lower indoors (lamp-lit).
#define GLOW_R 255
#define GLOW_G 110
#define GLOW_B 40
#define GLOW_A 70
#define NIGHT_R 12
#define NIGHT_G 14
#define NIGHT_B 52
#define NIGHT_A 165

// ------------------------------------------------------------------------------------------------
// Lamps: light levels like Minecraft's. A lantern is level LAMP_LEVEL on its own tile and one less on each tile next to a
// lit one, so the light spreads out in steps and is gone LAMP_LEVEL tiles away. Trees, walls and roofs catch the light on
// their near side but stop it (lava, fences and signs don't). At night a lit tile loses part of the darkness and gets a
// soft white wash (white on purpose: there's no air on the Moon to tint the light), and characters standing in the light
// are lit too (lighting_actor_tint). The levels only depend on the map,
// so they're worked out again only when the map changes.
// ------------------------------------------------------------------------------------------------
#define LAMP_LEVEL  5       // a lantern's light level: it reaches LAMP_LEVEL - 1 tiles away
#define LAMP_CUT    0.8f    // at full light, how much of the night's darkness goes away
#define LAMP_R      255     // the white wash on lit tiles (the Moon has no atmosphere to colour the light)...
#define LAMP_G      255
#define LAMP_B      255
#define LAMP_A      60      // ...and how strong it is at full light (out of 255, times how dark it is)

static u8   light_level[SAVE_MAX_MAP_H][SAVE_MAX_MAP_W];
static int  light_for = -1, light_w, light_h;   // the map the levels were worked out for
static bool light_any;

static bool light_source(int tile) { return tile == T_LANTERN; }
static bool light_blocks(int tile)
{
	switch (tile) {
	case T_TREE: case T_WALL: case T_WINDOW: case T_DOOR: case T_ROOF: case T_EAVE: case T_IWALL: case T_SHELF:
		return true;
	default:
		return false;
	}
}

static void light_update(void)
{
	int m = map_current(), w = map_w(), h = map_h();
	if (m == light_for && w == light_w && h == light_h) return;
	light_for = m; light_w = w; light_h = h; light_any = false;
	memset(light_level, 0, sizeof(light_level));
	static s16 qx[SAVE_MAX_MAP_W * SAVE_MAX_MAP_H], qy[SAVE_MAX_MAP_W * SAVE_MAX_MAP_H];
	int head = 0, tail = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			if (light_source(map_tile(x, y))) { light_level[y][x] = LAMP_LEVEL; qx[tail] = x; qy[tail++] = y; light_any = true; }
	// Spread outwards one step at a time (all lamps start at the same level, so the first level a tile gets is its highest)
	static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
	while (head < tail) {
		int x = qx[head], y = qy[head], lv = light_level[y][x] - 1;
		head++;
		if (lv <= 0) continue;
		for (int d = 0; d < 4; d++) {
			int nx = x + dx[d], ny = y + dy[d];
			if (nx < 0 || ny < 0 || nx >= w || ny >= h || light_level[ny][nx] >= lv) continue;
			light_level[ny][nx] = (u8)lv;
			if (!light_blocks(map_tile(nx, ny))) { qx[tail] = nx; qy[tail++] = ny; }
		}
	}
}

// How lit a tile of the current map is by lamps: 0 (not at all) to 1 (a lantern's own tile). Squared, so the light is
// strong near the lamp and fades out quickly towards the edge of its reach (like Minecraft's brightness curve).
float lighting_level_at(int tx, int ty)
{
	light_update();
	if (tx < 0 || ty < 0 || tx >= light_w || ty >= light_h) return 0;
	float f = light_level[ty][tx] / (float)LAMP_LEVEL;
	return f * f;
}

void draw_lighting(int camx, int camy, int frame, float minutes, float strength)
{
	float n = night_amount(minutes) * strength;
	float sunset_glow = 4 * n * (1 - n);   // peaks halfway through dusk/dawn
	if (sunset_glow > 0.01f)
		C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(GLOW_R, GLOW_G, GLOW_B, (u8)(GLOW_A * sunset_glow)));
	if (n <= 0.01f) return;

	const int ts = TILE * SCALE;
	int x0 = first_tile(camx), x1 = last_tile(camx, TOP_W), y0 = first_tile(camy), y1 = last_tile(camy, TOP_H);
	bool lamps = false;
	light_update();
	if (light_any)
		for (int ty = y0; ty <= y1 && !lamps; ty++)
			for (int tx = x0; tx <= x1 && !lamps; tx++) lamps = lighting_level_at(tx, ty) > 0;
	if (!lamps) {
		C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(NIGHT_R, NIGHT_G, NIGHT_B, (u8)(NIGHT_A * n)));
	} else {   // the night tile by tile, thinner where lamps reach, with their warm wash on top
		for (int ty = y0; ty <= y1; ty++)
			for (int tx = x0; tx <= x1; tx++) {
				float lit = lighting_level_at(tx, ty);
				float x = tx * ts - camx, y = ty * ts - camy;
				C2D_DrawRectSolid(x, y, 0, ts, ts, C2D_Color32(NIGHT_R, NIGHT_G, NIGHT_B, (u8)(NIGHT_A * n * (1 - LAMP_CUT * lit))));
				if (lit > 0) C2D_DrawRectSolid(x, y, 0, ts, ts, C2D_Color32(LAMP_R, LAMP_G, LAMP_B, (u8)(LAMP_A * n * lit)));
			}
	}

	// Lava and the lanterns themselves glow through the dark: draw them again on top, fading in with the night
	C2D_ImageTint glow, lamp;
	C2D_AlphaImageTint(&glow, 0.8f * n);
	C2D_AlphaImageTint(&lamp, 0.9f * n);
	bool lava_alt = (frame / 40) % 2;
	for (int ty = y0; ty <= y1; ty++)
		for (int tx = x0; tx <= x1; tx++) {
			int t = map_tile(tx, ty);
			if (is_lava(t))
				C2D_DrawImageAt(tile_img[lava_alt ? T_LAVA1 : T_LAVA0], tx * ts - camx, ty * ts - camy, 0, &glow, SCALE, SCALE);
			else if (light_source(t))
				C2D_DrawImageAt(tile_img[t], tx * ts - camx, ty * ts - camy, 0, &lamp, SCALE, SCALE);
		}
}

// The same overlays as draw_lighting, combined into one tint colour for a sprite standing where lamps give it light
// `lit` (lighting_level_at its feet): sunset glow, then the night (thinner in lamplight), then the lamps' warm wash.
bool lighting_actor_tint(float minutes, float strength, float lit, C2D_ImageTint* out)
{
	float n = night_amount(minutes) * strength;
	const float layer[3][4] = {
		{ GLOW_R, GLOW_G, GLOW_B, GLOW_A / 255.0f * 4 * n * (1 - n) },
		{ NIGHT_R, NIGHT_G, NIGHT_B, NIGHT_A / 255.0f * n * (1 - LAMP_CUT * lit) },
		{ LAMP_R, LAMP_G, LAMP_B, LAMP_A / 255.0f * n * lit },
	};
	float pr = 0, pg = 0, pb = 0, blend = 0;   // colour times coverage, so each layer just goes on top
	for (int i = 0; i < 3; i++) {
		float a = layer[i][3];
		pr = pr * (1 - a) + layer[i][0] * a;
		pg = pg * (1 - a) + layer[i][1] * a;
		pb = pb * (1 - a) + layer[i][2] * a;
		blend = 1 - (1 - blend) * (1 - a);
	}
	if (blend < 0.01f) return false;
	C2D_PlainImageTint(out, C2D_Color32((u8)(pr / blend), (u8)(pg / blend), (u8)(pb / blend), 255), blend);
	return true;
}

void draw_sky_icon(float cx, float cy, float minutes)
{
	draw_icon(is_daytime(minutes) ? ICON_SUN : ICON_EARTH, cx - UI_CELL / 2, cy - UI_CELL / 2, 1, NULL);
}

void format_clock(char* out, size_t n, float minutes)
{
	int m = (int)minutes;
	snprintf(out, n, "%02d:%02d", (m / 60) % 24, m % 60);
}
