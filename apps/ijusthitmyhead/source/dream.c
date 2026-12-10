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
	char msg[192];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	// A warning the dream file dismisses ("ignore <text>", from the Dream Maker) is dropped; its text leaves out
	// the "line N: " in front, since line numbers move when the file is edited.
	const char* bare = msg;
	if (!strncmp(msg, "line ", 5)) {
		const char* c = msg + 5;
		while (isdigit((unsigned char)*c)) c++;
		if (c > msg + 5 && c[0] == ':' && c[1] == ' ') bare = c + 2;
	}
	for (int i = 0; i < d->num_ignores; i++) if (!strcmp(d->ignores[i], bare)) return;
	if (d->num_warnings >= MAX_WARNINGS) { d->more_warnings++; return; }
	size_t n = strlen(msg);                    // cut to fit, as before
	if (n >= WARN_LEN) n = WARN_LEN - 1;
	memcpy(d->warnings[d->num_warnings], msg, n);
	d->warnings[d->num_warnings++][n] = '\0';
}

// Reads every "ignore <warning>" line first, so a warning is dismissed wherever its line is in the file.
static void read_ignores(Dream* d, const char* p)
{
	while (*p) {
		const char* e = strchr(p, '\n');
		size_t len = e ? (size_t)(e - p) : strlen(p);
		const char* t = p;
		while (t < p + len && (*t == ' ' || *t == '\t')) t++;
		if (p + len - t > 7 && !strncmp(t, "ignore", 6) && (t[6] == ' ' || t[6] == '\t') && d->num_ignores < MAX_IGNORES) {
			char buf[IGNORE_LEN];
			size_t n = (size_t)(p + len - (t + 7));
			if (n >= sizeof(buf)) n = sizeof(buf) - 1;
			memcpy(buf, t + 7, n);
			buf[n] = '\0';
			text_strip_comment(buf);
			text_trim_end(buf);
			char* w = text_skip_ws(buf);
			if (*w) snprintf(d->ignores[d->num_ignores++], IGNORE_LEN, "%s", w);
		}
		p += len;
		if (*p) p++;
	}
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

// Adds a sprite sheet's frames after its first (render_sheet_frames) to a frames list, at its end or at its front.
// false (with a warning) if the list would be longer than MAX_FRAMES.
static bool add_sheet(Dream* d, int line, const char* word, int tex, int* out, int* n, bool front)
{
	int more[MAX_FRAMES];
	int m = render_sheet_frames(tex, more, MAX_FRAMES);
	if (!m) return true;
	if (*n + m > MAX_FRAMES) { warn(d, "line %d: %s: more than %d pictures", line, word, MAX_FRAMES); return false; }
	if (front) {
		memmove(out + m, out, (size_t)*n * sizeof(int));
		memcpy(out, more, (size_t)m * sizeof(int));
	} else memcpy(out + *n, more, (size_t)m * sizeof(int));
	*n += m;
	return true;
}

// frames a,b,c / object_frames a,b,c: picture names (a sprite sheet adds all its frames)
static void parse_pictures(Dream* d, int line, const char* word, char* list, int* out, int* n)
{
	for (char* s = list; s && *s; ) {
		char* comma = strchr(s, ',');
		if (comma) *comma = '\0';
		if (*s) {
			if (*n >= MAX_FRAMES) { warn(d, "line %d: %s: more than %d pictures", line, word, MAX_FRAMES); return; }
			int tex = texture_or_warn(d, line, s, -1);
			if (tex >= 0) {
				out[(*n)++] = tex;
				if (!add_sheet(d, line, word, tex, out, n, false)) return;
			}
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
// A clip's place in d->videos (added the first time; -1 with a warning if it's missing or there are too many).
static int video_index(Dream* d, int line, const char* name)
{
	for (int i = 0; i < d->num_videos; i++) if (!strcmp(d->videos[i], name)) return i;
	if (strlen(name) >= VIDEO_NAME_LEN || !video_exists(name)) { warn(d, "line %d: no clip \"%s\" in video/", line, name); return -1; }
	if (d->num_videos >= MAX_DREAM_VIDEOS) { warn(d, "line %d: more than %d clips in one dream", line, MAX_DREAM_VIDEOS); return -1; }
	snprintf(d->videos[d->num_videos], VIDEO_NAME_LEN, "%s", name);
	return d->num_videos++;
}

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
	t->video = -1;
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
		} else if (!strcmp(tok, "video")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: video needs a clip's name", line); break; }
			t->video = video_index(d, line, v);
		} else if (!strcmp(tok, "ghost")) {
			t->ghost = true;
		} else if (!strcmp(tok, "random_frames")) {
			t->random_frames = true;
		} else if (!strcmp(tok, "walk_through")) {
			t->walk_through = true;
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
	// Sprite sheets (pictures named like flower_x4) play their frames by themselves, at fps: the top's before any
	// frames list, the object's before object_frames, and a side picture that isn't the top on its own.
	int sheet[MAX_FRAMES];
	int nsheet = render_sheet_frames(t->top, sheet, MAX_FRAMES);
	if (nsheet) {
		// A sliding sheet (the user's binary_x2, 2026-12-09) plays its frames as pictures of their own, each
		// repeating (render.c load_scroll_texture cuts them), so they don't go in the frames list.
		if (t->has_scroll) t->scroll_sheet = (u8)nsheet;
		else add_sheet(d, line, "frames", t->top, t->frames, &t->num_frames, true);
	}
	if (t->object >= 0) add_sheet(d, line, "object_frames", t->object, t->obj_frames, &t->num_obj_frames, true);
	if (t->side != t->top) add_sheet(d, line, "side", t->side, t->side_frames, &t->num_side_frames, false);
	if (t->has_ceiling && t->ceiling < t->height + 0.5f)
		warn(d, "line %d: tile '%c' ceiling %g is too low: a ceiling goes at least 0.5 above the tile's own "
		        "height (%g)", line, ch, (double)t->ceiling, (double)t->height);   // %g: as the Dream Maker writes them
	if (t->obj_size <= 0.0f) { warn(d, "line %d: size must be above 0", line); t->obj_size = 1.0f; }
	if (t->fps <= 0.0f) { warn(d, "line %d: fps must be above 0", line); t->fps = 4.0f; }
	if (t->pulse < 0.0f || t->pulse > 1.0f) { warn(d, "line %d: pulse must be 0 to 1", line); t->pulse = 0.0f; }
	if (t->shy < 0.0f) { warn(d, "line %d: shy must be 0 or more", line); t->shy = 0.0f; }
	if (t->caption_range < 0.0f) { warn(d, "line %d: caption_range must be 0 or more", line); t->caption_range = 0.0f; }
	if (t->chat_range < 0.0f) { warn(d, "line %d: chat_range must be 0 or more", line); t->chat_range = 0.0f; }
	if ((t->bob || t->hover || t->pulse || t->shy || t->num_obj_frames) && t->object < 0 && t->video < 0)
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

// thing NAME [picture PIC | model NAME] [size S] [ghost] [face] [link a,b] [move ...] [speed V] [hover H] [bob A]
//            [pulse A] [shy D] [spin DEG] [fps N]
// A thing (the user's request, 2026-12-08): defined once, put down any number of times by "place" lines. Models are
// only named here; dream_load reads them after the whole file (model_load's strtok would cut this line's).
static void parse_thing(Dream* d, int line, char* rest)
{
	text_strip_comment(rest);
	char* name = strtok(rest, " \t");
	if (!name) { warn(d, "line %d: thing needs a name", line); return; }
	for (int i = 0; i < d->num_thing_defs; i++)
		if (!strcmp(d->thing_defs[i].name, name)) { warn(d, "line %d: thing \"%s\" is defined twice", line, name); return; }
	if (d->num_thing_defs >= MAX_THING_DEFS) { warn(d, "line %d: more than %d things", line, MAX_THING_DEFS); return; }
	if (strlen(name) >= NAME_LEN) { warn(d, "line %d: thing name \"%s\" too long", line, name); return; }
	ThingDef* t = &d->thing_defs[d->num_thing_defs];
	memset(t, 0, sizeof(*t));
	snprintf(t->name, NAME_LEN, "%s", name);
	t->pic = t->model = t->video = -1;
	t->size = 1.0f;
	t->speed = 1.0f;
	t->fps = 4.0f;
	bool named = false;   // a picture or model word with a name (a missing one has already been warned about)
	for (char* tok = strtok(NULL, " \t"); tok; tok = strtok(NULL, " \t")) {
		float* num = NULL;
		if (!strcmp(tok, "size")) num = &t->size;
		else if (!strcmp(tok, "speed")) num = &t->speed;
		else if (!strcmp(tok, "hover")) num = &t->hover;
		else if (!strcmp(tok, "bob")) num = &t->bob;
		else if (!strcmp(tok, "pulse")) num = &t->pulse;
		else if (!strcmp(tok, "shy")) num = &t->shy;
		else if (!strcmp(tok, "spin")) num = &t->spin;
		else if (!strcmp(tok, "fps")) num = &t->fps;
		if (num) {
			char* v = strtok(NULL, " \t");
			if (!v || !text_float(v, num)) warn(d, "line %d: %s needs a number", line, tok);
		} else if (!strcmp(tok, "ghost")) t->ghost = true;
		else if (!strcmp(tok, "face")) t->face = true;
		else if (!strcmp(tok, "random_frames")) t->random_frames = true;
		else if (!strcmp(tok, "picture")) {
			char* v = strtok(NULL, " \t");
			if (!v) warn(d, "line %d: picture needs a picture name", line);
			else { t->pic = texture_or_warn(d, line, v, -1); named = true; }
		} else if (!strcmp(tok, "video")) {
			char* v = strtok(NULL, " \t");
			if (!v) warn(d, "line %d: video needs a clip's name", line);
			else { t->video = video_index(d, line, v); named = true; }
		} else if (!strcmp(tok, "model")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: model needs a model name", line); continue; }
			int m;
			for (m = 0; m < d->num_models; m++) if (!strcmp(d->models[m].name, v)) break;
			if (m == d->num_models) {
				if (d->num_models >= MAX_MODELS) { warn(d, "line %d: more than %d models in one dream", line, MAX_MODELS); continue; }
				if (strlen(v) >= NAME_LEN) { warn(d, "line %d: model name \"%s\" too long", line, v); continue; }
				snprintf(d->models[d->num_models++].name, NAME_LEN, "%s", v);
			}
			t->model = m;
			named = true;
		} else if (!strcmp(tok, "link")) {
			char* v = strtok(NULL, " \t");
			if (!v) { warn(d, "line %d: link needs dream names", line); continue; }
			for (char* s = v; s && *s; ) {
				char* comma = strchr(s, ',');
				if (comma) *comma = '\0';
				if (*s) {
					if (t->num_links >= MAX_LINKS) { warn(d, "line %d: more than %d links", line, MAX_LINKS); break; }
					if (strlen(s) >= NAME_LEN) warn(d, "line %d: link name \"%s\" too long", line, s);
					else snprintf(t->links[t->num_links++], NAME_LEN, "%s", s);
				}
				s = comma ? comma + 1 : NULL;
			}
		} else if (!strcmp(tok, "move")) {
			char* how = strtok(NULL, " \t");
			static const char* const MOVES[] = { "still", "pace", "wander", "follow", "flee", "fly", "circle" };
			int m = -1;
			for (int i = 0; how && i < 7; i++) if (!strcmp(how, MOVES[i])) m = i;
			bool two = m == MOVE_PACE || m == MOVE_FLY, one = m == MOVE_WANDER || m == MOVE_FOLLOW || m == MOVE_FLEE || m == MOVE_CIRCLE;
			char* a = (two || one) ? strtok(NULL, " \t") : NULL;
			char* b = two ? strtok(NULL, " \t") : NULL;
			if (m < 0 || (two && (!a || !b || !text_float(a, &t->mx) || !text_float(b, &t->mz))) || (one && (!a || !text_float(a, &t->range)))) {
				warn(d, "line %d: move needs still, pace X Z, wander R, follow R, flee R, fly X Z or circle R", line);
				t->move = MOVE_STILL;
				continue;
			}
			t->move = m;
			if (one && t->range <= 0.0f) { warn(d, "line %d: %s needs a distance above 0", line, how); t->move = MOVE_STILL; }
			if (two && t->mx == 0.0f && t->mz == 0.0f) { warn(d, "line %d: %s needs X and Z, not both 0", line, how); t->move = MOVE_STILL; }
		} else warn(d, "line %d: unknown word \"%s\"", line, tok);
	}
	if (!named) { warn(d, "line %d: thing \"%s\" needs a picture, a model or a video", line, name); return; }
	if (t->video >= 0 && t->model >= 0) { warn(d, "line %d: thing \"%s\" has a video and a model; the video is left out", line, name); t->video = -1; }
	if (t->pic >= 0 && t->model >= 0) { warn(d, "line %d: thing \"%s\" has a picture and a model; the picture is left out", line, name); t->pic = -1; }
	if (t->size <= 0.0f) { warn(d, "line %d: size must be above 0", line); t->size = 1.0f; }
	if (t->speed <= 0.0f) { warn(d, "line %d: speed must be above 0", line); t->speed = 1.0f; }
	if (t->fps <= 0.0f) { warn(d, "line %d: fps must be above 0", line); t->fps = 4.0f; }
	if (t->pulse < 0.0f || t->pulse > 1.0f) { warn(d, "line %d: pulse must be 0 to 1", line); t->pulse = 0.0f; }
	if (t->shy < 0.0f) { warn(d, "line %d: shy must be 0 or more", line); t->shy = 0.0f; }
	if (t->pic >= 0) t->num_frames = render_sheet_frames(t->pic, t->frames, MAX_FRAMES);
	d->num_thing_defs++;
}

// place NAME X Z [TURN]: a copy of a thing at (X, Z) in tiles (cell i spans i..i+1), facing TURN degrees (0 = north,
// 90 = east). Kept until the whole file is read (a place line may come before its thing line).
typedef struct { char name[NAME_LEN]; float x, z, turn; int line; } Pending;
static void parse_place(Dream* d, int line, char* rest, Pending* out, int* n)
{
	text_strip_comment(rest);
	char* name = strtok(rest, " \t");
	char* x = strtok(NULL, " \t");
	char* z = strtok(NULL, " \t");
	char* turn = strtok(NULL, " \t");
	Pending p = { "", 0, 0, 0, line };
	if (!name || !x || !z || !text_float(x, &p.x) || !text_float(z, &p.z) || (turn && !text_float(turn, &p.turn))) {
		warn(d, "line %d: place needs a thing's name and where (X Z)", line);
		return;
	}
	if (*n >= MAX_THINGS) { if (*n == MAX_THINGS) warn(d, "line %d: more than %d placed things", line, MAX_THINGS); (*n)++; return; }
	snprintf(p.name, NAME_LEN, "%s", name);
	out[(*n)++] = p;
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
	} else if (!strcmp(key, "contrast") || !strcmp(key, "saturation") || !strcmp(key, "hue") || !strcmp(key, "invert")) {
		// The dream's colours (2026-12-09). Ranges match the Dream Maker's.
		float a, lo = 0.0f, hi = 3.0f;
		const char* eg = "1.2";
		if (key[0] == 'h') { lo = -360.0f; hi = 360.0f; eg = "15"; }
		else if (key[0] == 'i') { hi = 1.0f; eg = "0.1"; }
		else if (key[0] == 's') eg = "0.7";
		if (!text_float(val, &a) || a < lo || a > hi) warn(d, "line %d: %s must be %g to %g (like %s)", line, key, lo, hi, eg);
		else if (key[0] == 'c') d->contrast = a;
		else if (key[0] == 's') d->saturation = a;
		else if (key[0] == 'h') d->hue = a;
		else d->invert = a;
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

// An object's size in tiles: a picture's pixels (32 a tile) x size, or a clip 1 tile wide x size, as tall as its shape.
static void object_size(const Dream* d, const TileDef* t, float* w, float* h)
{
	int pw, ph;
	if (t->video >= 0 && video_size(d->videos[t->video], &pw, &ph)) {
		*w = t->obj_size;
		*h = t->obj_size * ph / pw;
		return;
	}
	render_texture_size(t->object, &pw, &ph);
	*w = pw / PIXELS_PER_TILE * t->obj_size;
	*h = ph / PIXELS_PER_TILE * t->obj_size;
}

// floor_h (walk_through, the user's request 2026-12-09): a normal cell's floor is its height. A walk_through cell's
// is the lowest floor of the solid cells next to it, spread through thick walk_through walls a cell at a time (so a
// fake wall in a room's wall line lets you walk through at the room's floor); one with no solid cell near keeps its
// own height. dream_view.js floorsOf copies it.
static void set_floors(Dream* d)
{
	static const int dx[4] = { 0, 0, -1, 1 }, dz[4] = { -1, 1, 0, 0 };
	const float none = 1e9f;
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++) {
			const TileDef* t = dream_tile(d, x, z);
			d->floor_h[z][x] = !t ? 0.0f : t->walk_through ? none : t->height;
			d->floor_kind[z][x] = t ? d->cells[z][x] : 0;
		}
	for (bool changed = true; changed; ) {
		changed = false;
		for (int z = 0; z < d->h; z++)
			for (int x = 0; x < d->w; x++) {
				const TileDef* t = dream_tile(d, x, z);
				if (!t || !t->walk_through) continue;
				for (int i = 0; i < 4; i++) {
					int nx = x + dx[i], nz = z + dz[i];
					if (!dream_tile(d, nx, nz)) continue;
					float f = d->floor_h[nz][nx];
					if (f < d->floor_h[z][x] - 0.0001f) {
						d->floor_h[z][x] = f;
						d->floor_kind[z][x] = d->floor_kind[nz][nx];
						changed = true;
					}
				}
			}
	}
	for (int z = 0; z < d->h; z++)
		for (int x = 0; x < d->w; x++)
			if (d->floor_h[z][x] >= none) d->floor_h[z][x] = d->tiles[d->cells[z][x]].height;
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
			if (ti == NO_TILE || (d->tiles[ti].object < 0 && d->tiles[ti].video < 0)) continue;
			if (d->num_objects >= MAX_OBJECTS) { warn(d, "more than %d objects; the rest are left out", MAX_OBJECTS); return; }
			const TileDef* t = &d->tiles[ti];
			float ow, oh;
			object_size(d, t, &ow, &oh);
			Object* o = &d->objects[d->num_objects++];
			o->x = x + 0.5f;
			o->z = z + 0.5f;
			o->y = t->height;
			o->w = ow;
			o->h = oh;
			o->r = fminf(fmaxf(o->w * 0.35f, 0.12f), 0.45f);
			o->tex = t->object >= 0 ? t->object : 0;
			o->tile = ti;
			d->obj_at[z][x] = (u16)d->num_objects;   // its index + 1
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
		if (t->object >= 0 || t->video >= 0) {
			float ow, oh;
			object_size(d, t, &ow, &oh);
			above = oh + t->hover + t->bob + 0.25f;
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
	d->contrast = d->saturation = 1.0f;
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
	read_ignores(d, p);

	// The grid is kept as raw rows and read after every tile is known.
	char* rows[MAP_MAX_H];
	int   row_line[MAP_MAX_H];
	int   nrows = 0;
	bool  in_map = false, map_seen = false;
	Marks marks = { 0, 0 };
	static Pending places[MAX_THINGS + 1];
	int nplaces = 0;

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
		if (!strncmp(t, "ignore", 6) && (t[6] == ' ' || t[6] == '\t')) continue;   // read by read_ignores
		if (!strncmp(t, "thing", 5) && (t[5] == ' ' || t[5] == '\t')) { parse_thing(d, line, t + 6); continue; }
		if (!strncmp(t, "place", 5) && (t[5] == ' ' || t[5] == '\t')) { parse_place(d, line, t + 6, places, &nplaces); continue; }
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
	set_floors(d);
	place_captions(d);
	place_chats(d);

	// Things: their models (missing ones leave the things that use them out), then the copies.
	bool model_ok[MAX_MODELS];
	for (int m = 0; m < d->num_models; m++) model_ok[m] = model_load(&d->models[m], d->models[m].name, d);
	for (int i = 0; i < d->num_thing_defs; i++) {
		ThingDef* t = &d->thing_defs[i];
		if (t->model >= 0 && !model_ok[t->model]) { warn(d, "thing \"%s\": no model \"%s\"", t->name, d->models[t->model].name); t->model = -1; }
	}
	if (nplaces > MAX_THINGS) nplaces = MAX_THINGS;
	for (int i = 0; i < nplaces; i++) {
		const Pending* p = &places[i];
		int k;
		for (k = 0; k < d->num_thing_defs; k++) if (!strcmp(d->thing_defs[k].name, p->name)) break;
		if (k == d->num_thing_defs) { warn(d, "line %d: no thing \"%s\"", p->line, p->name); continue; }
		if (d->thing_defs[k].pic < 0 && d->thing_defs[k].model < 0 && d->thing_defs[k].video < 0) continue;   // its picture, model or clip is missing
		if (p->x < 0 || p->z < 0 || p->x > d->w || p->z > d->h) { warn(d, "line %d: place %g %g is outside the map", p->line, (double)p->x, (double)p->z); continue; }
		Thing* t = &d->things[d->num_things++];
		memset(t, 0, sizeof(*t));
		t->def = (u8)k;
		t->home_x = p->x;
		t->home_z = p->z;
		t->turn = p->turn * (float)M_PI / 180.0f;
	}
	things_start(d);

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

	// Its colours: the sky (also the fog and fade colour) like the pictures; light and lamp_colour multiply, so they
	// only take the hue and saturation (white light stays white).
	grade_make(&d->grade, d->contrast, d->saturation, d->hue, d->invert);
	if (d->grade.on) {
		Grade tint;
		grade_make(&tint, 1.0f, d->saturation, d->hue, 0.0f);
		d->sky = grade_rgb(&d->grade, d->sky);
		d->sky_top = grade_rgb(&d->grade, d->sky_top);
		d->light = grade_rgb(&tint, d->light);
		d->lamp_colour = grade_rgb(&tint, d->lamp_colour);
	}
	return true;
}

float dream_floor(const Dream* d, int cx, int cz) { return d->floor_h[cz][cx]; }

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
