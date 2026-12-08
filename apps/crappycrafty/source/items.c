// Items: every block is an item (ids 0-255), and romfs/items.txt adds the rest (sticks, bars, tools, food).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

ItemDef items[MAX_ITEMS];

int item_by_name(const char* name)
{
	for (int i = 1; i < MAX_ITEMS; i++)
		if (items[i].defined && !strcmp(items[i].name, name)) return i;
	return -1;
}

void stack_text(const Stack* s, char* out, size_t n)
{
	if (stack_empty(s) || !items[s->id].defined) { snprintf(out, n, "-"); return; }
	if (s->used) snprintf(out, n, "%s*%d*%d", items[s->id].name, s->count, s->used);
	else snprintf(out, n, "%s*%d", items[s->id].name, s->count);
}

bool stack_parse(const char* t, Stack* out)
{
	memset(out, 0, sizeof(*out));
	if (!t || !*t || !strcmp(t, "-")) return true;
	char name[BLOCK_NAME_LEN];
	int count = 1, used = 0, k = 0;
	while (t[k] && t[k] != '*' && k < BLOCK_NAME_LEN - 1) { name[k] = t[k]; k++; }
	name[k] = '\0';
	if (t[k] == '*') sscanf(t + k + 1, "%d*%d", &count, &used);
	int id = item_by_name(name);
	if (id <= 0 || count <= 0) return false;                  // an item this version doesn't know: dropped
	out->id = (u16)id;
	out->count = (u8)(count > 255 ? 255 : count);
	out->used = (u16)used;
	return true;
}

static bool parse_line(char* s, int lineno, char* err, size_t errlen)
{
	char* save = NULL;
	char* word = strtok_r(s, " \t", &save);
	if (!word || strcmp(word, "item")) { snprintf(err, errlen, "items.txt line %d: expected \"item\"", lineno); return false; }
	char* sid = strtok_r(NULL, " \t", &save);
	char* name = strtok_r(NULL, " \t", &save);
	if (!sid || !name) { snprintf(err, errlen, "items.txt line %d: needs an id and a name", lineno); return false; }
	int id = atoi(sid);
	if (id < ITEM_FIRST || id >= MAX_ITEMS) { snprintf(err, errlen, "items.txt line %d: id %d is not %d-%d", lineno, id, ITEM_FIRST, MAX_ITEMS - 1); return false; }
	ItemDef* it = &items[id];
	if (it->defined) { snprintf(err, errlen, "items.txt line %d: id %d used twice", lineno, id); return false; }
	if (item_by_name(name) >= 0) { snprintf(err, errlen, "items.txt line %d: the name %s is taken", lineno, name); return false; }
	memset(it, 0, sizeof(*it));
	it->defined = true;
	snprintf(it->name, sizeof(it->name), "%s", name);
	snprintf(it->title, sizeof(it->title), "%s", name);
	it->max_stack = 64;
	it->speed = 1;
	it->tex = -1;
	char* key;
	char returns[BLOCK_NAME_LEN] = "";
	while ((key = strtok_r(NULL, " \t", &save))) {
		char* val = strtok_r(NULL, " \t", &save);
		if (!val) { snprintf(err, errlen, "items.txt line %d: \"%s\" needs a value", lineno, key); return false; }
		if (!strcmp(key, "title")) {
			snprintf(it->title, sizeof(it->title), "%s", val);
			for (char* p = it->title; *p; p++) if (*p == '_') *p = ' ';
		} else if (!strcmp(key, "picture")) {
			it->tex = render_texture(val);
			if (it->tex < 0) { snprintf(err, errlen, "items.txt line %d: no picture gfx/items/%s.png", lineno, val); return false; }
		} else if (!strcmp(key, "stack")) it->max_stack = (u8)atoi(val);
		else if (!strcmp(key, "tool")) {
			if (!strcmp(val, "pick")) it->tool = TOOL_PICK;
			else if (!strcmp(val, "axe")) it->tool = TOOL_AXE;
			else if (!strcmp(val, "shovel")) it->tool = TOOL_SHOVEL;
			else if (!strcmp(val, "sword")) it->tool = TOOL_SWORD;
			else if (!strcmp(val, "hoe")) it->tool = TOOL_HOE;
			else { snprintf(err, errlen, "items.txt line %d: tool is pick, axe, shovel, sword or hoe", lineno); return false; }
		} else if (!strcmp(key, "tier")) it->tier = (u8)atoi(val);
		else if (!strcmp(key, "speed")) it->speed = (float)atof(val);
		else if (!strcmp(key, "uses")) it->uses = (u16)atoi(val);
		else if (!strcmp(key, "damage")) it->damage = (u8)atoi(val);
		else if (!strcmp(key, "heal")) it->heal = (u8)atoi(val);
		else if (!strcmp(key, "returns")) snprintf(returns, sizeof(returns), "%s", val);
		else if (!strcmp(key, "places")) {
			int pb = block_by_name(val);
			if (pb <= 0) { snprintf(err, errlen, "items.txt line %d: places %s: no such block", lineno, val); return false; }
			it->places = (u8)pb;
		}
		else { snprintf(err, errlen, "items.txt line %d: unknown setting \"%s\"", lineno, key); return false; }
	}
	if (it->tex < 0) { snprintf(err, errlen, "items.txt line %d: %s needs a picture", lineno, name); return false; }
	if (it->tool) it->max_stack = 1;
	if (it->max_stack < 1) it->max_stack = 1;
	if (returns[0]) {
		int r = item_by_name(returns);
		if (r < 0) { snprintf(err, errlen, "items.txt line %d: returns %s: no such item (define it first)", lineno, returns); return false; }
		it->returns = (u16)r;
	}
	return true;
}

bool items_init(char* err, size_t errlen)
{
	memset(items, 0, sizeof(items));
	for (int b = 1; b < MAX_BLOCKS; b++) {
		const BlockDef* bd = &blocks[b];
		if (!bd->defined) continue;
		ItemDef* it = &items[b];
		it->defined = true;
		snprintf(it->name, sizeof(it->name), "%s", bd->name);
		snprintf(it->title, sizeof(it->title), "%s", bd->title);
		it->tex = bd->front_tex >= 0 ? bd->front_tex : bd->shape == SHAPE_CUBE ? bd->tex[FACE_NORTH] : bd->tex[0];
		it->max_stack = 64;
		it->speed = 1;
	}
	char* buf = text_read("romfs:/items.txt");
	if (!buf) { snprintf(err, errlen, "romfs:/items.txt is missing"); return false; }
	char* cur = text_body(buf);
	char* line;
	int lineno = 0;
	bool ok = true;
	while (ok && (line = text_next_line(&cur))) {
		lineno++;
		text_strip_comment(line);
		text_trim_end(line);
		char* s = text_skip_ws(line);
		if (*s) ok = parse_line(s, lineno, err, errlen);
	}
	free(buf);
	if (!ok) return false;
	// Every block's drop must name something real.
	for (int b = 1; b < MAX_BLOCKS; b++) {
		const BlockDef* bd = &blocks[b];
		if (!bd->defined) continue;
		if (bd->drop[0] && strcmp(bd->drop, "none") && item_by_name(bd->drop) < 0) {
			snprintf(err, errlen, "blocks.txt: %s drops %s, which isn't a block or item", bd->name, bd->drop);
			return false;
		}
		if (bd->rare[0] && item_by_name(bd->rare) < 0) {
			snprintf(err, errlen, "blocks.txt: %s's rare drop %s isn't a block or item", bd->name, bd->rare);
			return false;
		}
	}
	return true;
}
