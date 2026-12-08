// Dropped items. They follow the old games' item physics (gravity 0.04, a bounce, ground friction 0.588),
// bob and turn while they lie there, vanish after 5 minutes, and jump into your inventory when you walk over
// them. Blocks show as little turning cubes, everything else as a picture that faces you.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define MAX_ENTS   128
#define LIFETIME   6000          // ticks (5 minutes)
#define HALF       0.125
typedef struct {
	bool   used;
	double x, y, z, px, py, pz, vx, vy, vz;
	Stack  s;
	int    age, delay;
	bool   on_ground;
	float  phase;                // where its bob starts, so a pile doesn't move in step
} ItemEnt;
static ItemEnt s_ent[MAX_ENTS];

static double frand(void) { return rand() / (double)RAND_MAX; }

void ents_clear(void) { memset(s_ent, 0, sizeof(s_ent)); }

void ents_spawn(double x, double y, double z, Stack s, double vx, double vy, double vz, int pickup_delay)
{
	if (stack_empty(&s)) return;
	ItemEnt* e = NULL;
	for (int i = 0; i < MAX_ENTS && !e; i++) if (!s_ent[i].used) e = &s_ent[i];
	if (!e) {                                      // full: replace the oldest
		e = &s_ent[0];
		for (int i = 1; i < MAX_ENTS; i++) if (s_ent[i].age > e->age) e = &s_ent[i];
	}
	memset(e, 0, sizeof(*e));
	e->used = true;
	e->x = e->px = x; e->y = e->py = y; e->z = e->pz = z;
	e->vx = vx; e->vy = vy; e->vz = vz;
	e->s = s;
	e->delay = pickup_delay;
	e->phase = (float)(frand() * 6.283);
}

void ents_drop_block(int x, int y, int z, Stack s)
{
	ents_spawn(x + 0.25 + frand() * 0.5, y + 0.25 + frand() * 0.5, z + 0.25 + frand() * 0.5, s,
	           frand() * 0.2 - 0.1, 0.2, frand() * 0.2 - 0.1, 10);
}

void ents_throw(Stack s)
{
	float eye[3];
	player_eye(1.0f, eye);
	float cp = cosf(player.pitch);
	double dx = sinf(player.yaw) * cp, dy = sinf(player.pitch), dz = -cosf(player.yaw) * cp;
	ents_spawn(eye[0], eye[1] - 0.3, eye[2], s, dx * 0.3, dy * 0.3 + 0.1, dz * 0.3, 40);
}

static bool solid_at(double x, double y, double z) { return blocks[world_block((int)floor(x), (int)floor(y), (int)floor(z))].solid; }

// Moves the item's little box by (dx, dy, dz) against solid blocks, one axis at a time.
static void move(ItemEnt* e)
{
	double d[3] = { e->vx, e->vy, e->vz };
	double* p[3] = { &e->x, &e->y, &e->z };
	e->on_ground = false;
	for (int a = 1, k = 0; k < 3; k++, a = (a + 2) % 3) {      // y, then x, then z
		if (d[a] == 0) continue;
		double lo[3] = { e->x - HALF, e->y, e->z - HALF }, hi[3] = { e->x + HALF, e->y + 2 * HALF, e->z + HALF };
		double nlo = lo[a] + d[a], nhi = hi[a] + d[a];
		lo[a] = nlo; hi[a] = nhi;
		bool hit = false;
		for (int bx = (int)floor(lo[0]); bx <= (int)floor(hi[0] - 1e-9) && !hit; bx++)
			for (int by = (int)floor(lo[1]); by <= (int)floor(hi[1] - 1e-9) && !hit; by++)
				for (int bz = (int)floor(lo[2]); bz <= (int)floor(hi[2] - 1e-9) && !hit; bz++)
					if (blocks[world_block(bx, by, bz)].solid) hit = true;
		if (!hit) { *p[a] += d[a]; continue; }
		// Blocked: move up to the face of the block it meets.
		if (a == 1) {
			if (d[1] < 0) { e->y = floor(e->y + d[1]) + 1; e->on_ground = true; }
			else e->y = floor(e->y + 2 * HALF + d[1]) - 2 * HALF - 1e-4;
			e->vy = 0;
		} else {
			double* v = a == 0 ? &e->vx : &e->vz;
			*v = 0;
		}
	}
}

void ents_tick(void)
{
	for (int i = 0; i < MAX_ENTS; i++) {
		ItemEnt* e = &s_ent[i];
		if (!e->used) continue;
		if (!world_ready_at((int)floor(e->x), (int)floor(e->z))) continue;   // unloaded ground: wait
		e->px = e->x; e->py = e->y; e->pz = e->z;
		if (++e->age >= LIFETIME) { e->used = false; continue; }
		if (e->delay > 0) e->delay--;
		// Stuck inside a block (a block placed on it): pushed up out of it.
		if (solid_at(e->x, e->y + HALF, e->z)) { e->y = floor(e->y + HALF) + 1; e->vy = 0; e->py = e->y; }
		u8 here = world_block((int)floor(e->x), (int)floor(e->y + HALF), (int)floor(e->z));
		if (here == B_WATER) { e->vy = e->vy * 0.8 + 0.01; e->vx *= 0.9; e->vz *= 0.9; }
		else if (here == B_LAVA) { e->used = false; continue; }     // burns up
		else e->vy -= 0.04;
		move(e);
		double f = e->on_ground ? 0.588 : 0.98;
		e->vx *= f; e->vz *= f; e->vy *= 0.98;
		if (e->on_ground) e->vy *= -0.5;
		// Picked up when the player stands near it.
		if (!e->delay && !player.dead && player.spawned &&
		    fabs(e->x - player.x) < 1.3 && fabs(e->z - player.z) < 1.3 && e->y > player.y - 0.8 && e->y < player.y + 2.3) {
			int left = inv_add(player.inv, INV_SLOTS, e->s);
			if (left < e->s.count) {
				hud_pickup(e->s.id, e->s.count - left);
				audio_fx(FX_POP, 0.35f, 0.8f + 0.6f * (rand() / (float)RAND_MAX));
			}
			if (!left) e->used = false;
			else e->s.count = (u8)left;
		}
	}
}

// ---- drawing --------------------------------------------------------------------------------------------
// A cube's faces, corners counter-clockwise from outside, -1..1 (scaled by the caller).
static const float cube[6][4][3] = {
	{ {-1,-1, 1}, {-1,-1,-1}, { 1,-1,-1}, { 1,-1, 1} },   // down
	{ {-1, 1,-1}, {-1, 1, 1}, { 1, 1, 1}, { 1, 1,-1} },   // up
	{ { 1,-1,-1}, {-1,-1,-1}, {-1, 1,-1}, { 1, 1,-1} },   // north (-z)
	{ {-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1} },   // south (+z)
	{ {-1,-1,-1}, {-1,-1, 1}, {-1, 1, 1}, {-1, 1,-1} },   // west (-x)
	{ { 1,-1, 1}, { 1,-1,-1}, { 1, 1,-1}, { 1, 1, 1} },   // east (+x)
};
static const u8 cube_shade[6] = { 128, 255, 204, 204, 153, 153 };

void ents_draw(float partial)
{
	float eye[3];
	player_eye(partial, eye);
	for (int i = 0; i < MAX_ENTS; i++) {
		const ItemEnt* e = &s_ent[i];
		if (!e->used) continue;
		float x = (float)(e->px + (e->x - e->px) * partial);
		float y = (float)(e->py + (e->y - e->py) * partial);
		float z = (float)(e->pz + (e->z - e->pz) * partial);
		float dx = x - eye[0], dy = y - eye[1], dz = z - eye[2];
		if (dx * dx + dy * dy + dz * dz > 32.0f * 32.0f) continue;
		float t = e->age + partial;
		float bob = sinf(t * 0.1f + e->phase) * 0.06f + 0.1f;
		u8 light = world_light((int)floorf(x), (int)floorf(y + 0.2f), (int)floorf(z));
		render_set_model(x, y + bob, z);
		const ItemDef* it = &items[e->s.id];
		if (e->s.id < ITEM_FIRST && blocks[e->s.id].shape == SHAPE_CUBE) {
			// A little turning block, 1/4 the size.
			float a = t * 0.05f + e->phase, ca = cosf(a), sa = sinf(a);
			const float r = 0.125f * 256.0f;
			for (int f = 0; f < 6; f++) {
				float c[4][3];
				for (int v = 0; v < 4; v++) {
					float px = cube[f][v][0], pz = cube[f][v][2];
					c[v][0] = (px * ca - pz * sa) * r;
					c[v][1] = (cube[f][v][1] + 1) * r;
					c[v][2] = (px * sa + pz * ca) * r;
				}
				render_item_quad(c, blocks[e->s.id].tex[f], light, cube_shade[f]);
			}
		} else {
			// A picture facing the camera.
			float cy = cosf(render_cam_yaw), sy = sinf(render_cam_yaw);
			const float w = 0.25f * 256.0f;
			float c[4][3] = {
				{ -cy * w, 0,     -sy * w }, { cy * w, 0,     sy * w },
				{  cy * w, 2 * w,  sy * w }, { -cy * w, 2 * w, -sy * w },
			};
			render_item_quad(c, it->tex, light, 255);
		}
		render_item_flush();
	}
}

// ---- saving ------------------------------------------------------------------------------------------
void ents_save(char** buf, int* len, int* cap)
{
	char s[64];
	for (int i = 0; i < MAX_ENTS; i++) {
		const ItemEnt* e = &s_ent[i];
		if (!e->used) continue;
		stack_text(&e->s, s, sizeof(s));
		tb_printf(buf, len, cap, "drop = %.2f %.2f %.2f %s %d\n", e->x, e->y, e->z, s, e->age);
	}
}

void ents_load_line(char* val)
{
	double x, y, z;
	char s[64];
	int age = 0;
	if (sscanf(val, "%lf %lf %lf %63s %d", &x, &y, &z, s, &age) < 4) return;
	Stack st;
	if (!stack_parse(s, &st) || stack_empty(&st)) return;
	ents_spawn(x, y, z, st, 0, 0, 0, 0);
	for (int i = 0; i < MAX_ENTS; i++)
		if (s_ent[i].used && s_ent[i].x == x && s_ent[i].y == y && s_ent[i].z == z) s_ent[i].age = age;
}
