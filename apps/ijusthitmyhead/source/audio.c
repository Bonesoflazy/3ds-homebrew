// Sound (the user's request, 2026-12-06): each dream's music and ambient loop, and footsteps that depend on the floor.
//
// In romfs/audio/: music/ and ambient/ hold Ogg Vorbis files (name.ogg, about a tenth the size of a WAV; the user asked
// for a small download) or 16-bit PCM WAVs (name.wav; .ogg wins if both exist), streamed by a thread, so a song can be
// minutes long. steps/ (footsteps) and heart/ (the heart monitor's beep and hums) hold short sounds, .ogg or .wav,
// decoded into memory once. Mono or stereo, any sample rate. Which footsteps go with which floor picture is in
// romfs/audio/steps.txt; a tile's own "steps" word overrides it. Volumes are in game.txt.
//
// The streaming follows devkitPro's ogg-vorbis-decoding example (hardware-tested, Tremor = libvorbisidec): ndsp's
// frame callback signals a LightEvent, and a thread refills the wave buffers that are done. The thread runs one
// priority *below* the main thread, so on the original 3DS the decoding only uses the time the main thread spends
// waiting for the screen; 3 buffers of 4096 frames (0.56 s at 22 kHz) ride out a busy moment like loading a dream.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <tremor/ivorbisfile.h>
#include <tremor/ivorbiscodec.h>
#include "game.h"

#define STREAMS      2          // 0 music, 1 ambient: ndsp channels 0 and 1
#define BUF_FRAMES   4096       // per wave buffer (186 ms at 22050 Hz)
#define NUM_BUFS     3
#define STEP_CH0     2          // footsteps take turns on ndsp channels 2..7
#define STEP_CHANS   6
#define CUE_CH0      8          // the heart monitor: channel 8 the beep, 9 the hums
#define MAX_SOUNDS   48         // short sounds kept in memory (footsteps, heart)
#define MAX_SOUND_BYTES (512 * 1024)
#define MAX_ALL_SOUND_BYTES (4 * 1024 * 1024)
#define MAX_STEP_RULES 64
#define MAX_PICK     8          // sounds in one footstep list
#define FADE_OUT     0.8f       // seconds for a song to fade out when the next dream has another
#define FADE_IN      1.5f

typedef struct { u32 data_start, data_bytes, rate; int chans; } WavInfo;

typedef struct {
	// The thread's:
	FILE*       f;                          // a WAV being streamed
	bool        ogg;                        // an Ogg Vorbis file is open in vf instead
	OggVorbis_File vf;
	u32         data_start, data_bytes, pos, frame_bytes;
	s16*        mem;                        // NUM_BUFS * BUF_FRAMES stereo frames, linear memory
	ndspWaveBuf wb[NUM_BUFS];
	// Shared, under s_lock:
	char        playing[SOUND_NAME_LEN];    // what the thread has open ("" = nothing)
	char        wanted[SOUND_NAME_LEN];     // what the dream wants
	bool        go;                         // faded out: the thread switches to `wanted` now
	// The main thread's:
	float       vol, gain;
} Stream;

typedef struct { char name[SOUND_NAME_LEN + 8]; s16* data; u32 frames, rate; int chans; } Sound;   // name "folder/name"
typedef struct { int tex; char list[STEPS_LEN]; } StepRule;

static const char* const s_folder[STREAMS] = { "music", "ambient" };
static Stream     s_st[STREAMS];
static bool       s_on;
static Thread     s_thread;
static LightEvent s_event;
static LightLock  s_lock;
static volatile bool s_quit;
static float      s_volMusic = 1.0f, s_volAmbient = 1.0f, s_volSteps = 1.0f, s_volHeart = 1.0f;   // game.txt

static Sound      s_snd[MAX_SOUNDS];
static int        s_numSnd;
static u32        s_sndBytes;
static StepRule   s_rules[MAX_STEP_RULES];
static int        s_numRules;
static char       s_default[STEPS_LEN];
static ndspWaveBuf s_stepWb[STEP_CHANS];
static int        s_nextCh;
static int        s_cue[3] = { -1, -1, -1 };   // CUE_BEEP, CUE_HUM_FLOWER, CUE_HUM_EYE: sound numbers
// Each cue's own loudness (game.txt volume_beep, volume_hum_flower, volume_hum_eye), times volume_heart. The user
// (2026-12-07): the beep was too loud on its peak, the flower right, the eye too quiet (its low chord is mostly
// below what the 3DS speakers can play, so it needs much more than the flower).
static float      s_cueVol[3] = { 0.12f, 0.3f, 0.65f };
static ndspWaveBuf s_cueWb[2];

// Footsteps for the current dream: per tile kind, the sounds to pick from.
static const Dream* s_stepDream;
static char       s_stepFile[NAME_LEN];
static s8         s_pick[MAX_TILES][MAX_PICK];
static u8         s_numPick[MAX_TILES];
static int        s_lastStep, s_lastSound = -1;
static float      s_lastVy;
static bool       s_foot;

static float rnd(void) { return rand() / (float)RAND_MAX; }
static u32 le32(const u8* b) { return b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24; }
static u16 le16(const u8* b) { return b[0] | b[1] << 8; }

bool audio_sound_exists(const char* folder, const char* name)
{
	char path[96];
	struct stat st;
	snprintf(path, sizeof(path), "romfs:/audio/%s/%s.ogg", folder, name);
	if (stat(path, &st) == 0) return true;
	snprintf(path, sizeof(path), "romfs:/audio/%s/%s.wav", folder, name);
	return stat(path, &st) == 0;
}

// Reads a WAV header, leaving the file at the start of the samples. Only 16-bit PCM, 1 or 2 channels.
static bool wav_open(FILE* f, WavInfo* w)
{
	u8 h[12];
	if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
	if (fseek(f, 0, SEEK_END)) return false;
	long end = ftell(f);
	if (fseek(f, 12, SEEK_SET)) return false;
	bool fmt = false;
	for (;;) {
		u8 c[8];
		if (fread(c, 1, 8, f) != 8) return false;
		u32 size = le32(c + 4);
		if (!memcmp(c, "fmt ", 4)) {
			u8 b[16];
			if (size < 16 || fread(b, 1, 16, f) != 16) return false;
			u16 tag = le16(b), bits = le16(b + 14);
			w->chans = le16(b + 2);
			w->rate = le32(b + 4);
			if ((tag != 1 && tag != 0xFFFE) || bits != 16 || w->chans < 1 || w->chans > 2 || w->rate < 1000) return false;
			fmt = true;
			if (fseek(f, size - 16 + (size & 1), SEEK_CUR)) return false;
		} else if (!memcmp(c, "data", 4)) {
			if (!fmt) return false;
			w->data_start = (u32)ftell(f);
			u32 left = end > (long)w->data_start ? (u32)(end - w->data_start) : 0;
			if (size > left) size = left;
			w->data_bytes = size - size % (w->chans * 2);
			return w->data_bytes > 0;
		} else if (fseek(f, size + (size & 1), SEEK_CUR)) {
			return false;
		}
	}
}

// ---- streams (music, ambient) ---------------------------------------------------------------------------------

static void stream_close(int i)
{
	Stream* s = &s_st[i];
	ndspChnWaveBufClear(i);
	if (s->ogg) ov_clear(&s->vf);   // closes its file too
	s->ogg = false;
	if (s->f) fclose(s->f);
	s->f = NULL;
	for (int b = 0; b < NUM_BUFS; b++) {
		memset(&s->wb[b], 0, sizeof(s->wb[b]));
		s->wb[b].data_vaddr = s->mem + b * BUF_FRAMES * 2;
	}
}

static void stream_open(int i, const char* name)
{
	Stream* s = &s_st[i];
	stream_close(i);
	if (!name[0]) return;
	char path[96];
	u32 rate;
	int chans;
	snprintf(path, sizeof(path), "romfs:/audio/%s/%s.ogg", s_folder[i], name);
	FILE* f = fopen(path, "rb");
	if (f) {
		if (ov_open(f, &s->vf, NULL, 0) < 0) { fclose(f); return; }   // (ov_clear closes f once it's open)
		vorbis_info* vi = ov_info(&s->vf, -1);
		if (!vi || vi->channels < 1 || vi->channels > 2 || vi->rate < 1000) { ov_clear(&s->vf); return; }
		s->ogg = true;
		rate = (u32)vi->rate;
		chans = vi->channels;
	} else {
		snprintf(path, sizeof(path), "romfs:/audio/%s/%s.wav", s_folder[i], name);
		f = fopen(path, "rb");
		if (!f) return;
		WavInfo w;
		if (!wav_open(f, &w) || fseek(f, w.data_start, SEEK_SET)) { fclose(f); return; }
		s->f = f;
		s->data_start = w.data_start;
		s->data_bytes = w.data_bytes;
		s->pos = 0;
		rate = w.rate;
		chans = w.chans;
	}
	s->frame_bytes = chans * 2;
	ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
	ndspChnSetRate(i, (float)rate);
	ndspChnSetFormat(i, chans == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
}

// Decodes up to `want` bytes of Ogg Vorbis into dst, starting over at the end (ov_pcm_seek to 0 is sample-exact, so
// the loop has no gap). Returns the bytes written; 0 = the file is broken.
static u32 ogg_read(Stream* s, u8* dst, u32 want)
{
	u32 got = 0;
	bool rewound = false;
	while (got < want) {
		long r = ov_read(&s->vf, (char*)dst + got, (int)(want - got), NULL);
		if (r > 0) { got += r; rewound = false; continue; }
		if (r == OV_HOLE) continue;                       // a damaged spot: carry on after it
		if (r < 0 || rewound || ov_pcm_seek(&s->vf, 0)) break;   // an error, or empty even from the start
		rewound = true;
	}
	return got;
}

// Refills every wave buffer the DSP is done with, looping back to the start at the end of the file.
static void stream_fill(int i)
{
	Stream* s = &s_st[i];
	for (int b = 0; b < NUM_BUFS && (s->f || s->ogg); b++) {
		ndspWaveBuf* w = &s->wb[b];
		if (w->status != NDSP_WBUF_FREE && w->status != NDSP_WBUF_DONE) continue;
		u8* dst = (u8*)w->data_pcm16;
		u32 want = BUF_FRAMES * s->frame_bytes, got = 0;
		if (s->ogg) {
			got = ogg_read(s, dst, want);
			got -= got % s->frame_bytes;
			if (!got) { ov_clear(&s->vf); s->ogg = false; return; }   // broken: stop this one
			w->nsamples = got / s->frame_bytes;
			DSP_FlushDataCache(dst, got);
			ndspChnWaveBufAdd(i, w);
			continue;
		}
		while (got < want) {
			if (s->pos >= s->data_bytes) {
				if (fseek(s->f, s->data_start, SEEK_SET)) break;
				s->pos = 0;
			}
			u32 n = want - got, left = s->data_bytes - s->pos;
			if (n > left) n = left;
			size_t r = fread(dst + got, 1, n, s->f);
			if (r == 0) break;
			got += r;
			s->pos += r;
		}
		got -= got % s->frame_bytes;
		if (!got) { fclose(s->f); s->f = NULL; return; }   // a read error: stop this one
		w->nsamples = got / s->frame_bytes;
		DSP_FlushDataCache(dst, got);
		ndspChnWaveBufAdd(i, w);
	}
}

static void audio_thread(void* arg)
{
	(void)arg;
	while (!s_quit) {
		for (int i = 0; i < STREAMS; i++) {
			Stream* s = &s_st[i];
			char want[SOUND_NAME_LEN];
			LightLock_Lock(&s_lock);
			bool go = s->go;
			if (go) memcpy(want, s->wanted, sizeof(want));
			LightLock_Unlock(&s_lock);
			if (go) {
				stream_open(i, want);
				LightLock_Lock(&s_lock);
				memcpy(s->playing, want, sizeof(want));
				s->go = false;
				LightLock_Unlock(&s_lock);
			}
			stream_fill(i);
		}
		LightEvent_Wait(&s_event);
	}
}

static void dsp_frame(void* arg) { (void)arg; LightEvent_Signal(&s_event); }

// ---- short sounds (footsteps, the heart) ------------------------------------------------------------------------

// A whole Ogg Vorbis file decoded into linear memory. Closes f.
static void ogg_load(FILE* f, Sound* snd)
{
	OggVorbis_File vf;
	if (ov_open(f, &vf, NULL, 0) < 0) { fclose(f); return; }
	vorbis_info* vi = ov_info(&vf, -1);
	ogg_int64_t total = ov_pcm_total(&vf, -1);
	if (vi && vi->channels >= 1 && vi->channels <= 2 && vi->rate >= 1000 && total > 0 &&
	    total * vi->channels * 2 <= MAX_SOUND_BYTES) {
		u32 bytes = (u32)total * vi->channels * 2, got = 0;
		s16* data = s_sndBytes + bytes <= MAX_ALL_SOUND_BYTES ? linearAlloc(bytes) : NULL;
		while (data && got < bytes) {
			long r = ov_read(&vf, (char*)data + got, (int)(bytes - got), NULL);
			if (r == OV_HOLE) continue;
			if (r <= 0) break;
			got += r;
		}
		u32 frames = got / (vi->channels * 2);
		if (data && frames) {
			DSP_FlushDataCache(data, got);
			snd->data = data;
			snd->frames = frames;
			snd->rate = (u32)vi->rate;
			snd->chans = vi->channels;
			s_sndBytes += bytes;
		} else if (data) {
			linearFree(data);
		}
	}
	ov_clear(&vf);   // closes f
}

// A short sound from romfs/audio/<folder>/ (.ogg, else .wav), loaded the first time (-1 if it's missing or unusable;
// that's remembered too).
static int sound_get(const char* folder, const char* name)
{
	char key[SOUND_NAME_LEN + 8];
	snprintf(key, sizeof(key), "%s/%s", folder, name);
	for (int i = 0; i < s_numSnd; i++)
		if (!strcmp(s_snd[i].name, key)) return s_snd[i].data ? i : -1;
	if (s_numSnd >= MAX_SOUNDS) return -1;
	Sound* snd = &s_snd[s_numSnd++];
	memset(snd, 0, sizeof(*snd));
	snprintf(snd->name, sizeof(snd->name), "%s", key);
	char path[96];
	snprintf(path, sizeof(path), "romfs:/audio/%s/%s.ogg", folder, name);
	FILE* f = fopen(path, "rb");
	if (f) { ogg_load(f, snd); return snd->data ? s_numSnd - 1 : -1; }
	snprintf(path, sizeof(path), "romfs:/audio/%s/%s.wav", folder, name);
	f = fopen(path, "rb");
	if (!f) return -1;
	WavInfo w;
	if (wav_open(f, &w) && w.data_bytes <= MAX_SOUND_BYTES && s_sndBytes + w.data_bytes <= MAX_ALL_SOUND_BYTES &&
	    !fseek(f, w.data_start, SEEK_SET)) {
		s16* data = linearAlloc(w.data_bytes);
		if (data && fread(data, 1, w.data_bytes, f) == w.data_bytes) {
			DSP_FlushDataCache(data, w.data_bytes);
			snd->data = data;
			snd->frames = w.data_bytes / (w.chans * 2);
			snd->rate = w.rate;
			snd->chans = w.chans;
			s_sndBytes += w.data_bytes;
		} else if (data) {
			linearFree(data);
		}
	}
	fclose(f);
	return snd->data ? s_numSnd - 1 : -1;
}

// steps.txt: "picture = sound, sound" and "default = sound".
static void step_rule(const char* key, char* val)
{
	if (!strcmp(key, "default")) { snprintf(s_default, sizeof(s_default), "%s", val); return; }
	int tex = render_find_texture(key);
	if (tex < 0 || s_numRules >= MAX_STEP_RULES) return;
	s_rules[s_numRules].tex = tex;
	snprintf(s_rules[s_numRules].list, STEPS_LEN, "%s", val);
	s_numRules++;
}

static void steps_for(const Dream* d)
{
	s_stepDream = d;
	snprintf(s_stepFile, sizeof(s_stepFile), "%s", d->file);
	for (int k = 0; k < d->num_tiles; k++) {
		const TileDef* t = &d->tiles[k];
		const char* list = t->steps[0] ? t->steps : NULL;
		for (int r = 0; r < s_numRules && !list; r++) if (s_rules[r].tex == t->top) list = s_rules[r].list;
		if (!list) list = s_default;
		s_numPick[k] = 0;
		if (!strcmp(list, "none")) continue;
		char buf[STEPS_LEN];
		snprintf(buf, sizeof(buf), "%s", list);
		for (char* s = buf; s && *s && s_numPick[k] < MAX_PICK; ) {
			char* comma = strchr(s, ',');
			if (comma) *comma = '\0';
			s = text_skip_ws(s);
			text_trim_end(s);
			int id = *s ? sound_get("steps", s) : -1;
			if (id >= 0) s_pick[k][s_numPick[k]++] = (s8)id;
			s = comma ? comma + 1 : NULL;
		}
	}
}

static void play_step(const Dream* d, const Player* p, float loud)
{
	int cx = (int)floorf(p->x), cz = (int)floorf(p->z);
	if (cx < 0 || cz < 0 || cx >= d->w || cz >= d->h || d->cells[cz][cx] == NO_TILE) return;
	int k = d->cells[cz][cx], n = s_numPick[k];
	if (!n) return;
	int pick = rand() % n;
	if (n > 1 && s_pick[k][pick] == s_lastSound) pick = (pick + 1) % n;   // never the same one twice running
	const Sound* snd = &s_snd[(int)s_pick[k][pick]];
	s_lastSound = s_pick[k][pick];

	// A channel that has finished (no clearing a sound that's still playing).
	int ch = -1;
	for (int i = 0; i < STEP_CHANS && ch < 0; i++) {
		int c = (s_nextCh + i) % STEP_CHANS;
		if (s_stepWb[c].status == NDSP_WBUF_FREE || s_stepWb[c].status == NDSP_WBUF_DONE) ch = c;
	}
	if (ch < 0) return;
	s_nextCh = (ch + 1) % STEP_CHANS;

	float v = loud * s_volSteps * (0.85f + 0.15f * rnd());
	float mix[12] = { 0 };
	s_foot = !s_foot;                               // left foot a little left, right foot a little right
	mix[0] = v * (s_foot ? 1.0f : 0.8f);
	mix[1] = v * (s_foot ? 0.8f : 1.0f);
	int c = STEP_CH0 + ch;
	ndspChnSetInterp(c, NDSP_INTERP_LINEAR);
	ndspChnSetRate(c, snd->rate * (0.93f + 0.14f * rnd()));   // a slightly different pitch each step
	ndspChnSetFormat(c, snd->chans == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(c, mix);
	memset(&s_stepWb[ch], 0, sizeof(s_stepWb[ch]));
	s_stepWb[ch].data_vaddr = snd->data;
	s_stepWb[ch].nsamples = snd->frames;
	ndspChnWaveBufAdd(c, &s_stepWb[ch]);
}

// ---- the heart monitor ------------------------------------------------------------------------------------------

// The user's request (2026-12-06): a small, quiet beep at each beat's peak, and a quiet hum while the trace draws a
// shape, light for the flower and deeper for the eye. The beep has its own channel, the hums another; a new one
// replaces whatever that channel was playing.
void audio_cue(int cue)
{
	if (!s_on || cue < 0 || cue > 2 || s_cue[cue] < 0 || s_volHeart <= 0.0f) return;
	const Sound* snd = &s_snd[s_cue[cue]];
	int slot = cue == CUE_BEEP ? 0 : 1, c = CUE_CH0 + slot;
	ndspChnWaveBufClear(c);
	float mix[12] = { 0 };
	mix[0] = mix[1] = s_cueVol[cue] * s_volHeart;
	ndspChnSetInterp(c, NDSP_INTERP_LINEAR);
	ndspChnSetRate(c, (float)snd->rate);
	ndspChnSetFormat(c, snd->chans == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(c, mix);
	memset(&s_cueWb[slot], 0, sizeof(s_cueWb[slot]));
	s_cueWb[slot].data_vaddr = snd->data;
	s_cueWb[slot].nsamples = snd->frames;
	ndspChnWaveBufAdd(c, &s_cueWb[slot]);
}

// ---- a clip's sound -------------------------------------------------------------------------------------------
// The video clips' sounds (romfs/audio/video/NAME.ogg, made by tools/make_video.bat) play on channel 10, at the
// music volume; a new one (or NULL) stops the one before.
#define CLIP_CH 10
static ndspWaveBuf s_clipWb;

void audio_clip(const char* name)
{
	if (!s_on) return;
	ndspChnWaveBufClear(CLIP_CH);
	if (!name || s_volMusic <= 0.0f) return;
	int i = sound_get("video", name);
	if (i < 0) return;
	const Sound* snd = &s_snd[i];
	float mix[12] = { 0 };
	mix[0] = mix[1] = 0.8f * s_volMusic;
	ndspChnSetInterp(CLIP_CH, NDSP_INTERP_LINEAR);
	ndspChnSetRate(CLIP_CH, (float)snd->rate);
	ndspChnSetFormat(CLIP_CH, snd->chans == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(CLIP_CH, mix);
	memset(&s_clipWb, 0, sizeof(s_clipWb));
	s_clipWb.data_vaddr = snd->data;
	s_clipWb.nsamples = snd->frames;
	ndspChnWaveBufAdd(CLIP_CH, &s_clipWb);
}

// The Settings page's volumes (game.txt's are the defaults).
void audio_get_volumes(float* music, float* ambient, float* steps, float* heart)
{
	*music = s_volMusic; *ambient = s_volAmbient; *steps = s_volSteps; *heart = s_volHeart;
}

void audio_set_volumes(float music, float ambient, float steps, float heart)
{
	s_volMusic = music; s_volAmbient = ambient; s_volSteps = steps; s_volHeart = heart;
}

// ---- the game's side ------------------------------------------------------------------------------------------

static void volume_setting(const char* key, char* val)
{
	float f;
	if (!text_float(val, &f)) return;
	if (f < 0.0f) f = 0.0f;
	if (f > 1.0f) f = 1.0f;
	if (!strcmp(key, "volume_music")) s_volMusic = f;
	else if (!strcmp(key, "volume_ambient")) s_volAmbient = f;
	else if (!strcmp(key, "volume_steps")) s_volSteps = f;
	else if (!strcmp(key, "volume_heart")) s_volHeart = f;
	else if (!strcmp(key, "volume_beep")) s_cueVol[CUE_BEEP] = f;
	else if (!strcmp(key, "volume_hum_flower")) s_cueVol[CUE_HUM_FLOWER] = f;
	else if (!strcmp(key, "volume_hum_eye")) s_cueVol[CUE_HUM_EYE] = f;
}

void audio_init(void)
{
	text_settings("romfs:/game.txt", volume_setting);
	snprintf(s_default, sizeof(s_default), "none");
	text_settings("romfs:/audio/steps.txt", step_rule);

	if (R_FAILED(ndspInit())) return;               // no DSP firmware: play on in silence
	for (int i = 0; i < STREAMS; i++) {
		s_st[i].mem = linearAlloc(NUM_BUFS * BUF_FRAMES * 4);
		if (!s_st[i].mem) { for (int j = 0; j < i; j++) linearFree(s_st[j].mem); ndspExit(); return; }
		stream_close(i);
	}
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	LightLock_Init(&s_lock);
	LightEvent_Init(&s_event, RESET_ONESHOT);
	ndspSetCallback(dsp_frame, NULL);

	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	prio += 1;                                      // below the main thread: decode while it waits for the screen
	if (prio < 0x18) prio = 0x18;
	if (prio > 0x3F) prio = 0x3F;
	s_quit = false;
	s_thread = threadCreate(audio_thread, NULL, 32 * 1024, prio, -2, false);
	if (!s_thread) {
		ndspSetCallback(NULL, NULL);
		for (int i = 0; i < STREAMS; i++) linearFree(s_st[i].mem);
		ndspExit();
		return;
	}
	s_on = true;
	s_cue[CUE_BEEP] = sound_get("heart", "beep");            // loaded now, so the first beat doesn't wait for them
	s_cue[CUE_HUM_FLOWER] = sound_get("heart", "hum_flower");
	s_cue[CUE_HUM_EYE] = sound_get("heart", "hum_eye");
}

bool audio_on(void) { return s_on; }

void audio_dream(const Dream* d)
{
	if (!s_on) return;
	LightLock_Lock(&s_lock);
	snprintf(s_st[0].wanted, SOUND_NAME_LEN, "%s", d ? d->music : "");
	snprintf(s_st[1].wanted, SOUND_NAME_LEN, "%s", d ? d->ambient : "");
	LightLock_Unlock(&s_lock);
	s_st[0].gain = d ? d->music_vol : 0.0f;
	s_st[1].gain = d ? d->ambient_vol : 0.0f;
}

void audio_update(const Dream* d, const Player* p, float dt)
{
	if (!s_on) return;
	bool wake = false;
	for (int i = 0; i < STREAMS; i++) {
		Stream* s = &s_st[i];
		LightLock_Lock(&s_lock);
		bool same = !s->go && !strcmp(s->wanted, s->playing);
		if (!same) {
			s->vol -= dt / FADE_OUT;
			if (s->vol <= 0.0f) {
				s->vol = 0.0f;
				if (!s->go) { s->go = true; wake = true; }
			}
		}
		LightLock_Unlock(&s_lock);
		if (same) {
			if (s->vol < s->gain) s->vol = fminf(s->gain, s->vol + dt / FADE_IN);
			else                  s->vol = fmaxf(s->gain, s->vol - dt / FADE_OUT);
		}
		float mix[12] = { 0 };
		mix[0] = mix[1] = s->vol * (i == 0 ? s_volMusic : s_volAmbient);
		ndspChnSetMix(i, mix);
	}
	if (wake) LightEvent_Signal(&s_event);

	if (!d || !p) return;
	int step = (int)floorf((p->bob + (float)M_PI_2) / (float)M_PI);   // one step per half head-bob
	if (d != s_stepDream || strcmp(d->file, s_stepFile)) { steps_for(d); s_lastStep = step; }
	bool ground = p->vy == 0.0f;
	if (ground && s_lastVy < -4.0f)                               play_step(d, p, 1.0f);   // landing from a drop
	else if (ground && step != s_lastStep && p->effort > 0.05f)   play_step(d, p, p->effort > 1.5f ? 0.85f : 0.6f);
	s_lastStep = step;
	s_lastVy = p->vy;
}

void audio_exit(void)
{
	if (!s_on) return;
	s_quit = true;
	LightEvent_Signal(&s_event);
	threadJoin(s_thread, U64_MAX);
	threadFree(s_thread);
	ndspSetCallback(NULL, NULL);
	for (int i = 0; i < STREAMS; i++) stream_close(i);
	for (int i = 0; i < STEP_CHANS; i++) ndspChnWaveBufClear(STEP_CH0 + i);
	for (int i = 0; i < 2; i++) ndspChnWaveBufClear(CUE_CH0 + i);
	ndspChnWaveBufClear(CLIP_CH);
	ndspExit();
	for (int i = 0; i < STREAMS; i++) linearFree(s_st[i].mem);
	for (int i = 0; i < s_numSnd; i++) if (s_snd[i].data) linearFree(s_snd[i].data);
	s_on = false;
}
