// Your house: mess (dust / clutter) that builds up every day and can be cleaned as a night chore.
#include <stdlib.h>
#include "game.h"

int home_mess_count(const SaveData* st)
{
	int n = 0;
	for (int ty = 0; ty < HOME_H; ty++)
		for (int tx = 0; tx < HOME_W; tx++)
			n += st->home_mess[ty][tx] != 0;
	return n;
}

void home_add_mess(SaveData* st, int count)
{
	for (int tries = 0; count > 0 && tries < 300; tries++) {
		if (home_mess_count(st) >= MESS_MAX) return;
		int tx = rand() % HOME_W, ty = rand() % HOME_H;
		int t = map_tile_in(MAP_HOME, tx, ty);
		bool entry = tx == HOME_ENTRY_TX && ty == HOME_ENTRY_TY;
		if ((t == T_FLOOR || t == T_RUG) && !entry && !st->home_mess[ty][tx]) {
			st->home_mess[ty][tx] = 1 + rand() % 2;   // 1 = dust, 2 = clutter
			count--;
		}
	}
}
