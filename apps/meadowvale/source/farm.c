// Farming: crop definitions, tilling / planting / watering / harvesting, and overnight growth.
#include <stdio.h>
#include <stdlib.h>
#include "game.h"

// Art for crop c lives in tiles.png cells T_CROP_FIRST + c*4 .. +3 (seed, sprout, growing, ripe),
// and its seed packet icon in cell T_SEED_FIRST + c.
const CropDef crop_defs[NUM_CROPS] = {
	//  key            name           plural           seed  sell  days
	{ "starroot",    "Starroot",    "Starroots",      10,   16,   2 },
	{ "glowberry",   "Glowberry",   "Glowberries",    20,   34,   3 },
	{ "lava_pepper", "Lava Pepper", "Lava Peppers",   40,   72,   4 },
};

bool farm_is_ripe(const FarmCell* c)
{
	return c->crop && c->growth >= crop_defs[c->crop - 1].days;
}

int farm_stage(const FarmCell* c)
{
	if (!c->crop || c->growth == 0) return 0;
	if (farm_is_ripe(c)) return CROP_STAGES - 1;
	int s = 1 + (c->growth * 2) / crop_defs[c->crop - 1].days;   // spread the in-between days over stages 1-2
	return s > CROP_STAGES - 2 ? CROP_STAGES - 2 : s;
}

bool farm_field_open(const SaveData* st, int tx, int ty)
{
	if (!map_is_farmland(tx, ty) || st->story < STORY_FARMING) return false;
	return !map_is_field2(tx, ty) || (st->upgrades & UPG_FIELD2);
}

static bool water_cell(SaveData* st, int tx, int ty)
{
	if (!farm_field_open(st, tx, ty)) return false;
	FarmCell* c = &st->farm[ty][tx];
	if (!c->crop || farm_is_ripe(c) || (c->flags & FARM_WATERED)) return false;
	c->flags |= FARM_WATERED;
	return true;
}

void farm_use(SaveData* st, int tx, int ty, int facing, char* msg, size_t n)
{
	if (map_is_field2(tx, ty) && !(st->upgrades & UPG_FIELD2)) {
		snprintf(msg, n, "This field is overgrown. Tobin might lease it to you.");
		return;
	}
	if (!farm_field_open(st, tx, ty)) { msg[0] = '\0'; return; }

	FarmCell* c = &st->farm[ty][tx];
	if (c->flags & FARM_PEST) {
		c->flags &= ~FARM_PEST;
		snprintf(msg, n, "You shoo the moon-mites off the %s!", crop_defs[c->crop ? c->crop - 1 : 0].name);
		return;
	}
	if (!(c->flags & FARM_TILLED)) {
		c->flags |= FARM_TILLED;
		snprintf(msg, n, "You till the soil.");
		return;
	}
	if (!c->crop) {
		int s = st->seed_sel % NUM_CROPS;
		if (st->seeds[s] == 0) {
			snprintf(msg, n, "No %s seeds. Mira sells them. (L/R: switch seed)", crop_defs[s].name);
			return;
		}
		st->seeds[s]--;
		c->crop   = s + 1;
		c->growth = 0;
		snprintf(msg, n, "Planted %s. Water it every day! (%lu seeds left)", crop_defs[s].name, (unsigned long)st->seeds[s]);
		return;
	}
	if (farm_is_ripe(c)) {
		int k = c->crop - 1;
		st->crops[k]++;
		c->crop = 0;
		c->growth = 0;
		snprintf(msg, n, "Harvested a %s! (%lu in your bag)", crop_defs[k].name, (unsigned long)st->crops[k]);
		return;
	}
	if (!(c->flags & FARM_WATERED)) {
		int count = water_cell(st, tx, ty) ? 1 : 0;
		if (st->upgrades & UPG_BIG_CAN) {   // also water the two plants beside this one
			bool vertical = facing == DIR_UP || facing == DIR_DOWN;
			count += water_cell(st, tx + (vertical ? -1 : 0), ty + (vertical ? 0 : -1));
			count += water_cell(st, tx + (vertical ? 1 : 0),  ty + (vertical ? 0 : 1));
		}
		if (count > 1) snprintf(msg, n, "Watered %d plants.", count);
		else           snprintf(msg, n, "Watered. It'll grow overnight.");
		return;
	}
	int left = crop_defs[c->crop - 1].days - c->growth;
	snprintf(msg, n, "Already watered today. Ripe in %d more day%s.", left, left == 1 ? "" : "s");
}

void farm_new_day(SaveData* st)
{
	for (int ty = 0; ty < MAP_H; ty++) {
		for (int tx = 0; tx < MAP_W; tx++) {
			FarmCell* c = &st->farm[ty][tx];
			// Mites eat tonight's growth, then move on
			if (c->crop && (c->flags & FARM_WATERED) && !farm_is_ripe(c) && !(c->flags & FARM_PEST)) c->growth++;
			c->flags &= ~(FARM_WATERED | FARM_PEST);
		}
	}
}

// Moon-mites land on some growing crops (tuning.txt: pests, pest_chance)
int farm_spawn_pests(SaveData* st)
{
	if (!tuning.pests) return 0;
	int count = 0;
	for (int ty = 0; ty < MAP_H; ty++) {
		for (int tx = 0; tx < MAP_W; tx++) {
			FarmCell* c = &st->farm[ty][tx];
			if (!c->crop || farm_is_ripe(c)) continue;
			if (rand() % 100 < tuning.pest_chance) { c->flags |= FARM_PEST; count++; }
		}
	}
	return count;
}
