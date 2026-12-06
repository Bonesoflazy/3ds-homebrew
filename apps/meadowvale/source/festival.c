// Festivals: what each one is (romfs/festivals.txt), their finale cutscenes (romfs/cutscenes.txt), and when they happen.
// Running a festival (villagers gathering, the activities, playing the finale) is in play.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "game.h"

FestivalDef festivals[MAX_FESTIVALS];
int         festival_count;

static int npc_by_key(const char* key)
{
	for (int i = 0; i < npc_count && i < MAX_NPCS; i++)
		if (!strcasecmp(npc_defs[i].key, key)) return i;
	return -1;
}

// "9", "9:30" or "21:00" -> minutes after midnight, or -1
static int parse_time(const char* v)
{
	char* end;
	long h = strtol(v, &end, 10), m = 0;
	if (end == v) return -1;
	if (*end == ':') m = strtol(end + 1, &end, 10);
	if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
	return (int)(h * 60 + m);
}

// ------------------------------------------------------------------------------------------------
// festivals.txt
// ------------------------------------------------------------------------------------------------
static FestivalDef* cur;

static void fest_section(const char* file, int line, char* name)
{
	cur = NULL;
	if (festival_count >= MAX_FESTIVALS) { content_warn(file, line, "too many festivals (max %d)", MAX_FESTIVALS); return; }
	for (int i = 0; i < festival_count; i++)
		if (!strcasecmp(festivals[i].key, name)) { content_warn(file, line, "[%s] is already used", name); return; }
	cur = &festivals[festival_count++];
	*cur = (FestivalDef){ .key = name, .hash = content_hash(name), .name = name, .chance = 1,
	                      .opens = 9 * 60, .finale = 16 * 60, .hunt_item = -1, .hunt_count = 8,
	                      .rival_min = 1, .rival_max = 5, .trophy = -1 };
	for (int i = 0; i < MAX_NPCS; i++) cur->spot_x[i] = cur->spot_y[i] = -1;
}

static bool yes(const char* v) { return !strcasecmp(v, "yes") || !strcasecmp(v, "true") || !strcmp(v, "1"); }

static void fest_key(const char* file, int line, char* key, char* value)
{
	if (!cur) { content_warn(file, line, "setting outside a [festival]"); return; }
	if (!strcasecmp(key, "name")) cur->name = value;
	else if (!strcasecmp(key, "host")) {
		int n = npc_by_key(value);
		if (n < 0) content_warn(file, line, "unknown villager '%s'", value);
		else       cur->host = n;
	}
	else if (!strcasecmp(key, "chance")) cur->chance = atoi(value);
	else if (!strcasecmp(key, "once"))   cur->once = yes(value);
	else if (!strcasecmp(key, "gerald")) cur->gerald = yes(value);
	else if (!strcasecmp(key, "opens") || !strcasecmp(key, "finale")) {
		int t = parse_time(value);
		if (t < 0) content_warn(file, line, "%s needs a time like 9:00 or 21:30", key);
		else if (!strcasecmp(key, "opens")) cur->opens = t;
		else cur->finale = t;
	}
	else if (!strcasecmp(key, "activity")) {
		if      (!strcasecmp(value, "fishing"))  cur->activity = ACT_FISHING;
		else if (!strcasecmp(value, "judging"))  cur->activity = ACT_JUDGING;
		else if (!strcasecmp(value, "hunt"))     cur->activity = ACT_HUNT;
		else if (!strcasecmp(value, "campaign")) cur->activity = ACT_CAMPAIGN;
		else if (!strcasecmp(value, "none"))     cur->activity = ACT_NONE;
		else content_warn(file, line, "activity must be fishing, judging, hunt, campaign or none");
	}
	else if (!strcasecmp(key, "hunt_item") || !strcasecmp(key, "trophy")) {
		int t = thing_find(value);
		if (t < 0) content_warn(file, line, "unknown item '%s' (see items.txt)", value);
		else if (!strcasecmp(key, "trophy")) cur->trophy = t;
		else cur->hunt_item = t;
	}
	else if (!strcasecmp(key, "hunt_count")) cur->hunt_count = atoi(value);
	else if (!strcasecmp(key, "finale_rep")) cur->rep = atoi(value);
	else if (!strcasecmp(key, "votes")) {
		if (sscanf(value, "%d %d", &cur->votes[0], &cur->votes[1]) != 2) content_warn(file, line, "votes needs two numbers: Gerald Tobin");
	}
	else if (!strcasecmp(key, "rivals")) {
		cur->rival_count = 0;
		for (char* w = strtok(value, " \t"); w; w = strtok(NULL, " \t")) {
			int n = npc_by_key(w);
			if (n < 0) { content_warn(file, line, "unknown villager '%s'", w); continue; }
			if (cur->rival_count < FEST_MAX_RIVALS) cur->rivals[cur->rival_count++] = n;
		}
	}
	else if (!strcasecmp(key, "rival_score")) {
		if (sscanf(value, "%d %d", &cur->rival_min, &cur->rival_max) != 2) content_warn(file, line, "rival_score needs two numbers: lowest highest");
	}
	else if (!strcasecmp(key, "prize")) {
		cur->prize[0] = cur->prize[1] = cur->prize[2] = 0;
		if (sscanf(value, "%d %d %d", &cur->prize[0], &cur->prize[1], &cur->prize[2]) < 1) content_warn(file, line, "prize needs numbers: 1st 2nd 3rd");
	}
	else if (!strcasecmp(key, "spot")) {
		char who[24];
		int x, y;
		if (sscanf(value, "%23s %d %d", who, &x, &y) != 3) { content_warn(file, line, "spot needs: villager x y"); return; }
		int n = npc_by_key(who);
		if (n < 0) { content_warn(file, line, "unknown villager '%s'", who); return; }
		cur->spot_x[n] = x;
		cur->spot_y[n] = y;
	}
	else if (!strcasecmp(key, "prop")) {
		char* sp = strpbrk(value, " \t");
		FestProp p = { value, 0, 0, 0 };
		if (!sp || sscanf(sp, "%d %d %d", &p.tile, &p.tx, &p.ty) != 3) { content_warn(file, line, "prop needs: name tile x y"); return; }
		*sp = '\0';
		if (p.tile < 0 || p.tile >= T_COUNT) { content_warn(file, line, "prop tile must be 0-%d", T_COUNT - 1); return; }
		if (cur->prop_count < FEST_MAX_PROPS) cur->props[cur->prop_count++] = p;
		else content_warn(file, line, "too many props (max %d)", FEST_MAX_PROPS);
	}
	else content_warn(file, line, "unknown setting '%s'", key);
}

// Problems that only show once a whole festival has been read
static void fest_check(const FestivalDef* f)
{
	const char* file = "festivals.txt";
	if (f->finale <= f->opens) content_warn(file, 0, "[%s]: the finale must be after opening time", f->key);
	if (f->spot_x[f->host] < 0) content_warn(file, 0, "[%s]: the host needs a spot", f->key);
	if (f->activity == ACT_HUNT && f->hunt_item < 0) content_warn(file, 0, "[%s]: a hunt needs hunt_item", f->key);
	for (int i = 0; i < MAX_NPCS; i++)
		if (f->spot_x[i] >= 0 && !map_in_fest_area(f->spot_x[i], f->spot_y[i]))
			content_warn(file, 0, "[%s]: %s's spot is outside the festival grounds", f->key, npc_defs[i].name);
	for (int i = 0; i < f->prop_count; i++)
		if (!map_in_fest_area(f->props[i].tx, f->props[i].ty))
			content_warn(file, 0, "[%s]: prop %s is outside the festival grounds", f->key, f->props[i].name);
}

// ------------------------------------------------------------------------------------------------
// cutscenes.txt
// ------------------------------------------------------------------------------------------------
#define MAX_CS_CMDS    600
#define MAX_CUTSCENES  48
static CsCmd cs_cmds[MAX_CS_CMDS];
static int   ncmds;
static struct { const char* name; int first, count; } scripts[MAX_CUTSCENES];
static int   nscripts;

static char* next_word(char** p)
{
	char* s = content_skip_ws(*p);
	if (!*s) return NULL;
	char* e = s;
	while (*e && *e != ' ' && *e != '\t') e++;
	if (*e) *e++ = '\0';
	*p = e;
	return s;
}

static int parse_dir(const char* w)
{
	if (!strcasecmp(w, "down"))  return DIR_DOWN;
	if (!strcasecmp(w, "left"))  return DIR_LEFT;
	if (!strcasecmp(w, "right")) return DIR_RIGHT;
	if (!strcasecmp(w, "up"))    return DIR_UP;
	return -1;
}

// player / a villager's key; WHO_NARRATOR for anything else (bad = not an actor)
static int parse_who(const char* w, bool* bad)
{
	*bad = false;
	if (!strcasecmp(w, "player") || !strcasecmp(w, "you")) return WHO_PLAYER;
	int n = npc_by_key(w);
	if (n >= 0) return n;
	*bad = true;
	return WHO_NARRATOR;
}

static void cs_line(const char* file, int ln, char* s)
{
	char* op = next_word(&s);
	char* w  = next_word(&s);
	if (!w) { content_warn(file, ln, "'%s' needs more", op); return; }
	if (ncmds >= MAX_CS_CMDS) { content_warn(file, ln, "too many commands (max %d)", MAX_CS_CMDS); return; }
	CsCmd c = { 0 };
	bool bad;
	if (!strcasecmp(op, "say")) {
		c.op = CS_SAY;
		c.text = content_skip_ws(s);
		if (!*c.text) { content_warn(file, ln, "say needs: who text"); return; }
		if (!strcasecmp(w, "narrator")) c.speaker = NULL;
		else {
			int who = parse_who(w, &bad);
			if (who == WHO_PLAYER)  c.speaker = "You";
			else if (!bad)          c.speaker = npc_defs[who].name;
			else { if (w[0] >= 'a' && w[0] <= 'z') w[0] -= 32; c.speaker = w; }   // anyone else (Gerald...)
		}
	} else if (!strcasecmp(op, "walk") || !strcasecmp(op, "place")) {
		c.op = !strcasecmp(op, "walk") ? CS_WALK : CS_PLACE;
		c.who = parse_who(w, &bad);
		char* x = next_word(&s);
		char* y = next_word(&s);
		char* flag = next_word(&s);
		if (bad || !x || !y) { content_warn(file, ln, "%s needs: player-or-villager x y", op); return; }
		c.a = atoi(x); c.b = atoi(y);
		c.nowait = flag && !strcasecmp(flag, "nowait");
	} else if (!strcasecmp(op, "face")) {
		c.op = CS_FACE;
		c.who = parse_who(w, &bad);
		char* to = next_word(&s);
		if (bad || !to) { content_warn(file, ln, "face needs: who direction (or who to face)"); return; }
		c.a = parse_dir(to);
		c.other = -100;
		if (c.a < 0) {
			c.other = parse_who(to, &bad);
			if (bad) { content_warn(file, ln, "face: '%s' isn't a direction or someone to face", to); return; }
		}
	} else if (!strcasecmp(op, "wait")) {
		c.op = CS_WAIT;
		c.a = (int)(atof(w) * 60);
	} else if (!strcasecmp(op, "effect")) {
		c.op = CS_EFFECT;
		if      (!strcasecmp(w, "confetti"))  c.other = FX_CONFETTI;
		else if (!strcasecmp(w, "sparkle"))   c.other = FX_SPARKLE;
		else if (!strcasecmp(w, "none"))      c.other = FX_NONE;
		else if (!strcasecmp(w, "earthrise")) { content_warn(file, ln, "Earthrise is a backdrop now: backdrop earthrise"); return; }
		else { content_warn(file, ln, "effect must be confetti, sparkle or none"); return; }
	} else if (!strcasecmp(op, "backdrop")) {
		c.op = CS_BACKDROP;
		if      (!strcasecmp(w, "earthrise")) c.other = BD_EARTHRISE;
		else if (!strcasecmp(w, "eclipse"))   c.other = BD_ECLIPSE;
		else if (!strcasecmp(w, "none"))      c.other = BD_NONE;
		else { content_warn(file, ln, "backdrop must be earthrise, eclipse or none"); return; }
	} else if (!strcasecmp(op, "camera")) {
		c.op = CS_CAMERA;
		if (!strcasecmp(w, "player")) c.other = WHO_CAMERA_PLAYER;
		else {
			char* y = next_word(&s);
			if (!y) { content_warn(file, ln, "camera needs: x y  (or: camera player)"); return; }
			c.a = atoi(w); c.b = atoi(y);
		}
	} else if (!strcasecmp(op, "fade")) {
		c.op = CS_FADE;
		if      (!strcasecmp(w, "out")) c.other = 1;
		else if (!strcasecmp(w, "in"))  c.other = 0;
		else { content_warn(file, ln, "fade must be out or in"); return; }
	} else {
		content_warn(file, ln, "unknown command '%s'", op);
		return;
	}
	cs_cmds[ncmds++] = c;
	scripts[nscripts - 1].count++;
}

static void load_cutscenes(void)
{
	const char* file = "cutscenes.txt";
	char* buf = content_load_text("romfs:/cutscenes.txt");
	if (!buf) { content_warn(file, 0, "file is missing"); return; }
	char* p = buf;
	char* s;
	int ln = 0;
	while ((s = content_next_line(&p))) {
		ln++;
		s = content_skip_ws(s);
		if (!*s || *s == '#') continue;
		if (*s == '[') {
			char* close = strchr(s, ']');
			if (!close) { content_warn(file, ln, "missing ] in section name"); continue; }
			if (nscripts >= MAX_CUTSCENES) { content_warn(file, ln, "too many cutscenes (max %d)", MAX_CUTSCENES); break; }
			*close = '\0';
			scripts[nscripts++] = (typeof(scripts[0])){ content_skip_ws(s + 1), ncmds, 0 };
			continue;
		}
		if (nscripts == 0) { content_warn(file, ln, "command before the first [section]"); continue; }
		cs_line(file, ln, s);
	}
}

const CsCmd* cutscene_find(const char* name, int* count)
{
	for (int i = 0; i < nscripts; i++)
		if (!strcasecmp(scripts[i].name, name) && scripts[i].count > 0) { *count = scripts[i].count; return &cs_cmds[scripts[i].first]; }
	*count = 0;
	return NULL;
}

void festivals_load(void)
{
	content_parse_ini("festivals.txt", fest_section, fest_key);
	for (int i = 0; i < festival_count; i++) fest_check(&festivals[i]);
	load_cutscenes();
}

// ------------------------------------------------------------------------------------------------
// When festivals happen
// ------------------------------------------------------------------------------------------------
static const FestivalDef* by_hash(u32 h)
{
	for (int i = 0; i < festival_count; i++) if (festivals[i].hash == h) return &festivals[i];
	return NULL;
}

const FestivalDef* fest_def(const SaveData* st)    { return st->fest_day ? by_hash(st->fest_hash) : NULL; }
bool fest_is_today(const SaveData* st)             { return st->fest_day == st->day && fest_def(st); }
bool fest_is_tomorrow(const SaveData* st)          { return st->fest_day == st->day + 1 && fest_def(st); }
const FestivalDef* fest_last(const SaveData* st)   { return st->fest_last_day && st->fest_last_day + 1 == st->day ? by_hash(st->fest_last_hash) : NULL; }

static bool is_fest_day(u32 d) { return tuning.fest_every > 0 && d % (u32)tuning.fest_every == 0; }

static bool once_done(const SaveData* st, u32 h)
{
	for (int i = 0; i < 4; i++) if (st->fest_once[i] == h) return true;
	return false;
}

// Picking a festival for today (it wasn't picked yesterday, e.g. you only just got the farm): skip any whose finale
// is less than two hours away, so you never hear about a festival after it's over.
static bool too_late(const SaveData* st, const FestivalDef* f, u32 when)
{
	return when == st->day && f->finale < st->minutes + 120;
}

bool fest_schedule(SaveData* st)
{
	// An earlier festival is over: remember how it went (villagers talk about it the next day)
	if (st->fest_day && st->fest_day < st->day) {
		st->fest_last_hash  = st->fest_hash;
		st->fest_last_day   = st->fest_day;
		st->fest_last_flags = st->fest_flags & 0xFFFFu;   // not who has talked about it yet
		st->fest_day = st->fest_hash = st->fest_flags = st->fest_found = st->fest_entry = 0;
		st->fest_score = 0;
	}
	if (st->story < STORY_FARMING || festival_count == 0 || st->fest_day) return false;
	u32 when = is_fest_day(st->day) ? st->day : is_fest_day(st->day + 1) ? st->day + 1 : 0;
	if (!when) return false;

	// Weighted random pick; avoid repeating the last festival when there's a choice
	const FestivalDef* pick = NULL;
	for (int pass = 0; pass < 2 && !pick; pass++) {
		int total = 0;
		for (int i = 0; i < festival_count; i++) {
			const FestivalDef* f = &festivals[i];
			if (too_late(st, f, when)) continue;
			if (f->chance <= 0 || (f->once && once_done(st, f->hash)) || (pass == 0 && f->hash == st->fest_last_hash)) continue;
			total += f->chance;
		}
		if (total == 0) continue;
		int r = rand() % total;
		for (int i = 0; i < festival_count && !pick; i++) {
			const FestivalDef* f = &festivals[i];
			if (too_late(st, f, when)) continue;
			if (f->chance <= 0 || (f->once && once_done(st, f->hash)) || (pass == 0 && f->hash == st->fest_last_hash)) continue;
			if ((r -= f->chance) < 0) pick = f;
		}
	}
	if (!pick) return false;
	st->fest_day  = when;
	st->fest_hash = pick->hash;
	if (pick->once) {
		int slot = 3;
		for (int i = 0; i < 4; i++) if (!st->fest_once[i]) { slot = i; break; }
		st->fest_once[slot] = pick->hash;
	}
	return true;
}

bool fest_gate_open(const SaveData* st)
{
	const FestivalDef* f = fest_def(st);
	return f && st->fest_day == st->day && st->minutes >= f->opens;
}

bool fest_gerald_away(const SaveData* st)
{
	const FestivalDef* f = fest_def(st);
	return f && f->gerald && fest_gate_open(st);
}

// Hunt pickups: the same spots all day (they're worked out from the day number), spread over open ground in the grounds.
bool fest_hunt_spot(const SaveData* st, int i, int* tx, int* ty)
{
	static u32 cache_day, cache_hash;
	static int count;
	static u8  xs[FEST_MAX_HUNT], ys[FEST_MAX_HUNT];
	const FestivalDef* f = fest_def(st);
	if (!f || f->activity != ACT_HUNT) return false;
	if (cache_day != st->fest_day || cache_hash != st->fest_hash) {
		cache_day = st->fest_day;
		cache_hash = st->fest_hash;
		count = 0;
		int want = f->hunt_count < 1 ? 1 : f->hunt_count > FEST_MAX_HUNT ? FEST_MAX_HUNT : f->hunt_count;
		u32 seed = st->fest_day * 2654435761u ^ st->fest_hash;
		for (int tries = 0; tries < 2000 && count < want; tries++) {
			seed = seed * 1664525u + 1013904223u;
			int x = (seed >> 8) % MAP_W;
			seed = seed * 1664525u + 1013904223u;
			int y = (seed >> 8) % MAP_H;
			if (!map_in_fest_area(x, y)) continue;
			int t = map_tile_in(MAP_WORLD, x, y);
			if (t != T_GRASS && t != T_FLOWERS && t != T_SAND) continue;
			bool taken = false;
			for (int k = 0; k < count; k++) taken |= xs[k] == x && ys[k] == y;
			for (int n = 0; n < MAX_NPCS; n++) taken |= f->spot_x[n] == x && f->spot_y[n] == y;
			for (int p = 0; p < f->prop_count; p++) taken |= f->props[p].tx == x && f->props[p].ty == y;
			if (taken) continue;
			xs[count] = (u8)x;
			ys[count] = (u8)y;
			count++;
		}
	}
	if (i < 0 || i >= count) return false;
	*tx = xs[i];
	*ty = ys[i];
	return true;
}
