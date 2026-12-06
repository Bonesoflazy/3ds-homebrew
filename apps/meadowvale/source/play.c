// Gameplay: walking, talking, shops, selling, gifts, farming, foraging, lava fishing, Pip's rock quest, your house,
// sleep and naps, reputation, the world clock, pausing and saving.
// Everything villagers say comes from romfs/dialogue.txt (see npc_say / say below).
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define WALK_SPEED      1.1f    // art pixels per frame
#define RUN_SPEED       2.0f
#define NPC_SPEED       0.55f
#define STEP_DIST       7.0f    // art pixels travelled per animation step
#define TALK_REACH      12.0f
#define TEXT_SPEED      1.0f    // characters per frame
#define BOX_TEXT_SCALE  0.55f
#define BOX_TEXT_WIDTH  360.0f
#define AUTOSAVE_FRAMES (60 * 60)   // every real minute
#define TOAST_FRAMES    180
#define SLEEP_FADE      100         // frames for the falling-asleep fade
#define NAP_FADE        80
#define DOOR_FADE       30          // frames for going in/out of the house
#define INDOOR_LIGHT    0.35f       // how dark it gets indoors at night, relative to outside
#define MAX_BOXES       12          // text boxes in one dialogue
#define MENU_ROWS       7           // menu options visible at once (the rest scroll)

// ------------------------------------------------------------------------------------------------
// State
// ------------------------------------------------------------------------------------------------
typedef struct {
	float x, y;         // top-left of the 16x16 sprite, in art pixels
	int   facing;
	int   sheet;
	float walk_dist;
	bool  moving;
} Actor;

typedef struct {
	Actor         a;
	const NpcDef* def;
	float         home_x, home_y;
	int           home_facing;   // which way a standing villager faces (their spot at a festival faces down)
	int           timer;
	float         vx, vy;
} Npc;

typedef enum { FADE_SLEEP, FADE_NAP, FADE_ENTER_HOME, FADE_EXIT_HOME } FadeKind;

static SaveData st;          // all persistent progress; saved as-is
static int      save_slot;
static Actor    player;
static Npc      npcs[MAX_NPCS];
static int      num_npcs;
static int      frame;
static int      autosave_timer;
static int      toast_timer;
static char     toast_msg[320];   // pre-wrapped to fit the bottom screen
static bool     paused;
static int      pause_sel;
static int      fade_timer, fade_total;
static FadeKind fade_kind;
static bool     fade_done;   // the map switch / sleep has happened (at the darkest point of the fade)
static float    nap_until;   // minutes
static bool     bag_view;    // bottom screen shows the bag instead of the map (Y)
static int      fish_tx, fish_ty;   // the lava tile you cast into
static bool     npcs_at_fest;       // villagers are standing at their festival spots
static int      swap_timer;         // frames until villagers next swap gifts at a festival

static const float dir_x[4] = { 0, -1, 1, 0 };
static const float dir_y[4] = { 1, 0, 0, -1 };

static bool outdoors(void) { return map_current() == MAP_WORLD; }

static bool npc_present(int i)
{
	u32 q = npcs[i].def->needs_quest;
	return !q || (st.quests & q);
}

// Villagers you can trade with (not chat-only visitors)
static int met_count(void)
{
	int n = 0;
	for (int i = 0; i < num_npcs; i++) n += !npcs[i].def->chat_only && st.met[i] != 0;
	return n;
}

static int villager_count(void)
{
	int n = 0;
	for (int i = 0; i < num_npcs; i++) n += !npcs[i].def->chat_only;
	return n;
}

static void wrap_text(const char* in, char* out, size_t cap, float scale, float width);
#define TOAST_SCALE 0.42f
#define TOAST_WIDTH 300.0f

static void toast(const char* fmt, ...)
{
	va_list ap;
	char raw[256];
	va_start(ap, fmt);
	vsnprintf(raw, sizeof(raw), fmt, ap);
	va_end(ap);
	wrap_text(raw, toast_msg, sizeof(toast_msg), TOAST_SCALE, TOAST_WIDTH);
	toast_timer = TOAST_FRAMES;
}

static void change_rep(int delta, const char* why)
{
	if (delta == 0) { toast("%s", why); return; }
	st.reputation += delta;
	if (st.reputation < REP_MIN) st.reputation = REP_MIN;
	if (st.reputation > REP_MAX) st.reputation = REP_MAX;
	toast("%s (Reputation %+d)", why, delta);
}

// Repeatable good deeds (gifts, daily sales) only raise reputation a little each day, and even less while villagers
// distrust you: climbing out of Distrusted or Wary takes days. Bad deeds are never capped.
static int daily_rep_cap(void)
{
	int tier = rep_tier(st.reputation);
	return tier == TIER_DISTRUSTED ? tuning.rep_cap_distrusted : tier == TIER_WARY ? tuning.rep_cap_wary : tuning.rep_daily_cap;
}

static void gain_rep(int delta, const char* why)
{
	int cap = daily_rep_cap();
	if (delta > 0 && cap > 0) {
		int room = cap - st.rep_gained_today;
		if (room <= 0) { toast("%s (Trust takes time: no more reputation today.)", why); return; }
		if (delta > room) delta = room;
		st.rep_gained_today += delta;
	}
	change_rep(delta, why);
}

static void feet_tile(const Actor* a, int* tx, int* ty)
{
	*tx = (int)floorf((a->x + 8) / TILE);
	*ty = (int)floorf((a->y + 13) / TILE);
}

static bool dead_of_night(void)   { return st.minutes >= NIGHT_START && st.minutes < NIGHT_END; }
static bool in_village(int tx)    { return outdoors() && tx >= VILLAGE_MIN_TX; }

static int count_bits(u32 v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

// ---- Festivals (festivals.txt and the schedule are in festival.c; running one is in "Festivals" below) ----
static const FestivalDef* fest_now(void) { return fest_is_today(&st) ? fest_def(&st) : NULL; }

// In the grounds (south of the festival gate). Standing on the gate itself counts too, so you can always walk out.
static bool player_in_fest(void)
{
	int tx, ty;
	feet_tile(&player, &tx, &ty);
	int row = map_fest_gate_row();
	return outdoors() && row >= 0 && ty >= row && ty < MAP_H && tx >= 0 && tx < MAP_W;
}

// Today's festival is open and its finale hasn't happened yet
static bool fest_running(void) { return fest_now() && fest_gate_open(&st) && !(st.fest_flags & FF_OVER); }

// You're at the festival, and its activity is this one
static bool fest_activity_here(int act)
{
	const FestivalDef* f = fest_now();
	return f && f->activity == act && fest_running() && player_in_fest();
}

static const FestProp* prop_at(int tx, int ty)
{
	const FestivalDef* f = fest_now();
	if (!f || !outdoors() || !fest_gate_open(&st)) return NULL;
	for (int i = 0; i < f->prop_count; i++)
		if (f->props[i].tx == tx && f->props[i].ty == ty) return &f->props[i];
	return NULL;
}

static bool has_rod(void) { return (st.upgrades & UPG_ROD) || fest_activity_here(ACT_FISHING); }   // Wren lends one for the derby

// You've done enough of the activity to tell the host you're ready for the finale
static bool fest_activity_done(void)
{
	const FestivalDef* f = fest_now();
	if (!f) return false;
	switch (f->activity) {
	case ACT_JUDGING: case ACT_CAMPAIGN: return st.fest_flags & FF_DONE;
	case ACT_FISHING: case ACT_HUNT:     return st.fest_score > 0;
	default:                             return true;
	}
}

static int hunt_total(void)
{
	int n = 0, x, y;
	while (n < FEST_MAX_HUNT && fest_hunt_spot(&st, n, &x, &y)) n++;
	return n;
}

// ------------------------------------------------------------------------------------------------
// Collision & movement
// ------------------------------------------------------------------------------------------------
// Collision box = the actor's feet, so heads can overlap things behind them.
#define FOOT_L  3.0f
#define FOOT_R 13.0f
#define FOOT_T 10.0f
#define FOOT_B 16.0f

static bool tile_blocks(int tx, int ty)
{
	if (map_is_gate(tx, ty)) return st.story < STORY_FARMING;
	if (map_is_fest_gate(tx, ty)) {   // locked from outside; if any of your feet are on or past it, you can always leave
		int feet_bottom = (int)floorf((player.y + FOOT_B - 0.01f) / TILE);
		return !fest_gate_open(&st) && !(outdoors() && feet_bottom >= ty);
	}
	if (map_is_gerald(tx, ty) && fest_gerald_away(&st)) return false;                  // he's at the festival
	if (prop_at(tx, ty)) return true;
	return map_solid(tx, ty);
}

static bool boxes_overlap(float ax, float ay, float bx, float by)
{
	return ax + FOOT_L < bx + FOOT_R && bx + FOOT_L < ax + FOOT_R &&
	       ay + FOOT_T < by + FOOT_B && by + FOOT_T < ay + FOOT_B;
}

static bool hits_map(float x, float y)
{
	int tx0 = (int)floorf((x + FOOT_L) / TILE), tx1 = (int)floorf((x + FOOT_R - 0.01f) / TILE);
	int ty0 = (int)floorf((y + FOOT_T) / TILE), ty1 = (int)floorf((y + FOOT_B - 0.01f) / TILE);
	for (int ty = ty0; ty <= ty1; ty++)
		for (int tx = tx0; tx <= tx1; tx++)
			if (tile_blocks(tx, ty)) return true;
	return false;
}

static bool blocked(const Actor* self, float x, float y)
{
	if (hits_map(x, y)) return true;
	if (!outdoors()) return false;   // villagers are only outside
	if (self != &player && boxes_overlap(x, y, player.x, player.y)) return true;
	for (int i = 0; i < num_npcs; i++)
		if (npc_present(i) && self != &npcs[i].a && boxes_overlap(x, y, npcs[i].a.x, npcs[i].a.y)) return true;
	return false;
}

// Move with per-axis collision. If walking straight into a corner, nudge sideways so you slide around it.
static void move_actor(Actor* a, float dx, float dy)
{
	float sx = a->x, sy = a->y;

	if (dx != 0) {
		if (!blocked(a, a->x + dx, a->y)) a->x += dx;
		else if (dy == 0) {
			for (int off = 1; off <= 6; off++) {
				if (!blocked(a, a->x + dx, a->y - off)) { if (!blocked(a, a->x, a->y - 1)) a->y -= fminf(fabsf(dx), 1); break; }
				if (!blocked(a, a->x + dx, a->y + off)) { if (!blocked(a, a->x, a->y + 1)) a->y += fminf(fabsf(dx), 1); break; }
			}
		}
	}
	if (dy != 0) {
		if (!blocked(a, a->x, a->y + dy)) a->y += dy;
		else if (dx == 0) {
			for (int off = 1; off <= 6; off++) {
				if (!blocked(a, a->x - off, a->y + dy)) { if (!blocked(a, a->x - 1, a->y)) a->x -= fminf(fabsf(dy), 1); break; }
				if (!blocked(a, a->x + off, a->y + dy)) { if (!blocked(a, a->x + 1, a->y)) a->x += fminf(fabsf(dy), 1); break; }
			}
		}
	}

	float moved = hypotf(a->x - sx, a->y - sy);
	a->moving = moved > 0.01f;
	a->walk_dist += moved;
}

static void face_toward(Actor* a, float dx, float dy)
{
	if (fabsf(dx) > fabsf(dy)) a->facing = dx < 0 ? DIR_LEFT : DIR_RIGHT;
	else                       a->facing = dy < 0 ? DIR_UP : DIR_DOWN;
}

static int anim_frame(const Actor* a)
{
	static const int seq[4] = { 1, 0, 2, 0 };
	return a->moving ? seq[(int)(a->walk_dist / STEP_DIST) % 4] : 0;
}

// Tired = slower; well rested = faster
static float speed_mult(void)
{
	float m = 1.0f - TIRED_SLOWDOWN * st.nights_awake;
	if (m < TIRED_MIN_SPEED) m = TIRED_MIN_SPEED;
	if (st.well_rested) m *= RESTED_SPEEDUP;
	return m;
}

// ------------------------------------------------------------------------------------------------
// Dialogue
// ------------------------------------------------------------------------------------------------
typedef enum { END_NONE, END_INTRO, END_ELDER_GIFT } DialogueEnd;

typedef struct {
	bool        active;
	const char* speaker;          // NULL for signs / narration
	const char* lines[MAX_BOXES];
	int         count, index;
	char        wrapped[512];     // current line, {vars} filled in, with '\n' inserted for word wrap
	int         length;
	float       shown;
	Npc*        npc;
	DialogueEnd on_end;
	bool        no_meet;          // this chat doesn't count as meeting them
	bool        quiet;            // cutscene line: don't save when it closes
} Dialogue;

static Dialogue dlg;

// Greedy word wrap done once per line, so the typewriter effect never makes words jump between lines.
static void wrap_text(const char* in, char* out, size_t cap, float scale, float width)
{
	char line[512] = "";
	size_t o = 0;
	out[0] = '\0';
	const char* p = in;
	while (*p) {
		if (*p == '\n') {
			if (o + 1 < cap) { out[o++] = '\n'; out[o] = '\0'; }
			line[0] = '\0'; p++;
			continue;
		}
		const char* end = p;
		while (*end && *end != ' ' && *end != '\n') end++;
		char word[128];
		size_t wl = (size_t)(end - p) < sizeof(word) - 1 ? (size_t)(end - p) : sizeof(word) - 1;
		memcpy(word, p, wl); word[wl] = '\0';

		char trial[512];
		snprintf(trial, sizeof(trial), "%s%s%s", line, line[0] ? " " : "", word);
		bool newline = line[0] && text_width(trial, scale) > width;
		const char* sep = newline ? "\n" : (line[0] ? " " : "");
		if (newline) snprintf(line, sizeof(line), "%s", word);
		else         snprintf(line, sizeof(line), "%s", trial);
		o += snprintf(out + o, o < cap ? cap - o : 0, "%s%s", sep, word);
		if (o >= cap) { out[cap - 1] = '\0'; return; }

		p = end;
		while (*p == ' ') p++;
	}
}

static void wrap_line(const char* in, char* out, size_t cap) { wrap_text(in, out, cap, BOX_TEXT_SCALE, BOX_TEXT_WIDTH); }

static void dialogue_show_line(void)
{
	char expanded[512];
	talk_expand(dlg.lines[dlg.index], expanded, sizeof(expanded));
	wrap_line(expanded, dlg.wrapped, sizeof(dlg.wrapped));
	dlg.length = strlen(dlg.wrapped);
	dlg.shown  = 0;
}

static void dialogue_open(const char* speaker, const char* const* lines, int count, Npc* npc, DialogueEnd on_end)
{
	memset(&dlg, 0, sizeof(dlg));
	dlg.active  = true;
	dlg.speaker = speaker;
	dlg.npc     = npc;
	dlg.on_end  = on_end;
	for (int i = 0; i < count && i < MAX_BOXES; i++) dlg.lines[dlg.count++] = lines[i];
	if (dlg.count == 0) { static const char* dots = "..."; dlg.lines[dlg.count++] = dots; }
	dialogue_show_line();
}

// One literal line (signs, game messages). Copied, so the caller's buffer can go away.
static void dialogue_say(Npc* npc, const char* line)
{
	static char said[320];
	snprintf(said, sizeof(said), "%s", line);
	const char* one[1] = { said };
	dialogue_open(npc ? npc->def->name : NULL, one, 1, npc, END_NONE);
}

// Plays a random entry of a dialogue.txt section. Always opens something (a "..." if the section is missing),
// so story steps that wait for a dialogue to finish can't get stuck.
static void say(const char* speaker, Npc* npc, const char* section, DialogueEnd end)
{
	const char* lines[MAX_BOXES];
	int s = talk_find(section), n = 0;
	if (s >= 0) n = talk_lines(s, talk_pick(s), lines, MAX_BOXES);
	dialogue_open(speaker, lines, n, npc, end);
}

static bool npc_has(const Npc* n, const char* what)
{
	char sec[96];
	snprintf(sec, sizeof(sec), "%s.%s", n->def->key, what);
	return talk_find(sec) >= 0;
}

// A villager talks: [<key>.<what>], falling back to [default.<what>].
static void npc_say(Npc* n, const char* what)
{
	talk_var("npc", "%s", n->def->name);
	talk_var("fav", "%s", crop_defs[n->def->favorite_crop].plural);
	talk_var("day", "%lu", (unsigned long)st.day);
	talk_var("credits", "%ld", (long)st.money);
	talk_var("rocks", "%d", map_rock_count());
	char sec[96];
	snprintf(sec, sizeof(sec), "%s.%s", n->def->key, what);
	if (talk_find(sec) < 0) snprintf(sec, sizeof(sec), "default.%s", what);
	say(n->def->name, n, sec, END_NONE);
}

static void dialogue_finished(void)
{
	Npc* n = dlg.npc;
	DialogueEnd end = dlg.on_end;
	bool count_meeting = !dlg.no_meet;
	bool quiet = dlg.quiet;
	dlg.active = false;

	if (n && count_meeting) {
		int i = n - npcs;
		if (!st.met[i]) {
			st.met[i] = 1;
			char why[64];
			snprintf(why, sizeof(why), "You met %s.", n->def->name);
			change_rep(REP_MEET, why);
		}
	}
	if (end == END_INTRO) {
		st.story = STORY_NEED_ELDER;
	} else if (end == END_ELDER_GIFT) {
		st.story = STORY_FARMING;
		st.seeds[0] += GIFT_SEEDS;
		st.money    += GIFT_MONEY;
		toast("Got the farm gate key, %d Starroot seeds and %d credits!", GIFT_SEEDS, GIFT_MONEY);
	}
	if (!quiet) play_save();
}

static void dialogue_update(u32 down)
{
	if (dlg.shown < dlg.length) {
		dlg.shown += TEXT_SPEED;
		if (down & (KEY_A | KEY_B)) dlg.shown = dlg.length;   // skip the typewriter
		return;
	}
	if (!(down & (KEY_A | KEY_B))) return;
	if (++dlg.index < dlg.count) { dialogue_show_line(); return; }
	dialogue_finished();
}

// ------------------------------------------------------------------------------------------------
// Warning prompts: "this might affect your reputation - do it anyway?"
// ------------------------------------------------------------------------------------------------
typedef enum { PR_NONE, PR_TRAMPLE, PR_NIGHT_VILLAGE } PromptKind;

static struct {
	bool       active;
	PromptKind kind;
	char       text[512];   // pre-wrapped
	int        sel;         // 0 = do it anyway, 1 = never mind
} prompt;
static int prompt_cooldown;   // after "Never mind", don't immediately ask again

static void prompt_open(PromptKind kind)
{
	const char* msg = "";
	if (kind == PR_TRAMPLE)
		msg = "These are Mira's starpetals. Walking through them will crush a few... she'd be upset. (Reputation will drop)";
	else if (kind == PR_NIGHT_VILLAGE)
		msg = "It's the dead of night. If villagers spot you creeping around the village, it'll unsettle them. (Reputation will drop)";
	if (kind == PR_TRAMPLE) st.tips |= TIP_TRAMPLE;   // you only get warned about the flowers once
	prompt.active = true;
	prompt.kind   = kind;
	prompt.sel    = 1;   // default to the safe choice
	wrap_line(msg, prompt.text, sizeof(prompt.text));
}

static void prompt_update(u32 down)
{
	if (down & (KEY_DUP | KEY_CPAD_UP | KEY_DDOWN | KEY_CPAD_DOWN)) prompt.sel ^= 1;
	if (down & KEY_B) { prompt.active = false; prompt_cooldown = 60; return; }
	if (!(down & KEY_A)) return;
	prompt.active = false;
	if (prompt.sel == 1) { prompt_cooldown = 60; return; }
	if (prompt.kind == PR_TRAMPLE)       st.day_flags |= DF_TRAMPLE_OK;
	if (prompt.kind == PR_NIGHT_VILLAGE) st.day_flags |= DF_NIGHT_OK;
}

// Narration that shouldn't interrupt a conversation: falls back to a toast if something else is on screen.
static void notice(const char* text)
{
	if (dlg.active || prompt.active || fade_timer > 0 || fishing_active()) toast("%s", text);
	else dialogue_say(NULL, text);
}

// ------------------------------------------------------------------------------------------------
// Menus: talking to villagers (chat / sell / gift / shop) and the nap menu. Long lists scroll.
// ------------------------------------------------------------------------------------------------
typedef enum { MENU_TALK, MENU_SELL, MENU_GIFT, MENU_NAP, MENU_ENTRY, MENU_VOTE } MenuMode;
typedef enum { OPT_CHAT, OPT_SELL, OPT_GIFT, OPT_SHOP, OPT_BYE, OPT_THING, OPT_SELL_ALL, OPT_BACK, OPT_NAP, OPT_NAP_EVENING,
              OPT_FEST_ENTER, OPT_FEST_VOTE, OPT_FEST_READY, OPT_VOTE } OptKind;
typedef struct { OptKind kind; int index; char label[64]; bool enabled; int icon; u32 qty; } MenuOpt;   // qty: how many to sell
#define MAX_OPTS 24

static struct {
	bool     active;
	MenuMode mode;
	Npc*     npc;
	char     title[40];
	MenuOpt  opts[MAX_OPTS];
	int      count, sel, scroll;
} menu;

static MenuOpt* add_opt(OptKind kind, int index, bool enabled, int icon, const char* fmt, ...)
{
	if (menu.count >= MAX_OPTS) return NULL;
	MenuOpt* o = &menu.opts[menu.count++];
	o->kind = kind; o->index = index; o->enabled = enabled; o->icon = icon; o->qty = 0;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(o->label, sizeof(o->label), fmt, ap);
	va_end(ap);
	return o;
}

static void menu_reset(MenuMode mode, Npc* n, const char* title)
{
	menu.mode = mode;
	menu.npc = n;
	menu.count = menu.sel = menu.scroll = 0;
	snprintf(menu.title, sizeof(menu.title), "%s", title);
}

static int shop_price(const ShopItem* it) { return (it->kind == SHOP_UPGRADE && it->id == UPG_ROD) ? tuning.rod_price : it->price; }

static int sell_price(const Npc* n, int t, u32 count)
{
	float mult = rep_price_mult(rep_tier(st.reputation));
	float fav  = (t < NUM_CROPS && t == n->def->favorite_crop) ? 1.5f : 1.0f;
	return (int)(thing_sell(t) * mult * fav * count + 0.5f);
}

static int sellable_count(void)
{
	int n = 0;
	for (int t = 0; t < thing_total(); t++) if (thing_sell(t) > 0) n += thing_have(&st, t);
	return n;
}

static int carried_count(void)
{
	int n = 0;
	for (int t = 0; t < thing_total(); t++) n += thing_have(&st, t);
	return n;
}

static void menu_build_talk(Npc* n)
{
	int tier = rep_tier(st.reputation);
	menu_reset(MENU_TALK, n, n->def->name);
	add_opt(OPT_CHAT, 0, true, -1, "Chat");

	const FestivalDef* f = fest_now();   // the festival host has the activity and the finale
	if (f && n == &npcs[f->host] && npcs_at_fest && fest_running() && player_in_fest()) {
		if (f->activity == ACT_JUDGING && !(st.fest_flags & FF_DONE))  add_opt(OPT_FEST_ENTER, 0, true, -1, "Enter a crop in the fair");
		if (f->activity == ACT_CAMPAIGN && !(st.fest_flags & FF_DONE)) add_opt(OPT_FEST_VOTE, 0, true, -1, "Cast your vote");
		if (fest_activity_done()) add_opt(OPT_FEST_READY, 0, true, -1, "I'm ready for the finale!");
	}

	if (sellable_count() > 0 && n->def->no_money) {
		add_opt(OPT_SELL, 0, false, -1, "Sell goods  (%s has no money)", n->def->name);
	} else if (sellable_count() > 0) {
		bool bonus = !(st.day_flags & DF_SALES) && st.sold_today + sellable_count() >= SALES_GOAL && tier > TIER_DISTRUSTED;
		add_opt(OPT_SELL, 0, true, -1, "Sell goods (%d)%s", sellable_count(), bonus ? "  [+Rep: daily goal]" : "");
	}
	if (carried_count() > 0) {
		bool given = st.gifted_today & (1u << (n - npcs));
		add_opt(OPT_GIFT, 0, true, -1, given ? "Give a gift  (already gave one today)" : "Give a gift");
	}
	if (st.story >= STORY_FARMING) {
		for (int i = 0; i < n->def->shop_count; i++) {
			const ShopItem* it = &n->def->shop[i];
			if (it->kind == SHOP_UPGRADE && (st.upgrades & it->id)) continue;   // already bought
			bool ok = tier >= it->min_tier;
			int price = shop_price(it);
			if (!ok)
				add_opt(OPT_SHOP, i, false, -1, "%s  %d cr  [needs %s]", it->label, price, rep_tier_name(it->min_tier));
			else if (it->kind == SHOP_SEEDS)
				add_opt(OPT_SHOP, i, true, T_SEED_FIRST + it->id, "%s  %d cr  (have %lu)", it->label, price, (unsigned long)st.seeds[it->id]);
			else
				add_opt(OPT_SHOP, i, true, -1, "%s  %d cr", it->label, price);
		}
	}
	add_opt(OPT_BYE, 0, true, -1, "Bye");
}

// Item rows in the Sell menu show how many will be sold; the selected row gets < > for Left/Right.
static void sell_labels(void)
{
	Npc* n = menu.npc;
	for (int i = 0; i < menu.count; i++) {
		MenuOpt* o = &menu.opts[i];
		if (o->kind != OPT_THING) continue;
		int t = o->index;
		unsigned long have = thing_have(&st, t), q = o->qty;
		const char* fav = t < NUM_CROPS && t == n->def->favorite_crop ? "  (favorite!)" : "";
		if (i == menu.sel)
			snprintf(o->label, sizeof(o->label), "%s  < %lu > of %lu  %d cr%s", thing_name(t), q, have, sell_price(n, t, q), fav);
		else
			snprintf(o->label, sizeof(o->label), "%s  %lu of %lu  %d cr%s", thing_name(t), q, have, sell_price(n, t, q), fav);
	}
}

static void menu_build_sell(Npc* n)
{
	char title[40];
	snprintf(title, sizeof(title), "Sell to %s", n->def->name);
	menu_reset(MENU_SELL, n, title);
	int all = 0;
	for (int t = 0; t < thing_total(); t++) if (thing_sell(t) > 0) all += sell_price(n, t, thing_have(&st, t));
	add_opt(OPT_SELL_ALL, 0, true, -1, "Sell everything  (%d cr)", all);
	for (int t = 0; t < thing_total(); t++) {
		u32 have = thing_have(&st, t);
		if (!have || thing_sell(t) <= 0) continue;
		MenuOpt* o = add_opt(OPT_THING, t, true, thing_icon(t), "%s", thing_name(t));
		if (o) o->qty = have;   // starts at the whole stack: A sells it all, Left/Right picks fewer
	}
	add_opt(OPT_BACK, 0, true, -1, "Back");
	sell_labels();
}

static void menu_build_gift(Npc* n)
{
	char title[40];
	snprintf(title, sizeof(title), "Give %s...", n->def->name);
	menu_reset(MENU_GIFT, n, title);
	for (int t = 0; t < thing_total(); t++) {
		u32 have = thing_have(&st, t);
		if (have) add_opt(OPT_THING, t, true, thing_icon(t), "%s  (have %lu)", thing_name(t), (unsigned long)have);
	}
	add_opt(OPT_BACK, 0, true, -1, "Back");
}

static void menu_build_nap(void)
{
	menu_reset(MENU_NAP, NULL, "Take a nap?");
	add_opt(OPT_NAP, 0, true, -1, "Nap for %d hour%s", tuning.nap_hours, tuning.nap_hours == 1 ? "" : "s");
	add_opt(OPT_NAP_EVENING, 0, true, -1, "Nap until evening (18:00)");
	add_opt(OPT_BACK, 0, true, -1, "Never mind");
}

// ------------------------------------------------------------------------------------------------
// Festivals: what villagers say about them, the host's activity, villager gift swaps, and the finale.
// Which festival happens when is festival.c; what each one is, is romfs/festivals.txt.
// Lines are in dialogue.txt: [<festival>.<what>.<villager>], falling back to [<festival>.<what>] and [festival.<what>].
// ------------------------------------------------------------------------------------------------
static void fest_vars(const FestivalDef* f)
{
	char t[16];
	talk_var("festival", "%s", f->name);
	format_clock(t, sizeof(t), f->opens);
	talk_var("opens", "%s", t);
	format_clock(t, sizeof(t), f->finale);
	talk_var("finale", "%s", t);
	talk_var("host", "%s", npc_defs[f->host].name);
	talk_var("score", "%ld", (long)st.fest_score);
	if (f->activity == ACT_HUNT && f->hunt_item >= 0) {
		talk_var("item", "%s", thing_plural(f->hunt_item));
		talk_var("total", "%d", hunt_total());
	}
	if (f->activity == ACT_JUDGING && st.fest_entry > 0) talk_var("entry", "%s", thing_name(st.fest_entry - 1));
}

// Finds [<festival>.<what>.<villager>], then [<festival>.<what>], then [festival.<what>]. False if none exist.
static bool fest_section(const FestivalDef* f, const char* what, const char* npc_key, char* sec, size_t cap)
{
	if (npc_key) {
		snprintf(sec, cap, "%s.%s.%s", f->key, what, npc_key);
		if (talk_find(sec) >= 0) return true;
	}
	snprintf(sec, cap, "%s.%s", f->key, what);
	if (talk_find(sec) >= 0) return true;
	snprintf(sec, cap, "festival.%s", what);
	return talk_find(sec) >= 0;
}

static bool fest_say(Npc* n, const FestivalDef* f, const char* what)
{
	char sec[96];
	if (!fest_section(f, what, n->def->key, sec, sizeof(sec))) return false;
	fest_vars(f);
	talk_var("npc", "%s", n->def->name);
	say(n->def->name, n, sec, END_NONE);
	return true;
}

// One-line narration (or a toast if something's on screen)
static void fest_notice(const FestivalDef* f, const char* what)
{
	char sec[96], text[320];
	const char* line;
	if (!fest_section(f, what, NULL, sec, sizeof(sec))) return;
	int s = talk_find(sec);
	if (talk_lines(s, talk_pick(s), &line, 1) < 1) return;
	fest_vars(f);
	talk_expand(line, text, sizeof(text));
	notice(text);
}

// The first time you talk to a villager on festival eve, festival day (before it starts) and the day after,
// they talk about it instead of opening the menu. True if they did.
static bool fest_news(Npc* n)
{
	int i = n - npcs;
	const FestivalDef* f = fest_def(&st);
	if (f && fest_is_tomorrow(&st) && !(st.fest_flags & FF_TOLD(i))) {
		st.fest_flags |= FF_TOLD(i);
		return fest_say(n, f, "announce");
	}
	if (f && fest_is_today(&st) && !npcs_at_fest && !(st.fest_flags & FF_OVER) && !(st.fest_flags & FF_TOLD_DAY(i))) {
		st.fest_flags |= FF_TOLD_DAY(i);
		return fest_say(n, f, "today");
	}
	const FestivalDef* last = fest_last(&st);
	if (last && !(st.fest_last_flags & FF_TOLD(i))) {
		st.fest_last_flags |= FF_TOLD(i);
		return fest_say(n, last, (st.fest_last_flags & FF_FINALE) ? "after" : "missed");
	}
	return false;
}

// Chat at the festival grounds
static bool fest_chat(Npc* n)
{
	const FestivalDef* f = fest_now();
	if (!f || !npcs_at_fest || !player_in_fest()) return false;
	return fest_say(n, f, (st.fest_flags & FF_OVER) ? "afterparty" : "chat");
}

static void menu_build_entry(Npc* n)
{
	menu_reset(MENU_ENTRY, n, "Enter which crop?");
	for (int t = 0; t < NUM_CROPS; t++) {
		u32 have = thing_have(&st, t);
		if (have) add_opt(OPT_THING, t, true, thing_icon(t), "%s  (have %lu)", thing_name(t), (unsigned long)have);
	}
	if (menu.count == 0) add_opt(OPT_BACK, 0, true, -1, "You don't have any crops with you");
	else                 add_opt(OPT_BACK, 0, true, -1, "Back");
}

static void menu_build_vote(Npc* n)
{
	menu_reset(MENU_VOTE, n, "Vote for the next elder");
	add_opt(OPT_VOTE, VOTE_GERALD, true, -1, "Gerald (a rock)");
	add_opt(OPT_VOTE, VOTE_TOBIN, true, -1, "Tobin (the current elder)");
	add_opt(OPT_BACK, 0, true, -1, "Not yet");
}

// Harvest Fair: the judges like pricier crops, with a bit of luck
static void enter_crop(Npc* n, int t)
{
	const FestivalDef* f = fest_now();
	if (!f || !thing_add(&st, t, -1)) return;
	st.fest_entry = t + 1;
	st.fest_score = thing_sell(t) + rand() % 11;
	st.fest_flags |= FF_DONE;
	if (!fest_say(n, f, "entered")) toast("You entered your %s in the %s!", thing_name(t), f->name);
}

static void cast_vote(Npc* n, int vote)
{
	const FestivalDef* f = fest_now();
	if (!f) return;
	st.fest_entry = vote;
	st.fest_flags |= FF_DONE;
	if (!fest_say(n, f, vote == VOTE_GERALD ? "voted_gerald" : "voted_tobin")) toast("You cast your vote.");
}

// Villagers give each other little presents (just for show; a toast now and then while you're at the festival)
static void gift_swap(const FestivalDef* f)
{
	int s = talk_find("festival.swap"), who[MAX_NPCS], n = 0;
	for (int i = 0; i < num_npcs; i++) if (f->spot_x[i] >= 0) who[n++] = i;
	if (s < 0 || n < 2 || toast_timer > 0) return;
	int a = rand() % n, b = rand() % (n - 1);
	if (b >= a) b++;
	talk_var("giver", "%s", npcs[who[a]].def->name);
	talk_var("receiver", "%s", npcs[who[b]].def->name);
	talk_var("item", "%s", thing_name(rand() % thing_total()));
	const char* line;
	char text[256];
	if (talk_lines(s, talk_pick(s), &line, 1) < 1) return;
	talk_expand(line, text, sizeof(text));
	toast("%s", text);
}

// ---- Cutscenes (cutscenes.txt) ----
#define CS_WALK_SPEED 0.9f   // art pixels per frame
typedef void (*CutsceneEnd)(void);
static struct {
	bool         active;
	const CsCmd* cmds;
	int          count, pc, wait;
	int          walk_wait;                  // walker the script is waiting on (-1 = none)
	float        fade, fade_to;              // black overlay, 0..1
	bool         cam_fixed;
	float        cam_x, cam_y, cam_tx, cam_ty;   // camera centre, in art pixels
	CutsceneEnd  on_end;
} cs;
static struct { bool on; float x, y; } walkers[MAX_NPCS + 1];   // [0] = you, [1 + i] = villager i
static struct { int kind, frames, total; } fx;                    // screen effect; can outlast the cutscene

static Actor* cs_actor(int who) { return who == WHO_PLAYER ? &player : (who >= 0 && who < num_npcs) ? &npcs[who].a : NULL; }
static Actor* walker_actor(int w) { return w == 0 ? &player : &npcs[w - 1].a; }

static void fx_start(int kind)
{
	fx.kind  = kind;
	fx.total = fx.frames = kind == FX_CONFETTI ? 420 : kind == FX_SPARKLE ? 300 : 0;
}

// ---- Backdrops (cutscenes.txt "backdrop"): a drawn scene that replaces the map on both screens ----
// The two screens make one tall picture: the bottom screen sits under the middle of the top one.
// So far there's one scene: the Moon's curve along the bottom of the top screen (its lower half fills the
// bottom screen), the Sun in a black sky, and Earth, which rises from behind the Moon ("earthrise"), stops,
// and later slides over the Sun ("eclipse"): the sky darkens, the stars come out and Earth's air glows red.
#define BD_BOTTOM_X 40.0f            // where the bottom screen sits in the picture
#define BD_MOON_X   40.0f            // the Moon picture's top-left (320x320 on screen)
#define BD_MOON_Y   152.0f
#define BD_SUN_X    176.0f           // the Sun's centre
#define BD_SUN_Y    50.0f
#define BD_EARTH_R  40.0f            // on-screen radii
#define BD_SUN_R    24.0f
#define BD_HOLD     0.6f             // "earthrise" stops here; "eclipse" carries on to 1
static struct { bool on; float p, target; int frames; } bd;
static const float bd_path[3][2] = { { 252, 222 }, { 228, 100 }, { BD_SUN_X, BD_SUN_Y } };   // hidden, held, over the Sun

static void backdrop_set(int kind)
{
	if (kind == BD_NONE) { bd.on = false; return; }
	if (!bd.on) { bd.p = 0; bd.frames = 0; }
	bd.on     = true;
	bd.target = kind == BD_ECLIPSE ? 1.0f : BD_HOLD;
}

static void backdrop_update(void)
{
	if (!bd.on) return;
	bd.frames++;
	float d = bd.target - bd.p;   // a steady glide that eases to a stop
	if (d > 0) bd.p = fminf(bd.target, bd.p + fminf(fmaxf(d * 0.02f, 0.0004f), 0.0016f));
}

static void backdrop_draw(bool bottom)
{
	float ox = bottom ? BD_BOTTOM_X : 0, oy = bottom ? TOP_H : 0, w = bottom ? BOT_W : TOP_W;
	int   leg = bd.p < BD_HOLD ? 0 : 1;
	float k   = leg == 0 ? bd.p / BD_HOLD : (bd.p - BD_HOLD) / (1 - BD_HOLD);
	float ex  = bd_path[leg][0] + (bd_path[leg + 1][0] - bd_path[leg][0]) * k;
	float ey  = bd_path[leg][1] + (bd_path[leg + 1][1] - bd_path[leg][1]) * k;
	float cover = (BD_EARTH_R + BD_SUN_R - hypotf(ex - BD_SUN_X, ey - BD_SUN_Y)) / (2 * BD_SUN_R);   // 0..1 of the Sun hidden
	cover = fminf(fmaxf(cover, 0), 1);
	float dark = cover * cover;

	// No air on the Moon, so the sky is black even with the Sun up. Stars come out as the Sun's glare goes.
	C2D_DrawRectSolid(0, 0, 0, w, TOP_H, C2D_Color32(6, 7, 18, 255));
	for (int i = 0; i < 140; i++) {
		u32 h = (u32)(i + 1) * 2654435761u;
		float x = (float)(h % 400) - ox, y = (float)((h >> 10) % 480) - oy;
		if (x < 0 || y < 0 || x >= w || y >= TOP_H) continue;
		float a = (0.3f + 0.7f * dark) * (0.75f + 0.25f * sinf(bd.frames * 0.05f + i));
		float s = (h >> 28) == 0 ? 2 : 1;
		C2D_DrawRectSolid(x, y, 0, s, s, C2D_Color32(230, 235, 255, (u8)(255 * a)));
	}
	if (!bottom) {
		float glare = 1 - cover;
		for (int r = 6; r >= 1; r--)
			C2D_DrawCircleSolid(BD_SUN_X, BD_SUN_Y, 0, BD_SUN_R + r * 9, C2D_Color32(255, 220, 150, (u8)(22 * glare)));
		C2D_DrawImageAt(cs_img[CSI_SUN], BD_SUN_X - BD_SUN_R, BD_SUN_Y - BD_SUN_R, 0, NULL, 2, 2);
		float ring = cover > 0.8f ? (cover - 0.8f) / 0.2f : 0;   // sunlight through Earth's air: a red ring
		if (ring > 0) {
			C2D_DrawCircleSolid(ex, ey, 0, BD_EARTH_R + 8, C2D_Color32(255, 110, 60, (u8)(70 * ring)));
			C2D_DrawCircleSolid(ex, ey, 0, BD_EARTH_R + 3, C2D_Color32(255, 150, 80, (u8)(210 * ring)));
		}
		C2D_ImageTint et;   // in front of the Sun we see Earth's night side
		C2D_PlainImageTint(&et, C2D_Color32(4, 6, 20, 255), 0.75f * dark);
		C2D_DrawImageAt(cs_img[CSI_EARTH], ex - BD_EARTH_R, ey - BD_EARTH_R, 0, &et, 2, 2);
	}
	C2D_ImageTint mt;   // the Moon is drawn last, so Earth starts out hidden behind it
	C2D_PlainImageTint(&mt, C2D_Color32(0, 0, 0, 255), 0.45f * dark);
	C2D_DrawImageAt(cs_img[CSI_MOON], BD_MOON_X - ox, BD_MOON_Y - oy, 0, &mt, 2, 2);
}

static void cutscene_start(const CsCmd* cmds, int count, CutsceneEnd on_end)
{
	memset(&cs, 0, sizeof(cs));
	memset(walkers, 0, sizeof(walkers));
	cs.active    = true;
	cs.cmds      = cmds;
	cs.count     = count;
	cs.on_end    = on_end;
	cs.walk_wait = -1;
	cs.cam_x     = player.x + 8;
	cs.cam_y     = player.y + 8;
	menu.active  = false;
	player.moving = false;
}

static void cutscene_end(void)
{
	for (int w = 0; w <= num_npcs; w++) {   // anyone still walking arrives
		if (!walkers[w].on) continue;
		Actor* a = walker_actor(w);
		a->x = walkers[w].x;
		a->y = walkers[w].y;
		walkers[w].on = false;
	}
	player.moving = false;
	for (int i = 0; i < num_npcs; i++) npcs[i].a.moving = false;
	backdrop_set(BD_NONE);
	cs.active = false;
	if (cs.on_end) cs.on_end();
}

static void cutscene_update(u32 down)
{
	// Walkers: straight lines, across then down (scripts pick open ground)
	for (int w = 0; w <= num_npcs; w++) {
		if (!walkers[w].on) continue;
		Actor* a = walker_actor(w);
		float dx = walkers[w].x - a->x, dy = walkers[w].y - a->y;
		if (fabsf(dx) > 0.01f) {
			float m = fminf(CS_WALK_SPEED, fabsf(dx));
			a->x += dx > 0 ? m : -m;
			a->facing = dx > 0 ? DIR_RIGHT : DIR_LEFT;
			a->walk_dist += m;
			a->moving = true;
		} else if (fabsf(dy) > 0.01f) {
			float m = fminf(CS_WALK_SPEED, fabsf(dy));
			a->y += dy > 0 ? m : -m;
			a->facing = dy > 0 ? DIR_DOWN : DIR_UP;
			a->walk_dist += m;
			a->moving = true;
		} else {
			a->x = walkers[w].x;
			a->y = walkers[w].y;
			a->moving = false;
			walkers[w].on = false;
		}
	}
	backdrop_update();
	if (cs.fade < cs.fade_to)      cs.fade = fminf(cs.fade_to, cs.fade + 1.0f / 30);
	else if (cs.fade > cs.fade_to) cs.fade = fmaxf(cs.fade_to, cs.fade - 1.0f / 30);
	float ctx = cs.cam_fixed ? cs.cam_tx : player.x + 8, cty = cs.cam_fixed ? cs.cam_ty : player.y + 8;
	if (cs.fade >= 0.999f) { cs.cam_x = ctx; cs.cam_y = cty; }   // cut while the screen is black
	else { cs.cam_x += (ctx - cs.cam_x) * 0.08f; cs.cam_y += (cty - cs.cam_y) * 0.08f; }

	if (dlg.active) { dialogue_update(down); return; }
	if (cs.wait > 0) { cs.wait--; return; }
	if (cs.walk_wait >= 0 && walkers[cs.walk_wait].on) return;
	cs.walk_wait = -1;
	if (cs.fade != cs.fade_to) return;

	while (cs.pc < cs.count) {
		const CsCmd* c = &cs.cmds[cs.pc++];
		Actor* a = cs_actor(c->who);
		int w = c->who == WHO_PLAYER ? 0 : c->who + 1;
		switch (c->op) {
		case CS_SAY:
			dialogue_open(c->speaker, &c->text, 1, NULL, END_NONE);
			dlg.quiet = true;
			return;
		case CS_WAIT:
			cs.wait = c->a;
			return;
		case CS_WALK:
			if (!a) break;
			walkers[w].on = true;
			walkers[w].x  = c->a * TILE;
			walkers[w].y  = c->b * TILE;
			if (!c->nowait) { cs.walk_wait = w; return; }
			break;
		case CS_PLACE:
			if (!a) break;
			walkers[w].on = false;
			a->x = c->a * TILE;
			a->y = c->b * TILE;
			a->moving = false;
			break;
		case CS_FACE:
			if (!a) break;
			if (c->other == -100) a->facing = c->a;
			else { Actor* b = cs_actor(c->other); if (b) face_toward(a, b->x - a->x, b->y - a->y); }
			break;
		case CS_EFFECT:
			fx_start(c->other);
			break;
		case CS_BACKDROP:
			backdrop_set(c->other);
			break;
		case CS_CAMERA:
			cs.cam_fixed = c->other != WHO_CAMERA_PLAYER;
			cs.cam_tx = c->a * TILE + 8;
			cs.cam_ty = c->b * TILE + 8;
			break;
		case CS_FADE:
			cs.fade_to = c->other ? 1 : 0;
			return;
		}
	}
	cutscene_end();
}

// ---- The finale ----
static int fin_place;   // your place in the results (0 = didn't take part)

static const char* ordinal(int n)
{
	static const char* const s[] = { "no", "1st", "2nd", "3rd", "4th", "5th", "6th" };
	return n >= 0 && n <= 6 ? s[n] : "last";
}

static void fest_finale_end(void)
{
	const FestivalDef* f = fest_def(&st);
	st.fest_flags |= FF_FINALE;
	st.fest_watched++;
	if (!f) { play_save(); return; }
	int money = fin_place >= 1 && fin_place <= 3 ? f->prize[fin_place - 1] : 0;
	st.money += money;
	bool trophy = fin_place == 1 && f->trophy >= 0;
	bool got = trophy && thing_add(&st, f->trophy, 1);
	char msg[192];
	if (money > 0 && got)  snprintf(msg, sizeof(msg), "%s place! You won %d credits and a %s.", ordinal(fin_place), money, thing_name(f->trophy));
	else if (money > 0)    snprintf(msg, sizeof(msg), "%s place! You won %d credits%s.", ordinal(fin_place), money, trophy ? " (your bag was too full for the prize)" : "");
	else                   snprintf(msg, sizeof(msg), "That was the %s. What a day!", f->name);
	change_rep(f->rep, msg);
	play_save();
}

// Works out the results, then plays [<festival>.finale.<result>] (or [<festival>.finale]) from cutscenes.txt.
// Results: win / place / lose / none (didn't take part); Election Day: gerald / tobin / none (your vote).
static void fest_finale_start(void)
{
	const FestivalDef* f = fest_now();
	if (!f || (st.fest_flags & FF_OVER) || cs.active) return;
	fest_vars(f);
	const char* result = "";
	fin_place = 0;
	if (f->activity == ACT_CAMPAIGN) {
		talk_var("gerald_votes", "%d", f->votes[0] + (st.fest_entry == VOTE_GERALD));
		talk_var("tobin_votes", "%d", f->votes[1] + (st.fest_entry == VOTE_TOBIN));
		result = st.fest_entry == VOTE_GERALD ? "gerald" : st.fest_entry == VOTE_TOBIN ? "tobin" : "none";
	} else if (f->activity != ACT_NONE) {
		int best = st.fest_score, best_who = -1, place = 1;   // best_who -1 = you (ties go to you)
		for (int r = 0; r < f->rival_count; r++) {
			int lo = f->rival_min, hi = f->rival_max > lo ? f->rival_max : lo;
			int s = lo + rand() % (hi - lo + 1);
			if (s > st.fest_score) place++;
			if (s > best) { best = s; best_who = f->rivals[r]; }
		}
		fin_place = st.fest_score > 0 ? place : 0;
		talk_var("winner", "%s", best_who < 0 ? "you" : npc_defs[best_who].name);
		talk_var("best", "%d", best);
		talk_var("place", "%s", ordinal(fin_place));
		talk_var("prize", "%d", fin_place >= 1 && fin_place <= 3 ? f->prize[fin_place - 1] : 0);
		result = fin_place == 1 ? "win" : fin_place >= 2 && fin_place <= 3 ? "place" : fin_place ? "lose" : "none";
	}
	char name[64];
	int count = 0;
	const CsCmd* cmds = NULL;
	if (result[0]) {
		snprintf(name, sizeof(name), "%s.finale.%s", f->key, result);
		cmds = cutscene_find(name, &count);
		if (!cmds && !strcmp(result, "none")) {   // no "didn't take part" version: use the losing one
			snprintf(name, sizeof(name), "%s.finale.lose", f->key);
			cmds = cutscene_find(name, &count);
		}
	}
	if (!cmds) {
		snprintf(name, sizeof(name), "%s.finale", f->key);
		cmds = cutscene_find(name, &count);
	}
	if (cmds) cutscene_start(cmds, count, fest_finale_end);
	else      fest_finale_end();
}

// The festival gate is locked: say when it opens
static void fest_gate_locked(void)
{
	const FestivalDef* f = fest_def(&st);
	char clock[16];
	if (f && fest_is_today(&st)) {
		format_clock(clock, sizeof(clock), f->opens);
		toast("The gate opens at %s for the %s.", clock, f->name);
	} else if (f && fest_is_tomorrow(&st)) {
		toast("The festival gate is locked. Tomorrow is the %s!", f->name);
	} else if (tuning.fest_every > 0 && st.story >= STORY_FARMING) {
		u32 next = (st.day / tuning.fest_every + 1) * tuning.fest_every;
		toast("The festival gate is locked. The next festival is on day %lu.", (unsigned long)next);
	} else {
		toast("The festival gate is locked.");
	}
}

// What a villager says when you Chat: a random entry from the section that fits the situation.
static void chat(Npc* n)
{
	int tier = rep_tier(st.reputation);
	bool rocks_active = (st.quests & Q_ROCKS_OFFERED) && !(st.quests & Q_ROCKS_DONE);
	if (fest_chat(n)) return;   // at the festival grounds, everyone talks about the festival
	if (st.nights_awake > 0 && npc_has(n, "tired"))                          npc_say(n, "tired");
	else if (n == &npcs[PIP_INDEX] && rocks_active && rand() % 2)             npc_say(n, "rocks_reminder");
	else if (tier <= TIER_WARY)                                               npc_say(n, "wary");
	else if (!is_daytime(st.minutes) && npc_has(n, "night") && rand() % 2)    npc_say(n, "night");
	else if (n == &npcs[ELDER_INDEX] && met_count() == villager_count() && rand() % 3 == 0) npc_say(n, "all_met");
	else if (tier >= TIER_FRIENDLY && npc_has(n, "friendly") && rand() % 2)   npc_say(n, "friendly");
	else                                                                      npc_say(n, "neutral");
}

// The first villager you talk to each day while Tired notices. They worry: reputation can drop, but never below 0.
static void notice_tiredness(Npc* n)
{
	if (st.nights_awake == 0 || (st.day_flags & DF_TIRED_SEEN)) return;
	st.day_flags |= DF_TIRED_SEEN;
	char why[96];
	if (st.reputation > 0) {
		int delta = REP_TIRED;
		if (st.reputation + delta < 0) delta = -st.reputation;
		snprintf(why, sizeof(why), "%s is worried you haven't been sleeping.", n->def->name);
		change_rep(delta, why);
	} else {
		toast("%s looks worried about you. Maybe get some sleep?", n->def->name);
	}
}

// Sell one kind of thing (t >= 0) or everything sellable (t = -1). amount: how many of that thing (0 = all you have).
static void sell_goods(Npc* n, int only, u32 amount)
{
	int total = 0, count = 0;
	bool favorite = false;
	for (int t = 0; t < thing_total(); t++) {
		if (only >= 0 && t != only) continue;
		u32 have = thing_have(&st, t);
		if (only >= 0 && amount > 0 && amount < have) have = amount;
		if (!have || thing_sell(t) <= 0) continue;
		total += sell_price(n, t, have);
		count += have;
		if (t < NUM_CROPS && t == n->def->favorite_crop) favorite = true;
		thing_add(&st, t, -(int)have);
	}
	if (count == 0) return;
	st.money      += total;
	st.sold_today += count;
	st.total_sold += count;

	talk_var("amount", "%d", total);
	if (favorite)       talk_var("item", "%s", crop_defs[n->def->favorite_crop].plural);
	else if (only >= 0) talk_var("item", "%s", thing_plural(only));
	else                talk_var("item", "everything");
	npc_say(n, favorite ? "sell_favorite" : "sell");

	if (st.sold_today >= SALES_GOAL && !(st.day_flags & DF_SALES)) {
		st.day_flags |= DF_SALES;
		gain_rep(REP_DAILY_SALES, "Word gets around that you're a hard worker.");
	}
	play_save();
}

static void give_gift(Npc* n, int t)
{
	u32 bit = 1u << (n - npcs);
	if (st.gifted_today & bit) { npc_say(n, "gift_already"); return; }
	if (!thing_add(&st, t, -1)) return;
	st.gifted_today |= bit;

	int r = gift_reaction(n->def->key, t);
	int delta = r == 2 ? tuning.gift_love : r == 1 ? tuning.gift_like : r == 0 ? tuning.gift_neutral : tuning.gift_hate;
	talk_var("item", "%s", thing_name(t));
	char special[64];
	snprintf(special, sizeof(special), "gift.%s", thing_key(t));
	if (npc_has(n, special)) npc_say(n, special);
	else npc_say(n, r == 2 ? "gift_love" : r == 1 ? "gift_like" : r == 0 ? "gift_neutral" : "gift_hate");

	char why[160];
	if (r == 2)      snprintf(why, sizeof(why), "%s loved your gift!", n->def->name);
	else if (r == 1) snprintf(why, sizeof(why), "%s liked your gift.", n->def->name);
	else if (r == 0) snprintf(why, sizeof(why), "%s accepted your gift.", n->def->name);
	// Festival gifts count for more: a bonus on top that the daily cap doesn't limit
	int bonus = (r >= 1 && npcs_at_fest && player_in_fest()) ? tuning.fest_gift_bonus : 0;
	if (bonus > 0) {
		st.reputation = st.reputation + bonus > REP_MAX ? REP_MAX : st.reputation + bonus;
		snprintf(why + strlen(why), sizeof(why) - strlen(why), " Festival gift: +%d extra!", bonus);
	}
	gain_rep(delta, why);
	play_save();
}

static void buy(const ShopItem* it)
{
	int price = shop_price(it);
	if (st.money < price) { toast("Not enough credits. (%d needed)", price); return; }
	st.money -= price;
	if (it->kind == SHOP_SEEDS) {
		st.seeds[it->id]++;
		toast("Bought a %s seed. (have %lu)", crop_defs[it->id].name, (unsigned long)st.seeds[it->id]);
	} else {
		st.upgrades |= it->id;
		if (it->id == UPG_BIG_CAN) toast("Got the big watering can! It waters 3 plants at once.");
		if (it->id == UPG_FIELD2)  toast("The south field is yours! Clear and plant it with A.");
		if (it->id == UPG_ROD)     toast("Got a heat-proof rod! Face the lava and press A to fish.");
		play_save();
	}
}

static void start_fade(FadeKind kind);

static void menu_update(u32 down)
{
	if (down & (KEY_DUP | KEY_CPAD_UP))     menu.sel = (menu.sel + menu.count - 1) % menu.count;
	if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) menu.sel = (menu.sel + 1) % menu.count;
	if (menu.sel < menu.scroll) menu.scroll = menu.sel;
	if (menu.sel >= menu.scroll + MENU_ROWS) menu.scroll = menu.sel - MENU_ROWS + 1;

	if (menu.mode == MENU_SELL) {   // Left/Right: how many of the selected item to sell (hold to repeat, wraps around)
		MenuOpt* o = &menu.opts[menu.sel];
		u32 rep = hidKeysDownRepeat();
		u32 have = o->kind == OPT_THING ? thing_have(&st, o->index) : 0;
		if (have > 0) {
			if (rep & (KEY_DLEFT | KEY_CPAD_LEFT))   o->qty = o->qty > 1 ? o->qty - 1 : have;
			if (rep & (KEY_DRIGHT | KEY_CPAD_RIGHT)) o->qty = o->qty < have ? o->qty + 1 : 1;
		}
		sell_labels();   // also moves the < > to the newly selected row
	}

	Npc* n = menu.npc;
	if (down & KEY_B) {
		if ((menu.mode == MENU_SELL || menu.mode == MENU_GIFT || menu.mode == MENU_ENTRY || menu.mode == MENU_VOTE) && n) menu_build_talk(n);
		else menu.active = false;
		return;
	}
	if (!(down & KEY_A)) return;

	MenuOpt* o = &menu.opts[menu.sel];
	switch (o->kind) {
	case OPT_CHAT:
		menu.active = false;
		chat(n);
		break;
	case OPT_SELL:
		if (n->def->no_money) { menu.active = false; npc_say(n, "no_money"); break; }
		if (rep_tier(st.reputation) == TIER_DISTRUSTED) { menu.active = false; npc_say(n, "no_sale"); }
		else menu_build_sell(n);
		break;
	case OPT_GIFT:
		if (st.gifted_today & (1u << (n - npcs))) { menu.active = false; npc_say(n, "gift_already"); }
		else menu_build_gift(n);
		break;
	case OPT_SHOP: {
		const ShopItem* it = &n->def->shop[o->index];
		int sel = menu.sel;
		if (!o->enabled) toast("%s won't sell you that until you're %s.", n->def->name, rep_tier_name(it->min_tier));
		else             buy(it);
		menu_build_talk(n);   // refresh prices / counts, stay in the menu
		menu.sel = sel < menu.count ? sel : menu.count - 1;
		if (menu.sel >= MENU_ROWS) menu.scroll = menu.sel - MENU_ROWS + 1;
		break;
	}
	case OPT_SELL_ALL:
		menu.active = false;
		sell_goods(n, -1, 0);
		break;
	case OPT_THING:
		menu.active = false;
		if (menu.mode == MENU_SELL)       sell_goods(n, o->index, o->qty);
		else if (menu.mode == MENU_ENTRY) enter_crop(n, o->index);
		else                              give_gift(n, o->index);
		break;
	case OPT_FEST_ENTER:
		menu_build_entry(n);
		break;
	case OPT_FEST_VOTE:
		menu_build_vote(n);
		break;
	case OPT_VOTE:
		menu.active = false;
		cast_vote(n, o->index);
		break;
	case OPT_FEST_READY:
		menu.active = false;
		fest_finale_start();
		break;
	case OPT_BACK:
		if (menu.mode == MENU_NAP || !n) menu.active = false;
		else menu_build_talk(n);
		break;
	case OPT_NAP:
	case OPT_NAP_EVENING:
		menu.active = false;
		nap_until = o->kind == OPT_NAP_EVENING ? SUNSET : fminf(st.minutes + tuning.nap_hours * 60, SUNSET);
		start_fade(FADE_NAP);
		break;
	case OPT_BYE:
		menu.active = false;
		break;
	}
}

// ------------------------------------------------------------------------------------------------
// Days, sleep, naps, and going in and out of the house
// ------------------------------------------------------------------------------------------------
static void new_day(void)
{
	st.day++;
	farm_new_day(&st);
	home_add_mess(&st, MESS_PER_DAY);
	forage_spawn(&st);
	st.sold_today   = 0;
	st.day_flags    = 0;
	st.well_rested  = 0;
	st.gifted_today = 0;
	st.rep_gained_today = 0;
}

static void start_fade(FadeKind kind)
{
	fade_kind  = kind;
	fade_total = fade_timer = kind == FADE_SLEEP ? SLEEP_FADE : kind == FADE_NAP ? NAP_FADE : DOOR_FADE;
	fade_done  = false;
	player.moving = false;
}

// Runs at the darkest point of the fade
static void fade_action(void)
{
	if (fade_kind == FADE_ENTER_HOME) {
		map_set(MAP_HOME);
		st.map_id = MAP_HOME;
		player.x = HOME_ENTRY_TX * TILE;
		player.y = HOME_ENTRY_TY * TILE;
		player.facing = DIR_UP;
	} else if (fade_kind == FADE_EXIT_HOME) {
		map_set(MAP_WORLD);
		st.map_id = MAP_WORLD;
		player.x = WORLD_DOOR_TX * TILE;
		player.y = WORLD_DOOR_TY * TILE;
		player.facing = DIR_DOWN;
	} else if (fade_kind == FADE_NAP) {
		if (nap_until > st.minutes) st.minutes = nap_until;
		char clock[16];
		format_clock(clock, sizeof(clock), st.minutes);
		toast("You wake up from your nap. It's %s.", clock);
	} else {   // FADE_SLEEP
		bool tidy = home_mess_count(&st) == 0;   // check before tomorrow's mess appears
		if (st.minutes >= SUNSET) new_day();     // midnight passes while you sleep
		st.minutes      = SUNRISE;
		st.nights_awake = 0;
		st.well_rested  = tidy;
		if (tidy) toast("Well rested! You'll move faster today.");
		else      toast("Good morning! (Tidy up before bed to wake up well rested.)");
	}
	play_save();
}

static void use_bed(void)
{
	if (!is_daytime(st.minutes)) { start_fade(FADE_SLEEP); return; }
	if (st.minutes >= SUNSET - 60) { toast("It's almost evening. Bedtime is at 18:00."); return; }
	menu_build_nap();   // daytime: offer a nap instead (naps don't cure Tired)
	menu.active = true;
}

// ------------------------------------------------------------------------------------------------
// Forage, rocks and fishing
// ------------------------------------------------------------------------------------------------
static void pick_up_forage(void)
{
	if (st.story < STORY_FARMING) return;
	int ftx, fty;
	feet_tile(&player, &ftx, &fty);
	int f = forage_at(&st, ftx, fty);
	if (f < 0) return;
	int it = item_by_hash(st.forage[f].hash);
	if (it < 0) { st.forage[f].active = 0; return; }   // item was removed from items.txt
	int t = NUM_CROPS + it;
	if (!thing_add(&st, t, 1)) { if (toast_timer <= 0) toast("Your bag is full!"); return; }
	st.forage[f].active = 0;
	toast("Picked up: %s  (have %lu)", items[it].name, (unsigned long)thing_have(&st, t));
}

// Hunt festivals: walk over a pickup in the grounds to collect it (it goes in your bag)
static void pick_up_hunt(void)
{
	const FestivalDef* f = fest_now();
	if (!f || f->activity != ACT_HUNT || !fest_running() || !player_in_fest()) return;
	int ftx, fty, x, y;
	feet_tile(&player, &ftx, &fty);
	for (int i = 0; i < FEST_MAX_HUNT && fest_hunt_spot(&st, i, &x, &y); i++) {
		if (x != ftx || y != fty || (st.fest_found & (1u << i))) continue;
		if (!thing_add(&st, f->hunt_item, 1)) { if (toast_timer <= 0) toast("Your bag is full!"); return; }
		st.fest_found |= 1u << i;
		st.fest_score++;
		toast("Found a %s! (%ld of %d)", thing_name(f->hunt_item), (long)st.fest_score, hunt_total());
	}
}

static bool rocks_quest_active(void) { return (st.quests & Q_ROCKS_OFFERED) && !(st.quests & Q_ROCKS_DONE); }

static int rocks_greeted_count(void)
{
	int total = map_rock_count();
	u32 mask = total >= 32 ? 0xFFFFFFFFu : (1u << total) - 1;
	return count_bits(st.rocks_greeted & mask);
}

// Rocks only respond during Pip's quest. Gerald responds any time after you've met him.
static bool rock_targetable(int tx, int ty)
{
	if (map_is_gerald(tx, ty) && fest_gerald_away(&st)) return false;   // his spot is empty: he's at the festival
	if (map_is_gerald(tx, ty) && (st.quests & Q_GERALD_MET)) return true;
	if (map_is_aaron(tx, ty)) return true;   // always: he has nothing to hide (or say)
	return rocks_quest_active() && map_rock(tx, ty) >= 0;
}

static void greet_rock(int tx, int ty)
{
	int idx = map_rock(tx, ty), total = map_rock_count();
	bool fresh = rocks_quest_active() && idx >= 0 && idx < 32 && !(st.rocks_greeted & (1u << idx));
	if (fresh) st.rocks_greeted |= 1u << idx;

	char extra[64] = "";
	if (map_is_gerald(tx, ty)) {
		if (!(st.quests & Q_GERALD_MET)) {
			st.quests |= Q_GERALD_MET;
			int pebble = thing_find("geralds_pebble");
			if (pebble >= 0 && thing_add(&st, pebble, 1)) snprintf(extra, sizeof(extra), "Got %s!  ", thing_name(pebble));
			say(NULL, NULL, "gerald.first", END_NONE);
		} else {
			say("Gerald", NULL, "gerald.chatter", END_NONE);
		}
	} else if (map_is_aaron(tx, ty)) {
		say(NULL, NULL, "aaron.rock", END_NONE);   // counts toward Pip's quest too
		if (!fresh) return;
	} else if (fresh) {
		say(NULL, NULL, "rock.hello", END_NONE);
	} else {
		toast("You already said hi to this rock. (%d/%d)", rocks_greeted_count(), total);
		return;
	}

	if (fresh) {
		int done = rocks_greeted_count();
		if (done >= total) toast("%sThat's all %d rocks! Go tell Pip.", extra, total);
		else               toast("%sRocks greeted: %d/%d", extra, done, total);
	} else if (extra[0]) {
		toast("%s", extra);
	}
}

static void fishing_tick(u32 down)
{
	int caught = -1;
	char msg[96];
	FishResult r = fishing_update(down, &caught, msg, sizeof(msg));
	if (r == FISH_RUNNING) return;
	if (r != FISH_CAUGHT) { toast("%s", msg); return; }

	int t = NUM_CROPS + caught;
	if (!thing_add(&st, t, 1)) { toast("Your bag is full! You let the %s go.", items[caught].name); return; }
	st.fish_caught++;
	if (fest_activity_here(ACT_FISHING)) {   // the derby counts every fish caught at the festival
		st.fest_score++;
		toast("%s  Derby catch #%ld!", msg, (long)st.fest_score);
	} else {
		toast("%s  (have %lu)", msg, (unsigned long)thing_have(&st, t));
	}
	if (!(st.quests & Q_FIRST_FISH)) {
		st.quests |= Q_FIRST_FISH;
		say(NULL, NULL, "fish.first_catch", END_NONE);
	} else {
		play_save();
	}
}

// ------------------------------------------------------------------------------------------------
// Interaction: what is directly in front of the player?
// ------------------------------------------------------------------------------------------------
typedef enum { TGT_NONE, TGT_NPC, TGT_SIGN, TGT_FARM, TGT_DOOR, TGT_GATE, TGT_BED, TGT_MESS, TGT_NOTE, TGT_ROCK, TGT_LAVA,
               TGT_PROP, TGT_FEST_GATE } TargetKind;
typedef struct { TargetKind kind; Npc* npc; int tx, ty; const FestProp* prop; } Target;

static Target target;

static Target find_target(void)
{
	Target t = { TGT_NONE, NULL, 0, 0, NULL };
	float cx = player.x + 8, cy = player.y + 13;            // centre of the feet
	float fx = cx + dir_x[player.facing] * TALK_REACH;
	float fy = cy + dir_y[player.facing] * TALK_REACH;
	t.tx = (int)floorf(fx / TILE);
	t.ty = (int)floorf(fy / TILE);

	if (!outdoors()) {
		if (t.tx >= 0 && t.ty >= 0 && t.tx < HOME_W && t.ty < HOME_H && st.home_mess[t.ty][t.tx]) t.kind = TGT_MESS;
		else if (map_tile(t.tx, t.ty) == T_BED)  t.kind = TGT_BED;
		else if (map_tile(t.tx, t.ty) == T_NOTE) t.kind = TGT_NOTE;
		return t;
	}

	for (int i = 0; i < num_npcs; i++) {
		if (!npc_present(i)) continue;
		float nx = npcs[i].a.x + 8, ny = npcs[i].a.y + 13;
		if (fabsf(fx - nx) < 10 && fabsf(fy - ny) < 10) { t.kind = TGT_NPC; t.npc = &npcs[i]; return t; }
	}
	if ((t.prop = prop_at(t.tx, t.ty))) { t.kind = TGT_PROP; return t; }
	int tile = map_tile(t.tx, t.ty);
	if (tile == T_SIGN && map_sign_text(t.tx, t.ty))              t.kind = TGT_SIGN;
	else if (map_is_fest_gate(t.tx, t.ty) && tile_blocks(t.tx, t.ty)) t.kind = TGT_FEST_GATE;
	else if (map_is_home_door(t.tx, t.ty))                        t.kind = TGT_DOOR;
	else if (map_is_gate(t.tx, t.ty) && st.story < STORY_FARMING) t.kind = TGT_GATE;
	else if (rock_targetable(t.tx, t.ty))                         t.kind = TGT_ROCK;
	else if (tile == T_LAVA0 && st.story >= STORY_FARMING)                                   t.kind = TGT_LAVA;
	else if (map_is_farmland(t.tx, t.ty) && st.story >= STORY_FARMING) {
		// Only target farm tiles you're not standing on
		int ptx = (int)floorf(cx / TILE), pty = (int)floorf(cy / TILE);
		if (ptx != t.tx || pty != t.ty) t.kind = TGT_FARM;
	}
	return t;
}

static void talk_to(Npc* n)
{
	n->a.facing = (player.facing == DIR_UP) ? DIR_DOWN : (player.facing == DIR_DOWN) ? DIR_UP :
	              (player.facing == DIR_LEFT) ? DIR_RIGHT : DIR_LEFT;
	n->a.moving = false;
	n->vx = n->vy = 0;
	int tier = rep_tier(st.reputation);

	if (n->def->chat_only) {
		int i = n - npcs;
		npc_say(n, st.met[i] ? "chatter" : "first");
		st.met[i] = 1;
		dlg.no_meet = true;   // no reputation for meeting him
		return;
	}
	if (n == &npcs[ELDER_INDEX] && st.story == STORY_NEED_ELDER) {
		say(n->def->name, n, "story.elder_gift", END_ELDER_GIFT);
	} else if (st.story < STORY_FARMING) {
		npc_say(n, "before_elder");   // "go see Tobin first"
		dlg.no_meet = true;
	} else if (!st.met[n - npcs]) {
		npc_say(n, "first");
	} else if (n == &npcs[PIP_INDEX] && rocks_quest_active() && rocks_greeted_count() >= map_rock_count()) {
		st.quests |= Q_ROCKS_DONE;
		st.money  += tuning.rocks_quest_money;
		npc_say(n, "rocks_done");
		char why[96];
		snprintf(why, sizeof(why), "Pip gave you %d credits and tells everyone you're the best.", tuning.rocks_quest_money);
		change_rep(tuning.rocks_quest_rep, why);
	} else if (n == &npcs[PIP_INDEX] && !(st.quests & Q_ROCKS_OFFERED) && tier >= TIER_FRIENDLY && st.story >= STORY_FARMING) {
		st.quests |= Q_ROCKS_OFFERED;
		npc_say(n, "rocks_offer");
	} else if (n == &npcs[WREN_INDEX] && st.fish_caught > 0 && !(st.quests & Q_WREN_FISH)) {
		st.quests |= Q_WREN_FISH;
		npc_say(n, "first_fish");
		change_rep(tuning.wren_fish_rep, "Wren is (secretly) very impressed.");
	} else if (fest_news(n)) {
		// told you about tomorrow's / today's / yesterday's festival
	} else {
		notice_tiredness(n);
		menu_build_talk(n);
		if (menu.count <= 2) chat(n);   // nothing but Chat / Bye
		else                 menu.active = true;
	}
}

static void interact(Target t)
{
	switch (t.kind) {
	case TGT_NPC:
		talk_to(t.npc);
		break;
	case TGT_SIGN:
		dialogue_say(NULL, map_sign_text(t.tx, t.ty));
		break;
	case TGT_DOOR:
		start_fade(FADE_ENTER_HOME);
		break;
	case TGT_GATE:
		toast("The gate is locked. The elder, Tobin, might know who owns this farm.");
		break;
	case TGT_NOTE:
		say("Note", NULL, "home.note", END_NONE);
		break;
	case TGT_BED:
		use_bed();
		break;
	case TGT_ROCK:
		greet_rock(t.tx, t.ty);
		break;
	case TGT_PROP: {
		const FestivalDef* f = fest_now();
		char sec[96];
		if (f && fest_section(f, "prop", t.prop->name, sec, sizeof(sec))) { fest_vars(f); say(NULL, NULL, sec, END_NONE); }
		break;
	}
	case TGT_FEST_GATE:
		fest_gate_locked();
		break;
	case TGT_LAVA:
		if (!has_rod()) { toast("The lava bubbles. You'd need a heat-proof rod to fish here... Wren might have one."); break; }
		if (!(st.upgrades & UPG_ROD) && !(st.fest_flags & FF_LOANER)) {
			st.fest_flags |= FF_LOANER;
			toast("Wren lends you a heat-proof rod for the derby. Face the lava and press A!");
		}
		fish_tx = t.tx;
		fish_ty = t.ty;
		fishing_start();
		break;
	case TGT_MESS: {
		bool dust = st.home_mess[t.ty][t.tx] == 1;
		st.home_mess[t.ty][t.tx] = 0;
		int left = home_mess_count(&st);
		if (left == 0) toast("The house is spotless! You'll sleep well tonight.");
		else           toast("%s (%d mess%s left)", dust ? "You sweep up the dust." : "You tidy up the clutter.", left, left == 1 ? "" : "es");
		break;
	}
	case TGT_FARM: {
		char msg[128];
		farm_use(&st, t.tx, t.ty, player.facing, msg, sizeof(msg));
		if (msg[0]) toast("%s", msg);
		break;
	}
	default:
		break;
	}
}

// ------------------------------------------------------------------------------------------------
// Start / save
// ------------------------------------------------------------------------------------------------
void play_start(int slot, const SaveData* s)
{
	st          = *s;
	save_slot   = slot;
	frame       = 0;
	autosave_timer = AUTOSAVE_FRAMES;
	toast_timer = 0;
	fade_timer  = 0;
	paused      = false;
	bag_view    = false;
	prompt_cooldown = 0;
	memset(&dlg, 0, sizeof(dlg));
	memset(&menu, 0, sizeof(menu));
	memset(&prompt, 0, sizeof(prompt));
	memset(&cs, 0, sizeof(cs));
	memset(&fx, 0, sizeof(fx));
	memset(&bd, 0, sizeof(bd));
	fishing_cancel();
	map_set(st.map_id);
	npcs_at_fest = false;
	swap_timer   = 60 * 20;

	player = (Actor){ st.px, st.py, (int)st.facing, PLAYER_SHEET, 0, false };
	if (hits_map(player.x, player.y)) {   // e.g. the map was edited since this save was made
		map_set(MAP_WORLD);
		st.map_id = MAP_WORLD;
		player.x = PLAYER_START_TX * TILE;
		player.y = PLAYER_START_TY * TILE;
	}

	num_npcs = npc_count < MAX_NPCS ? npc_count : MAX_NPCS;
	for (int i = 0; i < num_npcs; i++) {
		const NpcDef* d = &npc_defs[i];
		npcs[i] = (Npc){ .a = { d->tx * TILE, d->ty * TILE, d->facing, d->sheet, 0, false },
		                 .def = d, .home_x = d->tx * TILE, .home_y = d->ty * TILE, .home_facing = d->facing, .timer = 60 + i * 37 };
	}

	if (st.forage_day != st.day) forage_spawn(&st);   // new world, or a save from before foraging existed
	if (st.story == STORY_ARRIVED) say(NULL, NULL, "story.intro", END_INTRO);
}

static void save_position(void)
{
	st.px     = player.x;
	st.py     = player.y;
	st.facing = player.facing;
	st.map_id = map_current();
	autosave_timer = AUTOSAVE_FRAMES;
}

void play_save(void)
{
	save_position();
	if (save_write_async(save_slot, &st) && toast_timer <= 0) toast("World saved");
}

void play_save_now(void)
{
	save_position();
	if (!save_write(save_slot, &st)) toast("Couldn't save the world! Is the SD card OK?");
}

// ------------------------------------------------------------------------------------------------
// Update
// ------------------------------------------------------------------------------------------------
// Moving onto some tiles needs a "this will affect your reputation" OK first.
static PromptKind needs_permission(int from_tx, int to_tx, int to_ty)
{
	if (!outdoors() || st.story < STORY_NEED_ELDER) return PR_NONE;
	if (map_is_garden(to_tx, to_ty) && !(st.tips & TIP_TRAMPLE) && !(st.day_flags & (DF_TRAMPLED | DF_TRAMPLE_OK))) return PR_TRAMPLE;
	if (in_village(to_tx) && !in_village(from_tx) && dead_of_night() && !(st.day_flags & (DF_NIGHT | DF_NIGHT_OK)))
		return PR_NIGHT_VILLAGE;
	return PR_NONE;
}

static void update_player(u32 held)
{
	float ix = 0, iy = 0;

	circlePosition cp;
	hidCircleRead(&cp);
	float mag = hypotf(cp.dx, cp.dy);
	const float dead = 20, full = 140;
	if (mag > dead) {
		float m = fminf((mag - dead) / (full - dead), 1.0f);
		ix =  cp.dx / mag * m;
		iy = -cp.dy / mag * m;    // circle pad y is up-positive; screen y is down
	}
	if (held & (KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN)) {
		ix = (held & KEY_DRIGHT ? 1 : 0) - (held & KEY_DLEFT ? 1 : 0);
		iy = (held & KEY_DDOWN ? 1 : 0) - (held & KEY_DUP ? 1 : 0);
		float l = hypotf(ix, iy);
		if (l > 0) { ix /= l; iy /= l; }
	}

	if (ix == 0 && iy == 0) { player.moving = false; return; }

	// Facing with a little hysteresis so diagonals don't flicker between directions
	if (fabsf(ix) > fabsf(iy) * 1.2f)      player.facing = ix < 0 ? DIR_LEFT : DIR_RIGHT;
	else if (fabsf(iy) > fabsf(ix) * 1.2f) player.facing = iy < 0 ? DIR_UP : DIR_DOWN;
	else {
		bool ok = (player.facing == DIR_LEFT && ix < 0) || (player.facing == DIR_RIGHT && ix > 0) ||
		          (player.facing == DIR_UP && iy < 0)   || (player.facing == DIR_DOWN && iy > 0);
		if (!ok) face_toward(&player, ix, iy);
	}

	float speed = ((held & KEY_B) ? RUN_SPEED : WALK_SPEED) * speed_mult();
	float ox = player.x, oy = player.y;
	int otx, oty, ntx, nty;
	feet_tile(&player, &otx, &oty);
	move_actor(&player, ix * speed, iy * speed);
	feet_tile(&player, &ntx, &nty);

	if (ntx != otx || nty != oty) {
		PromptKind k = needs_permission(otx, ntx, nty);
		if (k != PR_NONE) {
			player.x = ox; player.y = oy; player.moving = false;   // hold back until they decide
			if (prompt_cooldown == 0) prompt_open(k);
			return;
		}
		if (!outdoors() && map_tile(ntx, nty) == T_EXIT) start_fade(FADE_EXIT_HOME);
	}
	if (outdoors()) { pick_up_forage(); pick_up_hunt(); }
}

static void update_npc(Npc* n)
{
	if ((dlg.active && dlg.npc == n) || (menu.active && menu.npc == n)) return;   // hold still while talking

	if (--n->timer <= 0) {
		if (!n->def->wanders) {
			// Stationary villagers just glance around now and then
			n->timer = 120 + rand() % 180;
			if (rand() % 3 == 0) n->a.facing = rand() % 4;
			else                 n->a.facing = n->home_facing;
		} else if (rand() % 2 == 0) {
			n->vx = n->vy = 0;                      // pause
			n->timer = 50 + rand() % 70;
		} else {
			int d = rand() % 4;
			float hx = n->home_x - n->a.x, hy = n->home_y - n->a.y;
			if (hypotf(hx, hy) > 3 * TILE) {        // strayed too far: head home
				d = fabsf(hx) > fabsf(hy) ? (hx < 0 ? DIR_LEFT : DIR_RIGHT) : (hy < 0 ? DIR_UP : DIR_DOWN);
			}
			n->vx = dir_x[d] * NPC_SPEED;
			n->vy = dir_y[d] * NPC_SPEED;
			n->a.facing = d;
			n->timer = 30 + rand() % 50;
		}
	}

	if (n->vx != 0 || n->vy != 0) {
		move_actor(&n->a, n->vx, n->vy);
		if (!n->a.moving) n->timer = 0;             // bumped into something: pick a new plan
	} else {
		n->a.moving = false;
	}
}

// Things villagers notice. Add more "shifty" behaviour here (and a prompt in needs_permission()).
static void check_reputation_events(void)
{
	if (st.story < STORY_NEED_ELDER) return;
	int ftx, fty;
	feet_tile(&player, &ftx, &fty);

	if (outdoors() && map_is_garden(ftx, fty) && !(st.day_flags & DF_TRAMPLED)) {
		st.day_flags |= DF_TRAMPLED;
		change_rep(REP_TRAMPLE, "Mira saw you trample her starpetals!");
	}

	// Night wandering only counts in the village; your farm and house are fine.
	if (dead_of_night() && in_village(ftx) && !(st.day_flags & DF_NIGHT)) {
		if ((st.day_flags & DF_NIGHT_OK) || st.minutes >= NIGHT_GRACE_END) {
			st.day_flags |= DF_NIGHT;
			change_rep(REP_NIGHT_WANDER, "Someone spotted you creeping around the village in the dead of night...");
		} else if (!(st.day_flags & DF_NIGHT_WARNED)) {
			st.day_flags |= DF_NIGHT_WARNED;
			notice("It's the dead of night. If villagers spot you creeping around, it'll unsettle them. Head back to your farm before 02:00! (Reputation may drop)");
		}
	}

	// Heads-up before you accidentally pull an all-nighter
	if (st.minutes >= LATE_WARNING && !(st.day_flags & DF_LATE_WARNED) && !dlg.active && !menu.active && !prompt.active) {
		st.day_flags |= DF_LATE_WARNED;
		notice("It's getting late. If you stay up all night you'll be tired tomorrow (slower on your feet), and the villagers may start to worry. Your bed is at home.");
	}
}

// Moon-mites show up once a day at tuning.pest_hour
static void check_pests(void)
{
	if (st.story < STORY_FARMING || (st.day_flags & DF_PESTS)) return;
	if (st.minutes < tuning.pest_hour * 60 || st.minutes >= SUNSET) return;
	st.day_flags |= DF_PESTS;
	int n = farm_spawn_pests(&st);
	if (n > 0) toast("Moon-mites landed on %d crop%s! Shoo them off (A) or they won't grow tonight.", n, n == 1 ? "" : "s");
}

// Villagers to their festival spots (at_fest) or back home. False (and nobody moves) if someone would land on you.
static bool place_villagers(bool at_fest)
{
	const FestivalDef* f = fest_def(&st);
	int tx[MAX_NPCS], ty[MAX_NPCS];
	for (int i = 0; i < num_npcs; i++) {
		bool there = at_fest && f && f->spot_x[i] >= 0;
		tx[i] = there ? f->spot_x[i] : npcs[i].def->tx;
		ty[i] = there ? f->spot_y[i] : npcs[i].def->ty;
		if (outdoors() && boxes_overlap(tx[i] * TILE, ty[i] * TILE, player.x, player.y)) return false;
	}
	for (int i = 0; i < num_npcs; i++) {
		Npc* n = &npcs[i];
		bool there = at_fest && f && f->spot_x[i] >= 0;
		n->a.x = n->home_x = tx[i] * TILE;
		n->a.y = n->home_y = ty[i] * TILE;
		n->a.facing = n->home_facing = there ? DIR_DOWN : n->def->facing;
		n->a.moving = false;
		n->vx = n->vy = 0;
		n->timer = 60 + i * 37;
	}
	npcs_at_fest = at_fest;
	return true;
}

// Villagers are at the festival from opening time until the finale. Afterwards they stay until you leave the grounds.
static bool villagers_should_gather(void)
{
	if (!fest_now() || !fest_gate_open(&st)) return false;
	if (!(st.fest_flags & FF_OVER)) return true;
	return npcs_at_fest && player_in_fest();
}

static void festival_tick(bool busy)
{
	fest_schedule(&st);   // picks the next festival the day before (cheap when there's nothing to do)
	if (busy || cs.active || fade_timer > 0) return;
	bool gather = villagers_should_gather();
	if (gather != npcs_at_fest) place_villagers(gather);

	const FestivalDef* f = fest_now();
	if (!f) return;
	bool here = player_in_fest();
	if (!(st.fest_flags & FF_ANNOUNCED) && st.minutes >= SUNRISE) {
		st.fest_flags |= FF_ANNOUNCED;
		if (st.minutes < f->opens) { fest_notice(f, "morning"); return; }
	}
	if (!(st.fest_flags & FF_OPENED) && fest_gate_open(&st)) {
		st.fest_flags |= FF_OPENED | FF_ANNOUNCED;
		if (!(st.fest_flags & FF_OVER)) { fest_notice(f, "opened"); return; }
	}
	if ((st.fest_flags & FF_OVER) || !fest_gate_open(&st)) return;
	if (here && !(st.fest_flags & FF_ATTENDED)) {
		st.fest_flags |= FF_ATTENDED;
		char why[96];
		snprintf(why, sizeof(why), "Everyone's glad you came to the %s.", f->name);
		change_rep(tuning.fest_attend_rep, why);
		fest_notice(f, "welcome");   // the host explains the activity
		return;
	}
	if (!(st.fest_flags & FF_WARNED) && st.minutes >= f->finale - 60 && st.minutes < f->finale) {
		st.fest_flags |= FF_WARNED;
		fest_notice(f, here ? "soon_here" : "soon");
		return;
	}
	if (st.minutes >= f->finale) {
		if (here) { fest_finale_start(); return; }
		st.fest_flags |= FF_MISSED;
		fest_notice(f, "missed_now");
		play_save();
		return;
	}
	if (here && npcs_at_fest && --swap_timer <= 0) {
		swap_timer = 60 * (35 + rand() % 40);
		gift_swap(f);
	}
}

static const char* const pause_items[] = { "Resume", "Save & return to title", "Save & quit" };
#define PAUSE_COUNT 3

PlayResult play_update(u32 down, u32 held)
{
	if (toast_timer > 0) toast_timer--;
	if (prompt_cooldown > 0) prompt_cooldown--;

	if (fade_timer > 0) {   // fading: ignore input
		fade_timer--;
		if (!fade_done && fade_timer <= fade_total / 2) { fade_done = true; fade_action(); }
		return PLAY_CONTINUE;
	}

	if (paused) {
		if (down & (KEY_DUP | KEY_CPAD_UP))     pause_sel = (pause_sel + PAUSE_COUNT - 1) % PAUSE_COUNT;
		if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) pause_sel = (pause_sel + 1) % PAUSE_COUNT;
		if (down & (KEY_B | KEY_START)) paused = false;
		if (down & KEY_A) {
			paused = false;
			if (pause_sel == 1) { play_save_now(); return PLAY_TO_TITLE; }
			if (pause_sel == 2) { play_save_now(); return PLAY_QUIT; }
		}
		return PLAY_CONTINUE;
	}

	if (down & KEY_START) { paused = true; pause_sel = 0; return PLAY_CONTINUE; }
	if (down & KEY_Y) bag_view = !bag_view;

	if (fx.frames > 0) fx.frames--;
	if (cs.active) {   // cutscene: no control, the clock stops, villagers do as the script says
		player.moving = false;
		cutscene_update(down);
		st.play_frames++;
		frame++;
		return PLAY_CONTINUE;
	}

	bool busy = dlg.active || menu.active || prompt.active || fishing_active();
	if (dlg.active) {
		player.moving = false;
		dialogue_update(down);
	} else if (prompt.active) {
		player.moving = false;
		prompt_update(down);
	} else if (menu.active) {
		player.moving = false;
		menu_update(down);
	} else if (fishing_active()) {
		player.moving = false;
		fishing_tick(down);
	} else {
		update_player(held);
		if (down & KEY_L) st.seed_sel = (st.seed_sel + NUM_CROPS - 1) % NUM_CROPS;
		if (down & KEY_R) st.seed_sel = (st.seed_sel + 1) % NUM_CROPS;
	}
	if (outdoors()) for (int i = 0; i < num_npcs; i++) update_npc(&npcs[i]);

	bool talking = dlg.active || menu.active || prompt.active || fishing_active();
	target = (talking || fade_timer > 0) ? (Target){ 0 } : find_target();
	// busy: the A press that closes a conversation or menu must not immediately start another
	if (!busy && !talking && fade_timer == 0 && (down & KEY_A)) interact(target);

	// World clock
	float prev = st.minutes;
	st.minutes += MINUTES_PER_FRAME;
	if (st.minutes >= 1440) { st.minutes -= 1440; new_day(); play_save(); }
	if (prev < SUNRISE && st.minutes >= SUNRISE) {
		// The Sun came up and you never went to bed
		st.nights_awake++;
		char msg[192];
		snprintf(msg, sizeof(msg), "The Sun comes up. You didn't sleep at all%s... You feel sluggish. (Tired: slower until you sleep in your bed.)",
		         st.nights_awake > 1 ? " - again" : "");
		notice(msg);
		play_save();
	}
	if (!outdoors() && !(st.tips & TIP_HOUSE) && !dlg.active && !menu.active && !prompt.active) {
		st.tips |= TIP_HOUSE;   // first time inside: explain chores and point at the note
		say(NULL, NULL, "home.intro", END_NONE);
	}
	check_pests();
	check_reputation_events();
	festival_tick(dlg.active || menu.active || prompt.active || fishing_active());
	st.play_frames++;
	frame++;
	if (--autosave_timer <= 0) play_save();
	if (save_take_failure()) toast("Couldn't save the world! Is the SD card OK?");
	return PLAY_CONTINUE;
}

// ------------------------------------------------------------------------------------------------
// Drawing
// ------------------------------------------------------------------------------------------------
static void draw_actor(const Actor* a, int camx, int camy, const C2D_ImageTint* tint)
{
	int sx = (int)roundf(a->x * SCALE) - camx;
	int sy = (int)roundf(a->y * SCALE) - camy;
	if (sx < -32 || sy < -32 || sx > TOP_W || sy > TOP_H) return;
	C2D_DrawEllipseSolid(sx + 6, sy + 26, 0, 20, 7, C2D_Color32(0, 0, 0, 70));     // shadow
	C2D_DrawImageAt(char_img[a->sheet][a->facing][anim_frame(a)], sx, sy, 0, tint, SCALE, SCALE);
}

static void draw_menu_box(const char* title, const MenuOpt* opts, int count, int sel, int scroll)
{
	int rows = count < MENU_ROWS ? count : MENU_ROWS;
	float w = 330, h = 30 + rows * 24 + 8, x = (TOP_W - w) / 2, y = (TOP_H - h) / 2 - 10;
	draw_panel(UI_BOX, x, y, w, h);
	draw_text(title, TOP_W / 2, y + 5, 0.6f, ui_colors.box_text, C2D_AlignCenter);
	for (int r = 0; r < rows; r++) {
		int i = scroll + r;
		float iy = y + 30 + r * 24;
		if (i == sel) draw_panel(UI_SELECT, x + 8, iy, w - 16, 21);
		u32 col = !opts[i].enabled ? ui_colors.disabled_text : i == sel ? ui_colors.select_text : ui_colors.box_text;
		float tx = x + 16;
		if (opts[i].icon >= 0) { C2D_DrawImageAt(tile_img[opts[i].icon], tx - 2, iy + 2, 0, NULL, 1, 1); tx += 18; }
		draw_text(opts[i].label, tx, iy + 2, 0.48f, col, 0);
	}
	// Scroll arrows
	u32 ac = ui_colors.box_text;
	float ax = x + w - 18;
	if (scroll > 0)
		C2D_DrawTriangle(ax, y + 22, ac, ax + 8, y + 22, ac, ax + 4, y + 16, ac, 0);
	if (scroll + rows < count)
		C2D_DrawTriangle(ax, y + h - 10, ac, ax + 8, y + h - 10, ac, ax + 4, y + h - 4, ac, 0);
}

static void draw_prompt(void)
{
	C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(0, 0, 0, 90));
	float x = 8, w = TOP_W - 16, h = 134, y = (TOP_H - h) / 2;
	draw_panel(UI_BOX, x, y, w, h);
	draw_panel(UI_WARN, x + 4, y + 4, w - 8, 20);
	draw_text("This could affect your reputation", TOP_W / 2, y + 6, 0.5f, ui_colors.warn_text, C2D_AlignCenter);
	draw_text(prompt.text, x + 12, y + 30, BOX_TEXT_SCALE, ui_colors.box_text, 0);
	static const char* const opts[2] = { "Do it anyway", "Never mind" };
	for (int i = 0; i < 2; i++) {
		float oy = y + h - 50 + i * 23;
		if (i == prompt.sel) draw_panel(UI_SELECT, x + 10, oy, w - 20, 21);
		draw_text(opts[i], TOP_W / 2, oy + 2, 0.5f, i == prompt.sel ? ui_colors.select_text : ui_colors.box_text, C2D_AlignCenter);
	}
}

// Cutscene screen effects (drawn in screen space, over the map)
static void draw_effects(void)
{
	if (fx.frames <= 0 || fx.kind == FX_NONE) return;
	float t = 1.0f - (float)fx.frames / fx.total;   // 0 -> 1 over the effect
	if (fx.kind == FX_CONFETTI) {
		const u32 cols[5] = { C2D_Color32(255, 216, 107, 255), C2D_Color32(255, 110, 140, 255), C2D_Color32(120, 220, 250, 255),
		                      C2D_Color32(140, 230, 120, 255), C2D_Color32(200, 150, 255, 255) };
		int age = fx.total - fx.frames;
		float alpha = fx.frames < 60 ? fx.frames / 60.0f : 1.0f;
		for (int i = 0; i < 70; i++) {
			u32 h = (u32)i * 2654435761u;
			float speed = 0.8f + (h >> 24) / 255.0f * 1.4f;
			float x = (h % TOP_W) + sinf((age + i * 13) * 0.05f) * 10;
			float y = fmodf(age * speed + ((h >> 8) % 260), 260) - 20;
			u32 c = cols[i % 5];
			C2D_DrawRectSolid(x, y, 0, 4, 3, (c & 0x00FFFFFF) | ((u32)(255 * alpha) << 24));
		}
	} else if (fx.kind == FX_SPARKLE) {
		for (int i = 0; i < 30; i++) {
			u32 h = (u32)(i + 7) * 2246822519u;
			float x = h % TOP_W, y = (h >> 9) % 150;
			float a = sinf(t * 18 + i) * 0.5f + 0.5f;
			if (fx.frames < 60) a *= fx.frames / 60.0f;
			u32 c = C2D_Color32(255, 250, 200, (u8)(230 * a));
			C2D_DrawRectSolid(x - 3, y, 0, 7, 1, c);
			C2D_DrawRectSolid(x, y - 3, 0, 1, 7, c);
		}
	}
}

static void draw_world_top(void)
{
	// Camera centred on the player (or where a cutscene points it), clamped to the map (small maps are centred on screen)
	int mw = map_w() * TILE * SCALE, mh = map_h() * TILE * SCALE;
	float ccx = cs.active ? cs.cam_x : player.x + 8, ccy = cs.active ? cs.cam_y : player.y + 8;
	int camx = (int)roundf(ccx * SCALE) - TOP_W / 2;
	int camy = (int)roundf(ccy * SCALE) - TOP_H / 2;
	if (mw <= TOP_W) camx = (mw - TOP_W) / 2;
	else             camx = camx < 0 ? 0 : camx > mw - TOP_W ? mw - TOP_W : camx;
	if (mh <= TOP_H) camy = (mh - TOP_H) / 2;
	else             camy = camy < 0 ? 0 : camy > mh - TOP_H ? mh - TOP_H : camy;

	float light = outdoors() ? 1.0f : INDOOR_LIGHT;
	draw_tiles(camx, camy, frame, &st);

	// Forage lying around (bobbing gently so it catches your eye)
	if (outdoors() && st.story >= STORY_FARMING) {
		const int ts = TILE * SCALE;
		for (int i = 0; i < MAX_FORAGE; i++) {
			const ForageSpot* f = &st.forage[i];
			if (!f->active) continue;
			int it = item_by_hash(f->hash);
			float x = f->x * ts - camx, y = f->y * ts - camy;
			if (it < 0 || x < -ts || y < -ts || x > TOP_W || y > TOP_H) continue;
			float bob = sinf((frame + i * 23) * 0.07f) * 1.5f;
			C2D_DrawImageAt(tile_img[items[it].icon], x, y + bob, 0, NULL, SCALE, SCALE);
		}
	}

	// Festival props (Gerald on the stage...) and hunt pickups
	const FestivalDef* fest = fest_now();
	if (fest && outdoors() && fest_gate_open(&st)) {
		const int ts = TILE * SCALE;
		for (int i = 0; i < fest->prop_count; i++)
			C2D_DrawImageAt(tile_img[fest->props[i].tile], fest->props[i].tx * ts - camx, fest->props[i].ty * ts - camy, 0, NULL, SCALE, SCALE);
		int x, y;
		if (fest->activity == ACT_HUNT && fest_running())
			for (int i = 0; i < FEST_MAX_HUNT && fest_hunt_spot(&st, i, &x, &y); i++) {
				if (st.fest_found & (1u << i)) continue;
				float bob = sinf((frame + i * 31) * 0.08f) * 1.5f;
				C2D_DrawImageAt(tile_img[thing_icon(fest->hunt_item)], x * ts - camx, y * ts - camy + bob, 0, NULL, SCALE, SCALE);
			}
	}

	draw_lighting(camx, camy, frame, st.minutes, light);   // tiles only; characters get a matching tint below

	// Highlight the farm tile / mess you're facing
	if ((target.kind == TGT_FARM || target.kind == TGT_MESS) && !paused) {
		C2D_ImageTint pulse;
		C2D_AlphaImageTint(&pulse, 0.7f + 0.25f * sinf(frame * 0.15f));
		draw_icon(ICON_CURSOR, target.tx * TILE * SCALE - camx, target.ty * TILE * SCALE - camy, SCALE, &pulse);
	}

	// Draw characters back-to-front (by feet y) so whoever is lower on screen overlaps the other, each lit for where they stand
	const Actor* order[MAX_NPCS + 1];
	int n = 0;
	order[n++] = &player;
	if (outdoors()) for (int i = 0; i < num_npcs; i++) if (npc_present(i)) order[n++] = &npcs[i].a;
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && order[j]->y < order[j - 1]->y; j--) { const Actor* t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
	for (int i = 0; i < n; i++) {
		int tx, ty;
		feet_tile(order[i], &tx, &ty);
		C2D_ImageTint tint;
		draw_actor(order[i], camx, camy, lighting_actor_tint(st.minutes, light, lighting_level_at(tx, ty), &tint) ? &tint : NULL);
	}
	if (outdoors() && st.story == STORY_NEED_ELDER && !dlg.active && num_npcs > ELDER_INDEX) {
		const Actor* e = &npcs[ELDER_INDEX].a;
		float ex = e->x * SCALE - camx + TILE, ey = e->y * SCALE - camy - 14 + sinf(frame * 0.12f) * 3;
		draw_text("!", ex + 1, ey + 1, 0.9f, COL_INK, C2D_AlignCenter);
		draw_text("!", ex, ey, 0.9f, COL_GOLD, C2D_AlignCenter);
	}

	// Fishing line, bobber and minigame
	if (fishing_active()) {
		float bx = fish_tx * TILE * SCALE - camx + TILE, by = fish_ty * TILE * SCALE - camy + TILE;
		float rx = player.x * SCALE - camx + TILE + dir_x[player.facing] * 12;
		float ry = player.y * SCALE - camy + 12 + dir_y[player.facing] * 6;
		fishing_draw(bx, by, rx, ry, frame);
	}

	// "A" bubble over whatever you can talk to / read / open / use
	bool bubble = target.kind != TGT_NONE && target.kind != TGT_FARM && target.kind != TGT_MESS &&
	              (target.kind != TGT_LAVA || has_rod());
	if (bubble && !dlg.active && !menu.active && !prompt.active && !paused && !fishing_active() && !cs.active) {
		float wx = target.npc ? target.npc->a.x + 8 : target.tx * TILE + 8;
		float wy = target.npc ? target.npc->a.y : target.ty * TILE + 2;
		float bob = sinf(frame * 0.15f) * 2;
		float bx = wx * SCALE - camx, by = wy * SCALE - camy - 8 + bob;
		draw_icon(ICON_A, bx - 8, by - 8, 1, NULL);
	}
}

void play_draw_top(void)
{
	if (bd.on) backdrop_draw(false);
	else       draw_world_top();
	draw_effects();
	if (cs.active && cs.fade > 0.001f) C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(0, 0, 0, (u8)(255 * fminf(cs.fade, 1))));

	// Dialogue box
	if (dlg.active) {
		draw_panel(UI_BOX, 8, 158, TOP_W - 16, 74);
		if (dlg.speaker) {
			float w = text_width(dlg.speaker, 0.5f) + 16;
			draw_panel(UI_NAMETAG, 16, 144, w, 20);
			draw_text(dlg.speaker, 24, 146, 0.5f, ui_colors.name_text, 0);
		}
		char shown[512];
		int len = (int)dlg.shown;
		if (len > dlg.length) len = dlg.length;
		memcpy(shown, dlg.wrapped, len);
		shown[len] = '\0';
		draw_text(shown, 20, 166, BOX_TEXT_SCALE, ui_colors.box_text, 0);

		if (dlg.shown >= dlg.length && (frame / 20) % 2 == 0)   // blinking "more" arrow
			draw_icon(ICON_MORE, TOP_W - 34, 210, 1, NULL);
	}

	if (menu.active)   draw_menu_box(menu.title, menu.opts, menu.count, menu.sel, menu.scroll);
	if (prompt.active) draw_prompt();

	// Pause menu
	if (paused) {
		C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(0, 0, 0, 120));
		MenuOpt opts[PAUSE_COUNT];
		for (int i = 0; i < PAUSE_COUNT; i++) {
			opts[i] = (MenuOpt){ .kind = OPT_BYE, .enabled = true, .icon = -1 };
			snprintf(opts[i].label, sizeof(opts[i].label), "%s", pause_items[i]);
		}
		draw_menu_box("Paused", opts, PAUSE_COUNT, pause_sel, 0);
	}

	// Fades: sleeping (slow, shows the new day), naps, and doors (quick)
	if (fade_timer > 0) {
		float t = 1.0f - (float)fade_timer / fade_total;          // 0 -> 1
		float a = t < 0.5f ? t * 2 : (1 - t) * 2;
		if ((fade_kind == FADE_SLEEP || fade_kind == FADE_NAP) && t > 0.3f && t < 0.7f) a = 1;
		C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(0, 0, 0, (u8)(255 * fminf(a, 1))));
		if (a > 0.9f && fade_kind == FADE_SLEEP && fade_done) {
			char buf[32];
			snprintf(buf, sizeof(buf), "Day %lu", (unsigned long)st.day);
			draw_text(buf, TOP_W / 2, TOP_H / 2 - 14, 0.8f, COL_PAPER, C2D_AlignCenter);
		} else if (a > 0.9f && fade_kind == FADE_NAP) {
			draw_text("Zzz...", TOP_W / 2, TOP_H / 2 - 14, 0.8f, COL_PAPER, C2D_AlignCenter);
		}
	}
}

// The objective line on festival day
static void fest_goal(const FestivalDef* f, char* buf, size_t n)
{
	char opens[16], fin[16];
	format_clock(opens, sizeof(opens), f->opens);
	format_clock(fin, sizeof(fin), f->finale);
	const char* host = npc_defs[f->host].name;
	if (!fest_gate_open(&st)) { snprintf(buf, n, "Today: the %s! Opens %s (south of Tobin's)", f->name, opens); return; }
	if (!player_in_fest())    { snprintf(buf, n, "%s: finale at %s at the festival grounds", f->name, fin); return; }
	switch (f->activity) {
	case ACT_FISHING:  snprintf(buf, n, "Derby: %ld fish so far. Finale %s (or tell %s you're ready)", (long)st.fest_score, fin, host); break;
	case ACT_HUNT:     snprintf(buf, n, "Found %ld of %d %s. Finale %s", (long)st.fest_score, hunt_total(), thing_plural(f->hunt_item), fin); break;
	case ACT_JUDGING:
		if (st.fest_entry) snprintf(buf, n, "Entered: %s. Judging at %s (or tell %s you're ready)", thing_name(st.fest_entry - 1), fin, host);
		else               snprintf(buf, n, "Enter a crop with %s before the judging at %s", host, fin);
		break;
	case ACT_CAMPAIGN:
		if (st.fest_entry) snprintf(buf, n, "You voted. Results at %s (or tell %s you're ready)", fin, host);
		else               snprintf(buf, n, "Hear everyone out, then vote with %s. Results at %s", host, fin);
		break;
	default:           snprintf(buf, n, "The %s finale is at %s", f->name, fin); break;
	}
}

// Bottom screen, bag page (Y): everything you're carrying
static void draw_bag(void)
{
	char buf[96];
	draw_text("Bag", 12, 44, 0.55f, COL_GOLD, 0);
	snprintf(buf, sizeof(buf), "Tools: can%s%s", (st.upgrades & UPG_BIG_CAN) ? " (big)" : "", (st.upgrades & UPG_ROD) ? ", lava rod" : "");
	draw_text(buf, BOT_W - 12, 47, 0.42f, COL_DIM, C2D_AlignRight);

	int shown = 0, hidden = 0;
	for (int t = 0; t < thing_total(); t++) {
		u32 have = thing_have(&st, t);
		if (!have) continue;
		if (shown >= 12) { hidden++; continue; }
		float x = 8 + (shown % 2) * 154, y = 64 + (shown / 2) * 22;
		draw_panel(UI_SLOT, x, y, 150, 20);
		C2D_DrawImageAt(tile_img[thing_icon(t)], x + 2, y + 2, 0, NULL, 1, 1);
		draw_text(thing_name(t), x + 20, y + 3, 0.42f, COL_PAPER, 0);
		snprintf(buf, sizeof(buf), "x%lu", (unsigned long)have);
		draw_text(buf, x + 144, y + 3, 0.42f, COL_GOLD, C2D_AlignRight);
		shown++;
	}
	if (shown == 0) draw_text("Empty. Forage, fish and harvest to fill it up!", BOT_W / 2, 100, 0.45f, COL_DIM, C2D_AlignCenter);
	if (hidden > 0) {
		snprintf(buf, sizeof(buf), "...and %d more", hidden);
		draw_text(buf, BOT_W / 2, 196, 0.4f, COL_DIM, C2D_AlignCenter);
	}
}

static void draw_hud_bottom(void);

void play_draw_bottom(void)
{
	if (bd.on) backdrop_draw(true);
	else       draw_hud_bottom();
	if (cs.active && cs.fade > 0.001f) C2D_DrawRectSolid(0, 0, 0, BOT_W, TOP_H, C2D_Color32(0, 0, 0, (u8)(255 * fminf(cs.fade, 1))));
}

static void draw_hud_bottom(void)
{
	char buf[128], clock[16];

	// Header: Sun/Earth, day number, how you're feeling, clock
	draw_sky_icon(20, 15, st.minutes);
	snprintf(buf, sizeof(buf), "Day %lu", (unsigned long)st.day);
	draw_text(buf, 34, 4, 0.65f, COL_PAPER, 0);
	if (st.nights_awake > 0) {
		snprintf(buf, sizeof(buf), "Tired x%lu", (unsigned long)st.nights_awake);
		draw_text(buf, BOT_W / 2 + 18, 9, 0.48f, C2D_Color32(240, 150, 80, 255), C2D_AlignCenter);
	} else if (st.well_rested) {
		draw_text("Well rested", BOT_W / 2 + 18, 9, 0.48f, C2D_Color32(130, 220, 120, 255), C2D_AlignCenter);
	}
	format_clock(clock, sizeof(clock), st.minutes);
	draw_text(clock, BOT_W - 12, 4, 0.65f, COL_PAPER, C2D_AlignRight);

	// Toast message, or how long (in real time) until the light changes
	bool toast_two_lines = toast_timer > 0 && strchr(toast_msg, '\n');
	if (toast_timer > 0) {
		if (!toast_two_lines) draw_text(toast_msg, BOT_W / 2, 28, TOAST_SCALE, COL_GOLD, C2D_AlignCenter);
		// (two-line toasts are drawn last, on a panel over the top of the minimap)
	} else {
		float until = is_daytime(st.minutes) ? SUNSET - st.minutes
		              : (st.minutes < SUNRISE ? SUNRISE - st.minutes : 1440 - st.minutes + SUNRISE);
		int secs = (int)ceilf(until / MINUTES_PER_FRAME / 60.0f);
		snprintf(buf, sizeof(buf), "%s in %d:%02d", is_daytime(st.minutes) ? "Night falls" : "Sunrise", secs / 60, secs % 60);
		draw_text(buf, BOT_W / 2, 28, 0.45f, COL_DIM, C2D_AlignCenter);
	}

	if (bag_view) {
		draw_bag();
	} else {
		// Minimap of the current map (left), run-length encoded per row to keep the draw count low
		const int areaw = 174, areah = 90, my = 48;
		int mt = areaw / map_w() < areah / map_h() ? areaw / map_w() : areah / map_h();
		const int mx = 8 + (areaw - map_w() * mt) / 2;
		const int mapy = my + (areah - map_h() * mt) / 2;
		draw_panel(UI_HUD, mx - 4, mapy - 4, map_w() * mt + 8, map_h() * mt + 8);
		for (int ty = 0; ty < map_h(); ty++) {
			int start = 0;
			u32 col = map_minimap_color(map_tile(0, ty));
			for (int tx = 1; tx <= map_w(); tx++) {
				u32 c = tx < map_w() ? map_minimap_color(map_tile(tx, ty)) : 0;
				if (c != col) {
					C2D_DrawRectSolid(mx + start * mt, mapy + ty * mt, 0, (tx - start) * mt, mt, col);
					start = tx; col = c;
				}
			}
		}
		float nt = night_amount(st.minutes) * (outdoors() ? 1.0f : INDOOR_LIGHT);   // the minimap dims at night too
		if (nt > 0.01f) C2D_DrawRectSolid(mx, mapy, 0, map_w() * mt, map_h() * mt, C2D_Color32(12, 14, 52, (u8)(110 * nt)));
		if (outdoors()) {
			for (int i = 0; i < MAX_FORAGE; i++)   // forage: tiny sparkles
				if (st.story >= STORY_FARMING && st.forage[i].active)
					C2D_DrawRectSolid(mx + st.forage[i].x * mt + mt / 2 - 1, mapy + st.forage[i].y * mt + mt / 2 - 1, 0, 2, 2, C2D_Color32(150, 240, 255, 255));
			const FestivalDef* hf = fest_now();   // festival hunt pickups: gold sparkles
			int hx, hy;
			if (hf && hf->activity == ACT_HUNT && fest_running())
				for (int i = 0; i < FEST_MAX_HUNT && fest_hunt_spot(&st, i, &hx, &hy); i++)
					if (!(st.fest_found & (1u << i)))
						C2D_DrawRectSolid(mx + hx * mt + mt / 2 - 1, mapy + hy * mt + mt / 2 - 1, 0, 2, 2, COL_GOLD);
			for (int i = 0; i < num_npcs; i++) {
				if (!npc_present(i)) continue;
				float px = mx + (npcs[i].a.x + 8) / TILE * mt, py = mapy + (npcs[i].a.y + 12) / TILE * mt;
				if (i == ELDER_INDEX && st.story < STORY_FARMING && (frame / 20) % 2 == 0)
					C2D_DrawRectSolid(px - 6, py - 6, 0, 12, 12, COL_GOLD);
				C2D_DrawRectSolid(px - 3, py - 3, 0, 6, 6, COL_INK);
				C2D_DrawRectSolid(px - 2, py - 2, 0, 4, 4, st.met[i] ? COL_GOLD : COL_PAPER);
			}
			// The village edge, so you know where night-wandering counts
			if (dead_of_night()) C2D_DrawRectSolid(mx + VILLAGE_MIN_TX * mt, mapy, 0, 1, map_h() * mt, C2D_Color32(240, 150, 80, 200));
		} else {
			for (int ty = 0; ty < HOME_H; ty++)
				for (int tx = 0; tx < HOME_W; tx++)
					if (st.home_mess[ty][tx])
						C2D_DrawRectSolid(mx + tx * mt + mt / 4, mapy + ty * mt + mt / 4, 0, mt / 2, mt / 2, C2D_Color32(200, 190, 170, 255));
		}
		if ((frame / 15) % 2 == 0) {
			float px = mx + (player.x + 8) / TILE * mt, py = mapy + (player.y + 12) / TILE * mt;
			C2D_DrawRectSolid(px - 3, py - 3, 0, 6, 6, COL_INK);
			C2D_DrawRectSolid(px - 2, py - 2, 0, 4, 4, C2D_Color32(240, 70, 70, 255));
		}

		// Stats (right of the minimap): credits and reputation
		const float sx = 8 + areaw + 12, sw = BOT_W - 8 - sx;
		draw_text("Credits", sx, my - 2, 0.42f, COL_DIM, 0);
		snprintf(buf, sizeof(buf), "%ld cr", (long)st.money);
		draw_icon(ICON_COIN, sx, my + 13, 1, NULL);
		draw_text(buf, sx + 19, my + 11, 0.6f, COL_GOLD, 0);
		int tier = rep_tier(st.reputation);
		draw_text("Reputation", sx, my + 38, 0.42f, COL_DIM, 0);
		draw_text(rep_tier_name(tier), sx, my + 51, 0.52f, rep_tier_color(tier), 0);
		float bar = (float)(st.reputation - REP_MIN) / (REP_MAX - REP_MIN);
		draw_panel(UI_BAR, sx, my + 71, sw, 9);
		C2D_DrawRectSolid(sx + 2, my + 73, 0, (sw - 4) * bar, 5, rep_tier_color(tier));
		float zero = sx + 2 + (sw - 4) * (float)(tuning.neutral_at - REP_MIN) / (REP_MAX - REP_MIN);
		C2D_DrawRectSolid(zero, my + 69, 0, 1, 13, COL_PAPER);   // marks the Wary/Neutral line

		// Objective / hint
		const char* goal = buf;
		int mess = home_mess_count(&st);
		const FestivalDef* gf = fest_def(&st);
		bool told = gf && fest_is_tomorrow(&st) && (st.fest_flags & 0x00FF0000u);   // a villager mentioned it
		if (st.story < STORY_FARMING)
			goal = "Goal: find the colony elder, Tobin, in the village";
		else if (gf && fest_is_today(&st) && !(st.fest_flags & FF_OVER))
			fest_goal(gf, buf, sizeof(buf));
		else if (told && !(st.day_flags & DF_SALES) && (frame / 300) % 2)
			snprintf(buf, sizeof(buf), "Tomorrow: the %s!", gf->name);
		else if (!outdoors() && mess > 0)
			snprintf(buf, sizeof(buf), "Chores: %d mess%s to tidy (spotless house = well rested)", mess, mess == 1 ? "" : "es");
		else if (!outdoors())
			snprintf(buf, sizeof(buf), is_daytime(st.minutes) ? "Your house is spotless! (Bed: take a nap)" : "House is spotless. Sleep in your bed (A)");
		else if (!is_daytime(st.minutes) && st.minutes >= SUNSET)
			snprintf(buf, sizeof(buf), "Night: do chores at home (%d mess%s) or go to bed", mess, mess == 1 ? "" : "es");
		else if (rocks_quest_active())
			snprintf(buf, sizeof(buf), "Pip's quest: say hi to every rock (%d/%d)", rocks_greeted_count(), map_rock_count());
		else if (st.day_flags & DF_SALES)
			snprintf(buf, sizeof(buf), "Sold %lu goods today - the village noticed!", (unsigned long)st.sold_today);
		else
			snprintf(buf, sizeof(buf), "Goal: sell %d goods today for a reputation boost (%lu/%d)", SALES_GOAL, (unsigned long)st.sold_today, SALES_GOAL);
		draw_text(goal, BOT_W / 2, 142, 0.4f, COL_PAPER, C2D_AlignCenter);

		// Inventory: one slot per crop - seeds and harvested crops. L/R picks which seed to plant.
		for (int c = 0; c < NUM_CROPS; c++) {
			float x = 8 + c * 104, y = 158;
			bool on = (int)st.seed_sel == c;
			draw_panel(on ? UI_SLOT_ON : UI_SLOT, x, y, 96, 40);
			C2D_DrawImageAt(tile_img[T_SEED_FIRST + c], x + 2, y + 4, 0, NULL, 2, 2);
			draw_text(crop_defs[c].name, x + 34, y + 3, 0.4f, COL_PAPER, 0);
			snprintf(buf, sizeof(buf), "Seeds %lu", (unsigned long)st.seeds[c]);
			draw_text(buf, x + 34, y + 15, 0.38f, COL_DIM, 0);
			snprintf(buf, sizeof(buf), "Crops %lu", (unsigned long)st.crops[c]);
			draw_text(buf, x + 34, y + 26, 0.38f, st.crops[c] ? COL_GOLD : COL_DIM, 0);
		}
	}

	draw_text("A: Talk / Use    B: Run    L/R: Seed    Y: Bag", BOT_W / 2, 204, 0.42f, COL_DIM, C2D_AlignCenter);
	draw_text("Door: go inside    Bed: sleep / nap    START: Menu", BOT_W / 2, 221, 0.42f, COL_DIM, C2D_AlignCenter);

	if (toast_two_lines) {
		draw_panel(UI_HUD, 4, 22, BOT_W - 8, 36);
		draw_text(toast_msg, BOT_W / 2, 26, TOAST_SCALE, COL_GOLD, C2D_AlignCenter);
	}
}
