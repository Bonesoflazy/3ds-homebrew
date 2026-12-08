// Windows on the bottom screen, worked by touch: the inventory (with a 2x2 crafting grid), the workbench (3x3),
// the kiln and the crate. SELECT opens and closes the inventory; L on a workbench, kiln or crate opens that.
//
// Touching a slot picks its stack up into your "hand" (the box at the top right) or puts the hand's stack down
// (merging or swapping). The Take button chooses how much moves per touch: All, Half or One. The game keeps
// running while a window is open (you can still walk and look with the buttons).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game.h"

#define SLOT    24
#define ICON    16
#define INV_X   6
#define ROW_UP  22          // the window's own slots (crafting grid, kiln, crate): 3 rows from here
#define ROW_INV 100         // the inventory's 3 rows
#define ROW_BAR 178         // the hotbar row
#define PANEL_X 228         // the right-hand column: hand, Take, Drop, Close
#define BTN_W   86
#define BTN_H   26

enum { MODE_ALL, MODE_HALF, MODE_ONE };
static const char* s_modeName[3] = { "All", "Half", "One" };

static int   s_mode = UI_NONE;
static int   s_take = MODE_ALL;
static int   s_bx, s_by, s_bz;               // the block this window belongs to
static Stack s_grid[9];                      // crafting grid (2x2 uses the first 4 as 2 wide)
static Stack s_hand;

int ui_mode(void) { return s_mode; }

static int grid_w(void) { return s_mode == UI_BENCH ? 3 : 2; }

void ui_open(int mode, int x, int y, int z)
{
	if (s_mode != UI_NONE) ui_close();
	s_mode = mode;
	s_bx = x; s_by = y; s_bz = z;
	if (mode == UI_KILN) be_ensure(x, y, z, BE_KILN);
	if (mode == UI_CRATE) be_ensure(x, y, z, BE_CRATE);
}

static void give_back(Stack* s)
{
	if (stack_empty(s)) return;
	Stack left = *s;
	left.count = (u8)inv_add(player.inv, INV_SLOTS, *s);
	if (left.count) ents_throw(left);
	memset(s, 0, sizeof(*s));
}

void ui_close(void)
{
	for (int i = 0; i < 9; i++) give_back(&s_grid[i]);
	give_back(&s_hand);
	s_mode = UI_NONE;
}

// ---- moving stacks -----------------------------------------------------------------------------------------
static int take_amount(int count)
{
	return s_take == MODE_ALL ? count : s_take == MODE_HALF ? (count + 1) / 2 : 1;
}

static bool same_kind(const Stack* a, const Stack* b) { return a->id == b->id && a->used == b->used; }

static void touch_slot(Stack* s, bool take_only)
{
	if (stack_empty(&s_hand)) {
		if (stack_empty(s)) return;
		int n = take_amount(s->count);
		s_hand = *s;
		s_hand.count = (u8)n;
		if ((s->count -= n) == 0) memset(s, 0, sizeof(*s));
		return;
	}
	if (take_only) {                                         // e.g. the kiln's output: only into the hand
		if (stack_empty(s) || !same_kind(s, &s_hand)) return;
		int room = items[s_hand.id].max_stack - s_hand.count;
		int n = take_amount(s->count);
		if (n > room) n = room;
		s_hand.count += n;
		if ((s->count -= n) == 0) memset(s, 0, sizeof(*s));
		return;
	}
	int n = take_amount(s_hand.count);
	if (stack_empty(s)) {
		*s = s_hand;
		s->count = (u8)n;
		if ((s_hand.count -= n) == 0) memset(&s_hand, 0, sizeof(s_hand));
	} else if (same_kind(s, &s_hand)) {
		int room = items[s->id].max_stack - s->count;
		if (n > room) n = room;
		s->count += n;
		if ((s_hand.count -= n) == 0) memset(&s_hand, 0, sizeof(s_hand));
	} else {                                                 // different things: swap them
		Stack t = *s;
		*s = s_hand;
		s_hand = t;
	}
}

// The crafting result: each touch crafts once into the hand (All: as many times as the hand holds).
static void touch_output(void)
{
	int w = grid_w();
	for (int k = 0; k < 64; k++) {
		Stack out;
		if (!craft_match(s_grid, w, &out)) return;
		if (!stack_empty(&s_hand)) {
			if (!same_kind(&s_hand, &out) || s_hand.count + out.count > items[out.id].max_stack) return;
			s_hand.count += out.count;
		} else s_hand = out;
		craft_take(s_grid, w);
		if (s_take != MODE_ALL) return;
	}
}

// ---- layout ------------------------------------------------------------------------------------------------
typedef struct { int x, y; } Pos;
static Pos inv_pos(int i)          // player.inv index -> screen position
{
	if (i < 9) return (Pos){ INV_X + i * SLOT, ROW_BAR };
	i -= 9;
	return (Pos){ INV_X + (i % 9) * SLOT, ROW_INV + (i / 9) * SLOT };
}
static Pos grid_pos(int i)
{
	int w = grid_w();
	int x0 = w == 3 ? 30 : 42, y0 = w == 3 ? ROW_UP : ROW_UP + 12;
	return (Pos){ x0 + (i % w) * SLOT, y0 + (i / w) * SLOT };
}
static const Pos OUT_POS = { 150, ROW_UP + 24 };
static const Pos KILN_IN_POS = { 60, ROW_UP }, KILN_FUEL_POS = { 60, ROW_UP + 48 }, KILN_OUT_POS = { 150, ROW_UP + 24 };
static Pos crate_pos(int i) { return (Pos){ INV_X + (i % 9) * SLOT, ROW_UP + (i / 9) * SLOT }; }
static const Pos HAND_POS = { PANEL_X + 29, ROW_UP + 4 };

static bool in_slot(Pos p, int x, int y) { return x >= p.x && x < p.x + SLOT && y >= p.y && y < p.y + SLOT; }
static bool in_btn(int bx, int by, int x, int y) { return x >= bx && x < bx + BTN_W && y >= by && y < by + BTN_H; }
#define BTN_TAKE_Y  70
#define BTN_DROP_Y  104
#define BTN_CLOSE_Y 138

static void on_touch(int x, int y)
{
	// Right-hand column.
	if (in_slot(HAND_POS, x, y)) { give_back(&s_hand); return; }
	if (in_btn(PANEL_X, BTN_TAKE_Y, x, y)) { s_take = (s_take + 1) % 3; return; }
	if (in_btn(PANEL_X, BTN_DROP_Y, x, y)) {
		if (!stack_empty(&s_hand)) { ents_throw(s_hand); memset(&s_hand, 0, sizeof(s_hand)); }
		return;
	}
	if (in_btn(PANEL_X, BTN_CLOSE_Y, x, y)) { ui_close(); return; }
	// The inventory.
	for (int i = 0; i < INV_SLOTS; i++) if (in_slot(inv_pos(i), x, y)) { touch_slot(&player.inv[i], false); return; }
	// The window's own slots.
	if (s_mode == UI_INVENTORY || s_mode == UI_BENCH) {
		int w = grid_w();
		for (int i = 0; i < w * w; i++) if (in_slot(grid_pos(i), x, y)) { touch_slot(&s_grid[i], false); return; }
		if (in_slot(OUT_POS, x, y)) touch_output();
	} else if (s_mode == UI_KILN) {
		BlockEnt* e = be_at(s_bx, s_by, s_bz);
		if (!e) return;
		if (in_slot(KILN_IN_POS, x, y)) touch_slot(&e->slot[KILN_IN], false);
		else if (in_slot(KILN_FUEL_POS, x, y)) touch_slot(&e->slot[KILN_FUEL], false);
		else if (in_slot(KILN_OUT_POS, x, y)) touch_slot(&e->slot[KILN_OUT], true);
	} else if (s_mode == UI_CRATE) {
		BlockEnt* e = be_at(s_bx, s_by, s_bz);
		if (!e) return;
		for (int i = 0; i < CRATE_SLOTS; i++) if (in_slot(crate_pos(i), x, y)) { touch_slot(&e->slot[i], false); return; }
	}
}

// A tap counts when the stylus lifts, at the last place it touched (on the first frame of a touch the
// position isn't filled in yet: it reads 0, 0 in Azahar).
static bool s_held;
static int s_tx, s_ty, s_sx, s_sy;                  // last and first position of the touch
static bool tapped(int* x, int* y)
{
	if (in_held() & KEY_TOUCH) {
		touchPosition t;
		in_touch(&t);
		if (t.px || t.py) {
			if (!s_held) { s_sx = t.px; s_sy = t.py; }
			s_tx = t.px; s_ty = t.py; s_held = true;
		}
		return false;
	}
	if (!s_held) return false;
	s_held = false;
	*x = s_tx; *y = s_ty;
	return true;
}

void ui_update(void)
{
	u32 down = in_down();
	int tx, ty;
	bool tap = tapped(&tx, &ty);
	if (player.dead) {
		if (s_mode != UI_NONE) ui_close();
		if (tap && hud_wake_touched(tx, ty)) player_respawn();
		return;
	}
	if (down & KEY_SELECT) {
		if (s_mode != UI_NONE) ui_close();
		else if (player.spawned) ui_open(UI_INVENTORY, 0, 0, 0);
		return;
	}
	if (s_mode == UI_NONE) {
		// The map's buttons: only a touch that began on a button (any other touch is looking around).
		if (tap && hud_bottom_button_at(s_sx, s_sy)) hud_bottom_tap(tx, ty);
		return;
	}
	// A workbench, kiln or crate window closes when you walk away from it or it's gone.
	if (s_mode != UI_INVENTORY) {
		double dx = s_bx + 0.5 - player.x, dy = s_by + 0.5 - player.y, dz = s_bz + 0.5 - player.z;
		u8 b = world_block(s_bx, s_by, s_bz);
		if (dx * dx + dy * dy + dz * dz > 7 * 7 || blocks[b].ui != s_mode) { ui_close(); return; }
	}
	if (tap) on_touch(tx, ty);
}

// ---- drawing ------------------------------------------------------------------------------------------------
static void slot_box(Pos p, u32 fill)
{
	C2D_DrawRectSolid(p.x, p.y, 0.5f, SLOT - 1, SLOT - 1, C2D_Color32(18, 16, 22, 255));
	C2D_DrawRectSolid(p.x + 1, p.y + 1, 0.5f, SLOT - 3, SLOT - 3, fill);
}
#define SLOT_FILL C2D_Color32(78, 72, 88, 255)

static void draw_slot(Pos p, const Stack* s)
{
	slot_box(p, SLOT_FILL);
	hud_draw_stack(s, p.x + 3, p.y + 3, ICON);
}

static void button(int x, int y, const char* label, u32 fill)
{
	C2D_DrawRectSolid(x, y, 0.5f, BTN_W, BTN_H, C2D_Color32(18, 16, 22, 255));
	C2D_DrawRectSolid(x + 1, y + 1, 0.5f, BTN_W - 2, BTN_H - 2, fill);
	hud_text(x + BTN_W / 2, y + 6, 0.48f, C2D_Color32(240, 236, 248, 255), C2D_AlignCenter, "%s", label);
}

static void arrow(int x, int y, float fill)
{
	C2D_DrawRectSolid(x, y + 8, 0.5f, 26, 7, C2D_Color32(70, 64, 80, 255));
	if (fill > 0) C2D_DrawRectSolid(x, y + 8, 0.5f, 26 * clampf(fill, 0, 1), 7, C2D_Color32(240, 220, 150, 255));
	C2D_DrawTriangle(x + 26, y + 4, C2D_Color32(70, 64, 80, 255), x + 34, y + 11.5f, C2D_Color32(70, 64, 80, 255),
	                 x + 26, y + 19, C2D_Color32(70, 64, 80, 255), 0.5f);
}

void ui_draw(void)
{
	u32 title = C2D_Color32(250, 236, 190, 255), dim = C2D_Color32(170, 166, 186, 255);
	C2D_DrawRectSolid(0, 0, 0.5f, 320, 18, C2D_Color32(44, 40, 54, 255));
	static const char* names[] = { "", "Inventory", "Workbench", "Kiln", "Crate" };
	hud_text(6, 1, 0.5f, title, 0, "%s", names[s_mode]);
	hud_text(222, 2, 0.42f, dim, C2D_AlignRight, "Health %d/%d", (player.health + 1) / 2, MAX_HEALTH / 2);

	if (s_mode == UI_INVENTORY || s_mode == UI_BENCH) {
		int w = grid_w();
		for (int i = 0; i < w * w; i++) draw_slot(grid_pos(i), &s_grid[i]);
		Stack out;
		bool has = craft_match(s_grid, w, &out);
		arrow(112, OUT_POS.y, 0);
		slot_box(OUT_POS, C2D_Color32(96, 86, 70, 255));
		if (has) hud_draw_stack(&out, OUT_POS.x + 3, OUT_POS.y + 3, ICON);
		if (s_mode == UI_INVENTORY) hud_text(112, ROW_UP + 58, 0.38f, dim, 0, "3x3 needs a workbench");
	} else if (s_mode == UI_KILN) {
		BlockEnt* e = be_at(s_bx, s_by, s_bz);
		if (e) {
			draw_slot(KILN_IN_POS, &e->slot[KILN_IN]);
			draw_slot(KILN_FUEL_POS, &e->slot[KILN_FUEL]);
			// The fire between them: how much of the current fuel is left.
			float f = e->burn_max ? (float)e->burn / e->burn_max : 0;
			C2D_DrawRectSolid(KILN_IN_POS.x + 4, ROW_UP + 28, 0.5f, 15, 14, C2D_Color32(50, 40, 40, 255));
			if (f > 0) C2D_DrawRectangle(KILN_IN_POS.x + 4, ROW_UP + 28 + 14 * (1 - f), 0.5f, 15, 14 * f,
			                             C2D_Color32(255, 220, 90, 255), C2D_Color32(255, 220, 90, 255),
			                             C2D_Color32(230, 90, 30, 255), C2D_Color32(230, 90, 30, 255));
			arrow(108, KILN_OUT_POS.y, (float)e->cook / COOK_TICKS);
			slot_box(KILN_OUT_POS, C2D_Color32(96, 86, 70, 255));
			hud_draw_stack(&e->slot[KILN_OUT], KILN_OUT_POS.x + 3, KILN_OUT_POS.y + 3, ICON);
			hud_text(88, ROW_UP + 4, 0.4f, dim, 0, "to smelt");
			hud_text(88, ROW_UP + 52, 0.4f, dim, 0, "fuel");
		}
	} else if (s_mode == UI_CRATE) {
		BlockEnt* e = be_at(s_bx, s_by, s_bz);
		if (e) for (int i = 0; i < CRATE_SLOTS; i++) draw_slot(crate_pos(i), &e->slot[i]);
	}

	// Your inventory and hotbar.
	for (int i = 9; i < INV_SLOTS; i++) draw_slot(inv_pos(i), &player.inv[i]);
	for (int i = 0; i < 9; i++) {
		Pos p = inv_pos(i);
		slot_box(p, i == player.hotbar_sel ? C2D_Color32(120, 108, 80, 255) : SLOT_FILL);
		hud_draw_stack(&player.inv[i], p.x + 3, p.y + 3, ICON);
	}

	// Right-hand column.
	hud_text(PANEL_X + 4, ROW_UP + 8, 0.42f, dim, 0, "Hand");
	slot_box(HAND_POS, C2D_Color32(90, 80, 110, 255));
	hud_draw_stack(&s_hand, HAND_POS.x + 3, HAND_POS.y + 3, ICON);
	char take[24];
	snprintf(take, sizeof(take), "Take: %s", s_modeName[s_take]);
	button(PANEL_X, BTN_TAKE_Y, take, C2D_Color32(72, 66, 96, 255));
	button(PANEL_X, BTN_DROP_Y, "Drop hand", C2D_Color32(96, 66, 66, 255));
	button(PANEL_X, BTN_CLOSE_Y, "Close", C2D_Color32(66, 80, 72, 255));
	if (!stack_empty(&s_hand)) hud_text(PANEL_X + BTN_W / 2, 176, 0.4f, dim, C2D_AlignCenter, "%s", items[s_hand.id].title);
	hud_text(6, 206, 0.4f, C2D_Color32(130, 126, 146, 255), 0, "Touch to pick up / put down.  SELECT closes.");
}
