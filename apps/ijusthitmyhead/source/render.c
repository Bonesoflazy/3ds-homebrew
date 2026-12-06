// The 3D world on the top screen.
//
// Every dream is one static mesh built when it loads: each grid cell is a column whose top is a floor, with side
// walls wherever a neighbour is lower and an optional ceiling. All textures share one atlas
// (romfs:/gfx/textures.t3x, built from gfx/textures/*.png and gfx/objects/*.png), so the world is one draw call per
// eye, plus one for the standing objects (rebuilt every frame to face the camera).
// Nearest-neighbour filtering and per-vertex fog give the low-fi look.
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
#define NEAR_PLANE  0.05f
#define FAR_PLANE   64.0f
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
static int               s_locProj, s_locView, s_locFog;
static C3D_RenderTarget* s_left;
static C3D_RenderTarget* s_right;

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

typedef struct { Vertex* out; int n; float r, g, b; } Emit;

static void put(Emit* e, float x, float y, float z, float u, float v, float shade)
{
	if (e->out) {
		Vertex* vx = &e->out[e->n];
		vx->pos[0] = x; vx->pos[1] = y; vx->pos[2] = z;
		vx->uv[0] = u;  vx->uv[1] = v;
		vx->col[0] = e->r * shade; vx->col[1] = e->g * shade; vx->col[2] = e->b * shade;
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
static void flat(Emit* e, int x, int z, float y, int tex, float shade)
{
	const Corners* c = &s_uv[tex];
	const float p[4][3] = { { x, y, z }, { x + 1, y, z }, { x, y, z + 1 }, { x + 1, y, z + 1 } };
	const float uv[4][2] = { { c->u[0], c->v[0] }, { c->u[1], c->v[1] }, { c->u[2], c->v[2] }, { c->u[3], c->v[3] } };
	quad(e, p, uv, shade);
}

// Vertical face from (ax, az) on the viewer's left to (bx, bz) on the right, spanning y_lo..y_hi. A texture is one
// tile wide and (height / width) tiles tall, so a 32x64 door covers two tiles of wall. The atlas can't repeat, so the
// face is split into texture-sized pieces stacked from the bottom (a door stands on the floor); the last piece at the
// top shows only the lower part of the texture.
static void wall(Emit* e, float ax, float az, float bx, float bz, float y_lo, float y_hi, int tex, float shade)
{
	const Corners* c = &s_uv[tex];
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
static void build_billboards(const Dream* d, float yaw)
{
	Emit e = { s_bb, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	float rx = cosf(yaw), rz = sinf(yaw);   // the camera's right
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		const Corners* c = &s_uv[o->tex];
		float hx = rx * o->w / 2, hz = rz * o->w / 2;
		const float p[4][3] = {
			{ o->x - hx, o->y + o->h, o->z - hz }, { o->x + hx, o->y + o->h, o->z + hz },
			{ o->x - hx, o->y,        o->z - hz }, { o->x + hx, o->y,        o->z + hz },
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

static int build(const Dream* d, Vertex* out)
{
	Emit e = { out, 0, ((d->light >> 16) & 0xFF) / 255.0f, ((d->light >> 8) & 0xFF) / 255.0f, (d->light & 0xFF) / 255.0f };
	for (int z = 0; z < d->h; z++) {
		for (int x = 0; x < d->w; x++) {
			const TileDef* t = dream_tile(d, x, z);
			if (!t) continue;
			float h = t->height;
			flat(&e, x, z, h, t->top, SHADE_TOP);
			if (t->has_ceiling) flat(&e, x, z, t->ceiling, t->ceil_tex, SHADE_CEIL);

			// Sides, each listed left-to-right as seen from outside the column.
			float n;
			if ((n = neighbour_top(d, x, z - 1)) < h) wall(&e, x + 1, z,     x,     z,     n, h, t->side, SHADE_NS);   // north face
			if ((n = neighbour_top(d, x, z + 1)) < h) wall(&e, x,     z + 1, x + 1, z + 1, n, h, t->side, SHADE_NS);   // south face
			if ((n = neighbour_top(d, x - 1, z)) < h) wall(&e, x,     z,     x,     z + 1, n, h, t->side, SHADE_EW);   // west face
			if ((n = neighbour_top(d, x + 1, z)) < h) wall(&e, x + 1, z + 1, x + 1, z,     n, h, t->side, SHADE_EW);   // east face
		}
	}
	return e.n;
}

bool render_build(const Dream* d)
{
	if (s_vbo) { linearFree(s_vbo); s_vbo = NULL; }
	s_vcount = build(d, NULL);
	if (s_vcount == 0) return true;
	s_vbo = linearAlloc(s_vcount * sizeof(Vertex));
	if (!s_vbo) { s_vcount = 0; return false; }
	build(d, s_vbo);
	GSPGPU_FlushDataCache(s_vbo, s_vcount * sizeof(Vertex));
	return true;
}

// ---- setup and drawing ------------------------------------------------------------------------

bool render_init(char* err, size_t errlen)
{
	s_dvlb = DVLB_ParseFile((u32*)world_shbin, world_shbin_size);
	shaderProgramInit(&s_prog);
	shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
	s_locProj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
	s_locView = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
	s_locFog  = shaderInstanceGetUniformLocation(s_prog.vertexShader, "fogParam");

	s_left  = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	s_right = C3D_RenderTargetCreate(TOP_H, TOP_W, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(s_left,  GFX_TOP, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(s_right, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
	gfxSet3D(true);

	s_bb = linearAlloc(MAX_OBJECTS * 6 * sizeof(Vertex));
	if (!s_bb) { snprintf(err, errlen, "Out of memory (objects)"); return false; }
	return load_textures(err, errlen);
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

	// Stage 0: texture x vertex colour; alpha from the texture (cut-out pictures).
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);

	// Stage 1: fog. Mix toward the sky colour by the vertex alpha (1 = no fog).
	env = C3D_GetTexEnv(1);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
	C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	C3D_TexEnvColor(env, skyABGR);

	// Stage 2: fade for dream changes. Mix toward the fade colour by the constant's alpha (0 = no fade).
	env = C3D_GetTexEnv(2);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_CONSTANT);
	C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	C3D_TexEnvColor(env, rgb_to_abgr(fade_rgb, (u8)(fade * 255.0f + 0.5f)));

	for (int i = 3; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));

	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_AlphaTest(true, GPU_GREATER, 0x7F);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);

	float range = d->fog_end - d->fog_start;
	C3D_FVUnifSet(GPU_VERTEX_SHADER, s_locFog, d->fog_start, 1.0f / (range > 0.01f ? range : 0.01f), 0.0f, 0.0f);
}

static void draw_buffer(Vertex* vbo, int count)
{
	if (!count) return;
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, vbo, sizeof(Vertex), 3, 0x210);
	C3D_DrawArrays(GPU_TRIANGLES, 0, count);
}

static void draw_eye(C3D_RenderTarget* target, const Player* p, float iod, u32 clear_rgb)
{
	C3D_RenderTargetClear(target, C3D_CLEAR_ALL, (clear_rgb << 8) | 0xFF, 0);
	C3D_FrameDrawOn(target);

	C3D_Mtx proj, view;
	Mtx_PerspStereoTilt(&proj, C3D_AngleFromDegrees(FOV_DEG), C3D_AspectRatioTop, NEAR_PLANE, FAR_PLANE,
	                    iod, SCREEN_DIST, false);

	float eye = p->cam_y + EYE_HEIGHT + 0.03f * p->bob_amt * sinf(p->bob);
	Mtx_Identity(&view);
	Mtx_RotateY(&view, p->yaw, true);
	Mtx_Translate(&view, -p->x, -eye, -p->z, true);

	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locProj, &proj);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_locView, &view);
	draw_buffer(s_vbo, s_vcount);
	draw_buffer(s_bb, s_bbcount);
}

void render_world(const Dream* d, const Player* p, float fade, u32 fade_rgb)
{
	if (fade < 0.0f) fade = 0.0f;
	if (fade > 1.0f) fade = 1.0f;
	float iod = osGet3DSliderState() / 3.0f;
	build_billboards(d, p->yaw);
	bind_state(d, fade, fade_rgb);
	u32 clear = lerp_rgb(d->sky, fade_rgb, fade);
	draw_eye(s_left, p, -iod, clear);
	if (iod > 0.0f) draw_eye(s_right, p, iod, clear);
}

void render_exit(void)
{
	if (s_vbo) linearFree(s_vbo);
	s_vbo = NULL;
	if (s_bb) linearFree(s_bb);
	s_bb = NULL;
	if (s_t3x) { Tex3DS_TextureFree(s_t3x); C3D_TexDelete(&s_atlas); }
	s_t3x = NULL;
	if (s_left) C3D_RenderTargetDelete(s_left);
	if (s_right) C3D_RenderTargetDelete(s_right);
	shaderProgramFree(&s_prog);
	if (s_dvlb) DVLB_Free(s_dvlb);
}

C3D_RenderTarget* render_top_target(int eye) { return eye ? s_right : s_left; }
