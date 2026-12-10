// Save slots, settings, and writing to the SD card (the user's request, 2026-12-09: a main menu with save files, each
// with its own menu, flashbacks, and settings).
//
// sdmc:/3ds/ijusthitmyhead/
//   settings.txt          the menu's settings (key = value, written by the game)
//   save1/ save2/ save3/  one folder a save: chart.dat (day.c), seen.txt (the clips seen, one name a line) and
//                         night0001.pic ... (each night's last view, small: see save_photo)
// A chart.dat left from before the menu (in the folder itself) becomes save 1's.
//
// Every write goes through one background thread (SD writes are slow: a 34 KB save took about a second on hardware),
// from a copy of the data, in the order asked; each goes to NAME.tmp and is then renamed over NAME.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "game.h"

#define DIR_ROOT   "sdmc:/3ds/ijusthitmyhead"
#define MAX_JOBS   8
#define PIC_MAGIC  0x50484A49   // "IJHP"

Settings opt;
int      save_slot = 1;

// ---- the writer ---------------------------------------------------------------------------------------------------

typedef struct { char path[64]; void* data; size_t size; bool remove; } Job;
static Job           s_jobs[MAX_JOBS];
static int           s_head, s_count;
static LightLock     s_lock;
static LightEvent    s_wake, s_idle;
static Thread        s_thread;
static volatile bool s_quit, s_failed;

static bool write_now(const Job* j)
{
	if (j->remove) { remove(j->path); return true; }
	char tmp[72];
	snprintf(tmp, sizeof(tmp), "%s.tmp", j->path);
	FILE* f = fopen(tmp, "wb");
	if (!f) return false;
	bool ok = fwrite(j->data, 1, j->size, f) == j->size;
	ok = (fclose(f) == 0) && ok;
	if (!ok) { remove(tmp); return false; }
	remove(j->path);
	return rename(tmp, j->path) == 0;
}

static void writer(void* arg)
{
	(void)arg;
	for (;;) {
		LightLock_Lock(&s_lock);
		if (!s_count) {
			LightEvent_Signal(&s_idle);
			LightLock_Unlock(&s_lock);
			if (s_quit) return;
			LightEvent_Wait(&s_wake);
			continue;
		}
		Job j = s_jobs[s_head];
		LightLock_Unlock(&s_lock);
		if (!write_now(&j)) s_failed = true;
		free(j.data);
		LightLock_Lock(&s_lock);
		s_head = (s_head + 1) % MAX_JOBS;
		s_count--;
		LightLock_Unlock(&s_lock);
	}
}

static void queue_job(const char* path, const void* data, size_t size, bool rm)
{
	Job j = { .size = size, .remove = rm };
	snprintf(j.path, sizeof(j.path), "%s", path);
	if (!rm) {
		j.data = malloc(size ? size : 1);
		if (!j.data) { s_failed = true; return; }
		memcpy(j.data, data, size);
	}
	if (!s_thread) {   // no thread (out of memory): write it now
		if (!write_now(&j)) s_failed = true;
		free(j.data);
		return;
	}
	for (;;) {
		LightLock_Lock(&s_lock);
		if (s_count < MAX_JOBS) break;
		LightLock_Unlock(&s_lock);
		svcSleepThread(10 * 1000 * 1000);   // the queue is full: wait for a write to finish
	}
	s_jobs[(s_head + s_count) % MAX_JOBS] = j;
	s_count++;
	LightEvent_Clear(&s_idle);
	LightLock_Unlock(&s_lock);
	LightEvent_Signal(&s_wake);
}

void save_write(const char* path, const void* data, size_t size) { queue_job(path, data, size, false); }

void save_wait(void)
{
	if (!s_thread) return;
	for (;;) {
		LightLock_Lock(&s_lock);
		bool idle = s_count == 0;
		LightLock_Unlock(&s_lock);
		if (idle) return;
		LightEvent_Wait(&s_idle);
	}
}

bool save_failed(void) { return s_failed; }

// ---- slots ---------------------------------------------------------------------------------------------------------

void save_path(int slot, const char* file, char* out, size_t len)
{
	snprintf(out, len, DIR_ROOT "/save%d/%s", slot, file);
}

static void slot_dir(int slot)
{
	char dir[48];
	snprintf(dir, sizeof(dir), DIR_ROOT "/save%d", slot);
	mkdir(dir, 0777);
}

void save_use_slot(int slot)
{
	save_slot = slot;
	save_wait();   // writes for the slot before are done before reading this one
	slot_dir(slot);
	day_load_slot(slot);
	save_load_seen();
}

void save_delete_slot(int slot)
{
	save_wait();
	char dir[48];
	snprintf(dir, sizeof(dir), DIR_ROOT "/save%d", slot);
	DIR* d = opendir(dir);
	if (d) {
		struct dirent* e;
		char path[320];
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.') continue;
			snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
			remove(path);
		}
		closedir(d);
	}
	rmdir(dir);
}

// ---- clips seen ----------------------------------------------------------------------------------------------------

static char s_seen[MAX_SEEN][VIDEO_NAME_LEN];
static int  s_numSeen;

void save_load_seen(void)
{
	s_numSeen = 0;
	char path[64];
	save_path(save_slot, "seen.txt", path, sizeof(path));
	char* buf = text_read(path);
	if (!buf) return;
	char* cur = text_body(buf);
	for (char* line; (line = text_next_line(&cur)) && s_numSeen < MAX_SEEN; ) {
		char* w = text_skip_ws(line);
		text_trim_end(w);
		if (*w && *w != '#' && strlen(w) < VIDEO_NAME_LEN) snprintf(s_seen[s_numSeen++], VIDEO_NAME_LEN, "%s", w);
	}
	free(buf);
}

int save_seen(const char (**names)[VIDEO_NAME_LEN])
{
	*names = s_seen;
	return s_numSeen;
}

void save_saw(const char* name)
{
	for (int i = 0; i < s_numSeen; i++) if (!strcmp(s_seen[i], name)) return;
	if (s_numSeen >= MAX_SEEN) return;
	snprintf(s_seen[s_numSeen++], VIDEO_NAME_LEN, "%s", name);
	char buf[MAX_SEEN * (VIDEO_NAME_LEN + 1) + 64];
	int n = snprintf(buf, sizeof(buf), "# the clips this save has seen (its flashbacks); written by the game\n");
	for (int i = 0; i < s_numSeen; i++) n += snprintf(buf + n, sizeof(buf) - n, "%s\n", s_seen[i]);
	char path[64];
	save_path(save_slot, "seen.txt", path, sizeof(path));
	save_write(path, buf, n);
}

// ---- night photos --------------------------------------------------------------------------------------------------
// nightNNNN.pic: u32 magic, u32 day, float calm, float bright, then PIC_W x PIC_H RGB565 pixels, top row first. The
// last MAX_NIGHT_PICS nights are kept.

void save_photo(int day, MoodPoint mood, const u16* px)
{
	size_t size = 16 + PIC_W * PIC_H * 2;
	u8* buf = malloc(size);
	if (!buf) return;
	u32 head[4] = { PIC_MAGIC, (u32)day };
	memcpy(&head[2], &mood.calm, 4);
	memcpy(&head[3], &mood.bright, 4);
	memcpy(buf, head, 16);
	memcpy(buf + 16, px, PIC_W * PIC_H * 2);
	char name[24], path[64];
	snprintf(name, sizeof(name), "night%04d.pic", day);
	save_path(save_slot, name, path, sizeof(path));
	save_write(path, buf, size);
	free(buf);
	if (day > MAX_NIGHT_PICS) {   // the oldest one kept goes
		snprintf(name, sizeof(name), "night%04d.pic", day - MAX_NIGHT_PICS);
		save_path(save_slot, name, path, sizeof(path));
		queue_job(path, NULL, 0, true);
	}
}

int save_photo_days(int slot, int* days, int max)
{
	char dir[48];
	snprintf(dir, sizeof(dir), DIR_ROOT "/save%d", slot);
	DIR* d = opendir(dir);
	if (!d) return 0;
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d)) && n < max) {
		int day;
		if (sscanf(e->d_name, "night%d.pic", &day) == 1 && strstr(e->d_name, ".pic") && !strstr(e->d_name, ".tmp"))
			days[n++] = day;
	}
	closedir(d);
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && days[j - 1] > days[j]; j--) { int t = days[j]; days[j] = days[j - 1]; days[j - 1] = t; }
	return n;
}

bool save_load_photo(int slot, int day, MoodPoint* mood, u16* px)
{
	char name[24], path[64];
	snprintf(name, sizeof(name), "night%04d.pic", day);
	save_path(slot, name, path, sizeof(path));
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	u32 head[4];
	bool ok = fread(head, 16, 1, f) == 1 && head[0] == PIC_MAGIC && fread(px, PIC_W * PIC_H * 2, 1, f) == 1;
	fclose(f);
	if (ok) { memcpy(&mood->calm, &head[2], 4); memcpy(&mood->bright, &head[3], 4); }
	return ok;
}

// ---- settings ------------------------------------------------------------------------------------------------------

static void settings_line(const char* key, char* val)
{
	float f;
	if (!strcmp(key, "fps_counter")) { opt.fps_counter = strcmp(val, "off") != 0; return; }
	if (!text_float(val, &f)) return;
	if      (!strcmp(key, "brighten"))      opt.brighten = f;
	else if (!strcmp(key, "volume_music"))  opt.vol_music = f;
	else if (!strcmp(key, "volume_ambient")) opt.vol_ambient = f;
	else if (!strcmp(key, "volume_steps"))  opt.vol_steps = f;
	else if (!strcmp(key, "volume_heart"))  opt.vol_heart = f;
	else if (!strcmp(key, "pixel_size"))    opt.pixel = f;
	else if (!strcmp(key, "wobble"))        opt.wobble = f;
	else if (!strcmp(key, "warp"))          opt.warp = f;
	else if (!strcmp(key, "night_minutes")) opt.night_minutes = f;
}

// Clamped to what the menu offers.
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void settings_clamp(void)
{
	opt.brighten = clampf(opt.brighten, 0, 10);
	opt.vol_music = clampf(opt.vol_music, 0, 1);
	opt.vol_ambient = clampf(opt.vol_ambient, 0, 1);
	opt.vol_steps = clampf(opt.vol_steps, 0, 1);
	opt.vol_heart = clampf(opt.vol_heart, 0, 1);
	opt.pixel = clampf(opt.pixel, 1, 4);
	opt.wobble = clampf(opt.wobble, 0, 8);
	opt.warp = clampf(opt.warp, 0, 1);
	opt.night_minutes = clampf(opt.night_minutes, 0.25f, 30);
}

// The defaults are what game.txt and ui.txt say (read by their modules first); settings.txt, once the menu has
// written it, wins.
void save_init(void)
{
	LightLock_Init(&s_lock);
	LightEvent_Init(&s_wake, RESET_ONESHOT);
	LightEvent_Init(&s_idle, RESET_STICKY);
	LightEvent_Signal(&s_idle);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;   // below the game: it writes while the game waits for the screen
	s_thread = threadCreate(writer, NULL, 16 * 1024, prio, -2, false);

	mkdir("sdmc:/3ds", 0777);
	mkdir(DIR_ROOT, 0777);
	// Before the menu there was one chart, in the folder itself: it becomes save 1.
	FILE* old = fopen(DIR_ROOT "/chart.dat", "rb");
	if (old) {
		fclose(old);
		char path[64];
		save_path(1, "chart.dat", path, sizeof(path));
		FILE* there = fopen(path, "rb");
		if (there) fclose(there);
		else { slot_dir(1); rename(DIR_ROOT "/chart.dat", path); }
	}

	render_get_look(&opt.pixel, &opt.wobble, &opt.warp);
	audio_get_volumes(&opt.vol_music, &opt.vol_ambient, &opt.vol_steps, &opt.vol_heart);
	opt.night_minutes = day_length() / 60.0f;
	opt.fps_counter = ui.readout != READOUT_OFF;
	opt.brighten = 0;
	text_settings(DIR_ROOT "/settings.txt", settings_line);
	settings_clamp();
	settings_apply();
}

void settings_apply(void)
{
	settings_clamp();
	render_set_look((int)(opt.pixel + 0.5f), opt.wobble, opt.warp, opt.brighten);
	audio_set_volumes(opt.vol_music, opt.vol_ambient, opt.vol_steps, opt.vol_heart);
	day_set_length(opt.night_minutes * 60.0f);
	if (!opt.fps_counter) ui.readout = READOUT_OFF;
	else if (ui.readout == READOUT_OFF) ui.readout = READOUT_FPS;
}

void settings_save(void)
{
	char buf[640];
	int n = snprintf(buf, sizeof(buf),
		"# I Just Hit My Head's settings, written by the game's Settings page. Delete this file to go back to\n"
		"# what romfs/game.txt and ui.txt say.\n"
		"brighten = %g\nvolume_music = %g\nvolume_ambient = %g\nvolume_steps = %g\nvolume_heart = %g\n"
		"pixel_size = %g\nwobble = %g\nwarp = %g\nnight_minutes = %g\nfps_counter = %s\n",
		opt.brighten, opt.vol_music, opt.vol_ambient, opt.vol_steps, opt.vol_heart, opt.pixel, opt.wobble, opt.warp,
		opt.night_minutes, opt.fps_counter ? "on" : "off");
	save_write(DIR_ROOT "/settings.txt", buf, n);
}

void save_exit(void)
{
	if (!s_thread) return;
	save_wait();
	s_quit = true;
	LightEvent_Signal(&s_wake);
	threadJoin(s_thread, U64_MAX);
	threadFree(s_thread);
	s_thread = NULL;
}
