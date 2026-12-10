// The 3D world on the top screen.
//
// Every dream is one static mesh built when it loads: each grid cell is a column whose top is a floor, with side
// walls wherever a neighbour is lower and an optional ceiling. All textures share one atlas
// (romfs:/gfx/textures.t3x, built from gfx/textures/*.png and gfx/objects/*.png), so the world is one draw call per
// eye, plus one for the standing objects (rebuilt every frame to face the camera).
// Nearest-neighbour filtering and per-vertex fog give the low-fi look.
//
// The old-game look (game.txt): each eye is drawn into an off-screen RGBA8 picture of (400 / pixel_size) x
// (240 / pixel_size), and citro2d stretches it onto the screen with sharp pixels (the same render-to-texture setup
// as mGBA's and TIC-80's 3DS ports). The shader adds wobble (corners snapped to that picture's pixels) and warp
// (affine textures). (A 16-bit colour option was removed: no hardware-tested project uses a 16-bit screen with
// citro3d.)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <tex3ds.h>
#include "game.h"
#include "world_shbin.h"

#define DISPLAY_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

#define FOV_DEG     60.0f
#define NEAR_PLANE  0.02f    // eye shift at full 3D (0.48 x iod = 0.16) + near-plane corner (1.5 x near) must stay < player RADIUS 0.2
// warp: corners nearer than this (or behind the eye) are mapped as if this far (world.v.pica). Was 0.25 until
// looking up and down (2026-12-08): looking down fills the screen with floor right at your feet, where the warp
// bent the boards wildly as you tilted; within a tile the textures now stay nearly straight.
#define WARP_MIN_W  1.0f
#define WOBBLE_NEAR 1.5f    // wobble (vertex snapping): none nearer than this, all from WOBBLE_NEAR + WOBBLE_RAMP
#define WOBBLE_RAMP 1.0f
#define FAR_PLANE   64.0f
#define SKY_SIDES   12      // the gradient sky's cone has this many sides
#define SKY_R       8.0f    // and this size (any size inside FAR_PLANE looks the same: it moves with you)
#define SKY_TOP_Y   (0.6f * SKY_R)   // where the gradient reaches sky_top (about the top of the view)
#define SKY_VERTS_PER_SIDE 12
#define SCREEN_DIST 2.0f     // stereo: distance that sits at the screen surface

// Surface brightness by facing, so corners read without real lighting.
#define SHADE_TOP   1.00f
#define SHADE_NS    0.82f
#define SHADE_EW    0.66f
#define SHADE_CEIL  0.55f

#define MAX_TEX      128   // pictures in the atlas (PNGs)
#define MAX_SHEET    256   // extra frames cut from sprite sheets (name_xN.png), listed after them
#define MAX_PICS     (MAX_TEX + MAX_SHEET)
#define TEX_NAME_LEN 32

typedef struct { float pos[3]; float uv[2]; float col[3]; } Vertex;
typedef struct { float u[4], v[4]; } Corners;   // top-left, top-right, bottom-left, bottom-right

static DVLB_s*           s_dvlb;
static shaderProgram_s   s_prog;
static int               s_locProj, s_locView, s_locFog, s_locFogDir, s_locSnap, s_locWarp, s_locUvOff;
static float             s_time;               // seconds, for animation (wraps every hour)
static float             s_bright = 1.0f;      // this frame's light (breathe), texture stage 1
static float             s_fogStart, s_fogScale;   // this frame's fog uniform (the sky draw turns fog off and back)
static C3D_RenderTarget* s_left;               // the top screen itself
static C3D_RenderTarget* s_right;

// The old-game look, from game.txt. The defaults here are "off"; game.txt switches it on.
static int               s_pixel   = 1;        // pixel_size: 1 = full resolution, 2 = half, ... 4
static float             s_wobble  = 0.0f;     // wobble: corners snap to a grid of this many picture pixels (0 = off)
static float             s_warp    = 0.0f;     // warp: 0 = textures in correct perspective .. 1 = fully affine
static int               s_fps     = 60;       // frame_rate: 60 or 30

static C3D_Tex           s_eyeTex[2];          // each eye's off-screen picture
static C3D_RenderTarget* s_eyeTgt[2];
static Tex3DS_SubTexture s_eyeSub;             // the part of the texture that holds the picture
#define PHOTO_W 200                            // the wake screen's photograph of the last view
#define PHOTO_H 120
static C3D_Tex           s_photoTex;
static C3D_RenderTarget* s_photoTgt;           // NULL if there was no video memory for it (no photo then)
static Tex3DS_SubTexture s_photoSub;
static bool              s_hasPhoto;
static int               s_rw, s_rh;           // the picture's size in pixels
static bool              s_direct;             // pixel_size 1: draw straight onto the screen, as before 4a

static float             s_warp_now(void);
// A texture's mode follows warp (projection lets the shader's texcoord0w through, see world.v.pica); the Settings
// page can change warp while playing.
static void tex_mode(C3D_Tex* t)
{
	t->param = (t->param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(s_warp_now() > 0.0f ? GPU_TEX_PROJECTION : GPU_TEX_2D);
}
// Clips shown on tiles and things (Dream.videos), opened by render_build.
static Video             s_vids[MAX_DREAM_VIDEOS];
#define VID_QUADS 64                           // objects and things showing one clip
static Vertex*           s_bbv;                // their quads, VID_QUADS a clip
static int               s_vidCount[MAX_DREAM_VIDEOS];
static float             s_vidLast;
static C3D_Tex           s_atlas;
static Tex3DS_Texture    s_t3x;
static Corners           s_uv[MAX_PICS];
static u16               s_size[MAX_PICS][2];   // pixels
static char              s_names[MAX_PICS][TEX_NAME_LEN];   // "" for a sheet's extra frames
static int               s_numTex;              // pictures, then the sheets' extra frames
static u16               s_sheetFirst[MAX_TEX]; // a sprite sheet's extra frames: s_sheetFirst .. + s_sheetExtra - 1
static u8                s_sheetExtra[MAX_TEX];

static Vertex*           s_vbo;
static int               s_vcount;
static Vertex*           s_bb;                 // standing objects, refilled every frame to face the camera
static int               s_bbcount;
static Vertex*           s_models;             // every model of the dream (things.c), in its own units, one after another
static int               s_modelStart[MAX_MODELS], s_modelCount[MAX_MODELS];
static Vertex*           s_sky;                // the gradient sky (sky_top), then the sky picture band (sky_picture)
static int               s_skycount;           // gradient vertices (0 = none)
static int               s_skypiccount;        // picture vertices after them (0 = none)
static int               s_skypic;             // the picture's texture

// The dream's mesh in groups: kind -1 = every face that doesn't move; then one group per tile kind with frames or
// scroll, holding its faces that use the top picture (its floor, and its sides when side = top). Then each cell with
// wall effects (tile_has_fx) on its own, as it moves by itself: its still faces, and its animated ones if it has any.
// x = -1 for the groups that hold every cell of a kind; anim = frames/scroll apply.
// anim: ANIM_TOP = the top picture's frames / scroll (and the sides', when side = top), ANIM_SIDE = the side
// picture's own frames (a sprite sheet as the side picture).
enum { ANIM_NONE, ANIM_TOP, ANIM_SIDE };
// variant (2026-12-09): a random_frames kind's moving faces are split into VARIANTS groups, each cell in the one
// cell_variant picks (scattered), and each group picks its picture on its own, so a room of them shows all sorts at
// once (the user: "a room of binary ... all kinds of different number"). -1 = every cell (the usual).
#define VARIANTS 8
typedef struct { int kind, start, count, x, z, anim, first, nranges, variant; } Group;
static Group             s_groups[2 * MAX_TILES * VARIANTS + 1 + 3 * MAX_FX_CELLS];
static int               s_numGroups;
// Culling (the user's request, 2026-12-08: the pier, 52 x 55 tiles of water, drew every tile every frame though the
// fog ends 16 tiles out). The map is cut into CHUNK x CHUNK blocks; each group (not a wall-effect cell's) keeps its
// faces block by block, a Range each, one after another in the buffer, and draw_group draws only the runs of blocks
// chunk_visibility found on screen and not lost in the fog. Wall-effect cells are tested alone (box_visible).
#define CHUNK       8
#define CHUNK_END(a, n) ((a) + CHUNK < (n) ? (a) + CHUNK : (n))   // a block's far edge, cut at the map's edge
#define MAX_CHUNKS  ((MAP_MAX_W / CHUNK) * (MAP_MAX_H / CHUNK))
typedef struct { int start, count, chunk; } Range;
#define MAX_RANGES (2 * (2 * MAX_TILES + 1) * MAX_CHUNKS)   // variants take more, while there's room (render_build)
static Range             s_ranges[MAX_RANGES];
static int               s_numRanges, s_chunksW, s_chunksH;
static float             s_chunkBox[MAX_CHUNKS][6];   // x0, x1, z0, z1, y0, y1 of what each block holds
static bool              s_chunkVis[MAX_CHUNKS];      // for the eye being drawn
static int               s_chunksDrawn;               // blocks drawn in the last eye (for render_stats)
static bool              s_fx[MAP_MAX_H][MAP_MAX_W];   // the cells drawn with their wall effects (the first MAX_FX_CELLS)
// Cells that look partly see-through this frame (wall_shy, wall_fade): drawn after everything else, far ones first.
typedef struct { int group; float alpha, dist2; } Faded;
static Faded             s_faded[2 * MAX_FX_CELLS];
static int               s_numFaded;
// Scrolling needs a picture that repeats, which the atlas can't do: each scroll kind loads its picture alone
// (romfs:/gfx/single/<name>.t3x, made by the Makefile for every gfx/textures PNG) with wrap = repeat.
static C3D_Tex           s_scrollTex[MAX_TILES];
static Corners           s_scrollUV[MAX_TILES];
static bool              s_scrollOk[MAX_TILES];
static C3D_Tex*          s_scrollFrames[MAX_TILES];   // a sliding sprite sheet: every frame as its own repeating picture
static C2D_TextBuf       s_capBuf;             // floating captions

// ---- textures ---------------------------------------------------------------------------------

static void inset(float* u, float* v, float cu, float cv, float du, float dv)
{
	// Pull a corner half a texel toward the middle so nearest filtering never picks a neighbour in the atlas.
	*u += (*u < cu) ? du : -du;
	*v += (*v < cv) ? dv : -dv;
}

// A sprite sheet (the user's request, 2026-12-08): a picture whose name ends in _xN (N 2..16, e.g. flower_x4) holds N
// frames side by side, equally wide. Its own entry becomes the first frame, and the others are added after every
// picture (no names), so the rest of the game treats them as pictures of the frame's size; dream.c plays them in turn.
static int sheet_frames_in_name(const char* name, int width)
{
	const char* x = strrchr(name, '_');
	if (!x || x[1] != 'x' || !x[2]) return 0;
	int n = 0;
	for (const char* p = x + 2; *p; p++) {
		if (*p < '0' || *p > '9') return 0;
		n = n * 10 + (*p - '0');
		if (n > 99) return 0;
	}
	return (n >= 2 && n <= MAX_FRAMES && width % n == 0) ? n : 0;
}

// Frame j of n of picture i's corners (cut from its whole corners before the half-texel inset).
static void sheet_corners(Corners* out, const float raw[4][2], int j, int n)
{
	float a = (float)j / n, b = (float)(j + 1) / n;
	for (int k = 0; k < 2; k++) {
		float f = k ? b : a;
		out->u[k]     = raw[0][0] + (raw[1][0] - raw[0][0]) * f;   // along the top edge
		out->v[k]     = raw[0][1] + (raw[1][1] - raw[0][1]) * f;
		out->u[2 + k] = raw[2][0] + (raw[3][0] - raw[2][0]) * f;   // along the bottom edge
		out->v[2 + k] = raw[2][1] + (raw[3][1] - raw[2][1]) * f;
	}
	float cu = (out->u[0] + out->u[3]) / 2, cv = (out->v[0] + out->v[3]) / 2;
	for (int i = 0; i < 4; i++) inset(&out->u[i], &out->v[i], cu, cv, 0.5f / s_atlas.width, 0.5f / s_atlas.height);
}

static bool load_textures(char* err, size_t errlen)
{
	FILE* f = fopen("romfs:/gfx/textures.t3x", "rb");
	if (!f) { snprintf(err, errlen, "Missing romfs:/gfx/textures.t3x\n(are there PNGs in gfx/textures/?)"); return false; }
	s_t3x = Tex3DS_TextureImportStdio(f, &s_atlas, NULL, false);
	fclose(f);
	if (!s_t3x) { snprintf(err, errlen, "Couldn't load the texture atlas"); return false; }
	C3D_TexSetFilter(&s_atlas, GPU_NEAREST, GPU_NEAREST);

	f = fopen("romfs:/gfx/textures.txt", "rb");
	if (!f) { snprintf(err, errlen, "Missing romfs:/gfx/textures.txt"); return false; }
	char line[64];
	s_numTex = 0;
	int count = (int)Tex3DS_GetNumSubTextures(s_t3x);
	while (fgets(line, sizeof(line), f) && s_numTex < MAX_TEX && s_numTex < count) {
		line[strcspn(line, "\r\n")] = '\0';
		if (!line[0]) continue;
		snprintf(s_names[s_numTex], TEX_NAME_LEN, "%.31s", line);
		const Tex3DS_SubTexture* sub = Tex3DS_GetSubTexture(s_t3x, s_numTex);
		s_size[s_numTex][0] = sub->width;
		s_size[s_numTex][1] = sub->height;
		Corners* c = &s_uv[s_numTex];
		Tex3DS_SubTextureTopLeft(sub, &c->u[0], &c->v[0]);
		Tex3DS_SubTextureTopRight(sub, &c->u[1], &c->v[1]);
		Tex3DS_SubTextureBottomLeft(sub, &c->u[2], &c->v[2]);
		Tex3DS_SubTextureBottomRight(sub, &c->u[3], &c->v[3]);
		float cu = (c->u[0] + c->u[3]) / 2, cv = (c->v[0] + c->v[3]) / 2;
		for (int i = 0; i < 4; i++) inset(&c->u[i], &c->v[i], cu, cv, 0.5f / s_atlas.width, 0.5f / s_atlas.height);
		s_numTex++;
	}
	fclose(f);
	if (s_numTex == 0) { snprintf(err, errlen, "No world textures (gfx/textures/ is empty)"); return false; }

	// Sprite sheets: cut each into its frames.
	int pictures = s_numTex;
	for (int i = 0; i < pictures; i++) {
		s_sheetExtra[i] = 0;
		int n = sheet_frames_in_name(s_names[i], s_size[i][0]);
		if (!n || s_numTex + n - 1 > MAX_PICS) continue;
		const Tex3DS_SubTexture* sub = Tex3DS_GetSubTexture(s_t3x, i);
		float raw[4][2];
		Tex3DS_SubTextureTopLeft(sub, &raw[0][0], &raw[0][1]);
		Tex3DS_SubTextureTopRight(sub, &raw[1][0], &raw[1][1]);
		Tex3DS_SubTextureBottomLeft(sub, &raw[2][0], &raw[2][1]);
		Tex3DS_SubTextureBottomRight(sub, &raw[3][0], &raw[3][1]);
		int fw = s_size[i][0] / n;
		sheet_corners(&s_uv[i], raw, 0, n);
		s_size[i][0] = fw;
		s_sheetFirst[i] = s_numTex;
		s_sheetExtra[i] = n - 1;
		for (int j = 1; j < n; j++, s_numTex++) {
			sheet_corners(&s_uv[s_numTex], raw, j, n);
			s_size[s_numTex][0] = fw;
			s_size[s_numTex][1] = s_size[i][1];
			s_names[s_numTex][0] = '\0';
		}
	}
	return true;
}

int render_sheet_frames(int tex, int* out, int max)
{
	if (tex < 0 || tex >= MAX_TEX || tex >= s_numTex) return 0;
	int n = 0;
	for (int j = 0; j < s_sheetExtra[tex] && n < max; j++) out[n++] = s_sheetFirst[tex] + j;
	return n;
}

int render_find_texture(const char* name)
{
	if (!name[0]) return -1;
	for (int i = 0; i < s_numTex; i++) if (!strcmp(s_names[i], name)) return i;
	return -1;
}

void render_texture_size(int tex, int* w, int* h)
{
	if (tex < 0 || tex >= s_numTex) { *w = *h = 32; return; }
	*w = s_size[tex][0] ? s_size[tex][0] : 32;
	*h = s_size[tex][1] ? s_size[tex][1] : 32;
}

// ---- mesh -------------------------------------------------------------------------------------

// out = NULL only counts. cell: whose light the next faces take; vcell / vshade (if not NULL, parallel to out) record
// it and each vertex's shade for light_refresh.
// pick: with random_frames, only the wall pieces in variant pick - 1 (0 = every piece; see piece_variant).
typedef struct { Vertex* out; int n; float r, g, b; u16 cell; u16* vcell; float* vshade; int pick; } Emit;

// Which of render.c's VARIANTS a wall piece is in (random_frames): from its face's middle and its bottom, so each
// picture-sized piece of a tall wall picks on its own (the user saw 2-high walls make columns of one number,
// 2026-12-09). dream_view.js pieceVariant copies it.
static int piece_variant(float ax, float az, float bx, float bz, float bot)
{
	int a = (int)floorf((ax + bx) * 2.0f + 0.5f), b = (int)floorf((az + bz) * 2.0f + 0.5f), c = (int)floorf(bot * 4.0f + 0.5f);
	u32 h = (u32)a * 73856093u ^ (u32)b * 19349663u ^ (u32)c * 83492791u;
	h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
	return (int)(h % 8u);
}

static void put(Emit* e, float x, float y, float z, float u, float v, float shade)
{
	if (e->out) {
		Vertex* vx = &e->out[e->n];
		vx->pos[0] = x; vx->pos[1] = y; vx->pos[2] = z;
		vx->uv[0] = u;  vx->uv[1] = v;
		vx->col[0] = e->r * shade; vx->col[1] = e->g * shade; vx->col[2] = e->b * shade;
		if (e->vcell) { e->vcell[e->n] = e->cell; e->vshade[e->n] = shade; }
	}
	e->n++;
}

// A quad from four corners given as top-left, top-right, bottom-left, bottom-right (as the viewer sees it).
static void quad(Emit* e, const float p[4][3], const float uv[4][2], float shade)
{
	static const int order[6] = { 0, 2, 3, 0, 3, 1 };
	for (int i = 0; i < 6; i++) {
		int k = order[i];
		put(e, p[k][0], p[k][1], p[k][2], uv[k][0], uv[k][1], shade);
	}
}

// Horizontal face over cell (x, z) at height y; the texture's top edge faces north.
static void flat(Emit* e, int x, int z, float y, const Corners* c, float shade)
{
	const float p[4][3] = { { x, y, z }, { x + 1, y, z }, { x, y, z + 1 }, { x + 1, y, z + 1 } };
	const float uv[4][2] = { { c->u[0], c->v[0] }, { c->u[1], c->v[1] }, { c->u[2], c->v[2] }, { c->u[3], c->v[3] } };
	quad(e, p, uv, shade);
}

// Vertical face from (ax, az) on the viewer's left to (bx, bz) on the right, spanning y_lo..y_hi. A texture is one
// tile wide and (height / width) tiles tall, so a 32x64 door covers two tiles of wall. The atlas can't repeat, so the
// face is split into texture-sized pieces stacked from the bottom (a door stands on the floor); the last piece at the
// top shows only the lower part of the texture.
static void wall(Emit* e, float ax, float az, float bx, float bz, float y_lo, float y_hi, int tex, const Corners* c,
                 float shade)
{
	float seg = (float)s_size[tex][1] / (s_size[tex][0] ? s_size[tex][0] : 1);
	if (seg < 0.25f) seg = 0.25f;
	float bot = y_lo;
	while (bot < y_hi - 0.001f) {
		float top = bot + seg;
		if (top > y_hi) top = y_hi;
		float f = (top - bot) / seg;   // fraction of the texture used, from its bottom edge
		if (e->pick && piece_variant(ax, az, bx, bz, bot) != e->pick - 1) { bot = top; continue; }
		const float p[4][3] = { { ax, top, az }, { bx, top, bz }, { ax, bot, az }, { bx, bot, bz } };
		const float uv[4][2] = {
			{ c->u[2] + (c->u[0] - c->u[2]) * f, c->v[2] + (c->v[0] - c->v[2]) * f },
			{ c->u[3] + (c->u[1] - c->u[3]) * f, c->v[3] + (c->v[1] - c->v[3]) * f },
			{ c->u[2], c->v[2] }, { c->u[3], c->v[3] },
		};
		quad(e, p, uv, shade);
		bot = top;
	}
}

// Standing objects: upright pictures turned to face the camera's direction (not tilted up or down).
// The gradient sky (dream setting sky_top): a cylinder around the eye, `sky` at the horizon (eye height) and below,
// `sky_top` from SKY_TOP_Y up (0.6 x radius = 31 degrees up, about the top of the view, since you can't look up),
// capped above and below by cones. It's drawn first in each eye with a view that only turns (so it never gets nearer),
// untextured, unfogged and without writing depth, so everything else draws over it. The fog still fades the world
// toward `sky`, which is the horizon's colour.
static void build_sky(const Dream* d)
{
	s_skycount = s_skypiccount = 0;
	Vertex* v = s_sky;
	// sky_picture: a band from the horizon to the top of the view, the picture repeated sky_repeat times around
	// (4 pieces each, since the atlas can't repeat). Cut-out pixels show the gradient (or the plain sky) behind.
	if (d->sky_pic >= 0) {
		const Corners* c = &s_uv[d->sky_pic];
		int segs = d->sky_repeat * 4;
		Vertex* pv = s_sky + SKY_SIDES * SKY_VERTS_PER_SIDE;
		for (int i = 0; i < segs; i++) {
			float a0 = 2.0f * (float)M_PI * i / segs, a1 = 2.0f * (float)M_PI * (i + 1) / segs;
			float f0 = (i % 4) / 4.0f, f1 = (i % 4 + 1) / 4.0f;   // across this repeat of the picture
			float r = SKY_R * 0.98f;
			const float p[4][3] = {
				{ r * cosf(a0), SKY_TOP_Y, r * sinf(a0) }, { r * cosf(a1), SKY_TOP_Y, r * sinf(a1) },
				{ r * cosf(a0), 0.0f,      r * sinf(a0) }, { r * cosf(a1), 0.0f,      r * sinf(a1) },
			};
			const float uv[4][2] = {
				{ c->u[0] + (c->u[1] - c->u[0]) * f0, c->v[0] }, { c->u[0] + (c->u[1] - c->u[0]) * f1, c->v[0] },
				{ c->u[2] + (c->u[3] - c->u[2]) * f0, c->v[2] }, { c->u[2] + (c->u[3] - c->u[2]) * f1, c->v[2] },
			};
			Emit e = { pv, 0, 1.0f, 1.0f, 1.0f };
			quad(&e, p, uv, 1.0f);
			pv += e.n;
		}
		s_skypiccount = segs * 6;
		s_skypic = d->sky_pic;
		GSPGPU_FlushDataCache(s_sky + SKY_SIDES * SKY_VERTS_PER_SIDE, s_skypiccount * sizeof(Vertex));
	}
	if (!d->has_sky_top || d->sky_top == d->sky) return;
	float hr = ((d->sky >> 16) & 0xFF) / 255.0f, hg = ((d->sky >> 8) & 0xFF) / 255.0f, hb = (d->sky & 0xFF) / 255.0f;
	float tr = ((d->sky_top >> 16) & 0xFF) / 255.0f, tg = ((d->sky_top >> 8) & 0xFF) / 255.0f, tb = (d->sky_top & 0xFF) / 255.0f;
	for (int i = 0; i < SKY_SIDES; i++) {
		float a0 = 2.0f * (float)M_PI * i / SKY_SIDES, a1 = 2.0f * (float)M_PI * (i + 1) / SKY_SIDES;
		Vertex h0 = { { SKY_R * cosf(a0), 0.0f, SKY_R * sinf(a0) }, { 0, 0 }, { hr, hg, hb } };
		Vertex h1 = { { SKY_R * cosf(a1), 0.0f, SKY_R * sinf(a1) }, { 0, 0 }, { hr, hg, hb } };
		Vertex u0 = { { SKY_R * cosf(a0), SKY_TOP_Y, SKY_R * sinf(a0) }, { 0, 0 }, { tr, tg, tb } };
		Vertex u1 = { { SKY_R * cosf(a1), SKY_TOP_Y, SKY_R * sinf(a1) }, { 0, 0 }, { tr, tg, tb } };
		Vertex top = { { 0.0f, SKY_R, 0.0f }, { 0, 0 }, { tr, tg, tb } };
		Vertex bot = { { 0.0f, -SKY_R, 0.0f }, { 0, 0 }, { hr, hg, hb } };
		*v++ = h0; *v++ = h1; *v++ = u1;     // the gradient band
		*v++ = h0; *v++ = u1; *v++ = u0;
		*v++ = u0; *v++ = u1; *v++ = top;    // overhead
		*v++ = h0; *v++ = bot; *v++ = h1;    // below the horizon
	}
	s_skycount = SKY_SIDES * SKY_VERTS_PER_SIDE;
	GSPGPU_FlushDataCache(s_sky, s_skycount * sizeof(Vertex));
}

// Which frame to show now: 0 = the picture itself, 1.. = its frames list.
static int frame_now(float fps, int num_frames) { return num_frames ? (int)(s_time * fps) % (num_frames + 1) : 0; }

// random_frames (the user's request, 2026-12-09: switch "randomly" between a sheet's or chosen pictures): each step
// (1 / fps seconds) a picture picked by a hash of the step and salt (the tile kind's letter, or a thing's name), so
// every cell of a kind shows the same one, repeats can happen, and it is the same on both eyes. The Dream Maker's
// view (dream_view.js frameNow) copies it.
static int frame_pick(float fps, int num_frames, bool rnd, int salt)
{
	if (!num_frames || !rnd) return frame_now(fps, num_frames);
	u32 x = (u32)(int)(s_time * fps) * 2654435761u ^ (u32)salt * 40503u;
	x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
	return (int)(x % (u32)(num_frames + 1));
}
static int tile_frame(const TileDef* t, int n) { return frame_pick(t->fps, n, t->random_frames, (u8)t->ch); }
// One of VARIANTS for cell (x, z), scattered (dream_view.js cellVariant copies it).
static int cell_variant(int x, int z)
{
	u32 h = (u32)x * 73856093u ^ (u32)z * 19349663u;
	h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
	return (int)(h % VARIANTS);
}
// The salt for a mesh group's (or a cell's) own pick: variant v of the kind (v < 0: the kind as a whole).
static int variant_frame(const TileDef* t, int n, int v)
{
	return frame_pick(t->fps, n, t->random_frames, (u8)t->ch + (v >= 0 ? 256 * (v + 1) : 0));
}
static int thing_salt(const ThingDef* k) { return 1000 + (u8)k->name[0] * 31 + (u8)k->name[1]; }

// Wall effects: how far cell (x, z) of kind t is lifted now (wall_hover + wall_bob). Each cell's phase comes from its
// position, like the objects'.
static float cell_phase(int x, int z) { return (x + 0.5f) * 1.7f + (z + 0.5f) * 2.3f; }
static float cell_lift(const TileDef* t, int x, int z)
{
	return t->wall_hover + t->wall_bob * sinf(2.0f * (float)M_PI * s_time / 3.0f + cell_phase(x, z));
}

static void light_face(Emit* e, int level);
static int  cell_light(int x, int z);
static bool tile_lit_now(int kind);

// Standing objects, with their tile kind's bob / hover / pulse / shy and object_frames. Each object's own phase comes
// from its position, so a row of them doesn't move in step. Lit by their tile's lamp light; the object of a glowing
// tile (the lamp itself) at full light.
static bool s_cull = true;   // game.txt "cull = off" draws every block and object (to compare, or if culling ever misbehaves)
static float s_shRoll, s_shPitch, s_shYaw, s_shUp;   // the shake (shake_setup)
static void make_view(C3D_Mtx* m, const Player* p, float eye_y, bool move);
static void view_planes(const C3D_Mtx* proj, const C3D_Mtx* view, C3D_FVec out[4]);
static bool box_in_planes(const C3D_FVec pl[4], const float b[6], float m);

// iod: the 3D slider's eye distance (0 = one eye), for which eyes' views an object must be outside to be left out.
static void build_billboards(const Dream* d, const Player* pl, float iod)
{
	Emit e = { s_bb, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	// Objects and things showing a clip go to that clip's own run of quads (drawn with its texture), at full light:
	// they read as screens. Corners = the clip's frame in its texture, inset half a texel.
	Emit ev[MAX_DREAM_VIDEOS];
	Corners vc[MAX_DREAM_VIDEOS];
	for (int v = 0; v < MAX_DREAM_VIDEOS; v++) {
		ev[v] = e;
		ev[v].out = s_bbv + v * VID_QUADS * 6;
		const Video* vid = &s_vids[v];
		if (!vid->file) continue;
		float tw = vid->tex.width, th = vid->tex.height;
		float u0 = 0.5f / tw, u1 = (vid->w - 0.5f) / tw, v0 = 1.0f - 0.5f / th, v1 = 1.0f - (vid->h - 0.5f) / th;
		vc[v] = (Corners){ { u0, u1, u0, u1 }, { v0, v0, v1, v1 } };
	}
	// Objects outside the view (behind you, off to the sides, above or below) are left out too (2026-12-09: the
	// user's Orchard spent 3.5 ms a frame on trees behind and beside you). The side planes of each eye's view, as
	// draw_eye makes them (the tilted projection of the direct path is the same frustum turned on the screen).
	C3D_FVec planes[2][4];
	int eyes = s_cull ? (iod > 0.0f ? 2 : 1) : 0;
	for (int i = 0; i < eyes; i++) {
		C3D_Mtx proj, view;
		Mtx_PerspStereo(&proj, C3D_AngleFromDegrees(FOV_DEG), (float)TOP_W / TOP_H, NEAR_PLANE, FAR_PLANE,
		                i ? iod : -iod, SCREEN_DIST, false);
		make_view(&view, pl, pl->cam_y + EYE_HEIGHT + 0.03f * pl->bob_amt * sinf(pl->bob), true);
		view_planes(&proj, &view, planes[i]);
	}
	float rx = cosf(pl->yaw), rz = sinf(pl->yaw);   // the camera's right
	// Objects wholly past the fog's end ahead are left out (the user's orchard, 2026-12-08: 630 trees). As with the
	// map's blocks (box_visible), only where the sky behind them is the fog colour: with a gradient sky or a sky
	// picture only those whose top is below the eye. Along the ground ahead, as world.v.pica measures the fog.
	float yaw = pl->yaw + s_shYaw, fx = sinf(yaw), fz = -cosf(yaw);
	float fog_end = s_fogScale > 0.0f ? s_fogStart + 1.0f / s_fogScale : 1e9f;
	bool plain_sky = !s_skycount && !s_skypiccount;
	float eye_y = pl->cam_y + EYE_HEIGHT;
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		const TileDef* t = &d->tiles[o->tile];
		float top = o->y + t->hover + fabsf(t->bob) + o->h * (1.0f + t->pulse);
		if ((o->x - pl->x) * fx + (o->z - pl->z) * fz - o->w > fog_end + 0.05f && (plain_sky || top < eye_y))
			continue;
		if (eyes) {   // its box: half its width (it turns to face you) around its spot, from its lowest to highest
			float r = o->w * (1.0f + t->pulse) * 0.5f, lift = fabsf(t->wall_hover) + fabsf(t->wall_bob);
			const float b[6] = { o->x - r, o->x + r, o->z - r, o->z + r,
			                     o->y + fminf(t->hover, 0.0f) - fabsf(t->bob) - lift, top + lift };
			if (!box_in_planes(planes[0], b, 0.25f) && (eyes < 2 || !box_in_planes(planes[1], b, 0.25f))) continue;
		}
		float phase = o->x * 1.7f + o->z * 2.3f;
		float scale = t->pulse != 0.0f ? 1.0f + t->pulse * sinf(2.0f * (float)M_PI * s_time / 2.2f + phase) : 1.0f;
		if (t->shy > 0.0f) {   // shrinks away over the last 0.75 tiles as you come close
			float dx = pl->x - o->x, dz = pl->z - o->z;
			float k = (sqrtf(dx * dx + dz * dz) - t->shy) / 0.75f;
			scale *= k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
		}
		if (scale < 0.02f) continue;
		float y = o->y + t->hover + (t->bob != 0.0f ? t->bob * sinf(2.0f * (float)M_PI * s_time / 3.0f + phase) : 0.0f);
		int cx = (int)o->x, cz = (int)o->z;
		if (s_fx[cz][cx]) y += cell_lift(t, cx, cz);   // it rides its tile's bob and hover
		Emit* out = &e;
		const Corners* c;
		if (t->video >= 0 && s_vids[t->video].file) {
			out = &ev[t->video];
			if (out->n >= VID_QUADS * 6) continue;
			c = &vc[t->video];
			light_face(out, MAX_GLOW);
		} else {
			// Each object its own pick with random_frames (salted by its cell), like the floors' variants.
			int f = frame_pick(t->fps, t->num_obj_frames, t->random_frames, (u8)t->ch + 256 * (VARIANTS + 1 + (int)o->z * MAP_MAX_W + (int)o->x));
			c = &s_uv[f ? t->obj_frames[f - 1] : o->tex];
			light_face(out, tile_lit_now(o->tile) ? MAX_GLOW : cell_light(cx, cz));
		}
		float w = o->w * scale, h = o->h * scale;
		float hx = rx * w / 2, hz = rz * w / 2;
		const float p[4][3] = {
			{ o->x - hx, y + h, o->z - hz }, { o->x + hx, y + h, o->z + hz },
			{ o->x - hx, y,     o->z - hz }, { o->x + hx, y,     o->z + hz },
		};
		const float uv[4][2] = { { c->u[0], c->v[0] }, { c->u[1], c->v[1] }, { c->u[2], c->v[2] }, { c->u[3], c->v[3] } };
		quad(out, p, uv, SHADE_TOP);
	}
	// Things with a picture (things.c), the same way; one that turns toward where it goes ("face") shows its picture
	// mirrored while heading left across the view (paint them facing right).
	for (int i = 0; i < d->num_things; i++) {
		const Thing* t = &d->things[i];
		const ThingDef* k = &d->thing_defs[t->def];
		bool vid = k->video >= 0 && s_vids[k->video].file;
		if ((k->pic < 0 && !vid) || k->model >= 0 || t->scale < 0.02f) continue;
		int cx = (int)floorf(t->x), cz = (int)floorf(t->z);
		Emit* out = &e;
		const Corners* c;
		if (vid) {
			out = &ev[k->video];
			if (out->n >= VID_QUADS * 6) continue;
			c = &vc[k->video];
			light_face(out, MAX_GLOW);
		} else {
			int f = frame_pick(k->fps, k->num_frames, k->random_frames, thing_salt(k) + 7919 * i);
			c = &s_uv[f ? k->frames[f - 1] : k->pic];
			light_face(out, dream_tile(d, cx, cz) ? cell_light(cx, cz) : 0);
		}
		float w = t->w * t->scale, h = t->h * t->scale, y = t->y + t->lift;
		bool flip = k->face && sinf(t->yaw) * rx - cosf(t->yaw) * rz < 0.0f;
		int a = flip ? 1 : 0, b = flip ? 0 : 1, cl = flip ? 3 : 2, cr = flip ? 2 : 3;
		float hx = rx * w / 2, hz = rz * w / 2;
		const float p[4][3] = {
			{ t->x - hx, y + h, t->z - hz }, { t->x + hx, y + h, t->z + hz },
			{ t->x - hx, y,     t->z - hz }, { t->x + hx, y,     t->z + hz },
		};
		const float uv[4][2] = { { c->u[a], c->v[a] }, { c->u[b], c->v[b] }, { c->u[cl], c->v[cl] }, { c->u[cr], c->v[cr] } };
		quad(out, p, uv, SHADE_TOP);
	}
	s_bbcount = e.n;
	if (s_bbcount) GSPGPU_FlushDataCache(s_bb, s_bbcount * sizeof(Vertex));
	for (int v = 0; v < MAX_DREAM_VIDEOS; v++) {
		s_vidCount[v] = ev[v].n;
		if (ev[v].n) GSPGPU_FlushDataCache(ev[v].out, ev[v].n * sizeof(Vertex));
	}
}

// ---- box models (model.c) ----
// Each face's corners as the viewer outside sees them (top-left, top-right, bottom-left, bottom-right), as corner
// numbers of model_box_corner: bit 0 east, bit 1 top, bit 2 south. A top's picture has its top edge to the north.
static const u8 BOX_FACES[FACE_COUNT][4] = {
	{ 2, 3, 6, 7 },   // top
	{ 4, 5, 0, 1 },   // bottom
	{ 3, 2, 1, 0 },   // north
	{ 6, 7, 4, 5 },   // south
	{ 7, 3, 5, 1 },   // east
	{ 2, 6, 0, 4 },   // west
};
static const float BOX_SHADE[FACE_COUNT] = { SHADE_TOP, SHADE_CEIL, SHADE_NS, SHADE_NS, SHADE_EW, SHADE_EW };

// Every model's faces in model units, coloured by tint x shade (the light comes from texture stage 1 per thing).
static int build_models(const Dream* d, Vertex* out)
{
	Emit e = { out, 0, 1, 1, 1, 0, NULL, NULL };
	Grade tint;   // a box's tint multiplies its pictures, so like light it takes only the dream's hue and saturation
	grade_make(&tint, 1.0f, d->saturation, d->hue, 0.0f);
	for (int m = 0; m < d->num_models; m++) {
		const Model* md = &d->models[m];
		s_modelStart[m] = e.n;
		for (int i = 0; i < md->num_boxes; i++) {
			const Box* b = &md->boxes[i];
			float corner[8][3];
			for (int c = 0; c < 8; c++) model_box_corner(b, c, corner[c]);
			u32 bt = grade_rgb(&tint, b->tint);
			e.r = ((bt >> 16) & 0xFF) / 255.0f; e.g = ((bt >> 8) & 0xFF) / 255.0f; e.b = (bt & 0xFF) / 255.0f;
			for (int f = 0; f < FACE_COUNT; f++) {
				if (b->tex[f] < 0) continue;
				const Corners* c = &s_uv[b->tex[f]];
				float p[4][3], uv[4][2];
				for (int k = 0; k < 4; k++) {
					for (int j = 0; j < 3; j++) p[k][j] = corner[BOX_FACES[f][k]][j];
					uv[k][0] = c->u[k]; uv[k][1] = c->v[k];
				}
				quad(&e, p, uv, BOX_SHADE[f]);
			}
		}
		s_modelCount[m] = e.n - s_modelStart[m];
	}
	return e.n;
}

static void free_models(void)
{
	if (s_models) linearFree(s_models);
	s_models = NULL;
	memset(s_modelCount, 0, sizeof(s_modelCount));
}

static float neighbour_top(const Dream* d, int x, int z)
{
	const TileDef* t = dream_tile(d, x, z);
	return t ? t->height : d->bottom;
}

static bool moving(const TileDef* t) { return t->num_frames > 0 || t->has_scroll; }
// Which group the side faces of kind t go in: with the top's (side = top), their own (a sheet as the side), or still.
static int side_anim(const TileDef* t)
{
	if (moving(t) && t->side == t->top) return ANIM_TOP;
	return (t->num_side_frames > 0 && t->side != t->top) ? ANIM_SIDE : ANIM_NONE;
}

// The corners to use for a face of tile kind ti with picture tex: the scroll picture's own (0..1, repeating) when it
// scrolls, else its place in the atlas.
static const Corners* corners_for(const TileDef* t, int ti, int tex)
{
	return (t->has_scroll && tex == t->top && s_scrollOk[ti]) ? &s_scrollUV[ti] : &s_uv[tex];
}

// ---- lamp light (Minecraft-style) ----
// Each glowing tile (glow N) that gives light right now is light level N; every tile next to a lit one gets one less
// (a flood fill, light_update). A tile standing more than 1 above the one the light comes from (a wall) is lit itself
// but doesn't pass the light on; a glowing tile always does. Every face takes the light of the tile it faces (a top or
// roof its own tile's, a side the neighbour's in front of it), in whole-tile steps, like Minecraft without smooth
// lighting.
// Flicker (the user's request, 2026-12-06): a glowing tile that shows a lamp picture (game.txt lamp_pictures) in some
// of its frames / object_frames gives light only while it shows one, so a flickering lamp flickers its light and
// something that turns into a lamp lights up. When that changes, light_refresh floods again and rewrites the mesh's
// vertex colours (each vertex remembers its cell and its face's shade in s_vcell / s_vshade).
static u8     s_lit[MAP_MAX_H][MAP_MAX_W];   // light level 0..MAX_GLOW of each cell
static float  s_dark;                         // the dream's darkness (0 = lighting off)
static float  s_levelRGB[MAX_GLOW + 1][3];    // the colour of each light level (before shading)
static u64    s_glowOn;                       // the tile kinds giving light now, a bit each (MAX_TILES = 64)
static char   s_lampNames[160] = "lamp";      // game.txt lamp_pictures
static bool   s_isLamp[MAX_PICS];
static u16*   s_vcell;                        // per mesh vertex: the cell whose light it takes (z * MAP_MAX_W + x)
static float* s_vshade;                       // per mesh vertex: its face's shade

static bool is_lamp(int tex) { return tex >= 0 && tex < MAX_PICS && s_isLamp[tex]; }
static int  cell_light(int x, int z) { return s_lit[z][x]; }
static bool tile_lit_now(int kind) { return (s_glowOn >> kind) & 1; }

// Does tile kind t give light now?
static bool glow_on(const TileDef* t)
{
	if (t->glow <= 0) return false;
	bool switches = is_lamp(t->object) || is_lamp(t->top);
	for (int i = 0; i < t->num_obj_frames; i++) switches = switches || is_lamp(t->obj_frames[i]);
	for (int i = 0; i < t->num_frames; i++) switches = switches || is_lamp(t->frames[i]);
	if (!switches) return true;   // never shows a lamp picture: always lit (a glowing floor, say)
	int f = tile_frame(t, t->num_obj_frames);
	if (t->object >= 0 && is_lamp(f ? t->obj_frames[f - 1] : t->object)) return true;
	f = tile_frame(t, t->num_frames);
	return is_lamp(f ? t->frames[f - 1] : t->top);
}

static u64 glow_mask(const Dream* d)
{
	u64 m = 0;
	for (int i = 0; i < d->num_tiles; i++) if (glow_on(&d->tiles[i])) m |= 1ULL << i;
	return m;
}

static void light_update(const Dream* d)
{
	static u8 spread[MAP_MAX_H][MAP_MAX_W];    // the level a cell passes on (0 for walls the light only reached)
	static const int dx[4] = { 0, 0, -1, 1 }, dz[4] = { -1, 1, 0, 0 };
	memset(s_lit, 0, sizeof(s_lit));
	memset(spread, 0, sizeof(spread));
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			const TileDef* t = dream_tile(d, x, z);
			if (t && ((s_glowOn >> d->cells[z][x]) & 1)) spread[z][x] = s_lit[z][x] = (u8)t->glow;
		}
	// Brightest first: the cells passing on level L give their neighbours L - 1, which the next round passes on.
	for (int L = MAX_GLOW; L > 1; L--)
		for (int z = 0; z < d->h; z++)
			for (int x = 0; x < d->w; x++) {
				if (spread[z][x] != L) continue;
				const TileDef* a = dream_tile(d, x, z);
				for (int i = 0; i < 4; i++) {
					int nx = x + dx[i], nz = z + dz[i];
					const TileDef* b = dream_tile(d, nx, nz);
					if (!b) continue;
					if (s_lit[nz][nx] < L - 1) s_lit[nz][nx] = (u8)(L - 1);
					if (b->height <= a->height + 1.0f && spread[nz][nx] < L - 1) spread[nz][nx] = (u8)(L - 1);
				}
			}
}

// The dream's light settings: the colour of each level. Light level to brightness is Minecraft's curve:
// 15 = 1, 14 = 0.78, 10 = 0.33, 7 = 0.18, 0 = 0. Colour = light x ((1 - darkness) + darkness x curve x lamp_colour).
static void light_setup(const Dream* d)
{
	s_dark = d->darkness;
	for (int L = 0; L <= MAX_GLOW; L++) {
		float f = 1.0f - (float)L / MAX_GLOW, b = (1.0f - f) / (f * 3.0f + 1.0f);
		for (int i = 0; i < 3; i++) {
			float light = ((d->light >> (16 - 8 * i)) & 0xFF) / 255.0f, lamp = ((d->lamp_colour >> (16 - 8 * i)) & 0xFF) / 255.0f;
			s_levelRGB[L][i] = light * ((1.0f - s_dark) + s_dark * b * lamp);
		}
	}
	s_glowOn = glow_mask(d);
	light_update(d);
}

// Sets the colour of the faces emitted next to that of a light level.
static void light_face(Emit* e, int level)
{
	e->r = s_levelRGB[level][0]; e->g = s_levelRGB[level][1]; e->b = s_levelRGB[level][2];
}

// ...to cell (x, z)'s light, or (ox, oz)'s if there's no tile at (x, z) (a face toward the outside takes its own).
static void light_cell(const Dream* d, Emit* e, int x, int z, int ox, int oz)
{
	if (!dream_tile(d, x, z)) { x = ox; z = oz; }
	e->cell = (u16)(z * MAP_MAX_W + x);
	light_face(e, s_lit[z][x]);
}

// Once a frame, before drawing: if a lamp has switched on or off, light the dream again.
static void light_refresh(const Dream* d)
{
	if (s_dark <= 0.0f || !s_vbo || !s_vcell) return;
	u64 m = glow_mask(d);
	if (m == s_glowOn) return;
	s_glowOn = m;
	light_update(d);
	for (int i = 0; i < s_vcount; i++) {
		int c = s_vcell[i];
		const float* rgb = s_levelRGB[s_lit[c / MAP_MAX_W][c % MAP_MAX_W]];
		float sh = s_vshade[i];
		s_vbo[i].col[0] = rgb[0] * sh; s_vbo[i].col[1] = rgb[1] * sh; s_vbo[i].col[2] = rgb[2] * sh;
	}
	GSPGPU_FlushDataCache(s_vbo, s_vcount * sizeof(Vertex));
}

// game.txt's lamp_pictures, once the pictures are loaded.
static void find_lamps(void)
{
	char names[sizeof(s_lampNames)];
	snprintf(names, sizeof(names), "%s", s_lampNames);
	for (char* s = strtok(names, ", \t"); s; s = strtok(NULL, ", \t")) {
		int tex = render_find_texture(s);
		if (tex < 0) continue;
		s_isLamp[tex] = true;   // a lamp sprite sheet: every frame of it is a lamp
		for (int j = 0; j < s_sheetExtra[tex]; j++) s_isLamp[s_sheetFirst[tex] + j] = true;
	}
}

// What stays behind a cell with wall effects when it moves, shrinks or fades away: the hole it leaves, filled as if the
// cell were a floor at the height of its lowest neighbour (a copy of that floor), with the sides of the neighbours
// around it carried down to that floor. Neighbours that have wall effects themselves are left out (they could be
// fading too). Nothing if no neighbour is lower (then the hole shows through, e.g. a corner of an outer wall).
static void cell_base(const Dream* d, Emit* e, int x, int z, const TileDef* t)
{
	static const int dx[4] = { 0, 0, -1, 1 }, dz[4] = { -1, 1, 0, 0 };
	const TileDef* low = NULL;
	for (int i = 0; i < 4; i++) {
		const TileDef* n = dream_tile(d, x + dx[i], z + dz[i]);
		if (n && (!low || n->height < low->height)) low = n;
	}
	if (!low || low->height >= t->height - 0.01f) return;
	float base = low->height;
	light_cell(d, e, x, z, x, z);   // everything here faces into this cell
	flat(e, x, z, base, &s_uv[low->top], SHADE_TOP);
	// Each neighbour's face toward this cell (as render draws that neighbour's own side there), from the base up to
	// where its own side starts showing (this cell's top), listed left-to-right as seen from inside this cell.
	for (int i = 0; i < 4; i++) {
		int nx = x + dx[i], nz = z + dz[i];
		const TileDef* n = dream_tile(d, nx, nz);
		if (!n || s_fx[nz][nx] || n->height <= base + 0.01f) continue;
		float top = n->height < t->height ? n->height : t->height;
		const Corners* c = &s_uv[n->side];
		if (i == 0)      wall(e, x,     z,     x + 1, z,     base, top, n->side, c, SHADE_NS);   // the north one's south face
		else if (i == 1) wall(e, x + 1, z + 1, x,     z + 1, base, top, n->side, c, SHADE_NS);   // the south one's north face
		else if (i == 2) wall(e, x,     z + 1, x,     z,     base, top, n->side, c, SHADE_EW);   // the west one's east face
		else             wall(e, x + 1, z,     x + 1, z + 1, base, top, n->side, c, SHADE_EW);   // the east one's west face
	}
}

// The inside of a walk_through cell (2026-12-09: the user walked in and found no floor or walls): a floor at the
// height you walk at there, with the picture of the floor it came from, and each solid neighbour's side facing into
// it from that floor up to this cell's top (above that the neighbour draws its own side). Open toward other
// walk_through cells and toward cells with wall effects (they have their own). Like cell_base.
static void walk_inside(const Dream* d, Emit* e, int x, int z, const TileDef* t)
{
	static const int dx[4] = { 0, 0, -1, 1 }, dz[4] = { -1, 1, 0, 0 };
	float base = d->floor_h[z][x];
	if (base >= t->height - 0.01f) return;
	light_cell(d, e, x, z, x, z);
	flat(e, x, z, base, &s_uv[d->tiles[d->floor_kind[z][x]].top], SHADE_TOP);
	for (int i = 0; i < 4; i++) {
		int nx = x + dx[i], nz = z + dz[i];
		const TileDef* n = dream_tile(d, nx, nz);
		if (!n || n->walk_through || s_fx[nz][nx] || n->height <= base + 0.01f) continue;
		float top = n->height < t->height ? n->height : t->height;
		const Corners* c = &s_uv[n->side];
		if (i == 0)      wall(e, x,     z,     x + 1, z,     base, top, n->side, c, SHADE_NS);
		else if (i == 1) wall(e, x + 1, z + 1, x,     z + 1, base, top, n->side, c, SHADE_NS);
		else if (i == 2) wall(e, x,     z + 1, x,     z,     base, top, n->side, c, SHADE_EW);
		else             wall(e, x + 1, z,     x + 1, z + 1, base, top, n->side, c, SHADE_EW);
	}
}

// Emits (or with out = NULL counts) the faces of one group (see Group) that belong to the cells x0..x1-1, z0..z1-1.
static int build(const Dream* d, Vertex* out, const Group* g, int x0, int z0, int x1, int z1)
{
	Emit e = { out, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	if (out && s_vcell) { e.vcell = s_vcell + (out - s_vbo); e.vshade = s_vshade + (out - s_vbo); }
	e.pick = g->variant >= 0 && g->x < 0 ? g->variant + 1 : 0;
	for (int z = z0; z < z1; z++) {
		for (int x = x0; x < x1; x++) {
			const TileDef* t = dream_tile(d, x, z);
			if (!t) continue;
			if (s_fx[z][x] && g->kind == -1 && g->x < 0) cell_base(d, &e, x, z, t);
			else if (t->walk_through && g->kind == -1 && g->x < 0) walk_inside(d, &e, x, z, t);
			if (s_fx[z][x] ? (g->x != x || g->z != z) : g->x >= 0) continue;
			// A split random_frames group: the top by its cell's variant, the wall pieces each by their own (wall()).
			bool top_here = !e.pick || cell_variant(x, z) == g->variant;
			int ti = d->cells[z][x];
			// A face belongs to this group if its kind and its animation match: faces of a cell with effects are
			// all of its kind; elsewhere only moving faces are (the rest are kind -1).
			int kind = s_fx[z][x] ? ti : -1;
			int top_anim = moving(t) ? ANIM_TOP : ANIM_NONE, sides = side_anim(t);
			float h = t->height;
			light_cell(d, &e, x, z, x, z);
			if (top_here && g->anim == top_anim && g->kind == (top_anim ? ti : kind)) flat(&e, x, z, h, corners_for(t, ti, t->top), SHADE_TOP);
			// A roof with the top's picture moves with it (frames, a sheet, scroll), and with random_frames picks on its
			// own, apart from the floor under it (2026-12-09: the user's 1010101 roofs stayed still).
			int ceil_anim = top_anim && t->ceil_tex == t->top ? ANIM_TOP : ANIM_NONE;
			bool roof_here = !e.pick || piece_variant(x, z, x + 1, z + 1, t->ceiling) == e.pick - 1;
			if (t->has_ceiling && roof_here && g->anim == ceil_anim && g->kind == (ceil_anim ? ti : kind))
				flat(&e, x, z, t->ceiling, ceil_anim ? corners_for(t, ti, t->ceil_tex) : &s_uv[t->ceil_tex], SHADE_CEIL);
			if (g->anim != sides || g->kind != (sides ? ti : kind)) continue;

			// Sides, each listed left-to-right as seen from outside the column. A bobbing cell's sides reach down
			// another |wall_bob| (a piece below, hidden under the floor until it rises), so no gap opens under it.
			const Corners* c = corners_for(t, ti, t->side);
			float drop = s_fx[z][x] ? fabsf(t->wall_bob) : 0.0f;
			float n;
			if ((n = neighbour_top(d, x, z - 1)) < h) {   // north face
				light_cell(d, &e, x, z - 1, x, z);
				wall(&e, x + 1, z, x, z, n, h, t->side, c, SHADE_NS);
				if (drop > 0.0f) wall(&e, x + 1, z, x, z, n - drop, n, t->side, c, SHADE_NS);
			}
			if ((n = neighbour_top(d, x, z + 1)) < h) {   // south face
				light_cell(d, &e, x, z + 1, x, z);
				wall(&e, x, z + 1, x + 1, z + 1, n, h, t->side, c, SHADE_NS);
				if (drop > 0.0f) wall(&e, x, z + 1, x + 1, z + 1, n - drop, n, t->side, c, SHADE_NS);
			}
			if ((n = neighbour_top(d, x - 1, z)) < h) {   // west face
				light_cell(d, &e, x - 1, z, x, z);
				wall(&e, x, z, x, z + 1, n, h, t->side, c, SHADE_EW);
				if (drop > 0.0f) wall(&e, x, z, x, z + 1, n - drop, n, t->side, c, SHADE_EW);
			}
			if ((n = neighbour_top(d, x + 1, z)) < h) {   // east face
				light_cell(d, &e, x + 1, z, x, z);
				wall(&e, x + 1, z + 1, x + 1, z, n, h, t->side, c, SHADE_EW);
				if (drop > 0.0f) wall(&e, x + 1, z + 1, x + 1, z, n - drop, n, t->side, c, SHADE_EW);
			}
		}
	}
	return e.n;
}

static void free_scroll_textures(void)
{
	for (int i = 0; i < MAX_TILES; i++) {
		if (s_scrollOk[i] && !s_scrollFrames[i]) C3D_TexDelete(&s_scrollTex[i]);
		s_scrollOk[i] = false;
		if (s_scrollFrames[i]) {
			for (int j = 0; j <= MAX_FRAMES; j++) if (s_scrollFrames[i][j].data) C3D_TexDelete(&s_scrollFrames[i][j]);
			free(s_scrollFrames[i]);
			s_scrollFrames[i] = NULL;
		}
	}
}

// A sliding sprite sheet (2026-12-09): the GPU repeats a whole texture, never a part of one, so each frame of the sheet
// (its single texture as loaded into s_scrollTex[ti], the sheet at the corners c) is copied into a texture of its own,
// frame-sized (both sides a power of two, 8 or more: dream.c checks), repeating, in the dream's colours. Then the
// sheet's texture is freed and s_scrollUV becomes a whole frame. Texels are tiled (8 x 8, Morton order inside, memory
// row 0 = the picture's top), so this goes texel by texel; sheets are small.
static u32 tiled_rgba(int x, int y, int w)
{
	u32 tile = ((y >> 3) * (w >> 3) + (x >> 3)) * 64;
	int mx = x & 7, my = y & 7;
	return tile + ((mx & 1) | ((my & 1) << 1) | ((mx & 2) << 1) | ((my & 2) << 2) | ((mx & 4) << 2) | ((my & 4) << 3));
}

static bool cut_scroll_sheet(const Dream* d, int ti, Corners* c)
{
	const TileDef* t = &d->tiles[ti];
	C3D_Tex* src = &s_scrollTex[ti];
	int n = t->scroll_sheet + 1, fw, fh;
	render_texture_size(t->top, &fw, &fh);   // one frame
	if (src->fmt != GPU_RGBA8 || fw < 8 || fh < 8 || n > MAX_FRAMES + 1) return false;
	int x0 = (int)(c->u[0] * src->width + 0.5f), y0 = (int)((1.0f - c->v[0]) * src->height + 0.5f);
	if (x0 + n * fw > src->width || y0 + fh > src->height) return false;
	C3D_Tex* fr = calloc(MAX_FRAMES + 1, sizeof(C3D_Tex));
	if (!fr) return false;
	const u32* s = src->data;
	for (int j = 0; j < n; j++) {
		if (!C3D_TexInit(&fr[j], fw, fh, GPU_RGBA8)) {
			for (int k = 0; k < j; k++) C3D_TexDelete(&fr[k]);
			free(fr);
			return false;
		}
		u32* o = fr[j].data;
		for (int y = 0; y < fh; y++)
			for (int x = 0; x < fw; x++) o[tiled_rgba(x, y, fw)] = s[tiled_rgba(x0 + j * fw + x, y0 + y, src->width)];
		if (d->grade.on) grade_texels(&d->grade, o, o, fw * fh);
		GSPGPU_FlushDataCache(o, fw * fh * 4);
		C3D_TexSetFilter(&fr[j], GPU_NEAREST, GPU_NEAREST);
		C3D_TexSetWrap(&fr[j], GPU_REPEAT, GPU_REPEAT);
	}
	C3D_TexDelete(src);
	s_scrollFrames[ti] = fr;
	*c = (Corners){ { 0, 1, 0, 1 }, { 1, 1, 0, 0 } };
	return true;
}

// Loads tile kind ti's top picture alone, repeating. A missing file just means it doesn't scroll.
static void load_scroll_texture(const Dream* d, int ti)
{
	char path[64];
	snprintf(path, sizeof(path), "romfs:/gfx/single/%s.t3x", s_names[d->tiles[ti].top]);
	FILE* f = fopen(path, "rb");
	if (!f) return;
	Tex3DS_Texture t3x = Tex3DS_TextureImportStdio(f, &s_scrollTex[ti], NULL, false);
	fclose(f);
	if (!t3x) return;
	const Tex3DS_SubTexture* sub = Tex3DS_GetSubTexture(t3x, 0);
	Corners* c = &s_scrollUV[ti];
	Tex3DS_SubTextureTopLeft(sub, &c->u[0], &c->v[0]);
	Tex3DS_SubTextureTopRight(sub, &c->u[1], &c->v[1]);
	Tex3DS_SubTextureBottomLeft(sub, &c->u[2], &c->v[2]);
	Tex3DS_SubTextureBottomRight(sub, &c->u[3], &c->v[3]);
	Tex3DS_TextureFree(t3x);
	if (d->tiles[ti].scroll_sheet && !cut_scroll_sheet(d, ti, c)) {   // can't cut it: it doesn't slide
		C3D_TexDelete(&s_scrollTex[ti]);
		return;
	}
	if (s_scrollFrames[ti]) { s_scrollOk[ti] = true; return; }   // the frames were graded as they were cut
	C3D_TexSetFilter(&s_scrollTex[ti], GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&s_scrollTex[ti], GPU_REPEAT, GPU_REPEAT);
	if (d->grade.on && s_scrollTex[ti].fmt == GPU_RGBA8) {   // the dream's colours, as on the atlas
		int n = s_scrollTex[ti].width * s_scrollTex[ti].height;
		grade_texels(&d->grade, s_scrollTex[ti].data, s_scrollTex[ti].data, n);
		GSPGPU_FlushDataCache(s_scrollTex[ti].data, n * 4);
	}
	s_scrollOk[ti] = true;
}

// The dream's colours on the pictures (grade.c). The atlas as loaded is kept in s_atlasOrig the first time a dream
// changes its colours, and every graded dream is made from that, so grades never pile up. Without the memory for the
// copy the pictures stay as painted (the sky and light colours are still graded).
static u32* s_atlasOrig;
static bool s_atlasGraded;
static void grade_atlas(const Dream* d)
{
	if (s_atlas.fmt != GPU_RGBA8 || (!d->grade.on && !s_atlasGraded)) return;
	int n = s_atlas.width * s_atlas.height;
	if (!s_atlasOrig) {
		if (!d->grade.on || !(s_atlasOrig = malloc(n * 4))) return;
		memcpy(s_atlasOrig, s_atlas.data, n * 4);
	}
	if (d->grade.on) grade_texels(&d->grade, s_atlasOrig, s_atlas.data, n);
	else memcpy(s_atlas.data, s_atlasOrig, n * 4);
	s_atlasGraded = d->grade.on;
	GSPGPU_FlushDataCache(s_atlas.data, n * 4);
}

// Called after C3D_FrameBegin (the GPU is done with the old mesh and textures).
bool render_build(const Dream* d)
{
	grade_atlas(d);
	if (s_vbo) { linearFree(s_vbo); s_vbo = NULL; }
	free(s_vcell); s_vcell = NULL;
	free(s_vshade); s_vshade = NULL;
	free_scroll_textures();
	for (int i = 0; i < d->num_tiles; i++) if (d->tiles[i].has_scroll) load_scroll_texture(d, i);
	for (int i = 0; i < MAX_DREAM_VIDEOS; i++) {
		video_close(&s_vids[i]);
		s_vidCount[i] = 0;
		if (i < d->num_videos && !video_open(&s_vids[i], d->videos[i], true))
			dream_warn((Dream*)d, "clip \"%s\" couldn't be opened (too big or broken?)", d->videos[i]);
		if (s_vids[i].file && d->grade.on) s_vids[i].grade = &d->grade;   // in the dream's colours too
	}
	free_models();
	int mcount = build_models(d, NULL);
	if (mcount && (s_models = linearAlloc(mcount * sizeof(Vertex)))) {
		build_models(d, s_models);
		GSPGPU_FlushDataCache(s_models, mcount * sizeof(Vertex));
	} else memset(s_modelCount, 0, sizeof(s_modelCount));   // no memory: no models drawn

	// Lamp light: the lamps as they are now (light_refresh follows them from the next frame).
	light_setup(d);

	// The cells with wall effects (in the same order dream.c counts them for its warning).
	memset(s_fx, 0, sizeof(s_fx));
	int fx = 0;
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++)
			if (fx < MAX_FX_CELLS && d->cells[z][x] != NO_TILE && tile_has_fx(&d->tiles[d->cells[z][x]])) {
				s_fx[z][x] = true;
				fx++;
			}

	s_numGroups = 0;
	s_numRanges = 0;
	s_vcount = 0;
	s_chunksW = (d->w + CHUNK - 1) / CHUNK;
	s_chunksH = (d->h + CHUNK - 1) / CHUNK;
	int nchunks = s_chunksW * s_chunksH;
	for (int k = -1; k < d->num_tiles; k++)
		for (int anim = ANIM_NONE; anim <= ANIM_SIDE; anim++) {
			if ((k < 0) != (anim == ANIM_NONE)) continue;
			if (anim == ANIM_TOP && !moving(&d->tiles[k])) continue;
			if (anim == ANIM_SIDE && side_anim(&d->tiles[k]) != ANIM_SIDE) continue;
			// A random_frames kind in VARIANTS groups, if the ranges have room for them all; else one.
			bool split = anim != ANIM_NONE && d->tiles[k].random_frames && s_numRanges + VARIANTS * nchunks <= MAX_RANGES;
			for (int v = split ? 0 : -1; v < (split ? VARIANTS : 0); v++) {
				Group g = { k, s_vcount, 0, -1, -1, anim, s_numRanges, 0, v };
				for (int c = 0; c < nchunks; c++) {   // block by block
					int x0 = (c % s_chunksW) * CHUNK, z0 = (c / s_chunksW) * CHUNK;
					int n = build(d, NULL, &g, x0, z0, CHUNK_END(x0, d->w), CHUNK_END(z0, d->h));
					if (!n) continue;
					s_ranges[s_numRanges++] = (Range){ s_vcount, n, c };
					s_vcount += n;
					g.count += n;
				}
				if (!g.count) continue;
				g.nranges = s_numRanges - g.first;
				s_groups[s_numGroups++] = g;
			}
		}
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			if (!s_fx[z][x]) continue;
			for (int anim = ANIM_NONE; anim <= ANIM_SIDE; anim++) {
				Group g = { d->cells[z][x], s_vcount, 0, x, z, anim, 0, 0, cell_variant(x, z) };
				if (!(g.count = build(d, NULL, &g, x, z, x + 1, z + 1))) continue;
				s_groups[s_numGroups++] = g;
				s_vcount += g.count;
			}
		}
	if (s_vcount == 0) return true;
	s_vbo = linearAlloc(s_vcount * sizeof(Vertex));
	if (!s_vbo) { s_vcount = 0; s_numGroups = 0; return false; }
	s_vcell = malloc(s_vcount * sizeof(u16));    // without these the lamps just don't flicker
	s_vshade = malloc(s_vcount * sizeof(float));
	if (!s_vcell || !s_vshade) { free(s_vcell); free(s_vshade); s_vcell = NULL; s_vshade = NULL; }
	for (int g = 0; g < s_numGroups; g++) {
		const Group* gr = &s_groups[g];
		if (!gr->nranges) { build(d, s_vbo + gr->start, gr, gr->x, gr->z, gr->x + 1, gr->z + 1); continue; }
		for (int i = 0; i < gr->nranges; i++) {
			const Range* r = &s_ranges[gr->first + i];
			int x0 = (r->chunk % s_chunksW) * CHUNK, z0 = (r->chunk / s_chunksW) * CHUNK;
			build(d, s_vbo + r->start, gr, x0, z0, CHUNK_END(x0, d->w), CHUNK_END(z0, d->h));
		}
	}
	// Each block's box: its cells across, and from the lowest to the highest point anything in it reaches.
	for (int c = 0; c < nchunks; c++) {
		float* b = s_chunkBox[c];
		b[0] = (c % s_chunksW) * CHUNK; b[1] = CHUNK_END(b[0], d->w);
		b[2] = (c / s_chunksW) * CHUNK; b[3] = CHUNK_END(b[2], d->h);
		b[4] = 1e9f; b[5] = -1e9f;
	}
	for (int i = 0; i < s_numRanges; i++) {
		float* b = s_chunkBox[s_ranges[i].chunk];
		for (int v = s_ranges[i].start; v < s_ranges[i].start + s_ranges[i].count; v++) {
			if (s_vbo[v].pos[1] < b[4]) b[4] = s_vbo[v].pos[1];
			if (s_vbo[v].pos[1] > b[5]) b[5] = s_vbo[v].pos[1];
		}
	}
	GSPGPU_FlushDataCache(s_vbo, s_vcount * sizeof(Vertex));
	return true;
}

// ---- setup and drawing ------------------------------------------------------------------------

static void look_setting(const char* key, char* val)
{
	if (!strcmp(key, "lamp_pictures")) { snprintf(s_lampNames, sizeof(s_lampNames), "%s", val); return; }
	float f;
	if (!text_float(val, &f)) return;
	if      (!strcmp(key, "pixel_size")) s_pixel   = f < 1 ? 1 : f > 4 ? 4 : (int)(f + 0.5f);
	else if (!strcmp(key, "wobble"))     s_wobble  = f < 0 ? 0 : f > 8 ? 8 : f;
	else if (!strcmp(key, "warp"))       s_warp    = f < 0 ? 0 : f > 1 ? 1 : f;
	else if (!strcmp(key, "frame_rate")) s_fps     = f < 45 ? 30 : 60;
}
// s_cull is declared above build_billboards, which uses it too
static void cull_setting(const char* key, char* val)
{
	if (!strcmp(key, "cull")) s_cull = strcmp(val, "off") != 0;
}

static u16 pow2_at_least(int n) { u16 p = 8; while (p < n) p <<= 1; return p; }

// The Settings page (2026-12-09): brighten 0..10 (see the stretch in render_world), and the look, waiting for render_commit_look.
static float s_brighten;

// Brighten b (0..10): the picture's first pass k, its second pass k2 (levels above 5), and the grey g. menu.c's
// sample ramp calls it too, so the Settings page shows what the world will get.
void brighten_amounts(float b, float* k, float* k2, float* g)
{
	*k = fminf(1.0f, 0.22f * b);
	*k2 = b > 5.0f ? fminf(1.0f, 0.2f * (b - 5.0f)) : 0.0f;
	*g = 0.025f * fminf(b, 5.0f) + (b > 5.0f ? 0.015f * (b - 5.0f) : 0.0f);
}
static bool  s_lookPending;
static int   s_newPixel;
static float s_newWobble, s_newWarp, s_newBrighten;

static void eyes_free(void)
{
	for (int eye = 0; eye < 2; eye++) {
		if (s_eyeTgt[eye]) { C3D_RenderTargetDelete(s_eyeTgt[eye]); C3D_TexDelete(&s_eyeTex[eye]); }
		s_eyeTgt[eye] = NULL;
	}
}

// Each eye's off-screen picture: a power-of-two texture in VRAM, of which the bottom-left s_rw x s_rh is used.
// At full size and colour there's no need for one: the world is drawn straight onto the screen, as before 4a, unless
// the top screen is brightened (that works on the picture).
static bool eyes_setup(void)
{
	eyes_free();
	s_rw = (TOP_W + s_pixel - 1) / s_pixel;
	s_rh = (TOP_H + s_pixel - 1) / s_pixel;
	s_direct = s_pixel == 1 && s_brighten <= 0.0f;
	u16 tw = pow2_at_least(s_rw), th = pow2_at_least(s_rh);
	for (int eye = 0; eye < (s_direct ? 0 : 2); eye++) {
		if (!C3D_TexInitVRAM(&s_eyeTex[eye], tw, th, GPU_RGBA8)) { eyes_free(); return false; }
		C3D_TexSetFilter(&s_eyeTex[eye], GPU_NEAREST, GPU_NEAREST);
		C3D_TexSetWrap(&s_eyeTex[eye], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		s_eyeTgt[eye] = C3D_RenderTargetCreateFromTex(&s_eyeTex[eye], GPU_TEXFACE_2D, 0, GPU_RB_DEPTH24_STENCIL8);
		if (!s_eyeTgt[eye]) { C3D_TexDelete(&s_eyeTex[eye]); eyes_free(); return false; }
	}
	s_eyeSub = (Tex3DS_SubTexture){ (u16)s_rw, (u16)s_rh, 0.0f, (float)s_rh / th, (float)s_rw / tw, 0.0f };
	return true;
}

static float s_warp_now(void) { return s_warp; }
static void set_warp_mode(void) { tex_mode(&s_atlas); }

void render_get_look(float* pixel, float* wobble, float* warp) { *pixel = s_pixel; *wobble = s_wobble; *warp = s_warp; }

void render_set_look(int pixel, float wobble, float warp, float brighten)
{
	s_newPixel = pixel < 1 ? 1 : pixel > 4 ? 4 : pixel;
	s_newWobble = wobble;
	s_newWarp = warp;
	s_newBrighten = brighten;
	s_lookPending = true;
}

void render_commit_look(void)
{
	if (!s_lookPending) return;
	s_lookPending = false;
	s_wobble = s_newWobble;
	s_warp = s_newWarp;
	set_warp_mode();
	bool remake = s_newPixel != s_pixel || (s_newBrighten > 0.0f) != (s_brighten > 0.0f);
	int old = s_pixel;
	s_pixel = s_newPixel;
	s_brighten = s_newBrighten;
	if (remake && !eyes_setup()) {   // no video memory for that size: back to the one before
		s_pixel = old;
		if (!eyes_setup()) { s_brighten = 0.0f; s_pixel = 1; eyes_setup(); }
	}
}

bool render_init(char* err, size_t errlen)
{
	text_settings("romfs:/game.txt", look_setting);
	text_settings("romfs:/game.txt", cull_setting);

	s_dvlb = DVLB_ParseFile((u32*)world_shbin, world_shbin_size);
	shaderProgramInit(&s_prog);
	shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
	s_locProj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
	s_locView = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
	s_locFog  = shaderInstanceGetUniformLocation(s_prog.vertexShader, "fogParam");
	s_locFogDir = shaderInstanceGetUniformLocation(s_prog.vertexShader, "fogDir");
	s_locSnap = shaderInstanceGetUniformLocation(s_prog.vertexShader, "snap");
	s_locWarp = shaderInstanceGetUniformLocation(s_prog.vertexShader, "warp");
	s_locUvOff = shaderInstanceGetUniformLocation(s_prog.vertexShader, "uvoff");
	s_capBuf = C2D_TextBufNew(1024);

	s_left  = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	s_right = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(s_left,  GFX_TOP, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(s_right, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
	gfxSet3D(true);

	if (!eyes_setup()) { snprintf(err, errlen, "Out of video memory (pixel_size %d)", s_pixel); return false; }
	// The photograph: like an eye's picture, 256x128 with the bottom-left PHOTO_W x PHOTO_H used. Smooth filtering,
	// so it looks soft. Without the memory there's simply no photo.
	if (C3D_TexInitVRAM(&s_photoTex, 256, 128, GPU_RGBA8)) {
		C3D_TexSetFilter(&s_photoTex, GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&s_photoTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		s_photoTgt = C3D_RenderTargetCreateFromTex(&s_photoTex, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH24_STENCIL8);
		if (!s_photoTgt) C3D_TexDelete(&s_photoTex);
	}
	s_photoSub = (Tex3DS_SubTexture){ PHOTO_W, PHOTO_H, 0.0f, (float)PHOTO_H / 128, (float)PHOTO_W / 256, 0.0f };
	C3D_FrameRate(s_fps);

	s_bb = linearAlloc((MAX_OBJECTS + MAX_THINGS) * 6 * sizeof(Vertex));
	if (!s_bb) { snprintf(err, errlen, "Out of memory (objects)"); return false; }
	s_bbv = linearAlloc(MAX_DREAM_VIDEOS * VID_QUADS * 6 * sizeof(Vertex));
	if (!s_bbv) { snprintf(err, errlen, "Out of memory (clips)"); return false; }
	s_sky = linearAlloc((SKY_SIDES * SKY_VERTS_PER_SIDE + 8 * 4 * 6) * sizeof(Vertex));   // + up to 8 picture repeats
	if (!s_sky) { snprintf(err, errlen, "Out of memory (sky)"); return false; }
	if (!load_textures(err, errlen)) return false;
	find_lamps();
	set_warp_mode();
	return true;
}

static u32 lerp_rgb(u32 a, u32 b, float t)
{
	u32 out = 0;
	for (int sh = 0; sh <= 16; sh += 8) {
		float ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
		out |= (u32)(ca + (cb - ca) * t + 0.5f) << sh;
	}
	return out;
}

static u32 rgb_to_abgr(u32 rgb, u8 alpha)
{
	return ((u32)alpha << 24) | ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF);
}

// citro2d changes most GPU state when it draws the bottom screen, so all of it is set again every frame.
// Texture stage 0: textured = picture x vertex colour, alpha from the picture (cut-outs); otherwise the vertex colour
// alone (the sky), alpha from the vertex (1 = no fog there, so it passes the alpha test).
static void set_stage0(bool textured)
{
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	if (textured) {
		C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
		C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
		C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
	} else {
		C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR, 0, 0);
		C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
		C3D_TexEnvSrc(env, C3D_Alpha, GPU_PRIMARY_COLOR, 0, 0);
	}
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
}

// Texture stage 1's constant: the light's breathing (1 = unchanged).
static void set_brightness(float b)
{
	u8 v = (u8)(b * 255.0f + 0.5f);
	C3D_TexEnvColor(C3D_GetTexEnv(1), 0xFF000000u | (v << 16) | (v << 8) | v);
}

static void bind_state(const Dream* d, float fade, u32 fade_rgb)
{
	C3D_BindProgram(&s_prog);

	C3D_AttrInfo* attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);   // v0 = position
	AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 2);   // v1 = texcoord
	AttrInfo_AddLoader(attr, 2, GPU_FLOAT, 3);   // v2 = colour

	C3D_TexBind(0, &s_atlas);

	u32 skyABGR = rgb_to_abgr(d->sky, 0xFF);

	set_stage0(true);

	// Breathing (dream setting breathe): the fog swells and recedes, and the light dims with it.
	float swell = d->breathe > 0.0f ? sinf(2.0f * (float)M_PI * s_time / d->breathe_period) : 0.0f;
	s_bright = 1.0f - d->breathe * 0.5f * (1.0f - swell);

	// Stage 1: light. Multiplies by the breathing brightness (white = unchanged).
	C3D_TexEnv* env = C3D_GetTexEnv(1);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, 0);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	set_brightness(s_bright);

	// Stage 2: fog. Mix toward the sky colour by the vertex alpha (1 = no fog).
	env = C3D_GetTexEnv(2);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
	C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	C3D_TexEnvColor(env, skyABGR);

	// Stage 3: fade for dream changes. Mix toward the fade colour by the constant's alpha (0 = no fade).
	env = C3D_GetTexEnv(3);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_CONSTANT);
	C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	C3D_TexEnvColor(env, rgb_to_abgr(fade_rgb, (u8)(fade * 255.0f + 0.5f)));

	for (int i = 4; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));

	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_AlphaTest(true, GPU_GREATER, 0x7F);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);

	float range = d->fog_end - d->fog_start;
	float breath = 1.0f + d->breathe * swell;
	s_fogStart = d->fog_start * breath;
	s_fogScale = 1.0f / ((range > 0.01f ? range : 0.01f) * breath);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, s_fogStart, s_fogScale, 0.0f, 0.0f);

	// Wobble: the screen is 2 units across in normalised coordinates, so one picture pixel is 2 / s_rw of them.
	// Drawing straight onto the screen uses the tilted projection, where x runs along the screen's 240-pixel side.
	float px = s_direct ? TOP_H : s_rw, py = s_direct ? TOP_W : s_rh;
	float gx = s_wobble > 0.0f ? px / (2.0f * s_wobble) : 65536.0f;
	float gy = s_wobble > 0.0f ? py / (2.0f * s_wobble) : 65536.0f;
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locSnap, gx, gy, 1.0f / gx, 1.0f / gy);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, s_warp, WARP_MIN_W, WOBBLE_NEAR, 1.0f / WOBBLE_RAMP);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, 0.0f, 0.0f, 0.0f, 0.0f);
}

static void draw_buffer(Vertex* vbo, int count);
static void draw_view(const Dream* d, const Player* p, const C3D_Mtx* projection);

// Things with a model: each drawn from the dream's model buffer with its own model-view (where it is, its turn, its
// size and pulse); its light (the cell under it, x breathe) in texture stage 1's constant, as the mesh has it baked.
// Model units face north: a thing's yaw (0 = north, turning right) turns it the same way.
static void draw_models(const Dream* d, const C3D_Mtx* view)
{
	if (!s_models) return;
	bool drew = false;
	for (int i = 0; i < d->num_things; i++) {
		const Thing* t = &d->things[i];
		const ThingDef* k = &d->thing_defs[t->def];
		if (k->model < 0 || !s_modelCount[k->model] || t->scale < 0.02f) continue;
		C3D_Mtx mv = *view;
		float s = k->size * t->scale;
		Mtx_Translate(&mv, t->x, t->y + t->lift, t->z, true);
		Mtx_RotateY(&mv, -t->yaw, true);
		Mtx_Scale(&mv, s, s, s);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &mv);
		int cx = (int)floorf(t->x), cz = (int)floorf(t->z);
		const float* rgb = s_levelRGB[dream_tile(d, cx, cz) ? cell_light(cx, cz) : 0];
		u32 r = (u32)(fminf(rgb[0] * s_bright, 1.0f) * 255.0f + 0.5f), g = (u32)(fminf(rgb[1] * s_bright, 1.0f) * 255.0f + 0.5f);
		u32 b = (u32)(fminf(rgb[2] * s_bright, 1.0f) * 255.0f + 0.5f);
		C3D_TexEnvColor(C3D_GetTexEnv(1), 0xFF000000u | (b << 16) | (g << 8) | r);
		draw_buffer(s_models + s_modelStart[k->model], s_modelCount[k->model]);
		drew = true;
	}
	if (drew) {
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, view);
		set_brightness(s_bright);
	}
}

// Draws one mesh group: frames shift the texture coordinates to another picture of the same size in the atlas
// (uvoff), scroll slides a repeating picture of its own.
static void draw_group(const Dream* d, const Group* gr)
{
	float du = 0.0f, dv = 0.0f;
	C3D_Tex* tex = &s_atlas;
	if (gr->anim == ANIM_SIDE) {
		const TileDef* t = &d->tiles[gr->kind];
		int f = variant_frame(t, t->num_side_frames, gr->variant);
		if (f) {
			du = s_uv[t->side_frames[f - 1]].u[0] - s_uv[t->side].u[0];
			dv = s_uv[t->side_frames[f - 1]].v[0] - s_uv[t->side].v[0];
		}
	} else if (gr->anim) {
		const TileDef* t = &d->tiles[gr->kind];
		if (t->has_scroll && s_scrollOk[gr->kind]) {
			const Corners* c = &s_scrollUV[gr->kind];
			tex = s_scrollFrames[gr->kind] ? &s_scrollFrames[gr->kind][variant_frame(t, t->scroll_sheet, gr->variant)]
			                               : &s_scrollTex[gr->kind];
			du = -fmodf(t->scroll[0] * s_time, 1.0f) * (c->u[1] - c->u[0]);
			dv = -fmodf(t->scroll[1] * s_time, 1.0f) * (c->v[2] - c->v[0]);
		} else if (t->num_frames) {
			int f = variant_frame(t, t->num_frames, gr->variant);
			if (f) {
				du = s_uv[t->frames[f - 1]].u[0] - s_uv[t->top].u[0];
				dv = s_uv[t->frames[f - 1]].v[0] - s_uv[t->top].v[0];
			}
		}
	}
	tex_mode(tex);
	C3D_TexBind(0, tex);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, du, dv, 0.0f, 0.0f);
	if (!gr->nranges) { draw_buffer(s_vbo + gr->start, gr->count); return; }
	// Only the blocks in view: each run of visible blocks (they lie one after another) in one draw.
	for (int i = 0; i < gr->nranges; ) {
		const Range* r = &s_ranges[gr->first + i];
		if (!s_chunkVis[r->chunk]) { i++; continue; }
		int start = r->start, end = r->start + r->count;
		for (i++; i < gr->nranges && s_chunkVis[s_ranges[gr->first + i].chunk]; i++)
			end = s_ranges[gr->first + i].start + s_ranges[gr->first + i].count;
		draw_buffer(s_vbo + start, end - start);
	}
}

// ---- culling -------------------------------------------------------------------------------------------------------
// What the eye being drawn needs (chunk_visibility sets it): the four side planes of its view (clip = proj x view;
// on screen is -w <= x, y <= w), and the fog: where it ends, and which way "ahead" is along the ground (the fog's
// distance, world.v.pica).
static C3D_FVec s_planes[4];
static float    s_cullEyeX, s_cullEyeZ, s_cullEyeY, s_cullFx, s_cullFz, s_cullFogEnd;
static bool     s_cullPlainSky;

// Is the box (x0, x1, z0, z1, y0, y1) worth drawing? Not if it lies wholly outside one side of the view (with a
// margin for the wobble), or if every point of it is past the fog's end, where everything is drawn in the sky colour
// anyway: hiding it changes nothing on screen only where the sky behind it is that colour too, so with a gradient
// sky or a sky picture (both above the horizon) only a box wholly below the eye counts.
// Is any of the box (x0, x1, z0, z1, y0, y1), grown by m, inside all four side planes?
static bool box_in_planes(const C3D_FVec pl[4], const float b[6], float m)
{
	for (int i = 0; i < 4; i++) {
		float px = pl[i].x >= 0.0f ? b[1] + m : b[0] - m;
		float py = pl[i].y >= 0.0f ? b[5] + m : b[4] - m;
		float pz = pl[i].z >= 0.0f ? b[3] + m : b[2] - m;
		if (pl[i].x * px + pl[i].y * py + pl[i].z * pz + pl[i].w < 0.0f) return false;
	}
	return true;
}

// The four side planes of a view (clip = proj x view; on screen is -w <= x, y <= w).
static void view_planes(const C3D_Mtx* proj, const C3D_Mtx* view, C3D_FVec out[4])
{
	C3D_Mtx clip;
	Mtx_Multiply(&clip, proj, view);
	for (int i = 0; i < 4; i++) {
		int k = i / 2;
		float s = (i & 1) ? -1.0f : 1.0f;
		out[i] = FVec4_New(clip.r[3].x + s * clip.r[k].x, clip.r[3].y + s * clip.r[k].y,
		                   clip.r[3].z + s * clip.r[k].z, clip.r[3].w + s * clip.r[k].w);
	}
}

static bool box_visible(const float b[6])
{
	if (!box_in_planes(s_planes, b, 0.25f)) return false;
	if (s_cullPlainSky || b[5] <= s_cullEyeY) {
		float near = (s_cullFx >= 0.0f ? b[0] : b[1]) - s_cullEyeX;
		float nearz = (s_cullFz >= 0.0f ? b[2] : b[3]) - s_cullEyeZ;
		if (near * s_cullFx + nearz * s_cullFz > s_cullFogEnd + 0.05f) return false;
	}
	return true;
}

// yaw: where the eye faces (with the shake's turn); eye_y: its height.
static void chunk_visibility(const C3D_Mtx* proj, const C3D_Mtx* view, const Player* p, float yaw, float eye_y)
{
	view_planes(proj, view, s_planes);
	s_cullEyeX = p->x; s_cullEyeZ = p->z; s_cullEyeY = eye_y;
	s_cullFx = sinf(yaw); s_cullFz = -cosf(yaw);
	s_cullFogEnd = s_fogScale > 0.0f ? s_fogStart + 1.0f / s_fogScale : 1e9f;
	s_cullPlainSky = !s_skycount && !s_skypiccount;
	s_chunksDrawn = 0;
	for (int c = 0; c < s_chunksW * s_chunksH; c++) {
		s_chunkVis[c] = s_chunkBox[c][5] >= s_chunkBox[c][4] && (!s_cull || box_visible(s_chunkBox[c]));
		if (s_chunkVis[c]) s_chunksDrawn++;
	}
}

// A cell with wall effects, now: its model-view matrix (the view, then the cell lifted by wall_hover / wall_bob and
// scaled by wall_pulse around the middle of its top) and how solid it looks (1 = solid, 0 = gone: wall_shy, wall_fade).
static float cell_fx(const Dream* d, const Group* gr, const Player* p, const C3D_Mtx* view, C3D_Mtx* mv)
{
	const TileDef* t = &d->tiles[gr->kind];
	float cx = gr->x + 0.5f, cz = gr->z + 0.5f, phase = cell_phase(gr->x, gr->z);
	float s = 1.0f + t->wall_pulse * sinf(2.0f * (float)M_PI * s_time / 2.2f + phase);
	*mv = *view;
	Mtx_Translate(mv, cx, t->height + cell_lift(t, gr->x, gr->z), cz, true);
	Mtx_Scale(mv, s, s, s);
	Mtx_Translate(mv, -cx, -t->height, -cz, true);

	float a = 1.0f;
	if (t->wall_shy > 0.0f) {   // fades over the last 0.75 tiles as you come close
		float dx = p->x - cx, dz = p->z - cz;
		float k = (sqrtf(dx * dx + dz * dz) - t->wall_shy) / 0.75f;
		a *= k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
	}
	if (t->wall_fade > 0.0f)    // 1 at the start of each period, 1 - wall_fade halfway
		a *= 1.0f - t->wall_fade * 0.5f * (1.0f - cosf(2.0f * (float)M_PI * s_time / t->wall_fade_period + phase));
	return a;
}

// Draws the mesh: the groups that don't move, and the cells with wall effects that look solid; the see-through ones
// are kept for draw_faded.
static void draw_mesh(const Dream* d, const Player* p, const C3D_Mtx* view)
{
	s_numFaded = 0;
	bool moved = false;   // the view uniform holds a cell's matrix
	for (int g = 0; g < s_numGroups; g++) {
		const Group* gr = &s_groups[g];
		if (gr->x < 0) {
			if (moved) { C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, view); moved = false; }
			draw_group(d, gr);
			continue;
		}
		// A wall-effect cell: it may move up or down and grow to twice its size around its middle.
		const float cb[6] = { gr->x - 0.5f, gr->x + 1.5f, gr->z - 0.5f, gr->z + 1.5f, -1e4f, 1e4f };
		if (s_cull && !box_visible(cb)) continue;
		C3D_Mtx mv;
		float a = cell_fx(d, gr, p, view, &mv);
		if (a < 0.02f) continue;
		if (a < 0.99f) {
			float dx = p->x - gr->x - 0.5f, dz = p->z - gr->z - 0.5f;
			s_faded[s_numFaded++] = (Faded){ g, a, dx * dx + dz * dz };
			continue;
		}
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &mv);
		moved = true;
		draw_group(d, gr);
	}
	if (moved) C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, view);
	C3D_TexBind(0, &s_atlas);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, 0.0f, 0.0f, 0.0f, 0.0f);
}

// The see-through cells, after everything solid: far ones first, blended by how solid each looks (texture stage 4
// multiplies the alpha by its constant), without writing depth, so things behind show through.
static void draw_faded(const Dream* d, const Player* p, const C3D_Mtx* view)
{
	if (!s_numFaded) return;
	for (int i = 1; i < s_numFaded; i++)   // farthest first
		for (int j = i; j > 0 && s_faded[j].dist2 > s_faded[j - 1].dist2; j--) {
			Faded tmp = s_faded[j]; s_faded[j] = s_faded[j - 1]; s_faded[j - 1] = tmp;
		}
	C3D_TexEnv* env = C3D_GetTexEnv(4);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, GPU_CONSTANT, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
	C3D_AlphaTest(true, GPU_GREATER, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
	for (int i = 0; i < s_numFaded; i++) {
		const Group* gr = &s_groups[s_faded[i].group];
		C3D_Mtx mv;
		cell_fx(d, gr, p, view, &mv);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &mv);
		C3D_TexEnvColor(C3D_GetTexEnv(4), (u32)(s_faded[i].alpha * 255.0f + 0.5f) << 24);
		draw_group(d, gr);
	}
	C3D_TexEnvInit(C3D_GetTexEnv(4));
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_AlphaTest(true, GPU_GREATER, 0x7F);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, view);
	C3D_TexBind(0, &s_atlas);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, 0.0f, 0.0f, 0.0f, 0.0f);
}

// The clear colour, written raw by the GPU's fill: 0xRRGGBBAA for RGBA8 (all targets here are RGBA8).
static u32 clear_value(u32 rgb) { return (rgb << 8) | 0xFF; }

static void draw_buffer(Vertex* vbo, int count)
{
	if (!count) return;
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, vbo, sizeof(Vertex), 3, 0x210);
	C3D_DrawArrays(GPU_TRIANGLES, 0, count);
}

// Draws one eye into its off-screen picture (upright, not tilted like the screen, so no Tilt projection).
static void draw_eye(const Dream* d, int eye_index, const Player* p, float iod, u32 clear_rgb)
{
	C3D_Mtx proj;
	if (s_direct) {   // straight onto the (sideways) screen
		C3D_RenderTarget* target = eye_index ? s_right : s_left;
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clear_value(clear_rgb), 0);
		C3D_FrameDrawOn(target);
		Mtx_PerspStereoTilt(&proj, C3D_AngleFromDegrees(FOV_DEG), C3D_AspectRatioTop, NEAR_PLANE, FAR_PLANE,
		                    iod, SCREEN_DIST, false);
	} else {
		C3D_RenderTarget* target = s_eyeTgt[eye_index];
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clear_value(clear_rgb), 0);
		C3D_FrameDrawOn(target);
		C3D_SetViewport(0, 0, s_rw, s_rh);
		Mtx_PerspStereo(&proj, C3D_AngleFromDegrees(FOV_DEG), (float)TOP_W / TOP_H, NEAR_PLANE, FAR_PLANE,
		                iod, SCREEN_DIST, false);
	}
	draw_view(d, p, &proj);
}

// The end of a night's shake (ui_sleep.shake, the user's design 2026-12-06: "from a light shake at 1 second to violent
// at 3"): the camera rolls, pitches, turns and jolts up and down, set once per frame by shake_setup. Only the camera
// moves, never its position across the floor, so the eye can't be pushed into a wall.

static void shake_setup(void)
{
	float a = ui_sleep.shake, t = s_time;
	if (a <= 0.0f) { s_shRoll = s_shPitch = s_shYaw = s_shUp = 0.0f; return; }
	float kick = 0.75f + 0.5f * rand() / (float)RAND_MAX;   // a little rough from frame to frame
	s_shRoll  = a * kick * 0.13f * (0.6f * sinf(t * 71.0f) + 0.4f * sinf(t * 113.0f + 1.3f));
	s_shPitch = a * kick * 0.06f * (0.6f * sinf(t * 83.0f + 0.7f) + 0.4f * sinf(t * 131.0f + 2.1f));
	s_shYaw   = a * kick * 0.08f * (0.6f * sinf(t * 67.0f + 2.9f) + 0.4f * sinf(t * 97.0f + 0.4f));
	s_shUp    = a * kick * 0.06f * (0.6f * sinf(t * 89.0f + 1.9f) + 0.4f * sinf(t * 149.0f + 3.3f));
}

// The camera's turn (with the shake), and if `move`, then its position: eye height eye_y.
static void make_view(C3D_Mtx* m, const Player* p, float eye_y, bool move)
{
	Mtx_Identity(m);
	if (s_shRoll != 0.0f) Mtx_RotateZ(m, s_shRoll, true);
	float tilt = s_shPitch - p->pitch;   // looking up (pitch > 0) turns the world down
	if (tilt != 0.0f) Mtx_RotateX(m, tilt, true);
	Mtx_RotateY(m, p->yaw + s_shYaw, true);
	if (move) Mtx_Translate(m, -p->x, -(eye_y + s_shUp), -p->z, true);
}

// The sky, the dream's mesh and its objects, seen from the player with this projection, into the current target.
static void draw_view(const Dream* d, const Player* p, const C3D_Mtx* projection)
{
	C3D_Mtx proj = *projection, view;
	float eye = p->cam_y + EYE_HEIGHT + 0.03f * p->bob_amt * sinf(p->bob);
	make_view(&view, p, eye, true);
	// Fog goes by how far ahead along the ground (world.v.pica): level ahead, turned by the eye's tilt.
	float tilt = s_shPitch - p->pitch;
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFogDir, 0.0f, sinf(tilt), -cosf(tilt), 0.0f);

	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locProj, &proj);
	if (s_skycount || s_skypiccount) {
		// The sky first: only turns with you, no fog, no breathing, no warp, no depth. The gradient in vertex colours,
		// then the picture band over it (cut-out pixels show the gradient).
		C3D_Mtx turn;
		make_view(&turn, p, 0.0f, false);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &turn);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, 1000.0f, 1.0f, 0.0f, 0.0f);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, 0.0f, WARP_MIN_W, WOBBLE_NEAR, 1.0f / WOBBLE_RAMP);
		set_brightness(1.0f);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		if (s_skycount) {
			set_stage0(false);
			draw_buffer(s_sky, s_skycount);
			set_stage0(true);
		}
		if (s_skypiccount) {
			// A sprite sheet as the sky picture plays its frames, 4 a second.
			int fr[MAX_FRAMES], n = render_sheet_frames(s_skypic, fr, MAX_FRAMES), f = frame_now(4.0f, n);
			if (f) C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, s_uv[fr[f - 1]].u[0] - s_uv[s_skypic].u[0],
			                     s_uv[fr[f - 1]].v[0] - s_uv[s_skypic].v[0], 0.0f, 0.0f);
			draw_buffer(s_sky + SKY_SIDES * SKY_VERTS_PER_SIDE, s_skypiccount);
			if (f) C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, 0.0f, 0.0f, 0.0f, 0.0f);
		}
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		set_brightness(s_bright);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, s_warp, WARP_MIN_W, WOBBLE_NEAR, 1.0f / WOBBLE_RAMP);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, s_fogStart, s_fogScale, 0.0f, 0.0f);
	}
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &view);
	chunk_visibility(&proj, &view, p, p->yaw + s_shYaw, eye + s_shUp);
	draw_mesh(d, p, &view);
	draw_models(d, &view);
	draw_buffer(s_bb, s_bbcount);
	bool vids = false;
	for (int v = 0; v < MAX_DREAM_VIDEOS; v++) {
		if (!s_vidCount[v] || !s_vids[v].file) continue;
		tex_mode(&s_vids[v].tex);
		C3D_TexBind(0, &s_vids[v].tex);
		draw_buffer(s_bbv + v * VID_QUADS * 6, s_vidCount[v]);
		vids = true;
	}
	if (vids) C3D_TexBind(0, &s_atlas);
	draw_faded(d, p, &view);
}

// Can the eye see the point (x, y, z)? Walks the line over the map; a column taller than both ends blocks it.
static bool in_sight(const Dream* d, float ex, float ey, float ez, float x, float y, float z)
{
	float dx = x - ex, dz = z - ez;
	int steps = (int)(sqrtf(dx * dx + dz * dz) / 0.2f);
	float lo = ey < y ? ey : y;
	for (int i = 1; i < steps; i++) {
		float f = (float)i / steps;
		const TileDef* t = dream_tile(d, (int)floorf(ex + dx * f), (int)floorf(ez + dz * f));
		if (t && t->height > lo + (y > ey ? (y - ey) * f : (ey - y) * (1.0f - f))) return false;
	}
	return true;
}

// Floating captions: text in the world, drawn on the screen over the stretched picture (so it stays sharp), at each
// spot's projected position per eye. It fades with the fog and the dream fade, and is hidden behind tall columns.
static void draw_captions(const Dream* d, const Player* p, float iod, float fade)
{
	if (!d->num_spots || fade >= 1.0f) return;
	C2D_TextBufClear(s_capBuf);
	C2D_Text text[MAX_CAPTIONS];
	for (int i = 0; i < d->num_captions; i++) {
		C2D_TextParse(&text[i], s_capBuf, d->captions[i].text);
		C2D_TextOptimize(&text[i]);
	}
	float eye_y = p->cam_y + EYE_HEIGHT;
	C3D_Mtx view, proj, pv;
	make_view(&view, p, eye_y, true);
	for (int eye = 0; eye < (iod > 0.0f ? 2 : 1); eye++) {
		Mtx_PerspStereo(&proj, C3D_AngleFromDegrees(FOV_DEG), (float)TOP_W / TOP_H, NEAR_PLANE, FAR_PLANE,
		                eye ? iod : -iod, SCREEN_DIST, false);
		Mtx_Multiply(&pv, &proj, &view);
		C2D_SceneBegin(eye ? s_right : s_left);
		for (int s = 0; s < d->num_spots; s++) {
			const CaptionSpot* sp = &d->spots[s];
			C3D_FVec c = Mtx_MultiplyFVec4(&pv, FVec4_New(sp->x, sp->y, sp->z, 1.0f));
			if (c.w < 0.3f) continue;
			float nx = c.x / c.w, ny = c.y / c.w;
			if (nx < -1.5f || nx > 1.5f || ny < -1.5f || ny > 1.5f) continue;
			float fog = (c.w - d->fog_start) / (d->fog_end - d->fog_start);
			float a = (1.0f - (fog < 0 ? 0 : fog > 1 ? 1 : fog)) * (1.0f - fade) * (1.0f - ui_sleep.blur);   // gone as it blurs
			if (sp->range > 0.0f) {         // caption_range: gone beyond it, fading in over the last tile
				float dx = sp->x - p->x, dz = sp->z - p->z, near = sp->range - sqrtf(dx * dx + dz * dz);
				a *= near <= 0.0f ? 0.0f : near >= 1.0f ? 1.0f : near;
			}
			if (a <= 0.02f || !in_sight(d, p->x, eye_y, p->z, sp->x, sp->y, sp->z)) continue;
			float scale = 1.6f / c.w;
			scale = scale < 0.42f ? 0.42f : scale > 0.75f ? 0.75f : scale;
			float sx = (nx + 1.0f) * 0.5f * TOP_W, sy = (1.0f - ny) * 0.5f * TOP_H - 15.0f * scale;
			u32 shadow = C2D_Color32(0x10, 0x08, 0x18, (u8)(a * 170.0f));
			u32 col = C2D_Color32(0xF4, 0xEC, 0xFF, (u8)(a * 255.0f));
			C2D_DrawText(&text[sp->caption], C2D_WithColor | C2D_AlignCenter, sx + 1.0f, sy + 1.0f, 0.5f, scale, scale, shadow);
			C2D_DrawText(&text[sp->caption], C2D_WithColor | C2D_AlignCenter, sx, sy, 0.5f, scale, scale, col);
		}
	}
	C2D_Flush();
}

void render_world(const Dream* d, const Player* p, float fade, u32 fade_rgb)
{
	if (fade < 0.0f) fade = 0.0f;
	if (fade > 1.0f) fade = 1.0f;
	float iod = osGet3DSliderState() / 3.0f;
	s_time = (float)(osGetTime() % 3600000ULL) / 1000.0f;
	shake_setup();
	light_refresh(d);
	float vdt = s_time - s_vidLast;
	s_vidLast = s_time;
	for (int v = 0; v < d->num_videos && v < MAX_DREAM_VIDEOS; v++)
		if (s_vids[v].file) video_update(&s_vids[v], vdt < 0.0f || vdt > 0.2f ? 0.0f : vdt);
	build_sky(d);
	bind_state(d, fade, fade_rgb);
	build_billboards(d, p, iod);   // after bind_state: it skips objects lost in the fog, which bind_state works out
	u32 clear = lerp_rgb(d->sky, fade_rgb, fade);
	draw_eye(d, 0, p, -iod, clear);
	if (iod > 0.0f) draw_eye(d, 1, p, iod, clear);

	// Stretch the pictures onto the screen with sharp pixels. VRAM isn't cleared when the app starts (it holds whatever
	// the HOME Menu left there; Azahar starts it zeroed), so the screen targets are cleared every frame, and depth test
	// and blending are off for this draw: with an uncleared depth buffer, citro2d's depth test let the old VRAM show
	// through in strips on the real 3DS. Blending off: the picture's alpha is whatever the cut-out textures left there.
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	if (!s_direct) {
		// The colour draining out at the end of a night (ui_sleep.drain): citro2d's luminance tint mixes the picture
		// toward its own greyscale times drain_colour (the way other 3DS homebrew desaturates, e.g. SnakeEngine's
		// BWShader). Only here, in the stretch: with pixel_size 1 there is no picture to tint, so no drain.
		float drain = ui_sleep.drain;
		C2D_ImageTint tint;
		if (drain > 0.003f) {
			C2D_SetTintMode(C2D_TintLuma);
			C2D_PlainImageTint(&tint, ui_col(ui.drain_col, 1.0f), drain > 1.0f ? 1.0f : drain);
		}
		// The blur while the eyelids close (ui_sleep.blur): the picture drawn 4 more times, shifted r screen pixels
		// left, right, up and down, each blended over with a constant alpha of 1/2, 1/3, 1/4, 1/5, which averages all
		// five equally. Constant-alpha blending (C3D_BlendingColor), because the picture's own alpha is whatever the
		// cut-out textures left there; the same blend red-viper (a hardware-tested 3DS emulator) uses.
		int r = (int)(ui_sleep.blur * 4.0f + 0.5f);
		static const float ox[4] = { 1, -1, 0, 0 }, oy[4] = { 0, 0, 1, -1 };
		for (int eye = 0; eye < (iod > 0.0f ? 2 : 1); eye++) {
			C3D_RenderTarget* screen = eye ? s_right : s_left;
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
			C2D_TargetClear(screen, rgb_to_abgr(clear, 0xFF));   // flush + FrameSplit + clear colour and depth, as citro2d does
			C2D_SceneBegin(screen);
			C2D_Image img = { &s_eyeTex[eye], &s_eyeSub };
			C2D_DrawImageAt(img, 0.0f, 0.0f, 0.5f, drain > 0.003f ? &tint : NULL, (float)s_pixel, (float)s_pixel);
			for (int k = 0; r > 0 && k < 4; k++) {
				C2D_Flush();                                   // the blend below is GPU state, used when citro2d flushes
				C3D_BlendingColor((u32)(255.0f / (k + 2) + 0.5f) << 24);
				C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_ONE_MINUS_CONSTANT_ALPHA, GPU_ONE, GPU_ZERO);
				C2D_DrawImageAt(img, ox[k] * r, oy[k] * r, 0.5f, drain > 0.003f ? &tint : NULL, (float)s_pixel, (float)s_pixel);
			}
			// Brighten (the Settings page; the user, 2026-12-09: in dark places the 3DS screen "kinda just becomes a
			// mirror"): blended with ONE_MINUS_DST_COLOR, ONE, so out = d + s(1 - d). The picture again times k gives
			// d + k d (1 - d), lifting the dark and middle parts and leaving white alone; a grey g over all gives
			// d + g (1 - d), so even black comes up a little. Only the grey while the colour drains (its tint is in use).
			// Levels 6..10 (the user asked for more, 2026-12-09) add the picture a second time, times k2, the same way.
			if (s_brighten > 0.0f) {
				float k, k2, g;
				brighten_amounts(s_brighten, &k, &k2, &g);
				C2D_Flush();
				C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE_MINUS_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
				if (drain <= 0.003f) {
					C2D_ImageTint bt;
					C2D_SetTintMode(C2D_TintMult);
					for (int pass = 0; pass < 2; pass++) {
						float kk = pass ? k2 : k;
						if (kk <= 0.0f) continue;
						C2D_PlainImageTint(&bt, C2D_Color32f(kk, kk, kk, 1.0f), 1.0f);
						C2D_DrawImageAt(img, 0.0f, 0.0f, 0.5f, &bt, (float)s_pixel, (float)s_pixel);
						C2D_Flush();
					}
					C2D_SetTintMode(C2D_TintSolid);
				}
				C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, TOP_W, TOP_H, C2D_Color32f(g, g, g, 1.0f));
				C2D_Flush();
			}
		}
		C2D_Flush();   // draw it now, before blending goes back on
		if (drain > 0.003f) C2D_SetTintMode(C2D_TintSolid);   // as everything else (the wake photo's tint) expects
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	}
	draw_captions(d, p, iod, fade);
}

void render_photo(const Dream* d, const Player* p)
{
	if (!s_photoTgt) return;
	s_time = (float)(osGetTime() % 3600000ULL) / 1000.0f;
	s_shRoll = s_shPitch = s_shYaw = s_shUp = 0.0f;   // the photograph is steady (render_world sets the shake again)
	light_refresh(d);
	build_sky(d);
	bind_state(d, 0.0f, 0);
	build_billboards(d, p, 0.0f);   // the photo has one eye
	C3D_RenderTargetClear(s_photoTgt, C3D_CLEAR_ALL, clear_value(d->sky), 0);
	C3D_FrameDrawOn(s_photoTgt);
	C3D_SetViewport(0, 0, PHOTO_W, PHOTO_H);
	C3D_Mtx proj;
	Mtx_PerspStereo(&proj, C3D_AngleFromDegrees(FOV_DEG), (float)PHOTO_W / PHOTO_H, NEAR_PLANE, FAR_PLANE, 0.0f, SCREEN_DIST, false);
	draw_view(d, p, &proj);
	s_hasPhoto = true;
}

// The photo read back by the CPU (video memory can be read directly; the GPU drew it during the last frame, which
// C3D_FrameBegin waited for). The texture is in 8 x 8 tiles, Morton order inside each, and the picture's top is
// memory row 128 - PHOTO_H (row 0 is v = 1, the picture fills v 0 .. PHOTO_H / 128). Halved by averaging 2 x 2.
bool render_photo_pixels(u16* out)
{
	if (!s_hasPhoto || PHOTO_W != 2 * PIC_W || PHOTO_H != 2 * PIC_H) return false;
	const u32* px = s_photoTex.data;
	for (int y = 0; y < PIC_H; y++)
		for (int x = 0; x < PIC_W; x++) {
			u32 r = 0, g = 0, b = 0;
			for (int k = 0; k < 4; k++) {
				int sx = 2 * x + (k & 1), sy = 128 - PHOTO_H + 2 * y + (k >> 1);
				int mx = sx & 7, my = sy & 7;
				u32 i = ((sy >> 3) * (256 >> 3) + (sx >> 3)) * 64 +
				        ((mx & 1) | ((my & 1) << 1) | ((mx & 2) << 1) | ((my & 2) << 2) | ((mx & 4) << 2) | ((my & 4) << 3));
				u32 c = px[i];   // 0xRRGGBBAA
				r += c >> 24; g += (c >> 16) & 0xFF; b += (c >> 8) & 0xFF;
			}
			r /= 4; g /= 4; b /= 4;
			out[y * PIC_W + x] = (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
		}
	return true;
}

bool render_photo_image(C2D_Image* out)
{
	if (!s_hasPhoto) return false;
	*out = (C2D_Image){ &s_photoTex, &s_photoSub };
	return true;
}

void render_blocks(int* drawn, int* total)
{
	*drawn = s_chunksDrawn;
	*total = s_chunksW * s_chunksH;
}

void render_exit(void)
{
	if (s_vbo) linearFree(s_vbo);
	free(s_vcell);
	free(s_vshade);
	s_vbo = NULL;
	if (s_bb) linearFree(s_bb);
	s_bb = NULL;
	if (s_bbv) linearFree(s_bbv);
	s_bbv = NULL;
	if (s_sky) linearFree(s_sky);
	s_sky = NULL;
	free_models();
	free_scroll_textures();
	if (s_capBuf) C2D_TextBufDelete(s_capBuf);
	s_capBuf = NULL;
	if (s_t3x) { Tex3DS_TextureFree(s_t3x); C3D_TexDelete(&s_atlas); }
	free(s_atlasOrig);
	s_atlasOrig = NULL;
	s_t3x = NULL;
	eyes_free();
	for (int i = 0; i < MAX_DREAM_VIDEOS; i++) video_close(&s_vids[i]);
	if (s_photoTgt) { C3D_RenderTargetDelete(s_photoTgt); C3D_TexDelete(&s_photoTex); }
	s_photoTgt = NULL;
	if (s_left) C3D_RenderTargetDelete(s_left);
	if (s_right) C3D_RenderTargetDelete(s_right);
	shaderProgramFree(&s_prog);
	if (s_dvlb) DVLB_Free(s_dvlb);
}

C3D_RenderTarget* render_top_target(int eye) { return eye ? s_right : s_left; }

// For a test script's log: how many clips the dream has open, and the quads showing them this frame.
void render_clip_stats(int* open, int* quads)
{
	*open = *quads = 0;
	for (int v = 0; v < MAX_DREAM_VIDEOS; v++) {
		if (s_vids[v].file) (*open)++;
		*quads += s_vidCount[v] / 6;
	}
}
