// Forage: each morning, the items in items.txt with "forage = N" are scattered on open ground.
// Walking over one picks it up (play.c).
#include <stdlib.h>
#include "game.h"

static bool good_spot(const SaveData* st, int area, int tx, int ty)
{
	if (area == AREA_FARM && tx >= VILLAGE_MIN_TX - 1) return false;   // the tree line is column 18
	if (area == AREA_VILLAGE && tx < VILLAGE_MIN_TX) return false;
	if (map_in_fest_area(tx, ty)) return false;                         // the festival grounds are locked most days
	int t = map_tile_in(MAP_WORLD, tx, ty);
	if (t != T_GRASS && t != T_FLOWERS && t != T_SAND) return false;
	if (map_char_in(MAP_WORLD, tx, ty) == '*') return false;            // not in Mira's starpetals
	for (int i = 0; i < npc_count; i++)                                  // not where a villager stands
		if (abs(npc_defs[i].tx - tx) <= 1 && abs(npc_defs[i].ty - ty) <= 1) return false;
	if (tx == PLAYER_START_TX && ty == PLAYER_START_TY) return false;
	for (int i = 0; i < MAX_FORAGE; i++)
		if (st->forage[i].active && st->forage[i].x == tx && st->forage[i].y == ty) return false;
	return true;
}

void forage_spawn(SaveData* st)
{
	for (int i = 0; i < MAX_FORAGE; i++) st->forage[i].active = 0;
	st->forage_day = st->day;

	int slot = 0;
	for (int it = 0; it < item_count && slot < MAX_FORAGE; it++) {
		for (int k = 0; k < items[it].forage && slot < MAX_FORAGE; k++) {
			for (int tries = 0; tries < 80; tries++) {
				int tx = 1 + rand() % (MAP_W - 2), ty = 1 + rand() % (MAP_H - 2);
				if (!good_spot(st, items[it].area, tx, ty)) continue;
				st->forage[slot++] = (ForageSpot){ items[it].hash, (u8)tx, (u8)ty, 1, 0 };
				break;
			}
		}
	}
}

int forage_at(const SaveData* st, int tx, int ty)
{
	for (int i = 0; i < MAX_FORAGE; i++)
		if (st->forage[i].active && st->forage[i].x == tx && st->forage[i].y == ty) return i;
	return -1;
}
