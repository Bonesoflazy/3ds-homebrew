// Farming: tilling with a hoe, and random ticks that grow crops and dry or wet tilled soil.
//
// Random ticks (as in the old games): every game tick, 3 random cells of every 16^3 section of every loaded chunk get
// a look, so a given block is looked at about once a minute. A crop ("grows" in blocks.txt) moves to its next stage
// on a look with a chance that depends on the ground: 1 in 2 on wet tilled soil, 1 in 5 on dry, 1 in 30 on anything
// else (wild grain), and only with light 9 or more (sky or torch). Grain has three steps to ripe: about 6 minutes on
// wet soil, 17 dry. Tilled soil turns wet or dry with water within 4 blocks (at its level or one up), and dry tilled
// soil with nothing planted goes back to soil on 1 look in 4.
#include <math.h>
#include <stdlib.h>
#include "game.h"

static u32 s_rng = 0x9E3779B9u;
static inline u32 rnd(void) { s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5; return s_rng; }

bool farm_wet(int x, int y, int z)
{
	for (int dy = 0; dy <= 1; dy++)
		for (int dx = -4; dx <= 4; dx++)
			for (int dz = -4; dz <= 4; dz++)
				if (world_block(x + dx, y + dy, z + dz) == B_WATER) return true;
	return false;
}

bool farm_till(int x, int y, int z)
{
	u8 b = world_block(x, y, z);
	if (blocks[b].replaceable && blocks[b].shape == SHAPE_CROSS) b = world_block(x, --y, z);   // aimed at grass on it
	if (b != B_TURF && b != B_SOIL) return false;
	u8 up = world_block(x, y + 1, z);
	if (up && !(blocks[up].replaceable && blocks[up].shape == SHAPE_CROSS)) return false;   // tall grass is cut away
	if (up) world_set_block(x, y + 1, z, 0, 0);
	world_set_block(x, y, z, farm_wet(x, y, z) ? B_TILLED_WET : B_TILLED, 0);
	audio_block(B_SOIL, SND_DIG, x + 0.5f, y + 1.0f, z + 0.5f);
	return true;
}

static void look_at(int x, int y, int z, u8 b, u8 light)
{
	const BlockDef* d = &blocks[b];
	if (d->grows) {
		int sky = light >> 4, blk = light & 15;
		if (sky < 9 && blk < 9) return;
		u8 below = world_block(x, y - 1, z);
		u32 odds = below == B_TILLED_WET ? 2 : below == B_TILLED ? 5 : 30;
		if (rnd() % odds == 0) world_set_block_soft(x, y, z, d->grows, 0);
	} else if (b == B_TILLED || b == B_TILLED_WET) {
		bool wet = farm_wet(x, y, z);
		u8 up = world_block(x, y + 1, z);
		if (up && blocks[up].solid) world_set_block_soft(x, y, z, B_SOIL, 0);          // buried
		else if (!wet && !up && rnd() % 4 == 0) world_set_block_soft(x, y, z, B_SOIL, 0);
		else if (wet != (b == B_TILLED_WET)) world_set_block_soft(x, y, z, wet ? B_TILLED_WET : B_TILLED, 0);
	}
}

void farm_tick(void)
{
	int count, pcx = (int)floor(player.x) >> 4, pcz = (int)floor(player.z) >> 4;
	Chunk* pool = world_pool(&count);
	for (int i = 0; i < count; i++) {
		Chunk* c = &pool[i];
		if (c->state != CH_LIT || abs(c->cx - pcx) > world.radius || abs(c->cz - pcz) > world.radius) continue;   // the drawn area
		for (int s = 0; s < SECTIONS; s++)
			for (int k = 0; k < 3; k++) {
				u32 r = rnd();
				int x = r & 15, z = (r >> 4) & 15, y = s * 16 + ((r >> 8) & 15);
				u8 b = c->blocks[BIDX(x, y, z)];
				if (!b || (!blocks[b].grows && b != B_TILLED && b != B_TILLED_WET)) continue;
				look_at(c->cx * 16 + x, y, c->cz * 16 + z, b, c->light[BIDX(x, y, z)]);
			}
	}
}
