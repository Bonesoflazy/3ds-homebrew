// Short, strange video clips (the user's request, 2026-12-09, after LSD: Dream Emulator's pixelated clips): behind the
// main menu, now and then between dreams, on things in dreams, on the wake screen and in a save's flashbacks.
//
// romfs/video/NAME.ijv, made from any video by tools/make_video.bat (make_video.py documents the format): a few
// pixels (100 x 60), a few frames a second, at most 16 colours for the whole clip, each frame stored as what changed
// from the one before. A clip is read into memory whole (tens of KB); each frame due is decoded into a byte per
// pixel, then written through the palette into a small RGB565 texture. The game plays with the palette as it goes
// (game.txt video_colours): drifting hues, colours cycling, flashes of negative, wrong colours.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include "game.h"

#define MAX_EFFECTS 5
static int  s_effects[MAX_EFFECTS] = { VFX_DRIFT, VFX_CYCLE, VFX_FLASH, VFX_WRONG, VFX_NONE };
static int  s_numEffects = MAX_EFFECTS;
static bool s_read;
static float s_amount = 0.12f;   // game.txt video_colour_amount: how strong the effects are (1 = very)

static void video_setting(const char* key, char* val)
{
	if (!strcmp(key, "video_colour_amount")) {
		float a;
		if (text_float(val, &a)) s_amount = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
		return;
	}
	if (strcmp(key, "video_colours")) return;
	static const char* names[] = { "none", "drift", "cycle", "flash", "wrong" };
	s_numEffects = 0;
	for (char* w = strtok(val, ", "); w && s_numEffects < MAX_EFFECTS; w = strtok(NULL, ", "))
		for (int i = 0; i < 5; i++) if (!strcmp(w, names[i])) s_effects[s_numEffects++] = i;
	if (!s_numEffects) s_effects[s_numEffects++] = VFX_NONE;
}

static u16 pow2_at_least(int n) { u16 p = 8; while (p < n) p <<= 1; return p; }

// Where pixel (x, y) of a w-wide texture sits in memory: 8 x 8 tiles in rows, Morton order inside a tile (bits x0 y0
// x1 y1 x2 y2); memory row 0 is the picture's top (see the workspace CLAUDE.md).
static u32 tiled(int x, int y, int w)
{
	u32 tile = ((y >> 3) * (w >> 3) + (x >> 3)) * 64;
	int mx = x & 7, my = y & 7;
	return tile + ((mx & 1) | ((my & 1) << 1) | ((mx & 2) << 1) | ((my & 2) << 2) | ((mx & 4) << 2) | ((my & 4) << 3));
}

bool video_open(Video* v, const char* name, bool loop)
{
	if (!s_read) { text_settings("romfs:/game.txt", video_setting); s_read = true; }
	memset(v, 0, sizeof(*v));
	char path[64];
	snprintf(path, sizeof(path), "romfs:/video/%.23s.ijv", name);
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (size < 16 || size > VIDEO_MAX_FILE) { fclose(f); return false; }
	v->file = malloc(size);
	bool ok = v->file && fread(v->file, 1, size, f) == (size_t)size;
	fclose(f);
	const u8* h = v->file;
	if (!ok || memcmp(h, "IJV1", 4)) { video_close(v); return false; }
	v->w = h[4] | h[5] << 8;
	v->h = h[6] | h[7] << 8;
	v->fps = h[8];
	v->ncol = h[9];
	v->frames = h[10] | h[11] << 8;
	v->data = 16 + 3 * v->ncol;
	if (v->w < 1 || v->w > 256 || v->h < 1 || v->h > 128 || !v->fps || v->ncol < 1 || v->ncol > 16 || !v->frames ||
	    v->data > (u32)size) { video_close(v); return false; }
	memcpy(v->pal, h + 16, 3 * v->ncol);
	v->size = size;
	v->idx = calloc(v->w * v->h, 1);
	u16 tw = pow2_at_least(v->w), th = pow2_at_least(v->h);
	if (!v->idx || !C3D_TexInit(&v->tex, tw, th, GPU_RGB565)) { video_close(v); return false; }
	v->has_tex = true;
	C3D_TexSetFilter(&v->tex, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&v->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	memset(v->tex.data, 0, tw * th * 2);
	v->sub = (Tex3DS_SubTexture){ v->w, v->h, 0.0f, 1.0f, (float)v->w / tw, 1.0f - (float)v->h / th };
	v->img = (C2D_Image){ &v->tex, &v->sub };
	snprintf(v->name, sizeof(v->name), "%.23s", name);
	v->loop = loop;
	v->pos = v->data;
	v->shown = -1;
	v->effect = s_effects[rand() % s_numEffects];
	v->seed = rand() / (float)RAND_MAX;
	return true;
}

// Decodes the next frame into idx (see make_video.py for the tokens). False at the end of the file or if it's broken.
static bool decode(Video* v)
{
	if (v->pos + 4 > v->size) return false;
	const u8* f = v->file;
	u32 len = f[v->pos] | f[v->pos + 1] << 8 | f[v->pos + 2] << 16 | (u32)f[v->pos + 3] << 24;
	u32 p = v->pos + 4, end = p + len, i = 0, n = v->w * v->h;
	if (end > v->size) return false;
	while (p < end && i < n) {
		u8 t = f[p++];
		if (t < 0x80) i += t + 1;
		else if (t < 0xC0) {
			u32 k = t - 0x7F;
			if (p >= end) break;
			u8 c = f[p++] & 15;
			if (i + k > n) k = n - i;
			memset(v->idx + i, c, k);
			i += k;
		} else {
			u32 k = t - 0xBF;
			for (u32 j = 0; j < k && i < n && p + j / 2 < end; j++, i++) {
				u8 b = f[p + j / 2];
				v->idx[i] = (j & 1) ? (b & 15) : (b >> 4);
			}
			p += (k + 1) / 2;
		}
	}
	v->pos = end;
	return true;
}

// The palette as it looks now, with this play's colour effect, as RGB565.
// The effects, kept faint on purpose (the user, 2026-12-09: "barely noticable so it feels like something is off"),
// all scaled by video_colour_amount (a = 0.12 by default; 1 is a lot): drift swings the hues a × 180 degrees either
// way and back over about 11 s; wrong turns them a × 180 degrees for the whole play; cycle pulls every colour a
// little (up to a) toward the one half the palette away, slowly; flash goes a toward the negative for 0.12 s at
// uneven moments (one in each 4.5 s, somewhere in it). Before, these turned the hues all the way round, swapped
// the colours three times a second and flashed fully negative: too much.
static float hash01(int n)
{
	u32 x = (u32)n * 2654435761u;
	x ^= x >> 15;
	x *= 2246822519u;
	x ^= x >> 13;
	return (x & 0xFFFF) / 65535.0f;
}

static void palette_now(const Video* v, u16 out[16])
{
	float t = v->t, ang = 0.0f, a = s_amount, neg = 0.0f, pull = 0.0f;
	switch (v->effect) {
	case VFX_DRIFT: ang = a * (float)M_PI * sinf(t * 0.57f + v->seed * 6.28f); break;
	case VFX_WRONG: ang = a * (float)M_PI * (v->seed < 0.5f ? -1.0f : 1.0f); break;
	case VFX_CYCLE: pull = a * 0.5f * (1.0f - cosf(t * 0.9f + v->seed * 6.28f)); break;
	case VFX_FLASH: {
		float u = t + v->seed * 7.0f;
		int slot = (int)(u / 4.5f);
		float at = slot * 4.5f + hash01(slot) * 4.3f;
		if (u >= at && u < at + 0.12f) neg = a;
		break;
	}
	}
	float c = cosf(ang), s = sinf(ang);
	for (int i = 0; i < 16; i++) {
		const u8* p = v->pal[i % v->ncol];
		float r = p[0], g = p[1], b = p[2];
		if (pull > 0.0f) {
			const u8* q = v->pal[(i + v->ncol / 2) % v->ncol];
			r += (q[0] - r) * pull; g += (q[1] - g) * pull; b += (q[2] - b) * pull;
		}
		if (ang != 0.0f) {   // turn the hue: rotate the colour about the grey axis (YIQ's I and Q)
			float y = 0.299f * r + 0.587f * g + 0.114f * b;
			float ci = 0.596f * r - 0.274f * g - 0.322f * b, cq = 0.211f * r - 0.523f * g + 0.312f * b;
			float i2 = ci * c - cq * s, q2 = ci * s + cq * c;
			r = y + 0.956f * i2 + 0.621f * q2;
			g = y - 0.272f * i2 - 0.647f * q2;
			b = y - 1.106f * i2 + 1.703f * q2;
		}
		if (neg > 0.0f) { r += (255 - 2 * r) * neg; g += (255 - 2 * g) * neg; b += (255 - 2 * b) * neg; }
		int R = r < 0 ? 0 : r > 255 ? 255 : (int)r, G = g < 0 ? 0 : g > 255 ? 255 : (int)g, B = b < 0 ? 0 : b > 255 ? 255 : (int)b;
		if (v->grade) {   // a clip in a dream: the dream's colours too
			u32 rgb = grade_rgb(v->grade, (u32)R << 16 | (u32)G << 8 | (u32)B);
			R = rgb >> 16; G = (rgb >> 8) & 255; B = rgb & 255;
		}
		out[i] = (u16)(((R >> 3) << 11) | ((G >> 2) << 5) | (B >> 3));
	}
}

void video_update(Video* v, float dt)
{
	if (!v->file || v->ended) return;
	v->t += dt;
	int want = (int)(v->t * v->fps);
	if (want >= v->frames) {
		if (!v->loop) { v->ended = true; want = v->frames - 1; }
		else {   // back to the start: decode from the first frame again
			v->t = fmodf(v->t, (float)v->frames / v->fps);
			want = (int)(v->t * v->fps);
			v->pos = v->data;
			v->frame = 0;
			memset(v->idx, 0, v->w * v->h);
			v->wrapped = true;   // the caller starts the sound again with it (audio_clip plays it once)
		}
	}
	while (v->frame <= want && v->frame < v->frames) {
		if (!decode(v)) { v->ended = !v->loop; break; }
		v->frame++;
	}
	// Written every frame: the colour effects move between the clip's own frames.
	u16 pal[16];
	palette_now(v, pal);
	u16* tex = v->tex.data;
	for (int y = 0; y < v->h; y++)
		for (int x = 0; x < v->w; x++)
			tex[tiled(x, y, v->tex.width)] = pal[v->idx[y * v->w + x]];
	GSPGPU_FlushDataCache(v->tex.data, v->tex.width * v->tex.height * 2);
	v->shown = v->frame;
}

void video_close(Video* v)
{
	free(v->file);
	free(v->idx);
	if (v->has_tex) C3D_TexDelete(&v->tex);
	memset(v, 0, sizeof(*v));
}

bool video_exists(const char* name)
{
	char path[64];
	snprintf(path, sizeof(path), "romfs:/video/%.23s.ijv", name);
	FILE* f = fopen(path, "rb");
	if (f) fclose(f);
	return f != NULL;
}

int video_list(char names[][VIDEO_NAME_LEN], int max)
{
	int n = 0;
	DIR* dir = opendir("romfs:/video");
	if (!dir) return 0;
	struct dirent* e;
	while ((e = readdir(dir)) && n < max) {
		size_t len = strlen(e->d_name);
		if (len > 4 && len - 4 < VIDEO_NAME_LEN && !strcmp(e->d_name + len - 4, ".ijv")) {
			memcpy(names[n], e->d_name, len - 4);
			names[n][len - 4] = '\0';
			n++;
		}
	}
	closedir(dir);
	// Sorted, so lists and picks don't depend on the order the card gives them in.
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) {
			char tmp[VIDEO_NAME_LEN];
			memcpy(tmp, names[j], VIDEO_NAME_LEN); memcpy(names[j], names[j - 1], VIDEO_NAME_LEN); memcpy(names[j - 1], tmp, VIDEO_NAME_LEN);
		}
	return n;
}

bool video_size(const char* name, int* w, int* h)
{
	char path[64];
	snprintf(path, sizeof(path), "romfs:/video/%.23s.ijv", name);
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	u8 hd[16];
	bool ok = fread(hd, 16, 1, f) == 1 && !memcmp(hd, "IJV1", 4);
	fclose(f);
	if (!ok) return false;
	*w = hd[4] | hd[5] << 8;
	*h = hd[6] | hd[7] << 8;
	return *w > 0 && *h > 0;
}

// One name from a comma list (game.txt's menu_videos, link_videos, wake_videos), at random; "any" = any clip.
const char* video_pick(const char* list)
{
	static char names[32][VIDEO_NAME_LEN];
	static char pick[VIDEO_NAME_LEN];
	if (!list || !*list || !strcmp(list, "none")) return NULL;
	if (!strcmp(list, "any")) {
		int n = video_list(names, 32);
		if (!n) return NULL;
		snprintf(pick, sizeof(pick), "%s", names[rand() % n]);
		return pick;
	}
	int n = 0;
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", list);
	for (char* w = strtok(buf, ", "); w && n < 32; w = strtok(NULL, ", "))
		if (strlen(w) < VIDEO_NAME_LEN && video_exists(w)) snprintf(names[n++], VIDEO_NAME_LEN, "%s", w);
	if (!n) return NULL;
	snprintf(pick, sizeof(pick), "%s", names[rand() % n]);
	return pick;
}

// The clip over the whole top screen (filling it, cut at the sides or the top if its shape differs), faded by alpha,
// on both eyes; after render_world (between dreams) or on screen targets the caller has cleared (the menu).
void video_draw_top(const Video* v, float alpha)
{
	if (!v->file || alpha <= 0.01f) return;
	float s = fmaxf((float)TOP_W / v->w, (float)TOP_H / v->h);
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha > 1.0f ? 1.0f : alpha);
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	for (int eye = 0; eye < (osGet3DSliderState() > 0.0f ? 2 : 1); eye++) {
		C2D_SceneBegin(render_top_target(eye));
		C2D_DrawImageAt(v->img, (TOP_W - v->w * s) / 2, (TOP_H - v->h * s) / 2, 0.5f, &tint, s, s);
		C2D_Flush();
	}
}
