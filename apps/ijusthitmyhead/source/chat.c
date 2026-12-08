// Chat boxes (the user's request, 2026-12-07: a floating caption can cut off or not suit everything, so this is a
// second way, and captions stay). A dream file gives a tile kind words with a "chat" line, pages split by "|":
//
//   chat S  You came back. | I keep the lamps lit for you.
//
// Come within chat_range (default CHAT_RANGE) of one of its cells, facing it, with nothing tall in between, and a
// small "A talk" prompt shows at the bottom of the top screen. A opens a box there; the words type out (A shows the
// rest of the page at once), A turns the page, and after the last one closes the box (B closes it any time). A page
// too long for the box carries on over more pages by itself, so nothing is cut off. chat_name puts a name on the
// box's tab; chat_auto opens it by itself the first time you come that close (once each time you enter the dream).
// While the box is open you stand still and the night's clock waits (main.c).
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"

#define BOX_X       10.0f
#define BOX_W       (TOP_W - 2 * BOX_X)
#define BOX_H       70.0f
#define BOX_Y       (TOP_H - BOX_H - 8.0f)
#define PAD_X       12.0f
#define PAD_Y       9.0f
#define TEXT_SIZE   0.52f
#define LINES       3        // lines on one page of the box

#define NAME_SIZE   0.46f
#define MAX_SCREENS 32       // pages after splitting the long ones
#define SCREEN_LEN  256
#define FACING      1.2f     // radians either side of straight ahead that still count as facing it
#define CLOSE       0.75f    // this close, facing doesn't matter

static C2D_TextBuf s_buf, s_measure;
static bool  s_open;
static int   s_spot = -1;            // the spot you can talk to now (-1 = none)
static int   s_openSpot = -1;
static char  s_screens[MAX_SCREENS][SCREEN_LEN];   // the wrapped pages ('\n' between lines)
static int   s_numScreens, s_screen;
static int   s_letters;              // letters on this page
static float s_typed;                // letters shown so far
static float s_time, s_openTime;     // for the waving edge, the blinking arrow, the box sliding in
static bool  s_autoDone[MAX_CHATS];
static float s_promptAlpha;

void chat_init(void)
{
	s_buf = C2D_TextBufNew(1024);
	s_measure = C2D_TextBufNew(512);
}

void chat_exit(void)
{
	C2D_TextBufDelete(s_buf);
	C2D_TextBufDelete(s_measure);
}

#define REOPEN_WAIT 0.5f   // after a box closes, A waits this long before opening it again (no loop when mashing A)
static float s_closedAt = -10.0f;

void chat_close(void)
{
	if (s_open) s_closedAt = s_time;
	s_open = false;
	s_openSpot = -1;
}

void chat_dream(const Dream* d)
{
	(void)d;
	chat_close();
	s_spot = -1;
	s_promptAlpha = 0.0f;
	memset(s_autoDone, 0, sizeof(s_autoDone));
}

static int utf8_count(const char* s)
{
	int n = 0;
	for (; *s; s++) if (((u8)*s & 0xC0) != 0x80) n++;
	return n;
}

// The first n letters of s (whole UTF-8 characters) into out.
static void utf8_head(char* out, size_t len, const char* s, int n)
{
	size_t i = 0;
	int seen = 0;
	while (s[i] && i + 1 < len) {
		if (((u8)s[i] & 0xC0) != 0x80) { if (seen == n) break; seen++; }
		out[i] = s[i];
		i++;
	}
	out[i] = '\0';
}

static float text_width(const char* s)
{
	C2D_Text t;
	C2D_TextBufClear(s_measure);
	C2D_TextParse(&t, s_measure, s);
	float w;
	C2D_TextGetDimensions(&t, TEXT_SIZE, TEXT_SIZE, &w, NULL);
	return w;
}

static void add_screen(const char* lines)
{
	if (s_numScreens < MAX_SCREENS) snprintf(s_screens[s_numScreens++], SCREEN_LEN, "%s", lines);
}

// Wraps one page to the box's width, word by word, and cuts it into screens of LINES lines.
static void wrap_page(const char* page)
{
	const float max_w = BOX_W - 2 * PAD_X - 14.0f;   // room for the arrow
	char screen[SCREEN_LEN] = "", line[SCREEN_LEN] = "", word[SCREEN_LEN];
	int lines = 0;
	const char* p = page;
	for (;;) {
		while (*p == ' ') p++;
		size_t n = strcspn(p, " ");
		if (n == 0) break;
		if (n > 120) n = 120;   // one word (with a line of words before it, always under SCREEN_LEN)
		memcpy(word, p, n);
		word[n] = '\0';
		p += strcspn(p, " ");

		char trial[SCREEN_LEN];   // the line with this word added (a line never nears SCREEN_LEN: the box is narrower)
		size_t ll = strlen(line);
		if (ll + 1 + n >= sizeof(trial)) n = sizeof(trial) - ll - 2;
		memcpy(trial, line, ll);
		if (ll) trial[ll++] = ' ';
		memcpy(trial + ll, word, n);
		trial[ll + n] = '\0';
		if (line[0] && text_width(trial) > max_w) {
			// The line is full: it goes on the screen, and a full screen becomes a page of its own.
			size_t used = strlen(screen);
			snprintf(screen + used, sizeof(screen) - used, "%s%s", lines ? "\n" : "", line);
			if (++lines == LINES) { add_screen(screen); screen[0] = '\0'; lines = 0; }
			snprintf(line, sizeof(line), "%s", word);
		} else {
			snprintf(line, sizeof(line), "%s", trial);
		}
	}
	if (line[0]) {
		size_t used = strlen(screen);
		snprintf(screen + used, sizeof(screen) - used, "%s%s", lines ? "\n" : "", line);
		lines++;
	}
	if (lines) add_screen(screen);
}

static void show_screen(int i)
{
	s_screen = i;
	s_letters = utf8_count(s_screens[i]);
	s_typed = ui.chat_speed > 0.0f ? 0.0f : (float)s_letters;
}

static void open_chat(const Dream* d, int spot)
{
	const Chat* c = &d->chats[d->chat_spots[spot].chat];
	s_numScreens = 0;
	char page[CHAT_LEN];
	const char* p = c->text;
	while (*p) {
		size_t n = strcspn(p, "|");
		if (n >= sizeof(page)) n = sizeof(page) - 1;
		memcpy(page, p, n);
		page[n] = '\0';
		wrap_page(page);
		p += strcspn(p, "|");
		if (*p == '|') p++;
	}
	if (!s_numScreens) return;
	s_open = true;
	s_openSpot = spot;
	s_openTime = s_time;
	show_screen(0);
}

// Is there a column taller than your eyes between you and the spot (other than the spot's own cell)?
static bool blocked(const Dream* d, const Player* p, const ChatSpot* s)
{
	float dx = s->x - p->x, dz = s->z - p->z, dist = sqrtf(dx * dx + dz * dz);
	int steps = (int)(dist / 0.2f);
	float eye = p->y + EYE_HEIGHT;
	for (int i = 1; i < steps; i++) {
		float f = i * 0.2f / dist;
		int cx = (int)floorf(p->x + dx * f), cz = (int)floorf(p->z + dz * f);
		if (cx == (int)s->x && cz == (int)s->z) break;
		const TileDef* t = dream_tile(d, cx, cz);
		if (t && t->height > eye) return true;
	}
	return false;
}

// The nearest spot you could talk to right now, or -1.
static int find_spot(const Dream* d, const Player* p)
{
	int best = -1;
	float best_d = 1e9f, fx = sinf(p->yaw), fz = -cosf(p->yaw);
	for (int i = 0; i < d->num_chat_spots; i++) {
		const ChatSpot* s = &d->chat_spots[i];
		const TileDef* t = &d->tiles[s->tile];
		float range = t->chat_range > 0.0f ? t->chat_range : CHAT_RANGE;
		float dx = s->x - p->x, dz = s->z - p->z, dist = sqrtf(dx * dx + dz * dz);
		if (dist > range || dist >= best_d) continue;
		if (dist > CLOSE && (dx * fx + dz * fz) / dist < cosf(FACING)) continue;
		if (blocked(d, p, s)) continue;
		best = i;
		best_d = dist;
	}
	return best;
}

bool chat_update(const Dream* d, const Player* p, u32 down, bool can_talk, float dt)
{
	s_time += dt;
	if (!can_talk) {
		chat_close();
		s_spot = -1;
	} else if (s_open) {
		if (s_typed < s_letters) s_typed += ui.chat_speed * dt;
		if (down & KEY_B) chat_close();
		else if (down & KEY_A) {
			if (s_typed < s_letters) s_typed = (float)s_letters;   // show the rest of the page
			else if (s_screen + 1 < s_numScreens) show_screen(s_screen + 1);
			else chat_close();
		}
	} else {
		s_spot = find_spot(d, p);
		if (s_spot >= 0) {
			const ChatSpot* s = &d->chat_spots[s_spot];
			if ((down & KEY_A) && s_time - s_closedAt > REOPEN_WAIT) open_chat(d, s_spot);
			else if (d->tiles[s->tile].chat_auto && !s_autoDone[s->chat]) {
				s_autoDone[s->chat] = true;
				open_chat(d, s_spot);
			}
		}
	}
	float want = !s_open && s_spot >= 0 ? 1.0f : 0.0f;
	s_promptAlpha += (want - s_promptAlpha) * fminf(1.0f, dt * 10.0f);
	return s_open;
}

static void draw_text(const char* s, float x, float y, float size, u32 col)
{
	C2D_Text t;
	C2D_TextParse(&t, s_buf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, size, size, col);
}


static void draw_box(const char* name)
{
	float in = fminf(1.0f, (s_time - s_openTime) / 0.15f);   // slides up and fades in
	float y = BOX_Y + (1.0f - in) * 10.0f;
	u32 fill = ui_col(ui.chat_box, 0.9f * in), edge = ui_col(ui.chat_edge, in);
	if (name[0]) {
		C2D_Text t;
		C2D_TextParse(&t, s_buf, name);
		float w;
		C2D_TextGetDimensions(&t, NAME_SIZE, NAME_SIZE, &w, NULL);
		ui_panel_col(BOX_X + 10, y - 17, w + 20, 24, s_time, 3.1f, fill, edge);
		C2D_TextOptimize(&t);
		C2D_DrawText(&t, C2D_WithColor, BOX_X + 20, y - 14, 0.5f, NAME_SIZE, NAME_SIZE, ui_col(ui.chat_name, in));
	}
	ui_panel_col(BOX_X, y, BOX_W, BOX_H, s_time, 1.7f, fill, edge);

	char shown[SCREEN_LEN];
	utf8_head(shown, sizeof(shown), s_screens[s_screen], (int)s_typed);
	draw_text(shown, BOX_X + PAD_X, y + PAD_Y, TEXT_SIZE, ui_col(ui.chat_text, in));

	if (s_typed >= s_letters && fmodf(s_time, 0.9f) < 0.6f) {   // the page is done: a blinking arrow
		float ax = BOX_X + BOX_W - 18, ay = y + BOX_H - 16 + 2.0f * sinf(s_time * 5.0f);
		u32 c = ui_col(ui.chat_name, in);
		if (s_screen + 1 < s_numScreens) C2D_DrawTriangle(ax - 5, ay, c, ax + 5, ay, c, ax, ay + 6, c, 0.5f);
		else C2D_DrawRectSolid(ax - 3, ay, 0.5f, 6, 6, c);   // the last page: a square
	}
}

static void draw_prompt(const char* name)
{
	// The system font's A button (U+E000), then the name or ui.txt's chat_prompt.
	char s[64];
	snprintf(s, sizeof(s), "\xEE\x80\x80 %s", name[0] ? name : ui.chat_prompt);
	C2D_Text t;
	C2D_TextParse(&t, s_buf, s);
	float w;
	C2D_TextGetDimensions(&t, NAME_SIZE, NAME_SIZE, &w, NULL);
	float x = (TOP_W - w) / 2, y = TOP_H - 30;
	ui_panel_col(x - 10, y - 3, w + 20, 24, s_time, 0.6f, ui_col(ui.chat_box, 0.8f * s_promptAlpha),
	             ui_col(ui.chat_edge, s_promptAlpha));
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, NAME_SIZE, NAME_SIZE, ui_col(ui.chat_text, s_promptAlpha));
}

void chat_draw(const Dream* d)
{
	bool box = s_open && s_openSpot >= 0 && s_openSpot < d->num_chat_spots;
	bool prompt = !box && s_spot >= 0 && s_spot < d->num_chat_spots && s_promptAlpha > 0.02f;
	if (!box && !prompt) return;
	const TileDef* t = &d->tiles[d->chat_spots[box ? s_openSpot : s_spot].tile];
	float slider = osGet3DSliderState();
	hud_prepare_2d();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	for (int eye = 0; eye < (slider > 0.0f ? 2 : 1); eye++) {
		C2D_TextBufClear(s_buf);
		C2D_SceneBegin(render_top_target(eye));
		if (box) draw_box(t->chat_name);
		else draw_prompt(t->chat_name);
		C2D_Flush();
	}
}
