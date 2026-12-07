// Moving around a dream: tank-style walking (like the old first-person games), sidestepping, stepping up low
// ledges, falling off high ones, bumping into objects, and touching things that lead to other dreams.
#include <math.h>
#include <stdlib.h>
#include "game.h"

#define WALK_SPEED   2.2f    // tiles per second
#define RUN_SPEED    4.0f
#define TURN_SPEED   2.4f    // radians per second
#define RADIUS       0.2f    // how close you can get to a wall
#define STEP_UP      0.4f    // highest ledge you can walk up
#define HEADROOM     1.0f    // you can't walk under a ceiling lower than this
#define GRAVITY      12.0f
#define STEP_EASE    10.0f   // how fast the camera catches up after stepping up
#define PAD_DEAD     18      // circle pad dead zone (out of about 156)
#define TOUCH_REACH  0.08f   // an object counts as touched this much before you'd bump it

static int s_touched;        // tile kind with links touched during this update, or -1

static void touch(const Dream* d, int tile)
{
	if (s_touched < 0 && tile >= 0 && d->tiles[tile].num_links > 0) s_touched = tile;
}

static bool cell_ok(const Dream* d, int cx, int cz, float y)
{
	const TileDef* t = dream_tile(d, cx, cz);
	if (!t) return d->fall_edges;   // empty: a wall of nothing, or (edges = fall) somewhere to fall
	bool ok = true;
	if (t->height > y + STEP_UP + 0.001f) ok = false;
	if (t->has_ceiling) {
		float floor = t->height > y ? t->height : y;
		if (t->ceiling - floor < HEADROOM) ok = false;
	}
	if (!ok) touch(d, d->cells[cz][cx]);   // bumped a wall that leads somewhere
	return ok;
}

// Every cell the player's square footprint touches must be walkable, and no solid object may be in the way.
static bool can_stand(const Dream* d, float x, float z, float y)
{
	int x0 = (int)floorf(x - RADIUS), x1 = (int)floorf(x + RADIUS);
	int z0 = (int)floorf(z - RADIUS), z1 = (int)floorf(z + RADIUS);
	bool ok = true;
	for (int cz = z0; cz <= z1; cz++)
		for (int cx = x0; cx <= x1; cx++)
			if (!cell_ok(d, cx, cz, y)) ok = false;
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		if (d->tiles[o->tile].ghost || d->tiles[o->tile].shy > 0.0f) continue;   // shy ones vanish when you come close
		float dx = x - o->x, dz = z - o->z, r = o->r + RADIUS;
		if (dx * dx + dz * dz < r * r) { ok = false; touch(d, o->tile); }
	}
	return ok;
}

// The highest floor under the footprint.
static float ground(const Dream* d, float x, float z)
{
	int x0 = (int)floorf(x - RADIUS), x1 = (int)floorf(x + RADIUS);
	int z0 = (int)floorf(z - RADIUS), z1 = (int)floorf(z + RADIUS);
	float g = -1e9f;
	for (int cz = z0; cz <= z1; cz++)
		for (int cx = x0; cx <= x1; cx++) {
			const TileDef* t = dream_tile(d, cx, cz);
			if (t && t->height > g) g = t->height;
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
	const TileDef* t = dream_tile(d, (int)p->x, (int)p->z);
	p->y = p->cam_y = t ? t->height : 0.0f;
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

	p->yaw += turn * TURN_SPEED * dt;
	if (p->yaw > (float)M_PI)  p->yaw -= 2 * (float)M_PI;
	if (p->yaw < -(float)M_PI) p->yaw += 2 * (float)M_PI;

	// Forward is (sin yaw, -cos yaw); right is (cos yaw, sin yaw). Diagonals aren't faster.
	float len = sqrtf(fwd * fwd + side * side);
	if (len > 1.0f) { fwd /= len; side /= len; len = 1.0f; }
	float speed = (held & KEY_B) ? RUN_SPEED : WALK_SPEED;
	p->effort = len * ((held & KEY_B) ? 2.0f : 1.0f);
	float s = sinf(p->yaw), c = cosf(p->yaw);
	float dx = (s * fwd + c * side) * speed * dt;
	float dz = (-c * fwd + s * side) * speed * dt;

	// One axis at a time, so you slide along walls instead of sticking.
	if (dx != 0.0f && can_stand(d, p->x + dx, p->z, p->y)) p->x += dx;
	if (dz != 0.0f && can_stand(d, p->x, p->z + dz, p->y)) p->z += dz;

	// Touching without bumping: ghost objects you walk through, objects you're right up against, and floors
	// without an object that lead somewhere, once your feet are on them (not while falling past or above them:
	// the pier's water, 5 below, leads to "wake" when you land on it).
	for (int i = 0; i < d->num_objects; i++) {
		const Object* o = &d->objects[i];
		float ox = p->x - o->x, oz = p->z - o->z, r = o->r + RADIUS + TOUCH_REACH;
		if (ox * ox + oz * oz < r * r) touch(d, o->tile);
	}
	int cx = (int)floorf(p->x), cz = (int)floorf(p->z);
	const TileDef* under = dream_tile(d, cx, cz);
	if (under && under->object < 0 && p->y <= under->height + 0.05f) touch(d, d->cells[cz][cx]);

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
