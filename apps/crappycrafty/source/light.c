// Light, 0-15 in two channels: sky light (15 under open sky, passing straight down without loss through clear
// blocks) and block light (from torches, lava...). Each step to a neighbour loses 1, plus the neighbour's opacity.
//
// light_chunk (worker): lights a whole chunk exactly. Light travels at most 14 blocks, so everything that can
// reach the chunk lies within 15 blocks of it: the worker copies that area (the chunk + 15 blocks of each
// neighbour, 46 x 46 columns) from the 9 chunks, floods both channels there and keeps the middle.
//
// light_block_changed (main thread): after one block changed, takes away the light that depended on it (a
// "removal" flood that stops at brighter cells, which become refill sources) and floods back in from those
// sources and from the block itself (a torch placed, sky through a hole).
#include <string.h>
#include "game.h"

#define M     15                    // margin
#define RW    (16 + 2 * M)          // region width (46)
#define RIDX(x, y, z) ((((x) * RW) + (z)) * CHUNK_H + (y))
#define RVOL  (RW * RW * CHUNK_H)

static u8  r_block[RVOL], r_sky[RVOL], r_blk[RVOL];   // worker only
static u32 r_queue[RVOL];

static inline u8 opacity(u8 id) { return blocks[id].opacity; }

static void flood(u8* lv, int qn)
{
	static const int d[6][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
	int head = 0;
	while (head < qn) {
		u32 q = r_queue[head++];
		int y = q & 127, z = (q >> 7) % RW, x = (q >> 7) / RW;
		int L = lv[q];
		if (L <= 1) continue;
		for (int k = 0; k < 6; k++) {
			int nx = x + d[k][0], ny = y + d[k][1], nz = z + d[k][2];
			if (nx < 0 || nx >= RW || nz < 0 || nz >= RW || ny < 0 || ny >= CHUNK_H) continue;
			u32 n = RIDX(nx, ny, nz);
			int op = opacity(r_block[n]);
			if (op >= 15) continue;
			int nl = L - 1 - op;
			if (nl > lv[n]) { lv[n] = (u8)nl; if (qn < RVOL) r_queue[qn++] = n; }
		}
	}
}

void light_chunk(Chunk* c)
{
	// Copy the blocks of the area.
	for (int dx = -1; dx <= 1; dx++)
		for (int dz = -1; dz <= 1; dz++) {
			Chunk* n = world_chunk(c->cx + dx, c->cz + dz);
			for (int lx = 0; lx < 16; lx++) {
				int rx = (dx + 1) * 16 + lx - (16 - M);
				if (rx < 0 || rx >= RW) continue;
				for (int lz = 0; lz < 16; lz++) {
					int rz = (dz + 1) * 16 + lz - (16 - M);
					if (rz < 0 || rz >= RW) continue;
					u8* dst = &r_block[RIDX(rx, 0, rz)];
					if (n) memcpy(dst, &n->blocks[BIDX(lx, 0, lz)], CHUNK_H);
					else memset(dst, 0, CHUNK_H);
				}
			}
		}

	// Sky: straight down each column, losing only through blocks with opacity. Note where it stops being full.
	static u8 top[RW][RW];                    // the lowest y that still has full sky light
	for (int x = 0; x < RW; x++)
		for (int z = 0; z < RW; z++) {
			u8* b = &r_block[RIDX(x, 0, z)];
			u8* s = &r_sky[RIDX(x, 0, z)];
			int L = 15, t = CHUNK_H;
			for (int y = CHUNK_H - 1; y >= 0; y--) {
				int op = opacity(b[y]);
				if (op) L = op >= 15 ? 0 : (L - op > 0 ? L - op : 0);
				if (L == 15) t = y;
				s[y] = (u8)L;
			}
			top[x][z] = (u8)(t > 255 ? 255 : t);
		}
	// Seeds: lit cells next to a column whose full light stops higher up (sky can spread sideways under it).
	int qn = 0;
	for (int x = 0; x < RW; x++)
		for (int z = 0; z < RW; z++) {
			int hi = 0;
			if (x > 0 && top[x - 1][z] > hi) hi = top[x - 1][z];
			if (x < RW - 1 && top[x + 1][z] > hi) hi = top[x + 1][z];
			if (z > 0 && top[x][z - 1] > hi) hi = top[x][z - 1];
			if (z < RW - 1 && top[x][z + 1] > hi) hi = top[x][z + 1];
			int from = 0;
			for (int y = from; y < hi && y < CHUNK_H; y++) {
				u32 i = RIDX(x, y, z);
				if (r_sky[i] > 1) r_queue[qn++] = i;
			}
		}
	flood(r_sky, qn);

	// Block light: every glowing block is a source.
	memset(r_blk, 0, sizeof(r_blk));
	qn = 0;
	for (u32 i = 0; i < RVOL; i++) {
		u8 e = blocks[r_block[i]].light;
		if (e) { r_blk[i] = e; r_queue[qn++] = i; }
	}
	flood(r_blk, qn);

	// Keep the middle.
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			const u8* s = &r_sky[RIDX(x + M, 0, z + M)];
			const u8* b = &r_blk[RIDX(x + M, 0, z + M)];
			u8* out = &c->light[BIDX(x, 0, z)];
			for (int y = 0; y < CHUNK_H; y++) out[y] = (u8)(s[y] << 4 | b[y]);
		}
}

// ---- after an edit (main thread) ----------------------------------------------------------------------
typedef struct { int x, z; s16 y; u8 l; } Cell;
#define QMAX 40000
static Cell q_rem[QMAX], q_add[QMAX];

static inline u8* light_ptr(int x, int y, int z)
{
	if (y < 0 || y >= CHUNK_H) return NULL;
	Chunk* c = world_chunk_lit(x >> 4, z >> 4);
	return c ? &c->light[BIDX(x & 15, y, z & 15)] : NULL;
}
static inline int get_l(u8* p, bool sky) { return sky ? *p >> 4 : *p & 15; }
static inline void set_l(u8* p, bool sky, int v) { *p = sky ? (u8)((*p & 15) | (v << 4)) : (u8)((*p & 0xF0) | v); }

static int bx0[3], bx1[3];
static inline void grow(int x, int y, int z)
{
	if (x < bx0[0]) bx0[0] = x;
	if (y < bx0[1]) bx0[1] = y;
	if (z < bx0[2]) bx0[2] = z;
	if (x > bx1[0]) bx1[0] = x;
	if (y > bx1[1]) bx1[1] = y;
	if (z > bx1[2]) bx1[2] = z;
}

static void relight(int x, int y, int z, bool sky)
{
	static const int d[6][3] = { {0,-1,0}, {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1} };   // down first
	u8* p = light_ptr(x, y, z);
	if (!p) return;
	int nrem = 0, nadd = 0;
	int old = get_l(p, sky);
	set_l(p, sky, 0);
	grow(x, y, z);
	if (old > 0) q_rem[nrem++] = (Cell){ x, z, y, (u8)old };

	// Removal: neighbours lit by what was here lose their light; brighter ones will refill.
	for (int h = 0; h < nrem; h++) {
		Cell c = q_rem[h];
		for (int k = 0; k < 6; k++) {
			int nx = c.x + d[k][0], ny = c.y + d[k][1], nz = c.z + d[k][2];
			u8* np = light_ptr(nx, ny, nz);
			if (!np) continue;
			int nl = get_l(np, sky);
			if (!nl) continue;
			bool fed = nl < c.l || (sky && k == 0 && c.l == 15 && nl == 15);   // full sky light runs straight down
			if (fed) {
				set_l(np, sky, 0);
				grow(nx, ny, nz);
				if (nrem < QMAX) q_rem[nrem++] = (Cell){ nx, nz, (s16)ny, (u8)nl };
			} else if (nadd < QMAX) q_add[nadd++] = (Cell){ nx, nz, (s16)ny, 0 };
		}
	}

	// Refill sources: the block's own glow, sky from above, and every neighbour of the block.
	u8 id = world_block(x, y, z);
	if (!sky && blocks[id].light) { set_l(p, sky, blocks[id].light); q_add[nadd++] = (Cell){ x, z, (s16)y, 0 }; }
	if (sky && y == CHUNK_H - 1 && blocks[id].opacity == 0) { set_l(p, sky, 15); q_add[nadd++] = (Cell){ x, z, (s16)y, 0 }; }
	for (int k = 0; k < 6 && nadd < QMAX; k++) q_add[nadd++] = (Cell){ x + d[k][0], z + d[k][2], (s16)(y + d[k][1]), 0 };

	for (int h = 0; h < nadd; h++) {
		Cell c = q_add[h];
		u8* cp = light_ptr(c.x, c.y, c.z);
		if (!cp) continue;
		int L = get_l(cp, sky);
		if (L <= 1 && !(sky && L == 15)) continue;
		for (int k = 0; k < 6; k++) {
			int nx = c.x + d[k][0], ny = c.y + d[k][1], nz = c.z + d[k][2];
			u8* np = light_ptr(nx, ny, nz);
			if (!np) continue;
			int op = blocks[world_block(nx, ny, nz)].opacity;
			if (op >= 15) continue;
			int nl = (sky && k == 0 && L == 15 && op == 0) ? 15 : L - 1 - op;
			if (nl > get_l(np, sky)) {
				set_l(np, sky, nl);
				grow(nx, ny, nz);
				if (nadd < QMAX) q_add[nadd++] = (Cell){ nx, nz, (s16)ny, 0 };
			}
		}
	}
}

void light_block_changed(int x, int y, int z, int b0[3], int b1[3])
{
	bx0[0] = bx0[1] = bx0[2] = 1 << 30;
	bx1[0] = bx1[1] = bx1[2] = -(1 << 30);
	relight(x, y, z, true);
	relight(x, y, z, false);
	for (int i = 0; i < 3; i++) { b0[i] = bx0[i]; b1[i] = bx1[i]; }
}
