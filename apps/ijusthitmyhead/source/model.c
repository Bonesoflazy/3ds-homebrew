// Box models (the user's request, 2026-12-08: "very basic (ps1 kinda quality) 3d models", made in the Dream Maker's
// model maker, which writes these files). romfs:/models/<name>.txt, one box per line:
//
//   box  X Y Z  W H D  [rotate RX RY RZ] [pivot PX PY PZ] [tint RRGGBB]
//        [all PIC] [top PIC] [bottom PIC] [north PIC] [south PIC] [east PIC] [west PIC]
//
// X Y Z is the box's north-west-bottom corner and W H D its size, in sixteenths of a tile (a 16-pixel texture's
// pixels, as Blockbench counts; x east, y up, z south); the model stands on (0, 0, 0) and faces north (-z).
// rotate turns it (degrees) about x, then y, then z, around the pivot (default: the box's middle).
// Each face shows a whole picture from gfx/ (a sprite sheet: its first frame); "all" sets every face, the others one
// face each (later words win), "none" leaves a face out. # starts a comment.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

static const char* const FACE_WORDS[FACE_COUNT] = { "top", "bottom", "north", "south", "east", "west" };

static bool floats(char** tok, float* out, int n)
{
	for (int i = 0; i < n; i++) {
		char* v = strtok(NULL, " \t");
		if (!v || !text_float(v, &out[i])) return false;
	}
	(void)tok;
	return true;
}

// The box's corners after its rotation (for its reach and height).
void model_box_corner(const Box* b, int i, float out[3])
{
	float p[3] = { b->from[0] + ((i & 1) ? b->size[0] : 0), b->from[1] + ((i & 2) ? b->size[1] : 0), b->from[2] + ((i & 4) ? b->size[2] : 0) };
	for (int k = 0; k < 3; k++) p[k] -= b->pivot[k];
	float a = b->rot[0] * (float)M_PI / 180, c = cosf(a), s = sinf(a), t;
	t = p[1] * c - p[2] * s; p[2] = p[1] * s + p[2] * c; p[1] = t;   // about x
	a = b->rot[1] * (float)M_PI / 180; c = cosf(a); s = sinf(a);
	t = p[0] * c + p[2] * s; p[2] = -p[0] * s + p[2] * c; p[0] = t;  // about y
	a = b->rot[2] * (float)M_PI / 180; c = cosf(a); s = sinf(a);
	t = p[0] * c - p[1] * s; p[1] = p[0] * s + p[1] * c; p[0] = t;   // about z
	for (int k = 0; k < 3; k++) out[k] = p[k] + b->pivot[k];
}

bool model_load(Model* m, const char* name_in, Dream* d)
{
	char name[NAME_LEN];   // a copy: name_in may be m->name, which the memset clears
	snprintf(name, NAME_LEN, "%s", name_in);
	memset(m, 0, sizeof(*m));
	snprintf(m->name, NAME_LEN, "%s", name);
	char path[64];
	snprintf(path, sizeof(path), "romfs:/models/%s.txt", name);
	char* buf = text_read(path);
	if (!buf) return false;
	char* cur = text_body(buf);
	int line = 0;
	for (char* s; (s = text_next_line(&cur)); ) {
		line++;
		text_strip_comment(s);
		char* tok = strtok(s, " \t");
		if (!tok) continue;
		if (strcmp(tok, "box")) { dream_warn(d, "model %s line %d: unknown word \"%s\"", name, line, tok); continue; }
		if (m->num_boxes >= MAX_BOXES) { dream_warn(d, "model %s: more than %d boxes", name, MAX_BOXES); break; }
		Box* b = &m->boxes[m->num_boxes];
		memset(b, 0, sizeof(*b));
		b->tint = 0xFFFFFF;
		for (int f = 0; f < FACE_COUNT; f++) b->tex[f] = -1;
		if (!floats(&tok, b->from, 3) || !floats(&tok, b->size, 3)) {
			dream_warn(d, "model %s line %d: box needs a corner and a size (6 numbers)", name, line);
			continue;
		}
		bool pivot = false;
		while ((tok = strtok(NULL, " \t"))) {
			if (!strcmp(tok, "rotate")) {
				if (!floats(&tok, b->rot, 3)) dream_warn(d, "model %s line %d: rotate needs 3 numbers", name, line);
			} else if (!strcmp(tok, "pivot")) {
				if (!floats(&tok, b->pivot, 3)) dream_warn(d, "model %s line %d: pivot needs 3 numbers", name, line);
				else pivot = true;
			} else if (!strcmp(tok, "tint")) {
				char* v = strtok(NULL, " \t");
				if (!v || !text_hex(v, &b->tint)) dream_warn(d, "model %s line %d: tint must be 6 hex digits", name, line);
			} else {
				int face = -1;   // -2 = all
				if (!strcmp(tok, "all")) face = -2;
				for (int f = 0; f < FACE_COUNT; f++) if (!strcmp(tok, FACE_WORDS[f])) face = f;
				if (face == -1) { dream_warn(d, "model %s line %d: unknown word \"%s\"", name, line, tok); continue; }
				char* v = strtok(NULL, " \t");
				if (!v) { dream_warn(d, "model %s line %d: %s needs a picture", name, line, tok); break; }
				int tex = -1;
				if (strcmp(v, "none") && (tex = render_find_texture(v)) < 0)
					dream_warn(d, "model %s line %d: no picture \"%s\"", name, line, v);
				for (int f = 0; f < FACE_COUNT; f++) if (face == -2 || face == f) b->tex[f] = tex;
			}
		}
		if (!pivot)
			for (int k = 0; k < 3; k++) b->pivot[k] = b->from[k] + b->size[k] / 2;
		for (int k = 0; k < 3; k++) { b->from[k] /= 16.0f; b->size[k] /= 16.0f; b->pivot[k] /= 16.0f; }   // into tiles
		m->num_boxes++;
	}
	free(buf);
	m->foot[0] = m->foot[2] = 1e9f;
	m->foot[1] = m->foot[3] = -1e9f;
	for (int i = 0; i < m->num_boxes; i++)
		for (int c = 0; c < 8; c++) {
			float p[3];
			model_box_corner(&m->boxes[i], c, p);
			float r = sqrtf(p[0] * p[0] + p[2] * p[2]);
			if (r > m->radius) m->radius = r;
			if (p[1] > m->height) m->height = p[1];
			m->foot[0] = fminf(m->foot[0], p[0]); m->foot[1] = fmaxf(m->foot[1], p[0]);
			m->foot[2] = fminf(m->foot[2], p[2]); m->foot[3] = fmaxf(m->foot[3], p[2]);
		}
	if (!m->num_boxes) for (int k = 0; k < 4; k++) m->foot[k] = 0.0f;
	if (!m->num_boxes) dream_warn(d, "model %s has no boxes", name);
	return true;
}
