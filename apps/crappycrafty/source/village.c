// Abandoned villages. Nobody lives in them: roofs have fallen in, walls have gaps, moss has crept over the
// stonework, the fields have gone to shrubs, and the crates still hold whatever was left behind (romfs/loot.txt).
// In about one village in five a single torch is still burning somewhere. Nobody is there.
//
// The world is cut into cells of VCELL x VCELL chunks; a cell may hold one village, at a spot picked from the seed.
// A village grew along its roads (the user, 2026-12-07: straight paths from the well didn't look like a place that
// was lived in and then let go): a winding main road runs through it, sometimes with a branch; a well stands on a
// cobbled square in the middle; the buildings line the roads with their doors toward them and short curving lanes
// to the doors. Roads are worn (shingle, bare soil, grass coming back) and fade out at the village's edge.
// Buildings: cottages, L-shaped houses, two-storey houses, a hall, a chapel with a bell tower, a smithy, sheds,
// roofless ruins, a ruined watchtower and old fields.
//
// Everything is a pure function of the seed, so every chunk the village touches works the layout out on its own
// (cached) and writes just its part, like the trees do. Decay is hashed per block for the same reason.
// The look follows the biome: timber and planks in plains and forest, pine corners in the tundra, grey boards in
// the ashwood, sandrock in the desert.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define VCELL     20                 // chunks per cell side (320 blocks)
#define VREACH    56                 // blocks: every part of a village lies within this of its centre
#define MAX_BLD   14
#define MAX_ROADS 2

enum { K_COTTAGE, K_LHOUSE, K_TWOSTORY, K_HALL, K_CHAPEL, K_SMITHY, K_SHED, K_RUIN, K_TOWER, K_FIELD, K_KINDS };
enum { T_COTTAGE, T_HALL, T_TOWER, T_CHAPEL, T_SMITHY, T_STORE, T_COUNT };      // loot tables
// A building: its main rectangle, for an L-house a wing (ww > 0) behind it, its floor height and the door side.
typedef struct { int x0, z0, w, d, floor, kind, door, wx0, wz0, ww, wd; } Bld;
// A road: point(t) = origin + dir * t + across * (a wiggle that is 0 at t = 0), t from t0 to t1.
typedef struct { float ox, oz, ang, a1, f1, p1, a2, f2, p2, t0, t1; } Road;
typedef struct {
	int gx, gz; bool known, exists;
	u32 seed;                                     // the world it was laid out for (the title screen switches worlds)
	int x, z, floor, biome, n, nroads, torch;      // torch: which building still has one burning (-1 none)
	Bld b[MAX_BLD];
	Road road[MAX_ROADS];
} Village;

static u32 rnd(u32* s) { u32 x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x ? x : 1; }
static float rndf(u32* s) { return (rnd(s) & 0xFFFFFF) / 16777216.0f; }
static u32 bh(int x, int y, int z, u32 salt) { return gen_hash(x * 7 + y * 131, z, salt); }   // per-block dice

// ---- roads --------------------------------------------------------------------------------------------------
static void road_point(const Road* r, float t, float* x, float* z)
{
	float dx = cosf(r->ang), dz = sinf(r->ang);
	float w = r->a1 * (sinf(t * r->f1 + r->p1) - sinf(r->p1)) + r->a2 * (sinf(t * r->f2 + r->p2) - sinf(r->p2));
	*x = r->ox + dx * t - dz * w;
	*z = r->oz + dz * t + dx * w;
}

static Road make_road(u32* r, float ox, float oz, float ang, float t0, float t1)
{
	Road d;
	d.ox = ox; d.oz = oz; d.ang = ang; d.t0 = t0; d.t1 = t1;
	d.a1 = 2.0f + rndf(r) * 3.5f; d.f1 = 6.2832f / (40 + rndf(r) * 30); d.p1 = rndf(r) * 6.2832f;   // a slow meander
	d.a2 = 0.6f + rndf(r) * 1.0f; d.f2 = 6.2832f / (12 + rndf(r) * 8); d.p2 = rndf(r) * 6.2832f;    // small kinks
	return d;
}

// The nearest road point to (x, z) (sampled every block); returns the squared distance.
static float road_nearest(const Village* v, float x, float z, float* px, float* pz)
{
	float best = 1e9f;
	for (int i = 0; i < v->nroads; i++) {
		const Road* r = &v->road[i];
		for (float t = r->t0; t <= r->t1; t += 1.0f) {
			float rx, rz;
			road_point(r, t, &rx, &rz);
			float d = (rx - x) * (rx - x) + (rz - z) * (rz - z);
			if (d < best) { best = d; if (px) { *px = rx; *pz = rz; } }
		}
	}
	return best;
}

// ---- layout -----------------------------------------------------------------------------------------------
static void bounds(const Bld* b, int* x0, int* z0, int* x1, int* z1)   // inclusive
{
	*x0 = b->x0; *z0 = b->z0; *x1 = b->x0 + b->w - 1; *z1 = b->z0 + b->d - 1;
	if (b->ww) {
		if (b->wx0 < *x0) *x0 = b->wx0;
		if (b->wz0 < *z0) *z0 = b->wz0;
		if (b->wx0 + b->ww - 1 > *x1) *x1 = b->wx0 + b->ww - 1;
		if (b->wz0 + b->wd - 1 > *z1) *z1 = b->wz0 + b->wd - 1;
	}
}

static bool layout(int gx, int gz, Village* v)
{
	u32 r = gen_hash(gx, gz, 4242);
	if (rnd(&r) % 100 >= 65) return false;                         // about two cells in three
	int span = VCELL * 16 - 2 * 72;
	v->x = gx * VCELL * 16 + 72 + (int)(rnd(&r) % span);
	v->z = gz * VCELL * 16 + 72 + (int)(rnd(&r) % span);
	v->biome = gen_biome(v->x, v->z);
	int h = gen_surface_height(v->x, v->z);
	if (h <= SEA_LEVEL + 1 || h > 100) return false;
	for (int i = 0; i < 8; i++) {                                   // fairly level ground around the well
		float a = i * 0.785f;
		int hh = gen_surface_height(v->x + (int)(cosf(a) * 20), v->z + (int)(sinf(a) * 20));
		if (hh <= SEA_LEVEL || hh - h > 7 || h - hh > 7) return false;
	}
	v->floor = h;

	// Roads: one through the middle, and often a branch off it.
	float a0 = rndf(&r) * 6.2832f;
	v->road[0] = make_road(&r, (float)v->x + 0.5f, (float)v->z + 0.5f, a0, -(float)VREACH, (float)VREACH);
	v->nroads = 1;
	if (rnd(&r) % 100 < 55) {
		float tb = (rndf(&r) - 0.5f) * 24, bx, bz;
		road_point(&v->road[0], tb, &bx, &bz);
		float side = (rnd(&r) & 1) ? 1.0f : -1.0f;
		float a1 = a0 + side * (1.05f + rndf(&r) * 1.0f);
		float len = VREACH * (0.55f + rndf(&r) * 0.4f);
		v->road[1] = make_road(&r, bx, bz, a1, 0, len);
		v->nroads = 2;
	}

	// Buildings along the roads.
	static const u8 max_of[K_KINDS] = { 6, 2, 2, 1, 1, 1, 2, 3, 1, 2 };
	static const u8 weight[K_KINDS] = { 30, 12, 9, 8, 6, 7, 9, 10, 5, 8 };
	int total = 0;
	for (int k = 0; k < K_KINDS; k++) total += weight[k];
	u8 count[K_KINDS] = { 0 };
	int want = 6 + (int)(rnd(&r) % 6);
	v->n = 0;
	for (int tries = 0; tries < 150 && v->n < want; tries++) {
		Bld b;
		memset(&b, 0, sizeof(b));
		int pick = (int)(rnd(&r) % total), k = 0;
		while (pick >= weight[k]) pick -= weight[k++];
		if (count[k] >= max_of[k]) continue;
		b.kind = k;
		int along, deep;                                           // size along the road, and away from it
		switch (k) {
		case K_COTTAGE:  along = 5 + (int)(rnd(&r) % 3); deep = 5 + (int)(rnd(&r) % 2); break;
		case K_LHOUSE:   along = 7 + (int)(rnd(&r) % 2); deep = 5; break;
		case K_TWOSTORY: along = 6 + (int)(rnd(&r) % 2); deep = 6; break;
		case K_HALL:     along = 9; deep = 7; break;
		case K_CHAPEL:   along = 5; deep = 10 + (int)(rnd(&r) % 2); break;
		case K_SMITHY:   along = 5; deep = 5; break;
		case K_SHED:     along = 3 + (int)(rnd(&r) % 2); deep = 4; break;
		case K_RUIN:     along = 5 + (int)(rnd(&r) % 3); deep = 5 + (int)(rnd(&r) % 2); break;
		case K_TOWER:    along = deep = 5; break;
		default:         along = 9; deep = 7; break;           // field
		}
		// Where: a road, a point on it, a side.
		int ri = v->nroads > 1 && rnd(&r) % 100 < 40 ? 1 : 0;
		const Road* rd = &v->road[ri];
		float t = rd->t0 + 6 + rndf(&r) * (rd->t1 - rd->t0 - 12);
		if (ri == 0 && fabsf(t) < 7) continue;                     // keep the square around the well clear
		float px, pz, qx, qz;
		road_point(rd, t, &px, &pz);
		road_point(rd, t + 0.5f, &qx, &qz);
		float tx = qx - px, tz = qz - pz, tl = sqrtf(tx * tx + tz * tz) + 1e-6f;
		tx /= tl; tz /= tl;
		float side = (rnd(&r) & 1) ? 1.0f : -1.0f;
		float nx = -tz * side, nz = tx * side;                     // from the road toward the building
		bool nx_axis = fabsf(nx) > fabsf(nz);
		b.w = nx_axis ? deep : along;
		b.d = nx_axis ? along : deep;
		float gap = (k == K_FIELD || k == K_TOWER ? 4 : 2) + rndf(&r) * 3;
		int cx = (int)floorf(px + nx * (gap + deep / 2.0f)), cz = (int)floorf(pz + nz * (gap + deep / 2.0f));
		b.x0 = cx - b.w / 2; b.z0 = cz - b.d / 2;
		b.door = nx_axis ? (nx > 0 ? FACE_WEST : FACE_EAST) : (nz > 0 ? FACE_NORTH : FACE_SOUTH);   // toward the road
		if (k == K_LHOUSE) {                                       // a 4 x 4 wing at the back, at one end
			b.ww = b.wd = 4;
			bool left = rnd(&r) & 1;
			switch (b.door) {
			case FACE_NORTH: b.wx0 = left ? b.x0 : b.x0 + b.w - 4; b.wz0 = b.z0 + b.d - 1; break;
			case FACE_SOUTH: b.wx0 = left ? b.x0 : b.x0 + b.w - 4; b.wz0 = b.z0 - 3; break;
			case FACE_WEST:  b.wz0 = left ? b.z0 : b.z0 + b.d - 4; b.wx0 = b.x0 + b.w - 1; break;
			default:         b.wz0 = left ? b.z0 : b.z0 + b.d - 4; b.wx0 = b.x0 - 3; break;
			}
		}
		int x0, z0, x1, z1;
		bounds(&b, &x0, &z0, &x1, &z1);
		// Not too far out, clear of the well, the other buildings and the roads.
		int far = abs((x0 + x1) / 2 - v->x) + abs((z0 + z1) / 2 - v->z);
		if (far > VREACH + 6) continue;
		if (x1 >= v->x - 5 && x0 <= v->x + 6 && z1 >= v->z - 5 && z0 <= v->z + 6) continue;
		bool clash = false;
		for (int i = 0; i < v->n && !clash; i++) {
			int ox0, oz0, ox1, oz1;
			bounds(&v->b[i], &ox0, &oz0, &ox1, &oz1);
			clash = x0 <= ox1 + 3 && ox0 <= x1 + 3 && z0 <= oz1 + 3 && oz0 <= z1 + 3;
		}
		for (int i = 0; i < v->nroads && !clash; i++) {
			const Road* o = &v->road[i];
			for (float s = o->t0; s <= o->t1 && !clash; s += 1.0f) {
				float rx, rz;
				road_point(o, s, &rx, &rz);
				clash = rx >= x0 - 1.5f && rx <= x1 + 2.5f && rz >= z0 - 1.5f && rz <= z1 + 2.5f;
			}
		}
		if (clash) continue;
		int hs[5] = { gen_surface_height(x0, z0), gen_surface_height(x1, z0), gen_surface_height(x0, z1),
		              gen_surface_height(x1, z1), gen_surface_height(cx, cz) };
		int lo = hs[0], hi = hs[0], sum = 0;
		for (int i = 0; i < 5; i++) { if (hs[i] < lo) lo = hs[i]; if (hs[i] > hi) hi = hs[i]; sum += hs[i]; }
		if (hi - lo > 4 || lo <= SEA_LEVEL) continue;
		b.floor = (sum + 2) / 5;
		count[k]++;
		v->b[v->n++] = b;
	}
	v->torch = -1;
	if (rnd(&r) % 100 < 20) {                                        // somebody's torch, still burning
		int cand[MAX_BLD], nc = 0;
		for (int i = 0; i < v->n; i++) {
			int k = v->b[i].kind;
			if (k == K_COTTAGE || k == K_LHOUSE || k == K_RUIN || k == K_TWOSTORY) cand[nc++] = i;
		}
		if (nc) v->torch = cand[rnd(&r) % nc];
	}
	return v->n >= 3;
}

// The village of cell (gx, gz), remembered for the next few chunks (worker thread only).
static const Village* village_of(int gx, int gz)
{
	static Village cache[6];
	static int next;
	for (int i = 0; i < 6; i++) if (cache[i].known && cache[i].gx == gx && cache[i].gz == gz && cache[i].seed == world.seed) return &cache[i];
	Village* v = &cache[next];
	next = (next + 1) % 6;
	memset(v, 0, sizeof(*v));
	v->gx = gx; v->gz = gz; v->known = true; v->seed = world.seed;
	v->exists = layout(gx, gz, v);
	return v;
}

// ---- writing blocks into the chunk ----------------------------------------------------------------------
typedef struct { Chunk* c; int ox, oz; } Tgt;
static inline bool inside(const Tgt* t, int x, int y, int z)
{
	return x >= t->ox && x < t->ox + 16 && z >= t->oz && z < t->oz + 16 && y > 0 && y < CHUNK_H;
}
static void setb(Tgt* t, int x, int y, int z, u8 id, u8 meta)
{
	if (!inside(t, x, y, z)) return;
	int i = BIDX(x - t->ox, y, z - t->oz);
	t->c->blocks[i] = id;
	t->c->meta[i] = meta;
}
static u8 getb(const Tgt* t, int x, int y, int z)
{
	return inside(t, x, y, z) ? t->c->blocks[BIDX(x - t->ox, y, z - t->oz)] : 0;
}
static bool near_chunk(const Tgt* t, int x0, int z0, int x1, int z1)
{
	return x1 >= t->ox - 1 && x0 <= t->ox + 16 && z1 >= t->oz - 1 && z0 <= t->oz + 16;
}
static bool skip_col(const Tgt* t, int x, int z) { return x < t->ox - 1 || x > t->ox + 16 || z < t->oz - 1 || z > t->oz + 16; }

typedef struct { u8 wall, corner, floor, roof, found; bool wood; } Style;
static Style style_for(int biome)
{
	Style s = { B_PLANKS, B_LOG, B_PLANKS, B_PLANKS, B_RUBBLE, true };
	if (biome == BIOME_TUNDRA) s.corner = B_PINE_LOG;
	else if (biome == BIOME_ASHWOOD) { s.corner = B_ASH_LOG; s.wall = s.roof = B_WEATHERED_PLANKS; }
	else if (biome == BIOME_DESERT) { s.wall = s.corner = s.floor = s.roof = B_SANDROCK; s.found = B_SANDROCK; s.wood = false; }
	return s;
}
static u8 old_stone(int x, int y, int z, int moss) { return bh(x, y, z, 21) % 100 < (u32)moss ? B_MOSSY_RUBBLE : B_RUBBLE; }

// Fills under a footprint column down to solid ground, so nothing floats on a slope.
static void foundation(Tgt* t, int x, int z, int floor, u8 id)
{
	for (int y = floor - 1; y > floor - 9 && y > 0; y--) {
		u8 b = getb(t, x, y, z);
		if (blocks[b].solid && b != B_LEAVES && b != B_PINE_NEEDLES && b != B_ASH_LEAVES) break;
		setb(t, x, y, z, (id == B_RUBBLE && bh(x, y, z, 31) % 100 < 35) ? B_MOSSY_RUBBLE : id, 0);
	}
}

// Is (x, z) in the building's door opening? (the middle of the door side of the main rectangle)
static bool is_door(const Bld* b, int x, int z)
{
	int mx = b->x0 + b->w / 2, mz = b->z0 + b->d / 2;
	switch (b->door) {
	case FACE_NORTH: return z == b->z0 && x == mx;
	case FACE_SOUTH: return z == b->z0 + b->d - 1 && x == mx;
	case FACE_WEST:  return x == b->x0 && z == mz;
	default:         return x == b->x0 + b->w - 1 && z == mz;
	}
}
// The block just outside the door, and the way out.
static void door_out(const Bld* b, int* x, int* z, int* dx, int* dz)
{
	*x = b->x0 + b->w / 2; *z = b->z0 + b->d / 2; *dx = *dz = 0;
	if (b->door == FACE_NORTH) { *z = b->z0 - 1; *dz = -1; }
	else if (b->door == FACE_SOUTH) { *z = b->z0 + b->d; *dz = 1; }
	else if (b->door == FACE_WEST) { *x = b->x0 - 1; *dx = -1; }
	else { *x = b->x0 + b->w; *dx = 1; }
}
// Is this the wall opposite the door?
static bool is_back(const Bld* b, int x, int z)
{
	switch (b->door) {
	case FACE_NORTH: return z == b->z0 + b->d - 1;
	case FACE_SOUTH: return z == b->z0;
	case FACE_WEST:  return x == b->x0 + b->w - 1;
	default:         return x == b->x0;
	}
}

static bool in_rect(int x, int z, int x0, int z0, int w, int d) { return x >= x0 && x < x0 + w && z >= z0 && z < z0 + d; }
static bool in_bld(const Bld* b, int x, int z)
{
	return in_rect(x, z, b->x0, b->z0, b->w, b->d) || (b->ww && in_rect(x, z, b->wx0, b->wz0, b->ww, b->wd));
}
// Steps in from the eaves of a stepped gable over one rectangle (along its long side), times pitch.
static int gable(int x, int z, int x0, int z0, int w, int d, bool* ridge, int pitch)
{
	bool long_x = w >= d;
	int across = long_x ? z - z0 : x - x0, S = long_x ? d : w;
	int e = across < S - 1 - across ? across : S - 1 - across;
	if (ridge) *ridge = S % 2 == 1 && e == S / 2;
	return e * pitch;
}

// A timber (or sandrock) house: cottages, L-houses, two-storey houses, the hall. The footprint is one or two
// rectangles; walls run round its outline (log posts on the corners, inner corners too), board walls with gaps that
// get more common higher up, windows (half broken), a stepped gable roof over each rectangle with a log ridge and
// boarded gable ends, 30% of it fallen in, with boards lying on the floor below. Desert houses: flat roofs.
static void build_house(Tgt* t, const Bld* b, const Style* st, int table, bool torch)
{
	int H = b->kind == K_HALL ? 4 : b->kind == K_TWOSTORY ? 7 : 3;
	int x0, z0, x1, z1;
	bounds(b, &x0, &z0, &x1, &z1);
	for (int x = x0; x <= x1; x++)
		for (int z = z0; z <= z1; z++) {
			if (!in_bld(b, x, z) || skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, st->found);
			u32 d = bh(x, b->floor, z, 5);
			setb(t, x, b->floor, z, d % 100 < 10 ? (st->wood ? B_SOIL : B_SAND) : st->floor, 0);
			for (int y = b->floor + 1; y <= b->floor + H + 7; y++) setb(t, x, y, z, 0, 0);
			// The outline: any of the 8 neighbours outside. Posts on outer and inner corners.
			bool n[3][3], edge = false;
			for (int i = -1; i <= 1; i++)
				for (int j = -1; j <= 1; j++) { n[i + 1][j + 1] = in_bld(b, x + i, z + j); if (!n[i + 1][j + 1]) edge = true; }
			bool outer = (!n[0][1] || !n[2][1]) && (!n[1][0] || !n[1][2]);
			bool inner = edge && n[0][1] && n[2][1] && n[1][0] && n[1][2];
			bool corner = outer || inner;
			if (edge) {
				bool ex = !n[0][1] || !n[2][1];
				int along = ex ? z - b->z0 : x - b->x0, len = ex ? b->d : b->w;
				for (int y = b->floor + 1; y <= b->floor + H; y++) {
					u32 k = bh(x, y, z, 7) % 100;
					int up = y - b->floor;
					u8 id = corner ? st->corner : st->wall;
					if (!corner && k < (u32)(9 + (b->kind == K_TWOSTORY ? up * 2 : up * 3))) id = 0;   // gaps, more up high
					else if (!corner && st->wood && k < 45) id = B_WEATHERED_PLANKS;
					else if (!st->wood && k < 25) id = B_MOSSY_RUBBLE;
					bool win_row = up == 2 || (b->kind == K_TWOSTORY && up == 6);
					if (!corner && win_row && (along % 3 == 1 || along == len / 2) && !is_door(b, x, z) && along > 0 && along < len - 1)
						id = (k & 1) ? B_GLASS : 0;                                              // windows, some broken
					if (is_door(b, x, z) && up <= 2) id = 0;
					setb(t, x, y, z, id, 0);
				}
			}
			// The roof.
			int ry = b->floor + H + 1;
			if (st->wood) {
				bool r1 = false, r2 = false;
				int g = in_rect(x, z, b->x0, b->z0, b->w, b->d) ? gable(x, z, b->x0, b->z0, b->w, b->d, &r1, 1) : -1;
				int g2 = b->ww && in_rect(x, z, b->wx0, b->wz0, b->ww, b->wd) ? gable(x, z, b->wx0, b->wz0, b->ww, b->wd, &r2, 1) : -1;
				bool ridge = g >= g2 ? r1 : r2;
				ry += g > g2 ? g : g2;
				if (edge) for (int y = b->floor + H + 1; y < ry; y++)                  // gable ends: boarded up
					if (bh(x, y, z, 12) % 100 >= 15) setb(t, x, y, z, bh(x, y, z, 14) % 2 ? B_WEATHERED_PLANKS : st->wall, 0);
				bool hole = !edge && bh(x, ry, z, 9) % 100 < 30;
				if (!hole) setb(t, x, ry, z, ridge ? st->corner : bh(x, 0, z, 10) % 3 == 0 ? B_WEATHERED_PLANKS : st->roof, 0);
				else if (bh(x, 1, z, 11) % 100 < 25) setb(t, x, b->floor + 1, z, B_WEATHERED_PLANKS, 0);
			} else {
				bool hole = bh(x, ry, z, 9) % 100 < 38;
				if (!hole) setb(t, x, ry, z, st->roof, 0);
				else if (!edge && bh(x, 1, z, 11) % 100 < 18) setb(t, x, b->floor + 1, z, B_SANDROCK, 0);
			}
			// A two-storey house's upper floor, sagging through in places.
			if (b->kind == K_TWOSTORY && !edge && bh(x, 4, z, 15) % 100 >= 22) setb(t, x, b->floor + 4, z, st->floor, 0);
		}
	int ix0 = b->x0 + 1, iz0 = b->z0 + 1, ix1 = b->x0 + b->w - 2, iz1 = b->z0 + b->d - 2;
	u32 r = bh(b->x0, b->floor, b->z0, 13);
	if (b->kind == K_TWOSTORY) {
		// Stairs along the back wall up to a hole in the upper floor, and a crate upstairs in a front corner.
		bool back_z = b->door == FACE_NORTH || b->door == FACE_SOUTH;
		for (int k = 0; k < 4; k++) {
			int sx = back_z ? ix0 + k : (b->door == FACE_WEST ? ix1 : ix0);
			int sz = back_z ? (b->door == FACE_NORTH ? iz1 : iz0) : iz0 + k;
			for (int y = b->floor + 1; y <= b->floor + 1 + k; y++) setb(t, sx, y, sz, y == b->floor + 1 + k ? st->floor : st->found, 0);
			for (int y = b->floor + 2 + k; y <= b->floor + 4; y++) setb(t, sx, y, sz, 0, 0);
			if (k < 3) { int hx = back_z ? sx : sx + (b->door == FACE_WEST ? -1 : 1), hz = back_z ? sz + (b->door == FACE_NORTH ? -1 : 1) : sz; setb(t, hx, b->floor + 4, hz, 0, 0); }
		}
		int ux = b->door == FACE_EAST ? ix1 : ix0, uz = b->door == FACE_SOUTH ? iz1 : iz0;
		if (b->door == FACE_NORTH || b->door == FACE_SOUTH) ux = ix1;
		setb(t, ux, b->floor + 4, uz, st->floor, 0);
		setb(t, ux, b->floor + 5, uz, B_CRATE, (u8)(b->door | table << 3));
	}
	// What's left inside: a crate (or two) facing the door, a workbench or a cold kiln, maybe a lit torch.
	int cx[4] = { ix0, ix1, ix0, ix1 }, cz[4] = { iz0, iz0, iz1, iz1 };
	int first = (int)(rnd(&r) % 4);
	int crates = b->kind == K_HALL ? 2 : b->kind == K_TWOSTORY ? 0 : (rnd(&r) % 100 < 65);
	bool placed_torch = false;
	bool bed = (b->kind == K_COTTAGE || b->kind == K_LHOUSE || b->kind == K_TWOSTORY) && rnd(&r) % 100 < 40;   // an old straw bed
	for (int i = 0; i < 4; i++) {
		int k = (first + i) % 4;
		if (!in_bld(b, cx[k], cz[k]) || is_door(b, cx[k], cz[k]) || getb(t, cx[k], b->floor + 1, cz[k])) continue;
		if (i < crates) { setb(t, cx[k], b->floor + 1, cz[k], B_CRATE, (u8)(b->door | table << 3)); continue; }
		if (i == crates) {
			u32 p = rnd(&r) % 100;
			if (b->kind == K_HALL && p < 60) setb(t, cx[k], b->floor + 1, cz[k], B_KILN, (u8)b->door);
			else if (p < 30) setb(t, cx[k], b->floor + 1, cz[k], B_WORKBENCH, 0);
		} else if (torch && !placed_torch) { setb(t, cx[k], b->floor + 1, cz[k], B_TORCH, 0); placed_torch = true; }
		else if (bed) { setb(t, cx[k], b->floor + 1, cz[k], B_STRAW_BED, 0); bed = false; }
	}
}

// A stone chapel: long rubble walls, tall windows, a steep roof, a bell tower at the far end with an empty belfry.
static void build_chapel(Tgt* t, const Bld* b, const Style* st, int table)
{
	const int H = 5;
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	bool long_z = b->d > b->w;
	int tx0, tz0;                                             // the tower: 3 x 3, the far end, in the middle
	if (long_z) { tx0 = b->x0 + b->w / 2 - 1; tz0 = b->door == FACE_NORTH ? z1 - 2 : b->z0; }
	else { tz0 = b->z0 + b->d / 2 - 1; tx0 = b->door == FACE_WEST ? x1 - 2 : b->x0; }
	u8 roof = st->wood ? st->roof : B_SANDROCK;
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, B_RUBBLE);
			setb(t, x, b->floor, z, bh(x, 0, z, 41) % 100 < 20 ? B_MOSSY_RUBBLE : B_RUBBLE, 0);
			for (int y = b->floor + 1; y <= b->floor + H + 12; y++) setb(t, x, y, z, 0, 0);
			bool ex = x == b->x0 || x == x1, ez = z == b->z0 || z == z1;
			bool tower = x >= tx0 && x < tx0 + 3 && z >= tz0 && z < tz0 + 3;
			if (tower) {
				bool tedge = x == tx0 || x == tx0 + 2 || z == tz0 || z == tz0 + 2, tc = (x == tx0 || x == tx0 + 2) && (z == tz0 || z == tz0 + 2);
				int top = H + 9;
				for (int y = b->floor + 1; y <= b->floor + top; y++) {
					int up = y - b->floor;
					if (!tedge && up < top) continue;                   // hollow inside, capped
					u8 id = old_stone(x, y, z, 40);
					if (!tc && (up == top - 2 || up == top - 3)) id = 0;   // the belfry's openings
					if (up == top && bh(x, y, z, 43) % 100 < 30) id = 0;
					setb(t, x, y, z, id, 0);
				}
				continue;
			}
			if (ex || ez) {
				int along = ex ? z - b->z0 : x - b->x0, len = ex ? b->d : b->w;
				bool side_long = (ex && long_z) || (ez && !long_z);
				for (int y = b->floor + 1; y <= b->floor + H; y++) {
					int up = y - b->floor;
					u8 id = old_stone(x, y, z, 30);
					if (!(ex && ez) && bh(x, y, z, 44) % 100 < (u32)(4 + up * 2)) id = 0;
					if (side_long && along % 2 == 0 && along > 1 && along < len - 2 && (up == 2 || up == 3))
						id = bh(x, 0, z, 45) % 100 < 40 ? B_GLASS : 0;                        // tall windows
					if (is_door(b, x, z) && up <= 3) id = 0;
					setb(t, x, y, z, id, 0);
				}
			}
			// A steep roof (two blocks up per block in).
			bool ridge;
			int g = gable(x, z, b->x0, b->z0, b->w, b->d, &ridge, 2), ry = b->floor + H + 1 + g;
			bool end = long_z ? ez : ex;
			if (end) {                                                       // stone gable ends
				for (int y = b->floor + H + 1; y <= ry; y++) if (bh(x, y, z, 46) % 100 >= 15) setb(t, x, y, z, old_stone(x, y, z, 35), 0);
				if (g == 0 || ridge) continue;
				setb(t, x, ry + 1, z, roof, 0);                               // the roof's edge overhangs the gable a little
				continue;
			}
			if (bh(x, ry, z, 47) % 100 >= 25) {
				setb(t, x, ry, z, ridge ? st->corner : roof, 0);
				if (!ridge && g > 0) setb(t, x, ry - 1, z, roof, 0);              // steep: two deep
			} else if (bh(x, 2, z, 48) % 100 < 30 && !ex && !ez) setb(t, x, b->floor + 1, z, B_WEATHERED_PLANKS, 0);
		}
	// At the far end, before the tower: a crate.
	int cx = long_z ? b->x0 + 1 : (b->door == FACE_WEST ? x1 - 3 : b->x0 + 3);
	int cz = long_z ? (b->door == FACE_NORTH ? z1 - 3 : b->z0 + 3) : b->z0 + 1;
	setb(t, cx, b->floor + 1, cz, B_CRATE, (u8)(b->door | table << 3));
}

// A smithy: a rubble back wall, low side walls, log posts holding a holed roof, a cold kiln and a crate.
static void build_smithy(Tgt* t, const Bld* b, const Style* st, int table)
{
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, B_RUBBLE);
			setb(t, x, b->floor, z, bh(x, 0, z, 51) % 3 ? B_RUBBLE : B_SHINGLE, 0);
			for (int y = b->floor + 1; y <= b->floor + 6; y++) setb(t, x, y, z, 0, 0);
			bool ex = x == b->x0 || x == x1, ez = z == b->z0 || z == z1;
			bool back = is_back(b, x, z), front = (ex || ez) && !back && ((b->door == FACE_NORTH && z == b->z0) ||
			            (b->door == FACE_SOUTH && z == z1) || (b->door == FACE_WEST && x == b->x0) || (b->door == FACE_EAST && x == x1));
			if (ex && ez) for (int y = b->floor + 1; y <= b->floor + 3; y++) setb(t, x, y, z, st->wood ? st->corner : B_SANDROCK, 0);
			else if (back) for (int y = b->floor + 1; y <= b->floor + 3; y++) setb(t, x, y, z, old_stone(x, y, z, 40), 0);
			else if ((ex || ez) && !front && bh(x, 1, z, 52) % 100 < 70) setb(t, x, b->floor + 1, z, old_stone(x, 1, z, 40), 0);
			if (bh(x, 4, z, 53) % 100 >= 35) setb(t, x, b->floor + 4, z, bh(x, 5, z, 54) % 2 ? B_WEATHERED_PLANKS : (st->wood ? st->roof : B_SANDROCK), 0);
		}
	// The kiln against the back wall, facing the front; a crate beside it.
	int kx = b->x0 + b->w / 2, kz = b->z0 + b->d / 2;
	if (b->door == FACE_NORTH) kz = z1 - 1; else if (b->door == FACE_SOUTH) kz = b->z0 + 1;
	else if (b->door == FACE_WEST) kx = x1 - 1; else kx = b->x0 + 1;
	setb(t, kx, b->floor + 1, kz, B_KILN, (u8)b->door);
	int ax = kx + (b->door == FACE_NORTH || b->door == FACE_SOUTH ? 1 : 0), az = kz + (b->door == FACE_WEST || b->door == FACE_EAST ? 1 : 0);
	setb(t, ax, b->floor + 1, az, B_CRATE, (u8)(b->door | table << 3));
}

// A shed: low plank walls, a flat lean-to roof, crates of stores.
static void build_shed(Tgt* t, const Bld* b, const Style* st, int table)
{
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, st->found);
			setb(t, x, b->floor, z, st->wood ? B_SOIL : B_SAND, 0);
			for (int y = b->floor + 1; y <= b->floor + 5; y++) setb(t, x, y, z, 0, 0);
			bool ex = x == b->x0 || x == x1, ez = z == b->z0 || z == z1;
			if (ex || ez) for (int y = b->floor + 1; y <= b->floor + 2; y++) {
				u8 id = (ex && ez) ? st->corner : bh(x, y, z, 55) % 100 < 50 ? B_WEATHERED_PLANKS : st->wall;
				if (!(ex && ez) && bh(x, y, z, 56) % 100 < 12) id = 0;
				if (is_door(b, x, z)) id = 0;
				setb(t, x, y, z, id, 0);
			}
			if (bh(x, 3, z, 57) % 100 >= 20) setb(t, x, b->floor + 3, z, bh(x, 3, z, 58) % 2 ? B_WEATHERED_PLANKS : st->roof, 0);
		}
	int n = 0, ox, oz, ddx, ddz;
	door_out(b, &ox, &oz, &ddx, &ddz);
	for (int x = b->x0 + 1; x < x1 && n < 2; x++)
		for (int z = b->z0 + 1; z < z1 && n < 2; z++) {
			if (abs(x - (ox - 2 * ddx)) + abs(z - (oz - 2 * ddz)) <= 0 || (x == ox - ddx && z == oz - ddz)) continue;   // the way in
			setb(t, x, b->floor + 1, z, B_CRATE, (u8)(b->door | table << 3));
			n++;
		}
}

// A ruin: low broken walls, no roof, the floor gone back to grass.
static void build_ruin(Tgt* t, const Bld* b, const Style* st, int table, bool torch)
{
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	u32 r = bh(b->x0, b->floor, b->z0, 61);
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, st->found);
			u32 f = bh(x, 0, z, 62) % 100;
			setb(t, x, b->floor, z, f < 40 ? (st->wood ? B_TURF : B_SAND) : f < 60 ? (st->wood ? B_SOIL : B_SAND) : st->floor, 0);
			for (int y = b->floor + 1; y <= b->floor + 5; y++) setb(t, x, y, z, 0, 0);
			bool ex = x == b->x0 || x == x1, ez = z == b->z0 || z == z1;
			if (ex || ez) {
				int top = (int)(bh(x, 1, z, 63) % 4);                  // 0-3 high
				if (ex && ez) top++;
				for (int y = b->floor + 1; y <= b->floor + top; y++) {
					u8 id = (ex && ez) && st->wood ? st->corner : st->wood ? (bh(x, y, z, 64) % 2 ? B_WEATHERED_PLANKS : old_stone(x, y, z, 50)) : old_stone(x, y, z, 30);
					if (is_door(b, x, z)) id = 0;
					setb(t, x, y, z, id, 0);
				}
			} else {
				u32 k = bh(x, 2, z, 65) % 100;
				if (f < 40 && k < 35) setb(t, x, b->floor + 1, z, B_TALL_GRASS, 0);
				else if (k < 8) setb(t, x, b->floor + 1, z, B_WEATHERED_PLANKS, 0);
			}
		}
	int cx = b->x0 + 1 + (int)(rnd(&r) % (b->w - 2)), cz = b->z0 + 1 + (int)(rnd(&r) % (b->d - 2));
	if (rnd(&r) % 100 < 45) setb(t, cx, b->floor + 1, cz, B_CRATE, (u8)(b->door | table << 3));
	else if (torch) setb(t, cx, b->floor + 1, cz, B_TORCH, 0);
}

// A ruined watchtower: rubble walls with a ragged top, arrow slits, a crate at the bottom.
static void build_tower(Tgt* t, const Bld* b, int table)
{
	u32 r = bh(b->x0, b->floor, b->z0, 17);
	int H = 7 + (int)(rnd(&r) % 4);
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, B_RUBBLE);
			setb(t, x, b->floor, z, B_RUBBLE, 0);
			for (int y = b->floor + 1; y <= b->floor + H + 4; y++) setb(t, x, y, z, 0, 0);
			bool ex = x == b->x0 || x == x1, ez = z == b->z0 || z == z1;
			if (!ex && !ez) continue;
			int top = H - (int)(bh(x, 0, z, 19) % 4);
			int along = ex ? z - b->z0 : x - b->x0;
			for (int y = b->floor + 1; y <= b->floor + top; y++) {
				u8 id = old_stone(x, y, z, 45);
				if (along == 2 && !(ex && ez) && (y == b->floor + 4 || y == b->floor + 7)) id = 0;   // slits
				if (is_door(b, x, z) && y <= b->floor + 2) id = 0;
				setb(t, x, y, z, id, 0);
			}
		}
	if (rnd(&r) % 100 < 80) {
		int cx = b->door == FACE_WEST ? x1 - 1 : b->x0 + 1, cz = b->door == FACE_NORTH ? z1 - 1 : b->z0 + 1;
		setb(t, cx, b->floor + 1, cz, B_CRATE, (u8)(b->door | table << 3));
	}
}

// An old field: soil gone to shrubs, water channels, a low broken wall around it.
static void build_field(Tgt* t, const Bld* b)
{
	int x1 = b->x0 + b->w - 1, z1 = b->z0 + b->d - 1;
	bool rows_x = b->w > b->d;
	for (int x = b->x0; x <= x1; x++)
		for (int z = b->z0; z <= z1; z++) {
			if (skip_col(t, x, z)) continue;
			foundation(t, x, z, b->floor, B_SOIL);
			for (int y = b->floor + 1; y <= b->floor + 6; y++) setb(t, x, y, z, 0, 0);
			bool edge = x == b->x0 || x == x1 || z == b->z0 || z == z1;
			if (edge) {
				setb(t, x, b->floor, z, B_SOIL, 0);
				if (bh(x, 0, z, 23) % 100 < 60 && !is_door(b, x, z))
					setb(t, x, b->floor + 1, z, bh(x, 1, z, 24) % 2 ? B_MOSSY_RUBBLE : B_RUBBLE, 0);
				continue;
			}
			int row = rows_x ? z - b->z0 : x - b->x0;
			if (row % 3 == 0) { setb(t, x, b->floor, z, B_WATER, 0); continue; }
			// The old furrows, half gone back to soil; grain that seeded itself on (ripe, or growing slowly).
			u32 k = bh(x, 2, z, 25) % 100;
			setb(t, x, b->floor, z, k >= 25 && k < 80 ? B_TILLED_WET : B_SOIL, 0);
			if (k < 18) setb(t, x, b->floor + 1, z, B_DRY_SHRUB, 0);
			else if (k < 25) setb(t, x, b->floor + 1, z, B_TALL_GRASS, 0);
			else if (k < 55) {
				u8 stage = B_GRAIN_1;
				for (u32 g = bh(x, 3, z, 26) % 4; g > 0 && blocks[stage].grows; g--) stage = blocks[stage].grows;
				setb(t, x, b->floor + 1, z, stage, 0);
			}
		}
}

// The well on the square: a mossy ring, water a few blocks down, posts and a broken roof.
static void build_well(Tgt* t, const Village* v)
{
	int x0 = v->x - 1, z0 = v->z - 1, f = v->floor;
	for (int x = x0; x < x0 + 4; x++)
		for (int z = z0; z < z0 + 4; z++) {
			foundation(t, x, z, f, B_RUBBLE);
			for (int y = f + 1; y <= f + 7; y++) setb(t, x, y, z, 0, 0);
			bool ring = x == x0 || x == x0 + 3 || z == z0 || z == z0 + 3;
			bool corner = (x == x0 || x == x0 + 3) && (z == z0 || z == z0 + 3);
			if (ring) {
				setb(t, x, f, z, B_RUBBLE, 0);
				setb(t, x, f + 1, z, bh(x, f, z, 27) % 2 ? B_MOSSY_RUBBLE : B_RUBBLE, 0);
				if (corner) { setb(t, x, f + 2, z, B_LOG, 0); setb(t, x, f + 3, z, B_LOG, 0); }
			} else {
				setb(t, x, f - 4, z, B_RUBBLE, 0);
				for (int y = f - 3; y <= f; y++) setb(t, x, y, z, B_WATER, 0);
			}
			if (bh(x, f + 4, z, 29) % 100 < 55) setb(t, x, f + 4, z, B_WEATHERED_PLANKS, 0);
		}
}

// ---- roads and lanes on the ground ----------------------------------------------------------------------

// The top of the ground in a column of this chunk (-1 if it isn't bare ground: water, a tree, a building).
static int ground_y(const Tgt* t, int x, int z)
{
	for (int y = CHUNK_H - 2; y > 1; y--) {
		u8 b = getb(t, x, y, z);
		if (!b || blocks[b].needs_ground || b == B_LEAVES || b == B_PINE_NEEDLES || b == B_ASH_LEAVES) continue;
		return (b == B_TURF || b == B_SNOW_TURF || b == B_SOIL || b == B_SAND || b == B_SHINGLE) ? y : -1;
	}
	return -1;
}

enum { P_ROAD, P_VERGE, P_LANE, P_SQUARE };
// One worn spot of road: mostly shingle, bare soil where feet wore it, grass coming back; less of it all toward
// the village's edge.
static void pave(Tgt* t, const Village* v, int x, int z, int kind)
{
	if (!inside(t, x, 1, z)) return;
	int y = ground_y(t, x, z);
	if (y < 0) return;
	float dc = sqrtf((float)((x - v->x) * (x - v->x) + (z - v->z) * (z - v->z)));
	float wear = 1 - clampf((dc - VREACH * 0.5f) / (VREACH * 0.5f), 0, 1);   // 1 in the village, 0 at its edge
	float k = (float)(bh(x, 3, z, 33) % 100);
	u8 id = 0;
	switch (kind) {
	case P_ROAD:   id = k < 10 + 55 * wear ? B_SHINGLE : k < 25 + 55 * wear ? B_SOIL : 0; break;
	case P_VERGE:  id = k < 25 * wear ? B_SHINGLE : k < 45 * wear ? B_SOIL : 0; break;
	case P_LANE:   id = k < 55 ? B_SHINGLE : k < 75 ? B_SOIL : 0; break;
	default:       id = k < 12 ? B_MOSSY_RUBBLE : k < 22 ? B_RUBBLE : k < 62 ? B_SHINGLE : k < 80 ? B_SOIL : 0; break;
	}
	if (!id) return;
	if (v->biome == BIOME_DESERT) {
		if (id == B_SOIL) id = B_SAND;
		else if (id == B_RUBBLE || id == B_MOSSY_RUBBLE) id = B_SANDROCK;
	}
	setb(t, x, y, z, id, 0);
	if (blocks[getb(t, x, y + 1, z)].needs_ground) setb(t, x, y + 1, z, 0, 0);
}

static void draw_road(Tgt* t, const Village* v, const Road* r)
{
	for (float s = r->t0; s <= r->t1; s += 0.4f) {
		float x, z, qx, qz;
		road_point(r, s, &x, &z);
		if (x < t->ox - 3 || x > t->ox + 19 || z < t->oz - 3 || z > t->oz + 19) continue;
		road_point(r, s + 0.4f, &qx, &qz);
		float tx = qx - x, tz = qz - z, l = sqrtf(tx * tx + tz * tz) + 1e-6f;
		float nx = -tz / l, nz = tx / l;
		// Two blocks wide in places, with a ragged verge on each side.
		float wide = 0.6f + 0.5f * sinf(s * 0.37f + r->p2);
		pave(t, v, (int)floorf(x), (int)floorf(z), P_ROAD);
		pave(t, v, (int)floorf(x + nx * wide), (int)floorf(z + nz * wide), P_ROAD);
		pave(t, v, (int)floorf(x + nx * (wide + 1.0f)), (int)floorf(z + nz * (wide + 1.0f)), P_VERGE);
		pave(t, v, (int)floorf(x - nx * 1.0f), (int)floorf(z - nz * 1.0f), P_VERGE);
	}
}

// A lane from a door to the nearest road: a gentle curve that leaves the door straight.
static void draw_lane(Tgt* t, const Village* v, const Bld* b)
{
	int dx0, dz0, ddx, ddz;
	door_out(b, &dx0, &dz0, &ddx, &ddz);
	int x0, z0, x1, z1;
	bounds(b, &x0, &z0, &x1, &z1);
	if (!near_chunk(t, x0 - 12, z0 - 12, x1 + 12, z1 + 12)) return;
	float px, pz;
	road_nearest(v, dx0 + 0.5f, dz0 + 0.5f, &px, &pz);
	float sx = dx0 + 0.5f, sz = dz0 + 0.5f, len = sqrtf((px - sx) * (px - sx) + (pz - sz) * (pz - sz));
	if (len < 0.5f) { pave(t, v, dx0, dz0, P_LANE); return; }
	float c1x = sx + ddx * len * 0.5f, c1z = sz + ddz * len * 0.5f;
	float bend = ((int)(bh(b->x0, 0, b->z0, 67) % 100) - 50) / 100.0f * len * 0.5f;
	float c2x = (sx + px) / 2 - (pz - sz) / len * bend, c2z = (sz + pz) / 2 + (px - sx) / len * bend;
	int steps = (int)(len * 3) + 2;
	for (int i = 0; i <= steps; i++) {
		float u = i / (float)steps, a = (1 - u) * (1 - u) * (1 - u), bb = 3 * (1 - u) * (1 - u) * u, c = 3 * (1 - u) * u * u, d = u * u * u;
		float x = a * sx + bb * c1x + c * c2x + d * px, z = a * sz + bb * c1z + c * c2z + d * pz;
		pave(t, v, (int)floorf(x), (int)floorf(z), P_LANE);
	}
}

void village_gen(Chunk* c)
{
	Tgt t = { c, c->cx * 16, c->cz * 16 };
	int cell = VCELL * 16;
	int gx0 = (int)floorf((t.ox - VREACH - 72) / (float)cell), gx1 = (int)floorf((t.ox + 16 + VREACH) / (float)cell);
	int gz0 = (int)floorf((t.oz - VREACH - 72) / (float)cell), gz1 = (int)floorf((t.oz + 16 + VREACH) / (float)cell);
	static int tables[T_COUNT] = { -1 };
	if (tables[0] < 0) {
		static const char* const names[T_COUNT] = { "cottage", "hall", "tower", "chapel", "smithy", "storehouse" };
		for (int i = 0; i < T_COUNT; i++) tables[i] = loot_table(names[i]);
	}
	for (int gx = gx0; gx <= gx1; gx++)
		for (int gz = gz0; gz <= gz1; gz++) {
			const Village* v = village_of(gx, gz);
			if (!v->exists) continue;
			if (v->x + VREACH + 8 < t.ox || v->x - VREACH - 8 > t.ox + 15 || v->z + VREACH + 8 < t.oz || v->z - VREACH - 8 > t.oz + 15) continue;
			Style st = style_for(v->biome);
			for (int i = 0; i < v->nroads; i++) draw_road(&t, v, &v->road[i]);
			for (int x = v->x - 4; x <= v->x + 5; x++)                    // the square round the well
				for (int z = v->z - 4; z <= v->z + 5; z++) {
					float dx = x - v->x - 0.5f, dz = z - v->z - 0.5f;
					if (dx * dx + dz * dz <= 4.6f * 4.6f + (float)(bh(x, 9, z, 69) % 5)) pave(&t, v, x, z, P_SQUARE);
				}
			for (int i = 0; i < v->n; i++) draw_lane(&t, v, &v->b[i]);
			build_well(&t, v);
			for (int i = 0; i < v->n; i++) {
				const Bld* b = &v->b[i];
				int x0, z0, x1, z1;
				bounds(b, &x0, &z0, &x1, &z1);
				if (!near_chunk(&t, x0, z0, x1, z1)) continue;
				bool torch = v->torch == i;
				switch (b->kind) {
				case K_TOWER:  build_tower(&t, b, tables[T_TOWER]); break;
				case K_FIELD:  build_field(&t, b); break;
				case K_CHAPEL: build_chapel(&t, b, &st, tables[T_CHAPEL]); break;
				case K_SMITHY: build_smithy(&t, b, &st, tables[T_SMITHY]); break;
				case K_SHED:   build_shed(&t, b, &st, tables[T_STORE]); break;
				case K_RUIN:   build_ruin(&t, b, &st, tables[T_COTTAGE], torch); break;
				default:       build_house(&t, b, &st, b->kind == K_HALL ? tables[T_HALL] : tables[T_COTTAGE], torch); break;
				}
			}
		}
}

// Trees mostly keep out of villages (a few stay, overgrown): true if a tree at (x, z) shouldn't grow.
// Worker thread (uses the cache), called while planting trees.
bool village_clearing(int x, int z)
{
	int cell = VCELL * 16;
	const Village* v = village_of((int)floorf(x / (float)cell), (int)floorf(z / (float)cell));
	if (!v->exists) return false;
	int dx = x - v->x, dz = z - v->z;
	if (dx * dx + dz * dz > (VREACH + 6) * (VREACH + 6)) return false;
	for (int i = 0; i < v->n; i++) {                       // never inside or touching a building
		int x0, z0, x1, z1;
		bounds(&v->b[i], &x0, &z0, &x1, &z1);
		if (x >= x0 - 3 && x <= x1 + 3 && z >= z0 - 3 && z <= z1 + 3) return true;
	}
	if (dx * dx + dz * dz < 8 * 8) return true;           // nor on the square
	if (road_nearest(v, x + 0.5f, z + 0.5f, NULL, NULL) < 3.5f * 3.5f) return true;   // nor on a road
	return gen_hash(x, z, 37) % 100 < 70;
}

// Tests: the village nearest (x, z) within a few cells, as "x z buildings"; false if none.
bool village_find(int x, int z, int* vx, int* vz)
{
	int cell = VCELL * 16, best = 1 << 30;
	int gx = (int)floorf(x / (float)cell), gz = (int)floorf(z / (float)cell);
	for (int i = -2; i <= 2; i++)
		for (int j = -2; j <= 2; j++) {
			Village v;
			memset(&v, 0, sizeof(v));
			if (!layout(gx + i, gz + j, &v)) continue;
			int d = abs(v.x - x) + abs(v.z - z);
			if (d < best) { best = d; *vx = v.x; *vz = v.z; }
		}
	return best < (1 << 30);
}

// Tests: the buildings of the village nearest (x, z), one "kind x0 z0 w d door" per line.
void village_describe(int x, int z, char* out, int n)
{
	static const char* const kinds[K_KINDS] = { "cottage", "lhouse", "twostory", "hall", "chapel", "smithy", "shed", "ruin", "tower", "field" };
	static const char* const doors[6] = { "", "", "north", "south", "west", "east" };
	int vx, vz, cell = VCELL * 16, len = 0;
	out[0] = '\0';
	if (!village_find(x, z, &vx, &vz)) return;
	Village v;
	memset(&v, 0, sizeof(v));
	layout((int)floorf(vx / (float)cell), (int)floorf(vz / (float)cell), &v);
	len += snprintf(out + len, n - len, "well %d %d floor %d biome %d roads %d torch %d\n", v.x, v.z, v.floor, v.biome, v.nroads, v.torch);
	for (int i = 0; i < v.n && len < n - 60; i++)
		len += snprintf(out + len, n - len, "%d %s %d %d %dx%d floor %d door %s\n", i, kinds[v.b[i].kind], v.b[i].x0, v.b[i].z0,
		                v.b[i].w, v.b[i].d, v.b[i].floor, doors[v.b[i].door]);
}
