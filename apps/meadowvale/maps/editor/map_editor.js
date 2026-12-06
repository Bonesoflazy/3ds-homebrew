// Meadowvale map editor. Runs in Edge/Chrome from a local file; reads and writes the app folder through the
// File System Access API. Everything about the maps (legend, which tile each character draws, object tiles'
// backgrounds, solidity, map sizes, villager spots, signs) is parsed from the game's own source, so the editor
// follows the code instead of keeping its own copy.
//
// Saving rewrites ONLY the text between the quotes of each map row (rows never change length) and the
// entries of signs[] in source/map.c. Everything else in the file is left byte-for-byte as it was.
'use strict';

const ME = (() => {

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

// ================================================================================================
// The editor
// ================================================================================================
const $ = id => document.getElementById(id);
const S = {
	fs: null, proj: null, tilesImg: null, charsImg: null,
	rows: null, signs: null,            // what's being edited
	disk: null,                         // { rows, signs } as last loaded/saved (to spot outside edits and unsaved work)
	mapKey: 'world', tool: 'brush', cur: { world: '.', home: '.' },
	zoom: 2, undo: [], redo: [], dirty: false,
	hover: null, drag: null, selSign: null, lavaAlt: false, flash: null,
};
const ZOOMS = [1, 1.5, 2, 3, 4];

function snapshot() { return { rows: { world: S.rows.world.slice(), home: S.rows.home.slice() }, signs: S.signs.map(s => ({ ...s })) }; }
function restore(snap) { S.rows = { world: snap.rows.world.slice(), home: snap.rows.home.slice() }; S.signs = snap.signs.map(s => ({ ...s })); }
function sameState(a, b) { return JSON.stringify(a) === JSON.stringify(b); }

function status(msg, cls) { const el = $('status'); el.textContent = msg; el.className = cls || ''; }

async function openProject(fs) {
	need(await fs.exists('source/map.c'), `"${fs.name}" isn't the meadowvale folder (no source/map.c). Choose apps\\meadowvale.`);
	const files = {
		mapC: await fs.readText('source/map.c'),
		gameH: await fs.readText('source/game.h'),
		npcsC: await fs.readText('source/npcs.c'),
		reference: (await fs.exists('maps/reference.txt')) ? await fs.readText('maps/reference.txt') : null,
	};
	const proj = parseProject(files);
	const [tilesImg, charsImg] = await Promise.all([loadImage(await fs.imageURL('gfx/tiles.png')), loadImage(await fs.imageURL('gfx/chars.png'))]);
	Object.assign(S, { fs, proj, tilesImg, charsImg, undo: [], redo: [], selSign: null, drag: null });
	S.rows = { world: proj.maps.world.rows.slice(), home: proj.maps.home.rows.slice() };
	// A map's size is whatever its rows are now (so resizing, undo and redo just work)
	for (const k of ['world', 'home']) {
		Object.defineProperty(proj.maps[k], 'w', { get: () => S.rows[k][0].length, configurable: true });
		Object.defineProperty(proj.maps[k], 'h', { get: () => S.rows[k].length, configurable: true });
	}
	S.signs = proj.signs.map(s => ({ ...s }));
	S.disk = snapshot();
	for (const k of ['world', 'home']) if (!proj.maps[k].legend.some(l => l.ch === S.cur[k])) S.cur[k] = proj.maps[k].legend[0].ch;
	$('start').style.display = 'none';
	['btnReload', 'btnSave'].forEach(id => $(id).disabled = false);
	buildTabs(); buildPalette(); setDirty(); refresh();
	status(`Opened ${fs.name}: world ${proj.maps.world.w}x${proj.maps.world.h}, house ${proj.maps.home.w}x${proj.maps.home.h}, ${proj.signs.length} signs, ${proj.npcs.length} villagers.`);
}

function cell(key, x, y) {
	const m = S.proj.maps[key];
	if (x < 0 || y < 0 || x >= m.w || y >= m.h) return m.outside;
	return S.rows[key][y][x];
}
function tileFor(key, ch) { const t = S.proj.maps[key].tiles; return t.map.has(ch) ? t.map.get(ch) : t.def; }
function legendName(key, ch) { const l = S.proj.maps[key].legend.find(e => e.ch === ch); return l ? l.name : '(not in the legend)'; }
function signAt(x, y) { return S.signs.find(s => s.x === x && s.y === y); }

// ---- drawing -----------------------------------------------------------------------------------
function blitTile(ctx, id, dx, dy, size) {
	const cols = Math.floor(S.tilesImg.width / 16);
	ctx.drawImage(S.tilesImg, (id % cols) * 16, Math.floor(id / cols) * 16, 16, 16, dx, dy, size, size);
}
function drawCellTile(ctx, key, ch, dx, dy, size, animate) {
	let id = tileFor(key, ch);
	if (animate && S.lavaAlt && id === S.proj.T.T_LAVA0 && S.proj.T.T_LAVA1 !== undefined) id = S.proj.T.T_LAVA1;
	const base = S.proj.base.get(id);
	if (base !== undefined) blitTile(ctx, base, dx, dy, size);
	blitTile(ctx, id, dx, dy, size);
}

let drawQueued = false;
function draw() { if (!drawQueued) { drawQueued = true; requestAnimationFrame(() => { drawQueued = false; drawNow(); }); } }

function drawNow() {
	if (!S.proj) return;
	const key = S.mapKey, m = S.proj.maps[key], z = S.zoom, ts = 16 * z;
	const cv = $('map'), ctx = cv.getContext('2d');
	if (cv.width !== m.w * ts || cv.height !== m.h * ts) { cv.width = m.w * ts; cv.height = m.h * ts; }
	ctx.imageSmoothingEnabled = false;
	ctx.clearRect(0, 0, cv.width, cv.height);
	const animate = $('optLava').checked;
	for (let y = 0; y < m.h; y++) for (let x = 0; x < m.w; x++) drawCellTile(ctx, key, S.rows[key][y][x], x * ts, y * ts, ts, animate);

	if ($('optGrid').checked) {
		ctx.strokeStyle = 'rgba(0,0,0,0.22)'; ctx.lineWidth = 1; ctx.beginPath();
		for (let x = 1; x < m.w; x++) { ctx.moveTo(x * ts + .5, 0); ctx.lineTo(x * ts + .5, cv.height); }
		for (let y = 1; y < m.h; y++) { ctx.moveTo(0, y * ts + .5); ctx.lineTo(cv.width, y * ts + .5); }
		ctx.stroke();
	}
	if ($('optZones').checked && key === 'world' && S.proj.villageX) {
		const x = S.proj.villageX * ts;
		ctx.save(); ctx.setLineDash([6, 5]); ctx.strokeStyle = 'rgba(255,216,107,0.8)'; ctx.lineWidth = 2;
		ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, cv.height); ctx.stroke(); ctx.restore();
		label(ctx, 'farm', x - 6, 4, 'right'); label(ctx, 'village', x + 6, 4, 'left');
	}
	if ($('optLetters').checked) {
		ctx.font = `bold ${Math.max(9, 6 * z)}px Consolas, monospace`; ctx.textAlign = 'left'; ctx.textBaseline = 'top';
		for (let y = 0; y < m.h; y++) for (let x = 0; x < m.w; x++) {
			const ch = S.rows[key][y][x];
			ctx.fillStyle = 'rgba(0,0,0,0.7)'; ctx.fillText(ch, x * ts + 3, y * ts + 2);
			ctx.fillStyle = '#ffe9a0'; ctx.fillText(ch, x * ts + 2, y * ts + 1);
		}
	}
	if ($('optNpcs').checked && key === 'world') {
		const people = S.proj.npcs.map(n => ({ ...n }));
		if (S.proj.start) people.push({ name: 'You (start)', sheet: 0, x: S.proj.start.x, y: S.proj.start.y, dir: 1 });
		for (const p of people) {
			ctx.drawImage(S.charsImg, p.sheet * 48, p.dir * 16, 16, 16, p.x * ts, p.y * ts, ts, ts);
			label(ctx, p.name, p.x * ts + ts / 2, p.y * ts - 2, 'center', true);
		}
	}
	if ($('optChanges').checked && S.proj.reference) {
		const ref = S.proj.reference[key];
		ctx.strokeStyle = '#ff3df2'; ctx.lineWidth = 2;
		for (let y = 0; y < m.h; y++) for (let x = 0; x < m.w; x++)
			if (!ref[y] || ref[y][x] !== S.rows[key][y][x]) ctx.strokeRect(x * ts + 1, y * ts + 1, ts - 2, ts - 2);
	}
	if (S.selSign && key === 'world') {
		ctx.strokeStyle = '#7be08a'; ctx.lineWidth = 3; ctx.strokeRect(S.selSign.x * ts + 1.5, S.selSign.y * ts + 1.5, ts - 3, ts - 3);
	}
	if (S.flash && S.flash.key === key) {
		ctx.strokeStyle = '#ffffff'; ctx.lineWidth = 3; ctx.strokeRect(S.flash.x * ts - 3, S.flash.y * ts - 3, ts + 6, ts + 6);
	}
	// cursor / rectangle preview
	if (S.hover) {
		let x0 = S.hover.x, y0 = S.hover.y, x1 = x0, y1 = y0;
		if (S.drag && S.drag.tool === 'rect') { x0 = Math.min(S.drag.x, S.hover.x); x1 = Math.max(S.drag.x, S.hover.x); y0 = Math.min(S.drag.y, S.hover.y); y1 = Math.max(S.drag.y, S.hover.y); }
		if (S.tool !== 'pick') {
			ctx.globalAlpha = 0.6;
			for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) drawCellTile(ctx, key, S.cur[key], x * ts, y * ts, ts, false);
			ctx.globalAlpha = 1;
		}
		ctx.strokeStyle = '#ffd86b'; ctx.lineWidth = 2;
		ctx.strokeRect(x0 * ts + 1, y0 * ts + 1, (x1 - x0 + 1) * ts - 2, (y1 - y0 + 1) * ts - 2);
	}
}

function label(ctx, text, x, y, align, above) {
	ctx.font = '600 11px "Segoe UI", sans-serif'; ctx.textAlign = align; ctx.textBaseline = above ? 'bottom' : 'top';
	const w = ctx.measureText(text).width + 6, lx = align === 'center' ? x - w / 2 : align === 'right' ? x - w : x;
	ctx.fillStyle = 'rgba(15,12,25,0.78)'; ctx.fillRect(lx, above ? y - 14 : y, w, 14);
	ctx.fillStyle = '#fff'; ctx.fillText(text, align === 'center' ? x : align === 'right' ? x - 3 : x + 3, above ? y - 1 : y + 1);
}

// ---- UI building ---------------------------------------------------------------------------------
function buildTabs() {
	const box = $('mapTabs'); box.innerHTML = '';
	for (const [key, m] of Object.entries(S.proj.maps)) {
		const b = document.createElement('button');
		b.textContent = m.label; b.className = key === S.mapKey ? 'on' : '';
		b.onclick = () => { S.mapKey = key; S.hover = null; S.selSign = null; buildTabs(); buildPalette(); refresh(); };
		box.appendChild(b);
	}
}

function buildPalette() {
	const box = $('palette'); box.innerHTML = '';
	const key = S.mapKey;
	for (const { ch, name } of S.proj.maps[key].legend) {
		const row = document.createElement('div');
		row.className = 'pal' + (S.cur[key] === ch ? ' sel' : '');
		row.title = `${name}  (type ${ch} to choose)`;
		const cv = document.createElement('canvas'); cv.width = 32; cv.height = 32;
		const ctx = cv.getContext('2d'); ctx.imageSmoothingEnabled = false;
		drawCellTile(ctx, key, ch, 0, 0, 32, false);
		const c = document.createElement('span'); c.className = 'ch'; c.textContent = ch;
		const n = document.createElement('span'); n.className = 'nm'; n.textContent = name;
		row.append(cv, c, n);
		row.onclick = () => choose(ch);
		box.appendChild(row);
	}
}
function choose(ch) {
	if (!S.proj.maps[S.mapKey].legend.some(l => l.ch === ch)) return false;
	S.cur[S.mapKey] = ch; buildPalette(); showSize(); draw(); return true;
}
function setTool(t) {
	S.tool = t;
	document.querySelectorAll('#tools button').forEach(b => b.classList.toggle('on', b.dataset.tool === t));
	draw();
}
// Zoom, keeping the map point under (cx, cy) on screen where it was (defaults to the middle of the view)
function setZoom(z, cx, cy) {
	const v = $('view'), old = S.zoom;
	S.zoom = z; $('zoomLbl').textContent = z + 'x';
	if (!S.proj || old === z) { draw(); return; }
	const r = v.getBoundingClientRect();
	if (cx === undefined) { cx = r.left + v.clientWidth / 2; cy = r.top + v.clientHeight / 2; }
	const mx = (v.scrollLeft + cx - r.left - 12) / old, my = (v.scrollTop + cy - r.top - 12) / old;   // 12 = canvas margin
	drawNow();
	v.scrollLeft = mx * z - (cx - r.left - 12); v.scrollTop = my * z - (cy - r.top - 12);
}
function zoomStep(dir, cx, cy) { setZoom(ZOOMS[Math.max(0, Math.min(ZOOMS.length - 1, ZOOMS.indexOf(S.zoom) + dir))], cx, cy); }
function setDirty() {
	S.dirty = S.disk && !sameState(snapshot(), S.disk);
	$('dirty').textContent = S.dirty ? 'Unsaved changes' : '';
	$('btnUndo').disabled = !S.undo.length; $('btnRedo').disabled = !S.redo.length;
}

// ---- editing -----------------------------------------------------------------------------------
function setCell(key, x, y, ch) {
	const m = S.proj.maps[key];
	if (x < 0 || y < 0 || x >= m.w || y >= m.h) return false;
	const old = S.rows[key][y][x];
	if (old === ch) return false;
	const r = S.rows[key][y];
	S.rows[key][y] = r.slice(0, x) + ch + r.slice(x + 1);
	if (key === 'world') {   // signs keep their text in signs[]: add an entry for a new sign, drop it when the sign goes
		if (old === 's' && ch !== 's') { S.signs = S.signs.filter(s => !(s.x === x && s.y === y)); if (S.selSign && S.selSign.x === x && S.selSign.y === y) S.selSign = null; }
		if (ch === 's' && old !== 's' && !signAt(x, y)) { const s = { x, y, text: 'NEW SIGN\nWrite what it says here.' }; S.signs.push(s); S.selSign = s; }
	}
	return true;
}

// Every edit goes through here: one undo step per stroke/fill
function beginEdit() { return snapshot(); }
function endEdit(before) {
	if (sameState(before, snapshot())) return;
	S.undo.push(before); if (S.undo.length > 300) S.undo.shift();
	S.redo = [];
	setDirty(); refresh();
}
function undo() { if (!S.undo.length) return; S.redo.push(snapshot()); restore(S.undo.pop()); fixSel(); setDirty(); refresh(); }
function redo() { if (!S.redo.length) return; S.undo.push(snapshot()); restore(S.redo.pop()); fixSel(); setDirty(); refresh(); }
function fixSel() { if (S.selSign) S.selSign = signAt(S.selSign.x, S.selSign.y) || null; }

function line(x0, y0, x1, y1, f) {   // Bresenham, so fast drags don't skip cells
	const dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
	let err = dx + dy;
	for (;;) { f(x0, y0); if (x0 === x1 && y0 === y1) break; const e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; } }
}
function floodFill(key, x, y, ch) {
	const target = cell(key, x, y), m = S.proj.maps[key];
	if (target === ch) return;
	const stack = [[x, y]], seen = new Set();
	while (stack.length) {
		const [cx, cy] = stack.pop(), k = cy * m.w + cx;
		if (cx < 0 || cy < 0 || cx >= m.w || cy >= m.h || seen.has(k) || S.rows[key][cy][cx] !== target) continue;
		seen.add(k); setCell(key, cx, cy, ch);
		stack.push([cx + 1, cy], [cx - 1, cy], [cx, cy + 1], [cx, cy - 1]);
	}
}
function pickAt(x, y) {
	const key = S.mapKey, ch = cell(key, x, y);
	choose(ch);
	S.selSign = key === 'world' && ch === 's' ? (signAt(x, y) || { x, y, text: '', missing: true }) : null;
	refresh();
}

function cellFromEvent(e) {
	const cv = $('map'), r = cv.getBoundingClientRect(), ts = 16 * S.zoom;
	return { x: Math.floor((e.clientX - r.left) / ts), y: Math.floor((e.clientY - r.top) / ts) };
}
let pan = null, spaceHeld = false;
function startPan(e) { const v = $('view'); pan = { x: e.clientX, y: e.clientY, l: v.scrollLeft, t: v.scrollTop }; $('map').style.cursor = 'grabbing'; }
function onDown(e) {
	if (!S.proj) return;
	e.preventDefault();
	if (e.button === 1 || (e.button === 0 && spaceHeld)) { startPan(e); return; }
	const { x, y } = cellFromEvent(e), key = S.mapKey, m = S.proj.maps[key];
	if (x < 0 || y < 0 || x >= m.w || y >= m.h) return;
	if (e.button === 2 || S.tool === 'pick') { pickAt(x, y); return; }
	if (e.button !== 0) return;
	const before = beginEdit();
	if (S.tool === 'fill') { floodFill(key, x, y, S.cur[key]); endEdit(before); return; }
	S.drag = { tool: S.tool, x, y, lx: x, ly: y, before };
	if (S.tool === 'brush') { setCell(key, x, y, S.cur[key]); setDirty(); draw(); }
}
function onMove(e) {
	if (!S.proj) return;
	if (pan) { const v = $('view'); v.scrollLeft = pan.l - (e.clientX - pan.x); v.scrollTop = pan.t - (e.clientY - pan.y); return; }
	const { x, y } = cellFromEvent(e), m = S.proj.maps[S.mapKey];
	const inside = x >= 0 && y >= 0 && x < m.w && y < m.h;
	const h = inside ? { x, y } : null;
	if ((h && S.hover && h.x === S.hover.x && h.y === S.hover.y) || (!h && !S.hover)) return;
	S.hover = h;
	if (h && S.drag && S.drag.tool === 'brush') {
		line(S.drag.lx, S.drag.ly, x, y, (cx, cy) => setCell(S.mapKey, cx, cy, S.cur[S.mapKey]));
		S.drag.lx = x; S.drag.ly = y; setDirty();
	}
	showHover(); draw();
}
function onUp() {
	if (pan) { pan = null; $('map').style.cursor = spaceHeld ? 'grab' : ''; return; }
	if (!S.drag) return;
	const d = S.drag; S.drag = null;
	if (d.tool === 'rect' && S.hover) {
		const key = S.mapKey;
		for (let y = Math.min(d.y, S.hover.y); y <= Math.max(d.y, S.hover.y); y++)
			for (let x = Math.min(d.x, S.hover.x); x <= Math.max(d.x, S.hover.x); x++) setCell(key, x, y, S.cur[key]);
	}
	endEdit(d.before);
	draw();
}

// ---- side panel ----------------------------------------------------------------------------------
function showHover() {
	const el = $('hover');
	if (!S.hover) { el.textContent = 'Point at the map.'; el.className = 'hint'; return; }
	const { x, y } = S.hover, key = S.mapKey, ch = cell(key, x, y);
	let t = `x=${x}  y=${y}\n'${ch}'  ${legendName(key, ch)}`;
	if (S.proj.reference && S.proj.reference[key][y] && S.proj.reference[key][y][x] !== ch) t += `\nwas '${S.proj.reference[key][y][x]}' (${legendName(key, S.proj.reference[key][y][x])})`;
	if (key === 'world') {
		const s = signAt(x, y);
		if (s) t += `\nSign: ${s.text.replace(/\n/g, ' / ')}`;
		for (const n of S.proj.npcs) if (n.x === x && n.y === y) t += `\n${n.name} stands here`;
		if (S.proj.start && S.proj.start.x === x && S.proj.start.y === y) t += '\nYou start here';
	}
	el.textContent = t; el.className = '';
}

function showSign() {
	const box = $('signbox');
	if (!S.selSign || S.mapKey !== 'world') { box.style.display = 'none'; return; }
	box.style.display = '';
	$('signTitle').textContent = `Sign at x=${S.selSign.x} y=${S.selSign.y}` + (S.selSign.missing ? ' (no text yet)' : '');
	const ta = $('signText');
	if (document.activeElement !== ta) ta.value = S.selSign.text;
}
let signEditBefore = null;
function onSignFocus() { signEditBefore = snapshot(); }
function onSignInput() {
	if (!S.selSign) return;
	if (S.selSign.missing) { delete S.selSign.missing; S.signs.push(S.selSign); }
	S.selSign.text = $('signText').value;
	setDirty(); checks();
}
function onSignBlur() { if (signEditBefore) { endEdit(signEditBefore); signEditBefore = null; } }

// Things that would break or surprise in the game
function checks() {
	const P = S.proj, out = [];
	const count = (key, ch) => S.rows[key].reduce((n, r) => n + r.split(ch).length - 1, 0);
	const one = (key, ch, what) => {
		const n = count(key, ch);
		if (n === 0) out.push(['bad', `No ${what} ('${ch}') on the ${P.maps[key].label.toLowerCase()} map.`]);
		if (n > 1) out.push(['warn', `${n} cells of ${what} ('${ch}'); the game expects one.`]);
	};
	if (P.maps.world.legend.some(l => l.ch === 'D')) one('world', 'D', 'your front door');
	if (P.maps.world.legend.some(l => l.ch === 'G')) one('world', 'G', 'Gerald');
	if (P.maps.home.legend.some(l => l.ch === 'E')) one('home', 'E', 'the doormat');
	if (P.maps.home.legend.some(l => l.ch === 'B') && count('home', 'B') === 0) out.push(['bad', 'The house has no bed (B): you could never sleep.']);
	const solid = (key, x, y) => !P.passable.has(tileFor(key, cell(key, x, y)));
	const outside = (key, x, y) => x < 0 || y < 0 || x >= P.maps[key].w || y >= P.maps[key].h;
	for (const n of P.npcs) {
		if (outside('world', n.x, n.y)) out.push(['bad', `${n.name}'s spot (x=${n.x} y=${n.y}, in npcs.c) is outside the map now.`]);
		else if (solid('world', n.x, n.y)) out.push(['bad', `${n.name} stands on a solid tile at x=${n.x} y=${n.y}.`, 'world', n.x, n.y]);
	}
	for (const s of P.spots) {
		if (outside(s.key, s.x, s.y)) out.push(['bad', `${s.name}_TX/TY in game.h (${s.what}) is outside the ${P.maps[s.key].label.toLowerCase()} map now.`]);
		else if (solid(s.key, s.x, s.y)) out.push(['bad', `${s.name}_TX/TY in game.h (${s.what}) is on a solid tile, x=${s.x} y=${s.y}.`, s.key, s.x, s.y]);
	}
	const rockCount = S.rows.world.reduce((n, r) => n + [...r].filter(c => 'oGa'.includes(c)).length, 0);
	if (rockCount > 32) out.push(['bad', `${rockCount} rocks: Pip's quest can only track 32 (one bit each in the save).`]);
	for (const s of S.signs) if (cell('world', s.x, s.y) !== 's') out.push(['warn', `Sign text at x=${s.x} y=${s.y} but no sign tile there; it won't be saved.`, 'world', s.x, s.y]);
	for (let y = 0; y < P.maps.world.h; y++) for (let x = 0; x < P.maps.world.w; x++)
		if (S.rows.world[y][x] === 's' && !signAt(x, y)) out.push(['warn', `Sign at x=${x} y=${y} has no text (right-click it to write some).`, 'world', x, y]);
	if (P.reference) {
		const rocks = rows => { const a = []; rows.forEach((r, y) => [...r].forEach((c, x) => { if ('oGa'.includes(c)) a.push(x + ',' + y); })); return a.join(' '); };
		const was = rocks(P.reference.world), now = rocks(S.rows.world);
		if (was !== now) out.push(['warn', `Rocks moved, added or removed (${now ? now.split(' ').length : 0} now, ${was ? was.split(' ').length : 0} approved). Pip's quest counts every rock, and saves remember greeted rocks by number, so old saves may count the wrong ones.`]);
	}
	const box = $('warnings'); box.innerHTML = '';
	if (!out.length) { const d = document.createElement('div'); d.className = 'w-ok'; d.textContent = 'All good.'; box.appendChild(d); }
	for (const [lvl, msg, key, x, y] of out) {
		const d = document.createElement('div'); d.className = 'w-' + lvl; d.textContent = (lvl === 'bad' ? 'x ' : '! ') + msg;
		if (key) d.onclick = () => goTo(key, x, y);
		box.appendChild(d);
	}
	return out;
}

function changes() {
	const P = S.proj, list = [];
	if (!P.reference) { $('changesHead').textContent = 'No maps/reference.txt: approve once to start tracking changes.'; $('changes').innerHTML = ''; $('btnApprove').disabled = S.dirty; return list; }
	for (const key of ['world', 'home']) {
		const m = P.maps[key];
		for (let y = 0; y < m.h; y++) for (let x = 0; x < m.w; x++) {
			const a = P.reference[key][y] ? P.reference[key][y][x] : undefined, b = S.rows[key][y][x];
			if (a !== b) list.push({ key, x, y, a, b });
		}
	}
	let head = list.length ? `${list.length} cell${list.length === 1 ? '' : 's'} differ from maps/reference.txt.` : 'Same as the approved layout.';
	for (const key of ['world', 'home']) {
		const r = P.reference[key], m = P.maps[key], rw = r.length ? r[0].length : 0;
		if (rw !== m.w || r.length !== m.h) head += ` ${P.maps[key].label} size: ${rw}x${r.length} -> ${m.w}x${m.h}.`;
	}
	$('changesHead').textContent = head;
	const box = $('changes'); box.innerHTML = '';
	for (const c of list.slice(0, 300)) {
		const d = document.createElement('div');
		d.textContent = `${c.key} x=${c.x} y=${c.y}: '${c.a ?? ''}' -> '${c.b}'`;
		d.title = `${legendName(c.key, c.a)} -> ${legendName(c.key, c.b)}`;
		d.onclick = () => goTo(c.key, c.x, c.y);
		box.appendChild(d);
	}
	if (list.length > 300) { const d = document.createElement('div'); d.className = 'hint'; d.textContent = `...and ${list.length - 300} more`; box.appendChild(d); }
	$('btnApprove').disabled = S.dirty || !list.length;
	$('btnApprove').title = S.dirty ? 'Save first: approving uses the saved map.' : 'Make the saved map the new approved layout (maps/reference.txt)';
	return list;
}

function goTo(key, x, y) {
	if (S.mapKey !== key) { S.mapKey = key; buildTabs(); buildPalette(); }
	S.flash = { key, x, y }; refresh();
	const ts = 16 * S.zoom, v = $('view');
	v.scrollTo({ left: x * ts - v.clientWidth / 2, top: y * ts - v.clientHeight / 2, behavior: 'smooth' });
	setTimeout(() => { S.flash = null; draw(); }, 1200);
}

function refresh() { showHover(); showSign(); showSize(); checks(); changes(); draw(); }

// ---- resizing (right and bottom edges only, so nothing else's coordinates change) ------------------
function showSize() {
	const box = $('sizebox'), P = S.proj;
	if (!P || !P.limits) { box.innerHTML = '<div class="hint">Resizing needs SAVE_MAX_* in game.h.</div>'; return; }
	const key = S.mapKey, m = P.maps[key], lim = P.limits[key];
	$('sizeNow').textContent = `${m.label}: ${m.w} x ${m.h} tiles (the save can hold up to ${lim.w} x ${lim.h}).`;
	if (document.activeElement !== $('newW')) $('newW').value = m.w;
	if (document.activeElement !== $('newH')) $('newH').value = m.h;
	$('newW').max = lim.w; $('newH').max = lim.h;
	$('sizeFill').textContent = `New space is filled with '${S.cur[key]}' ${legendName(key, S.cur[key])} (pick another in the palette).`;
}

function applyResize() {
	const P = S.proj, key = S.mapKey, m = P.maps[key], lim = P.limits[key];
	const nw = Math.round(+$('newW').value), nh = Math.round(+$('newH').value), keep = $('keepBorder').checked;
	if (!(nw >= 3 && nh >= 3)) { alert('The map must be at least 3 x 3.'); return; }
	if (nw > lim.w || nh > lim.h) { alert(`The save file can hold at most ${lim.w} x ${lim.h} for this map (SAVE_MAX_* in game.h).`); return; }
	if (nw === m.w && nh === m.h) return;
	const r = resizeRows(S.rows[key], nw, nh, S.cur[key], keep);

	// Tell the player what gets cut off or moved before doing it
	const lost = [], moved = [];
	const note = (what, x, y) => { const n = r.map(x, y); if (!n) lost.push(`${what} (x=${x} y=${y})`); else if (n.x !== x || n.y !== y) moved.push(`${what} (x=${x} y=${y} -> x=${n.x} y=${n.y})`); };
	if (key === 'world') for (const n of P.npcs) note(`${n.name}'s spot in npcs.c`, n.x, n.y);
	for (const s of P.spots) if (s.key === key) note(`${s.name} in game.h`, s.x, s.y);
	const special = { world: { D: 'your front door', G: 'Gerald', a: 'Aaron', F: 'farmland', X: 'overgrown farmland', s: 'a sign', g: 'the farm gate', '*': "Mira's starpetals" }, home: { B: 'the bed', E: 'the doormat', N: 'the note' } }[key];
	const counts = {};
	S.rows[key].forEach((row, y) => [...row].forEach((c, x) => { if (special[c] && !r.map(x, y)) counts[c] = (counts[c] || 0) + 1; }));
	for (const [c, n] of Object.entries(counts)) lost.push(`${n} x ${special[c]} ('${c}')`);
	let msg = `Resize the ${m.label.toLowerCase()} map from ${m.w} x ${m.h} to ${nw} x ${nh}?`;
	if (lost.length) msg += `\n\nThese will be CUT OFF:\n  ${lost.join('\n  ')}`;
	if (moved.length) msg += `\n\nThese sit on the outer border, which moves to the new edge. Spots set in code do NOT move with it:\n  ${moved.join('\n  ')}`;
	msg += '\n\nYou can undo this with Ctrl+Z.';
	if ((lost.length || moved.length || nw < m.w || nh < m.h) && !confirm(msg)) return;

	const before = beginEdit();
	S.rows[key] = r.rows;
	if (key === 'world') S.signs = S.signs.map(s => { const n = r.map(s.x, s.y); return n ? { ...s, x: n.x, y: n.y } : null; }).filter(Boolean);
	S.selSign = null; S.hover = null;
	endEdit(before);
	refresh();
	status(`${m.label} map is now ${nw} x ${nh}. Save to write it into map.c and game.h.`);
}

// ---- saving --------------------------------------------------------------------------------------
async function save() {
	if (!S.fs || !S.proj) return;
	try {
		const current = await S.fs.readText('source/map.c'), gameH = await S.fs.readText('source/game.h');
		const onDisk = parseProject({ mapC: current, gameH, npcsC: await S.fs.readText('source/npcs.c'), reference: null });
		const diskNow = { rows: { world: onDisk.maps.world.rows, home: onDisk.maps.home.rows }, signs: onDisk.signs };
		if (!sameState(diskNow, S.disk) && !confirm('The maps or signs in map.c were changed outside the editor since you opened it.\n\nSave anyway and replace those changes with what you see here?')) return;
		const signs = S.signs.filter(s => cell('world', s.x, s.y) === 's');
		const dims = { world: { w: S.proj.maps.world.w, h: S.proj.maps.world.h }, home: { w: S.proj.maps.home.w, h: S.proj.maps.home.h } };
		const resized = dims.world.w !== onDisk.maps.world.w || dims.world.h !== onDisk.maps.world.h || dims.home.w !== onDisk.maps.home.w || dims.home.h !== onDisk.maps.home.h;
		const text = writeMapC(current, S.rows, signs);
		const newGameH = resized ? writeGameH(gameH, dims) : null;
		await S.fs.writeText('source/map.c', text);
		if (newGameH !== null) await S.fs.writeText('source/game.h', newGameH);
		S.signs = signs.map(s => ({ ...s }));
		S.disk = snapshot();
		setDirty(); refresh();
		status(`Saved source/map.c${resized ? ' and the new map size in source/game.h' : ''} at ${new Date().toLocaleTimeString()}. Rebuild the CIA (build_cia.bat) to see it in the game.`, 'w-ok');
	} catch (err) {
		status('Save failed: ' + err.message, 'w-bad');
		alert('Save failed:\n\n' + err.message);
	}
}

async function approve() {
	if (S.dirty) return;
	const n = changes().length;
	if (!confirm(`Make the saved map the new approved layout?\n\n${n} changed cell${n === 1 ? '' : 's'} will stop being flagged. Only do this if every change is intended.`)) return;
	try {
		await S.fs.writeText('maps/reference.txt', formatReference(S.rows.world, S.rows.home));
		S.proj.reference = parseReference(formatReference(S.rows.world, S.rows.home));
		refresh();
		status('maps/reference.txt updated: the current map is the approved layout.', 'w-ok');
	} catch (err) { status('Approve failed: ' + err.message, 'w-bad'); }
}

// ---- start-up ------------------------------------------------------------------------------------
async function pickFolder() {
	try {
		const dir = await window.showDirectoryPicker({ id: 'meadowvale', mode: 'readwrite' });
		await idb.set('dir', dir);
		await openProject(await dirProvider(dir));
	} catch (err) {
		if (err.name !== 'AbortError') { status('Could not open: ' + err.message, 'w-bad'); alert(err.message); }
	}
}
async function reopen() {
	const dir = await idb.get('dir');
	if (!dir) return pickFolder();
	try {
		if ((await dir.requestPermission({ mode: 'readwrite' })) !== 'granted') return;
		await openProject(await dirProvider(dir));
	} catch (err) { status('Could not reopen: ' + err.message, 'w-bad'); }
}
async function reload() {
	if (S.dirty && !confirm('Throw away your unsaved changes and reload from disk?')) return;
	try { await openProject(S.fs); } catch (err) { status('Reload failed: ' + err.message, 'w-bad'); alert(err.message); }
}

function wireUi() {
	$('btnOpen').onclick = pickFolder;
	$('btnReopen').onclick = reopen;
	$('btnReload').onclick = reload;
	$('btnSave').onclick = save;
	$('btnApprove').onclick = approve;
	$('btnResize').onclick = applyResize;
	['newW', 'newH'].forEach(id => $(id).addEventListener('keydown', e => { if (e.key === 'Enter') applyResize(); }));
	$('btnUndo').onclick = undo;
	$('btnRedo').onclick = redo;
	$('zoomIn').onclick = () => zoomStep(1);
	$('zoomOut').onclick = () => zoomStep(-1);
	$('view').addEventListener('wheel', e => { if (!S.proj || !(e.ctrlKey || e.altKey)) return; e.preventDefault(); zoomStep(e.deltaY < 0 ? 1 : -1, e.clientX, e.clientY); }, { passive: false });
	window.addEventListener('keyup', e => { if (e.code === 'Space') { spaceHeld = false; if (!pan) $('map').style.cursor = ''; } });
	document.querySelectorAll('#tools button').forEach(b => b.onclick = () => setTool(b.dataset.tool));
	['optGrid', 'optNpcs', 'optChanges', 'optLetters', 'optZones', 'optLava'].forEach(id => $(id).onchange = draw);
	const cv = $('map');
	cv.addEventListener('mousedown', onDown);
	cv.addEventListener('contextmenu', e => e.preventDefault());
	window.addEventListener('mousemove', onMove);
	window.addEventListener('mouseup', onUp);
	cv.addEventListener('mouseleave', () => { if (!S.drag) { S.hover = null; showHover(); draw(); } });
	$('signText').addEventListener('focus', onSignFocus);
	$('signText').addEventListener('input', onSignInput);
	$('signText').addEventListener('blur', onSignBlur);
	window.addEventListener('keydown', e => {
		if (e.target.tagName === 'TEXTAREA' || e.target.tagName === 'INPUT') return;
		const k = e.key;
		if (e.ctrlKey || e.metaKey) {
			if (k === 's') { e.preventDefault(); save(); }
			else if (k === 'z' && !e.shiftKey) { e.preventDefault(); undo(); }
			else if (k === 'y' || (k === 'Z' && e.shiftKey) || (k === 'z' && e.shiftKey)) { e.preventDefault(); redo(); }
			return;
		}
		if (!S.proj) return;
		if (e.code === 'Space') { e.preventDefault(); if (!spaceHeld) { spaceHeld = true; $('map').style.cursor = 'grab'; } return; }
		const arrows = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[k];
		if (arrows) { e.preventDefault(); $('view').scrollBy(arrows[0] * 16 * S.zoom * 4, arrows[1] * 16 * S.zoom * 4); return; }
		if (k === '1' || k === '2' || k === '3' || k === '4') { setTool(['brush', 'rect', 'fill', 'pick'][+k - 1]); return; }
		if (k === '+' || k === '-') { if (!choose(k)) (k === '+' ? $('zoomIn') : $('zoomOut')).click(); return; }
		if (k.length === 1) choose(k);
	});
	window.addEventListener('beforeunload', e => { if (S.dirty) { e.preventDefault(); e.returnValue = ''; } });
	setInterval(() => { S.lavaAlt = !S.lavaAlt; if (S.proj && $('optLava').checked) draw(); }, 667);   // the game swaps lava frames every 40 frames
	setTool('brush'); setZoom(2);
}

async function boot() {
	wireUi();
	if (window.ME_TEST) return;   // the test page drives things itself
	if (!window.showDirectoryPicker) { $('noApi').style.display = ''; $('btnOpen').disabled = true; return; }
	try { if (await idb.get('dir')) $('reopenBox').style.display = ''; } catch (e) { /* no IndexedDB: just use Open */ }
}
document.addEventListener('DOMContentLoaded', boot);

return { parseProject, writeMapC, writeGameH, resizeRows, applyResize, parseReference, formatReference, openProject, S, setCell, beginEdit, endEdit, save, checks, changes, drawNow, undo, redo, floodFill };
})();
