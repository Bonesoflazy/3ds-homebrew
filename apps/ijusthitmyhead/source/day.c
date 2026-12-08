// Days and the mood chart.
//
// A day is one night of dreaming. While you dream, day_track() adds up each dream's mood weighted by the time spent
// there; when the day ends, the average is that day's point on the chart. Where you start dreaming the next night
// leans toward dreams whose mood is near your last few days.
//
// The chart is saved to sdmc:/3ds/ijusthitmyhead/chart.dat once a day, on a background thread (SD writes are slow).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "game.h"

#define SAVE_DIR     "sdmc:/3ds/ijusthitmyhead"
#define SAVE_PATH    SAVE_DIR "/chart.dat"
#define SAVE_TMP     SAVE_DIR "/chart.tmp"
#define SAVE_MAGIC   0x4A484D49   // "IMHJ"
#define SAVE_VERSION 1

#define MAX_WAKE     32
#define WAKE_LEN     96
#define RECENT_DAYS  3            // how many recent days steer tonight's first dream
#define MOOD_JITTER  4.0f         // randomness added to that target, in chart units

typedef struct {
	u32       magic;
	u32       version;
	u32       days_total;      // days ever finished (can exceed count once old days drop off)
	u32       count;           // points stored in days[]
	MoodPoint days[MAX_DAYS];  // oldest first
} ChartSave;

static ChartSave s_chart;
static char      s_first[NAME_LEN] = "garden";
static bool      s_always_first;     // game.txt night_start = first_dream: every night starts there
static float     s_day_seconds = 8 * 60.0f;
static char      s_wake[MAX_WAKE][WAKE_LEN];
static bool      s_wake_fall[MAX_WAKE];
static int       s_numWake;
static const char* s_wakeNow = "";

static char      s_names[MAX_DREAMS][NAME_LEN];
static MoodPoint s_moods[MAX_DREAMS];
static int       s_numDreams;
static Dream     s_scratch;          // for reading each dream's mood at start-up

static double    s_sumCalm, s_sumBright, s_sumTime;

// ---- text files --------------------------------------------------------------------------------

static void game_setting(const char* key, char* val)
{
	float f;
	if (!strcmp(key, "first_dream") && *val && strlen(val) < NAME_LEN) snprintf(s_first, sizeof(s_first), "%s", val);
	else if (!strcmp(key, "day_minutes") && text_float(val, &f) && f > 0.05f) s_day_seconds = f * 60.0f;
	else if (!strcmp(key, "night_start")) s_always_first = !strcmp(val, "first_dream");
}

static void load_game_txt(void) { text_settings("romfs:/game.txt", game_setting); }

static void load_wake_txt(void)
{
	char* buf = text_read("romfs:/wake.txt");
	if (buf) {
		char* cur = text_body(buf);
		char* line;
		while ((line = text_next_line(&cur)) && s_numWake < MAX_WAKE) {
			char* t = text_skip_ws(line);
			if (!*t || *t == '#') continue;
			bool fall = !strncmp(t, "fall:", 5);
			if (fall) t = text_skip_ws(t + 5);
			snprintf(s_wake[s_numWake], WAKE_LEN, "%s", t);
			s_wake_fall[s_numWake++] = fall;
		}
		free(buf);
	}
	if (s_numWake == 0) { snprintf(s_wake[0], WAKE_LEN, "You wake up."); s_numWake = 1; }
}

static void load_moods(void)
{
	s_numDreams = dream_list(s_names, MAX_DREAMS);
	for (int i = 0; i < s_numDreams; i++) {
		char err[8];
		if (dream_load(&s_scratch, s_names[i], err, sizeof(err))) {
			s_moods[i].calm = s_scratch.mood_calm;
			s_moods[i].bright = s_scratch.mood_bright;
		} else {
			s_moods[i].calm = s_moods[i].bright = 0.0f;
		}
	}
}

// ---- saving ------------------------------------------------------------------------------------

static Thread        s_thread;
static ChartSave     s_writing;
static volatile bool s_failed;

static bool write_file(const ChartSave* c)
{
	mkdir("sdmc:/3ds", 0777);   // fine if they already exist
	mkdir(SAVE_DIR, 0777);
	FILE* f = fopen(SAVE_TMP, "wb");
	if (!f) return false;
	// Only the stored days are written; reading fills the rest with zeros.
	size_t size = offsetof(ChartSave, days) + c->count * sizeof(MoodPoint);
	bool ok = fwrite(c, size, 1, f) == 1;
	ok = (fclose(f) == 0) && ok;
	if (!ok) { remove(SAVE_TMP); return false; }
	remove(SAVE_PATH);
	return rename(SAVE_TMP, SAVE_PATH) == 0;
}

static void save_thread(void* arg)
{
	(void)arg;
	if (!write_file(&s_writing)) s_failed = true;
}

void day_shutdown(void)
{
	if (!s_thread) return;
	threadJoin(s_thread, U64_MAX);
	threadFree(s_thread);
	s_thread = NULL;
}

static void save_async(void)
{
	day_shutdown();   // one write at a time
	s_writing = s_chart;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;   // below the game: it runs while the game waits for the screen
	s_thread = threadCreate(save_thread, NULL, 16 * 1024, prio, -2, false);
	if (!s_thread && !write_file(&s_writing)) s_failed = true;
}

static void load_save(void)
{
	memset(&s_chart, 0, sizeof(s_chart));
	FILE* f = fopen(SAVE_PATH, "rb");
	if (f) {
		size_t n = fread(&s_chart, 1, sizeof(s_chart), f);
		fclose(f);
		if (n < offsetof(ChartSave, days) || s_chart.magic != SAVE_MAGIC || s_chart.version != SAVE_VERSION ||
		    s_chart.count > MAX_DAYS || n < offsetof(ChartSave, days) + s_chart.count * sizeof(MoodPoint))
			memset(&s_chart, 0, sizeof(s_chart));
	}
	s_chart.magic = SAVE_MAGIC;
	s_chart.version = SAVE_VERSION;
}

// ---- days --------------------------------------------------------------------------------------

void day_init(void)
{
	load_game_txt();
	load_wake_txt();
	load_moods();
	load_save();
	day_begin();
}

void day_begin(void) { s_sumCalm = s_sumBright = s_sumTime = 0.0; }

float day_length(void) { return s_day_seconds; }

int day_number(void) { return (int)s_chart.days_total + 1; }

void day_track(const Dream* d, float dt)
{
	s_sumCalm += d->mood_calm * dt;
	s_sumBright += d->mood_bright * dt;
	s_sumTime += dt;
}

MoodPoint day_live_point(void)
{
	MoodPoint p = { 0.0f, 0.0f };
	if (s_sumTime > 0.0) { p.calm = s_sumCalm / s_sumTime; p.bright = s_sumBright / s_sumTime; }
	return p;
}

const char* day_start_dream(bool opening)
{
	if (opening || s_always_first || s_chart.days_total == 0 || s_numDreams == 0) return s_first;

	// Aim near the average of the last few days, plus some randomness, then pick a dream with chances that fall off
	// with distance from that aim (so a far-off dream can still come up now and then).
	MoodPoint aim = { 0.0f, 0.0f };
	int n = s_chart.count < RECENT_DAYS ? (int)s_chart.count : RECENT_DAYS;
	for (int i = 0; i < n; i++) {
		aim.calm += s_chart.days[s_chart.count - 1 - i].calm / n;
		aim.bright += s_chart.days[s_chart.count - 1 - i].bright / n;
	}
	aim.calm += ((rand() / (float)RAND_MAX) * 2 - 1) * MOOD_JITTER;
	aim.bright += ((rand() / (float)RAND_MAX) * 2 - 1) * MOOD_JITTER;

	float w[MAX_DREAMS], total = 0.0f;
	for (int i = 0; i < s_numDreams; i++) {
		float dc = s_moods[i].calm - aim.calm, db = s_moods[i].bright - aim.bright;
		w[i] = 1.0f / (1.0f + (dc * dc + db * db) / 16.0f);
		total += w[i];
	}
	float r = (rand() / (float)RAND_MAX) * total;
	for (int i = 0; i < s_numDreams; i++) {
		if (r < w[i]) return s_names[i];
		r -= w[i];
	}
	return s_names[s_numDreams - 1];
}

void day_finish(bool fell)
{
	MoodPoint p = day_live_point();
	if (s_chart.count == MAX_DAYS) {
		memmove(&s_chart.days[0], &s_chart.days[1], (MAX_DAYS - 1) * sizeof(MoodPoint));
		s_chart.count--;
	}
	s_chart.days[s_chart.count++] = p;
	s_chart.days_total++;
	save_async();

	// A wake line that fits how the day ended (falls have their own), any line if none fit.
	int pick[MAX_WAKE], n = 0;
	for (int i = 0; i < s_numWake; i++) if (s_wake_fall[i] == fell) pick[n++] = i;
	s_wakeNow = n ? s_wake[pick[rand() % n]] : s_wake[rand() % s_numWake];
}

const char* day_wake_line(void) { return s_wakeNow; }

int day_history(const MoodPoint** pts)
{
	*pts = s_chart.days;
	return (int)s_chart.count;
}

bool day_save_failed(void) { return s_failed; }
