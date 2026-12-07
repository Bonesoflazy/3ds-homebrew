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
#define WARP_MIN_W  0.25f   // warp: corners nearer than this (or behind the eye) are mapped as if this far (world.v.pica)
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

#define MAX_TEX      128
#define TEX_NAME_LEN 32

typedef struct { float pos[3]; float uv[2]; float col[3]; } Vertex;
typedef struct { float u[4], v[4]; } Corners;   // top-left, top-right, bottom-left, bottom-right

static DVLB_s*           s_dvlb;
static shaderProgram_s   s_prog;
static int               s_locProj, s_locView, s_locFog, s_locSnap, s_locWarp, s_locUvOff;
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

static C3D_Tex           s_atlas;
static Tex3DS_Texture    s_t3x;
static Corners           s_uv[MAX_TEX];
static u16               s_size[MAX_TEX][2];   // pixels
static char              s_names[MAX_TEX][TEX_NAME_LEN];
static int               s_numTex;

static Vertex*           s_vbo;
static int               s_vcount;
static Vertex*           s_bb;                 // standing objects, refilled every frame to face the camera
static int               s_bbcount;
static Vertex*           s_sky;                // the gradient sky (sky_top), then the sky picture band (sky_picture)
static int               s_skycount;           // gradient vertices (0 = none)
static int               s_skypiccount;        // picture vertices after them (0 = none)
static int               s_skypic;             // the picture's texture

// The dream's mesh in groups: kind -1 = every face that doesn't move; then one group per tile kind with frames or
// scroll, holding its faces that use the top picture (its floor, and its sides when side = top). Then each cell with
// wall effects (tile_has_fx) on its own, as it moves by itself: its still faces, and its animated ones if it has any.
// x = -1 for the groups that hold every cell of a kind; anim = frames/scroll apply.
typedef struct { int kind, start, count, x, z; bool anim; } Group;
static Group             s_groups[MAX_TILES + 1 + 2 * MAX_FX_CELLS];
static int               s_numGroups;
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
static C2D_TextBuf       s_capBuf;             // floating captions

// ---- textures ---------------------------------------------------------------------------------

static void inset(float* u, float* v, float cu, float cv, float du, float dv)
{
	// Pull a corner half a texel toward the middle so nearest filtering never picks a neighbour in the atlas.
	*u += (*u < cu) ? du : -du;
	*v += (*v < cv) ? dv : -dv;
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
	return true;
}

int render_find_texture(const char* name)
{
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
typedef struct { Vertex* out; int n; float r, g, b; u16 cell; u16* vcell; float* vshade; } Emit;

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
static void build_billboards(const Dream* d, const Player* pl)
{
	Emit e = { s_bb, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	float rx = cosf(pl->yaw), rz = sinf(pl->yaw);   // the camera's right
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		const TileDef* t = &d->tiles[o->tile];
		float phase = o->x * 1.7f + o->z * 2.3f;
		float scale = 1.0f + t->pulse * sinf(2.0f * (float)M_PI * s_time / 2.2f + phase);
		if (t->shy > 0.0f) {   // shrinks away over the last 0.75 tiles as you come close
			float dx = pl->x - o->x, dz = pl->z - o->z;
			float k = (sqrtf(dx * dx + dz * dz) - t->shy) / 0.75f;
			scale *= k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
		}
		if (scale < 0.02f) continue;
		float y = o->y + t->hover + t->bob * sinf(2.0f * (float)M_PI * s_time / 3.0f + phase);
		int cx = (int)o->x, cz = (int)o->z;
		if (s_fx[cz][cx]) y += cell_lift(t, cx, cz);   // it rides its tile's bob and hover
		light_face(&e, tile_lit_now(o->tile) ? MAX_GLOW : cell_light(cx, cz));
		float w = o->w * scale, h = o->h * scale;
		int f = frame_now(t->fps, t->num_obj_frames);
		const Corners* c = &s_uv[f ? t->obj_frames[f - 1] : o->tex];
		float hx = rx * w / 2, hz = rz * w / 2;
		const float p[4][3] = {
			{ o->x - hx, y + h, o->z - hz }, { o->x + hx, y + h, o->z + hz },
			{ o->x - hx, y,     o->z - hz }, { o->x + hx, y,     o->z + hz },
		};
		const float uv[4][2] = { { c->u[0], c->v[0] }, { c->u[1], c->v[1] }, { c->u[2], c->v[2] }, { c->u[3], c->v[3] } };
		quad(&e, p, uv, SHADE_TOP);
	}
	s_bbcount = e.n;
	if (s_bbcount) GSPGPU_FlushDataCache(s_bb, s_bbcount * sizeof(Vertex));
}

static float neighbour_top(const Dream* d, int x, int z)
{
	const TileDef* t = dream_tile(d, x, z);
	return t ? t->height : d->bottom;
}

static bool moving(const TileDef* t) { return t->num_frames > 0 || t->has_scroll; }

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
static bool   s_isLamp[MAX_TEX];
static u16*   s_vcell;                        // per mesh vertex: the cell whose light it takes (z * MAP_MAX_W + x)
static float* s_vshade;                       // per mesh vertex: its face's shade

static bool is_lamp(int tex) { return tex >= 0 && tex < MAX_TEX && s_isLamp[tex]; }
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
	int f = frame_now(t->fps, t->num_obj_frames);
	if (t->object >= 0 && is_lamp(f ? t->obj_frames[f - 1] : t->object)) return true;
	f = frame_now(t->fps, t->num_frames);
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
		if (tex >= 0) s_isLamp[tex] = true;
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

// Emits (or with out = NULL counts) the faces of one group (see Group).
static int build(const Dream* d, Vertex* out, const Group* g)
{
	Emit e = { out, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	if (out && s_vcell) { e.vcell = s_vcell + (out - s_vbo); e.vshade = s_vshade + (out - s_vbo); }
	for (int z = 0; z < d->h; z++) {
		for (int x = 0; x < d->w; x++) {
			const TileDef* t = dream_tile(d, x, z);
			if (!t) continue;
			if (s_fx[z][x] && g->kind == -1 && g->x < 0) cell_base(d, &e, x, z, t);
			if (s_fx[z][x] ? (g->x != x || g->z != z) : g->x >= 0) continue;
			int ti = d->cells[z][x];
			// A face belongs to this group if its kind and its animation match: faces of a cell with effects are
			// all of its kind; elsewhere only moving faces are (the rest are kind -1).
			int kind = s_fx[z][x] ? ti : -1;
			bool top_anim = moving(t), side_anim = moving(t) && t->side == t->top;
			float h = t->height;
			light_cell(d, &e, x, z, x, z);
			if (g->anim == top_anim && g->kind == (top_anim ? ti : kind)) flat(&e, x, z, h, corners_for(t, ti, t->top), SHADE_TOP);
			if (!g->anim && g->kind == kind && t->has_ceiling) flat(&e, x, z, t->ceiling, &s_uv[t->ceil_tex], SHADE_CEIL);
			if (g->anim != side_anim || g->kind != (side_anim ? ti : kind)) continue;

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
	for (int i = 0; i < MAX_TILES; i++)
		if (s_scrollOk[i]) { C3D_TexDelete(&s_scrollTex[i]); s_scrollOk[i] = false; }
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
	C3D_TexSetFilter(&s_scrollTex[ti], GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&s_scrollTex[ti], GPU_REPEAT, GPU_REPEAT);
	if (s_warp > 0.0f)
		s_scrollTex[ti].param = (s_scrollTex[ti].param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
	s_scrollOk[ti] = true;
}

// Called after C3D_FrameBegin (the GPU is done with the old mesh and textures).
bool render_build(const Dream* d)
{
	if (s_vbo) { linearFree(s_vbo); s_vbo = NULL; }
	free(s_vcell); s_vcell = NULL;
	free(s_vshade); s_vshade = NULL;
	free_scroll_textures();
	for (int i = 0; i < d->num_tiles; i++) if (d->tiles[i].has_scroll) load_scroll_texture(d, i);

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
	s_vcount = 0;
	for (int k = -1; k < d->num_tiles; k++) {
		if (k >= 0 && !moving(&d->tiles[k])) continue;
		Group g = { k, s_vcount, 0, -1, -1, k >= 0 };
		if (!(g.count = build(d, NULL, &g))) continue;
		s_groups[s_numGroups++] = g;
		s_vcount += g.count;
	}
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			if (!s_fx[z][x]) continue;
			for (int anim = 0; anim < 2; anim++) {
				Group g = { d->cells[z][x], s_vcount, 0, x, z, anim };
				if (!(g.count = build(d, NULL, &g))) continue;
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
	for (int g = 0; g < s_numGroups; g++) build(d, s_vbo + s_groups[g].start, &s_groups[g]);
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

static u16 pow2_at_least(int n) { u16 p = 8; while (p < n) p <<= 1; return p; }

bool render_init(char* err, size_t errlen)
{
	text_settings("romfs:/game.txt", look_setting);

	s_dvlb = DVLB_ParseFile((u32*)world_shbin, world_shbin_size);
	shaderProgramInit(&s_prog);
	shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
	s_locProj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
	s_locView = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
	s_locFog  = shaderInstanceGetUniformLocation(s_prog.vertexShader, "fogParam");
	s_locSnap = shaderInstanceGetUniformLocation(s_prog.vertexShader, "snap");
	s_locWarp = shaderInstanceGetUniformLocation(s_prog.vertexShader, "warp");
	s_locUvOff = shaderInstanceGetUniformLocation(s_prog.vertexShader, "uvoff");
	s_capBuf = C2D_TextBufNew(1024);

	s_left  = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	s_right = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(s_left,  GFX_TOP, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(s_right, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
	gfxSet3D(true);

	// Each eye's off-screen picture: a power-of-two texture in VRAM, of which the bottom-left s_rw x s_rh is used.
	// At full size and colour there's no need for one: the world is drawn straight onto the screen, as before 4a.
	s_rw = (TOP_W + s_pixel - 1) / s_pixel;
	s_rh = (TOP_H + s_pixel - 1) / s_pixel;
	s_direct = s_pixel == 1;
	u16 tw = pow2_at_least(s_rw), th = pow2_at_least(s_rh);
	for (int eye = 0; eye < (s_direct ? 0 : 2); eye++) {
		if (!C3D_TexInitVRAM(&s_eyeTex[eye], tw, th, GPU_RGBA8)) {
			snprintf(err, errlen, "Out of video memory (pixel_size %d)", s_pixel);
			return false;
		}
		C3D_TexSetFilter(&s_eyeTex[eye], GPU_NEAREST, GPU_NEAREST);
		C3D_TexSetWrap(&s_eyeTex[eye], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		s_eyeTgt[eye] = C3D_RenderTargetCreateFromTex(&s_eyeTex[eye], GPU_TEXFACE_2D, 0, GPU_RB_DEPTH24_STENCIL8);
		if (!s_eyeTgt[eye]) { snprintf(err, errlen, "Out of video memory (pixel_size %d)", s_pixel); return false; }
	}
	s_eyeSub = (Tex3DS_SubTexture){ (u16)s_rw, (u16)s_rh, 0.0f, (float)s_rh / th, (float)s_rw / tw, 0.0f };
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

	s_bb = linearAlloc(MAX_OBJECTS * 6 * sizeof(Vertex));
	if (!s_bb) { snprintf(err, errlen, "Out of memory (objects)"); return false; }
	s_sky = linearAlloc((SKY_SIDES * SKY_VERTS_PER_SIDE + 8 * 4 * 6) * sizeof(Vertex));   // + up to 8 picture repeats
	if (!s_sky) { snprintf(err, errlen, "Out of memory (sky)"); return false; }
	if (!load_textures(err, errlen)) return false;
	find_lamps();
	if (s_warp > 0.0f)   // let the shader's texcoord0w through (see world.v.pica)
		s_atlas.param = (s_atlas.param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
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
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, s_warp, WARP_MIN_W, 0.0f, 0.0f);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, 0.0f, 0.0f, 0.0f, 0.0f);
}

static void draw_buffer(Vertex* vbo, int count);
static void draw_view(const Dream* d, const Player* p, const C3D_Mtx* projection);

// Draws one mesh group: frames shift the texture coordinates to another picture of the same size in the atlas
// (uvoff), scroll slides a repeating picture of its own.
static void draw_group(const Dream* d, const Group* gr)
{
	float du = 0.0f, dv = 0.0f;
	C3D_Tex* tex = &s_atlas;
	if (gr->anim) {
		const TileDef* t = &d->tiles[gr->kind];
		if (t->has_scroll && s_scrollOk[gr->kind]) {
			const Corners* c = &s_scrollUV[gr->kind];
			tex = &s_scrollTex[gr->kind];
			du = -fmodf(t->scroll[0] * s_time, 1.0f) * (c->u[1] - c->u[0]);
			dv = -fmodf(t->scroll[1] * s_time, 1.0f) * (c->v[2] - c->v[0]);
		} else if (t->num_frames) {
			int f = frame_now(t->fps, t->num_frames);
			if (f) {
				du = s_uv[t->frames[f - 1]].u[0] - s_uv[t->top].u[0];
				dv = s_uv[t->frames[f - 1]].v[0] - s_uv[t->top].v[0];
			}
		}
	}
	C3D_TexBind(0, tex);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locUvOff, du, dv, 0.0f, 0.0f);
	draw_buffer(s_vbo + gr->start, gr->count);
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
static float s_shRoll, s_shPitch, s_shYaw, s_shUp;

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
	if (s_shRoll != 0.0f || s_shPitch != 0.0f) {
		Mtx_RotateZ(m, s_shRoll, true);
		Mtx_RotateX(m, s_shPitch, true);
	}
	Mtx_RotateY(m, p->yaw + s_shYaw, true);
	if (move) Mtx_Translate(m, -p->x, -(eye_y + s_shUp), -p->z, true);
}

// The sky, the dream's mesh and its objects, seen from the player with this projection, into the current target.
static void draw_view(const Dream* d, const Player* p, const C3D_Mtx* projection)
{
	C3D_Mtx proj = *projection, view;
	float eye = p->cam_y + EYE_HEIGHT + 0.03f * p->bob_amt * sinf(p->bob);
	make_view(&view, p, eye, true);

	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locProj, &proj);
	if (s_skycount || s_skypiccount) {
		// The sky first: only turns with you, no fog, no breathing, no warp, no depth. The gradient in vertex colours,
		// then the picture band over it (cut-out pixels show the gradient).
		C3D_Mtx turn;
		make_view(&turn, p, 0.0f, false);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &turn);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, 1000.0f, 1.0f, 0.0f, 0.0f);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, 0.0f, WARP_MIN_W, 0.0f, 0.0f);
		set_brightness(1.0f);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		if (s_skycount) {
			set_stage0(false);
			draw_buffer(s_sky, s_skycount);
			set_stage0(true);
		}
		if (s_skypiccount) draw_buffer(s_sky + SKY_SIDES * SKY_VERTS_PER_SIDE, s_skypiccount);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		set_brightness(s_bright);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locWarp, s_warp, WARP_MIN_W, 0.0f, 0.0f);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, s_fogStart, s_fogScale, 0.0f, 0.0f);
	}
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &view);
	draw_mesh(d, p, &view);
	draw_buffer(s_bb, s_bbcount);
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
	build_billboards(d, p);
	build_sky(d);
	bind_state(d, fade, fade_rgb);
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
	build_billboards(d, p);
	build_sky(d);
	bind_state(d, 0.0f, 0);
	C3D_RenderTargetClear(s_photoTgt, C3D_CLEAR_ALL, clear_value(d->sky), 0);
	C3D_FrameDrawOn(s_photoTgt);
	C3D_SetViewport(0, 0, PHOTO_W, PHOTO_H);
	C3D_Mtx proj;
	Mtx_PerspStereo(&proj, C3D_AngleFromDegrees(FOV_DEG), (float)PHOTO_W / PHOTO_H, NEAR_PLANE, FAR_PLANE, 0.0f, SCREEN_DIST, false);
	draw_view(d, p, &proj);
	s_hasPhoto = true;
}

bool render_photo_image(C2D_Image* out)
{
	if (!s_hasPhoto) return false;
	*out = (C2D_Image){ &s_photoTex, &s_photoSub };
	return true;
}

void render_exit(void)
{
	if (s_vbo) linearFree(s_vbo);
	free(s_vcell);
	free(s_vshade);
	s_vbo = NULL;
	if (s_bb) linearFree(s_bb);
	s_bb = NULL;
	if (s_sky) linearFree(s_sky);
	s_sky = NULL;
	free_scroll_textures();
	if (s_capBuf) C2D_TextBufDelete(s_capBuf);
	s_capBuf = NULL;
	if (s_t3x) { Tex3DS_TextureFree(s_t3x); C3D_TexDelete(&s_atlas); }
	s_t3x = NULL;
	for (int eye = 0; eye < 2; eye++) {
		if (s_eyeTgt[eye]) { C3D_RenderTargetDelete(s_eyeTgt[eye]); C3D_TexDelete(&s_eyeTex[eye]); }
		s_eyeTgt[eye] = NULL;
	}
	if (s_photoTgt) { C3D_RenderTargetDelete(s_photoTgt); C3D_TexDelete(&s_photoTex); }
	s_photoTgt = NULL;
	if (s_left) C3D_RenderTargetDelete(s_left);
	if (s_right) C3D_RenderTargetDelete(s_right);
	shaderProgramFree(&s_prog);
	if (s_dvlb) DVLB_Free(s_dvlb);
}

C3D_RenderTarget* render_top_target(int eye) { return eye ? s_right : s_left; }
