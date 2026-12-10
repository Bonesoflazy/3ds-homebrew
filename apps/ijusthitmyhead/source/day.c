// Days and the mood chart.
//
// A day is one night of dreaming. While you dream, day_track() adds up each dream's mood weighted by the time spent
// there; when the day ends, the average is that day's point on the chart. Where you start dreaming the next night
// leans toward dreams whose mood is near your last few days.
//
// The chart is saved to the save slot's chart.dat (sdmc:/3ds/ijusthitmyhead/saveN/, save.c) once a day, through
// save.c's background writer (SD writes are slow).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "game.h"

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

// Only the stored days are written; reading fills the rest with zeros.
static void save_async(void)
{
	char path[64];
	save_path(save_slot, "chart.dat", path, sizeof(path));
	save_write(path, &s_chart, offsetof(ChartSave, days) + s_chart.count * sizeof(MoodPoint));
}

void day_shutdown(void) { save_wait(); }

// A slot's chart into c (zeros for a new or unreadable one); true if it has one.
static bool read_chart(int slot, ChartSave* c)
{
	memset(c, 0, sizeof(*c));
	char path[64];
	save_path(slot, "chart.dat", path, sizeof(path));
	FILE* f = fopen(path, "rb");
	bool ok = false;
	if (f) {
		size_t n = fread(c, 1, sizeof(*c), f);
		fclose(f);
		ok = n >= offsetof(ChartSave, days) && c->magic == SAVE_MAGIC && c->version == SAVE_VERSION &&
		     c->count <= MAX_DAYS && n >= offsetof(ChartSave, days) + c->count * sizeof(MoodPoint);
		if (!ok) memset(c, 0, sizeof(*c));
	}
	c->magic = SAVE_MAGIC;
	c->version = SAVE_VERSION;
	return ok;
}

void day_load_slot(int slot) { read_chart(slot, &s_chart); }

bool day_slot_info(int slot, int* days, MoodPoint* last)
{
	static ChartSave c;   // big: not on the stack
	if (!read_chart(slot, &c) || c.days_total == 0) return false;
	*days = (int)c.days_total;
	*last = c.count ? c.days[c.count - 1] : (MoodPoint){ 0, 0 };
	return true;
}

// ---- days --------------------------------------------------------------------------------------

void day_init(void)
{
	load_game_txt();
	load_wake_txt();
	load_moods();
	memset(&s_chart, 0, sizeof(s_chart));
	day_begin();
}

void day_begin(void) { s_sumCalm = s_sumBright = s_sumTime = 0.0; }

float day_length(void) { return s_day_seconds; }
void  day_set_length(float seconds) { if (seconds > 3.0f) s_day_seconds = seconds; }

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

bool day_save_failed(void) { return save_failed(); }
