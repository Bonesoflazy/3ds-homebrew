// Loads the editable text files in romfs:/ - dialogue.txt, items.txt, gifts.txt, tuning.txt.
// Every lookup has a safe fallback, so a typo in a text file shows up as a warning on the title screen
// instead of crashing the game.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "game.h"

char content_warning[128];
int  content_warnings;

static void vwarn(const char* file, int line, const char* fmt, va_list ap)
{
	if (content_warnings++ > 0) return;   // keep the first one; it's usually the cause of the rest
	char what[96];
	vsnprintf(what, sizeof(what), fmt, ap);
	if (line > 0) snprintf(content_warning, sizeof(content_warning), "%s line %d: %s", file, line, what);
	else          snprintf(content_warning, sizeof(content_warning), "%s: %s", file, what);
}

static void warn(const char* file, int line, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vwarn(file, line, fmt, ap);
	va_end(ap);
}

void content_warn(const char* file, int line, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vwarn(file, line, fmt, ap);
	va_end(ap);
}

// ------------------------------------------------------------------------------------------------
// Small text helpers. Buffers are loaded once and never freed (strings point into them).
// ------------------------------------------------------------------------------------------------
static char* load_text(const char* path)
{
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char* buf = malloc(n + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t r = fread(buf, 1, n, f);
	buf[r] = '\0';
	fclose(f);
	if ((u8)buf[0] == 0xEF && (u8)buf[1] == 0xBB && (u8)buf[2] == 0xBF) return buf + 3;   // UTF-8 BOM (Notepad)
	return buf;
}

// Cuts the next line out of *cur (in place), without the newline or trailing spaces.
static char* next_line(char** cur)
{
	char* s = *cur;
	if (!*s) return NULL;
	char* e = strchr(s, '\n');
	if (e) { *e = '\0'; *cur = e + 1; }
	else   *cur = s + strlen(s);
	size_t n = strlen(s);
	while (n && (s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
	return s;
}

static char* skip_ws(char* s) { while (*s == ' ' || *s == '\t') s++; return s; }

static void trim_end(char* s)
{
	size_t n = strlen(s);
	while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
}

static u32 hash_key(const char* s)
{
	u32 h = 2166136261u;   // FNV-1a, case-insensitive
	for (; *s; s++) { char c = *s; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ (u8)c) * 16777619u; }
	return h;
}

// The same helpers for festival.c
char* content_load_text(const char* path) { return load_text(path); }
char* content_next_line(char** cur)       { return next_line(cur); }
char* content_skip_ws(char* s)            { return skip_ws(s); }
u32   content_hash(const char* s)         { return hash_key(s); }

// Parses "[section]" + "key = value" files. Comments (#) and blank lines are skipped.
typedef IniSectionFn SectionFn;
typedef IniKeyFn     KeyFn;

static void parse_ini(const char* file, SectionFn on_section, KeyFn on_key)
{
	char path[64];
	snprintf(path, sizeof(path), "romfs:/%s", file);
	char* buf = load_text(path);
	if (!buf) { warn(file, 0, "file is missing"); return; }
	char* p = buf;
	char* s;
	int ln = 0;
	while ((s = next_line(&p))) {
		ln++;
		char* hash = strchr(s, '#');
		if (hash) *hash = '\0';
		trim_end(s);
		s = skip_ws(s);
		if (!*s) continue;
		if (*s == '[') {
			char* close = strchr(s, ']');
			if (!close) { warn(file, ln, "missing ] in section name"); continue; }
			*close = '\0';
			if (on_section) on_section(file, ln, skip_ws(s + 1));
			continue;
		}
		char* eq = strchr(s, '=');
		if (!eq) { warn(file, ln, "expected name = value"); continue; }
		*eq = '\0';
		trim_end(s);
		if (on_key) on_key(file, ln, s, skip_ws(eq + 1));
	}
}

void content_parse_ini(const char* file, IniSectionFn on_section, IniKeyFn on_key) { parse_ini(file, on_section, on_key); }

// ------------------------------------------------------------------------------------------------
// tuning.txt
// ------------------------------------------------------------------------------------------------
Tuning tuning = {
	.pests = 1, .pest_chance = 15, .pest_hour = 10,
	.nap_hours = 2,
	.gift_love = 2, .gift_like = 1, .gift_neutral = 0, .gift_hate = -3,
	.rod_price = 120, .fish_wait_min = 2, .fish_wait_max = 6, .fish_react_ms = 800,
	.fish_hits = 3, .fish_misses = 2, .wren_fish_rep = 2,
	.rocks_quest_money = 60, .rocks_quest_rep = 3,
	.rep_start = -9, .rep_min = -40, .rep_max = 70,
	.wary_at = -12, .neutral_at = 0, .friendly_at = 25, .trusted_at = 50,
	.rep_meet = 1, .rep_daily_sales = 1, .sales_goal = 8, .rep_daily_cap = 3, .rep_cap_wary = 2, .rep_cap_distrusted = 1,
	.rep_trample = -5, .rep_night = -4, .rep_tired = -2,
	.fest_every = 5, .fest_attend_rep = 1, .fest_gift_bonus = 1,
};

static void tuning_key(const char* file, int line, char* key, char* value)
{
	static const struct { const char* name; int* var; } vars[] = {
		{ "pests", &tuning.pests }, { "pest_chance", &tuning.pest_chance }, { "pest_hour", &tuning.pest_hour },
		{ "nap_hours", &tuning.nap_hours },
		{ "gift_love", &tuning.gift_love }, { "gift_like", &tuning.gift_like },
		{ "gift_neutral", &tuning.gift_neutral }, { "gift_hate", &tuning.gift_hate },
		{ "rod_price", &tuning.rod_price }, { "fish_wait_min", &tuning.fish_wait_min },
		{ "fish_wait_max", &tuning.fish_wait_max }, { "fish_react_ms", &tuning.fish_react_ms },
		{ "fish_hits", &tuning.fish_hits }, { "fish_misses", &tuning.fish_misses },
		{ "wren_fish_rep", &tuning.wren_fish_rep },
		{ "rocks_quest_money", &tuning.rocks_quest_money }, { "rocks_quest_rep", &tuning.rocks_quest_rep },
		{ "rep_start", &tuning.rep_start }, { "rep_min", &tuning.rep_min }, { "rep_max", &tuning.rep_max },
		{ "wary_at", &tuning.wary_at }, { "neutral_at", &tuning.neutral_at },
		{ "friendly_at", &tuning.friendly_at }, { "trusted_at", &tuning.trusted_at },
		{ "rep_meet", &tuning.rep_meet }, { "rep_daily_sales", &tuning.rep_daily_sales }, { "sales_goal", &tuning.sales_goal },
		{ "rep_daily_cap", &tuning.rep_daily_cap }, { "rep_cap_wary", &tuning.rep_cap_wary },
		{ "rep_cap_distrusted", &tuning.rep_cap_distrusted }, { "rep_trample", &tuning.rep_trample },
		{ "rep_night", &tuning.rep_night }, { "rep_tired", &tuning.rep_tired },
		{ "festival_every", &tuning.fest_every }, { "festival_attend_rep", &tuning.fest_attend_rep },
		{ "festival_gift_bonus", &tuning.fest_gift_bonus },
	};
	for (size_t i = 0; i < sizeof(vars) / sizeof(vars[0]); i++) {
		if (strcasecmp(key, vars[i].name) == 0) {
			char* end;
			long v = strtol(value, &end, 10);
			if (end == value) warn(file, line, "%s needs a number", key);
			else              *vars[i].var = (int)v;
			return;
		}
	}
	warn(file, line, "unknown setting '%s'", key);
}

static void tuning_fix(void)
{
	if (tuning.pest_hour < 6 || tuning.pest_hour > 17) tuning.pest_hour = 10;
	if (tuning.nap_hours < 1) tuning.nap_hours = 1;
	if (tuning.fish_wait_min < 1) tuning.fish_wait_min = 1;
	if (tuning.fish_wait_max < tuning.fish_wait_min) tuning.fish_wait_max = tuning.fish_wait_min;
	if (tuning.fish_react_ms < 200) tuning.fish_react_ms = 200;
	if (tuning.fish_hits < 1) tuning.fish_hits = 1;
	if (tuning.fish_misses < 0) tuning.fish_misses = 0;
	if (tuning.sales_goal < 1) tuning.sales_goal = 1;
	if (tuning.rep_daily_cap < 0) tuning.rep_daily_cap = 0;
	if (tuning.rep_cap_wary < 0) tuning.rep_cap_wary = 0;
	if (tuning.rep_cap_distrusted < 0) tuning.rep_cap_distrusted = 0;
	if (tuning.fest_every != 0 && tuning.fest_every < 2) tuning.fest_every = 2;   // 0 = no festivals
	if (tuning.fest_attend_rep < 0) tuning.fest_attend_rep = 0;
	if (tuning.fest_gift_bonus < 0) tuning.fest_gift_bonus = 0;
	// Tiers must go up in order, and the range must hold them
	if (tuning.neutral_at < tuning.wary_at)     tuning.neutral_at  = tuning.wary_at;
	if (tuning.friendly_at < tuning.neutral_at) tuning.friendly_at = tuning.neutral_at;
	if (tuning.trusted_at < tuning.friendly_at) tuning.trusted_at  = tuning.friendly_at;
	if (tuning.rep_min > tuning.wary_at - 1)    tuning.rep_min = tuning.wary_at - 1;
	if (tuning.rep_max < tuning.trusted_at)     tuning.rep_max = tuning.trusted_at;
	if (tuning.rep_start < tuning.rep_min)      tuning.rep_start = tuning.rep_min;
	if (tuning.rep_start > tuning.rep_max)      tuning.rep_start = tuning.rep_max;
}

// ------------------------------------------------------------------------------------------------
// items.txt
// ------------------------------------------------------------------------------------------------
ItemDef items[MAX_ITEM_DEFS];
int     item_count;
static ItemDef* cur_item;

static void item_section(const char* file, int line, char* name)
{
	cur_item = NULL;
	if (item_count >= MAX_ITEM_DEFS) { warn(file, line, "too many items (max %d)", MAX_ITEM_DEFS); return; }
	if (thing_find(name) >= 0) { warn(file, line, "'%s' is already used", name); return; }
	cur_item = &items[item_count++];
	*cur_item = (ItemDef){ .key = name, .name = name, .plural = NULL, .hash = hash_key(name), .icon = 48, .difficulty = 1 };
}

static void item_key(const char* file, int line, char* key, char* value)
{
	if (!cur_item) { warn(file, line, "setting outside an [item]"); return; }
	if      (!strcasecmp(key, "name"))       cur_item->name = value;
	else if (!strcasecmp(key, "plural"))     cur_item->plural = value;
	else if (!strcasecmp(key, "icon"))       cur_item->icon = atoi(value);
	else if (!strcasecmp(key, "sell"))       cur_item->sell = atoi(value);
	else if (!strcasecmp(key, "forage"))     cur_item->forage = atoi(value);
	else if (!strcasecmp(key, "fish"))       cur_item->fish = atoi(value);
	else if (!strcasecmp(key, "difficulty")) cur_item->difficulty = atoi(value);
	else if (!strcasecmp(key, "area")) {
		if      (!strcasecmp(value, "farm"))    cur_item->area = AREA_FARM;
		else if (!strcasecmp(value, "village")) cur_item->area = AREA_VILLAGE;
		else if (!strcasecmp(value, "anywhere")) cur_item->area = AREA_ANYWHERE;
		else warn(file, line, "area must be farm, village or anywhere");
	}
	else warn(file, line, "unknown setting '%s'", key);

	if (cur_item->icon < 0 || cur_item->icon >= T_COUNT) { warn(file, line, "icon must be 0-%d", T_COUNT - 1); cur_item->icon = 48; }
	if (cur_item->difficulty < 1) cur_item->difficulty = 1;
	if (cur_item->difficulty > 5) cur_item->difficulty = 5;
}

// ------------------------------------------------------------------------------------------------
// gifts.txt
// ------------------------------------------------------------------------------------------------
#define MAX_GIFT_PREFS 256
static struct { const char* npc; int thing; int level; } prefs[MAX_GIFT_PREFS];
static int         pref_count;
static const char* cur_npc;

static void gift_section(const char* file, int line, char* name)
{
	cur_npc = name;
	bool known = false;
	for (int i = 0; i < npc_count; i++) known |= !strcasecmp(npc_defs[i].key, name);
	if (!known) warn(file, line, "no villager called '%s'", name);
}

static void gift_key(const char* file, int line, char* key, char* value)
{
	if (!cur_npc) { warn(file, line, "setting outside a [villager]"); return; }
	int level;
	if      (!strcasecmp(key, "love")) level = 2;
	else if (!strcasecmp(key, "like")) level = 1;
	else if (!strcasecmp(key, "hate")) level = -1;
	else { warn(file, line, "use love, like or hate"); return; }

	char* tok = strtok(value, " \t,");
	while (tok) {
		int t = thing_find(tok);
		if (t < 0) warn(file, line, "unknown item '%s'", tok);
		else if (pref_count < MAX_GIFT_PREFS) prefs[pref_count++] = (typeof(prefs[0])){ cur_npc, t, level };
		tok = strtok(NULL, " \t,");
	}
}

int gift_reaction(const char* npc_key, int t)
{
	for (int i = 0; i < pref_count; i++)
		if (prefs[i].thing == t && !strcasecmp(prefs[i].npc, npc_key)) return prefs[i].level;
	return 0;
}

// ------------------------------------------------------------------------------------------------
// dialogue.txt
// ------------------------------------------------------------------------------------------------
#define MAX_SECTIONS 400
#define MAX_ENTRIES  1500
#define MAX_LINES    4000
#define MAX_ENTRY_LINES 12
static struct { const char* name; int first, count, last; } sections[MAX_SECTIONS];
static int nsections;
static struct { int first, count; } entries[MAX_ENTRIES];
static int nentries;
static const char* lines[MAX_LINES];
static int nlines;

static void load_dialogue(void)
{
	const char* file = "dialogue.txt";
	char* buf = load_text("romfs:/dialogue.txt");
	if (!buf) { warn(file, 0, "file is missing"); return; }
	char* p = buf;
	char* s;
	int ln = 0;
	bool new_entry = true;
	while ((s = next_line(&p))) {
		ln++;
		s = skip_ws(s);
		if (!*s || *s == '#') continue;
		if (*s == '[') {
			char* close = strchr(s, ']');
			if (!close) { warn(file, ln, "missing ] in section name"); continue; }
			if (nsections >= MAX_SECTIONS) { warn(file, ln, "too many sections"); break; }
			*close = '\0';
			sections[nsections++] = (typeof(sections[0])){ skip_ws(s + 1), nentries, 0, -1 };
			new_entry = true;
			continue;
		}
		if (nsections == 0) { warn(file, ln, "text before the first [section]"); continue; }
		if (!strcmp(s, "---")) { new_entry = true; continue; }
		if (new_entry) {
			if (nentries >= MAX_ENTRIES) { warn(file, ln, "too many entries"); break; }
			entries[nentries++] = (typeof(entries[0])){ nlines, 0 };
			sections[nsections - 1].count++;
			new_entry = false;
		}
		if (nlines >= MAX_LINES) { warn(file, ln, "too many lines"); break; }
		if (entries[nentries - 1].count >= MAX_ENTRY_LINES) { warn(file, ln, "more than %d boxes in one entry", MAX_ENTRY_LINES); continue; }
		lines[nlines++] = s;
		entries[nentries - 1].count++;
	}
}

int talk_find(const char* name)
{
	for (int i = 0; i < nsections; i++)
		if (!strcasecmp(sections[i].name, name) && sections[i].count > 0) return i;
	return -1;
}

int talk_pick(int sec)
{
	if (sec < 0 || sec >= nsections || sections[sec].count == 0) return 0;
	int n = sections[sec].count;
	int pick = rand() % n;
	if (n > 1 && pick == sections[sec].last) pick = (pick + 1 + rand() % (n - 1)) % n;
	sections[sec].last = pick;
	return pick;
}

int talk_lines(int sec, int entry, const char** out, int max)
{
	if (sec < 0 || sec >= nsections || entry < 0 || entry >= sections[sec].count) return 0;
	int e = sections[sec].first + entry;
	int n = entries[e].count < max ? entries[e].count : max;
	for (int i = 0; i < n; i++) out[i] = lines[entries[e].first + i];
	return n;
}

#define MAX_VARS 24   // {name} variables at once (festival finales use a lot of them)
static struct { char name[16]; char value[64]; } vars[MAX_VARS];

void talk_var(const char* name, const char* fmt, ...)
{
	int slot = -1;
	for (int i = 0; i < MAX_VARS; i++) {
		if (!strcmp(vars[i].name, name)) { slot = i; break; }
		if (slot < 0 && !vars[i].name[0]) slot = i;
	}
	if (slot < 0) slot = MAX_VARS - 1;
	snprintf(vars[slot].name, sizeof(vars[slot].name), "%s", name);
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(vars[slot].value, sizeof(vars[slot].value), fmt, ap);
	va_end(ap);
}

void talk_expand(const char* in, char* out, size_t cap)
{
	size_t o = 0;
	while (*in && o + 1 < cap) {
		const char* close = *in == '{' ? strchr(in, '}') : NULL;
		if (!close) { out[o++] = *in++; continue; }

		char inner[256];
		size_t len = (size_t)(close - in - 1) < sizeof(inner) - 1 ? (size_t)(close - in - 1) : sizeof(inner) - 1;
		memcpy(inner, in + 1, len);
		inner[len] = '\0';
		const char* rep = NULL;
		char choice[256];
		if (strchr(inner, '|')) {
			// {a|b|c}: pick one option at random
			int options = 1;
			for (char* c = inner; *c; c++) options += *c == '|';
			int want = rand() % options;
			char* opt = inner;
			for (int i = 0; i < want; i++) opt = strchr(opt, '|') + 1;
			char* bar = strchr(opt, '|');
			size_t ol = bar ? (size_t)(bar - opt) : strlen(opt);
			memcpy(choice, opt, ol);
			choice[ol] = '\0';
			rep = choice;
		} else {
			for (int i = 0; i < MAX_VARS; i++)
				if (vars[i].name[0] && !strcasecmp(vars[i].name, inner)) rep = vars[i].value;
		}
		if (!rep) { out[o++] = *in++; continue; }   // unknown {word}: leave it as typed
		while (*rep && o + 1 < cap) out[o++] = *rep++;
		in = close + 1;
	}
	out[o] = '\0';
}

// ------------------------------------------------------------------------------------------------
// Things: crops + items
// ------------------------------------------------------------------------------------------------
int thing_total(void) { return NUM_CROPS + item_count; }

int thing_find(const char* key)
{
	for (int c = 0; c < NUM_CROPS; c++) if (!strcasecmp(crop_defs[c].key, key)) return c;
	for (int i = 0; i < item_count; i++) if (!strcasecmp(items[i].key, key)) return NUM_CROPS + i;
	return -1;
}

static const ItemDef* item_of(int t) { return (t >= NUM_CROPS && t < thing_total()) ? &items[t - NUM_CROPS] : NULL; }

const char* thing_key(int t)    { return t < NUM_CROPS ? crop_defs[t].key  : item_of(t) ? item_of(t)->key  : "?"; }
const char* thing_name(int t)   { return t < NUM_CROPS ? crop_defs[t].name : item_of(t) ? item_of(t)->name : "?"; }
const char* thing_plural(int t)
{
	if (t < NUM_CROPS) return crop_defs[t].plural;
	const ItemDef* it = item_of(t);
	return !it ? "?" : it->plural ? it->plural : it->name;
}
int thing_icon(int t) { return t < NUM_CROPS ? T_CROP_FIRST + t * CROP_STAGES + CROP_STAGES - 1 : item_of(t) ? item_of(t)->icon : 0; }
int thing_sell(int t) { return t < NUM_CROPS ? crop_defs[t].sell_price : item_of(t) ? item_of(t)->sell : 0; }

int item_by_hash(u32 hash)
{
	for (int i = 0; i < item_count; i++) if (items[i].hash == hash) return i;
	return -1;
}

u32 thing_have(const SaveData* st, int t)
{
	if (t < NUM_CROPS) return st->crops[t];
	const ItemDef* it = item_of(t);
	if (!it) return 0;
	for (int s = 0; s < BAG_SLOTS; s++) if (st->bag[s].hash == it->hash) return st->bag[s].count;
	return 0;
}

bool thing_add(SaveData* st, int t, int n)
{
	if (t < NUM_CROPS) {
		if (n < 0 && st->crops[t] < (u32)-n) return false;
		st->crops[t] += n;
		return true;
	}
	const ItemDef* it = item_of(t);
	if (!it) return false;
	int free_slot = -1;
	for (int s = 0; s < BAG_SLOTS; s++) {
		if (st->bag[s].hash == it->hash && st->bag[s].count > 0) {
			if (n < 0 && st->bag[s].count < (u32)-n) return false;
			st->bag[s].count += n;
			if (st->bag[s].count == 0) st->bag[s].hash = 0;
			return true;
		}
		if (free_slot < 0 && st->bag[s].count == 0) free_slot = s;
	}
	if (n <= 0 || free_slot < 0) return false;   // nothing to remove / bag full
	st->bag[free_slot].hash  = it->hash;
	st->bag[free_slot].count = n;
	return true;
}

// ------------------------------------------------------------------------------------------------
void content_load(void)
{
	parse_ini("tuning.txt", NULL, tuning_key);
	tuning_fix();
	parse_ini("items.txt", item_section, item_key);
	parse_ini("gifts.txt", gift_section, gift_key);
	load_dialogue();
	festivals_load();   // after items.txt and npcs: festivals name both
}
