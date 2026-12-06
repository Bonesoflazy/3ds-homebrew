// Dream files: romfs:/dreams/<name>.txt. The format is documented at the top of romfs/dreams/garden.txt.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include <dirent.h>
#include "game.h"

void dream_warn(Dream* d, const char* fmt, ...)
{
	if (d->num_warnings >= MAX_WARNINGS) { d->more_warnings++; return; }
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(d->warnings[d->num_warnings++], WARN_LEN, fmt, ap);
	va_end(ap);
}
#define warn dream_warn

static int texture_or_warn(Dream* d, int line, const char* name, int fallback)
{
	int t = render_find_texture(name);
	if (t < 0) {
		warn(d, "line %d: no picture \"%s\"", line, name);
		return fallback;
	}
	return t;
}

// link a,b,c
static void parse_links(Dream* d, int line, TileDef* t, char* list)
{
	for (char* s = list; s && *s; ) {
		char* comma = strchr(s, ',');
		if (comma) *comma = '\0';
		if (*s) {
			if (t->num_links >= MAX_LINKS) { warn(d, "line %d: more than %d links", line, MAX_LINKS); return; }
			if (strlen(s) >= NAME_LEN) warn(d, "line %d: link name \"%s\" too long", line, s);
			else snprintf(t->links[t->num_links++], NAME_LEN, "%s", s);
		}
		s = comma ? comma + 1 : NULL;
	}
}

// tile <char> [height H] [top TEX] [side TEX] [ceiling H TEX] [object PIC] [size S] [ghost] [link a,b] [spawn]
static void parse_tile(Dream* d, int line, char* rest, bool* spawn_tile, char* spawn_ch)
{
	rest = text_skip_ws(rest);
	if (!*rest) { warn(d, "line %d: tile needs a character", line); return; }
	char ch = *rest++;
	if (ch == ' ') return;
	if (d->num_tiles >= MAX_TILES) { warn(d, "line %d: too many tiles (max %d)", line, MAX_TILES); return; }

	TileDef* t = NULL;
	for (int i = 0; i < d->num_tiles; i++) if (d->tiles[i].ch == ch) t = &d->tiles[i];
	if (t) warn(d, "line %d: tile '%c' defined twice", line, ch);
	else t = &d->tiles[d->num_tiles++];
	memset(t, 0, sizeof(*t));
	t->ch = ch;
	t->top = t->side = -1;
	t->object = -1;
	t->obj_size = 1.0f;

	text_strip_comment(rest);
	char* tok = strtok(rest, " \t");
	while (tok) {
		if (!strcmp(tok, "height") || !strcmp(tok, "size")) {
			char* v = strtok(NULL, " \t");
			float* dst = tok[0] == 'h' ? &t->height : &t->obj_size;
			if (!v || !text_float(v, dst)) warn(d, "line %d: %s needs a number", line, tok);
		} else if (!strcmp(tok, "top") || !strcmp(tok, "side") || !strcmp(tok, "object")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: %s needs a picture name", line, tok); break; }
			if (tok[0] == 't')      t->top = texture_or_warn(d, line, v, 0);
			else if (tok[0] == 's') t->side = texture_or_warn(d, line, v, 0);
			else                    t->object = texture_or_warn(d, line, v, -1);
		} else if (!strcmp(tok, "ceiling")) {
			char* h = strtok(NULL, " \t");
			char* v = strtok(NULL, " \t");
			if (!h || !v || !text_float(h, &t->ceiling)) { warn(d, "line %d: ceiling needs a height and a texture", line); break; }
			t->has_ceiling = true;
			t->ceil_tex = texture_or_warn(d, line, v, 0);
		} else if (!strcmp(tok, "link")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: link needs dream names (like garden,pier)", line); break; }
			parse_links(d, line, t, v);
		} else if (!strcmp(tok, "ghost")) {
			t->ghost = true;
		} else if (!strcmp(tok, "spawn")) {
			*spawn_tile = true;
			*spawn_ch = ch;
		} else {
			warn(d, "line %d: unknown word \"%s\"", line, tok);
		}
		tok = strtok(NULL, " \t");
	}
	if (t->top < 0) {
		if (t->side >= 0) t->top = t->side;
		else { warn(d, "line %d: tile '%c' has no top texture", line, ch); t->top = 0; }
	}
	if (t->side < 0) t->side = t->top;
	if (t->has_ceiling && t->ceiling < t->height + 0.5f)
		warn(d, "line %d: tile '%c' ceiling is below its floor", line, ch);
	if (t->obj_size <= 0.0f) { warn(d, "line %d: size must be above 0", line); t->obj_size = 1.0f; }
}

static void parse_setting(Dream* d, int line, char* key, char* val)
{
	if (!strcmp(key, "name")) {
		snprintf(d->name, sizeof(d->name), "%s", val);
	} else if (!strcmp(key, "sky")) {
		if (!text_hex(val, &d->sky)) warn(d, "line %d: sky must be 6 hex digits (like 3A2550)", line);
	} else if (!strcmp(key, "light")) {
		if (!text_hex(val, &d->light)) warn(d, "line %d: light must be 6 hex digits (like FFFFFF)", line);
	} else if (!strcmp(key, "fog")) {
		float a, b;
		if (!text_two_floats(val, &a, &b) || b <= a || a < 0)
			warn(d, "line %d: fog needs two numbers, start then end (like 4 14)", line);
		else { d->fog_start = a; d->fog_end = b; }
	} else if (!strcmp(key, "mood")) {
		float a, b;
		if (!text_two_floats(val, &a, &b) || fabsf(a) > MOOD_MAX || fabsf(b) > MOOD_MAX)
			warn(d, "line %d: mood needs two numbers from -10 to 10 (calm, bright)", line);
		else { d->mood_calm = a; d->mood_bright = b; }
	} else if (!strcmp(key, "edges")) {
		if (!strcmp(val, "fall")) d->fall_edges = true;
		else if (!strcmp(val, "solid")) d->fall_edges = false;
		else warn(d, "line %d: edges must be solid or fall", line);
	} else if (!strcmp(key, "facing")) {
		static const char* dirs[] = { "north", "east", "south", "west" };
		int i;
		for (i = 0; i < 4; i++) if (!strcmp(val, dirs[i])) break;
		if (i == 4) warn(d, "line %d: facing must be north, east, south or west", line);
		else d->spawn_yaw = i * (float)M_PI / 2;
	} else {
		warn(d, "line %d: unknown setting \"%s\"", line, key);
	}
}

static void place_objects(Dream* d)
{
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			u8 ti = d->cells[z][x];
			if (ti == NO_TILE || d->tiles[ti].object < 0) continue;
			if (d->num_objects >= MAX_OBJECTS) { warn(d, "more than %d objects; the rest are left out", MAX_OBJECTS); return; }
			const TileDef* t = &d->tiles[ti];
			int pw, ph;
			render_texture_size(t->object, &pw, &ph);
			Object* o = &d->objects[d->num_objects++];
			o->x = x + 0.5f;
			o->z = z + 0.5f;
			o->y = t->height;
			o->w = pw / PIXELS_PER_TILE * t->obj_size;
			o->h = ph / PIXELS_PER_TILE * t->obj_size;
			o->r = fminf(fmaxf(o->w * 0.35f, 0.12f), 0.45f);
			o->tex = t->object;
			o->tile = ti;
		}
}

bool dream_load(Dream* d, const char* file, char* err, size_t errlen)
{
	memset(d, 0, sizeof(*d));
	snprintf(d->file, sizeof(d->file), "%s", file);
	snprintf(d->name, sizeof(d->name), "Somewhere");
	d->sky = 0x3A2550;
	d->light = 0xFFFFFF;
	d->fog_start = 4.0f;
	d->fog_end = 14.0f;
	memset(d->cells, NO_TILE, sizeof(d->cells));

	char path[64];
	snprintf(path, sizeof(path), "romfs:/dreams/%s.txt", file);
	char* text = text_read(path);
	if (!text) { snprintf(err, errlen, "Can't open %s", path); return false; }

	char* p = text;
	if ((u8)p[0] == 0xEF && (u8)p[1] == 0xBB && (u8)p[2] == 0xBF) p += 3;   // UTF-8 BOM from Windows editors

	// The grid is kept as raw rows and read after every tile is known.
	char* rows[MAP_MAX_H];
	int   row_line[MAP_MAX_H];
	int   nrows = 0;
	bool  in_map = false, map_seen = false;
	bool  spawn_tile = false;
	char  spawn_ch = 0;

	int line = 0;
	while (*p) {
		char* s = p;
		char* nl = strchr(p, '\n');
		if (nl) { *nl = '\0'; p = nl + 1; } else p += strlen(p);
		line++;
		text_trim_end(s);

		if (in_map) {
			if (!strcmp(text_skip_ws(s), "end")) { in_map = false; continue; }
			if (nrows >= MAP_MAX_H) { if (nrows == MAP_MAX_H) warn(d, "line %d: map is taller than %d rows", line, MAP_MAX_H); nrows++; continue; }
			rows[nrows] = s;
			row_line[nrows] = line;
			nrows++;
			continue;
		}

		char* t = text_skip_ws(s);
		if (!*t || *t == '#') continue;
		if (!strncmp(t, "tile", 4) && (t[4] == ' ' || t[4] == '\t')) { parse_tile(d, line, t + 5, &spawn_tile, &spawn_ch); continue; }
		text_strip_comment(t);
		if (!strcmp(t, "map:") || !strcmp(t, "map")) { in_map = true; map_seen = true; continue; }

		char* eq = strchr(t, '=');
		if (!eq) { warn(d, "line %d: not understood", line); continue; }
		*eq = '\0';
		text_trim_end(t);
		parse_setting(d, line, t, text_skip_ws(eq + 1));
	}
	if (nrows > MAP_MAX_H) nrows = MAP_MAX_H;

	if (!map_seen || nrows == 0) {
		free(text);
		snprintf(err, errlen, "%s has no map (a line \"map:\" followed by rows of tiles)", path);
		return false;
	}

	// Fill the grid.
	d->h = nrows;
	d->w = 0;
	char bad[MAX_TILES] = { 0 };
	int nbad = 0;
	for (int z = 0; z < nrows; z++) {
		int len = (int)strlen(rows[z]);
		if (len > MAP_MAX_W) { warn(d, "line %d: row is wider than %d", row_line[z], MAP_MAX_W); len = MAP_MAX_W; }
		if (len > d->w) d->w = len;
		for (int x = 0; x < len; x++) {
			char c = rows[z][x];
			if (c == ' ' || c == '\t') continue;
			int i;
			for (i = 0; i < d->num_tiles; i++) if (d->tiles[i].ch == c) break;
			if (i == d->num_tiles) {
				if (!memchr(bad, c, nbad) && nbad < MAX_TILES) {
					bad[nbad++] = c;
					warn(d, "line %d: no tile defined for '%c'", row_line[z], c);
				}
				continue;
			}
			d->cells[z][x] = (u8)i;
			if (spawn_tile && c == spawn_ch && d->num_spawns < MAX_SPAWNS) {
				d->spawns[d->num_spawns][0] = (u8)x;
				d->spawns[d->num_spawns][1] = (u8)z;
				d->num_spawns++;
			}
		}
	}
	free(text);

	if (d->num_spawns == 0) {
		warn(d, "no spawn: add \"spawn\" to a tile line");
		for (int z = 0; z < d->h && !d->num_spawns; z++)
			for (int x = 0; x < d->w && !d->num_spawns; x++)
				if (d->cells[z][x] != NO_TILE) { d->spawns[0][0] = (u8)x; d->spawns[0][1] = (u8)z; d->num_spawns = 1; }
	}

	place_objects(d);

	d->min_h = 1e9f; d->max_h = -1e9f;
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++)
			if (d->cells[z][x] != NO_TILE) {
				float h = d->tiles[d->cells[z][x]].height;
				if (h < d->min_h) d->min_h = h;
				if (h > d->max_h) d->max_h = h;
			}
	if (d->min_h > d->max_h) d->min_h = d->max_h = 0.0f;
	d->bottom = d->min_h - 2.0f;
	return true;
}

const TileDef* dream_tile(const Dream* d, int cx, int cz)
{
	if (cx < 0 || cz < 0 || cx >= d->w || cz >= d->h) return NULL;
	u8 i = d->cells[cz][cx];
	return i == NO_TILE ? NULL : &d->tiles[i];
}

int dream_list(char names[][NAME_LEN], int max)
{
	int n = 0;
	DIR* dir = opendir("romfs:/dreams");
	if (!dir) return 0;
	struct dirent* e;
	while ((e = readdir(dir)) && n < max) {
		size_t len = strlen(e->d_name);
		if (len < 5 || len - 4 >= NAME_LEN || strcmp(e->d_name + len - 4, ".txt")) continue;
		memcpy(names[n], e->d_name, len - 4);
		names[n][len - 4] = '\0';
		n++;
	}
	closedir(dir);
	return n;
}
