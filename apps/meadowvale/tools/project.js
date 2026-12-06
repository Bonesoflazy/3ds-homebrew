// Meadowvale web tools: reading the game's own files. Shared by the map editor and the cutscene viewer, so both
// follow the source instead of keeping their own copies of the maps, villagers and tiles.
'use strict';

const MVP = (() => {

// ================================================================================================
// Parsing the game's source (pure functions: no DOM, so the test page can call them)
// ================================================================================================
const DIRS = { DIR_DOWN: 0, DIR_LEFT: 1, DIR_RIGHT: 2, DIR_UP: 3 };   // = rows of chars.png

function need(cond, msg) { if (!cond) throw new Error(msg); }

function stripComments(s) { return s.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/[^\n]*/g, ''); }

// #define NAME 123 from game.h
function parseDefine(src, name) {
	const m = src.match(new RegExp('#define\\s+' + name + '\\s+(-?\\d+)'));
	need(m, `game.h: can't find #define ${name}`);
	return parseInt(m[1], 10);
}

// The tile enum (T_GRASS ...) -> { T_GRASS: 0, ... }
function parseTileEnum(gameH) {
	const at = gameH.indexOf('T_GRASS');
	need(at >= 0, "game.h: can't find the tile enum (T_GRASS)");
	const open = gameH.lastIndexOf('enum', at), close = gameH.indexOf('};', at);
	const body = stripComments(gameH.slice(gameH.indexOf('{', open) + 1, close));
	const ids = {};
	let next = 0;
	for (const part of body.split(',')) {
		const m = part.trim().match(/^(T_\w+)(?:\s*=\s*(\d+))?$/);
		if (!m) continue;
		if (m[2] !== undefined) next = parseInt(m[2], 10);
		ids[m[1]] = next++;
	}
	need(ids.T_GRASS === 0 && ids.T_LAVA0 !== undefined, 'game.h: tile enum looks wrong');
	return ids;
}

// The body of a C function, from its signature to the closing brace at the start of a line
function funcBody(src, signature) {
	const i = src.indexOf(signature);
	need(i >= 0, `map.c: can't find ${signature}`);
	const j = src.indexOf('\n}', i);
	need(j >= 0, `map.c: can't find the end of ${signature}`);
	return src.slice(i, j);
}

// A switch of "case X: case Y: return Z;" -> Map(X -> Z), plus the default's return value
function parseCases(body, caseRe) {
	const re = new RegExp('case\\s+(' + caseRe + ')\\s*:|default\\s*:|return\\s+([A-Za-z_]\\w*)\\s*;', 'g');
	const map = new Map();
	let pending = [], isDefault = false, def = null, m;
	while ((m = re.exec(body))) {
		if (m[1] !== undefined) pending.push(m[1]);
		else if (m[0].startsWith('default')) isDefault = true;
		else {
			for (const k of pending) map.set(k, m[2]);
			if (isDefault) def = m[2];
			pending = []; isDefault = false;
		}
	}
	return { map, def };
}
const CHAR_CASE = "'(?:\\\\.|[^'\\\\])'";
const unquoteChar = q => q.length === 4 ? q[2] : q[1];

// Legend comments: "//   .  ground      ,  flowers     *  Mira's starpetals (...)"
function parseLegend(lines) {
	const out = [];
	for (const raw of lines) {
		const line = raw.replace(/^\s*\/\//, '');
		const re = /(\S)  (\S.*?)(?=\s{3,}\S  \S|\s*$)/g;
		let m;
		while ((m = re.exec(line))) out.push({ ch: m[1], name: m[2].trim() });
	}
	return out;
}

function legendLines(lines, startText, endText) {
	const s = lines.findIndex(l => l.includes(startText));
	need(s >= 0, `map.c: can't find the legend ("${startText}")`);
	const out = [];
	for (let i = s + 1; i < lines.length && !lines[i].includes(endText); i++)
		if (/^\s*\/\/\s{2,}\S/.test(lines[i])) out.push(lines[i]);
	return out;
}

// Line numbers of the quoted rows of a "static const char NAME[...] = {" array
function rowLines(lines, name) {
	const start = lines.findIndex(l => l.includes(name + '[') && l.includes('='));
	need(start >= 0, `map.c: can't find the ${name} array`);
	const idx = [];
	for (let i = start + 1; i < lines.length; i++) {
		if (lines[i].includes('};')) return idx;
		if (/^\s*"/.test(lines[i])) idx.push(i);
	}
	throw new Error(`map.c: ${name} never ends`);
}
const rowText = line => line.match(/"([^"]*)"/)[1];

function cUnescape(s) { return s.replace(/\\(.)/g, (_, c) => c === 'n' ? '\n' : c === 't' ? '\t' : c); }
function cEscape(s)   { return s.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\r?\n/g, '\\n'); }

// The block of sign entries: line numbers of "static const Sign signs[] = {" and its "};"
function signBlock(lines) {
	const start = lines.findIndex(l => /static\s+const\s+Sign\s+signs\s*\[\s*\]/.test(l));
	need(start >= 0, "map.c: can't find signs[]");
	for (let i = start + 1; i < lines.length; i++) if (lines[i].trim() === '};') return { start, end: i };
	throw new Error('map.c: signs[] never ends');
}
function parseSigns(lines) {
	const { start, end } = signBlock(lines);
	const signs = [];
	const re = /\{\s*(\d+)\s*,\s*(\d+)\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}/g;
	const text = lines.slice(start + 1, end).join('\n');
	let m;
	while ((m = re.exec(text))) signs.push({ x: +m[1], y: +m[2], text: cUnescape(m[3]) });
	return signs;
}

// Villagers' standing spots from npcs.c:  { "Tobin", "tobin",  2,    26,  8, DIR_DOWN, ...
function parseNpcs(npcsC) {
	const out = [];
	const re = /\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(DIR_\w+)/g;
	let m;
	while ((m = re.exec(stripComments(npcsC)))) out.push({ name: m[1], key: m[2], sheet: +m[3], x: +m[4], y: +m[5], dir: DIRS[m[6]] ?? 0 });
	return out;
}

// maps/reference.txt: "world|<row>|<text>" and "home|<row>|<text>"
function parseReference(text) {
	const ref = { world: [], home: [] };
	for (const line of text.split(/\r?\n/)) {
		const m = line.match(/^(world|home)\|(\d+)\|(.*)$/);
		if (m) ref[m[1]][+m[2]] = m[3];
	}
	return ref;
}
function formatReference(world, home) {
	return world.map((r, i) => `world|${i}|${r}\n`).join('') + home.map((r, i) => `home|${i}|${r}\n`).join('');
}

// Everything the editor needs, from the source files' text
function parseProject(files) {
	const T = parseTileEnum(files.gameH);
	const W = parseDefine(files.gameH, 'MAP_W'), H = parseDefine(files.gameH, 'MAP_H');
	const HW = parseDefine(files.gameH, 'HOME_W'), HH = parseDefine(files.gameH, 'HOME_H');
	const lines = files.mapC.split('\n');
	const tileOf = (name, where) => { need(T[name] !== undefined, `${where}: unknown tile ${name}`); return T[name]; };

	const worldCases = parseCases(funcBody(files.mapC, 'int map_tile_in('), CHAR_CASE);
	const homeCases  = parseCases(funcBody(files.mapC, 'static int home_tile('), CHAR_CASE);
	const baseCases  = parseCases(funcBody(files.mapC, 'int map_base_tile('), 'T_\\w+');
	const solidCases = parseCases(funcBody(files.mapC, 'bool map_solid('), 'T_\\w+');

	const charTiles = cases => {
		const m = new Map();
		for (const [q, t] of cases.map) m.set(unquoteChar(q), tileOf(t, 'map.c'));
		return { map: m, def: tileOf(cases.def, 'map.c') };
	};
	const base = new Map();
	for (const [a, b] of baseCases.map) base.set(tileOf(a, 'map_base_tile'), tileOf(b, 'map_base_tile'));
	const passable = new Set();
	for (const [a, v] of solidCases.map) if (v === 'false') passable.add(tileOf(a, 'map_solid'));

	const maps = {
		world: {
			label: 'World', w: W, h: H, outside: 'T',
			tiles: charTiles(worldCases),
			legend: parseLegend(legendLines(lines, 'Map legend', 'map_rows[')),
			rows: rowLines(lines, 'map_rows').map(i => rowText(lines[i])),
		},
		home: {
			label: 'House', w: HW, h: HH, outside: 'W',
			tiles: charTiles(homeCases),
			legend: parseLegend(legendLines(lines, 'Inside your house', 'home_rows[')),
			rows: rowLines(lines, 'home_rows').map(i => rowText(lines[i])),
		},
	};
	for (const [k, m] of Object.entries(maps)) {
		need(m.rows.length === m.h, `map.c: ${k} has ${m.rows.length} rows, expected ${m.h}`);
		m.rows.forEach((r, i) => need(r.length === m.w, `map.c: ${k} row ${i} is ${r.length} wide, expected ${m.w}`));
		need(m.legend.length > 0, `map.c: couldn't read the ${k} legend`);
	}
	let villageX = null;
	try { villageX = parseDefine(files.gameH, 'VILLAGE_MIN_TX'); } catch (e) { /* optional */ }
	let start = null;
	try { start = { x: parseDefine(files.gameH, 'PLAYER_START_TX'), y: parseDefine(files.gameH, 'PLAYER_START_TY') }; } catch (e) { /* optional */ }
	// Fixed spots in game.h (they don't move when the map is resized, so the editor checks they stay sensible)
	const spots = [];
	for (const [name, key, what] of [['PLAYER_START', 'world', 'where a new game starts'], ['WORLD_DOOR', 'world', 'where you come out of your house'], ['HOME_ENTRY', 'home', 'where you appear inside the house']]) {
		try { spots.push({ name, key, what, x: parseDefine(files.gameH, name + '_TX'), y: parseDefine(files.gameH, name + '_TY') }); } catch (e) { /* optional */ }
	}
	// The biggest maps the save file can hold (game.h SAVE_MAX_*). No limits found = resizing is off.
	let limits = null;
	try {
		limits = { world: { w: parseDefine(files.gameH, 'SAVE_MAX_MAP_W'), h: parseDefine(files.gameH, 'SAVE_MAX_MAP_H') },
		           home:  { w: parseDefine(files.gameH, 'SAVE_MAX_HOME_W'), h: parseDefine(files.gameH, 'SAVE_MAX_HOME_H') } };
	} catch (e) { /* older game.h */ }
	return {
		T, maps, base, passable, villageX, start, spots, limits,
		signs: parseSigns(lines),
		npcs: parseNpcs(files.npcsC),
		reference: files.reference ? parseReference(files.reference) : null,
	};
}

// Put edited rows and signs back into map.c's text. Throws if the file no longer has the expected shape.
function writeMapC(mapC, rows, signs) {
	const eol = mapC.includes('\r\n') ? '\r' : '';   // lines keep their \r when split on \n
	let lines = mapC.split('\n');
	for (const [name, key] of [['map_rows', 'world'], ['home_rows', 'home']]) {
		const idx = rowLines(lines, name), want = rows[key];
		need(want.length > 0 && want.every(r => r.length === want[0].length), `editor: ${key} rows aren't all the same width`);
		const sameShape = idx.length === want.length && idx.every((li, r) => rowText(lines[li]).length === want[r].length);
		if (sameShape) {   // the usual case: only the text inside the quotes changes
			idx.forEach((li, r) => { lines[li] = lines[li].replace(/"[^"]*"/, '"' + want[r] + '"'); });
			continue;
		}
		// The map was resized: write the rows out again in the style of the first one ("...", //  0  or  "...",)
		need(idx.length > 0 && idx[idx.length - 1] - idx[0] === idx.length - 1, `map.c: ${name}'s rows aren't on consecutive lines`);
		const first = lines[idx[0]], indent = first.slice(0, first.indexOf('"'));
		const numbered = /"\s*,\s*\/\/\s*\d+/.test(first);
		const fresh = want.map((row, r) => `${indent}"${row}",${numbered ? ' // ' + String(r).padStart(2, ' ') : ''}${eol}`);
		lines = lines.slice(0, idx[0]).concat(fresh, lines.slice(idx[idx.length - 1] + 1));
	}
	const { start, end } = signBlock(lines);
	const pad = n => String(n).padStart(2, ' ');
	const entries = signs.map(s => `\t{ ${pad(s.x)}, ${pad(s.y)}, "${cEscape(s.text)}" },${eol}`);
	lines = lines.slice(0, start + 1).concat(entries, lines.slice(end));
	return lines.join('\n');
}

// Put the map sizes into game.h's #defines (only the numbers change)
function writeGameH(gameH, dims) {
	let t = gameH;
	for (const [name, v] of [['MAP_W', dims.world.w], ['MAP_H', dims.world.h], ['HOME_W', dims.home.w], ['HOME_H', dims.home.h]]) {
		const re = new RegExp('(#define[ \\t]+' + name + '[ \\t]+)\\d+');
		need(re.test(t), `game.h: can't find #define ${name}`);
		t = t.replace(re, (_, a) => a + v);
	}
	return t;
}

// Grow or shrink a map on the right and bottom. keepBorder: the outermost column/row stays at the edge, so new space
// goes in just inside it (and shrinking removes the cells just inside it). Returns the new rows and an old->new
// coordinate function (null = cut off).
function resizeRows(rows, nw, nh, fill, keepBorder) {
	const w = rows[0].length, h = rows.length;
	const keep = keepBorder && w >= 2 && h >= 2 && nw >= 2 && nh >= 2;
	const mapX = x => keep ? (x === w - 1 ? nw - 1 : x < nw - 1 ? x : null) : (x < nw ? x : null);
	const mapY = y => keep ? (y === h - 1 ? nh - 1 : y < nh - 1 ? y : null) : (y < nh ? y : null);
	let out = rows.map((r, y) => {
		if (nw === w) return r;
		if (!keep) return nw > w ? r + fill.repeat(nw - w) : r.slice(0, nw);
		// top/bottom border rows grow with their own edge material (e.g. more trees), others with the fill tile
		const grow = (y === 0 || y === h - 1) ? r[w - 2] : fill;
		return nw > w ? r.slice(0, w - 1) + grow.repeat(nw - w) + r[w - 1] : r.slice(0, nw - 1) + r[w - 1];
	});
	if (nh !== h) {
		if (!keep) out = nh > h ? out.concat(Array(nh - h).fill(fill.repeat(nw))) : out.slice(0, nh);
		else {
			const inner = out[h - 2], edge = out[h - 1];
			const newRow = inner[0] + fill.repeat(nw - 2) + inner[nw - 1];   // keeps the left/right border
			out = nh > h ? out.slice(0, h - 1).concat(Array(nh - h).fill(newRow), [edge]) : out.slice(0, nh - 1).concat([edge]);
		}
	}
	return { rows: out, map: (x, y) => { const nx = mapX(x), ny = mapY(y); return nx === null || ny === null ? null : { x: nx, y: ny }; } };
}

// ================================================================================================
// File access
// ================================================================================================
async function dirProvider(dir) {
	async function handle(path, create) {
		const parts = path.split('/');
		let d = dir;
		for (const p of parts.slice(0, -1)) d = await d.getDirectoryHandle(p);
		return d.getFileHandle(parts[parts.length - 1], { create: !!create });
	}
	return {
		name: dir.name,
		async readText(p) { return (await (await handle(p)).getFile()).text(); },
		async exists(p)   { try { await handle(p); return true; } catch (e) { return false; } },
		async imageURL(p) { return URL.createObjectURL(await (await handle(p)).getFile()); },
		async modified(p) { return (await (await handle(p)).getFile()).lastModified; },
		async writeText(p, t) { const w = await (await handle(p, true)).createWritable(); await w.write(t); await w.close(); },
	};
}

// Remember the chosen folder between visits (IndexedDB can store the handle)
const idb = {
	open() { return new Promise((ok, bad) => { const r = indexedDB.open('meadowvale-map-editor', 1); r.onupgradeneeded = () => r.result.createObjectStore('kv'); r.onsuccess = () => ok(r.result); r.onerror = () => bad(r.error); }); },
	async get(k) { const db = await this.open(); return new Promise(ok => { const r = db.transaction('kv').objectStore('kv').get(k); r.onsuccess = () => ok(r.result); r.onerror = () => ok(undefined); }); },
	async set(k, v) { const db = await this.open(); return new Promise(ok => { const t = db.transaction('kv', 'readwrite'); t.objectStore('kv').put(v, k); t.oncomplete = ok; t.onerror = ok; }); },
};

function loadImage(url) {
	return new Promise((ok, bad) => { const i = new Image(); i.onload = () => ok(i); i.onerror = () => bad(new Error('could not load ' + url)); i.src = url; });
}

return { DIRS, need, stripComments, parseDefine, parseTileEnum, funcBody, parseCases, parseNpcs, parseReference, formatReference,
         parseProject, writeMapC, writeGameH, resizeRows, cUnescape, cEscape, dirProvider, idb, loadImage };
})();
