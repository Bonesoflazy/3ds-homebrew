// Inventories, crafting (romfs/recipes.txt), smelting and fuel, and the blocks that hold items (kilns, crates).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

// ---- adding to an inventory ---------------------------------------------------------------------------
int inv_add(Stack* inv, int slots, Stack s)
{
	if (stack_empty(&s)) return 0;
	int max = items[s.id].max_stack;
	// First onto matching stacks (unworn items only stack when they're the same), then into empty slots.
	for (int i = 0; i < slots && s.count; i++) {
		Stack* t = &inv[i];
		if (t->count && t->id == s.id && t->used == s.used && t->count < max) {
			int n = max - t->count < s.count ? max - t->count : s.count;
			t->count += n;
			s.count -= n;
		}
	}
	for (int i = 0; i < slots && s.count; i++) {
		Stack* t = &inv[i];
		if (!t->count) {
			int n = s.count < max ? s.count : max;
			*t = s;
			t->count = (u8)n;
			s.count -= n;
		}
	}
	return s.count;
}

// ---- recipes ------------------------------------------------------------------------------------------
#define MAX_RECIPES 160
#define MAX_ALT 8
typedef struct { u16 alt[MAX_ALT]; u8 n; } Ingr;            // n = 0: an empty cell
typedef struct { bool shapeless; u8 w, h, ning; Ingr cell[9]; Stack out; } Recipe;
static Recipe s_rec[MAX_RECIPES];
static int s_nrec;

// "log|pine_log|ash_log" -> the item ids. False if a name is unknown.
static bool parse_alts(const char* t, Ingr* g, char* bad, size_t badn)
{
	char tmp[128];
	snprintf(tmp, sizeof(tmp), "%s", t);
	g->n = 0;
	char* save = NULL;
	for (char* w = strtok_r(tmp, "|", &save); w; w = strtok_r(NULL, "|", &save)) {
		int id = item_by_name(w);
		if (id < 0) { snprintf(bad, badn, "%s", w); return false; }
		if (g->n < MAX_ALT) g->alt[g->n++] = (u16)id;
	}
	return g->n > 0;
}

static bool ingr_has(const Ingr* g, u16 id)
{
	for (int i = 0; i < g->n; i++) if (g->alt[i] == id) return true;
	return false;
}

static bool parse_recipe_line(char* s, int lineno, char* err, size_t errlen)
{
	char* save = NULL;
	char* word = strtok_r(s, " \t", &save);
	char bad[64];
	if (!strcmp(word, "smelt")) {
		char* in = strtok_r(NULL, " \t", &save);
		char* out = strtok_r(NULL, " \t", &save);
		int a = in ? item_by_name(in) : -1, b = out ? item_by_name(out) : -1;
		if (a < 0 || b < 0) { snprintf(err, errlen, "recipes.txt line %d: smelt needs two known names", lineno); return false; }
		items[a].smelt = (u16)b;
		return true;
	}
	if (!strcmp(word, "fuel")) {
		char* names = strtok_r(NULL, " \t", &save);
		char* ticks = strtok_r(NULL, " \t", &save);
		Ingr g;
		if (!names || !ticks) { snprintf(err, errlen, "recipes.txt line %d: fuel <names> <ticks>", lineno); return false; }
		if (!parse_alts(names, &g, bad, sizeof(bad))) { snprintf(err, errlen, "recipes.txt line %d: no item %s", lineno, bad); return false; }
		for (int i = 0; i < g.n; i++) items[g.alt[i]].fuel = (u16)atoi(ticks);
		return true;
	}
	if (strcmp(word, "make")) { snprintf(err, errlen, "recipes.txt line %d: starts with make, smelt or fuel", lineno); return false; }
	if (s_nrec >= MAX_RECIPES) { snprintf(err, errlen, "recipes.txt: more than %d recipes", MAX_RECIPES); return false; }
	Recipe* r = &s_rec[s_nrec];
	memset(r, 0, sizeof(*r));
	char* res = strtok_r(NULL, " \t", &save);
	char* cnt = strtok_r(NULL, " \t", &save);
	char* kind = strtok_r(NULL, " \t", &save);
	int rid = res ? item_by_name(res) : -1;
	if (rid < 0 || !cnt || !kind) { snprintf(err, errlen, "recipes.txt line %d: make <known result> <count> rows|any ...", lineno); return false; }
	r->out = stack_of(rid, atoi(cnt));
	if (!strcmp(kind, "any")) {
		r->shapeless = true;
		char* w;
		while ((w = strtok_r(NULL, " \t", &save))) {
			if (r->ning >= 9) { snprintf(err, errlen, "recipes.txt line %d: more than 9 things", lineno); return false; }
			if (!parse_alts(w, &r->cell[r->ning], bad, sizeof(bad))) { snprintf(err, errlen, "recipes.txt line %d: no item %s", lineno, bad); return false; }
			r->ning++;
		}
		if (!r->ning) { snprintf(err, errlen, "recipes.txt line %d: any needs names", lineno); return false; }
	} else if (!strcmp(kind, "rows")) {
		char* rows = strtok_r(NULL, " \t", &save);
		if (!rows) { snprintf(err, errlen, "recipes.txt line %d: rows needs a shape", lineno); return false; }
		char grid[3][4] = { "", "", "" };
		int h = 0, w = 0;
		char* rs = NULL;
		for (char* row = strtok_r(rows, "/", &rs); row; row = strtok_r(NULL, "/", &rs)) {
			if (h >= 3 || strlen(row) > 3) { snprintf(err, errlen, "recipes.txt line %d: the shape is at most 3x3", lineno); return false; }
			snprintf(grid[h], 4, "%s", row);
			if ((int)strlen(row) > w) w = (int)strlen(row);
			h++;
		}
		r->w = (u8)w; r->h = (u8)h;
		// Letters.
		char* letter;
		Ingr keys[26];
		bool have[26] = { false };
		while ((letter = strtok_r(NULL, " \t", &save))) {
			char* names = strtok_r(NULL, " \t", &save);
			if (!names || strlen(letter) != 1 || letter[0] < 'A' || letter[0] > 'Z') {
				snprintf(err, errlen, "recipes.txt line %d: after the shape come <letter> <names> pairs", lineno);
				return false;
			}
			if (!parse_alts(names, &keys[letter[0] - 'A'], bad, sizeof(bad))) { snprintf(err, errlen, "recipes.txt line %d: no item %s", lineno, bad); return false; }
			have[letter[0] - 'A'] = true;
		}
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) {
				char ch = x < (int)strlen(grid[y]) ? grid[y][x] : '.';
				if (ch == '.') continue;
				if (ch < 'A' || ch > 'Z' || !have[ch - 'A']) { snprintf(err, errlen, "recipes.txt line %d: %c isn't given", lineno, ch); return false; }
				r->cell[y * 3 + x] = keys[ch - 'A'];
				r->ning++;
			}
	} else { snprintf(err, errlen, "recipes.txt line %d: rows or any", lineno); return false; }
	s_nrec++;
	return true;
}

bool recipes_init(char* err, size_t errlen)
{
	char* buf = text_read("romfs:/recipes.txt");
	if (!buf) { snprintf(err, errlen, "romfs:/recipes.txt is missing"); return false; }
	char* cur = text_body(buf);
	char* line;
	int lineno = 0;
	bool ok = true;
	s_nrec = 0;
	while (ok && (line = text_next_line(&cur))) {
		lineno++;
		text_strip_comment(line);
		text_trim_end(line);
		char* s = text_skip_ws(line);
		if (*s) ok = parse_recipe_line(s, lineno, err, errlen);
	}
	free(buf);
	return ok;
}

static bool shaped_fits(const Recipe* r, const Stack* grid, int w, int x0, int y0, bool mirror)
{
	for (int y = 0; y < r->h; y++)
		for (int x = 0; x < r->w; x++) {
			const Ingr* g = &r->cell[y * 3 + (mirror ? r->w - 1 - x : x)];
			const Stack* s = &grid[(y0 + y) * w + x0 + x];
			if (!g->n) { if (s->count) return false; }
			else if (!s->count || !ingr_has(g, s->id)) return false;
		}
	return true;
}

bool craft_match(const Stack* grid, int w, Stack* out)
{
	int minx = w, miny = w, maxx = -1, maxy = -1, n = 0;
	for (int y = 0; y < w; y++)
		for (int x = 0; x < w; x++)
			if (grid[y * w + x].count) {
				n++;
				if (x < minx) minx = x;
				if (x > maxx) maxx = x;
				if (y < miny) miny = y;
				if (y > maxy) maxy = y;
			}
	if (!n) return false;
	for (int i = 0; i < s_nrec; i++) {
		const Recipe* r = &s_rec[i];
		if (r->shapeless) {
			if (n != r->ning) continue;
			bool used[9] = { false };
			bool ok = true;
			for (int k = 0; k < r->ning && ok; k++) {
				ok = false;
				for (int c = 0; c < w * w; c++)
					if (!used[c] && grid[c].count && ingr_has(&r->cell[k], grid[c].id)) { used[c] = true; ok = true; break; }
			}
			if (!ok) continue;
		} else {
			if (maxx - minx + 1 != r->w || maxy - miny + 1 != r->h || n != r->ning) continue;
			if (!shaped_fits(r, grid, w, minx, miny, false) && !shaped_fits(r, grid, w, minx, miny, true)) continue;
		}
		*out = r->out;
		return true;
	}
	return false;
}

void craft_take(Stack* grid, int w)
{
	for (int i = 0; i < w * w; i++)
		if (grid[i].count && --grid[i].count == 0) memset(&grid[i], 0, sizeof(Stack));
}

// ---- kilns and crates ----------------------------------------------------------------------------------
#define MAX_BE 256
static BlockEnt s_be[MAX_BE];
static int s_beN;               // slots in use at the front (some may be free)

int be_count(void) { return s_beN; }
BlockEnt* be_get(int i) { return &s_be[i]; }

BlockEnt* be_at(int x, int y, int z)
{
	for (int i = 0; i < s_beN; i++)
		if (s_be[i].kind && s_be[i].x == x && s_be[i].y == y && s_be[i].z == z) return &s_be[i];
	return NULL;
}

BlockEnt* be_create(int x, int y, int z, int kind)
{
	BlockEnt* e = be_at(x, y, z);
	if (!e) {
		for (int i = 0; i < s_beN && !e; i++) if (!s_be[i].kind) e = &s_be[i];
		if (!e && s_beN < MAX_BE) e = &s_be[s_beN++];
		if (!e) return NULL;
	}
	memset(e, 0, sizeof(*e));
	e->x = x; e->y = y; e->z = z;
	e->kind = (u8)kind;
	return e;
}

void be_remove(int x, int y, int z)
{
	BlockEnt* e = be_at(x, y, z);
	if (!e) return;
	for (int i = 0; i < CRATE_SLOTS; i++) if (e->slot[i].count) ents_drop_block(x, y, z, e->slot[i]);
	memset(e, 0, sizeof(*e));
	while (s_beN > 0 && !s_be[s_beN - 1].kind) s_beN--;
}

void be_tick(void)
{
	for (int i = 0; i < s_beN; i++) {
		BlockEnt* e = &s_be[i];
		if (e->kind != BE_KILN || !world_chunk_lit(e->x >> 4, e->z >> 4)) continue;
		bool was = e->burn > 0;
		if (e->burn > 0) e->burn--;
		Stack* in = &e->slot[KILN_IN];
		Stack* fuel = &e->slot[KILN_FUEL];
		Stack* out = &e->slot[KILN_OUT];
		int res = in->count ? items[in->id].smelt : 0;
		bool can = res && (!out->count || (out->id == res && out->count < items[res].max_stack));
		if (e->burn == 0 && can && fuel->count && items[fuel->id].fuel) {
			e->burn = e->burn_max = (s16)items[fuel->id].fuel;
			if (--fuel->count == 0) memset(fuel, 0, sizeof(Stack));
		}
		if (e->burn > 0 && can) {
			if (++e->cook >= COOK_TICKS) {
				e->cook = 0;
				if (--in->count == 0) memset(in, 0, sizeof(Stack));
				if (out->count) out->count++;
				else *out = stack_of(res, 1);
			}
		} else e->cook = 0;
		bool now = e->burn > 0;
		if (was != now) {
			u8 b = world_block(e->x, e->y, e->z);
			if (b == B_KILN || b == B_KILN_LIT) world_set_block(e->x, e->y, e->z, now ? B_KILN_LIT : B_KILN, world_meta(e->x, e->y, e->z));
		}
	}
}

void be_save(char** buf, int* len, int* cap)
{
	char s[64];
	for (int i = 0; i < s_beN; i++) {
		BlockEnt* e = &s_be[i];
		if (e->kind == BE_KILN) {
			tb_printf(buf, len, cap, "kiln = %d %d %d %d %d %d", e->x, e->y, e->z, e->burn, e->burn_max, e->cook);
			for (int k = 0; k < 3; k++) { stack_text(&e->slot[k], s, sizeof(s)); tb_printf(buf, len, cap, " %s", s); }
			tb_printf(buf, len, cap, "\n");
		} else if (e->kind == BE_CRATE) {
			tb_printf(buf, len, cap, "crate = %d %d %d", e->x, e->y, e->z);
			for (int k = 0; k < CRATE_SLOTS; k++) { stack_text(&e->slot[k], s, sizeof(s)); tb_printf(buf, len, cap, " %s", s); }
			tb_printf(buf, len, cap, "\n");
		}
	}
}

void be_load_line(int kind, char* val)
{
	char* save = NULL;
	char* w[40];
	int n = 0;
	for (char* t = strtok_r(val, " \t", &save); t && n < 40; t = strtok_r(NULL, " \t", &save)) w[n++] = t;
	if (n < 3) return;
	BlockEnt* e = be_create(atoi(w[0]), atoi(w[1]), atoi(w[2]), kind);
	if (!e) return;
	int first = 3;
	if (kind == BE_KILN) {
		if (n < 6) return;
		e->burn = (s16)atoi(w[3]); e->burn_max = (s16)atoi(w[4]); e->cook = (s16)atoi(w[5]);
		first = 6;
	}
	int slots = kind == BE_KILN ? 3 : CRATE_SLOTS;
	for (int k = 0; k < slots && first + k < n; k++) stack_parse(w[first + k], &e->slot[k]);
}

void be_clear(void) { memset(s_be, 0, sizeof(s_be)); s_beN = 0; }

// ---- loot (romfs/loot.txt): what generated crates hold ------------------------------------------------
#define MAX_LOOT 128
#define MAX_TABLES 15                       // a crate's meta keeps the table in its upper 4 bits (1-15)
typedef struct { u8 table; u16 item; u8 lo, hi, chance; bool worn; } LootRoll;
static LootRoll s_loot[MAX_LOOT];
static int s_nloot;
static char s_tables[MAX_TABLES + 1][16];   // [1..] names in order of first use
static int s_ntables;

int loot_table(const char* name)
{
	for (int i = 1; i <= s_ntables; i++) if (!strcmp(s_tables[i], name)) return i;
	return 0;
}

bool loot_init(char* err, size_t errlen)
{
	char* buf = text_read("romfs:/loot.txt");
	if (!buf) { snprintf(err, errlen, "romfs:/loot.txt is missing"); return false; }
	char* cur = text_body(buf);
	char* line;
	int lineno = 0;
	s_nloot = s_ntables = 0;
	while ((line = text_next_line(&cur))) {
		lineno++;
		text_strip_comment(line);
		text_trim_end(line);
		char* s = text_skip_ws(line);
		if (!*s) continue;
		char table[16], item[BLOCK_NAME_LEN], count[16], extra[16] = "";
		int chance;
		if (sscanf(s, "%15s %23s %15s %d %15s", table, item, count, &chance, extra) < 4) {
			snprintf(err, errlen, "loot.txt line %d: expected <table> <item> <count> <chance>", lineno);
			free(buf);
			return false;
		}
		int id = item_by_name(item);
		if (id <= 0) { snprintf(err, errlen, "loot.txt line %d: no item called %s", lineno, item); free(buf); return false; }
		int t = loot_table(table);
		if (!t) {
			if (s_ntables == MAX_TABLES) { snprintf(err, errlen, "loot.txt: more than %d tables", MAX_TABLES); free(buf); return false; }
			t = ++s_ntables;
			snprintf(s_tables[t], sizeof(s_tables[t]), "%s", table);
		}
		if (s_nloot == MAX_LOOT) { snprintf(err, errlen, "loot.txt: more than %d lines", MAX_LOOT); free(buf); return false; }
		int lo = 1, hi = 1;
		if (sscanf(count, "%d-%d", &lo, &hi) < 2) hi = lo;
		int max = items[id].max_stack;
		lo = lo < 1 ? 1 : lo > max ? max : lo;
		hi = hi < lo ? lo : hi > max ? max : hi;
		s_loot[s_nloot++] = (LootRoll){ (u8)t, (u16)id, (u8)lo, (u8)hi, (u8)(chance > 100 ? 100 : chance), !strcmp(extra, "worn") };
	}
	free(buf);
	return true;
}

static u32 loot_rnd(u32* s) { u32 x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x ? x : 1; }

// Fills a crate's slots from a table; the same seed always gives the same crate.
static void loot_fill(Stack* slot, int n, int table, u32 seed)
{
	u32 r = seed ? seed : 1;
	for (int k = 0; k < 4; k++) loot_rnd(&r);
	for (int i = 0; i < s_nloot; i++) {
		const LootRoll* l = &s_loot[i];
		if (l->table != table || (int)(loot_rnd(&r) % 100) >= l->chance) continue;
		Stack s = stack_of(l->item, l->lo + (int)(loot_rnd(&r) % (l->hi - l->lo + 1)));
		const ItemDef* it = &items[l->item];
		if (l->worn && it->uses) s.used = (u16)(it->uses * (40 + loot_rnd(&r) % 51) / 100);
		int at = (int)(loot_rnd(&r) % n);
		for (int k = 0; k < n && slot[at].count; k++) at = (at + 1) % n;   // a free slot near the random one
		if (!slot[at].count) slot[at] = s;
	}
}

BlockEnt* be_ensure(int x, int y, int z, int kind)
{
	BlockEnt* e = be_at(x, y, z);
	if (e) return e;
	e = be_create(x, y, z, kind);
	int table = world_meta(x, y, z) >> 3;               // a village crate (placed ones have no table)
	if (e && kind == BE_CRATE && table)
		loot_fill(e->slot, CRATE_SLOTS, table, world.seed ^ ((u32)x * 73856093u) ^ ((u32)y * 19349663u) ^ ((u32)z * 83492791u));
	return e;
}
