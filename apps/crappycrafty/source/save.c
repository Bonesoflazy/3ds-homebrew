// Saving to the SD card: sdmc:/3ds/crappycrafty/worlds/<name>/
//   level.txt          seed, time of day, the player (a commented key = value file)
//   r.<rx>.<rz>.bin    region files, 32 x 32 chunks each
// Only chunks that were changed are saved; the rest come back from the seed exactly as they were.
//
// Region file (little-endian): "DLVR", u32 version 1, then 1024 entries (u32 offset, u32 size), one per chunk
// (index = (cz & 31) * 32 + (cx & 31)); 0 = not saved. A chunk's data: its blocks then its meta, run-length
// coded as (count 1-255, value) byte pairs. A re-saved chunk is appended at the end of the file and its entry
// moved; the old copy just stays as unused space.
//
// SD writes are slow (about a second for 34 KB on the user's 3DS, see the workspace notes), so a thread on core 0,
// below the main thread, does them from copies. A chunk waiting to be written is found by load_chunk too, so
// walking away and straight back never reads stale data.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "game.h"

#define REGION_MAGIC 0x52564C44u   // "DLVR"
#define MAX_PENDING  48

typedef struct { int cx, cz; u8* data; } Pending;    // data: blocks then meta (2 x CHUNK_VOL)
static Pending s_q[MAX_PENDING];
static int s_qn;
static char* s_levelText;                             // a level.txt waiting to be written
static LightLock s_lock, s_io;
static LightEvent s_wake;
static Thread s_thread;
static volatile bool s_quit, s_writing;

static void region_path(char* out, size_t n, int cx, int cz)
{
	snprintf(out, n, "%s/r.%d.%d.bin", world.path, cx >> 5, cz >> 5);
}

static int rle(const u8* in, int n, u8* out)
{
	int o = 0;
	for (int i = 0; i < n;) {
		u8 v = in[i];
		int run = 1;
		while (i + run < n && run < 255 && in[i + run] == v) run++;
		out[o++] = (u8)run; out[o++] = v;
		i += run;
	}
	return o;
}

static bool unrle(const u8* in, int n, u8* out, int outn)
{
	int o = 0;
	for (int i = 0; i + 1 < n; i += 2) {
		int run = in[i];
		if (o + run > outn) return false;
		memset(out + o, in[i + 1], run);
		o += run;
	}
	return o == outn;
}

static void write_chunk(const Pending* p)
{
	static u8 packed[CHUNK_VOL * 4];
	int size = rle(p->data, CHUNK_VOL * 2, packed);
	char path[96];
	region_path(path, sizeof(path), p->cx, p->cz);
	LightLock_Lock(&s_io);
	FILE* f = fopen(path, "r+b");
	if (!f) {
		f = fopen(path, "w+b");
		if (f) {
			u32 head[2] = { REGION_MAGIC, 1 };
			fwrite(head, 4, 2, f);
			static u32 zero[2048];
			fwrite(zero, 4, 2048, f);
		}
	}
	if (f) {
		fseek(f, 0, SEEK_END);
		u32 at = (u32)ftell(f);
		fwrite(packed, 1, size, f);
		u32 entry[2] = { at, (u32)size };
		fseek(f, 8 + 8 * (((p->cz & 31) * 32) + (p->cx & 31)), SEEK_SET);
		fwrite(entry, 4, 2, f);
		fclose(f);
	}
	LightLock_Unlock(&s_io);
}

static void thread_main(void* arg)
{
	(void)arg;
	for (;;) {
		Pending p = { 0 };
		char* level = NULL;
		LightLock_Lock(&s_lock);
		if (s_qn > 0) { p = s_q[0]; s_writing = true; }   // stays in the queue (load_chunk can see it) until written
		else if (s_levelText) { level = s_levelText; s_levelText = NULL; s_writing = true; }
		LightLock_Unlock(&s_lock);
		if (p.data) {
			write_chunk(&p);
			LightLock_Lock(&s_lock);
			free(s_q[0].data);
			memmove(s_q, s_q + 1, sizeof(Pending) * (s_qn - 1));
			s_qn--;
			s_writing = false;
			LightLock_Unlock(&s_lock);
			continue;
		}
		if (level) {
			char path[96], tmp[100];
			snprintf(path, sizeof(path), "%s/level.txt", world.path);
			snprintf(tmp, sizeof(tmp), "%s/level.tmp", world.path);
			FILE* f = fopen(tmp, "wb");
			if (f) {
				fputs(level, f);
				fclose(f);
				remove(path);
				rename(tmp, path);
			}
			free(level);
			s_writing = false;
			continue;
		}
		if (s_quit) break;
		LightEvent_Wait(&s_wake);
	}
}

void save_start(void)
{
	LightLock_Init(&s_lock);
	LightLock_Init(&s_io);
	LightEvent_Init(&s_wake, RESET_ONESHOT);
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/crappycrafty", 0777);
	mkdir("sdmc:/3ds/crappycrafty/worlds", 0777);
	mkdir(world.path, 0777);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	s_quit = false;
	s_thread = threadCreate(thread_main, NULL, 32 * 1024, prio + 1, -2, false);
}

void save_stop(void)
{
	if (!s_thread) return;
	s_quit = true;
	LightEvent_Signal(&s_wake);
	threadJoin(s_thread, U64_MAX);
	threadFree(s_thread);
	s_thread = NULL;
}

void save_chunk(const Chunk* c)
{
	u8* data = malloc(CHUNK_VOL * 2);
	if (!data) return;
	memcpy(data, c->blocks, CHUNK_VOL);
	memcpy(data + CHUNK_VOL, c->meta, CHUNK_VOL);
	for (;;) {
		LightLock_Lock(&s_lock);
		// A newer copy of the same chunk replaces one still waiting (not the one being written).
		int start = s_writing ? 1 : 0;
		for (int i = start; i < s_qn; i++)
			if (s_q[i].cx == c->cx && s_q[i].cz == c->cz) { free(s_q[i].data); s_q[i].data = data; data = NULL; break; }
		if (data && s_qn < MAX_PENDING) { s_q[s_qn++] = (Pending){ c->cx, c->cz, data }; data = NULL; }
		LightLock_Unlock(&s_lock);
		if (!data) break;
		LightEvent_Signal(&s_wake);
		svcSleepThread(5000000);           // queue full: wait for the SD card
	}
	LightEvent_Signal(&s_wake);
}

bool load_chunk(Chunk* c)
{
	// A copy still waiting to be written is the newest.
	bool found = false;
	LightLock_Lock(&s_lock);
	for (int i = s_qn - 1; i >= 0 && !found; i--)
		if (s_q[i].cx == c->cx && s_q[i].cz == c->cz) {
			memcpy(c->blocks, s_q[i].data, CHUNK_VOL);
			memcpy(c->meta, s_q[i].data + CHUNK_VOL, CHUNK_VOL);
			found = true;
		}
	LightLock_Unlock(&s_lock);
	if (found) return true;

	char path[96];
	region_path(path, sizeof(path), c->cx, c->cz);
	LightLock_Lock(&s_io);
	FILE* f = fopen(path, "rb");
	bool ok = false;
	if (f) {
		u32 head[2], entry[2];
		if (fread(head, 4, 2, f) == 2 && head[0] == REGION_MAGIC) {
			fseek(f, 8 + 8 * (((c->cz & 31) * 32) + (c->cx & 31)), SEEK_SET);
			if (fread(entry, 4, 2, f) == 2 && entry[0] && entry[1] && entry[1] <= CHUNK_VOL * 4) {
				static u8 packed[CHUNK_VOL * 4];
				fseek(f, entry[0], SEEK_SET);
				if (fread(packed, 1, entry[1], f) == entry[1]) {
					static u8 both[CHUNK_VOL * 2];
					if (unrle(packed, entry[1], both, CHUNK_VOL * 2)) {
						memcpy(c->blocks, both, CHUNK_VOL);
						memcpy(c->meta, both + CHUNK_VOL, CHUNK_VOL);
						ok = true;
					}
				}
			}
		}
		fclose(f);
	}
	LightLock_Unlock(&s_io);
	return ok;
}

int save_queue_len(void) { return s_qn + (s_levelText ? 1 : 0); }

// ---- level.txt ---------------------------------------------------------------------------------------
void tb_printf(char** buf, int* len, int* cap, const char* fmt, ...)
{
	if (!*buf) return;
	for (;;) {
		va_list ap;
		va_start(ap, fmt);
		int n = vsnprintf(*buf + *len, *cap - *len, fmt, ap);
		va_end(ap);
		if (n < 0) return;
		if (n < *cap - *len) { *len += n; return; }
		int nc = *cap * 2 + n + 64;
		char* nb = realloc(*buf, nc);
		if (!nb) { (*buf)[*len] = '\0'; return; }
		*buf = nb;
		*cap = nc;
	}
}

// Everything about the world that isn't blocks: the clock, the player and what they carry, dropped items,
// kilns and crates. Built here, written by the save thread.
bool save_level(void)
{
	int cap = 8192, len = 0;
	char* t = malloc(cap);
	if (!t) return false;
	t[0] = '\0';
	tb_printf(&t, &len, &cap, "# Crappy Crafty world (written by the game)\nseed = %lu\ntime = %lld\n",
	          (unsigned long)world.seed, (long long)world.time);
	if (world.has_spawn) tb_printf(&t, &len, &cap, "spawn = %d %d\n", world.spawn_x, world.spawn_z);
	if (player.has_death) tb_printf(&t, &len, &cap, "death_at = %d %d\n", player.death_x, player.death_z);
	if (world.has_bed) tb_printf(&t, &len, &cap, "bed = %d %d %d\n", world.bed_x, world.bed_y, world.bed_z);
	tb_printf(&t, &len, &cap, "player = %.3f %.3f %.3f\nlook = %.4f %.4f\nhotbar_slot = %d\nhealth = %d\nfire = %d\ndead = %d\n",
	          player.x, player.y, player.z, player.yaw, player.pitch, player.hotbar_sel, player.health, player.fire,
	          player.dead ? 1 : 0);
	tb_printf(&t, &len, &cap, "inv =");
	char s[64];
	for (int i = 0; i < INV_SLOTS; i++) {
		if (!player.inv[i].count) continue;
		stack_text(&player.inv[i], s, sizeof(s));
		tb_printf(&t, &len, &cap, " %d:%s", i, s);
	}
	tb_printf(&t, &len, &cap, "\n");
	ents_save(&t, &len, &cap);
	be_save(&t, &len, &cap);
	LightLock_Lock(&s_lock);
	free(s_levelText);
	s_levelText = t;
	LightLock_Unlock(&s_lock);
	LightEvent_Signal(&s_wake);
	return true;
}

static bool s_levelFound;
static void level_key(const char* key, char* val)
{
	s_levelFound = true;
	if (!strcmp(key, "seed")) world.seed = (u32)strtoul(val, NULL, 10);
	else if (!strcmp(key, "time")) world.time = strtoll(val, NULL, 10);
	else if (!strcmp(key, "spawn")) {
		if (sscanf(val, "%d %d", &world.spawn_x, &world.spawn_z) == 2) world.has_spawn = true;
	} else if (!strcmp(key, "bed")) {
		if (sscanf(val, "%d %d %d", &world.bed_x, &world.bed_y, &world.bed_z) == 3) world.has_bed = true;
	} else if (!strcmp(key, "death_at")) {
		if (sscanf(val, "%d %d", &player.death_x, &player.death_z) == 2) player.has_death = true;
	} else if (!strcmp(key, "player")) {
		double x, y, z;
		if (sscanf(val, "%lf %lf %lf", &x, &y, &z) == 3) { player.x = x; player.y = y; player.z = z; player.spawned = true; }
	} else if (!strcmp(key, "look")) sscanf(val, "%f %f", &player.yaw, &player.pitch);
	else if (!strcmp(key, "hotbar_slot")) player.hotbar_sel = abs(atoi(val)) % 9;
	else if (!strcmp(key, "health")) { int h = atoi(val); player.health = h < 1 ? 1 : h > MAX_HEALTH ? MAX_HEALTH : h; }
	else if (!strcmp(key, "fire")) player.fire = atoi(val);
	else if (!strcmp(key, "dead")) player.dead = atoi(val) != 0;
	else if (!strcmp(key, "inv")) {
		char* save = NULL;
		for (char* w = strtok_r(val, " \t", &save); w; w = strtok_r(NULL, " \t", &save)) {
			char* colon = strchr(w, ':');
			if (!colon) continue;
			int slot = atoi(w);
			if (slot >= 0 && slot < INV_SLOTS) stack_parse(colon + 1, &player.inv[slot]);
		}
	} else if (!strcmp(key, "drop")) ents_load_line(val);
	else if (!strcmp(key, "kiln")) be_load_line(BE_KILN, val);
	else if (!strcmp(key, "crate")) be_load_line(BE_CRATE, val);
}

bool load_level(void)
{
	char path[96];
	snprintf(path, sizeof(path), "%s/level.txt", world.path);
	s_levelFound = false;
	return text_settings(path, level_key) && s_levelFound;
}
