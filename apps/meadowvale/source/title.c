// Title screen / main menu: pick one of NUM_WORLDS save slots, start or continue it, or delete it.
#include <math.h>
#include <stdio.h>
#include "game.h"

static SaveData slots[NUM_WORLDS];
static bool     used[NUM_WORLDS];
static int      sel;
static bool     confirm_delete;
static int      frame;

#define SLOT_X  16
#define SLOT_Y  34
#define SLOT_W  (BOT_W - 32)
#define SLOT_H  46
#define SLOT_GAP 6

static void refresh_slots(void)
{
	for (int i = 0; i < NUM_WORLDS; i++) used[i] = save_load(i, &slots[i]);
}

void title_enter(void)
{
	map_set(MAP_WORLD);   // the title screen always shows the outdoor map
	refresh_slots();
	confirm_delete = false;
}

static int slot_at(int x, int y)
{
	for (int i = 0; i < NUM_WORLDS; i++) {
		int sy = SLOT_Y + i * (SLOT_H + SLOT_GAP);
		if (x >= SLOT_X && x < SLOT_X + SLOT_W && y >= sy && y < sy + SLOT_H) return i;
	}
	return -1;
}

TitleResult title_update(u32 down, int* slot_out)
{
	frame++;

	if (confirm_delete) {
		if (down & KEY_A) { save_delete(sel); refresh_slots(); confirm_delete = false; }
		if (down & KEY_B) confirm_delete = false;
		return TITLE_STAY;
	}

	if (down & (KEY_DUP | KEY_CPAD_UP))     sel = (sel + NUM_WORLDS - 1) % NUM_WORLDS;
	if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) sel = (sel + 1) % NUM_WORLDS;

	if (down & KEY_TOUCH) {
		touchPosition tp;
		hidTouchRead(&tp);
		int s = slot_at(tp.px, tp.py);
		if (s >= 0) {
			if (s == sel) { *slot_out = sel; return TITLE_PLAY; }   // tap a selected world again to play
			sel = s;
		}
	}

	if (down & KEY_A) { *slot_out = sel; return TITLE_PLAY; }
	if ((down & KEY_X) && used[sel]) confirm_delete = true;
	if (down & KEY_START) return TITLE_QUIT;
	return TITLE_STAY;
}

void title_draw_top(void)
{
	// Slowly drifting view of the colony, with the day/night cycle running fast in the background
	float t = frame * 0.004f;
	int camx = (int)(MAP_W * TILE * SCALE / 2 - TOP_W / 2 + sinf(t) * 300);
	int camy = (int)(MAP_H * TILE * SCALE / 2 - TOP_H / 2 + sinf(t * 0.7f) * 160);
	float clock = fmodf(START_MINUTES + frame * 1.5f, 1440.0f);
	draw_tiles(camx, camy, frame, NULL);
	draw_lighting(camx, camy, frame, clock, 1.0f);

	C2D_DrawRectSolid(0, 50, 0, TOP_W, 96, C2D_Color32(0, 0, 0, 110));
	draw_text("Meadowvale", TOP_W / 2 + 2, 60 + 2, 1.4f, COL_INK, C2D_AlignCenter);
	draw_text("Meadowvale", TOP_W / 2, 60, 1.4f, COL_GOLD, C2D_AlignCenter);
	draw_text("a tiny colony on Earth's very warm Moon", TOP_W / 2, 112, 0.55f, COL_PAPER, C2D_AlignCenter);

	if ((frame / 30) % 2 == 0)
		draw_text("Choose a world on the lower screen", TOP_W / 2, 200, 0.5f, COL_PAPER, C2D_AlignCenter);

	// A mistake in one of the romfs/*.txt files: say where, so it's easy to fix
	if (content_warnings > 0) {
		char msg[160];
		snprintf(msg, sizeof(msg), "Text file problem%s: %s", content_warnings > 1 ? "s" : "", content_warning);
		C2D_DrawRectSolid(0, 222, 0, TOP_W, 18, C2D_Color32(60, 10, 10, 220));
		draw_text(msg, TOP_W / 2, 224, 0.4f, C2D_Color32(255, 180, 170, 255), C2D_AlignCenter);
	}
}

void title_draw_bottom(void)
{
	char line[96], clock[16];
	draw_text("Choose a world", BOT_W / 2, 6, 0.6f, COL_GOLD, C2D_AlignCenter);

	for (int i = 0; i < NUM_WORLDS; i++) {
		float y = SLOT_Y + i * (SLOT_H + SLOT_GAP);
		bool on = i == sel;
		draw_panel(on ? UI_SLOT_ON : UI_SLOT, SLOT_X, y, SLOT_W, SLOT_H);

		snprintf(line, sizeof(line), "World %d", i + 1);
		draw_text(line, SLOT_X + 10, y + 4, 0.6f, COL_PAPER, 0);

		if (used[i]) {
			const SaveData* s = &slots[i];
			format_clock(clock, sizeof(clock), s->minutes);
			int tier = rep_tier(s->reputation);
			snprintf(line, sizeof(line), "Day %lu  -  %s  -  %ld cr  -", (unsigned long)s->day, clock, (long)s->money);
			draw_text(line, SLOT_X + 10, y + 25, 0.45f, COL_DIM, 0);
			draw_text(rep_tier_name(tier), SLOT_X + 14 + text_width(line, 0.45f), y + 25, 0.45f, rep_tier_color(tier), 0);

			u32 mins = s->play_frames / 60 / 60;
			if (mins >= 60) snprintf(line, sizeof(line), "%luh %02lum", (unsigned long)(mins / 60), (unsigned long)(mins % 60));
			else            snprintf(line, sizeof(line), "%lum played", (unsigned long)mins);
			draw_text(line, SLOT_X + SLOT_W - 10, y + 6, 0.45f, COL_DIM, C2D_AlignRight);
			draw_sky_icon(SLOT_X + SLOT_W - 18, y + 32, s->minutes);
		} else {
			draw_text("Empty - start a new world", SLOT_X + 10, y + 25, 0.45f, COL_DIM, 0);
		}
	}

	draw_text("A: Play     X: Delete     START: Quit", BOT_W / 2, 200, 0.45f, COL_DIM, C2D_AlignCenter);
	draw_text("Tap a world to select, tap again to play", BOT_W / 2, 218, 0.42f, COL_DIM, C2D_AlignCenter);

	if (confirm_delete) {
		C2D_DrawRectSolid(0, 0, 0, BOT_W, BOT_H, C2D_Color32(0, 0, 0, 150));
		draw_panel(UI_BOX, 30, 70, BOT_W - 60, 100);
		snprintf(line, sizeof(line), "Delete World %d?", sel + 1);
		draw_text(line, BOT_W / 2, 80, 0.65f, ui_colors.box_text, C2D_AlignCenter);
		snprintf(line, sizeof(line), "Day %lu will be lost forever.", (unsigned long)slots[sel].day);
		draw_text(line, BOT_W / 2, 108, 0.5f, ui_colors.box_text, C2D_AlignCenter);
		draw_text("A: Delete      B: Cancel", BOT_W / 2, 138, 0.5f, ui_colors.danger_text, C2D_AlignCenter);
	}
}
