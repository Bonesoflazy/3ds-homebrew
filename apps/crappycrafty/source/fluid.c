// Flowing water and lava (the original plan's "later" list; the user asked for all of it, 2026-12-07).
//
// A liquid block's meta: bits 0-2 its level (0 = a source, 1-7 = flowing, further from the source), bit 3 "falling"
// (liquid above it pours down into it: drawn full height, and it spreads like a source when it lands). World
// generation makes only sources, which sit still until something next to them changes: world_set_block calls
// fluid_changed, which schedules the liquids there for an update a few ticks later (water every 5 ticks, lava 30, as
// in the old games). An update:
//   - lava touching water hardens: a lava source into cinderstone, flowing lava into rubble (with a fizz);
//   - a flowing block recomputes its level from its neighbours (one more than the lowest beside it, lava two more;
//     falling if the same liquid is above) and dries up past 7; water between two sources, on ground, becomes a
//     source itself (so a 2 x 1 pool refills a bucket-less dig);
//   - then it spreads: down if it can (only down, unless it's a source), otherwise sideways toward the nearest place
//     within 4 blocks where it could fall (all ways if there is none). Water washes plants and torches away (they
//     drop); lava burns them. Lava poured onto water makes stone.
// Changes go through world_set_block_soft: the sections are queued for the worker to remesh, not remeshed on the
// spot, since a flood changes many blocks at once. Pending updates aren't saved; reloaded liquids sit still until
// something next to them changes again.
#include <string.h>
#include <stdlib.h>
#include "game.h"

#define RING    4096             // waiting updates per liquid (a power of two)
#define HASH    16384            // the set of waiting places (a power of two, 2x both rings)
#define BUDGET  96               // updates per tick at most

// Each liquid waits a fixed time, so its updates are due in the order they were made: one ring each. A hash set
// (linear probing, backward-shift deletion) keeps a place from waiting twice.
typedef struct { int x, y, z; s64 due; } Pending;
typedef struct { Pending q[RING]; int head, n; } Ring;
typedef struct { int x, y, z; bool used; } Slot;
static Ring s_ring[2];           // 0 water, 1 lava
static Slot s_set[HASH];
static const int s_side[4][2] = { {0,-1}, {0,1}, {-1,0}, {1,0} };   // north, south, west, east

static bool is_liquid(u8 b) { return blocks[b].shape == SHAPE_LIQUID; }

static u32 hash_pos(int x, int y, int z) { return ((u32)x * 73856093u ^ (u32)y * 19349663u ^ (u32)z * 83492791u) & (HASH - 1); }

static bool set_add(int x, int y, int z)          // false if it was there already (or the set is full)
{
	u32 h = hash_pos(x, y, z);
	for (int k = 0; k < HASH; k++, h = (h + 1) & (HASH - 1)) {
		Slot* s = &s_set[h];
		if (!s->used) { *s = (Slot){ x, y, z, true }; return true; }
		if (s->x == x && s->y == y && s->z == z) return false;
	}
	return false;
}

static void set_remove(int x, int y, int z)
{
	u32 h = hash_pos(x, y, z);
	while (s_set[h].used && !(s_set[h].x == x && s_set[h].y == y && s_set[h].z == z)) h = (h + 1) & (HASH - 1);
	if (!s_set[h].used) return;
	u32 hole = h;
	for (u32 j = (h + 1) & (HASH - 1); s_set[j].used; j = (j + 1) & (HASH - 1)) {
		u32 home = hash_pos(s_set[j].x, s_set[j].y, s_set[j].z);
		// Move it back into the hole unless its home lies after the hole (cyclically, up to j).
		bool stays = hole <= j ? (home > hole && home <= j) : (home > hole || home <= j);
		if (!stays) { s_set[hole] = s_set[j]; hole = j; }
	}
	s_set[hole].used = false;
}

void fluid_schedule(int x, int y, int z)
{
	if (y < 0 || y >= CHUNK_H) return;
	u8 b = world_block(x, y, z);
	if (!is_liquid(b)) return;
	Ring* r = &s_ring[b == B_LAVA];
	if (r->n >= RING || !set_add(x, y, z)) return;
	r->q[(r->head + r->n++) & (RING - 1)] = (Pending){ x, y, z, world.time + (b == B_LAVA ? 30 : 5) };
}

void fluid_changed(int x, int y, int z)
{
	fluid_schedule(x, y, z);
	fluid_schedule(x, y + 1, z);
	fluid_schedule(x, y - 1, z);
	for (int s = 0; s < 4; s++) fluid_schedule(x + s_side[s][0], y, z + s_side[s][1]);
}

void fluid_clear(void) { memset(s_ring, 0, sizeof(s_ring)); memset(s_set, 0, sizeof(s_set)); }
int  fluid_pending(void) { return s_ring[0].n + s_ring[1].n; }

// Can liquid `id` move into (x, y, z) (with level m)? Air, plants, torches, or the same liquid that's lower.
static bool open_for(u8 id, int x, int y, int z, int m)
{
	if (y < 0 || y >= CHUNK_H || !world_chunk_lit(x >> 4, z >> 4)) return false;   // not into unloaded land
	u8 b = world_block(x, y, z);
	if (b == 0) return true;
	if (b == id) {
		u8 bm = world_meta(x, y, z);
		if ((bm & 7) == 0 && !(bm & 8)) return false;                   // a source stays
		if (m & 8) return !(bm & 8);
		return !(bm & 8) && (bm & 7) > m;
	}
	if (is_liquid(b)) return true;                                     // the other liquid: they react
	const BlockDef* d = &blocks[b];
	return !d->solid && (d->replaceable || d->needs_ground);
}

static void put(u8 id, int x, int y, int z, int m)
{
	u8 b = world_block(x, y, z);
	if (b && b != id && is_liquid(b)) {
		// Lava flowing into water makes stone; water flowing into lava hardens the lava.
		if (id == B_LAVA) world_set_block_soft(x, y, z, B_STONE, 0);
		else {
			u8 lm = world_meta(x, y, z);
			world_set_block_soft(x, y, z, (lm & 7) == 0 && !(lm & 8) ? B_CINDERSTONE : B_RUBBLE, 0);
		}
		audio_fx_at(FX_FIZZ, 0.6f, x + 0.5f, y + 0.5f, z + 0.5f);
		return;
	}
	if (b && b != id) {                                                // washed away (water) or burnt (lava)
		const BlockDef* d = &blocks[b];
		if (id == B_WATER && !d->replaceable && strcmp(d->drop, "none")) {
			int drop = d->drop[0] ? item_by_name(d->drop) : b;
			if (drop > 0) ents_drop_block(x, y, z, stack_of(drop, 1));
		}
	}
	world_set_block_soft(x, y, z, id, (u8)m);
}

// How far (in blocks, 1-4) from (x, y, z) liquid could next fall, going sideways; 99 if not within reach.
static int drop_distance(u8 id, int x, int y, int z, int from, int depth, int reach)
{
	if (open_for(id, x, y - 1, z, 8)) return depth;
	if (depth >= reach) return 99;
	int best = 99;
	for (int s = 0; s < 4; s++) {
		if (s == (from ^ 1)) continue;                                 // not straight back
		int nx = x + s_side[s][0], nz = z + s_side[s][1];
		u8 b = world_block(nx, y, nz);
		if (b != 0 && (blocks[b].solid || (b == id && !(world_meta(nx, y, nz) & 15)))) continue;
		int d = drop_distance(id, nx, y, nz, s, depth + 1, reach);
		if (d < best) best = d;
	}
	return best;
}

static void update(int x, int y, int z)
{
	u8 id = world_block(x, y, z);
	if (!is_liquid(id)) return;
	bool lava = id == B_LAVA;
	int step = lava ? 2 : 1;
	u8 m = world_meta(x, y, z);

	// Lava touching water hardens.
	if (lava) {
		bool wet = world_block(x, y + 1, z) == B_WATER;
		for (int s = 0; s < 4 && !wet; s++) wet = world_block(x + s_side[s][0], y, z + s_side[s][1]) == B_WATER;
		if (wet) {
			world_set_block_soft(x, y, z, (m & 15) == 0 ? B_CINDERSTONE : B_RUBBLE, 0);
			audio_fx_at(FX_FIZZ, 0.7f, x + 0.5f, y + 0.5f, z + 0.5f);
			return;
		}
	}

	// A flowing block follows its neighbours.
	if (m & 15) {
		int nm;
		if (world_block(x, y + 1, z) == id) nm = 8;
		else {
			int best = 99, sources = 0;
			for (int s = 0; s < 4; s++) {
				int nx = x + s_side[s][0], nz = z + s_side[s][1];
				if (world_block(nx, y, nz) != id) continue;
				u8 o = world_meta(nx, y, nz);
				int lv = (o & 8) ? 0 : (o & 7);
				if ((o & 15) == 0) sources++;
				if (lv + step < best) best = lv + step;
			}
			u8 below = world_block(x, y - 1, z);
			if (!lava && sources >= 2 && (blocks[below].solid || (below == id && (world_meta(x, y - 1, z) & 15) == 0))) nm = 0;
			else nm = best > 7 ? -1 : best;
		}
		if (nm < 0) { world_set_block_soft(x, y, z, 0, 0); return; }
		if (nm != m) { world_set_block_soft(x, y, z, id, (u8)nm); m = (u8)nm; }
	}

	// Spreading: down first; flowing liquid that can fall, or rests on more of itself, goes no further.
	if (open_for(id, x, y - 1, z, 8)) {
		put(id, x, y - 1, z, 8);
		if (m & 15) return;
	} else if ((m & 15) && world_block(x, y - 1, z) == id) return;
	int base = (m & 8) ? 0 : (m & 7), next = base + step;
	if (next > 7) return;
	int dist[4], best = 99;
	for (int s = 0; s < 4; s++) {
		int nx = x + s_side[s][0], nz = z + s_side[s][1];
		dist[s] = 100;
		if (!open_for(id, nx, y, nz, next)) continue;
		dist[s] = drop_distance(id, nx, y, nz, s, 1, lava ? 2 : 4);
		if (dist[s] < best) best = dist[s];
	}
	for (int s = 0; s < 4; s++)
		if (dist[s] < 100 && (dist[s] == best || best == 99))
			put(id, x + s_side[s][0], y, z + s_side[s][1], next);
}

// Every game tick: the updates that are due (at most BUDGET; the rest wait a tick).
void fluid_tick(void)
{
	int done = 0;
	for (int l = 0; l < 2; l++) {
		Ring* r = &s_ring[l];
		while (r->n && done < BUDGET && r->q[r->head].due <= world.time) {
			Pending p = r->q[r->head];
			r->head = (r->head + 1) & (RING - 1);
			r->n--;
			set_remove(p.x, p.y, p.z);                                 // first: the update may schedule it again
			if (world_chunk_lit(p.x >> 4, p.z >> 4)) update(p.x, p.y, p.z);
			done++;
		}
	}
}
