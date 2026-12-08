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

// frames a,b,c / object_frames a,b,c: picture names
static void parse_pictures(Dream* d, int line, const char* word, char* list, int* out, int* n)
{
	for (char* s = list; s && *s; ) {
		char* comma = strchr(s, ',');
		if (comma) *comma = '\0';
		if (*s) {
			if (*n >= MAX_FRAMES) { warn(d, "line %d: %s: more than %d pictures", line, word, MAX_FRAMES); return; }
			int tex = texture_or_warn(d, line, s, -1);
			if (tex >= 0) out[(*n)++] = tex;
		}
		s = comma ? comma + 1 : NULL;
	}
}

static bool power_of_two(int n) { return n >= 8 && (n & (n - 1)) == 0; }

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

// steps a,b,c (sounds in romfs/audio/steps/) or steps none
static void parse_steps(Dream* d, int line, TileDef* t, const char* list)
{
	if (strlen(list) >= STEPS_LEN) { warn(d, "line %d: steps list too long", line); return; }
	snprintf(t->steps, STEPS_LEN, "%s", list);
	if (!strcmp(list, "none")) return;
	char buf[STEPS_LEN];
	snprintf(buf, sizeof(buf), "%s", list);
	for (char* s = buf; s && *s; ) {
		char* comma = strchr(s, ',');
		if (comma) *comma = '\0';
		if (*s && !audio_sound_exists("steps", s)) warn(d, "line %d: no sound \"%s\" in audio/steps", line, s);
		s = comma ? comma + 1 : NULL;
	}
}

// music = NAME [VOLUME] / ambient = NAME [VOLUME] (romfs/audio/music or ambient/NAME.wav; none = silence)
static void parse_sound(Dream* d, int line, const char* key, char* val, char* name, float* vol)
{
	char* n = strtok(val, " \t");
	char* v = strtok(NULL, " \t");
	*vol = 1.0f;
	name[0] = '\0';
	if (!n || (v && (!text_float(v, vol) || *vol < 0.0f || *vol > 1.0f))) {
		warn(d, "line %d: %s needs a sound name, then a volume from 0 to 1 (like song 0.8)", line, key);
		*vol = 1.0f;
		return;
	}
	if (!strcmp(n, "none")) return;
	if (strlen(n) >= SOUND_NAME_LEN) { warn(d, "line %d: %s name too long", line, key); return; }
	if (!audio_sound_exists(key, n)) { warn(d, "line %d: no sound \"%s\" in audio/%s", line, n, key); return; }
	snprintf(name, SOUND_NAME_LEN, "%s", n);
}

// The last tile kinds marked spawn / start (0 = none yet), while a file is read.
typedef struct { char spawn, start; } Marks;

// tile <char> [height H] [top TEX] [side TEX] [ceiling H TEX] [object PIC] [size S] [ghost] [link a,b] [spawn] [start]
//      [frames a,b] [fps N] [scroll X Y] [object_frames a,b] [bob A] [hover H] [pulse A] [shy D]
//      [wall_bob A] [wall_hover H] [wall_pulse A] [wall_shy D] [wall_fade A S] [glow N] [steps a,b|none]
//      [caption_range D] [chat_range D] [chat_auto] [chat_name NAME]
static void parse_tile(Dream* d, int line, char* rest, Marks* marks)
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
	t->fps = 4.0f;

	text_strip_comment(rest);
	char* tok = strtok(rest, " \t");
	while (tok) {
		if (!strcmp(tok, "height") || !strcmp(tok, "size") || !strcmp(tok, "fps") || !strcmp(tok, "bob") ||
		    !strcmp(tok, "hover") || !strcmp(tok, "pulse") || !strcmp(tok, "shy") || !strcmp(tok, "caption_range") ||
		    !strcmp(tok, "chat_range") ||
		    !strcmp(tok, "wall_bob") || !strcmp(tok, "wall_hover") || !strcmp(tok, "wall_pulse") || !strcmp(tok, "wall_shy")) {
			char* v = strtok(NULL, " \t");
			float* dst = !strcmp(tok, "height") ? &t->height : !strcmp(tok, "size") ? &t->obj_size :
			             !strcmp(tok, "fps") ? &t->fps : !strcmp(tok, "bob") ? &t->bob :
			             !strcmp(tok, "hover") ? &t->hover : !strcmp(tok, "pulse") ? &t->pulse :
			             !strcmp(tok, "shy") ? &t->shy : !strcmp(tok, "wall_bob") ? &t->wall_bob :
			             !strcmp(tok, "wall_hover") ? &t->wall_hover : !strcmp(tok, "wall_pulse") ? &t->wall_pulse :
			             !strcmp(tok, "wall_shy") ? &t->wall_shy : !strcmp(tok, "chat_range") ? &t->chat_range :
			             &t->caption_range;
			if (!v || !text_float(v, dst)) warn(d, "line %d: %s needs a number", line, tok);
		} else if (!strcmp(tok, "glow")) {
			char* v = strtok(NULL, " \t");
			float g;
			if (!v || !text_float(v, &g) || g < 0.0f || g > MAX_GLOW) warn(d, "line %d: glow needs a light level from 1 to %d", line, MAX_GLOW);
			else t->glow = (int)(g + 0.5f);
		} else if (!strcmp(tok, "wall_fade")) {
			char* a = strtok(NULL, " \t");
			char* b = strtok(NULL, " \t");
			if (!a || !b || !text_float(a, &t->wall_fade) || !text_float(b, &t->wall_fade_period)) {
				warn(d, "line %d: wall_fade needs how much (0 to 1), then seconds (like 0.8 4)", line);
				t->wall_fade = 0.0f;
			}
		} else if (!strcmp(tok, "frames") || !strcmp(tok, "object_frames")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: %s needs picture names (like water2,water3)", line, tok); break; }
			if (tok[0] == 'f') parse_pictures(d, line, tok, v, t->frames, &t->num_frames);
			else               parse_pictures(d, line, tok, v, t->obj_frames, &t->num_obj_frames);
		} else if (!strcmp(tok, "scroll")) {
			char* a = strtok(NULL, " \t");
			char* b = strtok(NULL, " \t");
			if (!a || !b || !text_float(a, &t->scroll[0]) || !text_float(b, &t->scroll[1]))
				warn(d, "line %d: scroll needs two numbers, right then down (like 0.2 0)", line);
			else t->has_scroll = true;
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
		} else if (!strcmp(tok, "steps")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: steps needs sound names (like grass1,grass2) or none", line); break; }
			parse_steps(d, line, t, v);
		} else if (!strcmp(tok, "ghost")) {
			t->ghost = true;
		} else if (!strcmp(tok, "chat_auto")) {
			t->chat_auto = true;
		} else if (!strcmp(tok, "chat_name")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: chat_name needs a name (use _ for spaces, like Tall_Man)", line); break; }
			if (strlen(v) >= CHAT_NAME_LEN) warn(d, "line %d: chat_name longer than %d letters; cut short", line, CHAT_NAME_LEN - 1);
			snprintf(t->chat_name, CHAT_NAME_LEN, "%s", v);
			for (char* c = t->chat_name; *c; c++) if (*c == '_') *c = ' ';
		} else if (!strcmp(tok, "spawn")) {
			marks->spawn = ch;
		} else if (!strcmp(tok, "start")) {
			marks->start = ch;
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
		warn(d, "line %d: tile '%c' ceiling %.2f is too low: a ceiling goes at least 0.5 above the tile's own "
		        "height (%.2f)", line, ch, t->ceiling, t->height);
	if (t->obj_size <= 0.0f) { warn(d, "line %d: size must be above 0", line); t->obj_size = 1.0f; }
	if (t->fps <= 0.0f) { warn(d, "line %d: fps must be above 0", line); t->fps = 4.0f; }
	if (t->pulse < 0.0f || t->pulse > 1.0f) { warn(d, "line %d: pulse must be 0 to 1", line); t->pulse = 0.0f; }
	if (t->shy < 0.0f) { warn(d, "line %d: shy must be 0 or more", line); t->shy = 0.0f; }
	if (t->caption_range < 0.0f) { warn(d, "line %d: caption_range must be 0 or more", line); t->caption_range = 0.0f; }
	if (t->chat_range < 0.0f) { warn(d, "line %d: chat_range must be 0 or more", line); t->chat_range = 0.0f; }
	if ((t->bob || t->hover || t->pulse || t->shy || t->num_obj_frames) && t->object < 0)
		warn(d, "line %d: tile '%c' has bob/hover/pulse/shy/object_frames but no object", line, ch);
	if (t->wall_pulse < 0.0f || t->wall_pulse > 1.0f) { warn(d, "line %d: wall_pulse must be 0 to 1", line); t->wall_pulse = 0.0f; }
	if (t->wall_shy < 0.0f) { warn(d, "line %d: wall_shy must be 0 or more", line); t->wall_shy = 0.0f; }
	if (t->wall_fade < 0.0f || t->wall_fade > 1.0f) { warn(d, "line %d: wall_fade must be 0 to 1", line); t->wall_fade = 0.0f; }
	if (t->wall_fade > 0.0f && t->wall_fade_period < 0.5f) {
		warn(d, "line %d: wall_fade's seconds must be 0.5 or more", line);
		t->wall_fade_period = 0.5f;
	}
	int tw, th, fw, fh;
	render_texture_size(t->top, &tw, &th);
	for (int i = 0; i < t->num_frames; i++) {   // frames swap the picture in place, so they must be the same size
		render_texture_size(t->frames[i], &fw, &fh);
		if (fw != tw || fh != th) {
			warn(d, "line %d: frames must be the same size as the top picture (%dx%d)", line, tw, th);
			t->num_frames = 0;
			break;
		}
	}
	if (t->has_scroll) {
		if (t->num_frames) { warn(d, "line %d: a tile can't have both frames and scroll; frames left out", line); t->num_frames = 0; }
		if (!power_of_two(tw) || !power_of_two(th)) {
			warn(d, "line %d: scroll needs a top picture 8, 16, 32... pixels on each side", line);
			t->has_scroll = false;
		}
	}
}

// caption <ch> words...: the words float above every cell of that tile kind.
static void parse_caption(Dream* d, int line, char* rest)
{
	rest = text_skip_ws(rest);
	if (!*rest || *rest == ' ') { warn(d, "line %d: caption needs a tile character and words", line); return; }
	char ch = *rest++;
	char* words = text_skip_ws(rest);
	text_strip_comment(words);
	text_trim_end(words);
	if (!*words) { warn(d, "line %d: caption needs words after the tile character", line); return; }
	for (int i = 0; i < d->num_captions; i++)
		if (d->captions[i].ch == ch) { warn(d, "line %d: tile '%c' has two captions", line, ch); return; }
	if (d->num_captions >= MAX_CAPTIONS) { warn(d, "line %d: more than %d captions", line, MAX_CAPTIONS); return; }
	if (strlen(words) >= CAPTION_LEN) warn(d, "line %d: caption longer than %d letters; cut short", line, CAPTION_LEN - 1);
	Caption* c = &d->captions[d->num_captions++];
	c->ch = ch;
	snprintf(c->text, CAPTION_LEN, "%s", words);
}

// chat <ch> page one | page two ...: the words in the box when you talk to that tile kind (A). Each | starts a new
// page; a page too long for the box goes on over more pages by itself.
static void parse_chat(Dream* d, int line, char* rest)
{
	rest = text_skip_ws(rest);
	if (!*rest || *rest == ' ') { warn(d, "line %d: chat needs a tile character and words", line); return; }
	char ch = *rest++;
	char* words = text_skip_ws(rest);
	text_strip_comment(words);
	text_trim_end(words);
	if (!*words) { warn(d, "line %d: chat needs words after the tile character", line); return; }
	for (int i = 0; i < d->num_chats; i++)
		if (d->chats[i].ch == ch) { warn(d, "line %d: tile '%c' has two chat lines (put | between pages)", line, ch); return; }
	if (d->num_chats >= MAX_CHATS) { warn(d, "line %d: more than %d chat lines", line, MAX_CHATS); return; }
	if (strlen(words) >= CHAT_LEN) warn(d, "line %d: chat longer than %d letters; cut short", line, CHAT_LEN - 1);
	Chat* c = &d->chats[d->num_chats++];
	c->ch = ch;
	snprintf(c->text, CHAT_LEN, "%s", words);
}

static void parse_setting(Dream* d, int line, char* key, char* val)
{
	if (!strcmp(key, "name")) {
		snprintf(d->name, sizeof(d->name), "%s", val);
	} else if (!strcmp(key, "sky")) {
		if (!text_hex(val, &d->sky)) warn(d, "line %d: sky must be 6 hex digits (like 3A2550)", line);
	} else if (!strcmp(key, "sky_top")) {
		if (text_hex(val, &d->sky_top)) d->has_sky_top = true;
		else warn(d, "line %d: sky_top must be 6 hex digits (like 1A1030)", line);
	} else if (!strcmp(key, "sky_picture")) {
		char* name = strtok(val, " \t");
		char* rep = strtok(NULL, " \t");
		float r = 4.0f;
		if (!name || (rep && (!text_float(rep, &r) || r < 1.0f || r > 8.0f)))
			warn(d, "line %d: sky_picture needs a picture name, then how many times around (1 to 8)", line);
		else { d->sky_pic = texture_or_warn(d, line, name, -1); d->sky_repeat = (int)(r + 0.5f); }
	} else if (!strcmp(key, "breathe")) {
		float a, b;
		if (!text_two_floats(val, &a, &b) || a < 0 || a > 0.8f || b < 0.5f)
			warn(d, "line %d: breathe needs how much (0 to 0.8), then seconds per breath (like 0.3 6)", line);
		else { d->breathe = a; d->breathe_period = b; }
	} else if (!strcmp(key, "light")) {
		if (!text_hex(val, &d->light)) warn(d, "line %d: light must be 6 hex digits (like FFFFFF)", line);
	} else if (!strcmp(key, "darkness")) {
		float a;
		if (!text_float(val, &a) || a < 0.0f || a > 1.0f) warn(d, "line %d: darkness must be 0 to 1 (like 0.6)", line);
		else d->darkness = a;
	} else if (!strcmp(key, "music")) {
		parse_sound(d, line, "music", val, d->music, &d->music_vol);
	} else if (!strcmp(key, "ambient")) {
		parse_sound(d, line, "ambient", val, d->ambient, &d->ambient_vol);
	} else if (!strcmp(key, "lamp_colour")) {
		if (!text_hex(val, &d->lamp_colour)) warn(d, "line %d: lamp_colour must be 6 hex digits (like FFE0B0)", line);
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
	int fx = 0;
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++)
			if (d->cells[z][x] != NO_TILE && tile_has_fx(&d->tiles[d->cells[z][x]]) && ++fx == MAX_FX_CELLS + 1)
				warn(d, "more than %d cells with wall effects; the rest stay still", MAX_FX_CELLS);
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

// Each cell of a captioned tile kind gets a spot: above its object (with hover), or a tile above its floor.
static void place_captions(Dream* d)
{
	for (int i = 0; i < d->num_captions; i++) {
		int ti = -1;
		for (int k = 0; k < d->num_tiles; k++) if (d->tiles[k].ch == d->captions[i].ch) ti = k;
		if (ti < 0) { warn(d, "caption for '%c', but there's no tile '%c'", d->captions[i].ch, d->captions[i].ch); continue; }
		const TileDef* t = &d->tiles[ti];
		float above = 1.0f;
		if (t->object >= 0) {
			int pw, ph;
			render_texture_size(t->object, &pw, &ph);
			above = ph / PIXELS_PER_TILE * t->obj_size + t->hover + t->bob + 0.25f;
		}
		for (int z = 0; z < d->h; z++)
			for (int x = 0; x < d->w; x++) {
				if (d->cells[z][x] != ti) continue;
				if (d->num_spots >= MAX_CAPTION_SPOTS) { warn(d, "more than %d captioned cells; the rest are left out", MAX_CAPTION_SPOTS); return; }
				CaptionSpot* s = &d->spots[d->num_spots++];
				s->x = x + 0.5f;
				s->z = z + 0.5f;
				s->y = t->height + above + t->wall_hover + fabsf(t->wall_bob);   // over a raised or bobbing tile too
				s->caption = (u8)i;
				s->range = t->caption_range;
			}
	}
}

// Each cell of a tile kind with a chat line is a place you can talk.
static void place_chats(Dream* d)
{
	for (int i = 0; i < d->num_chats; i++) {
		int ti = -1;
		for (int k = 0; k < d->num_tiles; k++) if (d->tiles[k].ch == d->chats[i].ch) ti = k;
		if (ti < 0) { warn(d, "chat for '%c', but there's no tile '%c'", d->chats[i].ch, d->chats[i].ch); continue; }
		for (int z = 0; z < d->h; z++)
			for (int x = 0; x < d->w; x++) {
				if (d->cells[z][x] != ti) continue;
				if (d->num_chat_spots >= MAX_CHAT_SPOTS) { warn(d, "more than %d cells to talk to; the rest are left out", MAX_CHAT_SPOTS); return; }
				ChatSpot* s = &d->chat_spots[d->num_chat_spots++];
				s->x = x + 0.5f;
				s->z = z + 0.5f;
				s->chat = (u8)i;
				s->tile = (u8)ti;
			}
	}
}

bool dream_load(Dream* d, const char* file, char* err, size_t errlen)
{
	memset(d, 0, sizeof(*d));
	snprintf(d->file, sizeof(d->file), "%s", file);
	snprintf(d->name, sizeof(d->name), "Somewhere");
	d->sky = 0x3A2550;
	d->light = 0xFFFFFF;
	d->lamp_colour = 0xFFFFFF;
	d->sky_pic = -1;
	d->sky_repeat = 4;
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
	Marks marks = { 0, 0 };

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
		if (!strncmp(t, "tile", 4) && (t[4] == ' ' || t[4] == '\t')) { parse_tile(d, line, t + 5, &marks); continue; }
		if (!strncmp(t, "caption", 7) && (t[7] == ' ' || t[7] == '\t')) { parse_caption(d, line, t + 8); continue; }
		if (!strncmp(t, "chat", 4) && (t[4] == ' ' || t[4] == '\t')) { parse_chat(d, line, t + 5); continue; }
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
			if (marks.spawn && c == marks.spawn && d->num_spawns < MAX_SPAWNS) {
				d->spawns[d->num_spawns][0] = (u8)x;
				d->spawns[d->num_spawns][1] = (u8)z;
				d->num_spawns++;
			}
			if (marks.start && c == marks.start && d->num_starts < MAX_SPAWNS) {
				d->starts[d->num_starts][0] = (u8)x;
				d->starts[d->num_starts][1] = (u8)z;
				d->num_starts++;
			}
		}
	}
	free(text);

	if (d->num_spawns == 0 && d->num_starts > 0) {   // only start tiles: arriving through a link uses them too
		memcpy(d->spawns, d->starts, sizeof(d->starts));
		d->num_spawns = d->num_starts;
	}
	if (d->num_spawns == 0) {
		warn(d, "no spawn: add \"spawn\" to a tile line");
		for (int z = 0; z < d->h && !d->num_spawns; z++)
			for (int x = 0; x < d->w && !d->num_spawns; x++)
				if (d->cells[z][x] != NO_TILE) { d->spawns[0][0] = (u8)x; d->spawns[0][1] = (u8)z; d->num_spawns = 1; }
	}

	place_objects(d);
	place_captions(d);
	place_chats(d);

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
