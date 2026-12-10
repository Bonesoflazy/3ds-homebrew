// Colour grades: a dream's contrast, saturation, hue and invert as one affine colour matrix (the user's request,
// 2026-12-09: "put certain effects at certain degrees set in a map (contrast, saturating etc...)"). The game grades
// what it draws with (the picture atlas, sliding pictures, clips on things, the sky and light colours) once per dream,
// on the CPU, so the GPU draws as before and nothing costs a thing per frame. The Dream Maker's 3DS view
// (dream_view.js gradeOf) builds the same matrix; keep the two in step.
#include "game.h"
#include <math.h>
#include <string.h>

static void mul(float out[3][4], float a[3][4], float b[3][4])   // out = a after b (affine)
{
	float r[3][4];
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
		r[i][3] = a[i][0] * b[0][3] + a[i][1] * b[1][3] + a[i][2] * b[2][3] + a[i][3];
	}
	memcpy(out, r, sizeof(r));
}

void grade_make(Grade* g, float contrast, float saturation, float hue_deg, float invert)
{
	static const float L[3] = { 0.299f, 0.587f, 0.114f };   // the luma weights video.c's hue turn uses
	float m[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }, s[3][4];
	if (hue_deg != 0.0f) {   // turn about the grey axis in YIQ (as video.c turns a clip's hues)
		float a = hue_deg * (float)M_PI / 180.0f, c = cosf(a), sn = sinf(a);
		static const float T[3][3] = { { 0.299f, 0.587f, 0.114f }, { 0.596f, -0.274f, -0.322f }, { 0.211f, -0.523f, 0.312f } };
		static const float Ti[3][3] = { { 1, 0.956f, 0.621f }, { 1, -0.272f, -0.647f }, { 1, -1.106f, 1.703f } };
		float R[3][3] = { { 1, 0, 0 }, { 0, c, -sn }, { 0, sn, c } }, RT[3][3];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) RT[i][j] = R[i][0] * T[0][j] + R[i][1] * T[1][j] + R[i][2] * T[2][j];
		for (int i = 0; i < 3; i++) {
			for (int j = 0; j < 3; j++) s[i][j] = Ti[i][0] * RT[0][j] + Ti[i][1] * RT[1][j] + Ti[i][2] * RT[2][j];
			s[i][3] = 0;
		}
		mul(m, s, m);
	}
	if (saturation != 1.0f) {   // toward or away from each colour's grey
		for (int i = 0; i < 3; i++) {
			for (int j = 0; j < 3; j++) s[i][j] = (1 - saturation) * L[j] + (i == j ? saturation : 0);
			s[i][3] = 0;
		}
		mul(m, s, m);
	}
	if (contrast != 1.0f) {   // away from or toward middle grey
		memset(s, 0, sizeof(s));
		for (int i = 0; i < 3; i++) { s[i][i] = contrast; s[i][3] = 0.5f * (1 - contrast); }
		mul(m, s, m);
	}
	if (invert != 0.0f) {   // toward the negative
		memset(s, 0, sizeof(s));
		for (int i = 0; i < 3; i++) { s[i][i] = 1 - 2 * invert; s[i][3] = invert; }
		mul(m, s, m);
	}
	memcpy(g->m, m, sizeof(m));
	g->on = hue_deg != 0.0f || saturation != 1.0f || contrast != 1.0f || invert != 0.0f;
}

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

u32 grade_rgb(const Grade* g, u32 rgb)
{
	if (!g || !g->on) return rgb;
	float c[3] = { ((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f };
	u32 out = 0;
	for (int i = 0; i < 3; i++) {
		float v = g->m[i][0] * c[0] + g->m[i][1] * c[1] + g->m[i][2] * c[2] + g->m[i][3];
		out = (out << 8) | (u32)clamp255((int)(v * 255.0f + 0.5f));
	}
	return out;
}

// In whole numbers (8 fractional bits): a 1024 x 1024 atlas is a million texels, done while the loading picture shows.
void grade_texels(const Grade* g, const u32* src, u32* dst, int n)
{
	int k[3][4];
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) k[i][j] = (int)lroundf(g->m[i][j] * 256.0f);
		k[i][3] = (int)lroundf(g->m[i][3] * 255.0f * 256.0f) + 128;
	}
	for (int i = 0; i < n; i++) {
		u32 t = src[i];
		if (!(t & 0xFF)) { dst[i] = t; continue; }   // see-through: never shown
		int r = t >> 24, gg = (t >> 16) & 255, b = (t >> 8) & 255;
		int R = clamp255((k[0][0] * r + k[0][1] * gg + k[0][2] * b + k[0][3]) >> 8);
		int G = clamp255((k[1][0] * r + k[1][1] * gg + k[1][2] * b + k[1][3]) >> 8);
		int B = clamp255((k[2][0] * r + k[2][1] * gg + k[2][2] * b + k[2][3]) >> 8);
		dst[i] = (u32)R << 24 | (u32)G << 16 | (u32)B << 8 | (t & 0xFF);
	}
}
