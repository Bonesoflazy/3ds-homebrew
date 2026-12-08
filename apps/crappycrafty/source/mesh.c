// Builds one section's (16 x 16 x 16 blocks) quads, sorted into the three passes. Runs on the worker, or on the
// main thread right after an edit. Reads neighbouring chunks through world_block / world_light (they are lit
// and kept busy while this runs).
//
// Faces are skipped against opaque blocks and between two of the same see-through block (water next to water,
// glass, leaves). Each face is lit by the light in the cell in front of it, darkened by its direction like
// sunlight from above: top 100%, north/south 80%, east/west 60%, bottom 50%. Corners go counter-clockwise seen
// from outside (back faces are culled). Positions are in 1/16 of a block from the section's corner.
#include <string.h>
#include "game.h"

typedef struct { Vertex* v[3]; int n[3]; int cap; } Out;

static const s16 face_corner[6][4][3] = {
	{ {0,0,0}, {16,0,0}, {16,0,16}, {0,0,16} },        // down  (-y)
	{ {0,16,16}, {16,16,16}, {16,16,0}, {0,16,0} },    // up    (+y)
	{ {16,0,0}, {0,0,0}, {0,16,0}, {16,16,0} },        // north (-z)
	{ {0,0,16}, {16,0,16}, {16,16,16}, {0,16,16} },    // south (+z)
	{ {0,0,0}, {0,0,16}, {0,16,16}, {0,16,0} },        // west  (-x)
	{ {16,0,16}, {16,0,0}, {16,16,0}, {16,16,16} },    // east  (+x)
};
static const int face_dir[6][3] = { {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0} };
static const u8 face_shade[6] = { 128, 255, 204, 204, 153, 153 };

typedef struct { s16 u0, v0, u1, v1; } UV;
static UV s_uv[1024];        // per atlas picture, filled on first use
static bool s_uvReady;

static void uv_setup(void)
{
	for (int i = 0; i < 1024; i++) {
		float u0, v0, u1, v1;
		render_texture_uv(i, &u0, &v0, &u1, &v1);
		s_uv[i] = (UV){ (s16)(u0 * 32767), (s16)(v0 * 32767), (s16)(u1 * 32767), (s16)(v1 * 32767) };
	}
	s_uvReady = true;
}

static inline void quad(Out* o, int pass, const s16 c[4][3], int ox, int oy, int oz, const UV* uv, u8 sky, u8 blk, u8 shade, s16 top_cut)
{
	if (o->n[pass] >= o->cap) return;
	Vertex* v = o->v[pass] + 4 * o->n[pass]++;
	// Corner order: bottom left, bottom right, top right, top left as seen from outside (for the side faces).
	const s16 us[4] = { uv->u0, uv->u1, uv->u1, uv->u0 };
	s16 vs[4] = { uv->v1, uv->v1, uv->v0, uv->v0 };
	if (top_cut && c[0][1] != c[2][1]) {                  // a cut side face: show the picture's bottom part, unsquashed
		s16 vt = (s16)(uv->v1 + (int)(uv->v0 - uv->v1) * top_cut / 16);
		for (int i = 0; i < 4; i++) if (c[i][1] == 16) vs[i] = vt;
	}
	for (int i = 0; i < 4; i++) {
		s16 y = c[i][1];
		if (top_cut && y == 16) y = top_cut;
		v[i].pos[0] = (s16)(ox + c[i][0]);
		v[i].pos[1] = (s16)(oy + y);
		v[i].pos[2] = (s16)(oz + c[i][2]);
		v[i].pos[3] = 0;
		v[i].uv[0] = us[i];
		v[i].uv[1] = vs[i];
		v[i].lt[0] = sky; v[i].lt[1] = blk; v[i].lt[2] = shade; v[i].lt[3] = 0;
	}
}

static inline u8 block_at(Chunk* c, int x, int y, int z)
{
	if (y < 0) return B_ANCHOR;
	if (y >= CHUNK_H) return 0;
	if ((unsigned)x < 16 && (unsigned)z < 16) return c->blocks[BIDX(x, y, z)];
	return world_block(c->cx * 16 + x, y, c->cz * 16 + z);
}

static inline u8 meta_at(Chunk* c, int x, int y, int z)
{
	if ((unsigned)x < 16 && (unsigned)z < 16) return c->meta[BIDX(x, y, z)];
	return world_meta(c->cx * 16 + x, y, c->cz * 16 + z);
}

// How high (1/16 block) the liquid `id` at (x, y, z) stands: 16 under more of it, else by its level.
static int liquid_level_at(Chunk* c, int x, int y, int z, u8 id)
{
	if (y + 1 < CHUNK_H && block_at(c, x, y + 1, z) == id) return 16;
	return liquid_height(meta_at(c, x, y, z));
}

static inline u8 light_at(Chunk* c, int x, int y, int z)
{
	if (y < 0) return 0;
	if (y >= CHUNK_H) return 0xF0;
	if ((unsigned)x < 16 && (unsigned)z < 16) return c->light[BIDX(x, y, z)];
	return world_light(c->cx * 16 + x, y, c->cz * 16 + z);
}

// Cave culling: which faces of the section can see which others through open (not opaque) blocks. Floods each
// open region of the 16^3 cells and links every pair of faces it touches. buf: 4096 bytes + 4096 u16 of scratch.
static void section_connections(const Chunk* c, int sy, u8 conn[6], u8* seen, u16* queue)
{
	memset(conn, 0, 6);
	memset(seen, 0, 4096);
	const int y0 = sy * 16;
	// Cell index: x << 8 | z << 4 | y. Opaque cells count as seen.
	int open = 0;
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			const u8* col = &c->blocks[BIDX(x, y0, z)];
			for (int y = 0; y < 16; y++) {
				if (blocks[col[y]].opaque) seen[x << 8 | z << 4 | y] = 1;
				else open++;
			}
		}
	if (open == 0) return;
	if (open == 4096) { memset(conn, 0x3F, 6); return; }
	for (int start = 0; start < 4096; start++) {
		if (seen[start]) continue;
		int head = 0, tail = 0;
		u8 faces = 0;
		seen[start] = 1;
		queue[tail++] = (u16)start;
		while (head < tail) {
			int i = queue[head++];
			int x = i >> 8, z = (i >> 4) & 15, y = i & 15;
			if (y == 0) faces |= 1 << FACE_DOWN;
			if (y == 15) faces |= 1 << FACE_UP;
			if (z == 0) faces |= 1 << FACE_NORTH;
			if (z == 15) faces |= 1 << FACE_SOUTH;
			if (x == 0) faces |= 1 << FACE_WEST;
			if (x == 15) faces |= 1 << FACE_EAST;
			int n;
			if (y > 0  && !seen[n = i - 1])   { seen[n] = 1; queue[tail++] = (u16)n; }
			if (y < 15 && !seen[n = i + 1])   { seen[n] = 1; queue[tail++] = (u16)n; }
			if (z > 0  && !seen[n = i - 16])  { seen[n] = 1; queue[tail++] = (u16)n; }
			if (z < 15 && !seen[n = i + 16])  { seen[n] = 1; queue[tail++] = (u16)n; }
			if (x > 0  && !seen[n = i - 256]) { seen[n] = 1; queue[tail++] = (u16)n; }
			if (x < 15 && !seen[n = i + 256]) { seen[n] = 1; queue[tail++] = (u16)n; }
		}
		for (int f = 0; f < 6; f++) if (faces & (1 << f)) conn[f] |= faces;
	}
}

void mesh_section(Chunk* c, int sy, MeshOut* out, Vertex* scratch, int scratch_quads)
{
	if (!s_uvReady) uv_setup();
	// The vertex scratch is free until meshing starts: borrow it for the flood.
	section_connections(c, sy, out->conn, (u8*)scratch, (u16*)((u8*)scratch + 4096));
	Out o = { { scratch, scratch + 4 * scratch_quads, scratch + 8 * scratch_quads }, { 0, 0, 0 }, scratch_quads };
	const int y0 = sy * 16;
	for (int x = 0; x < 16; x++)
		for (int z = 0; z < 16; z++) {
			const u8* col = &c->blocks[BIDX(x, 0, z)];
			for (int y = y0; y < y0 + 16; y++) {
				u8 id = col[y];
				if (!id) continue;
				const BlockDef* b = &blocks[id];
				const int ox = x * 16, oy = (y - y0) * 16, oz = z * 16;
				if (b->shape == SHAPE_CUBE || b->shape == SHAPE_LIQUID || b->shape == SHAPE_LOW) {
					s16 cut = b->shape == SHAPE_LOW ? (s16)(b->height ? b->height : 8) : 0;
					bool liquid = b->shape == SHAPE_LIQUID;
					if (liquid) {                                             // a liquid's surface sits low; flowing lower
						int h = liquid_level_at(c, x, y, z, id);
						cut = h >= 16 ? 0 : (s16)h;
					}
					for (int f = 0; f < 6; f++) {
						int nx = x + face_dir[f][0], ny = y + face_dir[f][1], nz = z + face_dir[f][2];
						u8 n = block_at(c, nx, ny, nz);
						const BlockDef* nb = &blocks[n];
						if (nb->opaque && !(cut && f == FACE_UP && !liquid)) continue;   // a low block's top shows anyway
						u8 l = light_at(c, nx, ny, nz);
						if (nb->opaque) l = light_at(c, x, y, z);
						if (liquid && n == id && f >= FACE_NORTH) {
							// Beside a lower part of the same liquid: the step between the two surfaces.
							int h = cut ? cut : 16, nh = liquid_level_at(c, nx, ny, nz, id);
							if (nh >= h) continue;
							s16 cc[4][3];
							for (int k = 0; k < 4; k++) {
								cc[k][0] = face_corner[f][k][0];
								cc[k][1] = (s16)(face_corner[f][k][1] ? h : nh);
								cc[k][2] = face_corner[f][k][2];
							}
							quad(&o, b->pass, (const s16(*)[3])cc, ox, oy, oz, &s_uv[b->tex[f] & 1023], l >> 4, l & 15, face_shade[f], 0);
							continue;
						}
						if (n == id && b->pass != PASS_SOLID) continue;          // water by water, glass by glass, leaves
						if (liquid && nb->shape == SHAPE_LIQUID && f != FACE_UP) continue;
						if (f == FACE_UP && cut) l = light_at(c, x, y, z) > l ? light_at(c, x, y, z) : l;
						int tx = (b->front_tex >= 0 && f == (c->meta[BIDX(x, y, z)] & 7)) ? b->front_tex : b->tex[f];   // kiln, crate fronts
						quad(&o, b->pass, face_corner[f], ox, oy, oz, &s_uv[tx & 1023], l >> 4, l & 15, face_shade[f], cut);
					}
				} else if (b->shape == SHAPE_CROSS) {
					static const s16 a[4][3] = { {1,0,1}, {15,0,15}, {15,16,15}, {1,16,1} };
					static const s16 ab[4][3] = { {15,0,15}, {1,0,1}, {1,16,1}, {15,16,15} };
					static const s16 bq[4][3] = { {15,0,1}, {1,0,15}, {1,16,15}, {15,16,1} };
					static const s16 bb[4][3] = { {1,0,15}, {15,0,1}, {15,16,1}, {1,16,15} };
					u8 l = light_at(c, x, y, z);
					const UV* uv = &s_uv[b->tex[0] & 1023];
					u8 m = c->meta[BIDX(x, y, z)];
					if (id == B_TORCH && m >= FACE_NORTH && m <= FACE_EAST) {
						// A wall torch: its foot against the wall it hangs on (meta: that wall's direction), leaning out.
						const s16 (*sets[4])[3] = { a, ab, bq, bb };
						int dx = face_dir[m][0], dz = face_dir[m][2];
						for (int s = 0; s < 4; s++) {
							s16 cc[4][3];
							for (int k = 0; k < 4; k++) {
								bool top = sets[s][k][1] == 16;
								int push = top ? 2 : 7;                       // toward the wall: the foot more than the flame
								cc[k][0] = (s16)(sets[s][k][0] + dx * push);
								cc[k][1] = (s16)(sets[s][k][1] + 3);
								cc[k][2] = (s16)(sets[s][k][2] + dz * push);
							}
							quad(&o, b->pass, (const s16(*)[3])cc, ox, oy, oz, uv, l >> 4, l & 15, 230, 0);
						}
					} else {
						quad(&o, b->pass, a, ox, oy, oz, uv, l >> 4, l & 15, 230, 0);
						quad(&o, b->pass, ab, ox, oy, oz, uv, l >> 4, l & 15, 230, 0);
						quad(&o, b->pass, bq, ox, oy, oz, uv, l >> 4, l & 15, 230, 0);
						quad(&o, b->pass, bb, ox, oy, oz, uv, l >> 4, l & 15, 230, 0);
					}
				}
			}
		}
	for (int p = 0; p < 3; p++) { out->v[p] = o.v[p]; out->quads[p] = o.n[p]; }
}
