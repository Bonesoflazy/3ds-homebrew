// The heart monitor on the bottom screen. The heart rate follows how the dream feels (its mood) and how hard you're
// moving, and jumps when something startles you: falling into another dream, or falling off an edge. It's drawn
// like a hospital monitor: a trace sweeping left to right, writing over the old one. The numbers are in game.txt.
// After a fright the trace draws a shape for a moment instead of beats (an eye or a flower; ui.txt "glyphs").
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define SWEEP_SPEED 45.0f   // trace pixels per second
#define SUBSTEPS    4       // samples per pixel: the spike is narrower than a pixel, so keep the tallest sample
#define R_TIME      0.19f   // seconds into a beat when the spike peaks

// Per point of mood: uneasy / dark push the heart up harder than calm / bright slow it (the user's wish, 2026-12-06:
// "easier to make an area very high on the heartrate").
static struct { float rest, uneasy, dark, calm, bright, walk, run, link, fall; } k = { 62, 5, 3, 2, 1, 8, 22, 25, 60 };

static float s_bpm;        // where the heart rate is settling (follows the dream and your pace, eased)
static float s_rush;       // extra beats per minute from a fright, fading away
static float s_beat_t;     // seconds since this beat started
static float s_interval;   // this beat's length in seconds
static int   s_shown;      // the number on the monitor (changes once per beat, like a real one)
static float s_pulse;      // 1 at each beat's spike, fading: makes the heart icon throb
static float s_pending;    // time not yet drawn into the trace
static float s_trace[HEART_TRACE_W];
static int   s_head;       // the column the sweep writes next

#define GLYPH_W 44         // a shape's width in trace columns (its radius in trace units is GLYPH_W / 2 / 50)
static float s_lower[HEART_TRACE_W];   // the second line (NAN = none)
static u8    s_mark[HEART_TRACE_W];
static float s_gUp[GLYPH_W], s_gLo[GLYPH_W];
static int   s_glyph = -1;             // the shape being drawn (0 eye, 1 flower), -1 = none
static int   s_glyphCol;
static bool  s_fallShape;              // a fall already drew its shape

static void setting(const char* key, char* val)
{
	static const struct { const char* name; float* v; } keys[] = {
		{ "heart_rest", &k.rest }, { "heart_uneasy", &k.uneasy }, { "heart_dark", &k.dark }, { "heart_calm", &k.calm },
		{ "heart_bright", &k.bright }, { "heart_walk", &k.walk }, { "heart_run", &k.run }, { "heart_link", &k.link },
		{ "heart_fall", &k.fall },
	};
	float f;
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		if (!strcmp(key, keys[i].name) && text_float(val, &f)) *keys[i].v = f;
}

static float rnd(void) { return rand() / (float)RAND_MAX; }

// Starts drawing an eye or a flower. Heights are in trace units: 1 = 50 pixels (half the monitor), so a radius of
// GLYPH_W / 2 pixels is GLYPH_W / 100 units.
static void start_glyph(void)
{
	if (!ui.glyphs || s_glyph >= 0) return;
	s_glyph = rand() % 2;
	audio_cue(s_glyph == 0 ? CUE_HUM_EYE : CUE_HUM_FLOWER);
	s_glyphCol = 0;
	float R = GLYPH_W / 2.0f, unit = R / 50.0f;
	for (int i = 0; i < GLYPH_W; i++) {
		float x = (i + 0.5f - R) / R;   // -1 .. 1
		if (s_glyph == 0) {               // an almond eye, half as tall as wide
			float h = 0.5f * unit * (1.0f - x * x);
			s_gUp[i] = h; s_gLo[i] = -h;
		} else {                          // the outline of a five-petalled flower, seen from above
			float up = 0.0f, lo = 0.0f;
			for (int k = 0; k < 720; k++) {
				float th = k * 2.0f * (float)M_PI / 720.0f;
				float r = 0.55f + 0.45f * fabsf(cosf(2.5f * th));
				float px = r * cosf(th), py = r * sinf(th);
				if (fabsf(px - x) < 1.0f / R) { if (py > up) up = py; if (py < lo) lo = py; }
			}
			s_gUp[i] = up * unit; s_gLo[i] = lo * unit;
		}
	}
}

// A fast heart squeezes the shape of each beat so it still fits.
static float squeeze(float interval) { return interval < 0.6f ? interval / 0.6f : 1.0f; }

static float bump(float t, float c, float w) { float d = (t - c) / w; return expf(-d * d); }

// The trace's height t seconds into a beat: a small bump, the sharp spike with a dip each side, then a wider bump.
static float wave(float t, float interval)
{
	t /= squeeze(interval);
	return 0.12f * bump(t, 0.08f, 0.030f) - 0.10f * bump(t, R_TIME - 0.02f, 0.010f) + bump(t, R_TIME, 0.012f)
	     - 0.28f * bump(t, R_TIME + 0.025f, 0.012f) + 0.24f * bump(t, 0.40f, 0.055f);
}

static void next_beat(void)
{
	float bpm = s_bpm + s_rush;
	if (bpm < 38.0f)  bpm = 38.0f;
	if (bpm > 175.0f) bpm = 175.0f;
	s_interval = 60.0f / bpm * (1.0f + (rnd() - 0.5f) * 0.06f);   // real hearts are never quite even
	s_shown = (int)(60.0f / s_interval + 0.5f);
}

void heart_reset(void)
{
	s_bpm = k.rest;
	s_rush = 0.0f;
	s_beat_t = 0.0f;
	s_pulse = s_pending = 0.0f;
	memset(s_trace, 0, sizeof(s_trace));
	for (int i = 0; i < HEART_TRACE_W; i++) s_lower[i] = NAN;
	memset(s_mark, 0, sizeof(s_mark));
	s_glyph = -1;
	s_fallShape = false;
	s_head = 0;
	next_beat();
}

void heart_init(void)
{
	text_settings("romfs:/game.txt", setting);
	heart_reset();
}

void heart_jolt(void)
{
	s_rush += k.link;
	if (s_rush > 100.0f) s_rush = 100.0f;
	start_glyph();
}

void heart_update(const Dream* d, const Player* p, float dt)
{
	// Where the heart is heading: the dream's mood, plus how hard you're moving (effort 0 = still, 1 = walking,
	// 2 = running). It speeds up faster than it calms down.
	float exert = p->effort <= 1.0f ? p->effort * k.walk : k.walk + (p->effort - 1.0f) * (k.run - k.walk);
	float mood = (d->mood_calm < 0.0f ? -d->mood_calm * k.uneasy : -d->mood_calm * k.calm) +
	             (d->mood_bright < 0.0f ? -d->mood_bright * k.dark : -d->mood_bright * k.bright);
	float target = k.rest + mood + exert;
	float rate = target > s_bpm ? 0.35f : 0.12f;
	s_bpm += (target - s_bpm) * fminf(1.0f, rate * dt);

	// A real fall (more than about a tile) frightens you more the faster you drop. Frights fade over several seconds.
	s_rush *= expf(-dt / 8.0f);
	float fall = k.fall * fminf(fmaxf((-p->vy - 5.0f) / 10.0f, 0.0f), 1.0f);
	if (s_rush < fall) s_rush = fall;
	if (fall > 30.0f && !s_fallShape) { s_fallShape = true; start_glyph(); }
	if (fall <= 0.0f) s_fallShape = false;

	s_pulse *= expf(-dt * 5.0f);

	// Run the heart one trace pixel at a time.
	const float px = 1.0f / SWEEP_SPEED;
	s_pending += dt;
	while (s_pending >= px) {
		s_pending -= px;
		float best = 0.0f;
		for (int i = 0; i < SUBSTEPS; i++) {
			float before = s_beat_t, r = R_TIME * squeeze(s_interval);
			s_beat_t += px / SUBSTEPS;
			if (before < r && s_beat_t >= r) {
				s_pulse = 1.0f;
				if (s_glyph < 0) audio_cue(CUE_BEEP);   // the monitor's beep (not while it draws a shape: that hums)
			}
			if (s_beat_t >= s_interval) { s_beat_t -= s_interval; next_beat(); }
			float v = wave(s_beat_t, s_interval);
			if (fabsf(v) > fabsf(best)) best = v;
		}
		float noise = (rnd() - 0.5f) * 0.03f;
		if (s_glyph >= 0) {   // the shape instead of the beat (the heart keeps time underneath)
			s_trace[s_head] = s_gUp[s_glyphCol] + noise;
			s_lower[s_head] = s_gLo[s_glyphCol] + noise;
			s_mark[s_head] = s_glyphCol == GLYPH_W / 2 ? (s_glyph == 0 ? HEART_MARK_PUPIL : HEART_MARK_BLOOM) : HEART_MARK_NONE;
			if (++s_glyphCol >= GLYPH_W) s_glyph = -1;
		} else {
			s_trace[s_head] = best + noise;
			s_lower[s_head] = NAN;
			s_mark[s_head] = HEART_MARK_NONE;
		}
		s_head = (s_head + 1) % HEART_TRACE_W;
	}
}

int   heart_bpm(void)   { return s_shown; }
float heart_pulse(void) { return s_pulse; }
const float* heart_trace(int* head) { *head = s_head; return s_trace; }
const float* heart_trace_lower(const u8** marks) { *marks = s_mark; return s_lower; }
