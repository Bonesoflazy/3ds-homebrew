// Lava fishing: cast, wait for a bite, hook it in time, then a timing minigame to reel it in.
// Which fish exist, how often they bite and how hard they are: items.txt (fish = , difficulty = ).
// Timing: tuning.txt (fish_wait_min/max, fish_react_ms, fish_hits, fish_misses).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "game.h"

typedef enum { ST_OFF, ST_WAIT, ST_BITE, ST_REEL } Stage;

static Stage stage;
static int   timer;          // frames left in the current stage
static int   fish;           // index into items[]
static float needle, needle_v;
static float zone_c, zone_w; // target zone centre / width, 0..1 along the bar
static int   hits, misses;
static int   flash;          // frames of hit/miss feedback
static bool  last_hit;

static int pick_fish(void)
{
	int total = 0;
	for (int i = 0; i < item_count; i++) if (items[i].fish > 0) total += items[i].fish;
	if (total <= 0) return -1;
	int r = rand() % total;
	for (int i = 0; i < item_count; i++) {
		if (items[i].fish <= 0) continue;
		if (r < items[i].fish) return i;
		r -= items[i].fish;
	}
	return -1;
}

static void new_zone(void)
{
	zone_w = 0.34f - 0.05f * (items[fish].difficulty - 1);   // difficulty 1: 34% of the bar ... 5: 14%
	zone_c = zone_w / 2 + (float)rand() / RAND_MAX * (1 - zone_w);
}

void fishing_start(void)
{
	stage = ST_WAIT;
	int spread = (tuning.fish_wait_max - tuning.fish_wait_min) * 60;
	timer = tuning.fish_wait_min * 60 + (spread > 0 ? rand() % (spread + 1) : 0);
	flash = 0;
}

bool fishing_active(void) { return stage != ST_OFF; }

FishResult fishing_update(u32 down, int* caught_item, char* msg, size_t n)
{
	if (flash > 0) flash--;
	switch (stage) {
	case ST_WAIT:
		if (down & KEY_B) { stage = ST_OFF; snprintf(msg, n, "You reel in your line."); return FISH_CANCELLED; }
		if (down & KEY_A) { stage = ST_OFF; snprintf(msg, n, "Too early! Nothing on the line."); return FISH_ESCAPED; }
		if (--timer <= 0) {
			fish = pick_fish();
			if (fish < 0) { stage = ST_OFF; snprintf(msg, n, "Nothing seems to live in this lava."); return FISH_CANCELLED; }
			stage = ST_BITE;
			timer = tuning.fish_react_ms * 60 / 1000;
		}
		return FISH_RUNNING;

	case ST_BITE:
		if (down & KEY_A) {
			stage = ST_REEL;
			hits = misses = 0;
			needle = 0;
			needle_v = 0.010f * (1 + 0.35f * (items[fish].difficulty - 1));
			new_zone();
			return FISH_RUNNING;
		}
		if ((down & KEY_B) || --timer <= 0) { stage = ST_OFF; snprintf(msg, n, "It got away..."); return FISH_ESCAPED; }
		return FISH_RUNNING;

	case ST_REEL:
		needle += needle_v;
		if (needle > 1) { needle = 1; needle_v = -needle_v; }
		if (needle < 0) { needle = 0; needle_v = -needle_v; }
		if (down & KEY_B) { stage = ST_OFF; snprintf(msg, n, "You let it go."); return FISH_CANCELLED; }
		if (down & KEY_A) {
			last_hit = fabsf(needle - zone_c) <= zone_w / 2;
			flash = 20;
			if (last_hit) {
				if (++hits >= tuning.fish_hits) {
					stage = ST_OFF;
					*caught_item = fish;
					snprintf(msg, n, "You caught a %s!", items[fish].name);
					return FISH_CAUGHT;
				}
				new_zone();
			} else if (++misses > tuning.fish_misses) {
				stage = ST_OFF;
				snprintf(msg, n, "Snap! It slipped off the line.");
				return FISH_ESCAPED;
			}
		}
		return FISH_RUNNING;

	default:
		return FISH_CANCELLED;
	}
}

void fishing_draw(float bx, float by, float rx, float ry, int frame)
{
	if (stage == ST_OFF) return;

	// Line + bobber on the lava
	float bob = stage == ST_BITE ? sinf(frame * 0.9f) * 3 : sinf(frame * 0.08f) * 1.5f;
	u32 line = C2D_Color32(230, 225, 210, 220);
	C2D_DrawLine(rx, ry, line, bx, by + bob, line, 1, 0);
	C2D_DrawImageAt(tile_img[T_BOBBER], bx - TILE * SCALE / 2, by - TILE * SCALE / 2 + bob, 0, NULL, SCALE, SCALE);

	if (stage == ST_WAIT) {
		draw_panel(UI_BOX, 8, 198, TOP_W - 16, 34);
		draw_text("Waiting for a bite...      B: reel in", TOP_W / 2, 205, 0.5f, ui_colors.box_text, C2D_AlignCenter);
		return;
	}
	if (stage == ST_BITE) {
		draw_text("!", bx + 1, by - 48 + 1, 1.2f, COL_INK, C2D_AlignCenter);
		draw_text("!", bx, by - 48, 1.2f, COL_GOLD, C2D_AlignCenter);
		draw_panel(UI_BOX, 8, 198, TOP_W - 16, 34);
		draw_text("It's biting! Press A!", TOP_W / 2, 205, 0.55f, ui_colors.box_text, C2D_AlignCenter);
		return;
	}

	// Reeling: the timing bar
	const float px = 8, py = 150, pw = TOP_W - 16, ph = 82;
	draw_panel(UI_BOX, px, py, pw, ph);
	draw_text("Press A when the marker is in the gold zone!", TOP_W / 2, py + 6, 0.48f, ui_colors.box_text, C2D_AlignCenter);
	const float bx0 = px + 24, bw = pw - 48, byy = py + 32, bh = 16;
	draw_panel(UI_BAR, bx0, byy, bw, bh);
	draw_panel(UI_SELECT, bx0 + (zone_c - zone_w / 2) * bw, byy + 2, zone_w * bw, bh - 4);
	float nx = bx0 + needle * bw;
	C2D_DrawRectSolid(nx - 2, byy - 5, 0, 4, bh + 10, COL_INK);
	C2D_DrawRectSolid(nx - 1, byy - 4, 0, 2, bh + 8, C2D_Color32(255, 250, 235, 255));

	char buf[64];
	snprintf(buf, sizeof(buf), "Reeled: %d/%d", hits, tuning.fish_hits);
	draw_text(buf, px + 24, py + 56, 0.48f, ui_colors.box_text, 0);
	snprintf(buf, sizeof(buf), "Slips left: %d     B: let go", tuning.fish_misses - misses);
	draw_text(buf, px + pw - 24, py + 56, 0.48f, ui_colors.box_text, C2D_AlignRight);
	if (flash > 0)
		draw_text(last_hit ? "Nice!" : "Miss!", nx, byy - 22, 0.5f, last_hit ? C2D_Color32(60, 150, 60, 255) : ui_colors.danger_text, C2D_AlignCenter);
}

void fishing_cancel(void) { stage = ST_OFF; }
