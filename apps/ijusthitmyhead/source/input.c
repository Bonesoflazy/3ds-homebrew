// Input: the buttons and the Circle Pad, read once a frame (in_scan) and asked for by main.c through in_held /
// in_down / in_circle.
//
// Normally that's straight from HID. When sdmc:/3ds/ijusthitmyhead/autotest.txt exists, the game plays that script
// instead (Claude's emulator tests through the workspace's tools/emu.ps1 -Action quiet: no keyboard, mouse or window
// focus needed, so the PC stays free for the user; copied from Crappy Crafty's input.c). The script is renamed to
// autotest.ran when it starts, so it runs once. At its end the log says "end" and the game carries on with nothing
// pressed (it never quits: an app that exits makes Azahar bring its window to the front). Commands, one per line
// (# comments):
//   wait N            N frames with nothing pressed
//   hold KEYS N       KEYS (A,B,X,Y,L,R,UP,DOWN,LEFT,RIGHT,START,SELECT, joined by +) for N frames
//   circle DX DY N    the Circle Pad pushed (-156..156; DY up = forward) for N frames
//   tp X Z [YAW]      you, moved to (X, Z) in tiles, standing on the floor there, facing YAW (radians, 0 = north)
//   shot NAME         the two screens as sdmc:/3ds/ijusthitmyhead/shots/NAME.bmp (400 x 480)
//   log WORDS         a line in sdmc:/3ds/ijusthitmyhead/autotest.log (with your position)
//   menu              (anywhere in the script) start at the main menu; without it a script starts straight in a
//                     night in save 1
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "game.h"

#define DIR         "sdmc:/3ds/ijusthitmyhead"
#define SCRIPT_PATH DIR "/autotest.txt"
#define MAX_LINES   200
#define LINE_LEN    96

static u32 s_held, s_down, s_prevHeld;
static circlePosition s_circle;

static bool s_auto, s_over, s_menu;
static char (*s_lines)[LINE_LEN];
static int  s_numLines, s_line;
static int  s_left;                      // frames left of the current command
static char s_cmd[16];
static u32  s_keys;
static int  s_a[2];
static int  s_total;
static char s_shot[40];                  // a screenshot to take after this frame
static FILE* s_log;
static bool s_tp;
static float s_tpX, s_tpZ, s_tpYaw;
static const Player* s_player;

static u32 key_bits(const char* t)
{
	static const struct { const char* n; u32 k; } names[] = {
		{ "A", KEY_A }, { "B", KEY_B }, { "X", KEY_X }, { "Y", KEY_Y }, { "L", KEY_L }, { "R", KEY_R },
		{ "UP", KEY_DUP }, { "DOWN", KEY_DDOWN }, { "LEFT", KEY_DLEFT }, { "RIGHT", KEY_DRIGHT },
		{ "START", KEY_START }, { "SELECT", KEY_SELECT } };
	u32 k = 0;
	char buf[LINE_LEN];
	snprintf(buf, sizeof(buf), "%s", t);
	for (char* p = strtok(buf, "+"); p; p = strtok(NULL, "+"))
		for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
			if (!strcasecmp(p, names[i].n)) k |= names[i].k;
	return k;
}

void in_init(const Player* p)
{
	s_player = p;
	char* text = text_read(SCRIPT_PATH);
	if (!text) return;
	s_lines = malloc(MAX_LINES * LINE_LEN);
	if (!s_lines) { free(text); return; }
	char* cur = text_body(text);
	for (char* line; s_numLines < MAX_LINES && (line = text_next_line(&cur)); ) {
		char* c = strchr(line, '#');
		if (c) *c = '\0';
		char* q = text_skip_ws(line);
		text_trim_end(q);
		if (!*q) continue;
		if (!strcmp(q, "menu")) s_menu = true;
		snprintf(s_lines[s_numLines++], LINE_LEN, "%s", q);
	}
	free(text);
	remove(DIR "/autotest.ran");
	rename(SCRIPT_PATH, DIR "/autotest.ran");
	mkdir(DIR "/shots", 0777);
	s_log = fopen(DIR "/autotest.log", "w");
	s_auto = true;
}

bool in_autotest(void) { return s_auto; }

static void logf_(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char* fmt, ...)
{
	if (!s_log) return;
	va_list ap;
	va_start(ap, fmt);
	fprintf(s_log, "%6d  ", s_total);
	vfprintf(s_log, fmt, ap);
	fputc('\n', s_log);
	va_end(ap);
	fflush(s_log);
}

// Starts the next command (instant ones run straight away, several per frame).
static void next_command(void)
{
	while (s_left <= 0 && !s_over) {
		if (s_line >= s_numLines) {
			s_over = true;
			logf_("end");
			if (s_log) { fclose(s_log); s_log = NULL; }
			return;
		}
		char* l = s_lines[s_line++];
		char arg[LINE_LEN] = "";
		memset(s_a, 0, sizeof(s_a));
		s_cmd[0] = '\0';
		sscanf(l, "%15s", s_cmd);
		const char* rest = l + strlen(s_cmd);
		while (*rest == ' ' || *rest == '\t') rest++;
		if (!strcmp(s_cmd, "wait")) { s_left = atoi(rest); s_keys = 0; }
		else if (!strcmp(s_cmd, "hold")) { sscanf(rest, "%95s %d", arg, &s_left); s_keys = key_bits(arg); }
		else if (!strcmp(s_cmd, "circle")) sscanf(rest, "%d %d %d", &s_a[0], &s_a[1], &s_left);
		else if (!strcmp(s_cmd, "tp")) {
			s_tpYaw = s_player->yaw;
			if (sscanf(rest, "%f %f %f", &s_tpX, &s_tpZ, &s_tpYaw) >= 2) s_tp = true;
		}
		else if (!strcmp(s_cmd, "menu")) { }
		else if (!strcmp(s_cmd, "shot")) { snprintf(s_shot, sizeof(s_shot), "%.31s", rest); s_left = 3; s_keys = 0; }
		else if (!strcmp(s_cmd, "log")) {
			int drawn, total, clips, quads;
			render_blocks(&drawn, &total);
			render_clip_stats(&clips, &quads);
			logf_("%s  (you %.2f %.2f %.2f facing %.2f, %d of %d blocks drawn, %d clips, %d clip quads)", rest, s_player->x,
			      s_player->y, s_player->z, s_player->yaw, drawn, total, clips, quads);
		}
		else logf_("unknown command: %s", l);
	}
}

bool in_wants_menu(void) { return !s_auto || s_menu; }

void in_scan(void)
{
	hidScanInput();
	if (!s_auto) {
		s_held = hidKeysHeld();
		s_down = hidKeysDown();
		hidCircleRead(&s_circle);
		return;
	}
	s_total++;
	next_command();
	u32 held = 0;
	memset(&s_circle, 0, sizeof(s_circle));
	if (s_left > 0) {
		if (!strcmp(s_cmd, "hold")) held = s_keys;
		else if (!strcmp(s_cmd, "circle")) { s_circle.dx = s_a[0]; s_circle.dy = s_a[1]; }
		s_left--;
	}
	s_down = held & ~s_prevHeld;
	s_prevHeld = held;
	s_held = held;
}

u32  in_held(void) { return s_held; }
u32  in_down(void) { return s_down; }
void in_circle(circlePosition* c) { *c = s_circle; }

bool in_take_tp(float* x, float* z, float* yaw)
{
	if (!s_tp) return false;
	s_tp = false;
	*x = s_tpX; *z = s_tpZ; *yaw = s_tpYaw;
	return true;
}

// ---- screenshots --------------------------------------------------------------------------------------------

// The screens' framebuffers are 240 tall columns (the screens are mounted turned), BGR8, top-left at the end of
// the first column. gfxGetFramebuffer gives the one being drawn next, which holds the frame before last; for a
// test picture that's close enough (shots wait 3 frames).
static void put_screen(u8* img, int imgw, gfxScreen_t scr, int w, int ox, int oy)
{
	u16 fw, fh;
	u8* fb = gfxGetFramebuffer(scr, GFX_LEFT, &fw, &fh);   // fw = 240 (the short side), fh = the long side
	if (!fb) return;
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < w && x < fh; x++) {
			const u8* s = fb + (x * fw + (fw - 1 - y)) * 3;
			u8* d = img + ((oy + y) * imgw + ox + x) * 3;
			d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
		}
}

static void take_shot(const char* name)
{
	const int W = 400, H = 480;
	u8* img = calloc(W * H, 3);
	if (!img) return;
	put_screen(img, W, GFX_TOP, 400, 0, 0);
	put_screen(img, W, GFX_BOTTOM, 320, 40, 240);
	char path[96];
	snprintf(path, sizeof(path), DIR "/shots/%s.bmp", name);
	FILE* f = fopen(path, "wb");
	if (f) {
		u8 h[54] = { 'B', 'M' };
		u32 data = W * H * 3, size = 54 + data;
		memcpy(h + 2, &size, 4);
		h[10] = 54; h[14] = 40;
		memcpy(h + 18, &W, 4);
		s32 negh = -H;                                  // top-down rows
		memcpy(h + 22, &negh, 4);
		h[26] = 1; h[28] = 24;
		memcpy(h + 34, &data, 4);
		fwrite(h, 1, 54, f);
		fwrite(img, 1, data, f);
		fclose(f);
		logf_("shot %s", name);
	}
	free(img);
}

// Right after C3D_FrameBegin (the last frame's transfer is done): takes a screenshot the script asked for.
void in_frame_start(void)
{
	if (s_shot[0] && s_left <= 1) { take_shot(s_shot); s_shot[0] = '\0'; }
}

void in_exit(void)
{
	if (s_log) { logf_("end"); fclose(s_log); s_log = NULL; }
	free(s_lines);
	s_lines = NULL;
}
