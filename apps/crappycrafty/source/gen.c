// Terrain generation. Everything is a pure function of the world seed and the position, so a chunk that was
// never changed doesn't need saving: it comes out the same every time.
//
// Height: a broad "continent" noise (land and sea), local hills scaled by a roughness noise, and sharp ridges
// in rough areas. Biomes from temperature and humidity noise: plains, forest, desert, tundra, ashwood (a pale
// grove). Caves: two 3D noises sampled on a 4-block grid and blended; a tunnel is where both are near zero, a
// cavern where a third is high (deep down only); lava fills carved space at y 10 and below. Ores are small
// random walks through stone. Trees can reach over chunk borders: each chunk also looks at the trees its
// neighbours would plant and copies the parts that fall inside it.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

static u32 s_seed;
static Noise nCont, nHill, nRough, nRidge, nRidgeMask, nTemp, nHum, nBeach, nCaveA, nCaveB, nCavern, nOpen, nPatch;

void gen_init(u32 seed)
{
	s_seed = seed;
	Noise* all[] = { &nCont, &nHill, &nRough, &nRidge, &nRidgeMask, &nTemp, &nHum, &nBeach, &nCaveA, &nCaveB,
	                 &nCavern, &nOpen, &nPatch };
	for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); i++) noise_init(all[i], seed + i * 7919u);
}

static inline float smooth(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

static u32 hash3(int a, int b, u32 salt)
{
	u32 h = s_seed ^ (salt * 0x27d4eb2du);
	h ^= (u32)a * 0x85ebca6bu; h = (h << 13) | (h >> 19);
	h ^= (u32)b * 0xc2b2ae35u; h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
	return h ? h : 1;
}
static inline u32 rnd(u32* s) { u32 x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
static inline float rndf(u32* s) { return (rnd(s) & 0xFFFFFF) / 16777216.0f; }

static int biome_at(int x, int z)
{
	float t = fbm2(&nTemp, x / 700.0f, z / 700.0f, 3);
	float h = fbm2(&nHum, x / 550.0f, z / 550.0f, 3);
	if (t < -0.22f) return BIOME_TUNDRA;
	if (t > 0.22f && h < 0.0f) return BIOME_DESERT;
	if (h > 0.28f && t < 0.1f) return BIOME_ASHWOOD;
	if (h > 0.05f) return BIOME_FOREST;
	return BIOME_PLAINS;
}

static float height_at(int x, int z)
{
	float c = fbm2(&nCont, x / 512.0f, z / 512.0f, 4);
	float h = 67.0f + c * 30.0f;
	float rough = smooth(-0.15f, 0.35f, fbm2(&nRough, x / 256.0f, z / 256.0f, 2));
	h += fbm2(&nHill, x / 90.0f, z / 90.0f, 4) * (3.0f + 20.0f * rough);
	float r = 1.0f - fabsf(noise2(&nRidge, x / 170.0f, z / 170.0f));
	h += r * r * r * 34.0f * smooth(0.1f, 0.4f, fbm2(&nRidgeMask, x / 300.0f, z / 300.0f, 2)) * (0.4f + 0.6f * rough);
	return clampf(h, 6.0f, 122.0f);
}

int gen_surface_height(int x, int z) { return (int)height_at(x, z); }
int gen_biome(int x, int z) { return biome_at(x, z); }
u32 gen_hash(int a, int b, u32 salt) { return hash3(a, b, salt); }

// What the top of a column is made of, for the trees (which grow only on turf).
static bool tree_ground(int x, int z, int* h, int* biome)
{
	*h = (int)height_at(x, z);
	*biome = biome_at(x, z);
	if (*h <= SEA_LEVEL + 1 || *biome == BIOME_DESERT) return false;
	return true;
}

// ---- trees -----------------------------------------------------------------------------------------
typedef struct { Chunk* c; int ox, oz; } Target;   // ox, oz: the chunk's world corner

static void put(Target* t, int x, int y, int z, u8 id, bool force)
{
	x -= t->ox; z -= t->oz;
	if (x < 0 || x >= 16 || z < 0 || z >= 16 || y < 1 || y >= CHUNK_H) return;
	u8* b = &t->c->blocks[BIDX(x, y, z)];
	const BlockDef* d = &blocks[*b];
	if (force ? (d->solid && *b != B_LEAVES && *b != B_PINE_NEEDLES && *b != B_ASH_LEAVES) : (*b != 0 && !d->replaceable)) return;
	*b = id;
}

// A broad tree: a straight log and a lumpy round crown, a little lopsided.
static void tree_broad(Target* t, int x, int y, int z, u32 r)
{
	int hgt = 4 + rnd(&r) % 3;
	int top = y + hgt;
	float lean_x = (rndf(&r) - 0.5f) * 0.8f, lean_z = (rndf(&r) - 0.5f) * 0.8f;
	for (int dy = -2; dy <= 1; dy++) {
		float rad = dy == 1 ? 1.3f : dy == -2 ? 2.2f : 2.6f;
		for (int dx = -3; dx <= 3; dx++)
			for (int dz = -3; dz <= 3; dz++) {
				float fx = dx - lean_x * (dy + 2) * 0.4f, fz = dz - lean_z * (dy + 2) * 0.4f;
				float d = sqrtf(fx * fx + fz * fz);
				u32 hh = hash3(x + dx * 31 + dy * 7, z + dz * 17, 11);
				if (d < rad - 0.4f || (d < rad + 0.3f && (hh & 3))) put(t, x + dx, top + dy, z + dz, B_LEAVES, false);
			}
	}
	for (int i = 0; i < hgt; i++) put(t, x, y + i, z, B_LOG, true);
}

// A pine: a tall log in a stack of shrinking needle rings, a single tip on top.
static void tree_pine(Target* t, int x, int y, int z, u32 r)
{
	int hgt = 6 + rnd(&r) % 4;
	int start = y + 2 + rnd(&r) % 2;
	int top = y + hgt;
	for (int yy = start; yy <= top; yy++) {
		int from_top = top - yy;
		int rad = (from_top % 2 == 0) ? (from_top + 2) / 3 : (from_top + 1) / 3 - 0;
		if (rad > 3) rad = 3;
		for (int dx = -rad; dx <= rad; dx++)
			for (int dz = -rad; dz <= rad; dz++)
				if (abs(dx) + abs(dz) <= rad + (rad > 1 ? 1 : 0)) put(t, x + dx, yy, z + dz, B_PINE_NEEDLES, false);
	}
	put(t, x, top + 1, z, B_PINE_NEEDLES, false);
	for (int i = 0; i < hgt; i++) put(t, x, y + i, z, B_PINE_LOG, true);
}

// An ashwood: a pale, slender log with a tall oval crown.
static void tree_ash(Target* t, int x, int y, int z, u32 r)
{
	int hgt = 6 + rnd(&r) % 3;
	int top = y + hgt;
	for (int dy = -4; dy <= 1; dy++) {
		float k = (dy + 1.5f) / 3.0f;
		float rad = 2.1f * sqrtf(fmaxf(0.0f, 1.0f - k * k)) + 0.3f;
		for (int dx = -2; dx <= 2; dx++)
			for (int dz = -2; dz <= 2; dz++) {
				float d = sqrtf((float)(dx * dx + dz * dz));
				if (d <= rad) put(t, x + dx, top + dy, z + dz, B_ASH_LEAVES, false);
			}
	}
	for (int i = 0; i < hgt; i++) put(t, x, y + i, z, B_ASH_LOG, true);
}

static void plant_trees(Chunk* c)
{
	Target t = { c, c->cx * 16, c->cz * 16 };
	for (int ncx = c->cx - 1; ncx <= c->cx + 1; ncx++)
		for (int ncz = c->cz - 1; ncz <= c->cz + 1; ncz++) {
			u32 r = hash3(ncx, ncz, 101);
			int b = biome_at(ncx * 16 + 8, ncz * 16 + 8);
			int count = b == BIOME_FOREST ? 5 + rnd(&r) % 4 : b == BIOME_ASHWOOD ? 4 + rnd(&r) % 3 :
			            b == BIOME_TUNDRA ? rnd(&r) % 3 : b == BIOME_PLAINS ? (rnd(&r) % 5 == 0) : 0;
			for (int i = 0; i < count; i++) {
				int x = ncx * 16 + rnd(&r) % 16, z = ncz * 16 + rnd(&r) % 16;
				u32 tr = rnd(&r);
				int h, bio;
				if (!tree_ground(x, z, &h, &bio)) continue;
				if (village_clearing(x, z)) continue;
				// Only the parts in this chunk are written; skip trees that can't reach it.
				if (x < t.ox - 4 || x > t.ox + 19 || z < t.oz - 4 || z > t.oz + 19) continue;
				if (bio == BIOME_TUNDRA) tree_pine(&t, x, h + 1, z, tr);
				else if (bio == BIOME_ASHWOOD) { if (tr % 4) tree_ash(&t, x, h + 1, z, tr); else tree_broad(&t, x, h + 1, z, tr); }
				else if (bio == BIOME_FOREST && tr % 5 == 0) tree_pine(&t, x, h + 1, z, tr);
				else tree_broad(&t, x, h + 1, z, tr);
			}
		}
}

// ---- ores ------------------------------------------------------------------------------------------
static void vein(Chunk* c, u32* r, u8 id, int count, int size, int ymin, int ymax, u8 replace)
{
	for (int i = 0; i < count; i++) {
		int x = rnd(r) % 16, z = rnd(r) % 16, y = ymin + rnd(r) % (ymax - ymin + 1);
		int n = size / 2 + rnd(r) % (size / 2 + 1);
		for (int k = 0; k < n; k++) {
			if (x >= 0 && x < 16 && z >= 0 && z < 16 && y > 0 && y < CHUNK_H) {
				u8* b = &c->blocks[BIDX(x, y, z)];
				if (*b == replace) *b = id;
			}
			switch (rnd(r) % 6) {
			case 0: x++; break; case 1: x--; break; case 2: z++; break;
			case 3: z--; break; case 4: y++; break; default: y--; break;
			}
		}
	}
}

// ---- the chunk -------------------------------------------------------------------------------------
void gen_chunk(Chunk* c)
{
	const int ox = c->cx * 16, oz = c->cz * 16;
	static int hgt[16][16], bio[16][16];        // worker thread only
	static float caveA[5][5][33], caveB[5][5][33], cavern[5][5][33];
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			hgt[x][z] = (int)height_at(ox + x, oz + z);
			bio[x][z] = biome_at(ox + x, oz + z);
		}
	for (int i = 0; i < 5; i++)
		for (int k = 0; k < 5; k++)
			for (int j = 0; j < 33; j++) {
				float wx = ox + i * 4, wy = j * 4, wz = oz + k * 4;
				caveA[i][k][j] = noise3(&nCaveA, wx / 52.0f, wy / 30.0f, wz / 52.0f);
				caveB[i][k][j] = noise3(&nCaveB, wx / 52.0f, wy / 30.0f, wz / 52.0f);
				cavern[i][k][j] = j <= 12 ? noise3(&nCavern, wx / 70.0f, wy / 36.0f, wz / 70.0f) : -1.0f;
			}

	u32 r = hash3(c->cx, c->cz, 7);
	memset(c->meta, 0, sizeof(c->meta));
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			const int h = hgt[x][z], b = bio[x][z];
			const int wx = ox + x, wz = oz + z;
			u8* col = &c->blocks[BIDX(x, 0, z)];
			bool beach = h >= SEA_LEVEL - 4 && h <= SEA_LEVEL + 1 && noise2(&nBeach, wx / 40.0f, wz / 40.0f) > -0.25f;
			u8 top, under;
			int depth = 3 + (rnd(&r) % 2);
			if (b == BIOME_DESERT) { top = B_SAND; under = B_SAND; depth = 4; }
			else if (h < SEA_LEVEL - 1) {
				float p = noise2(&nPatch, wx / 24.0f, wz / 24.0f);
				top = under = p > 0.3f ? B_CLAY : p < -0.25f ? B_SHINGLE : B_SAND;
				depth = 3;
			} else if (beach) { top = under = B_SAND; }
			else if (b == BIOME_TUNDRA) { top = B_SNOW_TURF; under = B_SOIL; }
			else { top = B_TURF; under = B_SOIL; }
			bool openings = noise2(&nOpen, wx / 64.0f, wz / 64.0f) > 0.28f;
			for (int y = 0; y < CHUNK_H; y++) {
				u8 id;
				if (y > h) id = y <= SEA_LEVEL ? ((y == SEA_LEVEL && b == BIOME_TUNDRA) ? B_ICE : B_WATER) : 0;
				else if (y == h) id = top;
				else if (y > h - depth) id = under;
				else if (b == BIOME_DESERT && y > h - depth - 3) id = B_SANDROCK;
				else id = B_STONE;
				if (y == 0 || (y <= 3 && (int)(rnd(&r) % 4) >= y)) id = B_ANCHOR;
				col[y] = id;
			}
			// Caves: blend the grid samples (x and z in steps of 4, y in steps of 4).
			int ix = x >> 2, iz = z >> 2;
			float fx = (x & 3) / 4.0f, fz = (z & 3) / 4.0f;
			int ymax = h - 1;
			if (!openings) ymax = h - 7;
			if (h < SEA_LEVEL + 2) ymax = h - 9;              // no caves breaking into the sea or lakes
			for (int y = 4; y <= ymax && y < CHUNK_H - 1; y++) {
				int iy = y >> 2;
				float fy = (y & 3) / 4.0f;
				#define TRI(a) ( \
					((a[ix][iz][iy] * (1 - fx) + a[ix + 1][iz][iy] * fx) * (1 - fz) + \
					 (a[ix][iz + 1][iy] * (1 - fx) + a[ix + 1][iz + 1][iy] * fx) * fz) * (1 - fy) + \
					((a[ix][iz][iy + 1] * (1 - fx) + a[ix + 1][iz][iy + 1] * fx) * (1 - fz) + \
					 (a[ix][iz + 1][iy + 1] * (1 - fx) + a[ix + 1][iz + 1][iy + 1] * fx) * fz) * fy)
				float a = TRI(caveA), bb = TRI(caveB);
				bool carve = a * a + bb * bb < 0.0085f;
				if (!carve && y < 48) carve = TRI(cavern) > 0.36f + (48 - y) * 0.002f;
				#undef TRI
				if (carve && col[y] != B_ANCHOR && col[y] != B_WATER) col[y] = y <= 10 ? B_LAVA : 0;
			}
			// A turf top left hanging over a carved space below stays turf; a column carved to the top shows soil.
			if (col[h] == 0 && h > 0 && col[h - 1] == B_SOIL) col[h - 1] = top == B_SNOW_TURF ? B_SNOW_TURF : B_TURF;
		}

	// Ores and pockets (replace stone only).
	vein(c, &r, B_SHINGLE, 6, 30, 5, 100, B_STONE);
	vein(c, &r, B_SOIL, 10, 30, 5, 100, B_STONE);
	vein(c, &r, B_COAL_ORE, 18, 16, 5, 110, B_STONE);
	vein(c, &r, B_IRON_ORE, 16, 9, 5, 62, B_STONE);
	vein(c, &r, B_GOLD_ORE, 2, 8, 5, 30, B_STONE);
	vein(c, &r, B_AZURE_ORE, 1, 7, 5, 15, B_STONE);

	plant_trees(c);

	// Small plants on the ground.
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			int h = hgt[x][z];
			if (h + 1 >= CHUNK_H) continue;
			u8 g = c->blocks[BIDX(x, h, z)];
			u8* above = &c->blocks[BIDX(x, h + 1, z)];
			if (*above != 0) continue;
			u32 v = rnd(&r) % 1000;
			int b = bio[x][z];
			if (g == B_TURF) {
				int grass = b == BIOME_PLAINS ? 130 : b == BIOME_FOREST ? 70 : 50;
				if (v < 12) *above = (v & 1) ? B_EMBERBLOOM : B_DEWCUP;
				else if (v < 12 + grass) *above = B_TALL_GRASS;
				else if (b != BIOME_PLAINS && v > 994) *above = B_CAPMUSHROOM;
			} else if (g == B_SAND && b == BIOME_DESERT) {
				if (v < 5) *above = B_THORNSTALK;
				else if (v < 13) *above = B_DRY_SHRUB;
			} else if (g == B_SNOW_TURF && v < 15) *above = B_DRY_SHRUB;
		}

	village_gen(c);                             // abandoned villages (village.c)
}
