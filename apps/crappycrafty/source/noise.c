// Seeded gradient (Perlin) noise. Each Noise has its own shuffled table and offset, so several made from one
// world seed give unrelated patterns.
#include <math.h>
#include "game.h"

static u32 xs(u32* s) { u32 x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }

void noise_init(Noise* n, u32 seed)
{
	u32 s = seed * 2654435761u + 0x9E3779B9u;
	if (!s) s = 1;
	for (int i = 0; i < 256; i++) n->perm[i] = (u8)i;
	for (int i = 255; i > 0; i--) {
		int j = xs(&s) % (i + 1);
		u8 t = n->perm[i]; n->perm[i] = n->perm[j]; n->perm[j] = t;
	}
	for (int i = 0; i < 256; i++) n->perm[256 + i] = n->perm[i];
	n->ox = (xs(&s) % 100000) / 7.0f;
	n->oy = (xs(&s) % 100000) / 7.0f;
	n->oz = (xs(&s) % 100000) / 7.0f;
}

static inline float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
static inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

static inline float grad2(int h, float x, float y)
{
	switch (h & 7) {
	case 0: return x + y;   case 1: return x - y;   case 2: return -x + y;  case 3: return -x - y;
	case 4: return x;       case 5: return -x;      case 6: return y;       default: return -y;
	}
}

float noise2(const Noise* n, float x, float y)
{
	x += n->ox; y += n->oy;
	float fx = floorf(x), fy = floorf(y);
	int X = (int)fx & 255, Y = (int)fy & 255;
	x -= fx; y -= fy;
	float u = fade(x), v = fade(y);
	const u8* p = n->perm;
	int a = p[X] + Y, b = p[X + 1] + Y;
	float r = lerp(lerp(grad2(p[a], x, y), grad2(p[b], x - 1, y), u),
	               lerp(grad2(p[a + 1], x, y - 1), grad2(p[b + 1], x - 1, y - 1), u), v);
	return r * 0.7f;
}

static inline float grad3(int h, float x, float y, float z)
{
	h &= 15;
	float u = h < 8 ? x : y;
	float v = h < 4 ? y : (h == 12 || h == 14) ? x : z;
	return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}

float noise3(const Noise* n, float x, float y, float z)
{
	x += n->ox; y += n->oy; z += n->oz;
	float fx = floorf(x), fy = floorf(y), fz = floorf(z);
	int X = (int)fx & 255, Y = (int)fy & 255, Z = (int)fz & 255;
	x -= fx; y -= fy; z -= fz;
	float u = fade(x), v = fade(y), w = fade(z);
	const u8* p = n->perm;
	int A = p[X] + Y, AA = p[A] + Z, AB = p[A + 1] + Z;
	int B = p[X + 1] + Y, BA = p[B] + Z, BB = p[B + 1] + Z;
	return lerp(lerp(lerp(grad3(p[AA], x, y, z), grad3(p[BA], x - 1, y, z), u),
	                 lerp(grad3(p[AB], x, y - 1, z), grad3(p[BB], x - 1, y - 1, z), u), v),
	            lerp(lerp(grad3(p[AA + 1], x, y, z - 1), grad3(p[BA + 1], x - 1, y, z - 1), u),
	                 lerp(grad3(p[AB + 1], x, y - 1, z - 1), grad3(p[BB + 1], x - 1, y - 1, z - 1), u), v), w);
}

float fbm2(const Noise* n, float x, float y, int octaves)
{
	float sum = 0.0f, amp = 1.0f, norm = 0.0f;
	for (int i = 0; i < octaves; i++) {
		sum += noise2(n, x, y) * amp;
		norm += amp;
		amp *= 0.5f;
		x *= 2.03f; y *= 2.03f;
	}
	return sum / norm;
}
