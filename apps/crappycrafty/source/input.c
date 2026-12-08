// Input: the buttons, the touch screen and the sticks, read once a frame (in_scan) and asked for by the rest of
// the game through in_held / in_down / in_touch / in_circle / in_cstick.
//
// Normally that's straight from HID. When sdmc:/3ds/crappycrafty/autotest.txt exists, the game plays that script
// instead (Claude's emulator tests: no keyboard, mouse or window focus needed, so the PC stays free for the user).
// The script is renamed to autotest.ran when it starts, so it runs once. Commands, one per line (# comments):
//   wait N                    N frames with nothing pressed
//   hold KEYS N               KEYS (A,B,X,Y,L,R,ZL,ZR,UP,DOWN,LEFT,RIGHT,START,SELECT, joined by +) for N frames
//   circle DX DY N            the Circle Pad pushed (-156..156) for N frames
//   touch X Y N               the stylus on (X, Y) for N frames, then lifted for one
//   drag X0 Y0 X1 Y1 N        the stylus dragged over N frames, then lifted
//   tp X Y Z                  the player moved there (feet); Y 127 = onto the ground there
//   village [DX DZ [UP]]      to the nearest village's well (plus DX, DZ), onto the ground, or UP above it
//   look YAW PITCH            radians (yaw pi/2 faces east)
//   time T                    the world's clock, ticks (0 dawn, 6000 noon, 13000 dusk, 18000 midnight)
//   give ITEM COUNT           into the inventory
//   slot N                    selects hotbar slot N (0-8)
//   shot NAME                 the two screens as sdmc:/3ds/crappycrafty/shots/NAME.bmp (400 x 480)
//   log WORDS                 a line in sdmc:/3ds/crappycrafty/autotest.log (with the player's position)
//   block X Y Z               logs the block there (name and meta)
//   audio [music|eerie]       logs what's playing (stream positions, loudness); music/eerie start one now
//   buildings                 logs the nearest village's buildings
//   fill X0 Y0 Z0 X1 Y1 Z1 NAME [META]   sets a box of blocks (NAME air clears)
//   fluids                    logs how many liquid updates are waiting
//   grow N                    runs N extra rounds of random ticks (crops grow, soil dries)
//   clearinv                  empties the inventory (give then fills from slot 0)
//   heal                      alive, full health, not burning
//   god                       no damage from now on (for teleporting into rock and the like)
//   freeze 1|0                the player hangs still where tp put them (no gravity, no walking): aerial views
//   quit                      saves and quits, like START (also done at the end of the script)
//   title                     as the first line: start on the title screen (otherwise a test goes straight
//                             into settings.txt's world); START in a world goes back to it, the script's end quits
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "game.h"

#define SCRIPT_PATH "sdmc:/3ds/crappycrafty/autotest.txt"
#define MAX_LINES   400
#define LINE_LEN    96

bool test_god, test_freeze;
static u32 s_held, s_down, s_prevHeld;
static touchPosition s_touch;
static circlePosition s_circle, s_cstick;

static bool s_auto;
static char (*s_lines)[LINE_LEN];
static int  s_numLines, s_line;
static int  s_left;                      // frames left of the current command
static char s_cmd[16];
static u32  s_keys;
static int  s_a[6];
static int  s_total;
static bool s_quit;
static char s_shot[40];                  // a screenshot to take after this frame
static FILE* s_log;

static u32 key_bits(const char* t)
{
	static const struct { const char* n; u32 k; } names[] = {
		{ "A", KEY_A }, { "B", KEY_B }, { "X", KEY_X }, { "Y", KEY_Y }, { "L", KEY_L }, { "R", KEY_R },
		{ "ZL", KEY_ZL }, { "ZR", KEY_ZR }, { "UP", KEY_DUP }, { "DOWN", KEY_DDOWN }, { "LEFT", KEY_DLEFT },
		{ "RIGHT", KEY_DRIGHT }, { "START", KEY_START }, { "SELECT", KEY_SELECT } };
	u32 k = 0;
	char buf[LINE_LEN];
	snprintf(buf, sizeof(buf), "%s", t);
	for (char* p = strtok(buf, "+"); p; p = strtok(NULL, "+"))
		for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
			if (!strcasecmp(p, names[i].n)) k |= names[i].k;
	return k;
}

void in_init(void)
{
	char* text = text_read(SCRIPT_PATH);
	if (!text) return;
	s_lines = malloc(MAX_LINES * LINE_LEN);
	if (!s_lines) { free(text); return; }
	char* cur = text_body(text);
	for (char* line; s_numLines < MAX_LINES && (line = text_next_line(&cur)); ) {
		char* c = strchr(line, '#');
		if (c) *c = '\0';
		char* p = text_skip_ws(line);
		text_trim_end(p);
		if (!*p) continue;
		snprintf(s_lines[s_numLines++], LINE_LEN, "%s", p);
	}
	free(text);
	remove("sdmc:/3ds/crappycrafty/autotest.ran");
	rename(SCRIPT_PATH, "sdmc:/3ds/crappycrafty/autotest.ran");
	mkdir("sdmc:/3ds/crappycrafty/shots", 0777);
	s_log = fopen("sdmc:/3ds/crappycrafty/autotest.log", "w");
	s_auto = true;
}

bool in_autotest(void) { return s_auto; }
bool in_script_over(void) { return s_auto && s_quit; }
bool in_title_test(void) { return s_auto && s_numLines > 0 && !strcmp(s_lines[0], "title"); }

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
	while (s_left <= 0 && !s_quit) {
		if (s_line >= s_numLines) { s_quit = true; return; }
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
		else if (!strcmp(s_cmd, "touch")) { sscanf(rest, "%d %d %d", &s_a[0], &s_a[1], &s_left); s_left++; }
		else if (!strcmp(s_cmd, "drag")) { sscanf(rest, "%d %d %d %d %d", &s_a[0], &s_a[1], &s_a[2], &s_a[3], &s_left); s_a[4] = s_left; s_left++; }
		else if (!strcmp(s_cmd, "tp")) {
			float x, y, z;
			if (sscanf(rest, "%f %f %f", &x, &y, &z) == 3) {
				player.x = player.px = x; player.y = player.py = y; player.z = player.pz = z;
				player.vx = player.vy = player.vz = 0; player.fall = 0;
				if (y >= CHUNK_H - 1) player.need_settle = true;      // lands on the ground once it's loaded
			}
		}
		else if (!strcmp(s_cmd, "village")) {                      // to the nearest village: x z offsets from its well
			int vx, vz, ox = 0, oz = 0, up = -1;
			sscanf(rest, "%d %d %d", &ox, &oz, &up);
			if (village_find((int)player.x, (int)player.z, &vx, &vz)) {
				player.x = player.px = vx + ox + 0.5; player.z = player.pz = vz + oz + 0.5;
				if (up >= 0) player.y = player.py = gen_surface_height(vx + ox, vz + oz) + up;   // hanging (with freeze)
				else { player.y = player.py = CHUNK_H - 1; player.need_settle = true; }
				player.vx = player.vy = player.vz = 0;
				logf_("village at %d %d", vx, vz);
			} else logf_("no village near");
		}
		else if (!strcmp(s_cmd, "look")) sscanf(rest, "%f %f", &player.yaw, &player.pitch);
		else if (!strcmp(s_cmd, "time")) world.time = atoll(rest);
		else if (!strcmp(s_cmd, "give")) {
			int n = 1;
			if (sscanf(rest, "%95s %d", arg, &n) >= 1) {
				int id = item_by_name(arg);
				if (id >= 0) inv_add(player.inv, INV_SLOTS, stack_of(id, n));
				else logf_("give: no item %s", arg);
			}
		}
		else if (!strcmp(s_cmd, "shot")) { snprintf(s_shot, sizeof(s_shot), "%.31s", rest); s_left = 3; s_keys = 0; }
		else if (!strcmp(s_cmd, "log")) logf_("%s  (player %.2f %.2f %.2f look %.2f %.2f)", rest, player.x, player.y, player.z, player.yaw, player.pitch);
		else if (!strcmp(s_cmd, "block")) {
			int x, y, z;
			if (sscanf(rest, "%d %d %d", &x, &y, &z) == 3) {
				u8 b = world_block(x, y, z);
				logf_("block %d %d %d = %s meta %d", x, y, z, blocks[b].name, world_meta(x, y, z));
			}
		}
		else if (!strcmp(s_cmd, "fill")) {
			int x0, y0, z0, x1, y1, z1, meta = 0;
			char name[32];
			if (sscanf(rest, "%d %d %d %d %d %d %31s %d", &x0, &y0, &z0, &x1, &y1, &z1, name, &meta) >= 7) {
				int id = strcmp(name, "air") ? block_by_name(name) : 0;
				if (id < 0) logf_("fill: no block %s", name);
				else
					for (int x = x0; x <= x1; x++) for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++)
						world_set_block_soft(x, y, z, (u8)id, (u8)meta);
			}
		}
		else if (!strcmp(s_cmd, "fluids")) logf_("fluid updates pending: %d", fluid_pending());
		else if (!strcmp(s_cmd, "grow")) for (int i = atoi(rest); i > 0; i--) farm_tick();
		else if (!strcmp(s_cmd, "clearinv")) memset(player.inv, 0, sizeof(player.inv));
		else if (!strcmp(s_cmd, "audio")) {
			char buf[512];
			if (*rest) audio_test(rest);
			audio_status(buf, sizeof(buf));
			logf_("%s", buf);
		}
		else if (!strcmp(s_cmd, "heal")) {
			player.dead = false; player.health = MAX_HEALTH; player.fire = 0; player.air = MAX_AIR; player.hurt = 0;
		}
		else if (!strcmp(s_cmd, "buildings")) {
			char buf[1024];
			village_describe((int)player.x, (int)player.z, buf, sizeof(buf));
			logf_("buildings:\n%s", buf);
		}
		else if (!strcmp(s_cmd, "slot")) player.hotbar_sel = atoi(rest) % 9;
		else if (!strcmp(s_cmd, "god")) test_god = true;
		else if (!strcmp(s_cmd, "freeze")) test_freeze = atoi(rest) != 0;
		else if (!strcmp(s_cmd, "quit")) s_quit = true;
		else if (!strcmp(s_cmd, "title")) {}
		else logf_("unknown command: %s", l);
	}
}

void in_scan(void)
{
	hidScanInput();
	if (!s_auto) {
		s_held = hidKeysHeld();
		s_down = hidKeysDown();
		hidTouchRead(&s_touch);
		hidCircleRead(&s_circle);
		hidCstickRead(&s_cstick);
		return;
	}
	s_total++;
	next_command();
	u32 held = 0;
	memset(&s_touch, 0, sizeof(s_touch));
	memset(&s_circle, 0, sizeof(s_circle));
	memset(&s_cstick, 0, sizeof(s_cstick));
	if (s_quit) held = KEY_START;
	else if (s_left > 0) {
		if (!strcmp(s_cmd, "hold")) held = s_keys;
		else if (!strcmp(s_cmd, "circle")) { s_circle.dx = s_a[0]; s_circle.dy = s_a[1]; }
		else if (!strcmp(s_cmd, "touch") && s_left > 1) { held = KEY_TOUCH; s_touch.px = s_a[0]; s_touch.py = s_a[1]; }
		else if (!strcmp(s_cmd, "drag") && s_left > 1) {
			int n = s_a[4], i = n - (s_left - 1);          // 0 .. n-1
			held = KEY_TOUCH;
			s_touch.px = s_a[0] + (s_a[2] - s_a[0]) * i / (n > 1 ? n - 1 : 1);
			s_touch.py = s_a[1] + (s_a[3] - s_a[1]) * i / (n > 1 ? n - 1 : 1);
		}
		s_left--;
	}
	s_down = held & ~s_prevHeld;
	s_prevHeld = held;
	s_held = held;
}

u32  in_held(void) { return s_held; }
u32  in_down(void) { return s_down; }
void in_touch(touchPosition* t) { *t = s_touch; }
void in_circle(circlePosition* c) { *c = s_circle; }
void in_cstick(circlePosition* c) { *c = s_cstick; }

// ---- screenshots --------------------------------------------------------------------------------------------

// The screens' framebuffers are 240 tall columns (the screens are mounted turned), BGR8, top-left at the end of
// the first column. libctru double-buffers: gfxGetFramebuffer gives the one being drawn next, which holds the
// frame before last; for a test picture that's close enough (shots wait 3 frames).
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
	snprintf(path, sizeof(path), "sdmc:/3ds/crappycrafty/shots/%s.bmp", name);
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

// Right after C3D_FrameBegin (the last frame's transfer is done, so the buffer isn't being written): takes a
// screenshot the script asked for.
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
