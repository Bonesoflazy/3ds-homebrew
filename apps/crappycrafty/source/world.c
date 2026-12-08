// The chunks around the player.
//
// The pool is a square of W x W chunks (W = 2 x (radius + 2) + 1) and a chunk lives in slot
// (cx mod W, cz mod W), so the square around the player never has two chunks in one slot. As the player moves,
// slots whose chunk is out of range are saved (if changed) and handed to the chunk that is now in range.
//
// A chunk goes FREE -> LOADING (worker: from the save file, else generated) -> GENERATED -> LIGHTING (worker,
// needs the 8 neighbours generated) -> LIT. Its sections are meshed (worker) once the chunk and its 8 neighbours
// are lit, out to the render radius. Jobs are handed out nearest first. While a job reads a chunk (and its
// neighbours) their busy count is up, and the pool never reuses a busy slot.
//
// Edits (world_set_block, main thread) fix the light at once, remesh the edited section on the main thread (so
// the change shows in the same frame) and queue the other sections the light reached.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include "game.h"

World world;

static Chunk* s_pool;
static int    s_W, s_reach;          // pool side; chunks kept within s_reach of the centre
static int    s_offsets[(2 * (MAX_RADIUS + 2) + 1) * (2 * (MAX_RADIUS + 2) + 1)][2];   // nearest first
static int    s_numOffsets;
static Vertex* s_mainScratch;        // for meshing edits on the main thread
#define SCRATCH_QUADS 6144

static inline int imod(int a, int m) { int r = a % m; return r < 0 ? r + m : r; }
static inline Chunk* slot(int cx, int cz) { return &s_pool[imod(cx, s_W) + imod(cz, s_W) * s_W]; }

Chunk* world_chunk(int cx, int cz)
{
	Chunk* c = slot(cx, cz);
	return (c->cx == cx && c->cz == cz && c->state >= CH_GENERATED) ? c : NULL;
}

Chunk* world_chunk_lit(int cx, int cz)
{
	Chunk* c = slot(cx, cz);
	return (c->cx == cx && c->cz == cz && c->state == CH_LIT) ? c : NULL;
}

u8 world_block(int x, int y, int z)
{
	if (y < 0 || y >= CHUNK_H) return 0;
	Chunk* c = world_chunk(x >> 4, z >> 4);
	return c ? c->blocks[BIDX(x & 15, y, z & 15)] : 0;
}

u8 world_meta(int x, int y, int z)
{
	if (y < 0 || y >= CHUNK_H) return 0;
	Chunk* c = world_chunk(x >> 4, z >> 4);
	return c ? c->meta[BIDX(x & 15, y, z & 15)] : 0;
}

u8 world_light(int x, int y, int z)
{
	if (y >= CHUNK_H) return 0xF0;
	if (y < 0) return 0;
	Chunk* c = world_chunk_lit(x >> 4, z >> 4);
	return c ? c->light[BIDX(x & 15, y, z & 15)] : 0xF0;
}

bool world_ready_at(int x, int z)
{
	int cx = x >> 4, cz = z >> 4;
	for (int dx = -1; dx <= 1; dx++)
		for (int dz = -1; dz <= 1; dz++)
			if (!world_chunk_lit(cx + dx, cz + dz)) return false;
	return true;
}

static void free_meshes(Chunk* c)
{
	for (int s = 0; s < SECTIONS; s++) render_free_section(&c->sec[s]);
}

bool world_init(const char* name, u32 seed_if_new, char* err, size_t errlen)
{
	memset(&world, 0, sizeof(world));
	fluid_clear();
	snprintf(world.name, sizeof(world.name), "%s", name);
	snprintf(world.path, sizeof(world.path), "sdmc:/3ds/crappycrafty/worlds/%s", name);
	world.radius = settings.radius < 2 ? 2 : settings.radius > MAX_RADIUS ? MAX_RADIUS : settings.radius;
	world.seed = seed_if_new;
	if (!load_level()) {            // a new world
		world.seed = seed_if_new;
		world.time = 1000;           // morning
	}
	gen_init(world.seed);

	s_reach = world.radius + 2;
	s_W = 2 * s_reach + 1;
	s_pool = calloc(s_W * s_W, sizeof(Chunk));
	s_mainScratch = malloc(sizeof(Vertex) * 4 * SCRATCH_QUADS * 3);
	if (!s_pool || !s_mainScratch) { snprintf(err, errlen, "Not enough memory for %d x %d chunks", s_W, s_W); return false; }
	for (int i = 0; i < s_W * s_W; i++) { s_pool[i].cx = INT_MIN; s_pool[i].cz = INT_MIN; }

	s_numOffsets = 0;
	for (int dx = -s_reach; dx <= s_reach; dx++)
		for (int dz = -s_reach; dz <= s_reach; dz++) { s_offsets[s_numOffsets][0] = dx; s_offsets[s_numOffsets][1] = dz; s_numOffsets++; }
	for (int i = 1; i < s_numOffsets; i++) {      // insertion sort by distance
		int a = s_offsets[i][0], b = s_offsets[i][1], d = a * a + b * b, j = i - 1;
		while (j >= 0 && s_offsets[j][0] * s_offsets[j][0] + s_offsets[j][1] * s_offsets[j][1] > d) {
			s_offsets[j + 1][0] = s_offsets[j][0]; s_offsets[j + 1][1] = s_offsets[j][1]; j--;
		}
		s_offsets[j + 1][0] = a; s_offsets[j + 1][1] = b;
	}
	return true;
}

void world_save_all(void)
{
	for (int i = 0; i < s_W * s_W; i++) {
		Chunk* c = &s_pool[i];
		if (c->state >= CH_GENERATED && c->modified) { save_chunk(c); c->modified = false; }
	}
	save_level();
}

void world_shutdown(void)
{
	// The worker must finish first (it may be reading chunks), then everything changed is written.
	worker_stop();
	Job j;
	while (worker_pop(&j)) if (j.type == JOB_MESH) free(j.verts);
	world_save_all();
	save_stop();
	for (int i = 0; i < s_W * s_W; i++) free_meshes(&s_pool[i]);
	free(s_pool); s_pool = NULL;
	free(s_mainScratch); s_mainScratch = NULL;
}

// ---- marking sections for remeshing -----------------------------------------------------------------
void world_mark_dirty(int x0, int y0, int z0, int x1, int y1, int z1)
{
	if (y0 < 0) y0 = 0;
	if (y1 > CHUNK_H - 1) y1 = CHUNK_H - 1;
	for (int cx = x0 >> 4; cx <= x1 >> 4; cx++)
		for (int cz = z0 >> 4; cz <= z1 >> 4; cz++) {
			Chunk* c = world_chunk(cx, cz);
			if (!c) continue;
			for (int s = y0 >> 4; s <= y1 >> 4; s++) c->sec[s].want++;
		}
}

static void busy_area(Chunk* c, int delta)
{
	for (int dx = -1; dx <= 1; dx++)
		for (int dz = -1; dz <= 1; dz++) {
			Chunk* n = slot(c->cx + dx, c->cz + dz);
			if (n->cx == c->cx + dx && n->cz == c->cz + dz) n->busy += delta;
		}
}

static bool neighbours_at_least(Chunk* c, int state)
{
	for (int dx = -1; dx <= 1; dx++)
		for (int dz = -1; dz <= 1; dz++) {
			Chunk* n = slot(c->cx + dx, c->cz + dz);
			if (n->cx != c->cx + dx || n->cz != c->cz + dz || n->state < state) return false;
		}
	return true;
}

// Meshes one section right now on the main thread (edits). Call after C3D_FrameBegin.
static void mesh_now(Chunk* c, int sy)
{
	MeshOut out;
	mesh_section(c, sy, &out, s_mainScratch, SCRATCH_QUADS);
	Job j = { .type = JOB_MESH, .c = c, .sy = sy, .version = c->sec[sy].want };
	memcpy(j.conn, out.conn, 6);
	int total = out.quads[0] + out.quads[1] + out.quads[2];
	j.verts = total ? malloc(sizeof(Vertex) * 4 * total) : NULL;
	if (total && !j.verts) return;                // out of memory: the worker will try later
	Vertex* w = j.verts;
	for (int p = 0; p < 3; p++) {
		j.quads[p] = out.quads[p];
		if (out.quads[p]) { memcpy(w, out.v[p], sizeof(Vertex) * 4 * out.quads[p]); w += 4 * out.quads[p]; }
	}
	render_upload(&c->sec[sy], &j);
	c->sec[sy].have = j.version;
	free(j.verts);
}

static void set_block(int x, int y, int z, u8 id, u8 meta, bool now)
{
	if (y < 0 || y >= CHUNK_H) return;
	Chunk* c = world_chunk_lit(x >> 4, z >> 4);
	if (!c) return;
	int i = BIDX(x & 15, y, z & 15);
	u8 old = c->blocks[i];
	if (old == id && c->meta[i] == meta) return;
	c->blocks[i] = id;
	c->meta[i] = meta;
	c->modified = true;
	map_block_changed(x, z);

	int b0[3], b1[3];
	light_block_changed(x, y, z, b0, b1);
	// The edited block's neighbours always change (faces appear or go); the light may reach further.
	world_mark_dirty(x - 1, y - 1, z - 1, x + 1, y + 1, z + 1);
	if (b0[0] <= b1[0]) world_mark_dirty(b0[0], b0[1], b0[2], b1[0], b1[1], b1[2]);
	fluid_changed(x, y, z);
	// Remesh the sections touching the edited block now (up to 8 when it sits on a corner), so it shows this frame.
	Section* done[8];
	int ndone = 0;
	for (int dx = -1; dx <= 1; dx++)
		for (int dz = -1; dz <= 1; dz++)
			for (int dy = -1; dy <= 1; dy++) {
				int xx = x + dx, yy = y + dy, zz = z + dz;
				if (yy < 0 || yy >= CHUNK_H) continue;
				Chunk* n = world_chunk_lit(xx >> 4, zz >> 4);
				if (!n || !neighbours_at_least(n, CH_LIT)) continue;
				Section* s = &n->sec[yy >> 4];
				bool seen = false;
				for (int k = 0; k < ndone; k++) if (done[k] == s) seen = true;
				if (seen || ndone == 8) continue;
				done[ndone++] = s;
				if (now && s->have != s->want) mesh_now(n, yy >> 4);   // soft: the worker remeshes them
			}

	// Plants and torches fall when what they stand on goes (not a torch hanging on a wall there).
	if (y + 1 < CHUNK_H && blocks[id].solid == false) {
		u8 up = world_block(x, y + 1, z);
		if (blocks[up].needs_ground && !(up == B_TORCH && world_meta(x, y + 1, z) >= FACE_NORTH)) world_set_block(x, y + 1, z, 0, 0);
	}
}

void world_set_block(int x, int y, int z, u8 id, u8 meta) { set_block(x, y, z, id, meta, true); }
void world_set_block_soft(int x, int y, int z, u8 id, u8 meta) { set_block(x, y, z, id, meta, false); }

// ---- every frame ------------------------------------------------------------------------------------
static void finish_job(Job* j)
{
	Chunk* c = j->c;
	switch (j->type) {
	case JOB_LOAD:
		c->busy--;
		c->state = CH_GENERATED;
		c->modified = false;
		break;
	case JOB_LIGHT:
		busy_area(c, -1);
		c->state = CH_LIT;
		for (int s = 0; s < SECTIONS; s++) { c->sec[s].want++; }
		break;
	case JOB_MESH: {
		busy_area(c, -1);
		Section* s = &c->sec[j->sy];
		s->queued = false;
		if (j->version >= s->have && c->state == CH_LIT) {
			render_upload(s, j);
			s->have = j->version;
		}
		free(j->verts);
		break;
	}
	}
}

void world_update(float px, float pz)
{
	Job j;
	while (worker_pop(&j)) finish_job(&j);

	int pcx = (int)floorf(px) >> 4, pcz = (int)floorf(pz) >> 4;
	world.center_cx = pcx; world.center_cz = pcz;

	// Hand slots to the chunks now in range.
	for (int dx = -s_reach; dx <= s_reach; dx++)
		for (int dz = -s_reach; dz <= s_reach; dz++) {
			int cx = pcx + dx, cz = pcz + dz;
			Chunk* c = slot(cx, cz);
			if (c->cx == cx && c->cz == cz) continue;
			if (c->busy > 0 || c->state == CH_LOADING || c->state == CH_LIGHTING) continue;   // a job still has it
			if (c->state >= CH_GENERATED && c->modified) save_chunk(c);
			free_meshes(c);
			memset(c->sec, 0, sizeof(c->sec));
			c->cx = cx; c->cz = cz;
			c->state = CH_FREE;
			c->modified = false;
		}

	// Hand out jobs, nearest first, while the queue has room.
	const int R = world.radius;
	for (int i = 0; i < s_numOffsets; i++) {
		int dx = s_offsets[i][0], dz = s_offsets[i][1];
		int ring = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
		Chunk* c = slot(pcx + dx, pcz + dz);
		if (c->cx != pcx + dx || c->cz != pcz + dz) continue;
		if (c->state == CH_FREE) {
			Job nj = { .type = JOB_LOAD, .c = c };
			c->busy++;
			c->state = CH_LOADING;
			if (!worker_push(&nj)) { c->busy--; c->state = CH_FREE; return; }
		} else if (c->state == CH_GENERATED && ring <= R + 1 && neighbours_at_least(c, CH_GENERATED)) {
			Job nj = { .type = JOB_LIGHT, .c = c };
			busy_area(c, 1);
			c->state = CH_LIGHTING;
			if (!worker_push(&nj)) { busy_area(c, -1); c->state = CH_GENERATED; return; }
		} else if (c->state == CH_LIT && ring <= R && neighbours_at_least(c, CH_LIT)) {
			for (int s = 0; s < SECTIONS; s++) {
				Section* sec = &c->sec[s];
				if (sec->queued || sec->have == sec->want) continue;
				Job nj = { .type = JOB_MESH, .c = c, .sy = s, .version = sec->want };
				busy_area(c, 1);
				sec->queued = true;
				if (!worker_push(&nj)) { busy_area(c, -1); sec->queued = false; return; }
			}
		}
	}
}

int world_stats(int* loaded, int* lit, int* meshed, int* queued)
{
	int l = 0, t = 0, m = 0, q = 0;
	for (int i = 0; i < s_W * s_W; i++) {
		Chunk* c = &s_pool[i];
		if (c->state >= CH_GENERATED) l++;
		if (c->state == CH_LIT) t++;
		bool all = c->state == CH_LIT;
		for (int s = 0; s < SECTIONS && all; s++) if (c->sec[s].have == 0) all = false;
		if (all) m++;
	}
	q = worker_pending();
	if (loaded) *loaded = l;
	if (lit) *lit = t;
	if (meshed) *meshed = m;
	if (queued) *queued = q;
	return s_W * s_W;
}

// Every slot, for the renderer.
Chunk* world_pool(int* count) { *count = s_W * s_W; return s_pool; }
