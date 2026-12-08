// The map on the bottom screen: the land around you seen from above, north up, with an arrow for you and marks
// for the spawn point and where you last died.
//
// It is a 256 x 256 texture, one texel per block, that wraps around: block (x, z) lives at texel (x & 255, z & 255),
// so as you walk the map only fills in the chunks that come into view and drawing just shifts where it starts
// reading (GPU_REPEAT). Each 16 x 16 tile remembers which chunk it shows; a tile whose chunk isn't loaded is dark.
// A block's map colour is the average colour of its top picture, so hand-painted art changes the map too. Slopes
// are shaded by comparing each column with the one north of it, and water darkens with depth.
//
// Tiles are built on the main thread (a couple a frame, after C3D_FrameBegin, so the GPU isn't reading the
// texture), and a block edit redoes its column at once.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define MAP_SIZE   256
#define TILES      (MAP_SIZE / 16)
#define MAP_Y      20                   // the map area on the bottom screen: below the header bar
#define MAP_H      (240 - MAP_Y)
#define TILES_PER_FRAME 2

static C3D_Tex s_tex;
static bool    s_ok, s_dirty;
static u8      s_top[MAP_SIZE * MAP_SIZE];      // the block seen from above (0 = unknown)
static u8      s_hgt[MAP_SIZE * MAP_SIZE];      // its height
static u8      s_depth[MAP_SIZE * MAP_SIZE];    // water above the ground (0 = dry)
typedef struct { int cx, cz; bool used, mapped; } Tile;
static Tile    s_tile[TILES * TILES];
static u8      s_col[MAX_BLOCKS][3];
static bool    s_hasCol[MAX_BLOCKS];
static int     s_zoom = 2;                      // screen pixels per block

static inline int imod(int a, int m) { int r = a % m; return r < 0 ? r + m : r; }
static inline int tidx(int x, int z) { return (z & (MAP_SIZE - 1)) * MAP_SIZE + (x & (MAP_SIZE - 1)); }

static void put_texel(int x, int z, u8 r, u8 g, u8 b)
{
	u16* px = (u16*)s_tex.data;
	// Memory row 0 is the texture's top (v = 1): block z is in row z & 255, at v = 1 - z / 256.
	px[tex_tiled_index(x & (MAP_SIZE - 1), z & (MAP_SIZE - 1), MAP_SIZE)] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
	s_dirty = true;
}

// The texel's colour from what's stored for it and its northern neighbour.
static void shade(int x, int z)
{
	int i = tidx(x, z);
	u8 id = s_top[i];
	if (!id) { put_texel(x, z, 24, 23, 30); return; }
	float k;
	if (s_depth[i]) {
		int d = s_depth[i] > 12 ? 12 : s_depth[i];
		k = 1.08f - d * 0.04f + (((x ^ z) & 1) ? 0.02f : 0);
	} else {
		int n = tidx(x, z - 1);
		int hn = s_top[n] ? s_hgt[n] : s_hgt[i];
		k = s_hgt[i] > hn ? 1.12f : s_hgt[i] < hn ? 0.80f : 0.96f;
	}
	int c[3];
	for (int j = 0; j < 3; j++) { c[j] = (int)(s_col[id][j] * k); if (c[j] > 255) c[j] = 255; }
	put_texel(x, z, c[0], c[1], c[2]);
}

// Reads one column of a loaded chunk into the stored arrays (doesn't shade).
static void read_column(const Chunk* c, int lx, int lz)
{
	int x = c->cx * 16 + lx, z = c->cz * 16 + lz, i = tidx(x, z);
	const u8* col = &c->blocks[BIDX(lx, 0, lz)];
	int y = CHUNK_H - 1, depth = 0;
	while (y > 0 && !s_hasCol[col[y]]) y--;
	int top = y;
	while (y > 0 && col[y] == B_WATER) { depth++; y--; }
	s_top[i] = depth ? B_WATER : col[top];
	if (!s_top[i]) s_top[i] = B_STONE;                  // a column with nothing in it (shouldn't happen)
	s_hgt[i] = (u8)top;
	s_depth[i] = (u8)(depth > 255 ? 255 : depth);
}

static void clear_tile(int t)
{
	int tx = (t % TILES) * 16, tz = (t / TILES) * 16;
	for (int z = 0; z < 16; z++)
		for (int x = 0; x < 16; x++) { s_top[tidx(tx + x, tz + z)] = 0; put_texel(tx + x, tz + z, 24, 23, 30); }
}

static void map_chunk(const Chunk* c)
{
	for (int lz = 0; lz < 16; lz++)
		for (int lx = 0; lx < 16; lx++) read_column(c, lx, lz);
	int ox = c->cx * 16, oz = c->cz * 16;
	for (int lz = 0; lz <= 16; lz++)                    // row 16: the next chunk's first row sees this one now
		for (int lx = 0; lx < 16; lx++) if (lz < 16 || s_top[tidx(ox + lx, oz + 16)]) shade(ox + lx, oz + lz);
}

void map_init(void)
{
	s_ok = C3D_TexInit(&s_tex, MAP_SIZE, MAP_SIZE, GPU_RGB565);
	if (!s_ok) return;
	C3D_TexSetFilter(&s_tex, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&s_tex, GPU_REPEAT, GPU_REPEAT);
	for (int t = 0; t < TILES * TILES; t++) clear_tile(t);
	memset(s_tile, 0, sizeof(s_tile));
	for (int b = 1; b < MAX_BLOCKS; b++) {
		const BlockDef* d = &blocks[b];
		if (!d->defined || d->shape == SHAPE_NONE || d->shape == SHAPE_CROSS) continue;   // plants and torches: see through
		s_hasCol[b] = render_texture_average(d->tex[FACE_UP], s_col[b]);
	}
	GSPGPU_FlushDataCache(s_tex.data, s_tex.size);
}

void map_reset(void)
{
	if (!s_ok) return;
	for (int t = 0; t < TILES * TILES; t++) clear_tile(t);
	memset(s_tile, 0, sizeof(s_tile));
	GSPGPU_FlushDataCache(s_tex.data, s_tex.size);
}

void map_exit(void)
{
	if (s_ok) C3D_TexDelete(&s_tex);
	s_ok = false;
}

// The chunks the map can show at the current zoom (plus one either side).
static void view_chunks(int* cx0, int* cz0, int* cx1, int* cz1)
{
	float hw = 160.0f / s_zoom, hh = MAP_H * 0.5f / s_zoom;
	*cx0 = (int)floorf(((float)player.x - hw) / 16) - 1; *cx1 = (int)floorf(((float)player.x + hw) / 16) + 1;
	*cz0 = (int)floorf(((float)player.z - hh) / 16) - 1; *cz1 = (int)floorf(((float)player.z + hh) / 16) + 1;
}

void map_update(void)
{
	if (!s_ok || !player.spawned) return;
	int cx0, cz0, cx1, cz1, budget = TILES_PER_FRAME;
	view_chunks(&cx0, &cz0, &cx1, &cz1);
	// Nearest first, so the middle of the map fills in first.
	int pcx = (int)floor(player.x) >> 4, pcz = (int)floor(player.z) >> 4;
	int reach = (cx1 - cx0 > cz1 - cz0 ? cx1 - cx0 : cz1 - cz0) / 2 + 1;
	for (int ring = 0; ring <= reach; ring++)
		for (int cz = pcz - ring; cz <= pcz + ring; cz++)
			for (int cx = pcx - ring; cx <= pcx + ring; cx++) {
				if (abs(cx - pcx) != ring && abs(cz - pcz) != ring) continue;
				if (cx < cx0 || cx > cx1 || cz < cz0 || cz > cz1) continue;
				int t = imod(cz, TILES) * TILES + imod(cx, TILES);
				Tile* tl = &s_tile[t];
				bool mine = tl->used && tl->cx == cx && tl->cz == cz;
				if (mine && tl->mapped) continue;
				const Chunk* c = world_chunk(cx, cz);
				if (c && budget > 0) {
					budget--;
					tl->used = true; tl->cx = cx; tl->cz = cz; tl->mapped = true;
					map_chunk(c);
				} else if (!mine) {
					clear_tile(t);
					tl->used = true; tl->cx = cx; tl->cz = cz; tl->mapped = false;
				}
			}
	if (s_dirty) { GSPGPU_FlushDataCache(s_tex.data, s_tex.size); s_dirty = false; }
}

void map_block_changed(int x, int z)
{
	if (!s_ok) return;
	const Tile* tl = &s_tile[imod(z >> 4, TILES) * TILES + imod(x >> 4, TILES)];
	if (!tl->mapped || tl->cx != (x >> 4) || tl->cz != (z >> 4)) return;
	const Chunk* c = world_chunk(x >> 4, z >> 4);
	if (!c) return;
	read_column(c, x & 15, z & 15);
	shade(x, z);
	if (s_top[tidx(x, z + 1)]) shade(x, z + 1);
}

// ---- drawing and buttons -------------------------------------------------------------------------------
#define BTN_Y 214
#define BTN_W 28
#define BTN_H 22
static const int s_btnX[3] = { 222, 254, 286 };   // zoom out, zoom in, info

static void marker_pos(float wx, float wz, float* sx, float* sy, bool* inside)
{
	*sx = 160 + (wx - (float)player.x) * s_zoom;
	*sy = MAP_Y + MAP_H * 0.5f + (wz - (float)player.z) * s_zoom;
	*inside = *sx >= 6 && *sx <= 314 && *sy >= MAP_Y + 6 && *sy <= 234;
	*sx = clampf(*sx, 6, 314);
	*sy = clampf(*sy, MAP_Y + 6, 234);
}

static void button(int i, const char* label, bool on)
{
	u32 fill = on ? C2D_Color32(60, 56, 76, 230) : C2D_Color32(40, 38, 52, 230);
	C2D_DrawRectSolid(s_btnX[i], BTN_Y, 0.5f, BTN_W, BTN_H, C2D_Color32(18, 17, 24, 255));
	C2D_DrawRectSolid(s_btnX[i] + 1, BTN_Y + 1, 0.5f, BTN_W - 2, BTN_H - 2, fill);
	hud_text(s_btnX[i] + BTN_W / 2, BTN_Y + 3, 0.5f, on ? C2D_Color32(235, 232, 245, 255) : C2D_Color32(110, 106, 126, 255),
	         C2D_AlignCenter, "%s", label);
}

void map_draw(void)
{
	if (!s_ok) return;
	// The texture: start reading where the map's top left corner is, wrapped into 0..1.
	// Whole blocks across (the last one may run off the screen), you in the middle of the map area.
	int wblocks = (320 + s_zoom - 1) / s_zoom, hblocks = (MAP_H + s_zoom - 1) / s_zoom;
	float left = (float)player.x - 160.0f / s_zoom, top = (float)player.z - MAP_H * 0.5f / s_zoom;
	float u0 = fmodf(left, MAP_SIZE); if (u0 < 0) u0 += MAP_SIZE;
	float v0 = fmodf(top, MAP_SIZE); if (v0 < 0) v0 += MAP_SIZE;
	Tex3DS_SubTexture sub = {
		.width = (u16)wblocks, .height = (u16)hblocks,
		.left = u0 / MAP_SIZE, .right = (u0 + wblocks) / MAP_SIZE,
		// top > bottom: Tex3DS reads top < bottom as a picture stored rotated, and citro2d would turn it.
		.top = 1.0f - v0 / MAP_SIZE, .bottom = 1.0f - (v0 + hblocks) / MAP_SIZE,
	};
	C2D_Image img = { &s_tex, &sub };
	// Darker at night.
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(6, 8, 20, 255), (1.0f - sky_daylight()) * 0.55f);
	C2D_DrawImageAt(img, 0, MAP_Y, 0.5f, &tint, (float)s_zoom, (float)s_zoom);

	// The spawn point: a small house.
	float sx, sy;
	bool in;
	if (world.has_spawn) {
		marker_pos(world.spawn_x + 0.5f, world.spawn_z + 0.5f, &sx, &sy, &in);
		u32 dark = C2D_Color32(20, 18, 26, 255), warm = C2D_Color32(250, 220, 140, 255);
		C2D_DrawRectSolid(sx - 4, sy - 2, 0.5f, 8, 7, dark);
		C2D_DrawTriangle(sx - 6, sy - 1, dark, sx + 6, sy - 1, dark, sx, sy - 8, dark, 0.5f);
		C2D_DrawRectSolid(sx - 3, sy - 1, 0.5f, 6, 5, warm);
		C2D_DrawTriangle(sx - 4.5f, sy - 1.5f, warm, sx + 4.5f, sy - 1.5f, warm, sx, sy - 6, warm, 0.5f);
	}
	// Where you died last: a red cross.
	if (player.has_death) {
		marker_pos(player.death_x + 0.5f, player.death_z + 0.5f, &sx, &sy, &in);
		u32 dark = C2D_Color32(20, 18, 26, 255), red = C2D_Color32(230, 70, 60, 255);
		C2D_DrawLine(sx - 4, sy - 4, dark, sx + 4, sy + 4, dark, 4, 0.5f);
		C2D_DrawLine(sx - 4, sy + 4, dark, sx + 4, sy - 4, dark, 4, 0.5f);
		C2D_DrawLine(sx - 3.5f, sy - 3.5f, red, sx + 3.5f, sy + 3.5f, red, 2, 0.5f);
		C2D_DrawLine(sx - 3.5f, sy + 3.5f, red, sx + 3.5f, sy - 3.5f, red, 2, 0.5f);
	}
	// You: an arrow pointing the way you face (yaw 0 = north = up).
	float cx = 160, cy = MAP_Y + MAP_H * 0.5f;
	float dx = sinf(player.yaw), dy = -cosf(player.yaw), qx = -dy, qy = dx;
	u32 edge = C2D_Color32(20, 18, 26, 255), fill = C2D_Color32(255, 255, 255, 255);
	C2D_DrawTriangle(cx + dx * 9, cy + dy * 9, edge, cx - dx * 6 + qx * 7, cy - dy * 6 + qy * 7, edge,
	                 cx - dx * 6 - qx * 7, cy - dy * 6 - qy * 7, edge, 0.5f);
	C2D_DrawTriangle(cx + dx * 6.5f, cy + dy * 6.5f, fill, cx - dx * 4 + qx * 4.5f, cy - dy * 4 + qy * 4.5f, fill,
	                 cx - dx * 4 - qx * 4.5f, cy - dy * 4 - qy * 4.5f, fill, 0.5f);

	// The header: day and time, where you are.
	C2D_DrawRectSolid(0, 0, 0.5f, 320, MAP_Y, C2D_Color32(36, 33, 46, 255));
	int h = (int)((world.time % DAY_TICKS + 6000) % DAY_TICKS * 24 / DAY_TICKS), m = (int)((world.time % 1000) * 60 / 1000);
	hud_text(6, 3, 0.45f, C2D_Color32(250, 236, 190, 255), 0, "Day %d  %02d:%02d", (int)(world.time / DAY_TICKS) + 1, h, m);
	hud_text(314, 3, 0.45f, C2D_Color32(200, 196, 214, 255), C2D_AlignRight, "%d, %d, %d",
	         (int)floor(player.x), (int)floor(player.y), (int)floor(player.z));
	button(0, "-", s_zoom > 2);
	button(1, "+", s_zoom < 4);
	button(2, "i", true);
}

// Which map button is at (x, y): 0 zoom out, 1 zoom in, 2 info; -1 none.
int map_button_at(int x, int y)
{
	if (y < BTN_Y - 4 || y > BTN_Y + BTN_H + 4) return -1;
	for (int i = 0; i < 3; i++) if (x >= s_btnX[i] - 2 && x < s_btnX[i] + BTN_W + 2) return i;
	return -1;
}

void map_zoom(int step)
{
	s_zoom += step;
	if (s_zoom < 2) s_zoom = 2;
	if (s_zoom > 4) s_zoom = 4;
}
