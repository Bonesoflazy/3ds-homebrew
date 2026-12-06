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

// ================================================================================================
// Game text shared by the cutscene viewer and the dialogue editor: the romfs/*.txt parsers, {variables},
// and the text box (the 3DS system font is stood in for by a PC font).
// ================================================================================================
Object.assign(MVP, (() => {
const { need } = MVP;
const WHO_PLAYER = -1, WHO_NARRATOR = -2, WHO_CAMERA_PLAYER = -3;
const DIR_DOWN = 0, DIR_LEFT = 1, DIR_RIGHT = 2, DIR_UP = 3;
const DIR_NAMES = { down: DIR_DOWN, left: DIR_LEFT, right: DIR_RIGHT, up: DIR_UP };
const FX = { none: 0, confetti: 1, sparkle: 2 };
const BD = { none: 0, earthrise: 1, eclipse: 2 };
const FONT = '"Segoe UI", Arial, sans-serif', FONT_PX = 24, LINE_PX = 30;   // the 3DS system font at scale 1, roughly

function defNum(src, name, file) {
	const m = src.match(new RegExp('#define\\s+' + name + '\\s+\\(?\\s*(-?[\\d.]+)f?'));
	need(m, `${file}: can't find #define ${name}`);
	return parseFloat(m[1]);
}

// "[section]" + "key = value" (# comments). Repeated keys (spot, prop) are kept in order.
function parseIni(text) {
	const out = [];
	let cur = null;
	text.replace(/^﻿/, '').split(/\r?\n/).forEach((raw, i) => {
		const s = raw.replace(/#.*/, '').trim();
		if (!s) return;
		const sec = s.match(/^\[([^\]]+)\]/);
		if (sec) { cur = { key: sec[1].trim(), line: i + 1, vals: {} }; out.push(cur); return; }
		const kv = s.match(/^([A-Za-z_]+)\s*=\s*(.*)$/);
		if (kv && cur) (cur.vals[kv[1].toLowerCase()] = cur.vals[kv[1].toLowerCase()] || []).push(kv[2].trim());
	});
	return out;
}
const iniOne = (sec, k, d) => sec.vals[k] ? sec.vals[k][sec.vals[k].length - 1] : d;
const clockMin = v => { const m = /^(\d+):(\d+)$/.exec(v || ''); return m ? +m[1] * 60 + +m[2] : null; };
const formatClock = m => `${String(Math.floor(m / 60) % 24).padStart(2, '0')}:${String(Math.floor(m) % 60).padStart(2, '0')}`;
const npcIndex = (npcs, key) => npcs.findIndex(n => n.key.toLowerCase() === String(key).toLowerCase());

function parseFestivals(text, npcs) {
	return parseIni(text).map(s => {
		const f = {
			key: s.key, name: iniOne(s, 'name', s.key), host: npcIndex(npcs, iniOne(s, 'host', '')),
			opens: clockMin(iniOne(s, 'opens', '9:00')) ?? 540, finale: clockMin(iniOne(s, 'finale', '15:00')) ?? 900,
			activity: iniOne(s, 'activity', 'none').toLowerCase(), huntItem: iniOne(s, 'hunt_item', ''), huntCount: +iniOne(s, 'hunt_count', '0'),
			prize: iniOne(s, 'prize', '0 0 0').split(/\s+/).map(Number), votes: iniOne(s, 'votes', '0 0').split(/\s+/).map(Number),
			rivals: iniOne(s, 'rivals', '').split(/\s+/).filter(Boolean), gerald: /^(yes|true|1)$/i.test(iniOne(s, 'gerald', 'no')),
			spots: new Map(), props: [],
		};
		for (const v of s.vals.spot || []) { const [who, x, y] = v.split(/\s+/); const n = npcIndex(npcs, who); if (n >= 0) f.spots.set(n, { x: +x, y: +y }); }
		for (const v of s.vals.prop || []) { const [name, tile, x, y] = v.split(/\s+/); f.props.push({ name, tile: +tile, x: +x, y: +y }); }
		return f;
	});
}

// cutscenes.txt, parsed the way festival.c does (same commands, same warnings)
function parseCutscenes(text, npcs) {
	const scripts = [], warnings = [];
	const warn = (line, msg) => warnings.push({ line, msg });
	const who = w => {
		const l = w.toLowerCase();
		if (l === 'player' || l === 'you') return { who: WHO_PLAYER, bad: false };
		const n = npcIndex(npcs, l);
		return n >= 0 ? { who: n, bad: false } : { who: WHO_NARRATOR, bad: true };
	};
	let cur = null;
	text.replace(/^﻿/, '').split(/\r?\n/).forEach((raw, i) => {
		const line = i + 1, s = raw.replace(/^[ \t]+/, '');
		if (!s.trim() || s[0] === '#') return;
		if (s[0] === '[') {
			const close = s.indexOf(']');
			if (close < 0) { warn(line, 'missing ] in section name'); return; }
			cur = { name: s.slice(1, close).trim(), line, cmds: [] };
			scripts.push(cur);
			return;
		}
		if (!cur) { warn(line, 'command before the first [section]'); return; }
		const m = s.match(/^(\S+)(?:[ \t]+(\S+))?[ \t]*(.*)$/);
		const op = m[1].toLowerCase(), w = m[2], rest = m[3] || '';
		if (!w) { warn(line, `'${m[1]}' needs more`); return; }
		const words = rest.split(/[ \t]+/).filter(Boolean);
		const c = { op, who: 0, other: 0, a: 0, b: 0, nowait: false, text: null, speaker: null, line, src: s.trimEnd() };
		if (op === 'say') {
			c.text = rest;
			if (!c.text) { warn(line, 'say needs: who text'); return; }
			if (w.toLowerCase() !== 'narrator') {
				const r = who(w);
				c.speaker = r.who === WHO_PLAYER ? 'You' : !r.bad ? npcs[r.who].name : w[0].toUpperCase() + w.slice(1);
			}
		} else if (op === 'walk' || op === 'place') {
			const r = who(w);
			if (r.bad || words.length < 2) { warn(line, `${op} needs: player-or-villager x y`); return; }
			Object.assign(c, { who: r.who, a: parseInt(words[0], 10) || 0, b: parseInt(words[1], 10) || 0, nowait: (words[2] || '').toLowerCase() === 'nowait' });
		} else if (op === 'face') {
			const r = who(w);
			if (r.bad || !words[0]) { warn(line, 'face needs: who direction (or who to face)'); return; }
			c.who = r.who;
			const d = DIR_NAMES[words[0].toLowerCase()];
			if (d !== undefined) { c.a = d; c.other = -100; }
			else {
				const t = who(words[0]);
				if (t.bad) { warn(line, `face: '${words[0]}' isn't a direction or someone to face`); return; }
				c.other = t.who;
			}
		} else if (op === 'wait') {
			c.a = Math.trunc((parseFloat(w) || 0) * 60);
		} else if (op === 'effect') {
			const k = w.toLowerCase();
			if (k === 'earthrise') { warn(line, 'Earthrise is a backdrop now: backdrop earthrise'); return; }
			if (!(k in FX)) { warn(line, 'effect must be confetti, sparkle or none'); return; }
			c.other = FX[k];
		} else if (op === 'backdrop') {
			const k = w.toLowerCase();
			if (!(k in BD)) { warn(line, 'backdrop must be earthrise, eclipse or none'); return; }
			c.other = BD[k];
		} else if (op === 'camera') {
			if (w.toLowerCase() === 'player') c.other = WHO_CAMERA_PLAYER;
			else {
				if (!words[0]) { warn(line, 'camera needs: x y  (or: camera player)'); return; }
				c.a = parseInt(w, 10) || 0; c.b = parseInt(words[0], 10) || 0;
			}
		} else if (op === 'fade') {
			const k = w.toLowerCase();
			if (k !== 'out' && k !== 'in') { warn(line, 'fade must be out or in'); return; }
			c.other = k === 'out' ? 1 : 0;
		} else {
			warn(line, `unknown command '${m[1]}'`);
			return;
		}
		cur.cmds.push(c);
	});
	return { scripts: scripts.filter(s => s.cmds.length), warnings };
}

// talk_expand from content.c: {a|b|c} picks one option, {name} is a variable, anything else stays as typed.
// pick: 'random' (like the game), 'first', 'longest' (the worst case, for checking a line fits), or a number n
// (choice k of a line takes option n + k, so counting n up steps through the options).
function expandVars(s, vars, pick) {
	let out = '', i = 0, nth = 0;
	while (i < s.length) {
		const close = s[i] === '{' ? s.indexOf('}', i) : -1;
		if (close < 0) { out += s[i++]; continue; }
		const inner = s.slice(i + 1, close);
		let rep = null;
		if (inner.includes('|')) {
			const o = inner.split('|');
			rep = pick === 'first' ? o[0] : pick === 'longest' ? o.reduce((a, b) => b.length > a.length ? b : a)
			    : typeof pick === 'number' ? o[(pick + nth++) % o.length] : o[Math.floor(Math.random() * o.length)];
		}
		else { const k = Object.keys(vars).find(k => k.toLowerCase() === inner.toLowerCase()); if (k !== undefined) rep = vars[k]; }
		if (rep === null) { out += s[i++]; continue; }
		out += rep;
		i = close + 1;
	}
	return out;
}

// ================================================================================================
// Text (a PC font standing in for the 3DS system font)
// ================================================================================================
let measureCtx = null;
function textWidth(s, scale) {
	measureCtx = measureCtx || document.createElement('canvas').getContext('2d');
	measureCtx.font = `${FONT_PX * scale}px ${FONT}`; return measureCtx.measureText(s).width; }
// wrap_text from play.c: words go on the line until it would be wider than width
function wrapText(s, scale, width) {
	const out = [];
	for (const para of s.split('\n')) {
		let line = '';
		for (const word of para.split(' ').filter(w => w !== '')) {
			const trial = line ? line + ' ' + word : word;
			if (line && textWidth(trial, scale) > width) { out.push(line); line = word; } else line = trial;
		}
		out.push(line);
	}
	return out.join('\n');
}
function drawText(ctx, s, x, y, scale, rgba, align) {
	ctx.font = `${FONT_PX * scale}px ${FONT}`; ctx.textBaseline = 'top'; ctx.textAlign = align || 'left';
	ctx.fillStyle = css(rgba);
	s.split('\n').forEach((l, i) => ctx.fillText(l, x, y + i * LINE_PX * scale));
}
const css = c => `rgba(${c[0]},${c[1]},${c[2]},${(c[3] ?? 255) / 255})`;

// draw_panel from gfx.c: a 9-slice box from ui.png cell p (cell px square, corner px fixed, drawn at uiScale)
function drawPanel(ctx, ui, p, x, y, w, h, cell = 16, corner = 4, uiScale = 2) {
	const C = corner, per = Math.floor(ui.width / cell);
	let s = uiScale;
	if (w < 2 * C * s || h < 2 * C * s) s = 1;
	const cw = Math.min(C * s, w / 2), ch = Math.min(C * s, h / 2);
	const px = (p % per) * cell, py = Math.floor(p / per) * cell, m = cell - 2 * C;
	const sxs = [0, C, cell - C], sws = [C, m, C];
	const dxs = [x, x + cw, x + w - cw], dws = [cw, w - 2 * cw, cw];
	const dys = [y, y + ch, y + h - ch], dhs = [ch, h - 2 * ch, ch];
	for (let r = 0; r < 3; r++) for (let k = 0; k < 3; k++)
		if (dws[k] > 0 && dhs[r] > 0) ctx.drawImage(ui, px + sxs[k], py + sxs[r], sws[k], sws[r], dxs[k], dys[r], dws[k], dhs[r]);
}

// romfs/ui_colors.txt ("name = R G B [A]"), over gfx.c's defaults
function parseUiColors(text) {
	const col = { box_text: [34, 28, 40, 255], name_text: [34, 28, 40, 255], bottom_bg: [36, 40, 56, 255], hud_dim: [170, 190, 170, 255] };
	for (const raw of (text || '').split(/\r?\n/)) {
		const m = raw.replace(/#.*/, '').match(/^\s*([a-z_]+)\s*=\s*(\d+)\s+(\d+)\s+(\d+)(?:\s+(\d+))?/);
		if (m) col[m[1]] = [+m[2], +m[3], +m[4], m[5] === undefined ? 255 : +m[5]];
	}
	return col;
}

return { WHO_PLAYER, WHO_NARRATOR, WHO_CAMERA_PLAYER, DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_UP, DIR_NAMES, FX, BD, FONT, FONT_PX, LINE_PX,
         defNum, parseIni, iniOne, clockMin, formatClock, npcIndex, parseFestivals, parseCutscenes, expandVars, textWidth, wrapText,
         drawText, css, drawPanel, parseUiColors };
})());
