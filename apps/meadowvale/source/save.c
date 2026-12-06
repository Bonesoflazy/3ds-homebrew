// Save files live on the SD card so they work the same for the .cia and the .3dsx:
//   sdmc:/3ds/meadowvale/world1.sav ... world3.sav
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stddef.h>

// Older saves are exactly the first part of today's SaveData (new versions only add fields at the end).
#define SAVE_V2_SIZE offsetof(SaveData, map_id)
#define SAVE_V3_SIZE offsetof(SaveData, tips)
#define SAVE_V4_SIZE offsetof(SaveData, bag)
#define SAVE_V5_SIZE offsetof(SaveData, rep_gained_today)
#include "game.h"

#define SAVE_DIR "sdmc:/3ds/meadowvale"

// Version 1 layout (before farming). Kept so old worlds can be upgraded instead of lost.
typedef struct {
	u32   magic, version;
	u32   day;
	float minutes;
	float px, py;
	u32   facing;
	u32   play_frames;
	u8    met[MAX_NPCS];
} SaveDataV1;

static void slot_path(int slot, char* out, size_t n, const char* ext)
{
	snprintf(out, n, SAVE_DIR "/world%d.%s", slot + 1, ext);
}

void save_new(SaveData* out)
{
	memset(out, 0, sizeof(*out));
	out->magic      = SAVE_MAGIC;
	out->version    = SAVE_VERSION;
	out->day        = 1;
	out->minutes    = START_MINUTES;
	out->px         = PLAYER_START_TX * TILE;
	out->py         = PLAYER_START_TY * TILE;
	out->facing     = DIR_LEFT;
	out->story      = STORY_ARRIVED;
	out->reputation = REP_START;
	out->map_id     = MAP_WORLD;
	home_add_mess(out, MESS_START);
}

static bool read_file(const char* path, SaveData* out)
{
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	u32 header[2] = { 0, 0 };
	bool ok = fread(header, sizeof(header), 1, f) == 1 && header[0] == SAVE_MAGIC;
	if (ok) {
		rewind(f);
		if (header[1] == SAVE_VERSION) {
			ok = fread(out, sizeof(*out), 1, f) == 1;
		} else if (header[1] == 5) {
			save_new(out);   // defaults for the v6 fields
			ok = fread(out, SAVE_V5_SIZE, 1, f) == 1;
			out->version = SAVE_VERSION;
		} else if (header[1] == 4) {
			save_new(out);   // defaults for the v5 fields (empty bag; forage spawns on load)
			ok = fread(out, SAVE_V4_SIZE, 1, f) == 1;
			out->version = SAVE_VERSION;
		} else if (header[1] == 3) {
			save_new(out);   // defaults for the v4 fields
			ok = fread(out, SAVE_V3_SIZE, 1, f) == 1;
			out->version = SAVE_VERSION;
		} else if (header[1] == 2) {
			save_new(out);   // defaults for the v3 fields (outdoors, rested, a little mess)
			ok = fread(out, SAVE_V2_SIZE, 1, f) == 1;
			out->version = SAVE_VERSION;
		} else if (header[1] == 1) {
			SaveDataV1 old;
			ok = fread(&old, sizeof(old), 1, f) == 1;
			if (ok) {
				save_new(out);   // farming/story fields start fresh; the intro plays on load
				out->day         = old.day;
				out->minutes     = old.minutes;
				out->px          = old.px + LEGACY_MAP_SHIFT_X * TILE;
				out->py          = old.py;
				out->facing      = old.facing;
				out->play_frames = old.play_frames;
				memcpy(out->met, old.met, sizeof(out->met));
			}
		} else {
			ok = false;   // from a newer version of the game
		}
	}
	fclose(f);
	return ok;
}

bool save_load(int slot, SaveData* out)
{
	char path[64], tmp[64];
	slot_path(slot, path, sizeof(path), "sav");
	slot_path(slot, tmp, sizeof(tmp), "tmp");
	// Fall back to the temp file in case power was lost between deleting the old save and renaming the new one
	if (!read_file(path, out) && !read_file(tmp, out)) return false;

	// Sanity-check values so a damaged file can't put the game in a weird state
	SaveData* s = out;
	if (s->day < 1) s->day = 1;
	if (!(s->minutes >= 0 && s->minutes < 1440)) s->minutes = START_MINUTES;
	if (s->map_id > MAP_HOME) s->map_id = MAP_WORLD;
	int mw = s->map_id == MAP_HOME ? HOME_W : MAP_W, mh = s->map_id == MAP_HOME ? HOME_H : MAP_H;
	if (!(s->px >= 0 && s->px < mw * TILE && s->py >= 0 && s->py < mh * TILE)) {
		s->map_id = MAP_WORLD;
		s->px = PLAYER_START_TX * TILE;
		s->py = PLAYER_START_TY * TILE;
	}
	if (s->facing > DIR_UP) s->facing = DIR_DOWN;
	if (s->story > STORY_FARMING) s->story = STORY_FARMING;
	if (s->reputation < REP_MIN) s->reputation = REP_MIN;
	if (s->reputation > REP_MAX) s->reputation = REP_MAX;
	s->seed_sel %= NUM_CROPS;
	for (int ty = 0; ty < HOME_H; ty++)
		for (int tx = 0; tx < HOME_W; tx++)
			if (s->home_mess[ty][tx] > 2) s->home_mess[ty][tx] = 0;
	for (int i = 0; i < MAX_FORAGE; i++)
		if (s->forage[i].x >= MAP_W || s->forage[i].y >= MAP_H) s->forage[i].active = 0;
	for (int ty = 0; ty < MAP_H; ty++)
		for (int tx = 0; tx < MAP_W; tx++)
			if (s->farm[ty][tx].crop > NUM_CROPS) s->farm[ty][tx].crop = 0;
	return true;
}

bool save_write(int slot, const SaveData* in)
{
	mkdir("sdmc:/3ds", 0777);   // fine if they already exist
	mkdir(SAVE_DIR, 0777);

	// Write to a temp file first, then swap it in, so a crash mid-write can't corrupt the save
	char tmp[64], path[64];
	slot_path(slot, tmp, sizeof(tmp), "tmp");
	slot_path(slot, path, sizeof(path), "sav");
	FILE* f = fopen(tmp, "wb");
	if (!f) return false;
	bool ok = fwrite(in, sizeof(*in), 1, f) == 1;
	ok = (fclose(f) == 0) && ok;
	if (!ok) { remove(tmp); return false; }
	remove(path);
	return rename(tmp, path) == 0;
}

void save_delete(int slot)
{
	char path[64];
	slot_path(slot, path, sizeof(path), "sav");
	remove(path);
	slot_path(slot, path, sizeof(path), "tmp");
	remove(path);
}
