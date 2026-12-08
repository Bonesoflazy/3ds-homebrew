// Sound (the user's request, 2026-12-07: ambient sound, compressed the way I Just Hit My Head does it).
//
// Everything is Ogg Vorbis in romfs/audio/, made by tools/make_sounds.ps1:
//   ambient/wind, ambient/cave   two loops, always mixed by where you are: wind under open sky (louder up high),
//                                the cave drone deep down in the dark. A loop that's silent is closed (no decoding).
//   music/*                      the game's own songs: copied to sdmc:/3ds/crappycrafty/music/ on the first start.
//                                Music plays from that folder only (the user, 2026-12-07: "a file i can drag and
//                                drop any song" and see the others there): every .ogg, .mp3 or .wav in it, any
//                                rate, mono or stereo. As the old block games did, a random song comes at a random
//                                moment: the first within settings' music_first minutes, then music_gap minutes
//                                (random between two numbers; 10-20 like beta) of quiet after each. Each song plays
//                                once before any repeats. The folder is read again each time, so new files count
//                                without restarting. Music plays on the title screen too.
//   eerie/*                      rare distant sounds (streamed: they are long): every 1.5-4 minutes deep underground, now and then at
//                                night above ground, never by day.
//   steps/<material>1-3          footsteps; digging (quiet, lower), breaking and placing (full, lower) use them too.
//   fx/*                         splash, hurt, eat, pop, fizz, glass1-2, sleep.
// Volumes: settings.txt music_volume, ambient_volume, sound_volume.
//
// Streams (music, wind, cave: ndsp channels 0-2) follow devkitPro's ogg-vorbis-decoding example (hardware-tested,
// Tremor): ndsp's frame callback signals a LightEvent and a thread refills the wave buffers that are done. The thread
// runs one priority below the main thread, so it decodes while the main thread waits for the screen. Short sounds
// are decoded whole into linear memory at start-up and played on channels 3-12 (the first one that's free).
// Without sdmc:/3ds/dspfirm.cdc ndspInit fails and the game runs silent (it says so once).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <tremor/ivorbisfile.h>
#include <tremor/ivorbiscodec.h>
#include <mpg123.h>
#include "game.h"

#define MUSIC_DIR "sdmc:/3ds/crappycrafty/music"
#define MAX_SONGS 64

#define STREAMS     4            // 0 music, 1 wind, 2 cave, 3 an eerie sound
#define BUF_FRAMES  4096
#define NUM_BUFS    3
#define FX_CH0      4
#define FX_CHANS    10
#define NAME_LEN    24
#define PATH_LEN    160          // a stream's file: "folder/name" in romfs:/audio/, or a full sdmc: path
#define MAX_SOUNDS  48
#define MAX_SOUND_BYTES (2 * 1024 * 1024)

enum { ST_MUSIC, ST_WIND, ST_CAVE, ST_EERIE };
enum { DEC_OGG, DEC_MP3, DEC_WAV };

typedef struct {
	// The thread's:
	int         dec;                // DEC_*: how the open file is read
	OggVorbis_File vf;
	mpg123_handle* mh;
	FILE*       wf;                 // a .wav: its data chunk is read straight
	u32         wleft;              // bytes of it still to read
	int         ch;                 // 1 or 2 channels
	bool        open, loop;
	s16*        mem;                // NUM_BUFS x BUF_FRAMES stereo frames
	ndspWaveBuf wb[NUM_BUFS];
	// Shared, under s_lock:
	char        wanted[PATH_LEN];   // "folder/name" or a full path, "" = nothing
	char        playing[PATH_LEN];
	bool        go;                 // the thread switches to `wanted`
	bool        ended;              // a non-looping file reached its end
	// The main thread's:
	float       vol;
} Stream;

typedef struct { char name[NAME_LEN]; s16* data; u32 frames, rate; } Sound;

static Stream     s_st[STREAMS];
static bool       s_on;
static Thread     s_thread;
static LightEvent s_event;
static LightLock  s_lock;
static volatile bool s_quit;
static Sound      s_snd[MAX_SOUNDS];
static int        s_numSnd;
static u32        s_bytes;
static ndspWaveBuf s_fxWb[FX_CHANS];
static int        s_nextCh;

static const char* const s_matName[MAT_COUNT] = { "", "grass", "stone", "wood", "gravel", "sand", "snow", "stone" };
static int  s_steps[MAT_COUNT][3];
static int  s_fx[FX_COUNT], s_glass[2];
static const char* const s_eerie[] = { "eerie/groan", "eerie/knock", "eerie/sigh", "eerie/rumble", "eerie/drip" };
#define EERIE_COUNT 5
static float s_eerieVol, s_eeriePan;
static bool  s_eeriePlaying;
static char  s_played[MAX_SONGS][64];   // this round's songs so far (each plays once before any repeats)
static int   s_numPlayed;
static char  s_lastSong[64];

static float s_wind, s_cave;            // smoothed loudness of the two loops
static float s_musicWait, s_eerieWait;   // seconds
static bool  s_musicPlaying;
static bool  s_mpg;                      // mpg123_init worked

static float rnd(void) { return rand() / (float)RAND_MAX; }

// ---- streams --------------------------------------------------------------------------------------------

static void dec_close(Stream* s)
{
	if (!s->open) return;
	if (s->dec == DEC_OGG) ov_clear(&s->vf);
	else if (s->dec == DEC_MP3) { mpg123_close(s->mh); mpg123_delete(s->mh); s->mh = NULL; }
	else if (s->wf) { fclose(s->wf); s->wf = NULL; }
	s->open = false;
}

static void stream_close(int i)
{
	Stream* s = &s_st[i];
	ndspChnWaveBufClear(i);
	dec_close(s);
	for (int b = 0; b < NUM_BUFS; b++) {
		memset(&s->wb[b], 0, sizeof(s->wb[b]));
		s->wb[b].data_vaddr = s->mem + b * BUF_FRAMES * 2;
	}
}

static bool has_ext(const char* path, const char* ext)
{
	size_t n = strlen(path), e = strlen(ext);
	return n > e && !strcasecmp(path + n - e, ext);
}

// A .wav: 16-bit PCM, 1 or 2 channels. Finds the fmt and data chunks; leaves the file at the data.
static bool wav_open(Stream* s, const char* path, long* rate)
{
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	u8 h[12];
	bool ok = false;
	int ch = 0, bits = 0, fmt = 0;
	if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
		u8 c[8];
		while (fread(c, 1, 8, f) == 8) {
			u32 len = c[4] | c[5] << 8 | c[6] << 16 | (u32)c[7] << 24;
			if (!memcmp(c, "fmt ", 4) && len >= 16) {
				u8 fm[16];
				if (fread(fm, 1, 16, f) != 16) break;
				fmt = fm[0] | fm[1] << 8; ch = fm[2] | fm[3] << 8;
				*rate = (long)(fm[4] | fm[5] << 8 | fm[6] << 16 | (u32)fm[7] << 24);
				bits = fm[14] | fm[15] << 8;
				fseek(f, (long)(len - 16 + (len & 1)), SEEK_CUR);
			} else if (!memcmp(c, "data", 4)) {
				ok = fmt == 1 && bits == 16 && (ch == 1 || ch == 2);
				s->wleft = len;
				break;
			} else fseek(f, (long)(len + (len & 1)), SEEK_CUR);
		}
	}
	if (!ok) { fclose(f); return false; }
	s->wf = f;
	s->ch = ch;
	return true;
}

static void stream_open(int i, const char* name)
{
	Stream* s = &s_st[i];
	stream_close(i);
	if (!name[0]) return;
	char path[PATH_LEN + 24];
	if (strchr(name, ':')) snprintf(path, sizeof(path), "%s", name);          // a full path (the music folder)
	else snprintf(path, sizeof(path), "romfs:/audio/%s.ogg", name);
	long rate = 0;
	if (has_ext(path, ".mp3")) {
		// As ctrmus (a hardware-tested 3DS music player) does: open, read the format, then ask for 16-bit samples.
		if (!s_mpg) return;
		int err = 0, ch = 0, enc = 0;
		s->mh = mpg123_new(NULL, &err);
		if (!s->mh) return;
		if (mpg123_open(s->mh, path) != MPG123_OK || mpg123_getformat(s->mh, &rate, &ch, &enc) != MPG123_OK || ch < 1 || ch > 2) {
			mpg123_delete(s->mh); s->mh = NULL; return;
		}
		mpg123_format_none(s->mh);
		mpg123_format(s->mh, rate, ch, MPG123_ENC_SIGNED_16);
		s->dec = DEC_MP3;
		s->ch = ch;
	} else if (has_ext(path, ".wav")) {
		if (!wav_open(s, path, &rate)) return;
		s->dec = DEC_WAV;
	} else {
		FILE* f = fopen(path, "rb");
		if (!f) return;
		if (ov_open(f, &s->vf, NULL, 0) < 0) { fclose(f); return; }
		vorbis_info* vi = ov_info(&s->vf, -1);
		if (!vi || vi->channels < 1 || vi->channels > 2) { ov_clear(&s->vf); return; }
		s->dec = DEC_OGG;
		s->ch = vi->channels;
		rate = vi->rate;
	}
	s->open = true;
	if (rate < 1000) { dec_close(s); return; }
	ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
	ndspChnSetRate(i, (float)rate);
	ndspChnSetFormat(i, s->ch == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
}

// Decodes up to `want` bytes; a loop starts over at the end (ov_pcm_seek to 0 is sample-exact: no gap). Only the
// game's own Ogg files loop; music (any kind) plays once.
static u32 dec_read(Stream* s, u8* dst, u32 want, bool* end)
{
	u32 got = 0;
	if (s->dec == DEC_MP3) {
		while (got < want) {
			size_t done = 0;
			int r = mpg123_read(s->mh, dst + got, want - got, &done);
			got += (u32)done;
			if (r == MPG123_NEW_FORMAT) continue;           // the format was fixed when it opened
			if (r != MPG123_OK) { *end = true; break; }
			if (!done) { *end = true; break; }
		}
		return got;
	}
	if (s->dec == DEC_WAV) {
		u32 n = want < s->wleft ? want : s->wleft;
		got = (u32)fread(dst, 1, n, s->wf);
		s->wleft -= got;
		if (!s->wleft || got < n) *end = true;
		return got;
	}
	bool rewound = false;
	while (got < want) {
		long r = ov_read(&s->vf, (char*)dst + got, (int)(want - got), NULL);
		if (r > 0) { got += r; rewound = false; continue; }
		if (r == OV_HOLE) continue;
		if (r == 0 && !s->loop) { *end = true; break; }
		if (r < 0 || rewound || ov_pcm_seek(&s->vf, 0)) { *end = true; break; }
		rewound = true;
	}
	return got;
}

static void stream_fill(int i)
{
	Stream* s = &s_st[i];
	for (int b = 0; b < NUM_BUFS && s->open; b++) {
		ndspWaveBuf* w = &s->wb[b];
		if (w->status != NDSP_WBUF_FREE && w->status != NDSP_WBUF_DONE) continue;
		bool end = false;
		u8* dst = (u8*)w->data_pcm16;
		u32 frame = 2 * s->ch;
		u32 got = dec_read(s, dst, BUF_FRAMES * frame, &end);
		got -= got % frame;
		if (got) {
			w->nsamples = got / frame;
			DSP_FlushDataCache(dst, got);
			ndspChnWaveBufAdd(i, w);
		}
		if (end) {
			dec_close(s);
			LightLock_Lock(&s_lock);
			s->ended = true;
			LightLock_Unlock(&s_lock);
		}
	}
}

static void audio_thread(void* arg)
{
	(void)arg;
	while (!s_quit) {
		for (int i = 0; i < STREAMS; i++) {
			Stream* s = &s_st[i];
			char want[PATH_LEN];
			LightLock_Lock(&s_lock);
			bool go = s->go;
			if (go) memcpy(want, s->wanted, sizeof(want));
			LightLock_Unlock(&s_lock);
			if (go) {
				stream_open(i, want);
				LightLock_Lock(&s_lock);
				memcpy(s->playing, want, sizeof(want));
				s->go = false;
				s->ended = !s->open;
				LightLock_Unlock(&s_lock);
			}
			stream_fill(i);
		}
		LightEvent_Wait(&s_event);
	}
}

static void dsp_frame(void* arg) { (void)arg; LightEvent_Signal(&s_event); }

// Asks the thread to play `name` on stream i (main thread).
static void stream_want(int i, const char* name)
{
	Stream* s = &s_st[i];
	LightLock_Lock(&s_lock);
	bool change = strcmp(s->wanted, name) != 0;
	if (change) {
		snprintf(s->wanted, PATH_LEN, "%s", name);
		s->go = true;
		s->ended = false;
	}
	LightLock_Unlock(&s_lock);
	if (change) LightEvent_Signal(&s_event);
}

// A one-off (non-looping) stream has played to its end and its last buffer has finished.
static bool stream_done(int i)
{
	Stream* s = &s_st[i];
	LightLock_Lock(&s_lock);
	bool ended = s->ended && !s->go;
	LightLock_Unlock(&s_lock);
	if (!ended) return false;
	for (int b = 0; b < NUM_BUFS; b++) if (s->wb[b].status == NDSP_WBUF_QUEUED || s->wb[b].status == NDSP_WBUF_PLAYING) return false;
	return true;
}

static void stream_mix(int i, float v)
{
	float mix[12] = { 0 };
	mix[0] = mix[1] = v;
	ndspChnSetMix(i, mix);
}

// ---- short sounds ---------------------------------------------------------------------------------------

// "folder/name" decoded whole into linear memory now; -1 if missing.
static int sound_load(const char* name)
{
	if (s_numSnd >= MAX_SOUNDS) return -1;
	char path[64];
	snprintf(path, sizeof(path), "romfs:/audio/%s.ogg", name);
	FILE* f = fopen(path, "rb");
	if (!f) return -1;
	OggVorbis_File vf;
	if (ov_open(f, &vf, NULL, 0) < 0) { fclose(f); return -1; }
	int id = -1;
	vorbis_info* vi = ov_info(&vf, -1);
	ogg_int64_t total = ov_pcm_total(&vf, -1);
	if (vi && vi->channels == 1 && total > 0 && s_bytes + total * 2 <= MAX_SOUND_BYTES) {
		u32 bytes = (u32)total * 2, got = 0;
		s16* data = linearAlloc(bytes);
		while (data && got < bytes) {
			long r = ov_read(&vf, (char*)data + got, (int)(bytes - got), NULL);
			if (r == OV_HOLE) continue;
			if (r <= 0) break;
			got += r;
		}
		if (data && got >= 2) {
			DSP_FlushDataCache(data, got);
			Sound* s = &s_snd[s_numSnd];
			snprintf(s->name, NAME_LEN, "%s", name);
			s->data = data;
			s->frames = got / 2;
			s->rate = (u32)vi->rate;
			s_bytes += bytes;
			id = s_numSnd++;
		} else if (data) linearFree(data);
	}
	ov_clear(&vf);
	return id;
}

// Plays a loaded sound on a free effects channel: volume 0-1+, pan -1 (left) .. 1 (right), pitch x rate.
static void play(int id, float vol, float pan, float pitch)
{
	if (!s_on || id < 0 || vol <= 0.003f) return;
	int ch = -1;
	for (int i = 0; i < FX_CHANS && ch < 0; i++) {
		int c = (s_nextCh + i) % FX_CHANS;
		if (s_fxWb[c].status == NDSP_WBUF_FREE || s_fxWb[c].status == NDSP_WBUF_DONE) ch = c;
	}
	if (ch < 0) return;                                   // all busy: skip it
	s_nextCh = (ch + 1) % FX_CHANS;
	const Sound* s = &s_snd[id];
	int c = FX_CH0 + ch;
	float mix[12] = { 0 };
	mix[0] = vol * (pan > 0 ? 1 - pan * 0.6f : 1);
	mix[1] = vol * (pan < 0 ? 1 + pan * 0.6f : 1);
	ndspChnSetInterp(c, NDSP_INTERP_LINEAR);
	ndspChnSetRate(c, s->rate * pitch);
	ndspChnSetFormat(c, NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(c, mix);
	memset(&s_fxWb[ch], 0, sizeof(s_fxWb[ch]));
	s_fxWb[ch].data_vaddr = s->data;
	s_fxWb[ch].nsamples = s->frames;
	ndspChnWaveBufAdd(c, &s_fxWb[ch]);
}

// Loudness and pan of something at (x, y, z) as heard from the player's head.
static void place(float x, float y, float z, float* vol, float* pan)
{
	float e[3];
	player_eye(1, e);
	float dx = x - e[0], dy = y - e[1], dz = z - e[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
	*vol *= clampf(1.0f - d / 16.0f, 0, 1);
	float rx = cosf(player.yaw), rz = sinf(player.yaw);   // the right-hand direction (yaw 0 looks north)
	*pan = d > 0.5f ? clampf((dx * rx + dz * rz) / d, -1, 1) : 0;
}

void audio_block(u8 block, int what, float x, float y, float z)
{
	if (!s_on || block >= MAX_BLOCKS) return;
	int m = blocks[block].sound;
	if (m == MAT_NONE) return;
	float vol = 1, pan = 0, pitch = 1;
	switch (what) {
	case SND_STEP:  vol = 0.3f;  pitch = 0.92f + 0.16f * rnd(); break;
	case SND_LAND:  vol = 0.5f;  pitch = 0.85f; break;
	case SND_DIG:   vol = 0.22f; pitch = 0.55f + 0.1f * rnd(); break;
	case SND_BREAK: vol = 0.7f;  pitch = 0.75f + 0.1f * rnd(); break;
	case SND_PLACE: vol = 0.6f;  pitch = 0.8f + 0.1f * rnd(); break;
	}
	place(x, y, z, &vol, &pan);
	vol *= settings.sound_volume;
	if (m == MAT_GLASS && what == SND_BREAK) { play(s_glass[rand() & 1], vol, pan, 0.9f + 0.2f * rnd()); return; }
	play(s_steps[m][rand() % 3], vol, pan, pitch);
}

void audio_fx(int fx, float vol, float pitch)
{
	if (!s_on || fx < 0 || fx >= FX_COUNT) return;
	play(s_fx[fx], vol * settings.sound_volume, 0, pitch);
}

void audio_fx_at(int fx, float vol, float x, float y, float z)
{
	if (!s_on || fx < 0 || fx >= FX_COUNT) return;
	float pan = 0;
	place(x, y, z, &vol, &pan);
	play(s_fx[fx], vol * settings.sound_volume, pan, 0.9f + 0.2f * rnd());
}

// ---- the music folder -----------------------------------------------------------------------------------
static bool is_song(const char* name)
{
	return name[0] != '.' && (has_ext(name, ".ogg") || has_ext(name, ".mp3") || has_ext(name, ".wav"));
}

// First start: make the folder, with the game's own songs in it and a note on what it's for. (Once: delete the
// folder to get them back.)
static void music_setup(void)
{
	struct stat st;
	if (stat(MUSIC_DIR, &st) == 0) return;
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/crappycrafty", 0777);
	if (mkdir(MUSIC_DIR, 0777) != 0) return;
	DIR* d = opendir("romfs:/audio/music");
	if (d) {
		struct dirent* e;
		char* buf = malloc(64 * 1024);
		while (buf && (e = readdir(d))) {
			if (!is_song(e->d_name)) continue;
			char from[128], to[128];
			snprintf(from, sizeof(from), "romfs:/audio/music/%.80s", e->d_name);
			snprintf(to, sizeof(to), MUSIC_DIR "/%.80s", e->d_name);
			FILE* in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
			size_t n;
			while (out && (n = fread(buf, 1, 64 * 1024, in)) > 0) fwrite(buf, 1, n, out);
			if (out) fclose(out);
			if (in) fclose(in);
		}
		free(buf);
		closedir(d);
	}
	FILE* f = fopen(MUSIC_DIR "/README.txt", "w");
	if (f) {
		fputs("Crappy Crafty's music. Every .ogg, .mp3 or .wav file in this folder is a song the game may play:\r\n"
		      "now and then a random one, with long quiet stretches between (settings.txt: music_first, music_gap,\r\n"
		      "music_volume). Add songs, delete or replace the ones here; changes count without restarting.\r\n"
		      "Delete this whole folder to get the game's own songs back. WAV files must be 16-bit PCM.\r\n", f);
		fclose(f);
	}
}

// A random song from the folder (full path), one not played yet this round if there is one; false if none.
static bool music_pick(char* out, int len)
{
	char names[MAX_SONGS][64];
	int n = 0;
	DIR* d = opendir(MUSIC_DIR);
	if (!d) return false;
	struct dirent* e;
	while ((e = readdir(d)) && n < MAX_SONGS)
		if (is_song(e->d_name) && strlen(e->d_name) < 64) snprintf(names[n++], 64, "%.63s", e->d_name);
	closedir(d);
	if (!n) return false;
	int fresh[MAX_SONGS], nf = 0;
	for (int i = 0; i < n; i++) {
		bool done = false;
		for (int k = 0; k < s_numPlayed; k++) if (!strcmp(s_played[k], names[i])) done = true;
		if (!done) fresh[nf++] = i;
	}
	if (!nf) {                                             // all played: a new round (not the last one again)
		s_numPlayed = 0;
		for (int i = 0; i < n; i++) if (n == 1 || strcmp(names[i], s_lastSong)) fresh[nf++] = i;
	}
	int pick = fresh[rand() % nf];
	if (s_numPlayed < MAX_SONGS) snprintf(s_played[s_numPlayed++], 64, "%s", names[pick]);
	snprintf(s_lastSong, sizeof(s_lastSong), "%s", names[pick]);
	snprintf(out, len, MUSIC_DIR "/%s", names[pick]);
	return true;
}

static float music_gap(void)
{
	return 60 * (settings.music_gap_min + (settings.music_gap_max - settings.music_gap_min) * rnd());
}

// ---- the game's side ------------------------------------------------------------------------------------

void audio_init(void)
{
	if (R_FAILED(ndspInit())) { hud_message("No sound: sd:/3ds/dspfirm.cdc is missing (run DSP1)"); return; }
	for (int i = 0; i < STREAMS; i++) {
		s_st[i].mem = linearAlloc(NUM_BUFS * BUF_FRAMES * 4);   // room for stereo
		if (!s_st[i].mem) { for (int j = 0; j < i; j++) linearFree(s_st[j].mem); ndspExit(); return; }
		stream_close(i);
	}
	s_st[ST_WIND].loop = s_st[ST_CAVE].loop = true;
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	LightLock_Init(&s_lock);
	LightEvent_Init(&s_event, RESET_ONESHOT);
	ndspSetCallback(dsp_frame, NULL);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	prio = prio + 1 > 0x3F ? 0x3F : prio + 1;              // below the main thread
	s_quit = false;
	s_thread = threadCreate(audio_thread, NULL, 32 * 1024, prio, -2, false);
	if (!s_thread) {
		ndspSetCallback(NULL, NULL);
		for (int i = 0; i < STREAMS; i++) linearFree(s_st[i].mem);
		ndspExit();
		return;
	}
	s_on = true;

	char name[NAME_LEN];
	for (int m = 1; m < MAT_COUNT; m++)
		for (int v = 0; v < 3; v++) {
			snprintf(name, sizeof(name), "steps/%s%d", s_matName[m], v + 1);
			s_steps[m][v] = -1;
			for (int k = 0; k < s_numSnd; k++) if (!strcmp(s_snd[k].name, name)) s_steps[m][v] = k;   // glass = stone
			if (s_steps[m][v] < 0) s_steps[m][v] = sound_load(name);
		}
	static const char* const fx[FX_COUNT] = { "fx/splash", "fx/hurt", "fx/eat", "fx/pop", "fx/fizz", "fx/sleep" };
	for (int i = 0; i < FX_COUNT; i++) s_fx[i] = sound_load(fx[i]);
	s_glass[0] = sound_load("fx/glass1");
	s_glass[1] = sound_load("fx/glass2");

	s_mpg = mpg123_init() == MPG123_OK;
	music_setup();
	s_musicWait = 60 * settings.music_first * rnd();
	s_eerieWait = 90 + 60 * rnd();
}

bool audio_on(void) { return s_on; }

// Every frame: the loops follow where you are, music and eerie sounds come and go.
void audio_update(float dt, bool active)
{
	if (!s_on) return;
	float wind = 0, cave = 0, night = 1 - sky_daylight();
	if (active) {
		float e[3];
		player_eye(1, e);
		int x = (int)floorf(e[0]), y = (int)floorf(e[1]), z = (int)floorf(e[2]);
		float sky = (world_light(x, y, z) >> 4) / 15.0f;
		wind = powf(sky, 1.5f) * (0.45f + 0.55f * clampf((e[1] - 60) / 40, 0, 1)) * (0.8f + 0.2f * night);
		cave = (1 - sky) * clampf((60 - e[1]) / 12, 0, 1);
	}
	float k = clampf(dt * 0.8f, 0, 1);                     // a couple of seconds to change over
	s_wind += (wind - s_wind) * k;
	s_cave += (cave - s_cave) * k;
	float amb = settings.ambient_volume;
	stream_want(ST_WIND, s_wind > 0.01f ? "ambient/wind" : "");
	stream_want(ST_CAVE, s_cave > 0.01f ? "ambient/cave" : "");
	stream_mix(ST_WIND, s_wind * 0.5f * amb);
	stream_mix(ST_CAVE, s_cave * 0.6f * amb);

	// Music: a random song at a random moment, then a long quiet (the title screen too). A file that won't play
	// (a broken one, or a WAV that isn't 16-bit) ends at once and just counts as played.
	if (s_musicPlaying) {
		if (stream_done(ST_MUSIC)) { s_musicPlaying = false; stream_want(ST_MUSIC, ""); s_musicWait = music_gap(); }
	} else if (settings.music_volume > 0 && (s_musicWait -= dt) <= 0) {
		char path[PATH_LEN];
		if (music_pick(path, sizeof(path))) {
			stream_want(ST_MUSIC, path);
			s_musicPlaying = true;
		} else s_musicWait = 60;                           // the folder is empty: look again in a minute
	}
	stream_mix(ST_MUSIC, 0.55f * settings.music_volume);

	// Eerie sounds: deep in the dark fairly often, at night above ground now and then, never by day.
	// (Streamed, not kept in memory: they're several seconds long.)
	if (s_eeriePlaying) {
		if (stream_done(ST_EERIE)) { s_eeriePlaying = false; stream_want(ST_EERIE, ""); }
	} else if (active && (s_eerieWait -= dt) <= 0) {
		bool deep = s_cave > 0.4f, dark = night > 0.7f && rnd() < 0.5f;
		if (deep || dark) {
			s_eerieVol = deep ? 0.3f + 0.35f * rnd() : 0.15f + 0.15f * rnd();
			s_eeriePan = rnd() * 2 - 1;
			stream_want(ST_EERIE, s_eerie[rand() % EERIE_COUNT]);
			s_eeriePlaying = true;
		}
		s_eerieWait = deep ? 90 + 150 * rnd() : dark ? 180 + 240 * rnd() : 60 + 60 * rnd();
	}
	float mix[12] = { 0 };
	float ev = s_eerieVol * amb;
	mix[0] = ev * (s_eeriePan > 0 ? 1 - s_eeriePan * 0.6f : 1);
	mix[1] = ev * (s_eeriePan < 0 ? 1 + s_eeriePan * 0.6f : 1);
	ndspChnSetMix(ST_EERIE, mix);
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
	for (int i = 0; i < FX_CHANS; i++) ndspChnWaveBufClear(FX_CH0 + i);
	ndspExit();
	for (int i = 0; i < STREAMS; i++) linearFree(s_st[i].mem);
	for (int i = 0; i < s_numSnd; i++) linearFree(s_snd[i].data);
	s_numSnd = 0;
	s_on = false;
}

// A line about what's playing (the test script's "audio" command; Claude can't listen to the emulator).
void audio_status(char* out, int n)
{
	if (!s_on) { snprintf(out, n, "audio off"); return; }
	int busy = 0;
	for (int i = 0; i < FX_CHANS; i++) if (ndspChnIsPlaying(FX_CH0 + i)) busy++;
	LightLock_Lock(&s_lock);
	snprintf(out, n, "sounds %d (%lu KB)  wind %.2f [%s] pos %lu  cave %.2f [%s] pos %lu  music [%s] pos %lu wait %.0f  eerie [%s] in %.0f  fx busy %d",
	         s_numSnd, (unsigned long)(s_bytes / 1024), s_wind, s_st[ST_WIND].playing, (unsigned long)ndspChnGetSamplePos(ST_WIND),
	         s_cave, s_st[ST_CAVE].playing, (unsigned long)ndspChnGetSamplePos(ST_CAVE), s_st[ST_MUSIC].playing,
	         (unsigned long)ndspChnGetSamplePos(ST_MUSIC), s_musicWait, s_st[ST_EERIE].playing, s_eerieWait, busy);
	LightLock_Unlock(&s_lock);
}

// Tests: start a piece of music now, or an eerie sound in a moment.
void audio_test(const char* what)
{
	if (!strcmp(what, "music")) s_musicWait = 0;
	else if (!strcmp(what, "eerie")) s_eerieWait = 0;
}
