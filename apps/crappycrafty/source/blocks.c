// The block kinds, read from romfs/blocks.txt (the format is described at the top of that file).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

BlockDef blocks[MAX_BLOCKS];
static char s_grows[MAX_BLOCKS][BLOCK_NAME_LEN];   // "grows" names, looked up once every block is read
int block_count;

u8 B_AIR, B_STONE, B_TURF, B_SOIL, B_RUBBLE, B_ANCHOR, B_WATER, B_LAVA, B_SAND, B_SHINGLE, B_SANDROCK,
   B_LOG, B_LEAVES, B_PINE_LOG, B_PINE_NEEDLES, B_ASH_LOG, B_ASH_LEAVES, B_SNOW_TURF, B_ICE, B_CLAY,
   B_COAL_ORE, B_IRON_ORE, B_GOLD_ORE, B_AZURE_ORE, B_TALL_GRASS, B_EMBERBLOOM, B_DEWCUP, B_THORNSTALK,
   B_DRY_SHRUB, B_CAPMUSHROOM, B_PLANKS, B_TORCH, B_GLASS, B_WORKBENCH, B_KILN, B_KILN_LIT, B_CRATE,
   B_MOSSY_RUBBLE, B_WEATHERED_PLANKS, B_CINDERSTONE, B_TILLED, B_TILLED_WET, B_GRAIN_1, B_GRAIN_RIPE, B_STRAW_BED;

int block_by_name(const char* name)
{
	for (int i = 1; i < block_count; i++)
		if (blocks[i].defined && !strcmp(blocks[i].name, name)) return i;
	return !strcmp(name, "air") ? 0 : -1;
}

static bool yes(const char* v) { return !strcmp(v, "yes") || !strcmp(v, "on") || !strcmp(v, "true"); }

// Reads one "block" line. Returns false (with err filled) on a mistake worth stopping for.
static bool parse_block(char* line, int lineno, char* err, size_t errlen)
{
	char* save = NULL;
	strtok_r(line, " \t", &save);                 // "block"
	char* sid = strtok_r(NULL, " \t", &save);
	char* name = strtok_r(NULL, " \t", &save);
	if (!sid || !name) { snprintf(err, errlen, "blocks.txt line %d: needs an id and a name", lineno); return false; }
	int id = atoi(sid);
	if (id < 1 || id >= MAX_BLOCKS) { snprintf(err, errlen, "blocks.txt line %d: id %d is not 1-255", lineno, id); return false; }
	BlockDef* b = &blocks[id];
	if (b->defined) { snprintf(err, errlen, "blocks.txt line %d: id %d used twice", lineno, id); return false; }
	memset(b, 0, sizeof(*b));
	b->defined = true;
	snprintf(b->name, sizeof(b->name), "%s", name);
	snprintf(b->title, sizeof(b->title), "%s", name);
	b->shape = SHAPE_CUBE;
	b->pass = PASS_SOLID;
	b->hardness = 1.0f;
	b->front_tex = -1;
	b->drop_count = 1;
	int opaque = -1, solid = -1, opacity = -1, sound = -1;
	for (int f = 0; f < 6; f++) b->tex[f] = -1;
	char* key;
	while ((key = strtok_r(NULL, " \t", &save))) {
		// Words without a value.
		if (!strcmp(key, "replaceable")) { b->replaceable = true; continue; }
		if (!strcmp(key, "needs_ground")) { b->needs_ground = true; continue; }
		if (!strcmp(key, "crop")) { b->crop = true; b->needs_ground = true; continue; }
		char* val = strtok_r(NULL, " \t", &save);
		if (!val) { snprintf(err, errlen, "blocks.txt line %d: \"%s\" needs a value", lineno, key); return false; }
		int tex = -2;
		if (!strcmp(key, "texture") || !strcmp(key, "top") || !strcmp(key, "bottom") || !strcmp(key, "side") || !strcmp(key, "front")) {
			tex = render_texture(val);
			if (tex < 0) { snprintf(err, errlen, "blocks.txt line %d: no picture gfx/blocks/%s.png", lineno, val); return false; }
		}
		if (!strcmp(key, "title")) {
			snprintf(b->title, sizeof(b->title), "%s", val);
			for (char* p = b->title; *p; p++) if (*p == '_') *p = ' ';
		} else if (!strcmp(key, "texture")) { for (int f = 0; f < 6; f++) if (b->tex[f] < 0) b->tex[f] = tex; }
		else if (!strcmp(key, "top")) b->tex[FACE_UP] = tex;
		else if (!strcmp(key, "bottom")) b->tex[FACE_DOWN] = tex;
		else if (!strcmp(key, "side")) { for (int f = FACE_NORTH; f <= FACE_EAST; f++) b->tex[f] = tex; }
		else if (!strcmp(key, "shape")) {
			if (!strcmp(val, "cube")) b->shape = SHAPE_CUBE;
			else if (!strcmp(val, "cross")) b->shape = SHAPE_CROSS;
			else if (!strcmp(val, "liquid")) b->shape = SHAPE_LIQUID;
			else if (!strcmp(val, "none")) b->shape = SHAPE_NONE;
			else if (!strcmp(val, "low")) b->shape = SHAPE_LOW;
			else { snprintf(err, errlen, "blocks.txt line %d: unknown shape %s", lineno, val); return false; }
		} else if (!strcmp(key, "pass")) {
			if (!strcmp(val, "solid")) b->pass = PASS_SOLID;
			else if (!strcmp(val, "cutout")) b->pass = PASS_CUTOUT;
			else if (!strcmp(val, "translucent")) b->pass = PASS_TRANSLUCENT;
			else { snprintf(err, errlen, "blocks.txt line %d: unknown pass %s", lineno, val); return false; }
		} else if (!strcmp(key, "solid")) solid = yes(val);
		else if (!strcmp(key, "opaque")) opaque = yes(val);
		else if (!strcmp(key, "opacity")) opacity = atoi(val);
		else if (!strcmp(key, "light")) b->light = (u8)(atoi(val) & 15);
		else if (!strcmp(key, "hardness")) b->hardness = (float)atof(val);
		else if (!strcmp(key, "tool")) snprintf(b->tool, sizeof(b->tool), "%s", val);
		else if (!strcmp(key, "tier")) b->tool_tier = (u8)atoi(val);
		else if (!strcmp(key, "drop")) snprintf(b->drop, sizeof(b->drop), "%s", val);
		else if (!strcmp(key, "front")) b->front_tex = tex;
		else if (!strcmp(key, "drop_count")) b->drop_count = (u8)atoi(val);
		else if (!strcmp(key, "height")) b->height = (u8)atoi(val);
		else if (!strcmp(key, "grows")) snprintf(s_grows[id], sizeof(s_grows[id]), "%s", val);
		else if (!strcmp(key, "rare")) {
			snprintf(b->rare, sizeof(b->rare), "%s", val);
			char* ch = strtok_r(NULL, " \t", &save);
			if (!ch) { snprintf(err, errlen, "blocks.txt line %d: rare needs a name and a chance", lineno); return false; }
			b->rare_chance = (float)atof(ch);
		} else if (!strcmp(key, "sound")) {
			static const char* const mats[] = { "none", "grass", "stone", "wood", "gravel", "sand", "snow", "glass" };
			int m = -1;
			for (int i = 0; i < 8; i++) if (!strcmp(val, mats[i])) m = i;
			if (m < 0) { snprintf(err, errlen, "blocks.txt line %d: sound is grass, stone, wood, gravel, sand, snow, glass or none", lineno); return false; }
			sound = m;
		} else if (!strcmp(key, "ui")) {
			if (!strcmp(val, "bench")) b->ui = UI_BENCH;
			else if (!strcmp(val, "kiln")) b->ui = UI_KILN;
			else if (!strcmp(val, "crate")) b->ui = UI_CRATE;
			else { snprintf(err, errlen, "blocks.txt line %d: ui is bench, kiln or crate", lineno); return false; }
		}
		else { snprintf(err, errlen, "blocks.txt line %d: unknown setting \"%s\"", lineno, key); return false; }
	}
	// Defaults that depend on the shape.
	b->solid = solid >= 0 ? solid : b->shape == SHAPE_CUBE;
	b->opaque = opaque >= 0 ? opaque : (b->shape == SHAPE_CUBE && b->pass == PASS_SOLID);
	b->opacity = opacity >= 0 ? (u8)(opacity > 15 ? 15 : opacity) : b->opaque ? 15 : 0;
	if (b->opaque) b->opacity = 15;
	if (sound >= 0) b->sound = (u8)sound;            // otherwise guessed from the tool and shape
	else b->sound = b->shape == SHAPE_LIQUID ? MAT_NONE : b->shape == SHAPE_CROSS ? MAT_GRASS : !strcmp(b->tool, "axe") ? MAT_WOOD :
	                !strcmp(b->tool, "shovel") ? MAT_GRAVEL : MAT_STONE;
	for (int f = 0; f < 6; f++)
		if (b->tex[f] < 0 && b->shape != SHAPE_NONE) {
			snprintf(err, errlen, "blocks.txt line %d: %s has no picture for every face", lineno, name);
			return false;
		}
	if (id + 1 > block_count) block_count = id + 1;
	return true;
}

bool blocks_init(char* err, size_t errlen)
{
	memset(blocks, 0, sizeof(blocks));
	memset(s_grows, 0, sizeof(s_grows));
	snprintf(blocks[0].name, sizeof(blocks[0].name), "air");
	snprintf(blocks[0].title, sizeof(blocks[0].title), "Air");
	blocks[0].defined = true;
	blocks[0].shape = SHAPE_NONE;
	blocks[0].replaceable = true;
	block_count = 1;

	char* buf = text_read("romfs:/blocks.txt");
	if (!buf) { snprintf(err, errlen, "romfs:/blocks.txt is missing"); return false; }
	char* cur = text_body(buf);
	char* line;
	int lineno = 0;
	bool ok = true;
	while (ok && (line = text_next_line(&cur))) {
		lineno++;
		text_strip_comment(line);
		text_trim_end(line);
		char* s = text_skip_ws(line);
		if (!*s) continue;
		if (strncmp(s, "block", 5) || (s[5] != ' ' && s[5] != '\t')) {
			snprintf(err, errlen, "blocks.txt line %d: not understood", lineno);
			ok = false;
			break;
		}
		ok = parse_block(s, lineno, err, errlen);
	}
	free(buf);
	if (!ok) return false;

	// The blocks the code refers to by name.
	static const struct { u8* id; const char* name; } need[] = {
		{ &B_STONE, "stone" }, { &B_TURF, "turf" }, { &B_SOIL, "soil" }, { &B_RUBBLE, "rubble" },
		{ &B_ANCHOR, "anchorstone" }, { &B_WATER, "water" }, { &B_LAVA, "lava" }, { &B_SAND, "sand" },
		{ &B_SHINGLE, "shingle" }, { &B_SANDROCK, "sandrock" }, { &B_LOG, "log" }, { &B_LEAVES, "leaves" },
		{ &B_PINE_LOG, "pine_log" }, { &B_PINE_NEEDLES, "pine_needles" }, { &B_ASH_LOG, "ash_log" },
		{ &B_ASH_LEAVES, "ash_leaves" }, { &B_SNOW_TURF, "snow_turf" }, { &B_ICE, "ice" }, { &B_CLAY, "clay" },
		{ &B_COAL_ORE, "coal_ore" }, { &B_IRON_ORE, "iron_ore" }, { &B_GOLD_ORE, "gold_ore" },
		{ &B_AZURE_ORE, "azure_ore" }, { &B_TALL_GRASS, "tall_grass" }, { &B_EMBERBLOOM, "emberbloom" },
		{ &B_DEWCUP, "dewcup" }, { &B_THORNSTALK, "thornstalk" }, { &B_DRY_SHRUB, "dry_shrub" },
		{ &B_CAPMUSHROOM, "capmushroom" }, { &B_PLANKS, "planks" }, { &B_TORCH, "torch" }, { &B_GLASS, "glass" },
		{ &B_WORKBENCH, "workbench" }, { &B_KILN, "kiln" }, { &B_KILN_LIT, "kiln_lit" }, { &B_CRATE, "crate" },
		{ &B_MOSSY_RUBBLE, "mossy_rubble" }, { &B_WEATHERED_PLANKS, "weathered_planks" }, { &B_CINDERSTONE, "cinderstone" },
		{ &B_TILLED, "tilled_soil" }, { &B_TILLED_WET, "tilled_soil_wet" }, { &B_GRAIN_1, "grain_1" }, { &B_GRAIN_RIPE, "grain_ripe" }, { &B_STRAW_BED, "straw_bed" },
	};
	B_AIR = 0;
	for (size_t i = 0; i < sizeof(need) / sizeof(need[0]); i++) {
		int id = block_by_name(need[i].name);
		if (id < 0) { snprintf(err, errlen, "blocks.txt has no \"%s\" (the game needs it)", need[i].name); return false; }
		*need[i].id = (u8)id;
	}
	// Growth stages name blocks further down the file: look them up now.
	for (int i = 0; i < MAX_BLOCKS; i++) {
		if (!s_grows[i][0]) continue;
		int g = block_by_name(s_grows[i]);
		if (g < 0) { snprintf(err, errlen, "blocks.txt: %s grows %s: no such block", blocks[i].name, s_grows[i]); return false; }
		blocks[i].grows = (u8)g;
	}
	return true;
}
