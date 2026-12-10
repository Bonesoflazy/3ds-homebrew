// Things placed in a dream (the user's request, 2026-12-08): each "thing" line defines one (a picture standing up
// like an object, or a box model), and "place" lines put copies of it anywhere. This moves them:
//   still          stays where it was put
//   pace X Z       walks to X tiles east and Z south of where it was put, and back, over and over
//   wander R       walks to random spots within R tiles of where it was put, stopping a moment at each
//   follow R       comes after you while you're within R tiles (and stops just short of you); goes home otherwise
//   flee R         backs away while you're within R tiles; goes home when you're further
//   fly X Z        flies that way across the whole dream, coming back in at the other side
//   circle R       flies round a circle of radius R about where it was put
// Walkers (pace, wander, follow, flee) stay on floors: they step up and down at most STEP like you and never walk off
// into empty cells, or into you (unless they're ghosts). Flyers keep the height of the floor where they were put.
// The Dream Maker's 3DS view (tools/dream_view.js) copies this file: keep them in step.
#include <math.h>
#include <stdlib.h>
#include "game.h"

#define STEP       0.4f    // the most a walker steps up or down
#define PLAYER_R   0.2f    // the player's radius (player.c)
#define TURN_RATE  6.0f    // how fast a "face" thing turns toward where it goes (radians a second)

static float frand(void) { return rand() / (float)RAND_MAX; }

static float floor_at(const Dream* d, float x, float z)
{
	int cx = (int)floorf(x), cz = (int)floorf(z);
	return dream_tile(d, cx, cz) ? dream_floor(d, cx, cz) : d->bottom;
}

void things_start(Dream* d)
{
	for (int i = 0; i < d->num_things; i++) {
		Thing* t = &d->things[i];
		const ThingDef* k = &d->thing_defs[t->def];
		t->x = t->home_x;
		t->z = t->home_z;
		t->y = floor_at(d, t->x, t->z);
		t->yaw = t->turn;
		t->vx = t->vz = 0.0f;
		t->dir = 1;
		t->wait = frand();
		t->tx = t->x; t->tz = t->z;
		t->angle = 0.0f;
		t->lift = k->hover;
		t->scale = 1.0f;
		if (k->model >= 0) {
			const Model* m = &d->models[k->model];
			t->w = 2.0f * m->radius * k->size;
			t->h = m->height * k->size;
			t->r = fminf(fmaxf(m->radius * k->size * 0.8f, 0.12f), 1.5f);
			t->boxed = true;
			for (int j = 0; j < 4; j++) t->foot[j] = m->foot[j] * k->size;
		} else {
			int pw, ph;
			if (k->video >= 0 && video_size(d->videos[k->video], &pw, &ph)) {   // a clip: 1 tile wide x size
				t->w = k->size;
				t->h = k->size * ph / pw;
			} else {
				render_texture_size(k->pic, &pw, &ph);
				t->w = pw / PIXELS_PER_TILE * k->size;
				t->h = ph / PIXELS_PER_TILE * k->size;
			}
			t->r = fminf(fmaxf(t->w * 0.35f, 0.12f), 0.45f);
			t->boxed = false;
		}
	}
}

// Can walker t stand at (x, z)? Every cell under it must be a floor within STEP of where it is now, and (unless it's
// a ghost) it mustn't walk into you.
static bool can_go(const Dream* d, const Thing* t, const ThingDef* k, float x, float z, const Player* p)
{
	float r = fminf(t->r, 0.45f);
	int x0 = (int)floorf(x - r), x1 = (int)floorf(x + r), z0 = (int)floorf(z - r), z1 = (int)floorf(z + r);
	for (int cz = z0; cz <= z1; cz++)
		for (int cx = x0; cx <= x1; cx++) {
			if (!dream_tile(d, cx, cz) || fabsf(dream_floor(d, cx, cz) - t->y) > STEP + 0.001f) return false;
		}
	if (!k->ghost && k->shy <= 0.0f) {
		float dx = x - p->x, dz = z - p->z, rr = t->r + PLAYER_R + 0.02f;
		if (dx * dx + dz * dz < rr * rr) return false;
	}
	return true;
}

// Walks toward (gx, gz) at most `step`; one axis at a time, so it slides along walls. True if it got anywhere.
static bool walk_to(const Dream* d, Thing* t, const ThingDef* k, float gx, float gz, float step, const Player* p)
{
	float dx = gx - t->x, dz = gz - t->z, len = sqrtf(dx * dx + dz * dz);
	if (len < 1e-4f) return false;
	if (len > step) { dx *= step / len; dz *= step / len; }
	bool moved = false;
	if (dx != 0.0f && can_go(d, t, k, t->x + dx, t->z, p)) { t->x += dx; moved = true; }
	if (dz != 0.0f && can_go(d, t, k, t->x, t->z + dz, p)) { t->z += dz; moved = true; }
	return moved;
}

static void new_target(const Dream* d, Thing* t, const ThingDef* k)
{
	for (int tries = 0; tries < 8; tries++) {
		float a = frand() * 2.0f * (float)M_PI, r = k->range * sqrtf(frand());
		float x = t->home_x + r * sinf(a), z = t->home_z - r * cosf(a);
		if (dream_tile(d, (int)floorf(x), (int)floorf(z))) { t->tx = x; t->tz = z; return; }
	}
	t->tx = t->home_x; t->tz = t->home_z;
}

void things_update(Dream* d, const Player* p, float dt)
{
	if (dt <= 0.0f) return;
	float now = (float)(osGetTime() % 3600000ULL) / 1000.0f;   // like render.c's s_time
	for (int i = 0; i < d->num_things; i++) {
		Thing* t = &d->things[i];
		const ThingDef* k = &d->thing_defs[t->def];
		float ox = t->x, oz = t->z, step = k->speed * dt;
		float px = p->x - t->x, pz = p->z - t->z, pd = sqrtf(px * px + pz * pz);
		switch (k->move) {
		case MOVE_PACE: {
			float gx = t->home_x + (t->dir > 0 ? k->mx : 0.0f), gz = t->home_z + (t->dir > 0 ? k->mz : 0.0f);
			float dx = gx - t->x, dz = gz - t->z;
			if (dx * dx + dz * dz <= step * step || !walk_to(d, t, k, gx, gz, step, p)) {
				if (dx * dx + dz * dz <= step * step) { t->x = gx; t->z = gz; }
				t->dir = -t->dir;
			}
			break;
		}
		case MOVE_WANDER:
			if (t->wait > 0.0f) { t->wait -= dt; break; }
			if ((t->tx - t->x) * (t->tx - t->x) + (t->tz - t->z) * (t->tz - t->z) <= step * step ||
			    !walk_to(d, t, k, t->tx, t->tz, step, p)) {
				t->wait = 0.5f + 1.5f * frand();
				new_target(d, t, k);
			}
			break;
		case MOVE_FOLLOW:
			if (pd < k->range) {
				if (pd > t->r + PLAYER_R + 0.15f) walk_to(d, t, k, p->x, p->z, fminf(step, pd - (t->r + PLAYER_R + 0.15f)), p);
			} else walk_to(d, t, k, t->home_x, t->home_z, step, p);
			break;
		case MOVE_FLEE:
			if (pd < k->range && pd > 1e-3f) {
				float ax = -px / pd, az = -pz / pd;   // straight away, else to either side
				if (!walk_to(d, t, k, t->x + ax, t->z + az, step, p) && !walk_to(d, t, k, t->x - az, t->z + ax, step, p))
					walk_to(d, t, k, t->x + az, t->z - ax, step, p);
			} else if (pd > k->range + 0.5f) walk_to(d, t, k, t->home_x, t->home_z, step * 0.5f, p);
			break;
		case MOVE_FLY: {
			float len = sqrtf(k->mx * k->mx + k->mz * k->mz);
			t->x += k->mx / len * step;
			t->z += k->mz / len * step;
			if (t->x < -2.0f) t->x += d->w + 4.0f;
			if (t->x > d->w + 2.0f) t->x -= d->w + 4.0f;
			if (t->z < -2.0f) t->z += d->h + 4.0f;
			if (t->z > d->h + 2.0f) t->z -= d->h + 4.0f;
			break;
		}
		case MOVE_CIRCLE:
			t->angle += step / k->range;
			if (t->angle > 2.0f * (float)M_PI) t->angle -= 2.0f * (float)M_PI;
			t->x = t->home_x + k->range * sinf(t->angle);
			t->z = t->home_z - k->range * cosf(t->angle);
			break;
		default: break;
		}
		t->vx = (t->x - ox) / dt;
		t->vz = (t->z - oz) / dt;
		if (k->move != MOVE_FLY && k->move != MOVE_CIRCLE && k->move != MOVE_STILL) {
			float g = floor_at(d, t->x, t->z);   // walkers follow the floor, gently
			t->y += (g - t->y) * fminf(1.0f, 12.0f * dt);
		}
		if (k->face && t->vx * t->vx + t->vz * t->vz > 0.0025f) {
			float want = atan2f(t->vx, -t->vz), diff = want - t->yaw;
			while (diff > (float)M_PI) diff -= 2.0f * (float)M_PI;
			while (diff < -(float)M_PI) diff += 2.0f * (float)M_PI;
			float turn = TURN_RATE * dt;
			t->yaw += diff > turn ? turn : diff < -turn ? -turn : diff;
		}
		// hover, bob, pulse and shy, as an object's (render.c build_billboards): its phase from where it was put
		float phase = t->home_x * 1.7f + t->home_z * 2.3f;
		t->lift = k->hover + k->bob * sinf(2.0f * (float)M_PI * now / 3.0f + phase);
		float s = 1.0f + k->pulse * sinf(2.0f * (float)M_PI * now / 2.2f + phase);
		if (k->shy > 0.0f) {   // shrinks away over the last 0.75 tiles as you come close
			float dx = p->x - t->x, dz = p->z - t->z;
			float q = (sqrtf(dx * dx + dz * dz) - k->shy) / 0.75f;
			s *= q < 0.0f ? 0.0f : q > 1.0f ? 1.0f : q;
		}
		t->scale = s;
		t->yaw += k->spin * (float)M_PI / 180.0f * dt;
		if (t->yaw > (float)M_PI) t->yaw -= 2.0f * (float)M_PI;
		if (t->yaw < -(float)M_PI) t->yaw += 2.0f * (float)M_PI;
	}
}
