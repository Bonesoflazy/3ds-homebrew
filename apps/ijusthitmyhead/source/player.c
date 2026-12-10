// Moving around a dream: tank-style walking (like the old first-person games), sidestepping, stepping up low
// ledges, falling off high ones, bumping into objects, and touching things that lead to other dreams.
#include <math.h>
#include <stdlib.h>
#include "game.h"

#define WALK_SPEED   2.2f    // tiles per second
#define RUN_SPEED    4.0f
#define TURN_SPEED   2.4f    // radians per second
#define PITCH_SPEED  1.5f    // looking up and down (X / B), radians per second
#define PITCH_MAX    1.05f   // how far up or down you can look (60 degrees)
#define RADIUS       0.2f    // how close you can get to a wall
#define STEP_UP      0.4f    // highest ledge you can walk up
#define HEADROOM     1.0f    // you can't walk under a ceiling lower than this
#define GRAVITY      12.0f
#define STEP_EASE    10.0f   // how fast the camera catches up after stepping up
#define PAD_DEAD     18      // circle pad dead zone (out of about 156)
#define TOUCH_REACH  0.08f   // an object counts as touched this much before you'd bump it

static int s_touched;        // tile kind with links touched during this update, or -1

// The objects that could touch someone at (x, z), in the order of d->objects (row by row). An object stands on its
// cell's centre and reaches at most 0.45 + RADIUS + TOUCH_REACH (under 1) from it, so only the 3 x 3 cells around
// you can hold one; looking only there (Dream.obj_at) instead of at every object keeps a dream with a thousand trees
// cheap (the user's Orchard, 2026-12-09).
static int near_objects(const Dream* d, float x, float z, const Object* out[9])
{
	int n = 0, cx = (int)floorf(x), cz = (int)floorf(z);
	for (int j = cz - 1; j <= cz + 1; j++)
		for (int i = cx - 1; i <= cx + 1; i++)
			if (i >= 0 && j >= 0 && i < d->w && j < d->h && d->obj_at[j][i])
				out[n++] = &d->objects[d->obj_at[j][i] - 1];
	return n;
}

static void touch(const Dream* d, int tile)
{
	if (s_touched < 0 && tile >= 0 && d->tiles[tile].num_links > 0) s_touched = tile;
}

// A thing (things.c) in the way of someone standing at height y: its picture or model reaches between the feet
// and the head (a thing flying overhead, or hovering above your head, doesn't block or count as touched).
static bool thing_level(const Thing* t, float y)
{
	float bottom = t->y + t->lift, top = bottom + t->h * t->scale;
	return bottom < y + HEADROOM && top > y + 0.05f;
}
static void touch_thing(const Dream* d, const Thing* t)
{
	if (s_touched < 0 && d->thing_defs[t->def].num_links > 0) s_touched = THING_TOUCHED + t->def;
}

static bool cell_ok(const Dream* d, int cx, int cz, float y)
{
	const TileDef* t = dream_tile(d, cx, cz);
	if (!t) return d->fall_edges;   // empty: a wall of nothing, or (edges = fall) somewhere to fall
	bool ok = true;
	float h = dream_floor(d, cx, cz);   // a walk_through cell's floor is its neighbours'
	if (h > y + STEP_UP + 0.001f) ok = false;
	if (t->has_ceiling) {
		float floor = h > y ? h : y;
		if (t->ceiling - floor < HEADROOM) ok = false;
	}
	if (!ok) touch(d, d->cells[cz][cx]);   // bumped a wall that leads somewhere
	return ok;
}

// Every cell the player's square footprint touches must be walkable (walls, steps, roofs).
static bool can_stand(const Dream* d, float x, float z, float y)
{
	int x0 = (int)floorf(x - RADIUS), x1 = (int)floorf(x + RADIUS);
	int z0 = (int)floorf(z - RADIUS), z1 = (int)floorf(z + RADIUS);
	bool ok = true;
	for (int cz = z0; cz <= z1; cz++)
		for (int cx = x0; cx <= x1; cx++)
			if (!cell_ok(d, cx, cz, y)) ok = false;
	return ok;
}

// Solid objects and things don't stop you: they push you out sideways, so you slide around them (the user got
// caught on a table's corner, 2026-12-08, when they stopped you dead like walls). Pictures are circles (radius r);
// a model is its outline from above, a rectangle turned with it.
static bool circle_out(float* x, float* z, float cx, float cz, float r)
{
	float dx = *x - cx, dz = *z - cz, d2 = dx * dx + dz * dz;
	if (d2 >= r * r) return false;
	float dist = sqrtf(d2);
	if (dist < 1e-4f) { dx = 0.0f; dz = 1.0f; dist = 1.0f; }   // dead centre: out to the south
	*x = cx + dx / dist * (r + 1e-3f);
	*z = cz + dz / dist * (r + 1e-3f);
	return true;
}
// (x, z) in a model thing's own frame (render.c turns the model by -yaw), and the nearest point of its outline.
static void box_local(const Thing* t, float x, float z, float* lx, float* lz, float* qx, float* qz, float f[4])
{
	float s = sinf(t->yaw), c = cosf(t->yaw), dx = x - t->x, dz = z - t->z;
	*lx = dx * c + dz * s;
	*lz = -dx * s + dz * c;
	for (int k = 0; k < 4; k++) f[k] = t->foot[k] * t->scale;
	*qx = fminf(fmaxf(*lx, f[0]), f[1]);
	*qz = fminf(fmaxf(*lz, f[2]), f[3]);
}
// How far (x, z) is from a model thing's outline (0 inside it).
static float box_gap(const Thing* t, float x, float z)
{
	float lx, lz, qx, qz, f[4];
	box_local(t, x, z, &lx, &lz, &qx, &qz, f);
	return sqrtf((lx - qx) * (lx - qx) + (lz - qz) * (lz - qz));
}
static bool box_out(const Thing* t, float* x, float* z)
{
	float lx, lz, qx, qz, f[4];
	box_local(t, *x, *z, &lx, &lz, &qx, &qz, f);
	float ex = lx - qx, ez = lz - qz, d2 = ex * ex + ez * ez;
	if (d2 >= RADIUS * RADIUS) return false;
	if (d2 > 1e-8f) {
		float dist = sqrtf(d2);
		lx = qx + ex / dist * (RADIUS + 1e-3f);
		lz = qz + ez / dist * (RADIUS + 1e-3f);
	} else {   // inside it (it turned or grew onto you): out through the nearest side
		float out[4] = { lx - f[0], f[1] - lx, lz - f[2], f[3] - lz };
		int m = 0;
		for (int k = 1; k < 4; k++) if (out[k] < out[m]) m = k;
		if (m == 0) lx = f[0] - RADIUS - 1e-3f;
		else if (m == 1) lx = f[1] + RADIUS + 1e-3f;
		else if (m == 2) lz = f[2] - RADIUS - 1e-3f;
		else lz = f[3] + RADIUS + 1e-3f;
	}
	float s = sinf(t->yaw), c = cosf(t->yaw);
	*x = t->x + lx * c - lz * s;
	*z = t->z + lx * s + lz * c;
	return true;
}
static bool thing_solid(const Dream* d, const Thing* t, float y)
{
	const ThingDef* k = &d->thing_defs[t->def];
	return !k->ghost && k->shy <= 0.0f && t->scale >= 0.02f && thing_level(t, y);
}
// Pushes (x, z) out of every solid object and thing it overlaps, touching what pushed it (links fire on a bump).
static void push_out(const Dream* d, float* x, float* z, float y)
{
	for (int pass = 0; pass < 3; pass++) {
		bool moved = false;
		const Object* near[9];
		int n = near_objects(d, *x, *z, near);
		for (int i = 0; i < n; i++) {
			const Object* o = near[i];
			if (d->tiles[o->tile].ghost || d->tiles[o->tile].shy > 0.0f) continue;   // shy ones vanish when you come close
			if (circle_out(x, z, o->x, o->z, o->r + RADIUS)) { touch(d, o->tile); moved = true; }
		}
		for (int i = 0; i < d->num_things; i++) {
			const Thing* t = &d->things[i];
			if (!thing_solid(d, t, y)) continue;
			if (t->boxed ? box_out(t, x, z) : circle_out(x, z, t->x, t->z, t->r + RADIUS)) { touch_thing(d, t); moved = true; }
		}
		if (!moved) break;
	}
}
// Goes to (x, z), pushed out of solid things, if the walls let you stand there.
static void try_move(const Dream* d, Player* p, float x, float z)
{
	push_out(d, &x, &z, p->y);
	if (can_stand(d, x, z, p->y)) { p->x = x; p->z = z; }
}

// The highest floor under the footprint.
static float ground(const Dream* d, float x, float z)
{
	int x0 = (int)floorf(x - RADIUS), x1 = (int)floorf(x + RADIUS);
	int z0 = (int)floorf(z - RADIUS), z1 = (int)floorf(z + RADIUS);
	float g = -1e9f;
	for (int cz = z0; cz <= z1; cz++)
		for (int cx = x0; cx <= x1; cx++) {
			if (dream_tile(d, cx, cz) && dream_floor(d, cx, cz) > g) g = dream_floor(d, cx, cz);
		}
	if (g > -1e8f) return g;
	return d->fall_edges ? -1e9f : d->bottom;   // over nothing: fall forever (the day ends first)
}

void player_spawn(Player* p, const Dream* d, bool night_start)
{
	bool start = night_start && d->num_starts > 0;
	const u8 (*cells)[2] = start ? d->starts : d->spawns;
	int n = start ? d->num_starts : d->num_spawns;
	int i = n > 1 ? rand() % n : 0;
	p->x = cells[i][0] + 0.5f;
	p->z = cells[i][1] + 0.5f;
	p->yaw = d->spawn_yaw;
	p->pitch = 0.0f;   // every arrival looks level
	const TileDef* t = dream_tile(d, (int)p->x, (int)p->z);
	p->y = p->cam_y = t ? dream_floor(d, (int)p->x, (int)p->z) : 0.0f;
	p->vy = 0.0f;
	p->bob = p->bob_amt = 0.0f;
	p->effort = 0.0f;
}

int player_update(Player* p, const Dream* d, u32 held, circlePosition pad, float dt)
{
	s_touched = -1;

	float fwd = 0.0f, turn = 0.0f, side = 0.0f;
	if (abs(pad.dy) > PAD_DEAD) fwd  = pad.dy / 156.0f;
	if (abs(pad.dx) > PAD_DEAD) turn = pad.dx / 156.0f;
	if (held & KEY_DUP)    fwd  =  1.0f;
	if (held & KEY_DDOWN)  fwd  = -1.0f;
	if (held & KEY_DLEFT)  turn = -1.0f;
	if (held & KEY_DRIGHT) turn =  1.0f;
	if (held & KEY_L)      side -= 1.0f;
	if (held & KEY_R)      side += 1.0f;
	if (fwd > 1.0f) fwd = 1.0f;
	if (fwd < -1.0f) fwd = -1.0f;
	if (turn > 1.0f) turn = 1.0f;
	if (turn < -1.0f) turn = -1.0f;

	// X looks up, B looks down (the user's request, 2026-12-08); A runs.
	if (held & KEY_X) p->pitch += PITCH_SPEED * dt;
	if (held & KEY_B) p->pitch -= PITCH_SPEED * dt;
	if (p->pitch > PITCH_MAX) p->pitch = PITCH_MAX;
	if (p->pitch < -PITCH_MAX) p->pitch = -PITCH_MAX;

	p->yaw += turn * TURN_SPEED * dt;
	if (p->yaw > (float)M_PI)  p->yaw -= 2 * (float)M_PI;
	if (p->yaw < -(float)M_PI) p->yaw += 2 * (float)M_PI;

	// Forward is (sin yaw, -cos yaw); right is (cos yaw, sin yaw). Diagonals aren't faster.
	float len = sqrtf(fwd * fwd + side * side);
	if (len > 1.0f) { fwd /= len; side /= len; len = 1.0f; }
	float speed = (held & KEY_A) ? RUN_SPEED : WALK_SPEED;
	p->effort = len * ((held & KEY_A) ? 2.0f : 1.0f);
	float s = sinf(p->yaw), c = cosf(p->yaw);
	float dx = (s * fwd + c * side) * speed * dt;
	float dz = (-c * fwd + s * side) * speed * dt;

	// One axis at a time, so you slide along walls instead of sticking; solid things push you aside (push_out).
	// First out of anything that moved, turned or grew onto you while you stood still.
	try_move(d, p, p->x, p->z);
	if (dx != 0.0f) try_move(d, p, p->x + dx, p->z);
	if (dz != 0.0f) try_move(d, p, p->x, p->z + dz);

	// Touching without bumping: ghost objects you walk through, objects you're right up against, and floors
	// without an object that lead somewhere, once your feet are on them (not while falling past or above them:
	// the pier's water, 5 below, leads to "wake" when you land on it).
	const Object* near[9];
	int n = near_objects(d, p->x, p->z, near);
	for (int i = 0; i < n; i++) {
		const Object* o = near[i];
		float ox = p->x - o->x, oz = p->z - o->z, r = o->r + RADIUS + TOUCH_REACH;
		if (ox * ox + oz * oz < r * r) touch(d, o->tile);
	}
	for (int i = 0; i < d->num_things; i++) {
		const Thing* t = &d->things[i];
		if (t->scale < 0.02f || !thing_level(t, p->y)) continue;
		float ox = p->x - t->x, oz = p->z - t->z, r = t->r + RADIUS + TOUCH_REACH;
		if (t->boxed ? box_gap(t, p->x, p->z) < RADIUS + TOUCH_REACH : ox * ox + oz * oz < r * r) touch_thing(d, t);
	}
	int cx = (int)floorf(p->x), cz = (int)floorf(p->z);
	const TileDef* under = dream_tile(d, cx, cz);
	// Standing on it, or walking inside a walk_through one, takes you where it leads.
	if (under && under->object < 0 && p->y <= dream_floor(d, cx, cz) + 0.05f) touch(d, d->cells[cz][cx]);

	float g = ground(d, p->x, p->z);
	if (p->y > g + 0.001f) {
		p->vy -= GRAVITY * dt;
		p->y += p->vy * dt;
		if (p->y < g) { p->y = g; p->vy = 0.0f; }
		p->cam_y = p->y;                 // falling: the camera follows exactly
	} else {
		p->y = g;
		p->vy = 0.0f;
	}
	if (p->cam_y < p->y) {               // stepped up: ease the camera up
		p->cam_y += (p->y - p->cam_y) * fminf(1.0f, STEP_EASE * dt);
		if (p->y - p->cam_y < 0.002f) p->cam_y = p->y;
	} else {
		p->cam_y = p->y;
	}

	// Head bob while walking.
	float target = len > 0.05f ? 1.0f : 0.0f;
	p->bob_amt += (target - p->bob_amt) * fminf(1.0f, 6.0f * dt);
	p->bob += dt * speed * 4.0f * (len > 0.05f ? 1.0f : 0.0f);
	return s_touched;
}
