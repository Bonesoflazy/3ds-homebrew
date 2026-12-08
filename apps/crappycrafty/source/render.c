// citro3d: the world on the top screen.
//
// Each eye: clear (colour and depth, every frame: VRAM isn't zeroed on a real 3DS), the sun and moon, then every
// meshed section in view in three passes: solid, cutout (alpha-tested: leaves, plants), the block outline, then
// translucent (water, ice: blended, no depth writes, farthest first). Sections are culled against the view's four
// side planes. A section's vertices are in 1/16 block from its corner; its model-view matrix places and scales
// them, and all quads share one index buffer (0 1 2, 2 3 0, ...).
//
// Time of day (world.time, 24000 ticks a day, 0 = sunrise): daylight is 0..1, sky light is darkened by
// daySub = 11 x (1 - daylight) in the shader, and the sky colour (also the fog colour) runs from a pale day blue
// through a dusky orange to night.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "world_shbin.h"

#define DISPLAY_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

#define NEAR_PLANE  0.05f     // stereo eye shift (up to 0.16) + near corner (1.5 x near) stays under the player's half width 0.3
#define MAX_TEX     1024
#define MAX_INDEX_QUADS 6144  // the most quads in one section's pass (mesh.c's scratch size)

C3D_RenderTarget* top_left;
C3D_RenderTarget* top_right;
C3D_RenderTarget* bottom;
C2D_SpriteSheet ui_sheet;

static DVLB_s* s_dvlb;
static shaderProgram_s s_prog;
static int uProj, uMV, uFog, uLight;
static C3D_AttrInfo s_attr;
static C3D_Tex s_atlas;
static Tex3DS_Texture s_t3x;
static char s_texName[MAX_TEX][32];
static int s_numTex;
static u16* s_index;               // linear memory
static Vertex* s_dyn;              // sun, moon, outline (linear, rewritten each frame)
#define DYN_QUADS 2048        // sun, moon, outline, digging shade, dropped items (both eyes)

int render_texture(const char* name)
{
	for (int i = 0; i < s_numTex; i++) if (!strcmp(s_texName[i], name)) return i;
	return -1;
}

void render_texture_uv(int tex, float* u0, float* v0, float* u1, float* v1)
{
	if (tex < 0 || tex >= s_numTex) { *u0 = *v0 = *u1 = *v1 = 0; return; }
	const Tex3DS_SubTexture* st = Tex3DS_GetSubTexture(s_t3x, tex);
	float l = st->left, t = st->top, r = st->right, b = st->bottom;
	// A small inset keeps nearest filtering from ever reading the neighbouring picture.
	float du = 0.02f / s_atlas.width, dv = 0.02f / s_atlas.height;
	*u0 = l + du; *u1 = r - du;
	*v0 = t + (t > b ? -dv : dv); *v1 = b + (t > b ? dv : -dv);
}

bool render_texture_average(int tex, u8 rgb[3])
{
	if (tex < 0 || tex >= s_numTex || !s_atlas.data) return false;
	const Tex3DS_SubTexture* st = Tex3DS_GetSubTexture(s_t3x, tex);
	int W = s_atlas.width, H = s_atlas.height;
	float va = st->top < st->bottom ? st->top : st->bottom, vb = st->top < st->bottom ? st->bottom : st->top;
	int x0 = (int)(st->left * W + 0.5f), x1 = (int)(st->right * W + 0.5f);
	int y0 = (int)(va * H + 0.5f), y1 = (int)(vb * H + 0.5f);
	const u32* px = (const u32*)s_atlas.data;           // RGBA8: 0xRRGGBBAA
	u32 r = 0, g = 0, b = 0, n = 0;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++) {
			u32 v = px[tex_tiled_index(x, H - 1 - y, W)];   // memory rows run from v = 1 down
			if ((v & 0xFF) < 128) continue;
			r += v >> 24; g += (v >> 16) & 0xFF; b += (v >> 8) & 0xFF; n++;
		}
	if (!n) return false;
	rgb[0] = (u8)(r / n); rgb[1] = (u8)(g / n); rgb[2] = (u8)(b / n);
	return true;
}

bool render_init(char* err, size_t errlen)
{
	top_left = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	top_right = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(top_left, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(top_right, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
	bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

	s_dvlb = DVLB_ParseFile((u32*)world_shbin, world_shbin_size);
	shaderProgramInit(&s_prog);
	shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
	uProj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
	uMV = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
	uFog = shaderInstanceGetUniformLocation(s_prog.vertexShader, "fogParam");
	uLight = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightParam");

	AttrInfo_Init(&s_attr);
	AttrInfo_AddLoader(&s_attr, 0, GPU_SHORT, 4);
	AttrInfo_AddLoader(&s_attr, 1, GPU_SHORT, 2);
	AttrInfo_AddLoader(&s_attr, 2, GPU_UNSIGNED_BYTE, 4);

	FILE* f = fopen("romfs:/gfx/blocks.t3x", "rb");
	if (!f) { snprintf(err, errlen, "Missing romfs:/gfx/blocks.t3x"); return false; }
	s_t3x = Tex3DS_TextureImportStdio(f, &s_atlas, NULL, false);
	fclose(f);
	if (!s_t3x) { snprintf(err, errlen, "Couldn't load the block pictures"); return false; }
	C3D_TexSetFilter(&s_atlas, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&s_atlas, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

	char* names = text_read("romfs:/gfx/blocks.txt");
	if (!names) { snprintf(err, errlen, "Missing romfs:/gfx/blocks.txt"); return false; }
	char* cur = names;
	char* line;
	int count = (int)Tex3DS_GetNumSubTextures(s_t3x);
	while ((line = text_next_line(&cur)) && s_numTex < MAX_TEX && s_numTex < count)
		snprintf(s_texName[s_numTex++], 32, "%s", line);
	free(names);

	ui_sheet = C2D_SpriteSheetLoad("romfs:/gfx/ui.t3x");
	if (!ui_sheet) { snprintf(err, errlen, "Missing romfs:/gfx/ui.t3x"); return false; }

	s_index = linearAlloc(sizeof(u16) * 6 * MAX_INDEX_QUADS);
	s_dyn = linearAlloc(sizeof(Vertex) * 4 * DYN_QUADS);
	if (!s_index || !s_dyn) { snprintf(err, errlen, "Out of video memory"); return false; }
	for (int q = 0; q < MAX_INDEX_QUADS; q++) {
		u16 b = (u16)(q * 4);
		u16* p = s_index + q * 6;
		p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b + 2; p[4] = b + 3; p[5] = b;
	}
	GSPGPU_FlushDataCache(s_index, sizeof(u16) * 6 * MAX_INDEX_QUADS);
	return true;
}

void render_exit(void)
{
	if (ui_sheet) C2D_SpriteSheetFree(ui_sheet);
	if (s_t3x) Tex3DS_TextureFree(s_t3x);
	C3D_TexDelete(&s_atlas);
	shaderProgramFree(&s_prog);
	if (s_dvlb) DVLB_Free(s_dvlb);
	if (s_index) linearFree(s_index);
	if (s_dyn) linearFree(s_dyn);
}

void render_free_section(Section* s)
{
	if (s->vbo) linearFree(s->vbo);
	s->vbo = NULL;
	s->quads[0] = s->quads[1] = s->quads[2] = 0;
}

// Main thread, after C3D_FrameBegin (the GPU has finished the last frame, so the old buffer can go).
void render_upload(Section* s, const Job* j)
{
	render_free_section(s);
	memcpy(s->conn, j->conn, 6);
	s->vis_ok = true;
	int total = j->quads[0] + j->quads[1] + j->quads[2];
	s->empty = total == 0;
	if (!total || !j->verts) return;
	size_t bytes = sizeof(Vertex) * 4 * total;
	s->vbo = linearAlloc(bytes);
	if (!s->vbo) { s->empty = true; return; }   // out of video memory: this section stays invisible
	memcpy(s->vbo, j->verts, bytes);
	GSPGPU_FlushDataCache(s->vbo, bytes);
	for (int p = 0; p < 3; p++) s->quads[p] = (u16)j->quads[p];
}

// ---- time of day -------------------------------------------------------------------------------------
static float day_angle(void) { return (float)(world.time % DAY_TICKS) / DAY_TICKS; }   // 0 sunrise, 0.25 noon

float sky_daylight(void)
{
	float a = day_angle();
	float d = cosf((a - 0.25f) * 2.0f * (float)M_PI) * 2.0f + 0.5f;
	return clampf(d, 0.0f, 1.0f);
}

static u32 mix_rgb(u32 a, u32 b, float t)
{
	int r = (int)(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t);
	int g = (int)(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t);
	int bl = (int)((a & 255) * (1 - t) + (b & 255) * t);
	return (u32)(r << 16 | g << 8 | bl);
}

u32 sky_colour(void)
{
	float d = sky_daylight();
	u32 c = mix_rgb(0x0B0E1F, 0x9CC6EE, d);
	// Dusk and dawn: a warm band while the sun is near the horizon.
	float a = day_angle();
	float edge = fminf(fabsf(a - 0.0f), fminf(fabsf(a - 0.5f), fabsf(a - 1.0f)));
	float warm = clampf(1.0f - edge / 0.04f, 0, 1) * 0.55f;
	return mix_rgb(c, 0xE58A55, warm);
}

// ---- drawing ------------------------------------------------------------------------------------------
static float s_planes[4][4];
static void make_planes(const C3D_Mtx* m)
{
	// Clip space: -w <= x, y <= w. Rows of the combined matrix give the side planes.
	for (int i = 0; i < 2; i++)
		for (int s = 0; s < 2; s++) {
			float sign = s ? -1.0f : 1.0f;
			float* p = s_planes[i * 2 + s];
			p[0] = m->r[3].x + sign * m->r[i].x;
			p[1] = m->r[3].y + sign * m->r[i].y;
			p[2] = m->r[3].z + sign * m->r[i].z;
			p[3] = m->r[3].w + sign * m->r[i].w;
		}
}

static bool box_visible(float x0, float y0, float z0, float size, float height)
{
	for (int i = 0; i < 4; i++) {
		const float* p = s_planes[i];
		float x = p[0] > 0 ? x0 + size : x0, y = p[1] > 0 ? y0 + height : y0, z = p[2] > 0 ? z0 + size : z0;
		if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0) return false;
	}
	return true;
}

// unit: vertex positions per block (16 for meshes; the outline uses 256 for its thin bars).
static void set_mv_unit(const C3D_Mtx* view, float x, float y, float z, float unit)
{
	C3D_Mtx mv;
	Mtx_Copy(&mv, view);
	Mtx_Translate(&mv, x, y, z, true);
	Mtx_Scale(&mv, 1.0f / unit, 1.0f / unit, 1.0f / unit);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMV, &mv);
}
static void set_mv(const C3D_Mtx* view, float x, float y, float z) { set_mv_unit(view, x, y, z, 16.0f); }

static void draw_pass(const Section* s, int pass)
{
	int off = 0;
	for (int p = 0; p < pass; p++) off += s->quads[p];
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, (Vertex*)s->vbo + 4 * off, sizeof(Vertex), 3, 0x210);
	C3D_DrawElements(GPU_TRIANGLES, s->quads[pass] * 6, C3D_UNSIGNED_SHORT, s_index);
}

static void stage_world(u32 fog_rgb)
{
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	env = C3D_GetTexEnv(1);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
	C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
	C3D_TexEnvColor(env, 0xFF000000u | ((fog_rgb & 255) << 16) | (fog_rgb & 0xFF00) | ((fog_rgb >> 16) & 255));
	for (int i = 2; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
}

static void stage_flat(u32 abgr)
{
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_CONSTANT, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_TexEnvColor(env, abgr);
	for (int i = 1; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
}

// A quad into the dynamic buffer, corners in world units * 16 relative to (ox, oy, oz) (set_mv'd by the caller).
static int s_dynN;
static Vertex* dyn_quad(const float c[4][3], int tex, u8 sky, u8 blk, u8 shade, float unit)
{
	if (s_dynN >= DYN_QUADS) return NULL;
	Vertex* v = s_dyn + 4 * s_dynN++;
	float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
	if (tex >= 0) render_texture_uv(tex, &u0, &v0, &u1, &v1);
	const float us[4] = { u0, u1, u1, u0 }, vs[4] = { v1, v1, v0, v0 };
	for (int i = 0; i < 4; i++) {
		for (int k = 0; k < 3; k++) v[i].pos[k] = (s16)lrintf(c[i][k] * unit);
		v[i].pos[3] = 0;
		v[i].uv[0] = (s16)(us[i] * 32767); v[i].uv[1] = (s16)(vs[i] * 32767);
		v[i].lt[0] = sky; v[i].lt[1] = blk; v[i].lt[2] = shade; v[i].lt[3] = 0;
	}
	return v;
}

static void draw_dyn(int first, int n)
{
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, s_dyn + 4 * first, sizeof(Vertex), 3, 0x210);
	C3D_DrawElements(GPU_TRIANGLES, n * 6, C3D_UNSIGNED_SHORT, s_index);
}

typedef struct { const Section* s; float x, y, z, d; } Visible;
static Visible s_vis[(2 * MAX_RADIUS + 5) * (2 * MAX_RADIUS + 5) * SECTIONS];
static int cmp_far_first(const void* a, const void* b)
{
	float d = ((const Visible*)b)->d - ((const Visible*)a)->d;
	return d > 0 ? 1 : d < 0 ? -1 : 0;
}

// Which sections to draw: a walk outward from the camera's section (cave culling, after Tommaso Checchi's
// method). A step from one section into the next is taken only if (1) the next is in the view, (2) it doesn't go
// back against any direction already taken on this path, and (3) open blocks connect the face we came in through
// to the face we leave by. So caves under the ground (and the far side of hills) are skipped unless you can
// actually see into them. Sections not meshed yet count as fully open.
#define VIS_R    (MAX_RADIUS + 1)
#define VIS_W    (2 * VIS_R + 1)
typedef struct { s8 dx, dz, sy, from; u8 dirs; } VisStep;
static VisStep s_visQueue[VIS_W * VIS_W * SECTIONS];
static u8 s_visSeen[VIS_W * VIS_W * SECTIONS];

// ---- dropped items (entity.c draws them through these) ----
float render_cam_yaw;
static C3D_Mtx s_itemView;      // this eye's view (camera at the origin, then minus the eye)
static int s_itemFirst;
void render_set_model(float x, float y, float z) { set_mv_unit(&s_itemView, x, y, z, 256.0f); s_itemFirst = s_dynN; }
void render_item_quad(const float c[4][3], int tex, u8 light, u8 shade) { dyn_quad(c, tex, light >> 4, light & 15, shade, 1.0f); }
void render_item_flush(void)
{
	if (s_dynN > s_itemFirst) draw_dyn(s_itemFirst, s_dynN - s_itemFirst);
	s_itemFirst = s_dynN;
}

int render_drawn_sections;
static int find_visible(const float eye[3])
{
	static const int dir[6][3] = { {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0} };   // FACE_* order
	const int R = world.radius + 1;
	const float maxd = R * 16.0f;
	const int ccx = (int)floorf(eye[0] / 16), ccz = (int)floorf(eye[2] / 16);
	int csy = (int)floorf(eye[1] / 16);
	if (csy < 0) csy = 0;
	if (csy >= SECTIONS) csy = SECTIONS - 1;
	memset(s_visSeen, 0, sizeof(s_visSeen));
	int head = 0, tail = 0, nvis = 0;
	#define SEEN(dx, dz, sy) s_visSeen[((dx) + VIS_R) * VIS_W * SECTIONS + ((dz) + VIS_R) * SECTIONS + (sy)]
	s_visQueue[tail++] = (VisStep){ 0, 0, (s8)csy, -1, 0 };
	SEEN(0, 0, csy) = 1;
	while (head < tail) {
		VisStep e = s_visQueue[head++];
		Chunk* c = world_chunk_lit(ccx + e.dx, ccz + e.dz);
		const Section* sec = c ? &c->sec[(int)e.sy] : NULL;
		float x0 = (ccx + e.dx) * 16.0f, y0 = e.sy * 16.0f, z0 = (ccz + e.dz) * 16.0f;
		if (sec && sec->vbo) {
			float ddx = x0 + 8 - eye[0], dy = y0 + 8 - eye[1], ddz = z0 + 8 - eye[2];
			s_vis[nvis++] = (Visible){ sec, x0, y0, z0, ddx * ddx + dy * dy + ddz * ddz };
		}
		for (int d = 0; d < 6; d++) {
			if (e.dirs & (1 << (d ^ 1))) continue;                                   // never turn back
			if (e.from >= 0 && sec && sec->vis_ok && !(sec->conn[(int)e.from] & (1 << d))) continue;
			int nx = e.dx + dir[d][0], ny = e.sy + dir[d][1], nz = e.dz + dir[d][2];
			if (ny < 0 || ny >= SECTIONS || nx < -R || nx > R || nz < -R || nz > R) continue;
			if (SEEN(nx, nz, ny)) continue;
			float bx = (ccx + nx) * 16.0f, bz = (ccz + nz) * 16.0f;
			float hx = bx + 8 - eye[0], hz = bz + 8 - eye[2];
			if (hx * hx + hz * hz > maxd * maxd) continue;
			if (!box_visible(bx, ny * 16.0f, bz, 16, 16)) continue;
			SEEN(nx, nz, ny) = 1;
			s_visQueue[tail++] = (VisStep){ (s8)nx, (s8)nz, (s8)ny, (s8)(d ^ 1), (u8)(e.dirs | (1 << d)) };
		}
	}
	#undef SEEN
	return nvis;
}

void render_frame(float partial, float iod)
{
	float eye[3];
	player_eye(partial, eye);
	const u32 sky = sky_colour();
	const float dayl = sky_daylight();
	const float far = world.radius * 16.0f + 24.0f;
	const float fog_end = world.radius * 16.0f - 2.0f, fog_start = fog_end * 0.55f;
	// The sun and moon positions for the dynamic buffer.
	float ang = day_angle() * 2.0f * (float)M_PI;   // 0 = sunrise in the east (+x)
	int sunTex = render_texture("sun"), moonTex = render_texture("moon");
	// The GPU reads the dynamic quads at C3D_FrameEnd, so both eyes append (never overwrite) and it is flushed once.
	s_dynN = 0;

	for (int e = 0; e < (iod > 0.0f ? 2 : 1); e++) {
		C3D_RenderTarget* t = e ? top_right : top_left;
		C3D_RenderTargetClear(t, C3D_CLEAR_ALL, (((sky >> 16) & 255) << 24) | (((sky >> 8) & 255) << 16) | ((sky & 255) << 8) | 0xFF, 0);
		C3D_FrameDrawOn(t);

		C3D_Mtx proj, view;
		Mtx_PerspStereoTilt(&proj, C3D_AngleFromDegrees(settings.fov), C3D_AspectRatioTop, NEAR_PLANE, far,
		                    e ? iod : -iod, 2.0f, false);
		Mtx_Identity(&view);
		Mtx_RotateX(&view, -player.pitch, true);
		Mtx_RotateY(&view, player.yaw, true);

		C3D_BindProgram(&s_prog);
		C3D_SetAttrInfo(&s_attr);
		C3D_TexBind(0, &s_atlas);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uLight, 11.0f * (1.0f - dayl), 0, 0, 0);
		C3D_CullFace(GPU_CULL_BACK_CCW);

		// Sun and moon: around the eye (rotation only), no fog, behind everything.
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uFog, 10000.0f, 1.0f, 0, 0);
		stage_world(sky);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C3D_AlphaTest(true, GPU_GREATER, 0x20);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);   // glows over the sky
		int sunFirst = s_dynN;
		for (int body = 0; body < 2; body++) {
			float a = ang + (body ? (float)M_PI : 0.0f);
			float dx = cosf(a), dy = sinf(a);              // the direction of the body (x east, y up)
			float cx = dx * 10.0f, cy = dy * 10.0f, s = body ? 0.9f : 1.15f;
			// A square facing the eye: one side along z, the other along the up of the arc.
			float ux = -dy * s, uy = dx * s;
			float c[4][3] = { { cx - ux, cy - uy, s }, { cx - ux, cy - uy, -s }, { cx + ux, cy + uy, -s }, { cx + ux, cy + uy, s } };
			dyn_quad(c, body ? moonTex : sunTex, 15, 15, 255, 16.0f);
		}
		C3D_Mtx sv;
		Mtx_Copy(&sv, &view);
		Mtx_Scale(&sv, 1.0f / 16, 1.0f / 16, 1.0f / 16);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMV, &sv);
		C3D_CullFace(GPU_CULL_NONE);
		draw_dyn(sunFirst, 2);
		C3D_CullFace(GPU_CULL_BACK_CCW);

		Mtx_Translate(&view, -eye[0], -eye[1], -eye[2], true);
		C3D_Mtx clip;
		Mtx_Multiply(&clip, &proj, &view);
		make_planes(&clip);

		int nvis = find_visible(eye);
		render_drawn_sections = nvis;

		C3D_FVUnifSet(GPU_VERTEX_SHADER, uFog, fog_start, 1.0f / (fog_end - fog_start), 0, 0);
		stage_world(sky);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
		for (int i = 0; i < nvis; i++)
			if (s_vis[i].s->quads[PASS_SOLID]) { set_mv(&view, s_vis[i].x, s_vis[i].y, s_vis[i].z); draw_pass(s_vis[i].s, PASS_SOLID); }
		C3D_AlphaTest(true, GPU_GREATER, 0x7F);
		for (int i = 0; i < nvis; i++)
			if (s_vis[i].s->quads[PASS_CUTOUT]) { set_mv(&view, s_vis[i].x, s_vis[i].y, s_vis[i].z); draw_pass(s_vis[i].s, PASS_CUTOUT); }

		// Dropped items (cutout like leaves, lit by the block they're in, both sides of their pictures).
		Mtx_Copy(&s_itemView, &view);
		render_cam_yaw = player.yaw;
		C3D_CullFace(GPU_CULL_NONE);
		ents_draw(partial);
		C3D_CullFace(GPU_CULL_BACK_CCW);

		// The outline of the block you're looking at: 12 thin dark bars.
		if (player.has_target) {
			int first = s_dynN;
			const float w = 0.025f, lo = -0.004f, hi = 1.004f;
			for (int axis = 0; axis < 3; axis++)
				for (int k = 0; k < 4; k++) {
					float a = (k & 1) ? hi : lo, b = (k & 2) ? hi : lo;
					// Two crossed thin quads along this edge so it shows from any side.
					for (int flat = 0; flat < 2; flat++) {
						float p[4][3];
						for (int v = 0; v < 4; v++) {
							float along = (v == 1 || v == 2) ? hi : lo;
							float off = (v >= 2) ? w : -w;
							float q[3];
							q[axis] = along;
							int o1 = (axis + 1) % 3, o2 = (axis + 2) % 3;
							q[o1] = a + (flat ? off : 0);
							q[o2] = b + (flat ? 0 : off);
							p[v][0] = q[0]; p[v][1] = q[1]; p[v][2] = q[2];
						}
						dyn_quad(p, -1, 15, 15, 255, 256.0f);
					}
				}
			set_mv_unit(&view, (float)player.tx, (float)player.ty, (float)player.tz, 256.0f);
			stage_flat(0x70000000);
			C3D_AlphaTest(false, GPU_ALWAYS, 0);
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
			C3D_CullFace(GPU_CULL_NONE);
			draw_dyn(first, s_dynN - first);
			// Breaking: the block darkens as it gives way.
			if (player.break_progress > 0) {
				int bfirst = s_dynN;
				const float lo2 = -0.006f, hi2 = 1.006f;
				for (int axis = 0; axis < 3; axis++)
					for (int side = 0; side < 2; side++) {
						float p[4][3];
						static const int uv[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
						for (int v = 0; v < 4; v++) {
							p[v][axis] = side ? hi2 : lo2;
							p[v][(axis + 1) % 3] = uv[v][0] ? hi2 : lo2;
							p[v][(axis + 2) % 3] = uv[v][1] ? hi2 : lo2;
						}
						dyn_quad(p, -1, 15, 15, 255, 256.0f);
					}
				u32 a = (u32)(clampf(player.break_progress, 0, 1) * 150.0f);
				stage_flat(a << 24);
				C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
				draw_dyn(bfirst, s_dynN - bfirst);
				C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
			}
			C3D_CullFace(GPU_CULL_BACK_CCW);
			stage_world(sky);
		}

		// Translucent: farthest first, blended, depth tested but not written.
		qsort(s_vis, nvis, sizeof(Visible), cmp_far_first);
		C3D_AlphaTest(true, GPU_GREATER, 0);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
		for (int i = 0; i < nvis; i++)
			if (s_vis[i].s->quads[PASS_TRANSLUCENT]) { set_mv(&view, s_vis[i].x, s_vis[i].y, s_vis[i].z); draw_pass(s_vis[i].s, PASS_TRANSLUCENT); }
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		C3D_CullFace(GPU_CULL_NONE);
	}
	GSPGPU_FlushDataCache(s_dyn, sizeof(Vertex) * 4 * DYN_QUADS);
}

// A picture from the block atlas as a citro2d image (the hotbar's icons).
bool render_block_image(int tex, C2D_Image* out)
{
	if (tex < 0 || tex >= s_numTex) return false;
	out->tex = &s_atlas;
	out->subtex = Tex3DS_GetSubTexture(s_t3x, tex);
	return true;
}
