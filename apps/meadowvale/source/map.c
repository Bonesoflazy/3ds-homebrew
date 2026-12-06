#include "game.h"

// Map legend (one char per 16x16 tile, every row exactly MAP_W chars):
//   .  ground      ,  flowers     *  Mira's starpetals (trampling them upsets her)
//   =  path        :  sand        ~  lava        #  bridge
//   T  tree        o  rock        f  fence       s  sign        G  Gerald (a rock; Pip's favorite)
//   a  Aaron (a rock; pretty dull)
//   r  roof        e  roof eave   w  wall        n  window      d  door
//   D  your front door (go inside)               g  farm gate (locked until the elder gives you the farm)
//   F  farmland                                  X  overgrown farmland (usable after leasing it from Tobin)
//   h  festival gate (open on festival days; festival grounds are the rows below it)
//   L  lantern post                              +  festival stage
static const char map_rows[MAP_H][MAP_W + 1] = {
	"TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT~~TTTTTTTT", //  0
	"T....a......T.....T..,.....T...........,....T...~~:....T.T", //  1
	"T.................T.............................~~:.....oT", //  2
	"T..rrrrrL.......L.T...rrrrr.....T...rrrrr.......~~::.....T", //  3
	"T..rrrrr.FFFFFFF..T...rrrrr.........rrrrr....T..~~:......T", //  4
	"T..eeeee.FFFFFFF..T...eeeee.........eeeee.......~~:..o...T", //  5
	"T..wnDnw.FFFFFFF..T...wndnw.........wnwdw..,....~~:......T", //  6
	"T....=...FFFFFFF..T.....=..............=........~~:......T", //  7
	"T....=...FFFFFFF..T.....=.........****.=.***....~~::.....T", //  8
	"T....=...FFFFFFF..T.....=.........****.=.***....~~:......T", //  9
	"T....=..L.......L.T.....=.........ffff.=.ffff...~~:...o..T", // 10
	"T....=............T.....=..............=........~~:......T", // 11
	"T....=............T.....=..............=........~~:......T", // 12
	"T....=..L.........Ts.L..=....s.........=........~~:.s.L..T", // 13
	"T=================g=============================##=======T", // 14
	"T=================g=============================##=======T", // 15
	"T.................T.........=..L.........L......~~:......T", // 16
	"T....o..L.......L.T...rrrrr.=...................~~::.....T", // 17
	"T........XXXXXXX..T...rrrrr.=............,......~~:......T", // 18
	"T........XXXXXXX..T...eeeee.=...................~~:..G...T", // 19
	"T..T.....XXXXXXX..T...wndnw.=.......:::::::::...~~:......T", // 20
	"T........XXXXXXX..T.....=...=.......:~~~~~~~:...~~:......T", // 21
	"T........XXXXXXX..T.....=====L......:~~~~~~~:...~~:......T", // 22
	"T.......L.......L.T.......=.........:~~~~~~~:.,.~~:......T", // 23
	"T.......o.........T..,....=....s....:~~~~~~~:...~~::.....T", // 24
	"T..........T......T.......=.........:::::::::...~~:..o...T", // 25
	"T.................T....o..=...................,.~~:......T", // 26
	"T....,............T......,=.....T...............~~:...,..T", // 27
	"T.................T......L=s................T...~~:......T", // 28
	"TTTTTTTTTTTTTTTTTTTTTTTTTThTTTTTTTTTTTTTTTTTTTTT~~TTTTTTTT", // 29
	"TTTTTTTTTTTTTTTTTTTTTTTTTT=TTTTTTTTTTTTTTTTTTTTT~~:TTTTTTT", // 30
	"TTTTTTTTTTTTTTTTTTTTTTT.,.=..,TTTTTTTTTTTTTTTTTT~~:TTTTTTT", // 31
	"TTTTTTTTTTTTTTTTTTTT.,....=..L+++++L.....,....::~~:TTTTTTT", // 32
	"TTTTTTTTTTTTTTTTTTTT......=...+++++.........,.::~~:TTTTTTT", // 33
	"TTTTTTTTTTTTTTTTTTTT..L...=...........,.......::~~:TTTTTTT", // 34
	"TTTTTTTTTTTTTTTTTTTT.=========================::~~:TTTTTTT", // 35
	"TTTTTTTTTTTTTTTTTTTT....,........,......L.....::~~:TTTTTTT", // 36
	"TTTTTTTTTTTTTTTTTTTT.........,.............,..::~~:TTTTTTT", // 37
	"TTTTTTTTTTTTTTTTTTTT..........................::~~:TTTTTTT", // 38
	"TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT~~TTTTTTTT", // 39
};

// Inside your house. Legend (its own, separate from the world's):
//   .  floor     W  wall      H  shelf on the wall     B  bed (sleep here)    t  table
//   P  plant     R  rug       E  doormat (step on it to go outside)    N  note on the wall (farming guide)
static const char home_rows[HOME_H][HOME_W + 1] = {
	"WWNHWWWWWHWW",
	"WB........PW",
	"W..........W",
	"W...RRRR...W",
	"W...RRRRt..W",
	"W..........W",
	"WWWWWEWWWWWW",
};

static int cur_map = MAP_WORLD;

void map_set(int map)  { cur_map = map == MAP_HOME ? MAP_HOME : MAP_WORLD; }
int  map_current(void) { return cur_map; }
int  map_w(void)       { return cur_map == MAP_HOME ? HOME_W : MAP_W; }
int  map_h(void)       { return cur_map == MAP_HOME ? HOME_H : MAP_H; }

static char char_in(int map, int tx, int ty)
{
	if (map == MAP_HOME) {
		if (tx < 0 || ty < 0 || tx >= HOME_W || ty >= HOME_H) return 'W';
		return home_rows[ty][tx];
	}
	if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H) return 'T';
	return map_rows[ty][tx];
}

char map_char(int tx, int ty) { return char_in(cur_map, tx, ty); }
char map_char_in(int map, int tx, int ty) { return char_in(map, tx, ty); }

static int home_tile(char c)
{
	switch (c) {
	case '.': return T_FLOOR;
	case 'B': return T_BED;
	case 't': return T_TABLE;
	case 'P': return T_PLANT;
	case 'H': return T_SHELF;
	case 'N': return T_NOTE;
	case 'R': return T_RUG;
	case 'E': return T_EXIT;
	default:  return T_IWALL;
	}
}

int map_tile(int tx, int ty) { return map_tile_in(cur_map, tx, ty); }

int map_tile_in(int map, int tx, int ty)
{
	char c = char_in(map, tx, ty);
	if (map == MAP_HOME) return home_tile(c);
	switch (c) {
	case '.': return T_GRASS;
	case ',': case '*': return T_FLOWERS;
	case '=': return T_PATH;
	case ':': return T_SAND;
	case '~': return T_LAVA0;
	case '#': return T_BRIDGE;
	case 'o': case 'G': case 'a': return T_ROCK;
	case 'f': return T_FENCE;
	case 's': return T_SIGN;
	case 'r': return T_ROOF;
	case 'e': return T_EAVE;
	case 'w': return T_WALL;
	case 'n': return T_WINDOW;
	case 'd': case 'D': return T_DOOR;
	case 'g': return T_GATE;
	case 'F': return T_FARMLAND;
	case 'X': return T_RUBBLE;
	case 'h': return T_GATE;
	case 'L': return T_LANTERN;
	case '+': return T_STAGE;
	default:  return T_TREE;   // 'T' and anything unexpected (incl. short rows)
	}
}

// These only mean something outdoors
static bool world_char_is(int tx, int ty, char want) { return cur_map == MAP_WORLD && map_char(tx, ty) == want; }
bool map_is_farmland(int tx, int ty) { return world_char_is(tx, ty, 'F') || world_char_is(tx, ty, 'X'); }
bool map_is_field2(int tx, int ty)   { return world_char_is(tx, ty, 'X'); }
bool map_is_gate(int tx, int ty)     { return world_char_is(tx, ty, 'g'); }
bool map_is_fest_gate(int tx, int ty){ return world_char_is(tx, ty, 'h'); }
bool map_is_home_door(int tx, int ty){ return world_char_is(tx, ty, 'D'); }
bool map_is_garden(int tx, int ty)   { return world_char_is(tx, ty, '*'); }
bool map_is_gerald(int tx, int ty)   { return world_char_is(tx, ty, 'G'); }
bool map_is_aaron(int tx, int ty)    { return world_char_is(tx, ty, 'a'); }

// Pip's rocks: every rock on the world map. Numbered village rocks first (top to bottom, left to right), then the
// farm's, so saves from when only village rocks counted keep their "already greeted" bits.
static bool is_rock_char(char c) { return c == 'o' || c == 'G' || c == 'a'; }

int map_rock(int tx, int ty)
{
	if (cur_map != MAP_WORLD || !is_rock_char(map_char(tx, ty))) return -1;
	int index = 0;
	for (int pass = 0; pass < 2; pass++)
		for (int y = 0; y < MAP_H; y++)
			for (int x = pass ? 0 : VILLAGE_MIN_TX; x < (pass ? VILLAGE_MIN_TX : MAP_W); x++) {
				if (x == tx && y == ty) return index;
				index += is_rock_char(map_rows[y][x]);
			}
	return -1;
}

// The festival grounds: every world row below the festival gate ('h'). -1 if the map has no festival gate.
int map_fest_gate_row(void)
{
	static int row = -2;
	if (row == -2) {
		row = -1;
		for (int y = 0; y < MAP_H && row < 0; y++)
			for (int x = 0; x < MAP_W; x++) if (map_rows[y][x] == 'h') { row = y; break; }
	}
	return row;
}

bool map_in_fest_area(int tx, int ty) { int r = map_fest_gate_row(); return r >= 0 && ty > r && tx >= 0 && tx < MAP_W && ty < MAP_H; }

int map_rock_count(void)
{
	int n = 0;
	for (int y = 0; y < MAP_H; y++)
		for (int x = 0; x < MAP_W; x++) n += is_rock_char(map_rows[y][x]);
	return n;
}

// Object tiles are drawn with a transparent background on top of another tile,
// so changing the ground art changes it everywhere.
int map_base_tile(int tile)
{
	switch (tile) {
	case T_TREE: case T_ROCK: case T_FENCE: case T_SIGN: case T_LANTERN:
		return T_GRASS;
	case T_GATE:
		return T_PATH;
	case T_RUBBLE:
		return T_FARMLAND;
	case T_BED: case T_TABLE: case T_PLANT: case T_EXIT:
		return T_FLOOR;
	case T_SHELF: case T_NOTE:
		return T_IWALL;
	default:
		return -1;
	}
}

// Static collision only. The gate is solid here; play.c opens it once you own the farm.
bool map_solid(int tx, int ty)
{
	switch (map_tile(tx, ty)) {
	case T_GRASS: case T_FLOWERS: case T_PATH: case T_SAND: case T_BRIDGE:
	case T_FARMLAND: case T_RUBBLE: case T_STAGE:
	case T_FLOOR: case T_RUG: case T_EXIT:
		return false;
	default:
		return true;
	}
}

u32 map_minimap_color(int tile)
{
	// Roughly the average colour of each tile in gfx/tiles.png - update if the art changes a lot.
	switch (tile) {
	case T_GRASS:    return C2D_Color32(138, 138, 145, 255);
	case T_FLOWERS:  return C2D_Color32(150, 150, 156, 255);
	case T_PATH:     return C2D_Color32(203, 172, 120, 255);
	case T_SAND:     return C2D_Color32(238, 222, 164, 255);
	case T_LAVA0:
	case T_LAVA1:    return C2D_Color32(255,  99,  30, 255);
	case T_BRIDGE:   return C2D_Color32( 79, 153,  42, 255);
	case T_STAGE:    return C2D_Color32(176, 120,  70, 255);
	case T_LANTERN:  return C2D_Color32(250, 200,  90, 255);
	case T_TREE:     return C2D_Color32( 59,  94,  52, 255);
	case T_ROCK:     return C2D_Color32(110, 108, 117, 255);
	case T_FENCE:
	case T_SIGN:
	case T_GATE:     return C2D_Color32( 79, 116,  66, 255);
	case T_ROOF:
	case T_EAVE:     return C2D_Color32(141,  70, 208, 255);
	case T_FARMLAND: return C2D_Color32(112,  92,  98, 255);
	case T_RUBBLE:   return C2D_Color32( 98,  98,  92, 255);
	case T_FLOOR:
	case T_EXIT:     return C2D_Color32(156, 116,  86, 255);
	case T_RUG:      return C2D_Color32(150,  70, 110, 255);
	case T_IWALL:
	case T_SHELF:
	case T_NOTE:     return C2D_Color32( 90, 130,  84, 255);
	case T_BED:
	case T_TABLE:
	case T_PLANT:    return C2D_Color32( 70,  60,  80, 255);
	default:         return C2D_Color32(116, 194,  86, 255);  // walls, windows, doors
	}
}

typedef struct { int tx, ty; const char* text; } Sign;

static const Sign signs[] = {
	{ 19, 13, "OLD FARM\nProperty of whoever the elder says. Currently: nobody." },
	{ 29, 13, "MEADOWVALE COLONY\nPopulation: 4 (and a lot of lava fish, allegedly)" },
	{ 52, 13, "EAST BANK\nQuiet lava-fishing spot. Please keep all of your voices down." },
	{ 31, 24, "MOLTEN POND\nNo swimming. Seriously. It's lava." },
	{ 27, 28, "FESTIVAL GROUNDS\nThe gate opens on festival days. Ask around the village to find out when the next one is!" },
};

const char* map_sign_text(int tx, int ty)
{
	for (unsigned i = 0; i < sizeof(signs) / sizeof(signs[0]); i++)
		if (signs[i].tx == tx && signs[i].ty == ty) return signs[i].text;
	return NULL;
}
