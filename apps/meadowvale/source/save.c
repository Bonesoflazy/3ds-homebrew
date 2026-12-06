// Save files live on the SD card so they work the same for the .cia and the .3dsx:
//   sdmc:/3ds/meadowvale/world1.sav ... world3.sav
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stddef.h>

#include "game.h"

// Versions 2-6: the farm/house grids were stored at the map size of the time (58x30 world, 12x7 house). This is a
// frozen copy of that layout (sizes written out, so changing MAP_W etc. can never alter it); versions 2-5 are a prefix of
// it, because fields were only ever added at the end. The asserts are the offsets the real v6 build had.
typedef struct {
	u32   magic, version;
	u32   day;
	float minutes;
	float px, py;
	u32   facing;
	u32   play_frames;
	u8    met[8];
	u32   story;
	s32   money;
	s32   reputation;
	u32   seeds[3];
	u32   crops[3];
	u32   upgrades;
	u32   seed_sel;
	u32   sold_today;
	u32   day_flags;
	u32   total_sold;
	FarmCell farm[30][58];
	u32   map_id;                     // v3
	u32   nights_awake;
	u32   well_rested;
	u8    home_mess[7][12];
	u32   tips;                       // v4
	BagSlot    bag[32];               // v5
	ForageSpot forage[24];
	u32   forage_day;
	u32   gifted_today;
	u32   quests;
	u32   rocks_greeted;
	u32   fish_caught;
	s32   rep_gained_today;           // v6
} SaveDataV6;
_Static_assert(offsetof(SaveDataV6, farm) == 96 && offsetof(SaveDataV6, map_id) == 7056 && offsetof(SaveDataV6, home_mess) == 7068 &&
               offsetof(SaveDataV6, tips) == 7152 && offsetof(SaveDataV6, bag) == 7156 &&
               offsetof(SaveDataV6, rep_gained_today) == 7624 && sizeof(SaveDataV6) == 7628, "v6 save layout must never change");
_Static_assert(sizeof(((SaveData*)0)->met) == 8 && NUM_CROPS == 3 && BAG_SLOTS == 32 && MAX_FORAGE == 24,
               "upgrade_old() copies these arrays as-is: if a size changes, copy them element by element instead");

// How much of a SaveDataV6 a save of version v (2..6) holds
static size_t old_save_size(u32 v)
{
	switch (v) {
	case 2:  return offsetof(SaveDataV6, map_id);
	case 3:  return offsetof(SaveDataV6, tips);
	case 4:  return offsetof(SaveDataV6, bag);
	case 5:  return offsetof(SaveDataV6, rep_gained_today);
	default: return sizeof(SaveDataV6);
	}
}

// Copy a v2-v6 save into today's layout. Fields that version didn't have keep save_new()'s defaults.
static void upgrade_old(const SaveDataV6* o, u32 v, SaveData* out)
{
	save_new(out);
	out->day = o->day; out->minutes = o->minutes; out->px = o->px; out->py = o->py;
	out->facing = o->facing; out->play_frames = o->play_frames;
	memcpy(out->met, o->met, sizeof(out->met));
	out->story = o->story; out->money = o->money; out->reputation = o->reputation;
	memcpy(out->seeds, o->seeds, sizeof(out->seeds));
	memcpy(out->crops, o->crops, sizeof(out->crops));
	out->upgrades = o->upgrades; out->seed_sel = o->seed_sel; out->sold_today = o->sold_today;
	out->day_flags = o->day_flags; out->total_sold = o->total_sold;
	for (int ty = 0; ty < 30; ty++)
		for (int tx = 0; tx < 58; tx++) out->farm[ty][tx] = o->farm[ty][tx];
	if (v >= 3) {
		out->map_id = o->map_id; out->nights_awake = o->nights_awake; out->well_rested = o->well_rested;
		memset(out->home_mess, 0, sizeof(out->home_mess));
		for (int ty = 0; ty < 7; ty++)
			for (int tx = 0; tx < 12; tx++) out->home_mess[ty][tx] = o->home_mess[ty][tx];
	}
	if (v >= 4) out->tips = o->tips;
	if (v >= 5) {
		memcpy(out->bag, o->bag, sizeof(out->bag));
		memcpy(out->forage, o->forage, sizeof(out->forage));
		out->forage_day = o->forage_day; out->gifted_today = o->gifted_today; out->quests = o->quests;
		out->rocks_greeted = o->rocks_greeted; out->fish_caught = o->fish_caught;
	}
	if (v >= 6) out->rep_gained_today = o->rep_gained_today;
}

// Version 7 onwards: fields are only added at the end of SaveData, so an older v7+ save is a prefix of today's struct.
// This is how much of it each version held (add a case when SAVE_VERSION goes up).
static size_t prefix_size(u32 v)
{
	switch (v) {
	case 7:  return offsetof(SaveData, fest_day);
	default: return sizeof(SaveData);
	}
}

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
		} else if (header[1] >= 7 && header[1] < SAVE_VERSION) {
			save_new(out);   // fields that version didn't have keep their defaults
			ok = fread(out, prefix_size(header[1]), 1, f) == 1;
			out->version = SAVE_VERSION;
		} else if (header[1] >= 2 && header[1] <= 6) {
			static SaveDataV6 old;   // static: ~7 KB
			memset(&old, 0, sizeof(old));
			ok = fread(&old, old_save_size(header[1]), 1, f) == 1;
			if (ok) upgrade_old(&old, header[1], out);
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
	save_wait();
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
	// Grids: clear anything outside the current maps (they may have been made smaller since this save was written)
	for (int ty = 0; ty < SAVE_MAX_HOME_H; ty++)
		for (int tx = 0; tx < SAVE_MAX_HOME_W; tx++)
			if (s->home_mess[ty][tx] > 2 || tx >= HOME_W || ty >= HOME_H) s->home_mess[ty][tx] = 0;
	for (int i = 0; i < MAX_FORAGE; i++)
		if (s->forage[i].x >= MAP_W || s->forage[i].y >= MAP_H) s->forage[i].active = 0;
	static const FarmCell empty;
	for (int ty = 0; ty < SAVE_MAX_MAP_H; ty++)
		for (int tx = 0; tx < SAVE_MAX_MAP_W; tx++) {
			if (tx >= MAP_W || ty >= MAP_H) s->farm[ty][tx] = empty;
			else if (s->farm[ty][tx].crop > NUM_CROPS) s->farm[ty][tx].crop = 0;
		}
	return true;
}

// The actual write. Only ever runs on one thread at a time (the save thread, or the caller after save_wait()).
static bool write_file(int slot, const SaveData* in)
{
	static bool dirs_made;
	if (!dirs_made) {
		mkdir("sdmc:/3ds", 0777);   // fine if they already exist
		mkdir(SAVE_DIR, 0777);
		dirs_made = true;
	}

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

// ------------------------------------------------------------------------------------------------
// Saving in the background. SD card writes take long enough (up to about a second) to freeze the game, so
// save_write_async() copies the state and a low-priority thread writes it while the game keeps running.
// Every other save function first waits for that write to finish, so nothing reads a half-written file.
// If the thread can't be started (or on the PC test build), saves are simply written straight away.
// ------------------------------------------------------------------------------------------------
#ifdef __3DS__
static Thread     bg_thread;
static LightLock  bg_lock;
static LightEvent bg_wake;
static SaveData   bg_queued, bg_writing;   // ~34 KB each: the latest request, and the copy being written
static int        bg_slot;
static volatile bool bg_pending, bg_busy, bg_stop, bg_failed;

static void bg_main(void* arg)
{
	(void)arg;
	for (;;) {
		LightEvent_Wait(&bg_wake);
		for (;;) {
			LightLock_Lock(&bg_lock);
			if (!bg_pending) { LightLock_Unlock(&bg_lock); break; }
			bg_writing = bg_queued;          // newer requests can queue up while this one is written
			int slot   = bg_slot;
			bg_pending = false;
			bg_busy    = true;
			LightLock_Unlock(&bg_lock);

			bool ok = write_file(slot, &bg_writing);

			LightLock_Lock(&bg_lock);
			bg_busy = false;
			if (!ok) bg_failed = true;
			LightLock_Unlock(&bg_lock);
		}
		if (bg_stop) return;
	}
}

static bool bg_start(void)
{
	if (bg_thread) return true;
	LightLock_Init(&bg_lock);
	LightEvent_Init(&bg_wake, RESET_ONESHOT);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;   // lower priority than the game: it runs while the game waits for the screen
	bg_thread = threadCreate(bg_main, NULL, 32 * 1024, prio, -2, false);
	return bg_thread != NULL;
}

void save_wait(void)
{
	if (!bg_thread) return;
	for (;;) {
		LightLock_Lock(&bg_lock);
		bool idle = !bg_pending && !bg_busy;
		LightLock_Unlock(&bg_lock);
		if (idle) return;
		svcSleepThread(1000000);   // 1 ms, letting the save thread run
	}
}

bool save_write_async(int slot, const SaveData* in)
{
	if (!bg_start()) return write_file(slot, in);
	LightLock_Lock(&bg_lock);
	bg_queued  = *in;
	bg_slot    = slot;
	bg_pending = true;
	LightLock_Unlock(&bg_lock);
	LightEvent_Signal(&bg_wake);
	return true;
}

bool save_take_failure(void)
{
	if (!bg_thread) return false;
	LightLock_Lock(&bg_lock);
	bool failed = bg_failed;
	bg_failed = false;
	LightLock_Unlock(&bg_lock);
	return failed;
}

void save_shutdown(void)
{
	if (!bg_thread) return;
	save_wait();
	bg_stop = true;
	LightEvent_Signal(&bg_wake);
	threadJoin(bg_thread, U64_MAX);
	threadFree(bg_thread);
	bg_thread = NULL;
}
#else
void save_wait(void) {}
bool save_write_async(int slot, const SaveData* in) { return write_file(slot, in); }
bool save_take_failure(void) { return false; }
void save_shutdown(void) {}
#endif

bool save_write(int slot, const SaveData* in)
{
	save_wait();
	return write_file(slot, in);
}

void save_delete(int slot)
{
	save_wait();
	char path[64];
	slot_path(slot, path, sizeof(path), "sav");
	remove(path);
	slot_path(slot, path, sizeof(path), "tmp");
	remove(path);
}
