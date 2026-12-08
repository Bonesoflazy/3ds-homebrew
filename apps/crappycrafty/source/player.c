// The player: looking (every frame), moving (20 ticks a second, so the feel matches old block games exactly:
// gravity 0.08 blocks/tick^2 with 2% drag, a 0.42 jump, ground friction 0.546, air 0.91, walking accel 0.1),
// reaching (5 blocks), breaking and placing.
//
// Controls (an original 3DS has no right stick):
//   Circle Pad  move              A/B/X/Y   look (X up, B down, Y left, A right)
//   R           break (hold)      L         place
//   D-pad up    jump              D-pad down  sneak (hold)
//   D-pad left/right  hotbar      drag on the bottom screen  look
//   New 3DS: C-stick looks, ZL jumps, ZR sneaks.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

Player player;

#define HALF_W   0.3
#define HEIGHT   1.8
#define EYE      1.62
#define REACH    5.0f

void player_init(void)
{
	memset(&player, 0, sizeof(player));
	player.health = MAX_HEALTH;
	player.air = MAX_AIR;
	player.need_settle = true;
}

void player_eye(float partial, float out[3])
{
	out[0] = (float)(player.px + (player.x - player.px) * partial);
	out[1] = (float)(player.py + (player.y - player.py) * partial) + (float)EYE - (player.sneaking ? 0.08f : 0.0f);
	out[2] = (float)(player.pz + (player.z - player.pz) * partial);
}

// Puts the player on the ground near the world's middle (dry land, searching outward).
void player_spawn(void)
{
	int bx = 0, bz = 0;
	for (int r = 0; r < 64; r++) {
		bool found = false;
		for (int i = -r; i <= r && !found; i++)
			for (int j = -r; j <= r && !found; j++) {
				if (abs(i) != r && abs(j) != r) continue;
				if (gen_surface_height(i * 16 + 8, j * 16 + 8) > SEA_LEVEL + 1) { bx = i * 16 + 8; bz = j * 16 + 8; found = true; }
			}
		if (found) break;
	}
	player.x = player.px = bx + 0.5;
	player.z = player.pz = bz + 0.5;
	player.y = player.py = CHUNK_H;            // dropped from the top; settle() puts it on the ground
	player.spawned = true;
	player.need_settle = true;
	world.has_spawn = true;
	world.spawn_x = bx;
	world.spawn_z = bz;
}

Stack* player_held(void) { return &player.inv[player.hotbar_sel]; }

// ---- health -----------------------------------------------------------------------------------------------
void player_damage(int amount, const char* cause)
{
	if (player.dead || player.hurt > 0 || amount <= 0 || test_god) return;
	player.health -= amount;
	player.hurt = 10;                          // half a second before the next hit counts
	audio_fx(FX_HURT, 0.8f, 0.9f + 0.2f * (rand() / (float)RAND_MAX));
	if (player.health > 0) return;
	// Dead: everything you carried falls where you stood.
	player.health = 0;
	player.dead = true;
	player.death = cause;
	player.has_death = true;
	player.death_x = (int)floor(player.x); player.death_z = (int)floor(player.z);
	ui_close();
	for (int i = 0; i < INV_SLOTS; i++) {
		if (!player.inv[i].count) continue;
		double a = (rand() / (double)RAND_MAX) * 6.283, sp = (rand() / (double)RAND_MAX) * 0.3;
		ents_spawn(player.x, player.y + 1.2, player.z, player.inv[i], cos(a) * sp, 0.2, sin(a) * sp, 40);
		memset(&player.inv[i], 0, sizeof(Stack));
	}
	player.fire = 0;
}

void player_respawn(void)
{
	// Your bed, if it's still there (one far away, not loaded now, is trusted: you wake there either way).
	bool bed = world.has_bed && (!world_chunk_lit(world.bed_x >> 4, world.bed_z >> 4) ||
	                             world_block(world.bed_x, world.bed_y, world.bed_z) == B_STRAW_BED);
	if (world.has_bed && !bed) {
		hud_message("Your bed was gone");
		world.has_bed = false;
	}
	if (bed) {                                                    // wake on your bed (settle finds room above it)
		player.x = player.px = world.bed_x + 0.5;
		player.z = player.pz = world.bed_z + 0.5;
		player.y = player.py = world.bed_y;
		player.need_settle = true;
	} else if (!world.has_spawn) { player_spawn(); }
	else {
		player.x = player.px = world.spawn_x + 0.5;
		player.z = player.pz = world.spawn_z + 0.5;
		player.y = player.py = CHUNK_H;
		player.need_settle = true;
	}
	player.vx = player.vy = player.vz = 0;
	player.health = MAX_HEALTH;
	player.air = MAX_AIR;
	player.fire = player.hurt = 0;
	player.fall = 0;
	player.dead = false;
	player.death = NULL;
}

// Once the spawn area is lit: stand on the highest solid block (also after loading, in case the world changed).
static void settle(void)
{
	int x = (int)floor(player.x), z = (int)floor(player.z);
	int y = (int)floor(player.y);
	if (y >= CHUNK_H) y = CHUNK_H - 1;
	// If inside something, go up to the first free two-block space.
	while (y < CHUNK_H - 2 && (blocks[world_block(x, y, z)].solid || blocks[world_block(x, y + 1, z)].solid)) y++;
	if (player.y >= CHUNK_H - 1) {                               // new spawn: fall to the ground
		y = CHUNK_H - 2;
		while (y > 1 && !blocks[world_block(x, y - 1, z)].solid && world_block(x, y - 1, z) != B_WATER) y--;
	}
	player.y = player.py = y;
}

// ---- looking (every frame) ------------------------------------------------------------------------------
static bool s_touching;
static int s_tx, s_ty;
static float s_lookHold;      // seconds the look buttons have been held (they speed up)

// Sleeping: the screen fades out over 1.5 s, the night is skipped to sunrise, then it fades back in.
#define NIGHT_FROM 12600      // ticks into the day (0 = sunrise, 12000 = sunset): too dark to do much
#define NIGHT_TO   23400
static void sleep_update(float dt)
{
	float was = player.sleep;
	player.sleep += dt;
	if (was < 1.5f && player.sleep >= 1.5f) {
		s64 tod = world.time % 24000;
		if (tod >= NIGHT_FROM) world.time += 24000 - tod;        // to sunrise
		hud_message("Morning, day %d", (int)(world.time / 24000) + 1);
	}
	if (player.sleep >= 3.0f) player.sleep = 0;
}

static void use_bed(int x, int y, int z)
{
	bool moved = !world.has_bed || world.bed_x != x || world.bed_y != y || world.bed_z != z;
	world.has_bed = true;
	world.bed_x = x; world.bed_y = y; world.bed_z = z;
	s64 tod = world.time % 24000;
	if (tod < NIGHT_FROM || tod >= NIGHT_TO) {
		hud_message(moved ? "You'll wake here now. Sleep comes at night." : "Sleep comes at night.");
		return;
	}
	if (player.fire > 0) { hud_message("You can't sleep while burning"); return; }
	if (moved) hud_message("You'll wake here now");
	player.sleep = 0.001f;
	audio_fx(FX_SLEEP, 0.8f, 1.0f);
}

void player_input(float dt)
{
	u32 held = in_held();
	if (player.sleep > 0) { sleep_update(dt); return; }
	if (player.dead) {
		if (in_down() & KEY_A) player_respawn();
		return;
	}
	float yaw = 0, pitch = 0;
	bool any = false;
	if (held & KEY_A) { yaw += 1; any = true; }
	if (held & KEY_Y) { yaw -= 1; any = true; }
	if (held & KEY_X) { pitch += 1; any = true; }
	if (held & KEY_B) { pitch -= 1; any = true; }
	s_lookHold = any ? s_lookHold + dt : 0;
	float ramp = 0.45f + 0.55f * clampf(s_lookHold / 0.35f, 0, 1);   // gentle at first, for aiming
	float sp = settings.look_speed * ramp * dt;
	circlePosition cs;
	in_cstick(&cs);
	if (abs(cs.dx) > 12) yaw += cs.dx / 156.0f;
	if (abs(cs.dy) > 12) pitch += cs.dy / 156.0f;
	if (settings.invert_y) pitch = -pitch;
	player.yaw += yaw * sp;
	player.pitch += pitch * sp * 0.8f;

	static bool s_onButton;                        // this touch began on a bottom-screen button: no looking
	if ((held & KEY_TOUCH) && ui_mode() == UI_NONE) {
		touchPosition t;
		in_touch(&t);
		if (t.px || t.py) {                        // 0, 0: not read yet (the first frame of a touch, in Azahar)
			if (!s_touching) s_onButton = hud_bottom_button_at(t.px, t.py);
			if (s_touching && !s_onButton) {
				player.yaw += (t.px - s_tx) * settings.touch_speed;
				player.pitch -= (t.py - s_ty) * settings.touch_speed * (settings.invert_y ? -1 : 1);
			}
			s_tx = t.px; s_ty = t.py;
			s_touching = true;
		}
	} else s_touching = false;

	player.pitch = clampf(player.pitch, -1.55f, 1.55f);
	player.yaw = fmodf(player.yaw, 2.0f * (float)M_PI);
	if (player.yaw < 0) player.yaw += 2.0f * (float)M_PI;

	u32 down = in_down();
	if (down & KEY_DRIGHT) player.hotbar_sel = (player.hotbar_sel + 1) % 9;
	if (down & KEY_DLEFT) player.hotbar_sel = (player.hotbar_sel + 8) % 9;
}

// ---- moving (20 ticks a second) ----------------------------------------------------------------------------
typedef struct { double x0, y0, z0, x1, y1, z1; } Box;

static Box player_box(double x, double y, double z) { return (Box){ x - HALF_W, y, z - HALF_W, x + HALF_W, y + HEIGHT, z + HALF_W }; }

// Moves the box by (dx, dy, dz), clipped against solid blocks: y first, then x, then z (as old block games do).
static void move(double* dx, double* dy, double* dz, bool* hit_h, bool* hit_down)
{
	Box b = player_box(player.x, player.y, player.z);
	int x0 = (int)floor(fmin(b.x0, b.x0 + *dx)) - 1, x1 = (int)floor(fmax(b.x1, b.x1 + *dx)) + 1;
	int y0 = (int)floor(fmin(b.y0, b.y0 + *dy)) - 1, y1 = (int)floor(fmax(b.y1, b.y1 + *dy)) + 1;
	int z0 = (int)floor(fmin(b.z0, b.z0 + *dz)) - 1, z1 = (int)floor(fmax(b.z1, b.z1 + *dz)) + 1;
	double odx = *dx, ody = *dy, odz = *dz;
	const double eps = 1e-7;
	// y
	for (int x = x0; x <= x1; x++) for (int z = z0; z <= z1; z++) for (int y = y0; y <= y1; y++) {
		if (!blocks[world_block(x, y, z)].solid) continue;
		if (b.x1 <= x + eps || b.x0 >= x + 1 - eps || b.z1 <= z + eps || b.z0 >= z + 1 - eps) continue;
		if (*dy > 0 && b.y1 <= y + eps) *dy = fmin(*dy, y - b.y1);
		else if (*dy < 0 && b.y0 >= y + 1 - eps) *dy = fmax(*dy, y + 1 - b.y0);
	}
	b.y0 += *dy; b.y1 += *dy;
	// x
	for (int x = x0; x <= x1; x++) for (int z = z0; z <= z1; z++) for (int y = y0; y <= y1; y++) {
		if (!blocks[world_block(x, y, z)].solid) continue;
		if (b.y1 <= y + eps || b.y0 >= y + 1 - eps || b.z1 <= z + eps || b.z0 >= z + 1 - eps) continue;
		if (*dx > 0 && b.x1 <= x + eps) *dx = fmin(*dx, x - b.x1);
		else if (*dx < 0 && b.x0 >= x + 1 - eps) *dx = fmax(*dx, x + 1 - b.x0);
	}
	b.x0 += *dx; b.x1 += *dx;
	// z
	for (int x = x0; x <= x1; x++) for (int z = z0; z <= z1; z++) for (int y = y0; y <= y1; y++) {
		if (!blocks[world_block(x, y, z)].solid) continue;
		if (b.y1 <= y + eps || b.y0 >= y + 1 - eps || b.x1 <= x + eps || b.x0 >= x + 1 - eps) continue;
		if (*dz > 0 && b.z1 <= z + eps) *dz = fmin(*dz, z - b.z1);
		else if (*dz < 0 && b.z0 >= z + 1 - eps) *dz = fmax(*dz, z + 1 - b.z0);
	}
	*hit_h = fabs(*dx - odx) > 1e-9 || fabs(*dz - odz) > 1e-9;
	*hit_down = ody < 0 && fabs(*dy - ody) > 1e-9;
	if (fabs(*dy - ody) > 1e-9) player.vy = 0;
	if (fabs(*dx - odx) > 1e-9) player.vx = 0;
	if (fabs(*dz - odz) > 1e-9) player.vz = 0;
	player.x += *dx; player.y += *dy; player.z += *dz;
}

static bool box_free(double x, double y, double z)
{
	Box b = player_box(x, y, z);
	for (int bx = (int)floor(b.x0); bx <= (int)floor(b.x1 - 1e-9); bx++)
		for (int by = (int)floor(b.y0); by <= (int)floor(b.y1 - 1e-9); by++)
			for (int bz = (int)floor(b.z0); bz <= (int)floor(b.z1 - 1e-9); bz++)
				if (blocks[world_block(bx, by, bz)].solid) return false;
	return true;
}

static bool in_liquid(u8 liquid)
{
	Box b = player_box(player.x, player.y, player.z);
	for (int bx = (int)floor(b.x0); bx <= (int)floor(b.x1); bx++)
		for (int by = (int)floor(b.y0 + 0.4); by <= (int)floor(b.y1 - 0.4); by++)
			for (int bz = (int)floor(b.z0); bz <= (int)floor(b.z1); bz++)
				if (world_block(bx, by, bz) == liquid) {
					// Only if its surface comes up past your shins (lava: touching it is enough).
					double surface = by + (world_block(bx, by + 1, bz) == liquid ? 1.0 : liquid_height(world_meta(bx, by, bz)) / 16.0);
					if (surface > b.y0 + (liquid == B_LAVA ? 0.0 : 0.4)) return true;
				}
	return false;
}

// The block under your feet (for its footstep sound); the one at your feet if that's a thin layer of something.
static u8 ground_block(void)
{
	int x = (int)floor(player.x), z = (int)floor(player.z), y = (int)floor(player.y - 0.05);
	u8 b = world_block(x, y, z);
	if (b == 0) {                                   // standing on an edge: look at the blocks under the box's corners
		for (int i = 0; i < 4 && !b; i++)
			b = world_block((int)floor(player.x + (i & 1 ? HALF_W : -HALF_W)), y, (int)floor(player.z + (i & 2 ? HALF_W : -HALF_W)));
	}
	return b;
}

// Breath, fire, lava, being buried (once a tick).
static void hazards(bool lava)
{
	float eye[3];
	player_eye(1.0f, eye);
	u8 at_eye = world_block((int)floorf(eye[0]), (int)floorf(eye[1]), (int)floorf(eye[2]));
	int ex = (int)floorf(eye[0]), ey = (int)floorf(eye[1]), ez = (int)floorf(eye[2]);
	player.head_in_water = at_eye == B_WATER &&
		(world_block(ex, ey + 1, ez) == B_WATER || eye[1] < ey + liquid_height(world_meta(ex, ey, ez)) / 16.0f);
	if (player.head_in_water) {
		if (--player.air <= -20) { player.air = 0; player_damage(2, "You ran out of air."); }
	} else player.air = MAX_AIR;
	if (lava) { player.fire = 300; player_damage(4, "You fell into lava."); }
	if (player.fire > 0) {
		if (player.in_water) player.fire = 0;
		else { if (player.fire % 20 == 0) player_damage(1, "You burned to death."); player.fire--; }
	}
	if (blocks[at_eye].solid && blocks[at_eye].opaque) player_damage(1, "You were buried alive.");
}

void player_tick(void)
{
	player.px = player.x; player.py = player.y; player.pz = player.z;
	if (!player.spawned) return;
	if (!world_ready_at((int)floor(player.x), (int)floor(player.z))) return;   // wait for the ground to load
	if (player.need_settle) {
		settle();
		player.need_settle = false;
		player.px = player.x; player.py = player.y; player.pz = player.z;
		player.vx = player.vy = player.vz = 0;
		player.fall = 0;
	}
	if (player.dead) return;
	if (player.hurt > 0) player.hurt--;
	if (test_freeze) { player.vx = player.vy = player.vz = 0; player.fall = 0; return; }

	u32 held = in_held();
	circlePosition cp;
	in_circle(&cp);
	if (player.sleep > 0) { cp.dx = cp.dy = 0; held = 0; }     // asleep: lie still
	float fwd = abs(cp.dy) > 18 ? cp.dy / 156.0f : 0, str = abs(cp.dx) > 18 ? cp.dx / 156.0f : 0;
	fwd = clampf(fwd, -1, 1); str = clampf(str, -1, 1);
	static bool s_autoJump;                        // auto jump asked last tick: jump now, before moving
	bool jump = (held & (KEY_DUP | KEY_ZL)) != 0 || s_autoJump;
	s_autoJump = false;
	player.sneaking = (held & (KEY_DDOWN | KEY_ZR)) != 0;
	if (player.sneaking) { fwd *= 0.3f; str *= 0.3f; }

	bool water = in_liquid(B_WATER), lava = in_liquid(B_LAVA);
	if (water && !player.in_water && player.vy < -0.15) audio_fx_at(FX_SPLASH, clampf((float)-player.vy * 1.5f, 0.3f, 1), (float)player.x, (float)player.y, (float)player.z);
	if (lava && !player.in_lava) audio_fx_at(FX_FIZZ, 0.8f, (float)player.x, (float)player.y, (float)player.z);
	player.in_water = water;
	player.in_lava = lava;
	float accel = (water || lava) ? 0.02f : player.on_ground ? 0.1f : 0.02f;
	// Accelerate along the facing (forward = -z at yaw 0).
	float d = sqrtf(fwd * fwd + str * str);
	if (d >= 0.01f) {
		if (d < 1) d = 1;
		float k = accel / d;
		float s = sinf(player.yaw), c = cosf(player.yaw);
		player.vx += (str * c + fwd * s) * k;
		player.vz += (str * s - fwd * c) * k;
	}
	if ((water || lava) && jump) player.vy += 0.04;
	else if (jump && player.on_ground) player.vy = 0.42;

	double dx = player.vx, dy = player.vy, dz = player.vz;
	// Sneaking keeps you from walking off an edge.
	if (player.sneaking && player.on_ground) {
		while (dx != 0 && box_free(player.x + dx, player.y - 1.0, player.z)) dx = fabs(dx) < 0.05 ? 0 : dx * 0.5;
		while (dz != 0 && box_free(player.x, player.y - 1.0, player.z + dz)) dz = fabs(dz) < 0.05 ? 0 : dz * 0.5;
	}
	double wantx = dx, wantz = dz;
	bool hit_h, hit_down;
	move(&dx, &dy, &dz, &hit_h, &hit_down);
	player.on_ground = hit_down;
	// Falling: more than 3 blocks hurts, half a heart for each block beyond (water breaks the fall).
	if (dy < 0) player.fall -= (float)dy;
	if (water || lava) player.fall = 0;
	else if (player.on_ground) {
		if (player.fall > 3.0f) player_damage((int)ceilf(player.fall - 3.0f), "You hit the ground too hard.");
		if (player.fall > 1.0f) audio_block(ground_block(), SND_LAND, (float)player.x, (float)player.y, (float)player.z);
		player.fall = 0;
	}
	// Footsteps: one every 1.6 blocks walked on the ground (sneaking is quiet).
	static float s_walked;
	if (player.on_ground && !water && !lava) {
		s_walked += (float)sqrt(dx * dx + dz * dz);
		if (s_walked > 1.6f) {
			s_walked = 0;
			if (!player.sneaking) audio_block(ground_block(), SND_STEP, (float)player.x, (float)player.y, (float)player.z);
		}
	} else s_walked = 1.2f;                       // the first step after landing or wading out comes soon
	// Auto jump: walking into a one-block step with room above it. The jump starts next tick, before that tick's
	// move, like a pressed jump (starting it here, after the move, let gravity eat a tick of it: 0.83 blocks high).
	bool step_free = hit_h && box_free(player.x + wantx * 4, player.y + 1.05, player.z + wantz * 4);
	if (settings.auto_jump && step_free && player.on_ground && !player.sneaking && d >= 0.3f) s_autoJump = true;

	if (water || lava) {
		float k = water ? 0.8f : 0.5f;
		player.vx *= k; player.vy *= k; player.vz *= k;
		player.vy -= 0.02;
	} else {
		player.vy = (player.vy - 0.08) * 0.98;
		float f = player.on_ground ? 0.546f : 0.91f;
		player.vx *= f; player.vz *= f;
	}
	// Swimming into a ledge lifts you out of the water (as the old games do; after the water's drag).
	if ((water || lava) && hit_h && d >= 0.3f && step_free) player.vy = 0.3;
	hazards(lava);
	if (player.y < -20) { player.y = CHUNK_H; player.vy = 0; }   // fell out of the world (shouldn't happen)
}

// ---- reaching, breaking, placing (every frame) -------------------------------------------------------------
static void look_dir(float v[3])
{
	float cp = cosf(player.pitch);
	v[0] = sinf(player.yaw) * cp;
	v[1] = sinf(player.pitch);
	v[2] = -cosf(player.yaw) * cp;
}

// Steps through the grid from the eye (Amanatides-Woo). Water and air are passed through.
static void find_target(void)
{
	float eye[3], d[3];
	player_eye(1.0f, eye);
	look_dir(d);
	int p[3] = { (int)floorf(eye[0]), (int)floorf(eye[1]), (int)floorf(eye[2]) };
	int step[3]; float tmax[3], tdelta[3];
	for (int i = 0; i < 3; i++) {
		step[i] = d[i] > 0 ? 1 : -1;
		tdelta[i] = fabsf(d[i]) > 1e-6f ? fabsf(1.0f / d[i]) : 1e30f;
		float edge = d[i] > 0 ? (p[i] + 1 - eye[i]) : (eye[i] - p[i]);
		tmax[i] = fabsf(d[i]) > 1e-6f ? edge * tdelta[i] : 1e30f;
	}
	int face = -1;
	player.has_target = false;
	for (float t = 0; t <= REACH;) {
		u8 id = world_block(p[0], p[1], p[2]);
		if (id && blocks[id].shape != SHAPE_LIQUID && blocks[id].shape != SHAPE_NONE) {
			player.has_target = true;
			player.tx = p[0]; player.ty = p[1]; player.tz = p[2];
			player.tface = face;
			return;
		}
		int a = tmax[0] < tmax[1] ? (tmax[0] < tmax[2] ? 0 : 2) : (tmax[1] < tmax[2] ? 1 : 2);
		t = tmax[a];
		p[a] += step[a];
		tmax[a] += tdelta[a];
		// The face we came in through.
		face = a == 0 ? (step[0] > 0 ? FACE_WEST : FACE_EAST) : a == 1 ? (step[1] > 0 ? FACE_DOWN : FACE_UP) : (step[2] > 0 ? FACE_NORTH : FACE_SOUTH);
	}
}

// ---- digging ------------------------------------------------------------------------------------------------
static bool tool_fits(const ItemDef* it, const BlockDef* b)
{
	if (!it || !it->tool) return false;
	if (it->tool == TOOL_SWORD) return true;                 // a sword is a little faster on everything
	return (it->tool == TOOL_PICK && !strcmp(b->tool, "pick")) || (it->tool == TOOL_AXE && !strcmp(b->tool, "axe")) ||
	       (it->tool == TOOL_SHOVEL && !strcmp(b->tool, "shovel"));
}

// Whether breaking it with what you hold gives anything (stone and ores need a pick of the right tier).
static bool can_harvest(const ItemDef* it, const BlockDef* b)
{
	if (b->tool_tier == 0) return true;
	return it && it->tool != TOOL_SWORD && tool_fits(it, b) && it->tier >= b->tool_tier;
}

// Progress per tick, the old games' rule: speed / hardness / 30 (or / 100 when it can't be harvested),
// five times slower with your head under water or your feet off the ground.
static float dig_rate(const BlockDef* b)
{
	if (b->hardness < 0) return 0;
	if (b->hardness == 0) return 1;
	const Stack* h = player_held();
	const ItemDef* it = h->count ? &items[h->id] : NULL;
	float speed = tool_fits(it, b) ? it->speed : 1.0f;
	float r = speed / b->hardness / (can_harvest(it, b) ? 30.0f : 100.0f);
	if (player.head_in_water) r /= 5;
	if (!player.on_ground) r /= 5;
	return r;
}

static void drop_from(int x, int y, int z, u8 id, bool harvest)
{
	const BlockDef* b = &blocks[id];
	if (!harvest) return;
	if (strcmp(b->drop, "none")) {
		int d = b->drop[0] ? item_by_name(b->drop) : id;
		if (d > 0) ents_drop_block(x, y, z, stack_of(d, b->drop_count));
	}
	if (b->rare[0] && rand() / (float)RAND_MAX < b->rare_chance) {
		int r = item_by_name(b->rare);
		if (r > 0) ents_drop_block(x, y, z, stack_of(r, 1));
	}
}

static void break_block(int x, int y, int z)
{
	u8 id = world_block(x, y, z);
	const BlockDef* b = &blocks[id];
	Stack* h = player_held();
	const ItemDef* it = h->count ? &items[h->id] : NULL;
	bool harvest = can_harvest(it, b);
	// A plant or torch standing on it falls too (and drops itself), and so do torches hanging on its sides.
	u8 above = world_block(x, y + 1, z);
	if (above && blocks[above].needs_ground && !(above == B_TORCH && world_meta(x, y + 1, z) >= FACE_NORTH))
		drop_from(x, y + 1, z, above, true);
	static const int side[4][3] = { {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0} };   // north, south, west, east
	for (int s = 0; s < 4; s++) {
		int nx = x + side[s][0], nz = z + side[s][2];
		if (world_block(nx, y, nz) == B_TORCH && world_meta(nx, y, nz) == ((FACE_NORTH + s) ^ 1)) {
			world_set_block(nx, y, nz, 0, 0);
			ents_drop_block(nx, y, nz, stack_of(B_TORCH, 1));
		}
	}
	if (b->ui == UI_KILN || b->ui == UI_CRATE) {   // spills what it held (a village crate fills first)
		be_ensure(x, y, z, b->ui == UI_KILN ? BE_KILN : BE_CRATE);
		be_remove(x, y, z);
	}
	world_set_block(x, y, z, 0, 0);
	audio_block(id, SND_BREAK, x + 0.5f, y + 0.5f, z + 0.5f);
	drop_from(x, y, z, id, harvest);
	// Tools wear (a sword twice as fast, as it isn't made for digging).
	if (it && it->tool && it->uses && b->hardness > 0) {
		h->used += it->tool == TOOL_SWORD ? 2 : 1;
		if (h->used >= it->uses) {
			hud_message("Your %s broke", it->title);
			memset(h, 0, sizeof(*h));
		}
	}
}

// ---- using and placing ----------------------------------------------------------------------------------
// The face a placed kiln or crate shows you: the one pointing back at the player.
static u8 facing_meta(void)
{
	int dir = (int)floorf(player.yaw / ((float)M_PI / 2) + 0.5f) & 3;   // 0 north, 1 east, 2 south, 3 west
	static const u8 face[4] = { FACE_SOUTH, FACE_WEST, FACE_NORTH, FACE_EAST };
	return face[dir];
}

static void place_held(void)
{
	static const int off[6][3] = { {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0} };
	Stack* h = player_held();
	if (!h->count) return;
	u8 id = h->id >= ITEM_FIRST ? items[h->id].places : (u8)h->id;   // seeds plant grain
	if (!id) return;
	int x = player.tx, y = player.ty, z = player.tz;
	if (!blocks[world_block(x, y, z)].replaceable) { x += off[player.tface][0]; y += off[player.tface][1]; z += off[player.tface][2]; }
	const BlockDef* b = &blocks[id];
	if (y < 0 || y >= CHUNK_H || !blocks[world_block(x, y, z)].replaceable) return;
	if (b->crop && world_block(x, y - 1, z) != B_TILLED && world_block(x, y - 1, z) != B_TILLED_WET) return;
	u8 meta = b->front_tex >= 0 ? facing_meta() : 0;
	if (id == B_TORCH && player.tface >= FACE_NORTH && player.tface <= FACE_EAST && blocks[world_block(player.tx, player.ty, player.tz)].solid &&
	    blocks[world_block(player.tx, player.ty, player.tz)].opaque)
		meta = (u8)(player.tface ^ 1);                 // on the side of a block: hangs on it (meta = the way to that wall)
	else if (b->needs_ground && !blocks[world_block(x, y - 1, z)].solid) return;
	else if (id == B_TORCH && player.tface == FACE_DOWN) return;   // not on ceilings
	if (b->solid) {
		Box pb = player_box(player.x, player.y, player.z);
		if (pb.x1 > x && pb.x0 < x + 1 && pb.y1 > y && pb.y0 < y + 1 && pb.z1 > z && pb.z0 < z + 1) return;
	}
	world_set_block(x, y, z, id, meta);
	audio_block(id, SND_PLACE, x + 0.5f, y + 0.5f, z + 0.5f);
	if (b->ui == UI_KILN) be_create(x, y, z, BE_KILN);
	if (b->ui == UI_CRATE) be_create(x, y, z, BE_CRATE);
	if (--h->count == 0) memset(h, 0, sizeof(*h));
}

static bool eat_held(void)
{
	Stack* h = player_held();
	if (!h->count || !items[h->id].heal) return false;
	if (player.health >= MAX_HEALTH) return true;           // full: nothing happens (but don't place it either)
	const ItemDef* it = &items[h->id];
	audio_fx(FX_EAT, 0.7f, 0.95f + 0.1f * (rand() / (float)RAND_MAX));
	player.health += it->heal;
	if (player.health > MAX_HEALTH) player.health = MAX_HEALTH;
	if (--h->count == 0) {
		memset(h, 0, sizeof(*h));
		if (it->returns) *h = stack_of(it->returns, 1);
	} else if (it->returns) {
		Stack r = stack_of(it->returns, 1);
		if (inv_add(player.inv, INV_SLOTS, r)) ents_throw(r);
	}
	return true;
}

static float s_placeWait, s_hitDelay;
static int s_bx = 1 << 30, s_by, s_bz;

void player_actions(float dt)
{
	if (!player.spawned || player.dead || !world_ready_at((int)floor(player.x), (int)floor(player.z))) {
		player.has_target = false;
		player.break_progress = 0;
		return;
	}
	find_target();
	if (ui_mode() != UI_NONE || player.sleep > 0) { player.break_progress = 0; return; }   // hands are busy
	u32 held = in_held(), down = in_down();
	bool sneak = (held & (KEY_DDOWN | KEY_ZR)) != 0;     // read here: the tick may not have run since it was pressed

	// Digging: hold R. Progress counts in ticks (see dig_rate); a short pause after each block, as before.
	if (s_hitDelay > 0) s_hitDelay -= dt;
	if ((held & KEY_R) && player.has_target && s_hitDelay <= 0) {
		if (player.tx != s_bx || player.ty != s_by || player.tz != s_bz) {
			player.break_progress = 0;
			s_bx = player.tx; s_by = player.ty; s_bz = player.tz;
		}
		u8 bid = world_block(player.tx, player.ty, player.tz);
		const BlockDef* b = &blocks[bid];
		player.break_progress += dig_rate(b) * dt * TICKS_PER_SEC;
		static float s_digSound;                       // a scrape every quarter second while digging
		if ((s_digSound -= dt) <= 0) {
			s_digSound = 0.25f;
			audio_block(bid, SND_DIG, player.tx + 0.5f, player.ty + 0.5f, player.tz + 0.5f);
		}
		if (player.break_progress >= 1.0f) {
			break_block(player.tx, player.ty, player.tz);
			player.break_progress = 0;
			s_hitDelay = 5.0f / TICKS_PER_SEC;
		}
	} else if (!(held & KEY_R)) player.break_progress = 0;

	// L: open a workbench, kiln or crate; eat; or place the held block (repeats while held).
	s_placeWait -= dt;
	if ((down & KEY_L) || ((held & KEY_L) && s_placeWait <= 0)) {
		bool first = (down & KEY_L) != 0;
		s_placeWait = first ? 0.3f : 0.2f;
		const BlockDef* t = player.has_target ? &blocks[world_block(player.tx, player.ty, player.tz)] : NULL;
		if (first && t && t->ui && !sneak) {
			ui_open(t->ui, player.tx, player.ty, player.tz);
			return;
		}
		if (first && t == &blocks[B_STRAW_BED] && !sneak) { use_bed(player.tx, player.ty, player.tz); return; }
		if (first && eat_held()) return;
		Stack* h = player_held();
		if (h->count && items[h->id].tool == TOOL_HOE) {             // till the ground (wears the hoe)
			if (player.has_target && farm_till(player.tx, player.ty, player.tz) && ++h->used >= items[h->id].uses) {
				hud_message("Your %s broke", items[h->id].title);
				memset(h, 0, sizeof(*h));
			}
			return;
		}
		if (player.has_target && player.tface >= 0) place_held();
	}
}
