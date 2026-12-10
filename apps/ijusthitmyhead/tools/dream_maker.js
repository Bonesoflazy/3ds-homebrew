// =====================================================================================================================
// Dream Maker: the PC editor for I Just Hit My Head's dreams (romfs/dreams/*.txt). Paint the map with tile kinds, edit
// each kind (height, pictures, roof, standing object, where it leads), set the dream's sky, fog, light, mood and edges,
// and see every dream and where it leads on one page.
//
// parseDream() mirrors dream_load() in source/dream.c (and text.c's rules for comments and numbers), warnings worded
// the same, so the problems listed here are the ones the 3DS would show. Keep the two in step when the format changes.
// Saving rewrites only what changed: untouched lines, comments and spacing stay byte for byte.
// =====================================================================================================================
'use strict';

const LIM = { W: 64, H: 64, TILES: 64, LINKS: 8, OBJECTS: 4096, SPAWNS: 32, DREAMS: 64, FILE: 23, NAME: 47, MOOD: 10,
              FRAMES: 16, CAPTIONS: 16, CAPTION: 47, CAPTION_SPOTS: 32, FX_CELLS: 128,
              CHATS: 16, CHAT: 399, CHAT_NAME: 23, CHAT_SPOTS: 32,   // game.h MAX_CHATS, CHAT_LEN - 1, ...
              SOUND: 31, STEPS: 95,     // game.h SOUND_NAME_LEN - 1, STEPS_LEN - 1
              THING_DEFS: 32, THINGS: 64, MODELS: 16 };   // game.h MAX_THING_DEFS, MAX_THINGS, MAX_MODELS
// How things move (things.c): the "move" word, what the editor calls it, and what it needs.
const MOVES = [
	['still', 'stays put', ''],
	['pace', 'back and forth', 'xz'],
	['wander', 'wanders around', 'r'],
	['follow', 'follows you', 'r'],
	['flee', 'backs away from you', 'r'],
	['fly', 'flies across the dream', 'xz'],
	['circle', 'flies in a circle', 'r'],
];
const moveNeeds = m => (MOVES.find(x => x[0] === m) || MOVES[0])[2];
// Link names that are not dreams (main.c pick_link): "any" picks another dream, "wake" ends the night. Also reserved
// as file names. Values are how the editor shows them.
const SPECIAL_LINKS = { any: 'any other dream', wake: 'wake up' };
// Does the tile itself move or fade (wall_bob ... wall_fade)? The game draws each such cell on its own.
const tileHasFx = t => !!(t.wall_bob || t.wall_hover || t.wall_pulse || t.wall_shy || t.wall_fade);
const PIC = { MAX: 128, NAME: 31, SHEET: 1024 };   // render.c MAX_TEX / TEX_NAME_LEN - 1; tex3ds's largest atlas
const DIRS = ['north', 'east', 'south', 'west'];
const SETTINGS = ['name', 'sky', 'sky_top', 'sky_picture', 'fog', 'light', 'darkness', 'lamp_colour', 'contrast', 'saturation', 'hue', 'invert',
	'music', 'ambient', 'breathe', 'facing', 'mood', 'edges'];
// The dream's colours (dream.c, 2026-12-09): [low, high, example, as painted].
const GRADE = { contrast: [0, 3, '1.2', 1], saturation: [0, 3, '0.7', 1], hue: [-360, 360, '15', 0], invert: [0, 1, '0.1', 0] };
// sky_top, sky_picture ({ pic, n }), darkness, lamp_colour, music and ambient ({ name, vol }) and breathe ([how much,
// seconds]) are optional: null = not in the file (a line set back to null is deleted on save).
const defaultSettings = () => ({ name: 'Somewhere', sky: '3A2550', sky_top: null, sky_picture: null, light: 'FFFFFF', fog: [4, 14],
	darkness: null, lamp_colour: null, contrast: null, saturation: null, hue: null, invert: null, music: null, ambient: null, breathe: null,
	facing: 'north', mood: [0, 0], edges: 'solid' });
const MAX_GLOW = 15;   // game.h: light levels, as in Minecraft
const TILE_CHARS = '.,=#@-+*:;~abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789%&$!?<>^_/\\|()[]{}\'"`';

// ---------------------------------------------------------------------------------------------------------------------
// Text rules (text.c)
// ---------------------------------------------------------------------------------------------------------------------
const trimEnd = s => s.replace(/[ \t\r]+$/, '');
const skipWs = s => s.replace(/^[ \t]+/, '');
const isWs = c => c === ' ' || c === '\t';

// text_strip_comment: a '#' at the start, or after a space or tab, starts a comment.
function commentIndex(s, from = 0, atStartCounts = true) {
	for (let i = from; i < s.length; i++)
		if (s[i] === '#' && (i === from ? atStartCounts : isWs(s[i - 1]))) return i;
	return -1;
}
function stripComment(s) {
	const i = commentIndex(s);
	return i < 0 ? { body: trimEnd(s), comment: '' } : { body: trimEnd(s.slice(0, i)), comment: s.slice(i) };
}
// text_float: strtof that must use up the whole word.
function cFloat(s) {
	if (s === undefined || !/^[ \t]*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/.test(s)) return null;
	return parseFloat(s);
}
// text_two_floats: split at the first space or tab.
function twoFloats(val) {
	const m = /[ \t]/.exec(val);
	if (!m) return null;
	const a = cFloat(val.slice(0, m.index)), b = cFloat(skipWs(val.slice(m.index + 1)));
	return a === null || b === null ? null : [a, b];
}
const fmt = n => String(Math.round(n * 1000) / 1000);

// ---------------------------------------------------------------------------------------------------------------------
// Parsing a dream file (dream_load)
// ---------------------------------------------------------------------------------------------------------------------
function freshTile(ch) {
	return { ch, height: 0, top: null, side: null, ceiling: null, object: null, video: null, size: 1, ghost: false, random_frames: false, walk_through: false, links: [], spawn: false, start: false,
	         frames: [], objFrames: [], fps: 4, scroll: null, bob: 0, hover: 0, pulse: 0, shy: 0, caption_range: 0,
	         wall_bob: 0, wall_hover: 0, wall_pulse: 0, wall_shy: 0, wall_fade: null,   // wall_fade: [how much, seconds]
	         glow: 0, steps: '',   // steps: its own footsteps ("a,b" or "none"; '' = by the floor's picture)
	         caption: null, capLine: -1, capComment: '', capDirty: false,
	         chat: null, chatLine: -1, chatComment: '', chatDirty: false,   // chat: the pages, '|' between them
	         chat_range: 0, chat_auto: false, chat_name: '',               // chat_name as written (_ for spaces)
	         comment: '', extra: [], line: -1, dirty: false };
}
// A thing (dream.c parse_thing): defined once, placed by "place" lines. pic or model (names), move ('still' ...), with
// mx / mz (pace, fly) or range (wander, follow, flee, circle).
function freshThing(name) {
	return { name, pic: null, model: null, video: null, size: 1, ghost: false, face: false, random_frames: false, links: [], move: 'still', mx: 0, mz: 0, range: 0,
	         speed: 1, hover: 0, bob: 0, pulse: 0, shy: 0, spin: 0, fps: 4, comment: '', extra: [], line: -1, dirty: false };
}

// pics: a Set of picture names (gfx/textures + gfx/objects), or null to skip picture checks.
function parseDream(file, text, pics) {
	const d = { file, bom: false, eol: '\n', finalNewline: false, lines: [], set: defaultSettings(), setLine: {}, setDirty: {},
	            tiles: [], grid: [], w: 0, h: 0, mapLine: -1, endLine: -1, hasMap: false, warnings: [], deletedLines: [],
	            ignores: [], things: [], places: [], videos: [],
	            savedText: text, isNew: false, mtime: 0, undo: [], redo: [] };
	if (text.charCodeAt(0) === 0xFEFF) { d.bom = true; text = text.slice(1); }
	if (text.includes('\r\n')) d.eol = '\r\n';
	d.lines = text.split('\n').map(l => l.replace(/\r$/, ''));
	if (d.lines.length > 1 && d.lines[d.lines.length - 1] === '') { d.lines.pop(); d.finalNewline = true; }
	else if (text === '') d.lines = [];

	const warn = (i, msg, extra) => d.warnings.push(Object.assign({ line: i + 1, msg }, extra));
	const rows = [], rowLine = [], caps = [], chats = [];
	d.orphanCaptions = [];
	let inMap = false;
	d.lines.forEach((raw, i) => {
		const s = trimEnd(raw);
		if (inMap) {
			if (skipWs(s) === 'end') { inMap = false; d.endLine = i; return; }
			rows.push(s); rowLine.push(i);
			return;
		}
		const t = skipWs(s);
		if (!t || t[0] === '#') return;
		if (/^tile[ \t]/.test(t)) { parseTile(d, i, t.slice(5), warn, pics); return; }
		if (/^caption[ \t]/.test(t)) { parseCaption(d, i, t.slice(8), warn, caps); return; }
		if (/^chat[ \t]/.test(t)) { parseChat(d, i, t.slice(5), warn, chats); return; }
		if (/^thing[ \t]/.test(t)) { parseThing(d, i, t.slice(6), warn, pics); return; }
		if (/^place[ \t]/.test(t)) { parsePlace(d, i, t.slice(6), warn); return; }
		if (/^ignore[ \t]/.test(t)) {   // ignore <warning>: a dismissed warning (dream.c read_ignores)
			const txt = skipWs(stripComment(t.slice(7)).body);
			if (txt) d.ignores.push({ text: txt, line: i });
			return;
		}
		const body = stripComment(t).body;
		if (body === 'map:' || body === 'map') { inMap = true; d.hasMap = true; if (d.mapLine < 0) d.mapLine = i; return; }
		const eq = body.indexOf('=');
		if (eq < 0) { warn(i, 'not understood'); return; }
		parseSetting(d, i, trimEnd(body.slice(0, eq)), skipWs(body.slice(eq + 1)), warn, pics);
	});
	// Captions belong to their tile kind (as in dream.c, which looks the kind up after reading the whole file).
	for (const c of caps) {
		const t = d.tiles.find(x => x.ch === c.ch);
		if (t) Object.assign(t, { caption: c.text, capLine: c.line, capComment: c.comment });
		else { d.orphanCaptions.push(c); warn(-1, `caption for '${c.ch}', but there's no tile '${c.ch}'`); }
	}
	for (const c of chats) {   // chat lines too (dream.c place_chats)
		const t = d.tiles.find(x => x.ch === c.ch);
		if (t) Object.assign(t, { chat: c.text, chatLine: c.line, chatComment: c.comment });
		else warn(-1, `chat for '${c.ch}', but there's no tile '${c.ch}'`);
	}

	// The grid (tabs are gaps too).
	if (rows.length > LIM.H) warn(rowLine[LIM.H], `map is taller than ${LIM.H} rows`);
	d.h = rows.length;
	d.w = rows.reduce((m, r) => Math.max(m, r.length), 0);
	rows.forEach((r, z) => { if (r.length > LIM.W) warn(rowLine[z], `row is wider than ${LIM.W}`); });
	d.grid = rows.map(r => r.replace(/\t/g, ' ').padEnd(d.w, ' ').split(''));
	d.origRows = rows.slice();

	const known = new Set(d.tiles.map(t => t.ch)), bad = new Set();
	const spawnTile = d.tiles.filter(t => t.spawn).pop(), startTile = d.tiles.filter(t => t.start).pop();
	let spawns = 0, starts = 0, objects = 0;
	rows.forEach((r, z) => {
		for (let x = 0; x < Math.min(r.length, LIM.W) && z < LIM.H; x++) {
			const c = r[x];
			if (c === ' ' || c === '\t') continue;
			if (!known.has(c)) {
				if (!bad.has(c)) { bad.add(c); warn(rowLine[z], `no tile defined for '${c}'`, { cellCh: c }); }
				continue;
			}
			if (spawnTile && c === spawnTile.ch) spawns++;
			if (startTile && c === startTile.ch) starts++;
			if (d.tiles.find(t => t.ch === c).object) objects++;
		}
	});
	if (d.hasMap && rows.length && !spawns && !starts) warn(-1, 'no spawn: add "spawn" to a tile line');
	if (objects > LIM.OBJECTS) warn(-1, `more than ${LIM.OBJECTS} objects; the rest are left out`);
	// Things: their models (read after the file, as dream.c does), then the placed copies.
	const models = [];
	for (const k of d.things) if (k.model && !models.includes(k.model)) models.push(k.model);
	if (S.models) for (const k of d.things.filter(k => k.counted)) {
		if (k.model && models.indexOf(k.model) < LIM.MODELS && !S.models.has(k.model)) warn(-1, `thing "${k.name}": no model "${k.model}"`);
	}
	if (S.models) for (const name of models.slice(0, LIM.MODELS)) { const m = S.models.get(name); if (m) for (const msg of m.warnings) warn(-1, msg); }
	d.places.forEach((p, n) => {
		if (n >= LIM.THINGS) return;
		const k = d.things.find(x => x.name === p.name && x.counted);
		if (!k) { warn(p.line, `no thing "${p.name}"`); return; }
		if (p.x < 0 || p.z < 0 || p.x > d.w || p.z > d.h) warn(p.line, `place ${fmtG(p.x)} ${fmtG(p.z)} is outside the map`);
	});
	if (d.places.length > LIM.THINGS) warn(d.places[LIM.THINGS].line, `more than ${LIM.THINGS} placed things`);
	d.spawnCells = spawns;
	d.startCells = starts;
	return d;
}

// C's %g for the numbers in warnings (6 significant digits, no trailing zeros).
const fmtG = n => { const s = Number(n.toPrecision(6)); return String(s); };

// thing NAME [picture PIC | model NAME] [size S] [ghost] [face] [link a,b] [move ...] [speed V] [hover H] [bob A]
// [pulse A] [shy D] [spin DEG] [fps N] (dream.c parse_thing; the warnings worded the same).
function parseThing(d, i, rest, warn, pics) {
	const ci = commentIndex(rest);
	const toks = (ci < 0 ? rest : rest.slice(0, ci)).split(/[ \t]+/).filter(Boolean);
	const name = toks[0];
	if (!name) { warn(i, 'thing needs a name'); return; }
	if (d.things.some(x => x.name === name && x.counted)) { warn(i, `thing "${name}" is defined twice`); return; }
	if (d.things.filter(x => x.counted).length >= LIM.THING_DEFS) { warn(i, `more than ${LIM.THING_DEFS} things`); return; }
	if (name.length > LIM.FILE) { warn(i, `thing name "${name}" too long`); return; }
	const k = freshThing(name);
	k.line = i;
	k.comment = ci < 0 ? '' : rest.slice(ci);
	d.things.push(k);
	const w = msg => warn(i, msg, { thing: name });
	let named = false;
	for (let n = 1; n < toks.length; n++) {
		const tok = toks[n];
		if (['size', 'speed', 'hover', 'bob', 'pulse', 'shy', 'spin', 'fps'].includes(tok)) {
			const f = cFloat(toks[++n]);
			if (f === null) w(`${tok} needs a number`); else k[tok] = f;
		} else if (tok === 'ghost') k.ghost = true;
		else if (tok === 'random_frames') k.random_frames = true;
		else if (tok === 'face') k.face = true;
		else if (tok === 'picture') {
			const v = toks[++n];
			if (v === undefined) w('picture needs a picture name');
			else { if (pics && !pics.has(v)) w(`no picture "${v}"`); k.pic = v; named = true; }
		} else if (tok === 'video') {
			const v = toks[++n];
			if (v === undefined) w("video needs a clip's name");
			else { if (videoIndex(d, v, w) >= 0) k.video = v; else k.videoBad = v; named = true; }
		} else if (tok === 'model') {
			const v = toks[++n];
			if (v === undefined) { w('model needs a model name'); continue; }
			const used = new Set(d.things.filter(x => x.model && x !== k).map(x => x.model));
			if (!used.has(v) && used.size >= LIM.MODELS) { w(`more than ${LIM.MODELS} models in one dream`); continue; }
			if (v.length > LIM.FILE) { w(`model name "${v}" too long`); continue; }
			k.model = v; named = true;
		} else if (tok === 'link') {
			const v = toks[++n];
			if (v === undefined) { w('link needs dream names'); continue; }
			for (const s of v.split(',')) {
				if (!s) continue;
				if (k.links.length >= LIM.LINKS) { w(`more than ${LIM.LINKS} links`); break; }
				if (s.length > LIM.FILE) w(`link name "${s}" too long`); else k.links.push(s);
			}
		} else if (tok === 'move') {
			const how = toks[++n], needs = MOVES.some(x => x[0] === how) ? moveNeeds(how) : null;
			const a = needs ? cFloat(toks[n + 1]) : null, b = needs === 'xz' ? cFloat(toks[n + 2]) : null;
			if (needs === 'xz' && toks[n + 1] !== undefined) n++;
			if (needs === 'xz' && toks[n + 1] !== undefined) n++;
			if (needs === 'r' && toks[n + 1] !== undefined) n++;
			if (needs === null || (needs === 'xz' && (a === null || b === null)) || (needs === 'r' && a === null)) {
				w('move needs still, pace X Z, wander R, follow R, flee R, fly X Z or circle R');
				k.move = 'still';
				continue;
			}
			k.move = how;
			if (needs === 'xz') { k.mx = a; k.mz = b; }
			if (needs === 'r') k.range = a;
			if (needs === 'r' && a <= 0) { w(`${how} needs a distance above 0`); k.move = 'still'; }
			if (needs === 'xz' && a === 0 && b === 0) { w(`${how} needs X and Z, not both 0`); k.move = 'still'; }
		} else { w(`unknown word "${tok}"`); k.extra.push(tok); }
	}
	if (!named) { w(`thing "${name}" needs a picture, a model or a video`); return; }
	if (k.video && k.model) { w(`thing "${name}" has a video and a model; the video is left out`); k.videoDropped = k.video; k.video = null; }
	if (k.pic && k.model) { w(`thing "${name}" has a picture and a model; the picture is left out`); k.pic = null; k.picDropped = true; }
	if (k.size <= 0) { w('size must be above 0'); k.size = 1; }
	if (k.speed <= 0) { w('speed must be above 0'); k.speed = 1; }
	if (k.fps <= 0) { w('fps must be above 0'); k.fps = 4; }
	if (k.pulse < 0 || k.pulse > 1) { w('pulse must be 0 to 1'); k.pulse = 0; }
	if (k.shy < 0) { w('shy must be 0 or more'); k.shy = 0; }
	k.counted = true;
}

// place NAME X Z [TURN] (dream.c parse_place).
function parsePlace(d, i, rest, warn) {
	const ci = commentIndex(rest);
	const toks = (ci < 0 ? rest : rest.slice(0, ci)).split(/[ \t]+/).filter(Boolean);
	const x = cFloat(toks[1]), z = cFloat(toks[2]), turn = toks[3] === undefined ? 0 : cFloat(toks[3]);
	if (!toks[0] || x === null || z === null || turn === null) { warn(i, "place needs a thing's name and where (X Z)"); return; }
	d.places.push({ name: toks[0], x, z, turn, comment: ci < 0 ? '' : rest.slice(ci), line: i, dirty: false });
}

function parseSetting(d, i, key, val, warn, pics) {
	switch (key) {
	case 'name': d.set.name = val.slice(0, LIM.NAME); break;
	case 'sky': case 'sky_top': case 'light': case 'lamp_colour':
		if (/^[0-9a-fA-F]{6}$/.test(val)) d.set[key] = val.toUpperCase();
		else warn(i, `${key} must be 6 hex digits (like ${{ sky: '3A2550', sky_top: '1A1030', light: 'FFFFFF', lamp_colour: 'FFE0B0' }[key]})`);
		break;
	case 'music': case 'ambient': {   // music = NAME [VOLUME] (audio.c; S.sounds = the WAVs in romfs/audio, if known)
		const p = val.split(/[ \t]+/).filter(Boolean), v = p.length > 1 ? cFloat(p[1]) : 1;
		if (!p.length || v === null || v < 0 || v > 1) warn(i, `${key} needs a sound name, then a volume from 0 to 1 (like song 0.8)`);
		else if (p[0] === 'none') d.set[key] = null;
		else if (p[0].length > LIM.SOUND) warn(i, `${key} name too long`);
		else if (S.sounds && !S.sounds[key].has(p[0])) warn(i, `no sound "${p[0]}" in audio/${key}`);
		else d.set[key] = { name: p[0], vol: v };
		break;
	}
	case 'contrast': case 'saturation': case 'hue': case 'invert': {
		const f = cFloat(val), [lo, hi, eg] = GRADE[key];
		if (f === null || f < lo || f > hi) warn(i, `${key} must be ${lo} to ${hi} (like ${eg})`); else d.set[key] = f;
		break;
	}
	case 'darkness': {
		const f = cFloat(val);
		if (f === null || f < 0 || f > 1) warn(i, 'darkness must be 0 to 1 (like 0.6)'); else d.set.darkness = f;
		break;
	}
	case 'fog': {
		const p = twoFloats(val);
		if (!p || p[1] <= p[0] || p[0] < 0) warn(i, 'fog needs two numbers, start then end (like 4 14)'); else d.set.fog = p;
		break;
	}
	case 'sky_picture': {
		const p = val.split(/[ \t]+/).filter(Boolean), n = p.length > 1 ? cFloat(p[1]) : 4;
		if (!p.length || n === null || n < 1 || n > 8) warn(i, 'sky_picture needs a picture name, then how many times around (1 to 8)');
		else if (pics && !pics.has(p[0])) warn(i, `no picture "${p[0]}"`);
		else d.set.sky_picture = { pic: p[0], n: Math.round(n) };
		break;
	}
	case 'breathe': {
		const p = twoFloats(val);
		if (!p || p[0] < 0 || p[0] > 0.8 || p[1] < 0.5) warn(i, 'breathe needs how much (0 to 0.8), then seconds per breath (like 0.3 6)');
		else d.set.breathe = p;
		break;
	}
	case 'mood': {
		const p = twoFloats(val);
		if (!p || Math.abs(p[0]) > LIM.MOOD || Math.abs(p[1]) > LIM.MOOD) warn(i, 'mood needs two numbers from -10 to 10 (calm, bright)');
		else d.set.mood = p;
		break;
	}
	case 'edges':
		if (val === 'fall' || val === 'solid') d.set.edges = val; else warn(i, 'edges must be solid or fall');
		break;
	case 'facing':
		if (DIRS.includes(val)) d.set.facing = val; else warn(i, 'facing must be north, east, south or west');
		break;
	default:
		warn(i, `unknown setting "${key}"`);
		return;
	}
	d.setLine[key] = i;
}

// caption <char> the words   (copies dream.c's parse_caption)
function parseCaption(d, i, rest, warn, caps) {
	rest = skipWs(rest);
	if (!rest || rest[0] === ' ') { warn(i, 'caption needs a tile character and words'); return; }
	const ch = rest[0];
	const after = rest.slice(1), ci = commentIndex(after);
	const words = trimEnd(skipWs(ci < 0 ? after : after.slice(0, ci)));
	if (!words) { warn(i, 'caption needs words after the tile character'); return; }
	if (caps.some(c => c.ch === ch)) { warn(i, `tile '${ch}' has two captions`); return; }
	if (caps.length >= LIM.CAPTIONS) { warn(i, `more than ${LIM.CAPTIONS} captions`); return; }
	if (words.length > LIM.CAPTION) warn(i, `caption longer than ${LIM.CAPTION} letters; cut short`);
	caps.push({ ch, text: words, line: i, comment: ci < 0 ? '' : after.slice(ci) });
}

// chat <char> page one | page two   (copies dream.c's parse_chat)
function parseChat(d, i, rest, warn, chats) {
	rest = skipWs(rest);
	if (!rest || rest[0] === ' ') { warn(i, 'chat needs a tile character and words'); return; }
	const ch = rest[0];
	const after = rest.slice(1), ci = commentIndex(after);
	const words = trimEnd(skipWs(ci < 0 ? after : after.slice(0, ci)));
	if (!words) { warn(i, 'chat needs words after the tile character'); return; }
	if (chats.some(c => c.ch === ch)) { warn(i, `tile '${ch}' has two chat lines (put | between pages)`); return; }
	if (chats.length >= LIM.CHATS) { warn(i, `more than ${LIM.CHATS} chat lines`); return; }
	if (words.length > LIM.CHAT) warn(i, `chat longer than ${LIM.CHAT} letters; cut short`);
	chats.push({ ch, text: words, line: i, comment: ci < 0 ? '' : after.slice(ci) });
}

// tile <char> [height H] [top TEX] [side TEX] [ceiling H TEX] [object PIC] [size S] [ghost] [link a,b] [spawn] [start]
//      [frames a,b] [fps N] [scroll X Y] [object_frames a,b] [bob A] [hover H] [pulse A] [shy D]
//      [wall_bob A] [wall_hover H] [wall_pulse A] [wall_shy D] [wall_fade A S] [glow N]
// A clip's place in the dream's list of clips (dream.c video_index): added the first time; -1 with the game's
// warning if it's missing (only when the clips are known) or there are already 4.
function videoIndex(d, name, w) {
	d.videos = d.videos || [];
	const at = d.videos.indexOf(name);
	if (at >= 0) return at;
	if (name.length >= 24 || (S.videos && !S.videos.has(name))) { w(`no clip "${name}" in video/`); return -1; }
	if (d.videos.length >= 4) { w('more than 4 clips in one dream'); return -1; }
	d.videos.push(name);
	return d.videos.length - 1;
}

function parseTile(d, i, rest, warn, pics) {
	rest = skipWs(rest);
	if (!rest) { warn(i, 'tile needs a character'); return; }
	const ch = rest[0];
	rest = rest.slice(1);
	if (d.tiles.length >= LIM.TILES) { warn(i, `too many tiles (max ${LIM.TILES})`); return; }
	let t = d.tiles.find(x => x.ch === ch);
	const w = (msg, extra) => warn(i, msg, Object.assign({ ch }, extra));
	if (t) { w(`tile '${ch}' defined twice`); Object.assign(t, freshTile(ch)); }
	else { t = freshTile(ch); d.tiles.push(t); }
	t.line = i;
	const ci = commentIndex(rest);
	t.comment = ci < 0 ? '' : rest.slice(ci);
	const toks = (ci < 0 ? rest : rest.slice(0, ci)).split(/[ \t]+/).filter(Boolean);
	const checkPic = v => { if (pics && !pics.has(v)) w(`no picture "${v}"`); };
	for (let k = 0; k < toks.length; k++) {
		const tok = toks[k];
		if (['height', 'size', 'fps', 'bob', 'hover', 'pulse', 'shy', 'caption_range', 'chat_range', 'wall_bob', 'wall_hover', 'wall_pulse', 'wall_shy'].includes(tok)) {
			const f = cFloat(toks[++k]);
			if (f === null) w(`${tok} needs a number`); else t[tok] = f;
		} else if (tok === 'glow') {
			const f = cFloat(toks[++k]);
			if (f === null || f < 0 || f > MAX_GLOW) w(`glow needs a light level from 1 to ${MAX_GLOW}`); else t.glow = Math.round(f);
		} else if (tok === 'wall_fade') {
			const a = cFloat(toks[++k]), b = cFloat(toks[++k]);
			if (a === null || b === null) w('wall_fade needs how much (0 to 1), then seconds (like 0.8 4)'); else t.wall_fade = [a, b];
		} else if (tok === 'frames' || tok === 'object_frames') {
			const v = toks[++k];
			if (v === undefined) { w(`${tok} needs picture names (like water2,water3)`); break; }
			const list = tok === 'frames' ? t.frames : t.objFrames;
			let count = (tok === "frames" ? t.nFrames : t.nObjFrames) || 0;   // a sprite sheet counts as all its frames
			for (const s of v.split(',')) {
				if (!s) continue;
				if (count >= LIM.FRAMES) { w(`${tok}: more than ${LIM.FRAMES} pictures`); break; }
				if (pics && !pics.has(s)) { w(`no picture "${s}"`); continue; }
				list.push(s);
				count++;
				const more = pics ? sheetExtra(s) : 0;
				if (count + more > LIM.FRAMES) { w(`${tok}: more than ${LIM.FRAMES} pictures`); break; }
				count += more;
			}
			if (tok === 'frames') t.nFrames = count; else t.nObjFrames = count;
		} else if (tok === 'scroll') {
			const a = cFloat(toks[++k]), b = cFloat(toks[++k]);
			if (a === null || b === null) w('scroll needs two numbers, right then down (like 0.2 0)'); else t.scroll = [a, b];
		} else if (tok === 'top' || tok === 'side' || tok === 'object') {
			const v = toks[++k];
			if (v === undefined) { w(`${tok} needs a picture name`); break; }
			checkPic(v);
			t[tok] = v;
		} else if (tok === 'ceiling') {
			const h = toks[++k], v = toks[++k], f = cFloat(h);
			if (h === undefined || v === undefined || f === null) { w('ceiling needs a height and a texture'); break; }
			checkPic(v);
			t.ceiling = { h: f, tex: v };
		} else if (tok === 'link') {
			const v = toks[++k];
			if (v === undefined) { w('link needs dream names (like garden,pier)'); break; }
			for (const s of v.split(',')) {
				if (!s) continue;
				if (t.links.length >= LIM.LINKS) { w(`more than ${LIM.LINKS} links`); break; }
				if (s.length > LIM.FILE) w(`link name "${s}" too long`); else t.links.push(s);
			}
		} else if (tok === 'steps') {
			const v = toks[++k];
			if (v === undefined) { w('steps needs sound names (like grass1,grass2) or none'); break; }
			if (v.length > LIM.STEPS) w('steps list too long');
			else {
				t.steps = v;
				if (v !== 'none' && S.sounds) for (const s of v.split(',')) if (s && !S.sounds.steps.has(s)) w(`no sound "${s}" in audio/steps`);
			}
		} else if (tok === 'video') {
			const v = toks[++k];
			if (v === undefined) { w("video needs a clip's name"); break; }
			if (videoIndex(d, v, w) >= 0) t.video = v; else t.videoBad = v;
		} else if (tok === 'random_frames') {
			t.random_frames = true;
		} else if (tok === 'walk_through') {
			t.walk_through = true;
		} else if (tok === 'ghost') {
			t.ghost = true;
		} else if (tok === 'chat_auto') {
			t.chat_auto = true;
		} else if (tok === 'chat_name') {
			const v = toks[++k];
			if (v === undefined) { w('chat_name needs a name (use _ for spaces, like Tall_Man)'); break; }
			if (v.length > LIM.CHAT_NAME) w(`chat_name longer than ${LIM.CHAT_NAME} letters; cut short`);
			t.chat_name = v;
		} else if (tok === 'spawn') {
			t.spawn = true;
		} else if (tok === 'start') {
			t.start = true;
		} else {
			w(`unknown word "${tok}"`);
			t.extra.push(tok);
		}
	}
	if (!t.top) {
		if (t.side) t.top = t.side;
		else w(`tile '${ch}' has no top texture`);
	}
	if (t.side === t.top) t.side = null;
	// Sprite sheets play their frames by themselves (dream.c, after the side default): the top's go before the frames
	// list, the object's before object_frames. The model keeps the words as written; these only warn like the game.
	if (pics) {
		const top = sheetExtra(t.top), obj = t.object ? sheetExtra(t.object) : 0;
		if (top) {
			// A sliding sheet plays its frames as repeating pictures of their own (render.c cut_scroll_sheet).
			if (!t.scroll && (t.nFrames || 0) + top > LIM.FRAMES) w(`frames: more than ${LIM.FRAMES} pictures`);
		}
		if (obj && (t.nObjFrames || 0) + obj > LIM.FRAMES) w(`object_frames: more than ${LIM.FRAMES} pictures`);
	}
	if (t.ceiling && t.ceiling.h < t.height + 0.5)
		w(`tile '${ch}' ceiling ${t.ceiling.h} is too low: a ceiling goes at least 0.5 above the tile's own height (${t.height})`);
	if (t.size <= 0) { w('size must be above 0'); t.size = 1; }
	if (t.fps <= 0) { w('fps must be above 0'); t.fps = 4; }
	if (t.pulse < 0 || t.pulse > 1) { w('pulse must be 0 to 1'); t.pulse = 0; }
	if (t.shy < 0) { w('shy must be 0 or more'); t.shy = 0; }
	if (t.caption_range < 0) { w('caption_range must be 0 or more'); t.caption_range = 0; }
	if (t.chat_range < 0) { w('chat_range must be 0 or more'); t.chat_range = 0; }
	if ((t.bob || t.hover || t.pulse || t.shy || t.objFrames.length) && !t.object && !t.video) w(`tile '${ch}' has bob/hover/pulse/shy/object_frames but no object`);
	if (t.wall_pulse < 0 || t.wall_pulse > 1) { w('wall_pulse must be 0 to 1'); t.wall_pulse = 0; }
	if (t.wall_shy < 0) { w('wall_shy must be 0 or more'); t.wall_shy = 0; }
	if (t.wall_fade && (t.wall_fade[0] < 0 || t.wall_fade[0] > 1)) { w('wall_fade must be 0 to 1'); t.wall_fade = null; }
	if (t.wall_fade && !t.wall_fade[0]) t.wall_fade = null;
	if (t.wall_fade && t.wall_fade[1] < 0.5) { w("wall_fade's seconds must be 0.5 or more"); t.wall_fade[1] = 0.5; }
	if (t.scroll && t.frames.length) { w("a tile can't have both frames and scroll; frames left out"); t.framesDropped = t.frames; t.frames = []; }
}

// ---------------------------------------------------------------------------------------------------------------------
// Writing a dream file back
// ---------------------------------------------------------------------------------------------------------------------
function formatSetting(key, v) {
	if (key === 'fog' || key === 'mood' || key === 'breathe') return `${fmt(v[0])} ${fmt(v[1])}`;
	if (key === 'sky_picture') return `${v.pic} ${v.n}`;
	if (key === 'darkness' || key in GRADE) return fmt(v);
	if (key === 'music' || key === 'ambient') return v.vol === 1 ? v.name : `${v.name} ${fmt(v.vol)}`;
	return String(v);
}

// "key   = old value    # note" -> the new value, the note kept in its column.
function replaceValue(line, val) {
	const eq = line.indexOf('=');
	let p = eq + 1;
	while (isWs(line[p])) p++;
	const prefix = line.slice(0, p), rest = line.slice(p);
	const ci = commentIndex(rest, 0, isWs(prefix[prefix.length - 1]));
	const base = prefix + val;
	if (ci < 0) return base;
	const col = prefix.length + ci;
	return (base.length < col ? base.padEnd(col) : base + '  ') + rest.slice(ci);
}

function tileCommentCol(line) {
	const m = /^[ \t]*tile[ \t]+/.exec(line);
	if (!m) return -1;
	return commentIndex(line, m[0].length + 1);
}

function formatTile(t, oldLine) {
	const parts = [`tile ${t.ch}`, `height ${fmt(t.height)}`];
	if (t.top) parts.push(`top ${t.top}`);
	if (t.side && t.side !== t.top) parts.push(`side ${t.side}`);
	if (t.ceiling) parts.push(`ceiling ${fmt(t.ceiling.h)} ${t.ceiling.tex}`);
	const frames = t.frames.length ? t.frames : (t.framesDropped || []);
	if (frames.length) parts.push(`frames ${frames.join(',')}`);
	if (t.scroll) parts.push(`scroll ${fmt(t.scroll[0])} ${fmt(t.scroll[1])}`);
	for (const k of ['wall_bob', 'wall_hover', 'wall_pulse', 'wall_shy']) if (t[k]) parts.push(`${k} ${fmt(t[k])}`);
	if (t.wall_fade) parts.push(`wall_fade ${fmt(t.wall_fade[0])} ${fmt(t.wall_fade[1])}`);
	const video = t.video || t.videoBad;
	if (t.object || video) {
		if (t.object) parts.push(`object ${t.object}`);
		if (video) parts.push(`video ${video}`);
		if (t.size !== 1) parts.push(`size ${fmt(t.size)}`);
		if (t.ghost) parts.push('ghost');
		if (t.objFrames.length) parts.push(`object_frames ${t.objFrames.join(',')}`);
		for (const k of ['bob', 'hover', 'pulse', 'shy']) if (t[k]) parts.push(`${k} ${fmt(t[k])}`);
	}
	// fps also for a sprite sheet playing by itself (it was left out when such a tile was edited).
	const plays = frames.length || t.objFrames.length || sheetExtra(t.top) || sheetExtra(t.side) || sheetExtra(t.object);
	if (t.fps !== 4 && plays) parts.push(`fps ${fmt(t.fps)}`);
	if (t.random_frames) parts.push('random_frames');
	if (t.walk_through) parts.push('walk_through');
	if (t.glow) parts.push(`glow ${t.glow}`);
	if (t.steps) parts.push(`steps ${t.steps}`);
	if (t.links.length) parts.push(`link ${t.links.join(',')}`);
	if (t.spawn) parts.push('spawn');
	if (t.start) parts.push('start');
	if (t.caption_range) parts.push(`caption_range ${fmt(t.caption_range)}`);
	if (t.chat_range) parts.push(`chat_range ${fmt(t.chat_range)}`);
	if (t.chat_auto) parts.push('chat_auto');
	if (t.chat_name) parts.push(`chat_name ${t.chat_name}`);
	parts.push(...t.extra);
	const indent = oldLine ? /^[ \t]*/.exec(oldLine)[0] : '';
	let s = indent + parts.join('  ');
	if (t.comment) {
		const col = oldLine ? tileCommentCol(oldLine) : -1;
		s = (col > s.length ? s.padEnd(col) : s + '   ') + t.comment;
	}
	return s;
}

function formatThing(k) {
	const parts = [`thing ${k.name}`];
	if (k.model) parts.push(`model ${k.model}`);
	else {
		if (k.pic) parts.push(`picture ${k.pic}`);
		const video = k.video || k.videoBad;
		if (video) parts.push(`video ${video}`);
	}
	if (k.model && k.videoDropped) parts.push(`video ${k.videoDropped}`);
	if (k.size !== 1) parts.push(`size ${fmt(k.size)}`);
	if (k.ghost) parts.push('ghost');
	if (k.face) parts.push('face');
	const needs = moveNeeds(k.move);
	if (k.move !== 'still') parts.push(`move ${k.move}` + (needs === 'xz' ? ` ${fmt(k.mx)} ${fmt(k.mz)}` : needs === 'r' ? ` ${fmt(k.range)}` : ''));
	if (k.move !== 'still' && k.speed !== 1) parts.push(`speed ${fmt(k.speed)}`);
	for (const key of ['hover', 'bob', 'pulse', 'shy', 'spin']) if (k[key]) parts.push(`${key} ${fmt(k[key])}`);
	if (k.fps !== 4 && k.pic) parts.push(`fps ${fmt(k.fps)}`);
	if (k.random_frames) parts.push('random_frames');
	if (k.links.length) parts.push(`link ${k.links.join(',')}`);
	parts.push(...k.extra);
	const s = parts.join('  ');
	return k.comment ? s + '   ' + k.comment : s;
}
function formatPlace(p) {
	const s = `place ${p.name}  ${fmt(p.x)} ${fmt(p.z)}` + (p.turn ? ` ${fmt(p.turn)}` : '');
	return p.comment ? s + '   ' + p.comment : s;
}

const gridRows = d => d.grid.map(r => trimEnd(r.join('')));

function serializeDream(d) {
	const repl = new Map(), before = new Map(), after = new Map();
	const add = (m, i, lines) => { if (!m.has(i)) m.set(i, []); m.get(i).push(...lines); };
	const tileLines = d.tiles.filter(t => t.line >= 0).map(t => t.line);
	const firstTile = tileLines.length ? Math.min(...tileLines) : -1;
	const lastTile = tileLines.length ? Math.max(...tileLines) : -1;
	const setLines = Object.values(d.setLine);
	const lastSet = setLines.length ? Math.max(...setLines) : -1;

	// Settings: changed ones in place, new ones after the last setting (or before the tiles / the map).
	// Newly dismissed warnings ("ignore" lines) go with them.
	const newSet = d.ignores.filter(g => g.line < 0).map(g => `ignore ${g.text}`), newSetLater = [];
	for (const key of SETTINGS) {
		if (!d.setDirty[key]) continue;
		if (d.set[key] === null) { if (d.setLine[key] !== undefined) repl.set(d.setLine[key], null); continue; }
		const val = formatSetting(key, d.set[key]);
		if (d.setLine[key] !== undefined) repl.set(d.setLine[key], replaceValue(d.lines[d.setLine[key]], val));
		else newSetLater.push(`${key.padEnd(6)} = ${val}`);
	}
	// Captions: an edited one in place (or deleted), a new one right after its tile's line (or with the new tiles).
	const capAfter = [];
	for (const t of d.tiles) {
		const line = t.caption ? `caption ${t.ch} ${t.caption}` + (t.capComment ? '   ' + t.capComment : '') : null;
		if (t.capLine >= 0) { if (t.capDirty) repl.set(t.capLine, line); }
		else if (line) { if (t.line >= 0) add(after, t.line, [line]); else capAfter.push(line); }
		// Its chat line the same way (after the caption, if both are new).
		const cl = t.chat ? `chat ${t.ch} ${t.chat}` + (t.chatComment ? '   ' + t.chatComment : '') : null;
		if (t.chatLine >= 0) { if (t.chatDirty) repl.set(t.chatLine, cl); }
		else if (cl) { if (t.line >= 0) add(after, t.line, [cl]); else capAfter.push(cl); }
	}
	// Tiles: changed ones in place, new ones after the last tile line (or before the map).
	const newTiles = [];
	for (const t of d.tiles) {
		if (t.line >= 0) { if (t.dirty) repl.set(t.line, formatTile(t, d.lines[t.line])); }
		else newTiles.push(formatTile(t, null));
	}
	newTiles.push(...capAfter);
	// Things and places: changed ones in place; new things after the last thing line, new places after the last place
	// line (or the things); with neither yet, after the tiles.
	const thingAt = d.things.filter(k => k.line >= 0).map(k => k.line), placeAt = d.places.filter(p => p.line >= 0).map(p => p.line);
	const lastThing = thingAt.length ? Math.max(...thingAt) : -1, lastPlace = placeAt.length ? Math.max(...placeAt) : -1;
	const newThings = [], newPlaces = [], block = [];
	for (const k of d.things) { if (k.line < 0) newThings.push(formatThing(k)); else if (k.dirty) repl.set(k.line, formatThing(k)); }
	for (const p of d.places) { if (p.line < 0) newPlaces.push(formatPlace(p)); else if (p.dirty) repl.set(p.line, formatPlace(p)); }
	if (lastThing >= 0) add(after, lastThing, newThings); else block.push(...newThings);
	if (lastPlace >= 0) add(after, lastPlace, newPlaces); else if (lastThing >= 0) add(after, lastThing, newPlaces); else block.push(...newPlaces);
	if (block.length) newTiles.push('', ...block);
	for (const i of d.deletedLines) repl.set(i, null);

	const appendEnd = [];
	newSet.push(...newSetLater);
	if (newSet.length) {
		if (lastSet >= 0) add(after, lastSet, newSet);
		else if (firstTile >= 0) add(before, firstTile, [...newSet, '']);
		else if (d.mapLine >= 0) add(before, d.mapLine, [...newSet, '']);
		else appendEnd.push(...newSet, '');
	}
	if (newTiles.length) {
		if (lastTile >= 0) add(after, lastTile, newTiles);
		else if (d.mapLine >= 0) add(before, d.mapLine, [...newTiles, '']);
		else appendEnd.push(...newTiles, '');
	}

	const rows = gridRows(d);
	const mapChanged = rows.length !== d.origRows.length || rows.some((r, i) => r !== d.origRows[i]);
	const rowsStart = d.mapLine + 1, rowsEnd = d.endLine >= 0 ? d.endLine : d.lines.length;
	const out = [];
	for (let i = 0; i < d.lines.length; i++) {
		if (before.has(i)) out.push(...before.get(i));
		if (d.mapLine >= 0 && mapChanged && i >= rowsStart && i < rowsEnd) {
			if (i === rowsStart) out.push(...rows);
			continue;
		}
		if (repl.has(i)) { const v = repl.get(i); if (v !== null) out.push(v); }
		else out.push(d.lines[i]);
		if (after.has(i)) out.push(...after.get(i));
		if (d.mapLine >= 0 && mapChanged && i === d.mapLine && rowsStart === rowsEnd) out.push(...rows);
	}
	if (d.mapLine >= 0 && d.endLine < 0 && mapChanged) out.push('end');
	out.push(...appendEnd);
	if (d.mapLine < 0) {
		if (out.length && out[out.length - 1] !== '') out.push('');
		out.push('map:', ...rows, 'end');
	}
	return (d.bom ? String.fromCharCode(0xFEFF) : '') + out.join(d.eol) + (d.finalNewline || d.isNew ? d.eol : '');
}

function newDreamText(file, title, pics) {
	const pick = (...names) => names.find(n => pics.has(n)) || [...pics][0] || 'grass';
	const floor = pick('grass', 'boards', 'stone'), wall = pick('brick', 'plaster', 'stone');
	return [
		`# ${title}`,
		'# (The format is explained at the top of garden.txt. Made with the Dream Maker.)',
		'',
		`name   = ${title}`,
		'sky    = 3A2550',
		'fog    = 4 14',
		'light  = FFFFFF',
		'facing = north',
		'mood   = 0 0',
		'',
		`tile .  height 0  top ${floor}`,
		`tile @  height 0  top ${floor}  spawn`,
		`tile #  height 2  top ${wall}`,
		'',
		'map:',
		'#########',
		'#.......#',
		'#.......#',
		'#.......#',
		'#...@...#',
		'#########',
		'end',
		'',
	].join('\n');
}

// ---------------------------------------------------------------------------------------------------------------------
// Files: the real folder (File System Access API) or, for tests, files in memory (window.DM_FILES)
// ---------------------------------------------------------------------------------------------------------------------
function dirProvider(dir) {
	async function folder(parts, create) { let d = dir; for (const p of parts) d = await d.getDirectoryHandle(p, { create: !!create }); return d; }
	async function handle(path, create) {   // creating a file makes its folders too (romfs/models the first time)
		const parts = path.split('/');
		return (await folder(parts.slice(0, -1), create)).getFileHandle(parts[parts.length - 1], { create: !!create });
	}
	return {
		name: dir.name,
		async list(path) { const out = []; for await (const [name, h] of (await folder(path.split('/'))).entries()) if (h.kind === 'file') out.push(name); return out.sort(); },
		async readText(p) { return (await (await handle(p)).getFile()).text(); },
		async modified(p) { return (await (await handle(p)).getFile()).lastModified; },
		async imageURL(p) { return URL.createObjectURL(await (await handle(p)).getFile()); },
		async readBytes(p) { return new Uint8Array(await (await (await handle(p)).getFile()).arrayBuffer()); },
		async writeText(p, t) { const w = await (await handle(p, true)).createWritable(); await w.write(t); await w.close(); },
		async writeBytes(p, blob) { const w = await (await handle(p, true)).createWritable(); await w.write(blob); await w.close(); },
		async remove(p) { const parts = p.split('/'); await (await folder(parts.slice(0, -1))).removeEntry(parts[parts.length - 1]); },
	};
}

function memoryProvider(files) {
	const stamp = {};
	let clock = 1;
	return {
		name: 'test files',
		async list(path) { return Object.keys(files).filter(k => k.startsWith(path + '/') && !k.slice(path.length + 1).includes('/')).map(k => k.slice(path.length + 1)).sort(); },
		async readText(p) { if (!(p in files)) throw new Error('no file ' + p); return files[p]; },
		async modified(p) { return stamp[p] || 0; },
		async imageURL(p) { return files[p]; },
		async readBytes(p) { if (!(p in files)) throw new Error('no file ' + p); return new Uint8Array(await (await fetch(files[p])).arrayBuffer()); },
		async writeText(p, t) { files[p] = t; stamp[p] = clock++; },
		async writeBytes(p, blob) {
			files[p] = await new Promise(ok => { const r = new FileReader(); r.onload = () => ok(r.result); r.readAsDataURL(blob); });
			stamp[p] = clock++;
		},
		async remove(p) { delete files[p]; },
	};
}

const idb = {
	open() { return new Promise((ok, bad) => { const r = indexedDB.open('ijhh-dream-maker', 1); r.onupgradeneeded = () => r.result.createObjectStore('kv'); r.onsuccess = () => ok(r.result); r.onerror = () => bad(r.error); }); },
	async get(k) { const db = await this.open(); return new Promise(ok => { const r = db.transaction('kv').objectStore('kv').get(k); r.onsuccess = () => ok(r.result); r.onerror = () => ok(undefined); }); },
	async set(k, v) { const db = await this.open(); return new Promise(ok => { const t = db.transaction('kv', 'readwrite'); t.objectStore('kv').put(v, k); t.oncomplete = ok; t.onerror = ok; }); },
};

function loadImage(url) {
	return new Promise((ok, bad) => { const i = new Image(); i.onload = () => ok(i); i.onerror = () => bad(new Error('could not load ' + url)); i.src = url; });
}

// ---------------------------------------------------------------------------------------------------------------------
// Editor state
// ---------------------------------------------------------------------------------------------------------------------
const S = {
	fs: null, test: !!window.DM_FILES,
	pics: new Map(),          // name -> { img, w, h, folder }
	picDupes: [],
	picSig: '',               // the picture folders' file names and dates, to notice changes
	dreams: new Map(),        // file -> dream
	cur: null,
	view: 'map', tool: 'brush', brush: '.', sel: null,
	mode: 'tiles',            // the left panel: 'tiles' (paint) or 'things' (place things)
	thingSel: null, placeSel: -1, tdrag: null,   // the thing kind picked, the copy picked on the map, a copy being dragged
	models: new Map(),        // name -> box model (models.js) in romfs/models
	modelSig: '',
	zoom: 22,
	layers: { sides: true, objects: true, things: true, roofs: true, light: true, letters: false, heights: false, grid: true },
	hover: null, drag: null,
	gameTxt: null, gameMtime: 0, firstDream: 'garden', firstDirty: false,
	sounds: null,             // { music, ambient, steps }: Maps of sound name -> 'ogg' or 'wav' in romfs/audio/<folder>
	soundSig: '', stepRules: new Map(),   // steps.txt: picture (or "default") -> "sound, sound"
	preview: null,            // { id, audio } while a sound plays here
	gpos: JSON.parse(localStorage.getItem('ijhh-dm-graph') || '{}'),
	graphHits: null, gdrag: null, gpanDrag: null,
	gpan: JSON.parse(localStorage.getItem('ijhh-dm-graph-pan') || '{"x":0,"y":0}'),   // middle-drag moves the whole graph
};
const $ = id => document.getElementById(id);
const picSet = () => new Set(S.pics.keys());
// A sprite sheet (the user's request, 2026-12-08): a picture named like flower_x4 holds that many frames side by side,
// equally wide (render.c sheet_frames_in_name: 2 to 16, the width must split evenly; otherwise it's one picture).
// w is one frame's width (what the game sizes things by), fullW the PNG's, n the frames.
function picEntry(name, img, folder) {
	const W = img.naturalWidth, h = img.naturalHeight, m = /_x(\d+)$/.exec(name);
	const want = m ? parseInt(m[1], 10) : 0;
	const n = want >= 2 && want <= LIM.FRAMES && W % want === 0 ? want : 1;
	return { img, w: W / n, h, fullW: W, n, folder, badSheet: m && n === 1 ? want : 0 };
}
const sheetExtra = name => { const p = name && S.pics && S.pics.get(name); return p ? p.n - 1 : 0; };
const dreamPath = f => `romfs/dreams/${f}.txt`;
const tileOf = (d, ch) => d.tiles.find(t => t.ch === ch);

function el(tag, attrs, ...kids) {
	const e = document.createElement(tag);
	for (const [k, v] of Object.entries(attrs || {})) {
		if (k === 'class') e.className = v;
		else if (k === 'text') e.textContent = v;
		else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
		else if (k === 'value' || k === 'checked' || k === 'disabled' || k === 'selected') e[k] = v;
		else if (v !== false && v != null) e.setAttribute(k, v === true ? '' : v);
	}
	for (const k of kids) if (k != null) e.append(k);
	return e;
}

function status(msg) { $('status').textContent = msg; }

// ---------------------------------------------------------------------------------------------------------------------
// Loading
// ---------------------------------------------------------------------------------------------------------------------
async function openFolder(dir) {
	try { await (await dir.getDirectoryHandle('romfs')).getDirectoryHandle('dreams'); }
	catch (e) {
		alert(`"${dir.name}" doesn't look like the game's folder.\n\nChoose apps\\ijusthitmyhead: the folder with romfs and gfx inside (above the tools folder).`);
		return;
	}
	S.fs = dirProvider(dir);
	await idb.set('dir', dir);
	await loadAll();
}

// The PNGs in gfx/textures and gfx/objects, with their dates: a change means the pictures need reloading.
async function pictureFiles() {
	const out = [];
	for (const folder of ['textures', 'objects']) {
		let names = [];
		try { names = (await S.fs.list('gfx/' + folder)).filter(n => /\.png$/i.test(n)); } catch (e) { /* no folder */ }
		for (const n of names) out.push({ folder, n, m: await S.fs.modified(`gfx/${folder}/${n}`) });
	}
	return out;
}

async function loadPictures(files) {
	files = files || await pictureFiles();
	S.picSig = JSON.stringify(files);
	S.pics.clear();
	S.picDupes = [];
	for (const folder of ['textures', 'objects']) {
		const names = files.filter(f => f.folder === folder).map(f => f.n);
		for (const n of names) {
			const name = n.replace(/\.png$/i, '');
			try {
				const img = await loadImage(await S.fs.imageURL(`gfx/${folder}/${n}`));
				if (S.pics.has(name)) S.picDupes.push(name);
				else S.pics.set(name, picEntry(name, img, folder));
			} catch (e) { status(`Couldn't load gfx/${folder}/${n}`); }
		}
	}
}

// The sounds in romfs/audio/music, ambient and steps (.ogg or .wav; audio.c plays .ogg if both exist),
// and steps.txt's date: a change means reloading them.
async function soundFiles() {
	const out = {};
	for (const k of ['music', 'ambient', 'steps']) {
		let names = [];
		try { names = (await S.fs.list('romfs/audio/' + k)).filter(n => /\.(wav|ogg)$/.test(n)); } catch (e) { /* no folder */ }
		out[k] = names;
	}
	try { out.rules = await S.fs.modified('romfs/audio/steps.txt'); } catch (e) { out.rules = 0; }
	// The video clips (romfs/video/NAME.ijv, tools/make_video.bat), with their dates.
	out.video = [];
	try {
		for (const n of (await S.fs.list('romfs/video')).filter(n => /\.ijv$/.test(n))) out.video.push([n, await S.fs.modified('romfs/video/' + n)]);
	} catch (e) { /* no folder */ }
	return out;
}

async function loadSounds(files) {
	files = files || await soundFiles();
	S.soundSig = JSON.stringify(files);
	const byName = list => {
		const m = new Map();
		for (const f of list) { const n = f.slice(0, -4), ext = f.slice(-3); if (!m.has(n) || ext === 'ogg') m.set(n, ext); }
		return m;
	};
	S.sounds = { music: byName(files.music), ambient: byName(files.ambient), steps: byName(files.steps) };
	// Clips: name -> their bytes (the 3DS view plays them; their header gives the shape).
	S.videos = new Map();
	for (const [n] of files.video || []) {
		try {
			const b = await S.fs.readBytes('romfs/video/' + n);
			if (b.length >= 16 && String.fromCharCode(b[0], b[1], b[2], b[3]) === 'IJV1') S.videos.set(n.slice(0, -4), b);
		} catch (e) { /* unreadable: left out */ }
	}
	try { S.stepRules = parseStepRules(await S.fs.readText('romfs/audio/steps.txt')); } catch (e) { S.stepRules = new Map(); }
}

// steps.txt ("picture = sound, sound", "default = ..."), read like text.c's text_settings.
function parseStepRules(text) {
	const rules = new Map();
	for (let line of text.split('\n')) {
		if (line.charCodeAt(0) === 0xFEFF) line = line.slice(1);
		line = stripComment(skipWs(line.replace(/\r$/, ''))).body;
		const eq = line.indexOf('=');
		if (eq < 0) continue;
		const key = line.slice(0, eq).trim();
		if (key) rules.set(key, line.slice(eq + 1).trim());
	}
	return rules;
}
// What a floor picture walks like without its own "steps" (audio.c steps_for).
const floorSteps = top => S.stepRules.get(top) ?? S.stepRules.get('default') ?? 'none';

// The box models in romfs/models (models.js), with their dates. Read before the dreams (a thing's missing model is a
// problem only when the models are known); a model with unsaved edits here is kept.
async function modelFiles() {
	let names = [];
	try { names = (await S.fs.list('romfs/models')).filter(n => /\.txt$/.test(n)); } catch (e) { /* no folder yet */ }
	const out = [];
	for (const n of names) out.push({ n, m: await S.fs.modified('romfs/models/' + n) });
	return out;
}
const modelDirty = m => m.isNew || !!m.renamedFrom || MD.serializeModel(m) !== m.savedText;
async function loadModels(files) {
	files = files || await modelFiles();
	S.modelSig = JSON.stringify(files);
	const keep = new Map([...S.models].filter(([, m]) => modelDirty(m)));
	S.models = new Map();
	for (const f of files) {
		const name = f.n.slice(0, -4);
		if (keep.has(name)) { S.models.set(name, keep.get(name)); continue; }
		const m = MD.parseModel(name, await S.fs.readText('romfs/models/' + f.n), picSet());
		m.mtime = f.m;
		S.models.set(name, m);
	}
	for (const [n, m] of keep) if (!S.models.has(n)) S.models.set(n, m);
}

async function loadDream(file) {
	const p = dreamPath(file);
	const d = parseDream(file, await S.fs.readText(p), picSet());
	d.mtime = await S.fs.modified(p);
	return d;
}

async function loadAll() {
	await loadPictures();
	await loadSounds();
	S.models = new Map();
	await loadModels();
	try {
		S.gameTxt = await S.fs.readText('romfs/game.txt');
		S.gameMtime = await S.fs.modified('romfs/game.txt');
		const m = /^[ \t]*first_dream[ \t]*=[ \t]*([^ \t#\r\n]+)/m.exec(S.gameTxt);
		if (m) S.firstDream = m[1];
		S.everyNight = /^[ \t]*night_start[ \t]*=[ \t]*first_dream\b/m.test(S.gameTxt);
	} catch (e) { S.gameTxt = null; }
	S.firstDirty = false;
	S.dreams.clear();
	const files = (await S.fs.list('romfs/dreams')).filter(n => /\.txt$/.test(n)).map(n => n.slice(0, -4));
	for (const f of files) S.dreams.set(f, await loadDream(f));
	$('welcome').style.display = 'none';
	$('folderName').textContent = S.fs.name;
	const want = new URLSearchParams(location.search).get('dream');
	openDream(S.dreams.has(want) ? want : S.dreams.has(S.firstDream) ? S.firstDream : [...S.dreams.keys()][0] || null);
	status(`Opened ${S.dreams.size} dreams and ${S.pics.size} pictures.`);
}

// ---------------------------------------------------------------------------------------------------------------------
// Problems
// ---------------------------------------------------------------------------------------------------------------------
function checkDream(d) {
	const p = parseDream(d.file, serializeDream(d), picSet());
	const out = p.warnings.map(w => ({ msg: (w.line > 0 ? `line ${w.line}: ` : '') + w.msg, key: w.msg, ch: w.ch, cellCh: w.cellCh }));
	if (!p.hasMap || !p.h) out.unshift({ msg: "There's no map, so the game can't open this dream.", bad: true });
	for (const t of d.tiles)
		for (const l of t.links)
			if (!SPECIAL_LINKS[l] && !S.dreams.has(l)) out.push({ msg: `'${t.ch}' leads to "${l}", but there's no dream by that name`, ch: t.ch, bad: true });
	const sp = d.tiles.filter(t => t.spawn);
	if (sp.length > 1) out.push({ msg: `Several tile kinds say "you arrive here"; only the last one, '${sp[sp.length - 1].ch}', counts`, ch: sp[0].ch });
	if (p.spawnCells > LIM.SPAWNS) out.push({ msg: `You arrive on one of the first ${LIM.SPAWNS} arrival cells; the other ${p.spawnCells - LIM.SPAWNS} are never used` });
	const st = d.tiles.filter(t => t.start);
	if (st.length > 1) out.push({ msg: `Several tile kinds say "a night starts here"; only the last one, '${st[st.length - 1].ch}', counts`, ch: st[0].ch });
	if (p.startCells > LIM.SPAWNS) out.push({ msg: `A night starts on one of the first ${LIM.SPAWNS} start cells; the other ${p.startCells - LIM.SPAWNS} are never used` });
	// Picture sizes (the parser only knows names): frames must match the top picture; scroll needs a power-of-two
	// texture from gfx/textures (romfs/gfx/single/ is made only from those).
	const pow2 = n => n >= 8 && (n & (n - 1)) === 0;
	let spots = 0, fxCells = 0, chatSpots = 0;
	for (const t of d.tiles) {
		const top = S.pics.get(t.top);
		if (top) for (const f of t.frames) {
			const q = S.pics.get(f);
			if (q && (q.w !== top.w || q.h !== top.h)) {
				out.push({ msg: `'${t.ch}': frames must be the same size as the top picture (${top.w}x${top.h}); "${f}" is ${q.w}x${q.h}`, ch: t.ch, bad: true });
				break;
			}
		}
		if (top && t.scroll) {
			if (top.folder !== 'textures') out.push({ msg: `'${t.ch}' slides, but its top picture "${t.top}" is in gfx\\objects; sliding needs one from gfx\\textures`, ch: t.ch, bad: true });
			else if (!pow2(top.w) || !pow2(top.h)) out.push({ msg: `'${t.ch}' slides, but its top picture is ${top.w}x${top.h}; sliding needs sides of 8, 16, 32... pixels`, ch: t.ch, bad: true });
		}
		if (t.caption) spots += cellCount(d, t.ch);
		if (t.chat) chatSpots += cellCount(d, t.ch);
		if (tileHasFx(t)) fxCells += cellCount(d, t.ch);
	}
	if (spots > LIM.CAPTION_SPOTS) out.push({ msg: `${spots} cells have captions; the game shows the first ${LIM.CAPTION_SPOTS}` });
	if (chatSpots > LIM.CHAT_SPOTS) out.push({ msg: `${chatSpots} cells have chat boxes; you can talk to the first ${LIM.CHAT_SPOTS} (from the top row down)` });
	if (fxCells > LIM.FX_CELLS) out.push({ msg: `${fxCells} cells move or fade by themselves; the game moves the first ${LIM.FX_CELLS} (from the top row down) and keeps the rest still` });
	for (const k of d.things) {
		for (const l of k.links)
			if (!SPECIAL_LINKS[l] && !S.dreams.has(l)) out.push({ msg: `Thing "${k.name}" leads to "${l}", but there's no dream by that name`, thing: k.name, bad: true });
		if (!placeCount(d, k.name)) out.push({ msg: `Thing "${k.name}" isn't placed anywhere (pick it under Things, then click the map)`, thing: k.name });
	}
	// Dismissed: a yellow problem whose words (without "line N: ") match one of the dream's "ignore" lines.
	const ignored = new Set(d.ignores.map(g => g.text));
	for (const q of out) {
		q.key = q.key || q.msg;
		q.canDismiss = !q.bad && commentIndex(q.key) < 0;   // a " #" in it would be cut off as a comment
		q.dismissed = q.canDismiss && ignored.has(q.key);
	}
	return out;
}

// Dismissing a yellow problem writes "ignore <its words>" into the dream (undoable; saved with Save), which hides
// it here and on the 3DS. Bringing it back deletes that line.
function dismissProblem(p, on) {
	const d = S.cur;
	if (!d) return;
	pushUndo();
	if (on) { if (!d.ignores.some(g => g.text === p.key)) d.ignores.push({ text: p.key, line: -1 }); }
	else {
		for (const g of d.ignores.filter(x => x.text === p.key)) if (g.line >= 0) d.deletedLines.push(g.line);
		d.ignores = d.ignores.filter(x => x.text !== p.key);
	}
	refreshAll();
}

// Which nights begin in first_dream: every one with game.txt's night_start = first_dream, else only night 1.
function firstWhen() { return S.everyNight ? 'every night' : 'night 1'; }

function globalProblems() {
	const out = [];
	if (S.dreams.size > LIM.DREAMS) out.push({ msg: `The game reads at most ${LIM.DREAMS} dreams; you have ${S.dreams.size}`, bad: true });
	if (!S.dreams.has(S.firstDream)) out.push({ msg: `game.txt starts ${firstWhen()} in "${S.firstDream}", which doesn't exist`, bad: true });
	for (const n of S.picDupes) out.push({ msg: `Two pictures are called "${n}" (in textures and objects); rename one`, bad: true });
	let area = 0;
	for (const [n, p] of S.pics) {
		const file = `gfx\\${p.folder}\\${n}.png`;
		if (!/^[A-Za-z0-9_.-]+$/.test(n)) out.push({ msg: `${file} has a space or an unusual character in its name: that breaks the build. Rename it (letters, numbers, - and _).`, bad: true });
		if (n.length > PIC.NAME) out.push({ msg: `${file}: the name is longer than ${PIC.NAME} letters, so the game can't find it`, bad: true });
		if (p.fullW > PIC.SHEET || p.h > PIC.SHEET) out.push({ msg: `${file} is bigger than ${PIC.SHEET}x${PIC.SHEET}, the largest the 3DS can use`, bad: true });
		if (p.badSheet) out.push({ msg: `${file}: the name says ${p.badSheet} frames, but ${p.badSheet < 2 || p.badSheet > LIM.FRAMES ? `a sheet has 2 to ${LIM.FRAMES}` : `its width (${p.fullW}) doesn't split into ${p.badSheet} equal frames`}; it's used as one picture` });
		area += p.fullW * p.h;
	}
	if (S.pics.size > PIC.MAX) out.push({ msg: `The game loads at most ${PIC.MAX} pictures; there are ${S.pics.size}`, bad: true });
	const full = area / (PIC.SHEET * PIC.SHEET);
	if (full > 0.75) out.push({ msg: `The pictures fill about ${Math.round(full * 100)}% of the one ${PIC.SHEET}x${PIC.SHEET} sheet they're packed into; when it's full, the build fails. Use smaller or fewer pictures.`, bad: full > 1 });
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Adding pictures from anywhere on the PC (copied into gfx/textures or gfx/objects)
// ---------------------------------------------------------------------------------------------------------------------
function addPictures(folder, onPick) {
	const input = el('input', { type: 'file', accept: '.png,image/png', multiple: true });
	input.onchange = async () => {
		let last = null;
		for (const f of input.files) last = (await importPicture(f, folder)) || last;
		if (last && onPick) onPick(last); else refreshAll();
	};
	input.click();
}

async function importPicture(file, folder) {
	if (!/\.png$/i.test(file.name) && file.type !== 'image/png') { alert(`${file.name} isn't a PNG. Save it as .png first.`); return null; }
	let img;
	try { img = await loadImage(URL.createObjectURL(file)); } catch (e) { alert(`${file.name} couldn't be opened as a picture.`); return null; }
	const w = img.naturalWidth, h = img.naturalHeight;
	if (w > PIC.SHEET || h > PIC.SHEET) { alert(`${file.name} is ${w}x${h}; the 3DS can use at most ${PIC.SHEET}x${PIC.SHEET}. (Walls and floors: our textures are 16x16. Objects: 32 pixels = one tile.)`); return null; }
	let name = file.name.replace(/\.png$/i, '').toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '').slice(0, PIC.NAME) || 'picture';
	for (;;) {
		const where = folder === 'textures' ? 'gfx\\textures (walls and floors)' : 'gfx\\objects (things that stand up)';
		const ans = prompt(`Add ${file.name} (${w}x${h}) to ${where} as:\n(letters, numbers, - and _; dream files use this name)`, name);
		if (ans === null) return null;
		name = ans.trim();
		if (!/^[A-Za-z0-9_-]+$/.test(name)) { alert('Use only letters, numbers, - and _ (no spaces).'); name = name.replace(/[^A-Za-z0-9_-]+/g, '_'); continue; }
		if (name.length > PIC.NAME) { alert(`At most ${PIC.NAME} letters.`); name = name.slice(0, PIC.NAME); continue; }
		const old = S.pics.get(name);
		if (old && old.folder !== folder) { alert(`There's already a picture called "${name}" in gfx\\${old.folder}. Every picture needs its own name.`); continue; }
		if (old && !confirm(`Replace the existing gfx\\${folder}\\${name}.png with this one?`)) continue;
		break;
	}
	try {
		await S.fs.writeBytes(`gfx/${folder}/${name}.png`, file);
	} catch (e) { alert('Could not copy the picture: ' + e.message); return null; }
	S.pics.set(name, picEntry(name, img, folder));
	S.picSig = JSON.stringify(await pictureFiles());
	status(`Added gfx\\${folder}\\${name}.png (${w}x${h}). It's usable here now; rebuild (build_cia.bat) to see it on the 3DS.`);
	return name;
}

// ---------------------------------------------------------------------------------------------------------------------
// Sounds: adding them from anywhere on the PC (converted to the WAV the game plays) and listening to them
// ---------------------------------------------------------------------------------------------------------------------
const SOUND_QUALITY = {
	hi:  { rate: 32000, chans: 2, text: '32 kHz stereo, 7.7 MB/min' },
	mid: { rate: 22050, chans: 2, text: '22 kHz stereo, 5.3 MB/min' },
	lo:  { rate: 22050, chans: 1, text: '22 kHz mono, 2.6 MB/min' },
};
const soundQuality = () => SOUND_QUALITY[localStorage.getItem('ijhh-dm-quality')] ? localStorage.getItem('ijhh-dm-quality') : 'mid';
const secs = s => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

function addSounds(folder, onPick) {
	const input = el('input', { type: 'file', accept: 'audio/*,.wav,.mp3,.ogg,.oga,.flac,.m4a,.aac,.opus,.webm', multiple: true });
	input.onchange = async () => {
		let last = null;
		for (const f of input.files) last = (await importSound(f, folder)) || last;
		if (last && onPick) onPick(last); else refreshAll();
	};
	input.click();
}

// Is this an Ogg Vorbis file (what audio.c's Tremor decodes)? Ogg can also hold Opus, which the game can't play.
const oggKind = b => b.length < 36 || String.fromCharCode(...b.slice(0, 4)) !== 'OggS' ? null
	: String.fromCharCode(...b.slice(29, 35)) === 'vorbis' ? 'vorbis' : String.fromCharCode(...b.slice(28, 36)) === 'OpusHead' ? 'opus' : 'other';
// An Ogg Vorbis file's channels and rate (its identification header, right after the first page's header) and length
// (the last page's granule position = samples), without decoding it.
function oggInfo(buf) {
	const v = new DataView(buf), b = new Uint8Array(buf);
	const chans = v.getUint8(39), rate = v.getUint32(40, true);
	let samples = 0;
	for (let i = b.length - 27; i >= 0; i--)
		if (b[i] === 79 && b[i + 1] === 103 && b[i + 2] === 103 && b[i + 3] === 83) { samples = v.getUint32(i + 6, true) + v.getUint32(i + 10, true) * 4294967296; break; }
	return { chans, rate, secs: rate ? samples / rate : 0 };
}

// Adds a sound from anywhere on the PC to romfs/audio/<folder>/. Music and ambient: an Ogg Vorbis file is copied as it
// is (about a tenth the size of a WAV); anything else becomes a WAV only if the user agrees (they're big; the user
// chose Ogg on 2026-12-06 to keep the download small). Footsteps: whatever it is becomes a 22 kHz mono WAV, at most
// 2 s (the game keeps them in memory, and they're short anyway).
async function importSound(file, folder) {
	const q = folder === 'steps' ? { rate: 22050, chans: 1 } : SOUND_QUALITY[soundQuality()];
	const bytes = await file.arrayBuffer(), kind = oggKind(new Uint8Array(bytes, 0, Math.min(64, bytes.byteLength)));
	if (kind === 'opus' && folder !== 'steps') { alert(`${file.name} is Ogg Opus, which the 3DS game can't play. Export it as Ogg Vorbis instead (in Audacity: File > Export Audio, "Ogg Vorbis").`); return null; }
	const asOgg = folder !== 'steps' && kind === 'vorbis' && bytes.byteLength > 44;
	if (folder !== 'steps' && !asOgg &&   // asked before decoding: no point decoding a long song only to say no
		!confirm(`${file.name} isn't Ogg Vorbis, so it would go in as a big WAV (${SOUND_QUALITY[soundQuality()].text}).\n\n` +
			`As Ogg it would be about a tenth of that: open it in Audacity, use File > Export Audio, choose "Ogg Vorbis", and add that file instead.\n\n` +
			`OK = add it as a WAV anyway. Cancel = don't add it.`)) return null;
	let ab;
	if (asOgg) {   // copied as it is: no need to decode it
		const o = oggInfo(bytes);
		if (o.chans < 1 || o.chans > 2) { alert(`${file.name} has ${o.chans} channels; the 3DS plays mono or stereo. Export it as stereo.`); return null; }
		ab = { duration: o.secs };
	} else {
		try { ab = await new OfflineAudioContext(1, 1, q.rate).decodeAudioData(bytes.slice(0)); }
		catch (e) { alert(`${file.name} couldn't be read as a sound. ogg, mp3, wav, flac and m4a work.`); return null; }
	}
	let name = file.name.replace(/\.[^.]*$/, '').toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '').slice(0, LIM.SOUND) || 'sound';
	for (;;) {
		const ans = prompt(`Add ${file.name} (${secs(ab.duration)}) to romfs\\audio\\${folder} as:\n(letters, numbers, - and _; dream files use this name)`, name);
		if (ans === null) return null;
		name = ans.trim();
		if (!/^[A-Za-z0-9_-]+$/.test(name)) { alert('Use only letters, numbers, - and _ (no spaces).'); name = name.replace(/[^A-Za-z0-9_-]+/g, '_'); continue; }
		if (name.length > LIM.SOUND) { alert(`At most ${LIM.SOUND} letters.`); name = name.slice(0, LIM.SOUND); continue; }
		if (name === 'none') { alert('"none" means no sound. Pick another name.'); continue; }
		if (S.sounds[folder].has(name) && !confirm(`Replace the existing romfs\\audio\\${folder}\\${name}.${S.sounds[folder].get(name)} with this one?`)) continue;
		break;
	}
	const ext = asOgg ? 'ogg' : 'wav';
	let frames = asOgg ? 0 : ab.length, blob;
	if (asOgg) blob = new Blob([bytes], { type: 'audio/ogg' });
	else {
		if (folder === 'steps' && ab.duration > 2) { frames = 2 * q.rate; alert('Footsteps should be short: only the first 2 seconds are kept.'); }
		blob = wavBlob(ab, q.chans, frames);
	}
	try {
		await S.fs.writeBytes(`romfs/audio/${folder}/${name}.${ext}`, blob);
		const other = `romfs/audio/${folder}/${name}.${asOgg ? 'wav' : 'ogg'}`;   // the old file of the same name goes
		if (S.sounds[folder].has(name) && S.sounds[folder].get(name) !== ext) await S.fs.remove(other);
	} catch (e) { alert('Could not copy the sound: ' + e.message); return null; }
	S.sounds[folder].set(name, ext);
	S.soundSig = JSON.stringify(await soundFiles());
	status(`Added romfs\\audio\\${folder}\\${name}.${ext} (${secs(asOgg ? ab.duration : frames / q.rate)}, ${(blob.size / 1048576).toFixed(2)} MB). Rebuild (build_cia.bat) to hear it on the 3DS.`);
	return name;
}

// 16-bit PCM WAV (audio.c wav_open), mixing down to mono or copying mono to both sides. A cut-off end fades for 10 ms.
function wavBlob(ab, chans, frames) {
	const src = [];
	if (chans === 1 && ab.numberOfChannels > 1) {
		const a = ab.getChannelData(0), b = ab.getChannelData(1), m = new Float32Array(ab.length);
		for (let i = 0; i < m.length; i++) m[i] = (a[i] + b[i]) / 2;
		src.push(m);
	} else {
		for (let c = 0; c < chans; c++) src.push(ab.getChannelData(Math.min(c, ab.numberOfChannels - 1)));
	}
	const rate = ab.sampleRate, bytes = frames * chans * 2, buf = new ArrayBuffer(44 + bytes), v = new DataView(buf);
	const str = (o, s) => { for (let i = 0; i < 4; i++) v.setUint8(o + i, s.charCodeAt(i)); };
	str(0, 'RIFF'); v.setUint32(4, 36 + bytes, true); str(8, 'WAVE');
	str(12, 'fmt '); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, chans, true);
	v.setUint32(24, rate, true); v.setUint32(28, rate * chans * 2, true); v.setUint16(32, chans * 2, true); v.setUint16(34, 16, true);
	str(36, 'data'); v.setUint32(40, bytes, true);
	const fade = frames < ab.length ? Math.min(frames, Math.round(rate / 100)) : 0;
	for (let i = 0; i < frames; i++) {
		const g = i >= frames - fade ? (frames - 1 - i) / fade : 1;
		for (let c = 0; c < chans; c++) {
			const s = Math.max(-1, Math.min(1, src[c][i] * g));
			v.setInt16(44 + (i * chans + c) * 2, s < 0 ? s * 32768 : s * 32767, true);
		}
	}
	return new Blob([buf], { type: 'audio/wav' });
}

function playButton(folder, name) {
	const id = `${folder}/${name}`;
	const b = el('button', { class: 'play', text: S.preview && S.preview.id === id ? 'Stop' : 'Play', title: 'Listen to it here on the PC',
		onclick: () => previewSound(folder, name, b) });
	return b;
}
async function previewSound(folder, name, btn) {
	const id = `${folder}/${name}`, was = S.preview && S.preview.id;
	if (S.preview) { S.preview.audio.pause(); S.preview = null; document.querySelectorAll('button.play').forEach(b => { b.textContent = 'Play'; }); }
	if (was === id) return;
	try {
		const a = new Audio(await S.fs.imageURL(`romfs/audio/${folder}/${name}.${(S.sounds[folder] && S.sounds[folder].get(name)) || 'wav'}`));
		a.loop = folder !== 'steps';
		S.preview = { id, audio: a };
		a.onended = () => { if (S.preview && S.preview.audio === a) S.preview = null; btn.textContent = 'Play'; };
		btn.textContent = 'Stop';
		await a.play();
	} catch (e) { S.preview = null; btn.textContent = 'Play'; status(`Couldn't play ${name}: ${e.message}`); }
}

// ---------------------------------------------------------------------------------------------------------------------
// Editing helpers
// ---------------------------------------------------------------------------------------------------------------------
const snapshot = d => JSON.stringify({ set: d.set, setDirty: d.setDirty, tiles: d.tiles, grid: d.grid, deleted: d.deletedLines,
                                       ignores: d.ignores, things: d.things, places: d.places });
function pushUndo() {
	const d = S.cur;
	d.undo.push(snapshot(d));
	if (d.undo.length > 300) d.undo.shift();
	d.redo = [];
}
function restore(d, snap) {
	const o = JSON.parse(snap);
	Object.assign(d, { set: o.set, setDirty: o.setDirty, tiles: o.tiles, grid: o.grid, deletedLines: o.deleted, ignores: o.ignores,
	                   things: o.things, places: o.places });
	d.h = d.grid.length;
	d.w = d.h ? d.grid[0].length : 0;
}
function undo() {
	if (S.view === 'models') { MM.undo(); return; }
	const d = S.cur; if (!d || !d.undo.length) return; d.redo.push(snapshot(d)); restore(d, d.undo.pop()); if (S.sel && !tileOf(d, S.sel)) S.sel = null; S.placeSel = -1; refreshAll();
}
function redo() {
	if (S.view === 'models') { MM.redo(); return; }
	const d = S.cur; if (!d || !d.redo.length) return; d.undo.push(snapshot(d)); restore(d, d.redo.pop()); S.placeSel = -1; refreshAll();
}

const isDirty = d => d.isNew || !!d.renamedFrom || serializeDream(d) !== d.savedText;
const anyDirty = () => S.firstDirty || [...S.dreams.values()].some(isDirty) || [...S.models.values()].some(modelDirty);

function editTile(fn) {           // one undoable change to the selected tile kind
	const t = tileOf(S.cur, S.sel);
	if (!t) return;
	pushUndo();
	fn(t);
	t.dirty = true;
	refreshAll();
}
function editSetting(key, value) {
	pushUndo();
	S.cur.set[key] = value;
	S.cur.setDirty[key] = true;
	refreshAll();
}

function usedChars(d) { const s = new Set(); for (const r of d.grid) for (const c of r) s.add(c); return s; }
function cellCount(d, ch) { let n = 0; for (const r of d.grid) for (const c of r) if (c === ch) n++; return n; }

// ---------------------------------------------------------------------------------------------------------------------
// Drawing pictures
// ---------------------------------------------------------------------------------------------------------------------
function drawPic(g, name, x, y, w, h, fit) {
	const p = S.pics.get(name);
	if (!p) { g.fillStyle = '#6a3040'; g.fillRect(x, y, w, h); return false; }
	// A sprite sheet shows its first frame.
	if (!fit) { g.drawImage(p.img, 0, 0, p.w, p.h, x, y, w, h); return true; }   // floors: the whole picture on one tile, like the game
	const s = Math.min(w / p.w, h / p.h);
	g.drawImage(p.img, 0, 0, p.w, p.h, x + (w - p.w * s) / 2, y + (h - p.h * s) / 2, p.w * s, p.h * s);
	return true;
}

// A strip of a wall picture along one edge of a cell, as if looking down at the side of a block: dir 0 north, 1 east,
// 2 south, 3 west; the picture's bottom row sits on the cell's edge and its top points into the cell. Uses the bottom
// tile-square of the picture (the part the game puts at the foot of the wall). Darkened like the game's side shading.
function drawSideBand(g, name, X, Y, cs, dir, bw) {
	const p = S.pics.get(name);
	g.save();
	g.translate(X + cs / 2, Y + cs / 2);
	g.rotate([Math.PI, -Math.PI / 2, 0, Math.PI / 2][dir]);
	if (p) {
		const sq = Math.min(p.w, p.h);
		g.drawImage(p.img, 0, p.h - sq, p.w, sq, -cs / 2, cs / 2 - bw, cs, bw);
	} else { g.fillStyle = '#6a3040'; g.fillRect(-cs / 2, cs / 2 - bw, cs, bw); }
	g.fillStyle = dir % 2 ? 'rgba(0,0,0,0.28)' : 'rgba(0,0,0,0.16)';
	g.fillRect(-cs / 2, cs / 2 - bw, cs, bw);
	g.fillStyle = 'rgba(0,0,0,0.35)';                     // a thin edge where the top meets the wall
	g.fillRect(-cs / 2, cs / 2 - bw, cs, Math.max(1, cs / 32));
	g.restore();
}

function swatch(t, size = 32) {
	const c = el('canvas', { width: size, height: size });
	const g = c.getContext('2d');
	g.imageSmoothingEnabled = false;
	if (!t) {                       // Empty
		g.fillStyle = '#0c0912'; g.fillRect(0, 0, size, size);
		g.strokeStyle = '#3a3150'; g.beginPath(); g.moveTo(4, 4); g.lineTo(size - 4, size - 4); g.stroke();
		return c;
	}
	drawPic(g, t.top || t.side, 0, 0, size, size, false);
	// A raised kind with its own wall picture: show that wall along the bottom, like a block seen from above and in front.
	if (t.side && t.side !== t.top && t.height > 0) drawSideBand(g, t.side, 0, 0, size, 2, size * 0.4);
	if (t.object) drawPic(g, t.object, 2, 2, size - 4, size - 4, true);
	return c;
}

function describe(t) {
	const bits = [];
	const h = t.height;
	bits.push(h === 0 ? 'ground' : h > 0 ? `${fmt(h)} up` : `${fmt(-h)} down`);
	if (t.side && t.side !== t.top) bits.push(`${t.top} / ${t.side}`); else bits.push(t.top || '?');
	if (t.ceiling) bits.push('roof');
	if (t.walk_through) bits.push('walk-through');
	if (t.object) bits.push(t.object + (t.ghost ? ' (ghost)' : ''));
	return bits.join(', ');
}

// ---------------------------------------------------------------------------------------------------------------------
// The map
// ---------------------------------------------------------------------------------------------------------------------
let roofPattern = null;
function getRoofPattern(g) {
	if (roofPattern) return roofPattern;
	const c = el('canvas', { width: 8, height: 8 }), p = c.getContext('2d');
	p.strokeStyle = 'rgba(255, 196, 130, 0.45)';
	p.lineWidth = 1.5;
	p.beginPath(); p.moveTo(0, 8); p.lineTo(8, 0); p.stroke();
	return (roofPattern = g.createPattern(c, 'repeat'));
}

function drawMap() {
	const d = S.cur, cv = $('map');
	if (!d) { cv.width = cv.height = 0; return; }
	const cs = S.zoom;
	cv.width = Math.max(1, d.w * cs);
	cv.height = Math.max(1, d.h * cs);
	const g = cv.getContext('2d');
	g.imageSmoothingEnabled = false;
	const tiles = new Map(d.tiles.map(t => [t.ch, t]));
	const at = (x, z) => (x < 0 || z < 0 || x >= d.w || z >= d.h) ? null : tiles.get(d.grid[z][x]) || null;
	const spawnTile = d.tiles.filter(t => t.spawn).pop(), startTile = d.tiles.filter(t => t.start).pop();

	for (let z = 0; z < d.h; z++)
		for (let x = 0; x < d.w; x++) {
			const ch = d.grid[z][x], X = x * cs, Y = z * cs;
			if (ch === ' ') { g.fillStyle = (x + z) % 2 ? '#0c0912' : '#0f0b17'; g.fillRect(X, Y, cs, cs); continue; }
			const t = tiles.get(ch);
			if (!t) {
				g.fillStyle = '#7a1f30'; g.fillRect(X, Y, cs, cs);
				g.fillStyle = '#fff'; g.font = `bold ${Math.round(cs * 0.6)}px Consolas`; g.textAlign = 'center'; g.textBaseline = 'middle';
				g.fillText(ch, X + cs / 2, Y + cs / 2);
				continue;
			}
			drawPic(g, t.top || t.side, X, Y, cs, cs, false);
			const shade = Math.min(Math.max(0.22 - 0.07 * t.height, 0), 0.5);   // higher = brighter
			if (shade > 0) { g.fillStyle = `rgba(0,0,0,${shade})`; g.fillRect(X, Y, cs, cs); }
			if (S.layers.sides) {
				// The game builds a wall face wherever a neighbour is lower or there's nothing (render.c build()).
				const side = t.side || t.top;
				[[0, -1], [1, 0], [0, 1], [-1, 0]].forEach(([dx, dz], dir) => {
					const n = at(x + dx, z + dz);
					const dh = n ? t.height - n.height : 3;
					if (dh > 0.001) drawSideBand(g, side, X, Y, cs, dir, cs * Math.min(0.4, 0.12 + 0.1 * dh));
				});
			}
			if (t.ceiling && S.layers.roofs) { g.fillStyle = getRoofPattern(g); g.fillRect(X, Y, cs, cs); }
		}

	// Lamp light (dreams with darkness): each cell darkened as the game lights its floor, lamps all lit.
	if (S.layers.light && d.set.darkness) {
		const lit = lightGrid(d), D = d.set.darkness, lamp = d.set.lamp_colour || 'FFFFFF';
		const lc = [0, 2, 4].map(i => parseInt(lamp.slice(i, i + 2), 16) / 255);
		g.globalCompositeOperation = 'multiply';
		for (let z = 0; z < d.h; z++)
			for (let x = 0; x < d.w; x++) {
				if (!at(x, z)) continue;
				const b = lightCurve(lit[z][x]);
				const [r, gg, bb] = lc.map(c => Math.round(255 * Math.min(1, (1 - D) + D * b * c)));
				g.fillStyle = `rgb(${r},${gg},${bb})`;
				g.fillRect(x * cs, z * cs, cs, cs);
			}
		g.globalCompositeOperation = 'source-over';
	}

	// Walls and steps between neighbours.
	for (let z = 0; z < d.h; z++)
		for (let x = 0; x < d.w; x++) {
			const a = at(x, z);
			if (!a) continue;
			for (const [dx, dz] of [[1, 0], [0, 1]]) {
				const b = at(x + dx, z + dz);
				if (!b) continue;
				const dh = Math.abs(a.height - b.height);
				if (dh < 0.001) continue;
				const X = (x + dx) * cs, Y = (z + dz) * cs;
				g.strokeStyle = dh > 0.4 ? 'rgba(0,0,0,0.9)' : 'rgba(255,255,255,0.45)';
				g.lineWidth = dh > 0.4 ? Math.max(2, cs / 8) : 1;
				g.beginPath();
				if (dx) { g.moveTo(X, z * cs); g.lineTo(X, z * cs + cs); } else { g.moveTo(x * cs, Y); g.lineTo(x * cs + cs, Y); }
				g.stroke();
			}
		}

	if (S.layers.grid && cs >= 10) {
		g.strokeStyle = 'rgba(255,255,255,0.07)';
		g.lineWidth = 1;
		g.beginPath();
		for (let x = 1; x < d.w; x++) { g.moveTo(x * cs + 0.5, 0); g.lineTo(x * cs + 0.5, d.h * cs); }
		for (let z = 1; z < d.h; z++) { g.moveTo(0, z * cs + 0.5); g.lineTo(d.w * cs, z * cs + 0.5); }
		g.stroke();
	}

	// Objects, links, arrival points, letters, heights.
	const yaw = DIRS.indexOf(d.set.facing) * Math.PI / 2;
	g.textAlign = 'center';
	g.textBaseline = 'middle';
	for (let z = 0; z < d.h; z++)
		for (let x = 0; x < d.w; x++) {
			const t = tiles.get(d.grid[z][x]);
			if (!t) continue;
			const X = x * cs, Y = z * cs;
			if (t.object && S.layers.objects) {
				g.globalAlpha = t.ghost ? 0.55 : 1;
				drawPic(g, t.object, X + cs * 0.06, Y + cs * 0.06, cs * 0.88, cs * 0.88, true);
				g.globalAlpha = 1;
			}
			if (t.links.length) {
				const r = Math.max(2.5, cs * 0.16);
				g.fillStyle = '#ff6a8a'; g.strokeStyle = '#fff'; g.lineWidth = 1;
				g.beginPath(); g.arc(X + cs - r - 1, Y + r + 1, r, 0, Math.PI * 2); g.fill(); g.stroke();
			}
			if (t.glow && S.layers.light) {   // a little yellow light, bottom right
				const r = Math.max(2, cs * 0.12);
				g.fillStyle = '#ffd86a'; g.strokeStyle = '#000'; g.lineWidth = 1;
				g.beginPath(); g.arc(X + cs - r - 1.5, Y + cs - r - 1.5, r, 0, Math.PI * 2); g.fill(); g.stroke();
			}
			if (t.caption) {   // a little speech bubble, top left
				const r = Math.max(2.5, cs * 0.13), bx = X + r * 1.3 + 1.5, by = Y + r + 1.5;
				g.fillStyle = '#f4ecff'; g.strokeStyle = '#000'; g.lineWidth = 1;
				g.beginPath(); g.ellipse(bx, by, r * 1.3, r, 0, 0, Math.PI * 2); g.fill(); g.stroke();
			}
			if (t.chat) {   // a little chat box, bottom left (dark, with a gold edge like the game's)
				const r = Math.max(2.5, cs * 0.13), bw = r * 2.8, bh = r * 1.8, bx = X + 1.5, by = Y + cs - bh - 1.5;
				g.fillStyle = '#1a1430'; g.strokeStyle = '#ffe9a0'; g.lineWidth = 1;
				g.fillRect(bx, by, bw, bh); g.strokeRect(bx, by, bw, bh);
			}
			// Arrow pointing the `facing` way: white = you arrive here through a link, gold = a night starts here,
			// gold with a white edge = both.
			const isSpawn = spawnTile && t === spawnTile, isStart = startTile && t === startTile;
			if (isSpawn || isStart) {
				const cx = X + cs / 2, cy = Y + cs / 2, r = cs * 0.32, s = Math.sin(yaw), c = Math.cos(yaw);
				g.fillStyle = isStart ? '#ffd24a' : '#fff'; g.strokeStyle = isStart && isSpawn ? '#fff' : '#000'; g.lineWidth = 1.5;
				g.beginPath();
				g.moveTo(cx + s * r, cy - c * r);
				g.lineTo(cx - s * r * 0.7 + c * r * 0.7, cy + c * r * 0.7 + s * r * 0.7);
				g.lineTo(cx - s * r * 0.7 - c * r * 0.7, cy + c * r * 0.7 - s * r * 0.7);
				g.closePath(); g.stroke(); g.fill();
			}
			if (S.layers.letters) {
				g.font = `bold ${Math.round(cs * 0.55)}px Consolas`;
				g.lineWidth = 3; g.strokeStyle = '#000'; g.strokeText(t.ch, X + cs / 2, Y + cs / 2);
				g.fillStyle = '#fff'; g.fillText(t.ch, X + cs / 2, Y + cs / 2);
			}
			if (S.layers.heights && cs >= 14) {
				g.font = `${Math.round(cs * 0.36)}px Segoe UI`;
				g.textAlign = 'left'; g.textBaseline = 'bottom';
				g.lineWidth = 3; g.strokeStyle = '#000'; g.strokeText(fmt(t.height), X + 2, Y + cs - 1);
				g.fillStyle = '#ffd85a'; g.fillText(fmt(t.height), X + 2, Y + cs - 1);
				g.textAlign = 'center'; g.textBaseline = 'middle';
			}
		}

	if (S.layers.things) drawThingsOnMap(g, cs);

	// The selected kind's cells, the rectangle being dragged, the cursor.
	if (S.flash && S.flash.until > performance.now()) {
		g.strokeStyle = '#ffd85a'; g.lineWidth = 2;
		for (let z = 0; z < d.h; z++) for (let x = 0; x < d.w; x++) if (d.grid[z][x] === S.flash.ch) g.strokeRect(x * cs + 1, z * cs + 1, cs - 2, cs - 2);
	}
	if (S.drag && S.drag.tool === 'rect' && S.mode === 'tiles') {
		const [x0, x1] = [S.drag.x0, S.drag.x1].sort((a, b) => a - b), [z0, z1] = [S.drag.z0, S.drag.z1].sort((a, b) => a - b);
		g.strokeStyle = '#ff6a8a'; g.lineWidth = 2;
		g.strokeRect(x0 * cs + 1, z0 * cs + 1, (x1 - x0 + 1) * cs - 2, (z1 - z0 + 1) * cs - 2);
	}
	$('zoomLabel').textContent = `${cs}px`;
	$('sizeLabel').textContent = `${d.w} x ${d.h} tiles (max ${LIM.W} x ${LIM.H})`;
	drawTop();
}
// What moves over the map goes on a see-through canvas on top of it (#mapTop), so moving it never redraws the map
// (the user found the 3DS view lagging on the 52 x 55 pier, 2026-12-08: the whole map, 8 ms there, was redrawn
// several times a second to move the arrow, and on every new cell under the mouse): the cell under the mouse, and the
// 3DS view's player and its things where they are now.
function drawTop() {
	const cv = $('mapTop'), m = $('map'), d = S.cur;
	if (cv.width !== m.width || cv.height !== m.height) { cv.width = m.width; cv.height = m.height; }
	const g = cv.getContext('2d');
	g.clearRect(0, 0, cv.width, cv.height);
	if (!d) return;
	const cs = S.zoom;
	if (S.hover && S.mode === 'tiles') { g.strokeStyle = 'rgba(255,255,255,0.8)'; g.lineWidth = 1; g.strokeRect(S.hover.x * cs + 0.5, S.hover.z * cs + 0.5, cs - 1, cs - 1); }
	if (typeof DV !== 'undefined') DV.mapDrawn(g, cs);   // the 3DS view's player, on the map
}

function cellAt(e) {
	const r = $('map').getBoundingClientRect();
	const x = Math.floor((e.clientX - r.left) / S.zoom), z = Math.floor((e.clientY - r.top) / S.zoom);
	return (x < 0 || z < 0 || x >= S.cur.w || z >= S.cur.h) ? null : { x, z };
}

function paintLine(a, b, ch) {     // so fast drags don't leave gaps
	const g = S.cur.grid;
	let { x, z } = a;
	const dx = Math.abs(b.x - x), dz = -Math.abs(b.z - z), sx = x < b.x ? 1 : -1, sz = z < b.z ? 1 : -1;
	let err = dx + dz;
	for (;;) {
		g[z][x] = ch;
		if (x === b.x && z === b.z) break;
		const e2 = 2 * err;
		if (e2 >= dz) { err += dz; x += sx; }
		if (e2 <= dx) { err += dx; z += sz; }
	}
}

function floodFill(x, z, ch) {
	const d = S.cur, from = d.grid[z][x];
	if (from === ch) return;
	const stack = [[x, z]];
	while (stack.length) {
		const [cx, cz] = stack.pop();
		if (cx < 0 || cz < 0 || cx >= d.w || cz >= d.h || d.grid[cz][cx] !== from) continue;
		d.grid[cz][cx] = ch;
		stack.push([cx + 1, cz], [cx - 1, cz], [cx, cz + 1], [cx, cz - 1]);
	}
}

function pickAt(c) {
	const ch = S.cur.grid[c.z][c.x];
	S.brush = ch;
	if (ch !== ' ' && tileOf(S.cur, ch)) S.sel = ch;
	refreshAll();
}

// Lamp light as the game works it out (render.c light_update), with every glowing tile lit: a light level 0..15 per
// cell. Light passes to each neighbour tile one level less; a neighbour more than 1 higher is lit but passes nothing on.
function lightGrid(d) {
	const tiles = new Map(d.tiles.map(t => [t.ch, t]));
	const at = (x, z) => (x < 0 || z < 0 || x >= d.w || z >= d.h) ? null : tiles.get(d.grid[z][x]) || null;
	const lit = d.grid.map(r => r.map(() => 0)), spread = d.grid.map(r => r.map(() => 0));
	for (let z = 0; z < d.h; z++) for (let x = 0; x < d.w; x++) { const t = at(x, z); if (t && t.glow > 0) lit[z][x] = spread[z][x] = t.glow; }
	for (let L = MAX_GLOW; L > 1; L--)
		for (let z = 0; z < d.h; z++)
			for (let x = 0; x < d.w; x++) {
				if (spread[z][x] !== L) continue;
				const a = at(x, z);
				for (const [dx, dz] of [[0, -1], [0, 1], [-1, 0], [1, 0]]) {
					const b = at(x + dx, z + dz);
					if (!b) continue;
					const nx = x + dx, nz = z + dz;
					if (lit[nz][nx] < L - 1) lit[nz][nx] = L - 1;
					if (b.height <= a.height + 1 && spread[nz][nx] < L - 1) spread[nz][nx] = L - 1;
				}
			}
	return lit;
}
// Minecraft's light curve (render.c light_setup): 15 = 1, 14 = 0.78, 10 = 0.33, 0 = 0.
const lightCurve = L => { const f = 1 - L / MAX_GLOW; return (1 - f) / (f * 3 + 1); };

function hoverText(c) {
	const d = S.cur, ch = d.grid[c.z][c.x];
	if (ch === ' ') return `x ${c.x}, row ${c.z}: empty (nothing there)`;
	const t = tileOf(d, ch);
	if (!t) return `x ${c.x}, row ${c.z}: '${ch}' has no tile line (it's a problem)`;
	let s = `x ${c.x}, row ${c.z}: '${ch}' ${describe(t)}`;
	if (t.ceiling) s += `, roof at ${fmt(t.ceiling.h)}`;
	if (t.links.length) s += `  ->  leads to ${t.links.map(l => SPECIAL_LINKS[l] || l).join(' or ')}`;
	if (t.spawn) s += '  (you arrive on these)';
	if (t.start) s += '  (a night starts on these)';
	if (t.caption) s += `  "${t.caption}"`;
	if (t.chat) s += `  (talk: ${t.chat_name ? t.chat_name.replace(/_/g, ' ') + ': ' : ''}"${t.chat.length > 40 ? t.chat.slice(0, 40) + '...' : t.chat}")`;
	if (d.set.darkness) s += `  (light ${lightGrid(d)[c.z][c.x]})`;
	return s;
}

function initMapMouse() {
	const cv = $('map');
	cv.addEventListener('contextmenu', e => e.preventDefault());
	cv.addEventListener('mousedown', e => {
		if (!S.cur || e.button === 1) return;   // the middle button moves the view (below)
		const c = cellAt(e);
		if (!c) return;
		e.preventDefault();
		if (e.altKey && e.button === 0 && typeof DV !== 'undefined' && DV.on()) { DV.standAt(c.x, c.z); return; }   // stand there
		if (S.mode === 'things') { thingMouseDown(e); return; }
		if (e.button === 2 || S.tool === 'pick') { pickAt(c); return; }
		if (e.button !== 0) return;
		pushUndo();
		if (S.tool === 'fill') {
			floodFill(c.x, c.z, S.brush);
			if (S.cur.undo[S.cur.undo.length - 1] === snapshot(S.cur)) S.cur.undo.pop();
			refreshAll();
			return;
		}
		S.drag = { tool: S.tool, x0: c.x, z0: c.z, x1: c.x, z1: c.z, last: c };
		if (S.tool === 'brush') { S.cur.grid[c.z][c.x] = S.brush; refreshMapOnly(); }
	});
	window.addEventListener('mousemove', e => {
		if (!S.cur || S.view !== 'map') return;
		if (S.tdrag) { thingMouseMove(e); return; }
		const c = cellAt(e);
		if (S.drag && c) {
			if (S.drag.tool === 'brush') { paintLine(S.drag.last, c, S.brush); S.drag.last = c; }
			S.drag.x1 = c.x; S.drag.z1 = c.z;
		}
		const same = c && S.hover && c.x === S.hover.x && c.z === S.hover.z;
		if (!same || S.drag) {
			S.hover = c;
			if (c) status(hoverText(c));
			if (S.drag) drawMap(); else drawTop();
		}
	});
	window.addEventListener('mouseup', () => {
		if (S.tdrag) { const moved = S.tdrag.moved; S.tdrag = null; if (moved) refreshAll(); return; }
		if (!S.drag) return;
		const dr = S.drag;
		S.drag = null;
		if (dr.tool === 'rect') {
			const [x0, x1] = [dr.x0, dr.x1].sort((a, b) => a - b), [z0, z1] = [dr.z0, dr.z1].sort((a, b) => a - b);
			for (let z = z0; z <= z1; z++) for (let x = x0; x <= x1; x++) S.cur.grid[z][x] = S.brush;
		}
		if (S.cur.undo.length && S.cur.undo[S.cur.undo.length - 1] === snapshot(S.cur)) S.cur.undo.pop();   // nothing changed
		refreshAll();
	});
	cv.addEventListener('mouseleave', () => { S.hover = null; drawTop(); });

	// Drag with the middle mouse button to move around a map bigger than the window (the user's request, 2026-12-06).
	const wrap = $('mapWrap');
	let pan = null;
	wrap.addEventListener('mousedown', e => {
		if (e.button !== 1) return;
		e.preventDefault();                                   // no browser auto-scroll circle
		pan = { x: e.clientX, y: e.clientY, left: wrap.scrollLeft, top: wrap.scrollTop };
		wrap.style.cursor = cv.style.cursor = 'grabbing';
	});
	window.addEventListener('mousemove', e => {
		if (!pan) return;
		wrap.scrollLeft = pan.left - (e.clientX - pan.x);
		wrap.scrollTop = pan.top - (e.clientY - pan.y);
	});
	window.addEventListener('mouseup', e => {
		if (!pan || e.button !== 1) return;
		pan = null;
		wrap.style.cursor = cv.style.cursor = '';
	});
	wrap.addEventListener('auxclick', e => { if (e.button === 1) e.preventDefault(); });   // no paste / open on Linux-style middle click
	$('mapWrap').addEventListener('wheel', e => {
		if (!e.ctrlKey) return;
		e.preventDefault();
		setZoom(S.zoom + (e.deltaY < 0 ? 2 : -2));
	}, { passive: false });
}

function setZoom(z) { S.zoom = Math.min(48, Math.max(6, z)); drawMap(); }

function resizeMap(op) {
	const d = S.cur, side = op.slice(0, -1), grow = op.endsWith('+');
	const vertical = side === 'top' || side === 'bottom';
	if (grow && (vertical ? d.h >= LIM.H : d.w >= LIM.W)) { status(`Dreams can be at most ${LIM.W} x ${LIM.H} tiles.`); return; }
	if (!grow && (vertical ? d.h <= 1 : d.w <= 1)) return;
	pushUndo();
	if (vertical) {
		if (grow) { const row = Array(d.w).fill(' '); side === 'top' ? d.grid.unshift(row) : d.grid.push(row); }
		else side === 'top' ? d.grid.shift() : d.grid.pop();
		d.h = d.grid.length;
	} else {
		for (const r of d.grid) {
			if (grow) side === 'left' ? r.unshift(' ') : r.push(' ');
			else side === 'left' ? r.shift() : r.pop();
		}
		d.w += grow ? 1 : -1;
	}
	refreshAll();
}

// ---------------------------------------------------------------------------------------------------------------------
// Left: the palette and the tile kind editor
// ---------------------------------------------------------------------------------------------------------------------
function drawPalette() {
	const d = S.cur, box = $('palette');
	box.textContent = '';
	if (!d) return;
	const probs = new Set((d.problems || []).filter(p => p.ch && !p.dismissed).map(p => p.ch));
	const item = (t, ch) => {
		const n = cellCount(d, ch);
		const div = el('div', { class: 'tile' + (S.brush === ch ? ' sel' : ''), title: t ? describe(t) : 'Nothing: a gap',
			onclick: () => { S.brush = ch; S.sel = t ? ch : null; if (S.tool === 'pick') setTool('brush'); refreshAll(); } },
			swatch(t),
			el('span', { class: 'ch', text: t ? ch : ' ' }),
			el('span', { class: 'desc' }, el('b', { text: t ? describe(t) : 'Empty' }),
				t && t.links.length ? el('span', { text: '  -> ' + t.links.join(', ') }) : null,
				t && t.spawn ? el('span', { text: '  (arrive here)' }) : null,
				t && t.start ? el('span', { text: '  (night starts here)' }) : null),
			probs.has(ch) ? el('span', { class: 'bad', text: '!', title: 'This tile kind has a problem (see Problems)' }) : null,
			el('span', { class: 'count', text: n ? String(n) : '' }));
		box.append(div);
	};
	item(null, ' ');
	for (const t of d.tiles) item(t, t.ch);
	$('newTileBtn').disabled = d.tiles.length >= LIM.TILES;
}

// A clip picker: none, the clips in romfs/video, a missing name marked as such.
function videoPick(cur, set, id) {
	const names = S.videos ? [...S.videos.keys()].sort() : [];
	return el('select', { id, onchange: e => set(e.target.value || null) },
		el('option', { value: '', text: 'none', selected: !cur }),
		...names.map(n => el('option', { value: n, text: n, selected: n === cur })),
		cur && !names.includes(cur) ? el('option', { value: cur, text: `${cur} (missing)`, selected: true }) : null);
}

function picButton(name, choices, onPick, noneLabel) {
	const b = el('button', { class: 'pic', title: 'Click to choose a picture' });
	if (name) {
		const c = el('canvas', { width: 24, height: 24 });
		const g = c.getContext('2d');
		g.imageSmoothingEnabled = false;
		drawPic(g, name, 0, 0, 24, 24, true);
		b.append(c, name);
		if (!S.pics.has(name)) b.style.color = 'var(--bad)';
	} else b.append(noneLabel || 'none');
	b.onclick = e => { e.stopPropagation(); openPicker(b, name, choices, onPick, noneLabel); };
	return b;
}

function openPicker(anchor, current, choices, onPick, noneLabel) {
	const box = $('picker');
	box.textContent = '';
	const groups = choices === 'objects' ? ['objects', 'textures'] : ['textures', 'objects'];
	const opt = (name, label) => {
		const o = el('div', { class: 'opt' + (name === current ? ' sel' : ''), onclick: () => { box.style.display = 'none'; onPick(name); } });
		const c = el('canvas', { width: 48, height: 48 });
		const g = c.getContext('2d');
		g.imageSmoothingEnabled = false;
		if (name) drawPic(g, name, 0, 0, 48, 48, true);
		else { g.strokeStyle = '#6a5d88'; g.beginPath(); g.moveTo(8, 8); g.lineTo(40, 40); g.moveTo(40, 8); g.lineTo(8, 40); g.stroke(); }
		o.append(c, label);
		return o;
	};
	if (noneLabel) box.append(el('div', { class: 'grid' }, opt(null, noneLabel)));
	for (const gname of groups) {
		const names = [...S.pics.entries()].filter(([, p]) => p.folder === gname).map(([n]) => n);
		box.append(el('div', { class: 'hint', text: gname === 'textures' ? 'gfx\\textures (walls and floors)' : 'gfx\\objects (things that stand up)' }));
		const grid = el('div', { class: 'grid' });
		for (const n of names) {
			const p = S.pics.get(n);
			grid.append(opt(n, `${n} ${p.w}x${p.h}${p.n > 1 ? ` x${p.n}` : ''}`));
		}
		const add = el('div', { class: 'opt add', title: `Copy a PNG from your PC into gfx\\${gname}`,
			onclick: () => { box.style.display = 'none'; addPictures(gname, onPick); } }, el('div', { class: 'plus', text: '+' }), 'Add a picture...');
		grid.append(add);
		box.append(grid);
	}
	box.append(el('div', { class: 'hint', text: 'Walls and floors: any square picture covers one tile (ours are 16x16, in the style of boards); one twice as tall as it is wide (16x32, like door) makes a wall two tiles tall. Objects: 32 pixels = one tile. ' +
		'Pixels that are mostly see-through become holes, on walls too (fences, windows); the rest show solid. PNGs saved into these folders show up here by themselves; ' +
		'rebuild to see them on the 3DS.' }));
	box.style.display = 'block';
	const r = anchor.getBoundingClientRect();
	box.style.left = Math.min(r.left, innerWidth - 440) + 'px';
	box.style.top = Math.min(r.bottom + 4, innerHeight - box.offsetHeight - 10) + 'px';
}
document.addEventListener('click', e => { if (!$('picker').contains(e.target)) $('picker').style.display = 'none'; });

function numInput(value, step, onSet, attrs) {
	return el('input', Object.assign({ type: 'number', step, value: fmt(value),
		onchange: e => { const v = parseFloat(e.target.value); if (Number.isFinite(v)) onSet(v); else e.target.value = fmt(value); } }, attrs));
}

function drawTileEditor() {
	const box = $('tileEditor');
	box.textContent = '';
	const d = S.cur;
	const t = d && tileOf(d, S.sel);
	if (!t) {
		if (d) box.append(el('div', { class: 'hint', text: 'Click a tile kind above to paint with it and change it here.' }));
		return;
	}
	const row = (label, ...kids) => el('div', { class: 'row' }, el('label', { text: label }), ...kids);
	box.append(el('h2', { text: `Tile kind '${t.ch}'` }));

	const chIn = el('input', { id: 'chEdit', value: t.ch, maxlength: 1, title: 'The character used for it in the map' });
	chIn.onchange = () => {
		const c = chIn.value;
		if (c.length !== 1 || c === ' ' || c === '\t') { chIn.value = t.ch; return; }
		if (c !== t.ch && tileOf(d, c)) { alert(`'${c}' is already used by another tile kind.`); chIn.value = t.ch; return; }
		const old = t.ch;
		editTile(x => { x.ch = c; if (x.caption) x.capDirty = true; if (x.chat) x.chatDirty = true; for (const r of d.grid) for (let i = 0; i < r.length; i++) if (r[i] === old) r[i] = c; });
		S.sel = S.brush = c;
		refreshAll();
	};
	const used = cellCount(d, t.ch);
	box.append(row('Letter', chIn, el('span', { class: 'hint', text: used ? `on ${used} cell${used > 1 ? 's' : ''} of the map` : 'not on the map yet' })));

	box.append(row('Height', numInput(t.height, 0.25, v => editTile(x => { x.height = v; }), { min: -20, max: 20 }),
		el('span', { class: 'hint', text: '0 = ground. Step up 0.4 or less; higher is a wall.' })));
	box.append(row('Top', picButton(t.top, 'textures', n => editTile(x => { x.top = n; if (x.side === n) x.side = null; }))));
	box.append(row('Sides', picButton(t.side, 'textures', n => editTile(x => { x.side = n === x.top ? null : n; }), 'same as top')));
	box.append(el('div', { class: 'hint', text: 'Sides show wherever a neighbour is lower. A picture twice as tall as wide (like door, 16x32) covers two tiles of wall, from the bottom up.' }));

	// A moving top picture: frames or scroll (not both).
	const moveMode = t.scroll ? 'scroll' : t.frames.length ? 'frames' : 'still';
	box.append(row('Moving', el('select', { id: 'moveMode', onchange: e => editTile(x => {
		const m = e.target.value;
		x.framesDropped = null;
		if (m === 'still') { x.frames = []; x.scroll = null; }
		else if (m === 'frames') { x.scroll = null; if (!x.frames.length) x.frames = [x.top]; }
		else { x.frames = []; x.scroll = x.scroll || [0.1, 0]; }
	}) }, ...[['still', 'no'], ['frames', 'takes turns with other pictures'], ['scroll', 'slides along']]
		.map(([v, l]) => el('option', { value: v, text: l, selected: v === moveMode })))));
	if (moveMode === 'frames') {
		box.append(row('Frames', framesChips(t, 'frames', 'textures')));
		box.append(row('Speed', numInput(t.fps, 1, v => { if (v > 0) editTile(x => { x.fps = v; }); }, { min: 0.5 }), el('span', { class: 'hint', text: 'pictures a second' })));
		box.append(el('div', { class: 'hint', text: 'The top picture shows first, then these in turn; each must be the same size as it. The sides take part if they use the same picture. A name can be listed more than once (lamp,lamp,dim: mostly lit).' }));
	} else if (moveMode === 'still' && (sheetExtra(t.top) || sheetExtra(t.side))) {
		const n = Math.max(sheetExtra(t.top), sheetExtra(t.side)) + 1;
		box.append(row('Speed', numInput(t.fps, 1, v => { if (v > 0) editTile(x => { x.fps = v; }); }, { min: 0.5 }), el('span', { class: 'hint', text: 'frames a second' })));
		box.append(el('div', { class: 'hint', text: `A sprite sheet plays its ${n} frames by itself (its name ends in _x${n}).` }));
	} else if (moveMode === 'scroll') {
		box.append(row('Right', numInput(t.scroll[0], 0.05, v => editTile(x => { x.scroll = [v, x.scroll[1]]; })), el('span', { class: 'hint', text: 'tiles a second' })));
		box.append(row('Down', numInput(t.scroll[1], 0.05, v => editTile(x => { x.scroll = [x.scroll[0], v]; })), el('span', { class: 'hint', text: 'tiles a second' })));
		box.append(el('div', { class: 'hint', text: 'Tiles a second; negative goes the other way. On a floor, right = east and down = south. The top picture must be from gfx\\textures with sides of 8, 16, 32... pixels. The sides slide too if they use the same picture.' }));
		if (sheetExtra(t.top)) box.append(row('Speed', numInput(t.fps, 1, v => { if (v > 0) editTile(x => { x.fps = v; }); }, { min: 0.5 }),
			el('span', { class: 'hint', text: `frames a second (the sheet's ${sheetExtra(t.top) + 1} frames play while it slides)` })));
	}
	// In a random order (2026-12-09): for every picture this tile switches between (top, sides, object).
	if (moveMode === 'frames' || sheetExtra(t.top) || sheetExtra(t.side) || sheetExtra(t.object) || t.objFrames.length)
		box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'randomFrames', checked: t.random_frames,
			onchange: e => editTile(x => { x.random_frames = e.target.checked; }) }), ' in a random order (each tile picks its own; not in turn)')));

	// walk_through (2026-12-09): it looks the same, but you walk through it at the floor next to it.
	box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'walkThrough', checked: t.walk_through,
		onchange: e => editTile(x => { x.walk_through = e.target.checked; }) }), ' you can walk through it (a fake wall)')));
	if (t.walk_through) box.append(el('div', { class: 'hint', text: 'Inside it you walk at the lowest floor next to it. If it leads somewhere, walking into it takes you there.' }));

	const roofOn = el('input', { type: 'checkbox', checked: !!t.ceiling,
		onchange: e => editTile(x => { x.ceiling = e.target.checked ? { h: x.height + 2, tex: x.top } : null; }) });
	box.append(row('Roof', roofOn, t.ceiling ? el('span', {}, ' at ', numInput(t.ceiling.h, 0.25, v => editTile(x => { x.ceiling.h = v; })), ' ',
		picButton(t.ceiling.tex, 'textures', n => editTile(x => { x.ceiling.tex = n; }))) : null));

	// Lamp light.
	box.append(row('Glow', numInput(t.glow, 1, v => { if (v >= 0 && v <= MAX_GLOW) editTile(x => { x.glow = Math.round(v); }); else drawTileEditor(); },
		{ id: 'glowEdit', min: 0, max: MAX_GLOW, style: 'width:60px' }), el('span', { class: 'hint', text: 'light level, 0 to 15' })));
	box.append(el('div', { class: 'hint', text: 'A light, like a Minecraft torch (14): this tile is that bright, each tile further one level less. ' +
		'Walls are lit on their near side but stop it. Only shows when the dream has some Darkness.' }));

	// Footsteps: its own list, or by its floor picture (romfs/audio/steps.txt).
	const fromFloor = floorSteps(t.top);
	const addStep = (x, n) => { x.steps = x.steps && x.steps !== 'none' ? `${x.steps},${n}` : n; };
	const stepsIn = el('input', { id: 'stepsEdit', value: t.steps, placeholder: 'by floor', style: 'flex:1;min-width:0',
		title: 'Sounds from romfs\\audio\\steps with commas between (one is picked each step), or none',
		onchange: e => { const v = e.target.value.replace(/[ \t]+/g, ''); editTile(x => { x.steps = v; }); } });
	const stepPick = el('select', { id: 'stepsAdd', style: 'flex:1;min-width:0', title: 'Add a footstep sound', onchange: e => {
		const n = e.target.value;
		e.target.value = '';
		if (n === '+') addSounds('steps', name => editTile(x => addStep(x, name)));
		else if (n === 'none') editTile(x => { x.steps = 'none'; });
		else if (n) editTile(x => addStep(x, n));
	} }, el('option', { value: '', text: 'add a sound...' }), el('option', { value: 'none', text: 'none (silent)' }),
		...[...(S.sounds ? S.sounds.steps.keys() : [])].sort().map(n => el('option', { value: n, text: n })),
		el('option', { value: '+', text: 'from the PC...' }));
	const eff = (t.steps || fromFloor).split(',').map(s => s.trim()).filter(s => s && s !== 'none');
	box.append(row('Footsteps', stepsIn));
	box.append(row('', stepPick, eff.length ? playButton('steps', eff[Math.floor(Math.random() * eff.length)]) : null));
	box.append(el('div', { class: 'hint', text: t.steps
		? 'Its own footsteps: one of these each step (none = silent). Empty the box to go by its floor again.'
		: `By its floor picture (romfs\\audio\\steps.txt): ${fromFloor === 'none' ? 'silent' : fromFloor.split(',').map(s => s.trim()).join(', ')}.` }));

	// The tile itself moving or fading (only for looks).
	const wnum = (key, step, ok) => numInput(t[key], step, v => { if (ok(v)) editTile(x => { x[key] = v; }); else drawTileEditor(); }, { min: 0, title: key, "data-key": key });
	box.append(row('Tile bobs', wnum('wall_bob', 0.05, v => v >= 0), el('span', { class: 'hint', text: 'up and down' })));
	box.append(row('Tile hovers', wnum('wall_hover', 0.25, () => true), el('span', { class: 'hint', text: 'drawn higher' })));
	box.append(row('Tile pulses', wnum('wall_pulse', 0.05, v => v >= 0 && v <= 1), el('span', { class: 'hint', text: 'grows, shrinks' })));
	box.append(row('Tile is shy', wnum('wall_shy', 0.25, v => v >= 0), el('span', { class: 'hint', text: 'fades when near' })));
	const wf = t.wall_fade || [0, 4];
	box.append(row('Tile fades', numInput(wf[0], 0.1, v => {
		if (v >= 0 && v <= 1) editTile(x => { x.wall_fade = v ? [v, (x.wall_fade || wf)[1]] : null; }); else drawTileEditor();
	}, { id: 'wallFadeAmt', min: 0, max: 1, style: 'width:60px' }), 'every', numInput(wf[1], 0.5, v => {
		if (v >= 0.5) editTile(x => { if (x.wall_fade) x.wall_fade = [x.wall_fade[0], v]; }); else drawTileEditor();
	}, { id: 'wallFadeTime', min: 0.5, style: 'width:60px' })));
	box.append(el('div', { class: 'hint', text: 'The tile itself: its top, sides and roof. Only for looks: you still stand on it and bump into it where it really is. ' +
		'Amounts in tiles; 0 = off. Shy: fades when you come this close. Fades: how much (1 = gone at the faintest), every so many seconds. Where it moves, shrinks or fades away you see a copy of the lowest floor next to it. Its object rides its bob and hover.' }));

	box.append(row('Object', picButton(t.object, 'objects', n => editTile(x => { x.object = n; }), 'no object')));
	box.append(row('Video', videoPick(t.video || t.videoBad, v => editTile(x => { x.video = v; x.videoBad = null; }), 'tileVideo'),
		el('span', { class: 'hint', text: 'a clip playing on it' })));
	if (t.object || t.video) {
		const p = S.pics.get(t.object);
		let tall = p ? fmt(p.h / 32 * t.size) : '?';
		if (t.video) { const [vw, vh] = videoShape(t.video); tall = fmt(t.size * vh / vw); }
		box.append(row('Size', numInput(t.size, 0.05, v => { if (v > 0) editTile(x => { x.size = v; }); }, { min: 0.05 }),
			el('span', { class: 'hint', text: `${tall} tiles tall` })));
		box.append(row('', el('label', {}, el('input', { type: 'checkbox', checked: t.ghost, onchange: e => editTile(x => { x.ghost = e.target.checked; }) }),
			' ghost (you walk through it)')));
		box.append(row('Frames', framesChips(t, 'objFrames', 'objects')));
		if (t.objFrames.length || sheetExtra(t.object)) box.append(row('Speed', numInput(t.fps, 1, v => { if (v > 0) editTile(x => { x.fps = v; }); }, { min: 0.5 }), el('span', { class: 'hint', text: 'pictures a second' })));
		const num = (key, step, ok) => numInput(t[key], step, v => { if (ok(v)) editTile(x => { x[key] = v; }); else drawTileEditor(); }, { min: 0, title: key, "data-key": key });
		box.append(row('Bob', num('bob', 0.05, v => v >= 0), el('span', { class: 'hint', text: 'up and down' })));
		box.append(row('Hover', num('hover', 0.25, () => true), el('span', { class: 'hint', text: 'floats this high' })));
		box.append(row('Pulse', num('pulse', 0.05, v => v >= 0 && v <= 1), el('span', { class: 'hint', text: 'grows, shrinks' })));
		box.append(row('Shy', num('shy', 0.25, v => v >= 0), el('span', { class: 'hint', text: 'vanishes this close' })));
		box.append(el('div', { class: 'hint', text: 'Frames: the object takes turns with these pictures (a sprite sheet, named like candle_x4, plays all its frames by itself). Sizes are in tiles; 0 = off. A shy object can be walked through.' }));
	}

	// Where it leads.
	box.append(el('h2', { text: 'Leads to' }));
	const chips = el('div', { class: 'chips' });
	t.links.forEach((l, i) => {
		const missing = !SPECIAL_LINKS[l] && !S.dreams.has(l);
		chips.append(el('span', { class: 'chip' + (missing ? ' missing' : ''), title: missing ? 'There is no dream with this name' : '' },
			SPECIAL_LINKS[l] || l,
			el('button', { text: 'x', title: 'Remove', onclick: () => editTile(x => { x.links.splice(i, 1); }) })));
	});
	if (!t.links.length) chips.append(el('span', { class: 'hint', text: 'Nowhere: touching it does nothing.' }));
	box.append(chips);
	if (t.links.length < LIM.LINKS) {
		const sel = el('select', { onchange: e => { const v = e.target.value; if (v) editTile(x => { x.links.push(v); }); } },
			el('option', { value: '', text: '+ add a destination...' }),
			el('option', { value: 'any', text: 'any other dream (random)' }),
			el('option', { value: 'wake', text: 'wake up (ends the night)' }),
			...[...S.dreams.values()].map(o => el('option', { value: o.file, text: `${o.file} - ${o.set.name}${o === d ? ' (this dream: start it over)' : ''}` })));
		box.append(el('div', { class: 'row' }, sel));
	}
	box.append(el('div', { class: 'hint', text: t.links.length > 1 ? 'One of these is picked at random each time.' :
		'Touching = bumping the wall, touching its object, or standing on it (if it has no object; falling past doesn\'t count, landing does).' }));

	box.append(el('h2', { text: 'More' }));
	box.append(row('', el('label', {}, el('input', { type: 'checkbox', checked: t.spawn,
		onchange: e => editTile(x => { for (const o of d.tiles) if (o !== x && o.spawn) { o.spawn = false; o.dirty = true; } x.spawn = e.target.checked; }) }),
		' you arrive here through a link (on one of these, at random)')));
	box.append(row('', el('label', {}, el('input', { type: 'checkbox', checked: t.start,
		onchange: e => editTile(x => { for (const o of d.tiles) if (o !== x && o.start) { o.start = false; o.dirty = true; } x.start = e.target.checked; }) }),
		' a night starts here, when it starts in this dream')));
	box.append(el('div', { class: 'hint', text: 'Map arrows: white = you arrive here, gold = a night starts here. Without a "night starts here" ' +
		'kind, a night starts where you arrive; with only that, you arrive there too.' }));
	const cap = el('input', { id: 'capEdit', value: t.caption || '', maxlength: LIM.CAPTION, placeholder: 'words floating above it (none)', style: 'flex:1' });
	cap.onchange = () => editTile(x => { x.caption = cap.value.replace(/#/g, '').trim() || null; x.capDirty = true; });
	box.append(row('Caption', cap));
	if (t.caption) box.append(row('Seen within', numInput(t.caption_range, 1, v => { if (v >= 0) editTile(x => { x.caption_range = v; }); else drawTileEditor(); },
		{ id: 'capRange', min: 0 }), el('span', { class: 'hint', text: 'tiles (0 = as far as the fog)' })));
	box.append(el('div', { class: 'hint', text: 'Floats over every cell of this kind (a tile above the floor, or just above its object), fades with the fog, and hides behind tall walls. ' +
		'"Seen within" hides it farther away than that (it fades in over the last tile).' }));
	// Chat box: one page per line here, written to the file as one "chat" line with | between the pages.
	const chat = el('textarea', { id: 'chatEdit', rows: 3, placeholder: 'words in a box when you talk to it (none); one page per line',
		value: t.chat ? t.chat.split('|').map(p => p.trim()).join('\n') : '', style: 'flex:1' });
	chat.onchange = () => editTile(x => {
		const pages = chat.value.split('\n').map(p => p.replace(/[#|]/g, '').trim()).filter(Boolean);
		x.chat = pages.length ? pages.join(' | ').slice(0, LIM.CHAT) : null;
		x.chatDirty = true;
	});
	box.append(row('Chat box', chat));
	if (t.chat) {
		const name = el('input', { id: 'chatName', value: t.chat_name.replace(/_/g, ' '), maxlength: LIM.CHAT_NAME, placeholder: 'no name', style: 'flex:1' });
		name.onchange = () => editTile(x => { x.chat_name = name.value.trim().replace(/\s+/g, '_').replace(/#/g, ''); });
		box.append(row('Name on it', name));
		box.append(row('Talk within', numInput(t.chat_range || 1.5, 0.5, v => { if (v > 0) editTile(x => { x.chat_range = v === 1.5 ? 0 : v; }); else drawTileEditor(); },
			{ id: 'chatRange', min: 0.5 }), el('span', { class: 'hint', text: 'tiles' })));
		box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'chatAuto', checked: t.chat_auto,
			onchange: e => editTile(x => { x.chat_auto = e.target.checked; }) }), ' opens by itself the first time you come that close')));
	}
	box.append(el('div', { class: 'hint', text: 'In the game: walk up to it facing it and press A. The words type out in a box at the bottom of the top screen; ' +
		'A turns the page, B closes it. A page too long for the box carries on by itself. Use it for longer words than a caption.' }));
	const note = el('input', { value: t.comment.replace(/^#\s?/, ''), placeholder: 'a note for yourself', style: 'flex:1' });
	note.onchange = () => editTile(x => { x.comment = note.value.trim() ? '# ' + note.value.trim() : ''; });
	box.append(row('Note', note));
	if (t.extra.length) box.append(el('div', { class: 'hint', text: `Kept as written (the game doesn't know them): ${t.extra.join(' ')}` }));
	box.append(el('div', { class: 'row' },
		el('button', { text: 'Show on map', onclick: () => { S.flash = { ch: t.ch, until: performance.now() + 1500 }; drawMap(); setTimeout(drawMap, 1600); } }),
		el('button', { text: 'Copy as new kind', onclick: () => newTile(t) }),
		el('button', { text: 'Delete kind', onclick: () => deleteTile(t) })));
}

// Picture chips for frames / object_frames, with "+ add" (a picture picker) at the end.
function framesChips(t, key, folder) {
	const chips = el('div', { class: 'chips', style: 'flex:1' });
	t[key].forEach((n, i) => chips.append(el('span', { class: 'chip' + (S.pics.has(n) ? '' : ' missing') }, n,
		el('button', { text: 'x', title: 'Remove', onclick: () => editTile(x => { x[key].splice(i, 1); x.framesDropped = null; }) }))));
	if (t[key].length < LIM.FRAMES) chips.append(picButton(null, folder, n => { if (n) editTile(x => { x[key].push(n); x.framesDropped = null; }); }, '+ add'));
	return chips;
}

function freeChar(d) { return [...TILE_CHARS].find(c => !tileOf(d, c) && !usedChars(d).has(c)); }

function newTile(from) {
	const d = S.cur;
	if (!d || d.tiles.length >= LIM.TILES) return;
	const ch = freeChar(d);
	if (!ch) return;
	pushUndo();
	const base = from || tileOf(d, S.brush) || d.tiles[0];
	const t = freshTile(ch);
	if (base) Object.assign(t, JSON.parse(JSON.stringify(base)), { ch, line: -1, spawn: false, start: false, comment: '', extra: [],
		capLine: -1, capComment: '', capDirty: false, chatLine: -1, chatComment: '', chatDirty: false });
	else t.top = [...S.pics.keys()][0] || null;
	t.dirty = true;
	d.tiles.push(t);
	S.sel = S.brush = ch;
	refreshAll();
}

function deleteTile(t) {
	const d = S.cur, n = cellCount(d, t.ch);
	if (n && !confirm(`'${t.ch}' is on ${n} cells of the map. Delete it anyway? Those cells become empty.`)) return;
	pushUndo();
	for (const r of d.grid) for (let i = 0; i < r.length; i++) if (r[i] === t.ch) r[i] = ' ';
	if (t.line >= 0) d.deletedLines.push(t.line);
	if (t.capLine >= 0) d.deletedLines.push(t.capLine);
	if (t.chatLine >= 0) d.deletedLines.push(t.chatLine);
	d.tiles.splice(d.tiles.indexOf(t), 1);
	S.sel = null;
	S.brush = ' ';
	refreshAll();
}

// ---------------------------------------------------------------------------------------------------------------------
// Things (the user's request, 2026-12-08; things.c): each kind defined once ("thing" lines), copies put anywhere on the
// map ("place" lines). A thing is a picture standing up like an object, or a box model (the Models tab).
// ---------------------------------------------------------------------------------------------------------------------
const thingOf = (d, name) => d.things.find(k => k.name === name);
const placeCount = (d, name) => d.places.filter(p => p.name === name).length;

// A picture's average colour (models drawn without their pictures: on the map and in small icons), cached per image.
const avgCache = new Map();
function picColour(name) {
	const p = S.pics.get(name);
	if (!p) return [106, 48, 64];
	let c = avgCache.get(p.img);
	if (c) return c;
	const cv = el('canvas', { width: p.w, height: p.h }), g = cv.getContext('2d', { willReadFrequently: true });
	g.drawImage(p.img, 0, 0, p.w, p.h, 0, 0, p.w, p.h);
	const px = g.getImageData(0, 0, p.w, p.h).data;
	let r = 0, gg = 0, b = 0, n = 0;
	for (let i = 0; i < px.length; i += 4) if (px[i + 3] > 127) { r += px[i]; gg += px[i + 1]; b += px[i + 2]; n++; }
	c = n ? [r / n, gg / n, b / n] : [128, 128, 128];
	avgCache.set(p.img, c);
	return c;
}

// A box model drawn flat with its pictures' colours, far faces first. project(x, y, z in tiles) -> [sx, sy, depth].
function drawModel2D(g, m, project) {
	const faces = MD.faces(m).map(f => {
		const pts = f.p.map(q => project(q[0] / 16, q[1] / 16, q[2] / 16));
		return { f, pts, depth: pts.reduce((s, q) => s + q[2], 0) / 4 };
	}).sort((a, b) => b.depth - a.depth);
	for (const { f, pts } of faces) {
		const c = picColour(f.pic).map((v, i) => Math.round(v * f.shade * f.tint[i]));
		g.fillStyle = `rgb(${c[0]},${c[1]},${c[2]})`;
		g.strokeStyle = 'rgba(0,0,0,0.35)';
		g.lineWidth = 1;
		g.beginPath();
		for (const k of [0, 1, 3, 2]) g.lineTo(pts[k][0], pts[k][1]);
		g.closePath();
		g.fill();
		g.stroke();
	}
}
// A model seen from the front, a little from the side and above, fitted into a w x h box at (x, y).
function drawModelIcon(g, m, x, y, w, h) {
	const eye = [0.55, 0.6, -1], len = Math.hypot(...eye), f = eye.map(v => -v / len);
	const r = [-f[2], 0, f[0]], rl = Math.hypot(...r);   // right = f x up
	r[0] /= rl; r[2] /= rl;
	const u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]];
	const raw = (px, py, pz) => [px * r[0] + pz * r[2], -(px * u[0] + py * u[1] + pz * u[2]), px * f[0] + py * f[1] + pz * f[2]];
	let x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
	for (const fc of MD.faces(m)) for (const q of fc.p) {
		const s = raw(q[0] / 16, q[1] / 16, q[2] / 16);
		x0 = Math.min(x0, s[0]); x1 = Math.max(x1, s[0]); y0 = Math.min(y0, s[1]); y1 = Math.max(y1, s[1]);
	}
	if (x0 > x1) return;
	const k = Math.min(w / Math.max(x1 - x0, 0.01), h / Math.max(y1 - y0, 0.01)) * 0.92;
	const ox = x + w / 2 - (x0 + x1) / 2 * k, oy = y + h / 2 - (y0 + y1) / 2 * k;
	drawModel2D(g, m, (px, py, pz) => { const s = raw(px, py, pz); return [ox + s[0] * k, oy + s[1] * k, s[2]]; });
}
function thingSwatch(k, size = 32) {
	const c = el('canvas', { width: size, height: size }), g = c.getContext('2d');
	g.imageSmoothingEnabled = false;
	g.fillStyle = '#0f0b17'; g.fillRect(0, 0, size, size);
	const m = k.model && S.models.get(k.model);
	if (m) drawModelIcon(g, m, 1, 1, size - 2, size - 2);
	else if (k.pic) drawPic(g, k.pic, 1, 1, size - 2, size - 2, true);
	else { g.strokeStyle = '#6a3040'; g.beginPath(); g.moveTo(4, 4); g.lineTo(size - 4, size - 4); g.moveTo(size - 4, 4); g.lineTo(4, size - 4); g.stroke(); }
	return c;
}
// Its size in tiles: how wide (for the map) and tall (things.c things_start).
// A clip's shape [w, h] from its header ([4, 3] if it isn't known).
function videoShape(name) {
	const b = S.videos && S.videos.get(name);
	return b ? [b[4] | b[5] << 8, b[6] | b[7] << 8] : [4, 3];
}
function thingSize(k) {
	const m = k.model && S.models.get(k.model);
	if (m) { const e = MD.extent(m); return { w: 2 * e.radius * k.size, h: e.height * k.size }; }
	if (k.video) { const [vw, vh] = videoShape(k.video); return { w: k.size, h: k.size * vh / vw }; }
	const p = k.pic && S.pics.get(k.pic);
	return p ? { w: p.w / 32 * k.size, h: p.h / 32 * k.size } : { w: 1, h: 1 };
}
function describeThing(k) {
	const looks = k.model ? `model ${k.model}` : k.video ? `clip ${k.video}` : k.pic || '?';
	return `${looks}, ${(MOVES.find(x => x[0] === k.move) || MOVES[0])[1]}${k.ghost ? ', ghost' : ''}`;
}

// On the map: each copy (from above: a model in its colours, turned its way; a picture as in the tile palette), how it
// moves (dashed, in light blue: its path, the area it wanders, or its heading), which way it faces, a pink dot if it
// leads somewhere. The selected kind's copies are drawn clearly, the others fainter.
function drawThingsOnMap(g, cs) {
	const d = S.cur;
	d.places.forEach((p, i) => {
		const k = thingOf(d, p.name), X = p.x * cs, Y = p.z * cs;
		const sel = S.mode === 'things' && i === S.placeSel, strong = S.mode === 'things' && k && k.name === S.thingSel;
		if (!k) {
			g.strokeStyle = '#ff5a6a'; g.lineWidth = 2;
			g.beginPath(); g.moveTo(X - cs / 3, Y - cs / 3); g.lineTo(X + cs / 3, Y + cs / 3); g.moveTo(X + cs / 3, Y - cs / 3); g.lineTo(X - cs / 3, Y + cs / 3); g.stroke();
			return;
		}
		g.save();
		g.globalAlpha = sel || strong ? 0.95 : 0.45;
		g.strokeStyle = '#7fe0ff'; g.fillStyle = '#7fe0ff'; g.lineWidth = 1.5; g.setLineDash([4, 3]);
		const needs = moveNeeds(k.move);
		if (k.move === 'pace') {
			const ex = (p.x + k.mx) * cs, ey = (p.z + k.mz) * cs;
			g.beginPath(); g.moveTo(X, Y); g.lineTo(ex, ey); g.stroke();
			g.setLineDash([]); g.beginPath(); g.arc(ex, ey, Math.max(2, cs * 0.1), 0, Math.PI * 2); g.fill();
		} else if (needs === 'r') {
			g.beginPath(); g.arc(X, Y, k.range * cs, 0, Math.PI * 2); g.stroke();
		} else if (k.move === 'fly') {
			const l = Math.hypot(k.mx, k.mz) || 1, ex = X + k.mx / l * cs * 1.6, ey = Y + k.mz / l * cs * 1.6;
			g.beginPath(); g.moveTo(X, Y); g.lineTo(ex, ey); g.stroke();
			g.setLineDash([]);
			const a = Math.atan2(ey - Y, ex - X), hl = Math.max(4, cs * 0.25);
			g.beginPath(); g.moveTo(ex, ey); g.lineTo(ex - hl * Math.cos(a - 0.5), ey - hl * Math.sin(a - 0.5)); g.lineTo(ex - hl * Math.cos(a + 0.5), ey - hl * Math.sin(a + 0.5)); g.closePath(); g.fill();
		}
		g.restore();
		g.save();
		g.globalAlpha = S.mode === 'things' && !sel && !strong ? 0.75 : 1;
		const sz = thingSize(k), w = Math.max(sz.w, 0.4) * cs, m = k.model && S.models.get(k.model);
		const yaw = p.turn * Math.PI / 180, s = Math.sin(yaw), c = Math.cos(yaw);
		if (m) drawModel2D(g, m, (x, y, z) => {
			x *= k.size; z *= k.size;   // turned like render.c draw_models, seen from straight above
			return [X + (x * c - z * s) * cs, Y + (x * s + z * c) * cs, -y];
		});
		else {
			if (k.ghost) g.globalAlpha *= 0.6;
			drawPic(g, k.pic, X - w / 2, Y - w / 2, w, w, true);
		}
		g.restore();
		if (k.face || k.model || p.turn) {   // which way it faces
			const r = Math.max(cs * 0.45, w / 2 + 2);
			g.strokeStyle = '#ffd85a'; g.lineWidth = 2;
			g.beginPath(); g.moveTo(X, Y); g.lineTo(X + s * r, Y - c * r); g.stroke();
		}
		if (k.links.length) {
			const r = Math.max(2.5, cs * 0.14);
			g.fillStyle = '#ff6a8a'; g.strokeStyle = '#fff'; g.lineWidth = 1;
			g.beginPath(); g.arc(X + w / 2, Y - w / 2, r, 0, Math.PI * 2); g.fill(); g.stroke();
		}
		if (sel) { g.strokeStyle = '#ff6a8a'; g.lineWidth = 2; g.setLineDash([]); g.beginPath(); g.arc(X, Y, Math.max(w / 2, cs * 0.3) + 3, 0, Math.PI * 2); g.stroke(); }
	});
}

// The map's mouse with the Things panel open: click an empty spot to put the selected thing there (on a half tile;
// hold Shift for an eighth), drag a copy to move it, right-click one to take it away.
function mapPoint(e) {
	const r = $('map').getBoundingClientRect();
	return { x: (e.clientX - r.left) / S.zoom, z: (e.clientY - r.top) / S.zoom };
}
const snapTo = (v, fine) => { const q = fine ? 8 : 2; return Math.round(v * q) / q; };
function placeAtPoint(pt) {
	const d = S.cur;
	let best = -1, bd = 1e9;
	d.places.forEach((p, i) => {
		const k = thingOf(d, p.name), r = Math.max(k ? thingSize(k).w / 2 : 0.3, 0.3), dd = Math.hypot(p.x - pt.x, p.z - pt.z);
		if (dd <= r && dd < bd) { best = i; bd = dd; }
	});
	return best;
}
function thingMouseDown(e) {
	const d = S.cur, pt = mapPoint(e);
	if (pt.x < 0 || pt.z < 0 || pt.x > d.w || pt.z > d.h) return;
	const i = placeAtPoint(pt);
	if (e.button === 2) { if (i >= 0) removePlace(i); return; }
	if (e.button !== 0) return;
	if (i >= 0) {
		S.placeSel = i;
		S.thingSel = d.places[i].name;
		S.tdrag = { i, dx: d.places[i].x - pt.x, dz: d.places[i].z - pt.z, moved: false };
		refreshAll();
		return;
	}
	const k = thingOf(d, S.thingSel);
	if (!k) { status('Pick a thing on the left (or make one with "+ New thing"), then click the map to put it there.'); return; }
	if (d.places.length >= LIM.THINGS) { status(`A dream can have at most ${LIM.THINGS} things placed.`); return; }
	pushUndo();
	d.places.push({ name: k.name, x: snapTo(pt.x, e.shiftKey), z: snapTo(pt.z, e.shiftKey), turn: 0, comment: '', line: -1, dirty: true });
	S.placeSel = d.places.length - 1;
	refreshAll();
}
function thingMouseMove(e) {
	const d = S.cur, dr = S.tdrag, p = d.places[dr.i], pt = mapPoint(e);
	const x = Math.min(Math.max(snapTo(pt.x + dr.dx, e.shiftKey), 0), d.w), z = Math.min(Math.max(snapTo(pt.z + dr.dz, e.shiftKey), 0), d.h);
	if (x === p.x && z === p.z) return;
	if (!dr.moved) { pushUndo(); dr.moved = true; }
	p.x = x; p.z = z; p.dirty = true;
	drawMap();
}
function removePlace(i) {
	const d = S.cur;
	pushUndo();
	const p = d.places[i];
	if (p.line >= 0) d.deletedLines.push(p.line);
	d.places.splice(i, 1);
	S.placeSel = -1;
	refreshAll();
}
function editThing(fn) {           // one undoable change to the selected thing kind
	const k = thingOf(S.cur, S.thingSel);
	if (!k) return;
	pushUndo();
	fn(k);
	k.dirty = true;
	refreshAll();
}
function editPlace(fn) {
	const p = S.cur.places[S.placeSel];
	if (!p) return;
	pushUndo();
	fn(p);
	p.dirty = true;
	refreshAll();
}
function freeThingName(d, base) {
	for (let n = 1; ; n++) { const name = `${base}${n}`; if (!thingOf(d, name)) return name; }
}
function newThing(from) {
	const d = S.cur;
	if (!d) return;
	if (d.things.length >= LIM.THING_DEFS) { status(`A dream can have at most ${LIM.THING_DEFS} kinds of things.`); return; }
	pushUndo();
	const k = from ? Object.assign(JSON.parse(JSON.stringify(from)), { line: -1, comment: '', extra: [] }) : freshThing('');
	k.name = freeThingName(d, from ? from.name.replace(/\d+$/, '') : 'thing');
	if (!from) k.pic = S.pics.has('stranger') ? 'stranger' : [...S.pics.keys()].find(n => S.pics.get(n).folder === 'objects') || [...S.pics.keys()][0] || null;
	k.dirty = true;
	k.counted = true;
	d.things.push(k);
	S.thingSel = k.name;
	S.placeSel = -1;
	refreshAll();
	status(`Made "${k.name}". Click the map to put it there; change how it looks and moves on the left.`);
}
function deleteThing(k) {
	const d = S.cur, n = placeCount(d, k.name);
	if (n && !confirm(`"${k.name}" is placed ${n} time${n > 1 ? 's' : ''} in this dream. Delete it and all of them?`)) return;
	pushUndo();
	for (const p of d.places.filter(p => p.name === k.name)) if (p.line >= 0) d.deletedLines.push(p.line);
	d.places = d.places.filter(p => p.name !== k.name);
	if (k.line >= 0) d.deletedLines.push(k.line);
	d.things.splice(d.things.indexOf(k), 1);
	S.thingSel = null;
	S.placeSel = -1;
	refreshAll();
}

function drawThingsPane() {
	const d = S.cur, list = $('thingList'), box = $('thingEditor');
	list.textContent = '';
	box.textContent = '';
	if (!d) return;
	const probs = new Set((d.problems || []).filter(p => p.thing && !p.dismissed).map(p => p.thing));
	for (const k of d.things) {
		const n = placeCount(d, k.name);
		list.append(el('div', { class: 'tile' + (S.thingSel === k.name ? ' sel' : ''), title: describeThing(k),
			onclick: () => { S.thingSel = k.name; S.placeSel = -1; refreshAll(); } },
			thingSwatch(k),
			el('span', { class: 'desc' }, el('b', { text: k.name }), el('span', { text: '  ' + describeThing(k) })),
			probs.has(k.name) ? el('span', { class: 'bad', text: '!', title: 'This thing has a problem (see Problems)' }) : null,
			el('span', { class: 'count', text: n ? String(n) : '' })));
	}
	if (!d.things.length) list.append(el('div', { class: 'hint', text: 'No things in this dream yet. A thing can stand, walk, wander, follow you or fly, anywhere on the map, on top of the tiles.' }));
	$('newThingBtn').disabled = d.things.length >= LIM.THING_DEFS;

	const k = thingOf(d, S.thingSel);
	if (!k) { box.append(el('div', { class: 'hint', text: 'Click a thing above, then click the map to put copies of it there.' })); return; }
	const row = (label, ...kids) => el('div', { class: 'row' }, el('label', { text: label }), ...kids);
	box.append(el('h2', { text: `Thing "${k.name}"` }));
	const nameIn = el('input', { id: 'thingName', value: k.name, maxlength: LIM.FILE, style: 'flex:1' });
	nameIn.onchange = () => {
		const v = nameIn.value.trim();
		if (!/^[A-Za-z0-9_-]+$/.test(v)) { alert('Use only letters, numbers, - and _ (no spaces).'); nameIn.value = k.name; return; }
		if (v !== k.name && thingOf(d, v)) { alert(`There's already a thing called "${v}".`); nameIn.value = k.name; return; }
		const old = k.name;
		editThing(x => { x.name = v; for (const p of d.places) if (p.name === old) { p.name = v; p.dirty = true; } });
		S.thingSel = v;
		refreshAll();
	};
	const n = placeCount(d, k.name);
	box.append(row('Name', nameIn));
	box.append(el('div', { class: 'hint', text: n ? `Placed ${n} time${n > 1 ? 's' : ''}. Click the map to add another.` : 'Not on the map yet: click the map to put it there.' }));

	// Looks: a picture, a model or a clip.
	const isModel = !!k.model, isVideo = !isModel && !!(k.video || k.videoBad);
	box.append(row('Looks', el('select', { id: 'thingLooks', onchange: e => editThing(x => {
		if (e.target.value === 'model') { x.model = x.model || [...S.models.keys()][0] || null; if (x.model) { x.pic = null; x.video = x.videoBad = null; } else { alert('There are no models yet: make one in the Models tab.'); } }
		else if (e.target.value === 'video') {
			const v = x.video || (S.videos && [...S.videos.keys()].sort()[0]);
			if (!v) { alert('There are no clips yet: make one with tools/make_video.bat.'); return; }
			x.model = null; x.pic = null; x.video = v;
		}
		else { x.model = null; x.video = x.videoBad = null; x.pic = x.pic || (S.pics.has('stranger') ? 'stranger' : [...S.pics.keys()][0]); }
	}) }, el('option', { value: 'pic', text: 'a picture (always faces you)', selected: !isModel && !isVideo }),
		el('option', { value: 'model', text: 'a 3D model', selected: isModel }),
		el('option', { value: 'video', text: 'a video clip (always faces you)', selected: isVideo }))));
	if (isVideo) box.append(row('Clip', videoPick(k.video || k.videoBad, v => { if (v) editThing(x => { x.video = v; x.videoBad = null; }); }, 'thingVideo')));
	if (isModel) {
		const names = [...S.models.keys()].sort();
		box.append(row('Model', el('select', { id: 'thingModel', style: 'flex:1;min-width:0', onchange: e => {
			const v = e.target.value;
			if (v === '+') { e.target.value = k.model; const m = MM.newModel(); if (m) editThing(x => { x.model = m; }); return; }
			editThing(x => { x.model = v; });
		} }, ...names.map(nm => el('option', { value: nm, text: nm, selected: nm === k.model })),
			!S.models.has(k.model) ? el('option', { value: k.model, text: `${k.model} (missing)`, selected: true }) : null,
			el('option', { value: '+', text: 'New model...' })),
			el('button', { text: 'Edit', title: 'Open it in the Models tab', onclick: () => { MM.open(k.model); setView('models'); } })));
	} else if (!isVideo) box.append(row('Picture', picButton(k.pic, 'objects', nm => { if (nm) editThing(x => { x.pic = nm; }); })));
	const sz = thingSize(k);
	box.append(row('Size', numInput(k.size, 0.1, v => { if (v > 0) editThing(x => { x.size = v; }); else drawThingsPane(); }, { id: 'thingSize', min: 0.05 }),
		el('span', { class: 'hint', text: `${fmt(sz.h)} tiles tall` })));
	box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'thingGhost', checked: k.ghost, onchange: e => editThing(x => { x.ghost = e.target.checked; }) }),
		' ghost (you walk through it)')));
	box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'thingFace', checked: k.face, onchange: e => editThing(x => { x.face = e.target.checked; }) }),
		isModel ? ' turns toward where it goes' : ' faces where it goes (the picture flips: paint it facing right)')));

	// How it moves.
	box.append(el('h2', { text: 'Moves' }));
	box.append(row('How', el('select', { id: 'thingMove', onchange: e => editThing(x => {
		const m = e.target.value, needs = moveNeeds(m);
		x.move = m;
		if (needs === 'xz' && !x.mx && !x.mz) { x.mx = m === 'pace' ? 3 : 1; x.mz = 0; }
		if (needs === 'r' && !(x.range > 0)) x.range = m === 'circle' ? 1.5 : 3;
	}) }, ...MOVES.map(([v, l]) => el('option', { value: v, text: l, selected: v === k.move })))));
	const needs = moveNeeds(k.move);
	if (needs === 'xz') {
		const ok = (a, b) => a || b;
		box.append(row(k.move === 'pace' ? 'East' : 'Heading east', numInput(k.mx, 0.5, v => { if (ok(v, k.mz)) editThing(x => { x.mx = v; }); else drawThingsPane(); }, { id: 'thingMx' }),
			el('span', { class: 'hint', text: k.move === 'pace' ? 'tiles (negative = west)' : '(negative = west)' })));
		box.append(row(k.move === 'pace' ? 'South' : 'Heading south', numInput(k.mz, 0.5, v => { if (ok(k.mx, v)) editThing(x => { x.mz = v; }); else drawThingsPane(); }, { id: 'thingMz' }),
			el('span', { class: 'hint', text: k.move === 'pace' ? 'tiles (negative = north)' : '(negative = north)' })));
	} else if (needs === 'r') {
		box.append(row('Distance', numInput(k.range, 0.5, v => { if (v > 0) editThing(x => { x.range = v; }); else drawThingsPane(); }, { id: 'thingRange', min: 0.5 }),
			el('span', { class: 'hint', text: 'tiles' })));
	}
	if (k.move !== 'still')
		box.append(row('Speed', numInput(k.speed, 0.25, v => { if (v > 0) editThing(x => { x.speed = v; }); else drawThingsPane(); }, { id: 'thingSpeed', min: 0.05 }),
			el('span', { class: 'hint', text: 'tiles a second (you walk 2.2)' })));
	box.append(el('div', { class: 'hint', text: {
		still: 'It stays where you put it.',
		pace: 'It walks to that many tiles east and south of where you put it, turns, and walks back, over and over (the dashed line on the map).',
		wander: 'It walks to random spots within this many tiles of where you put it, stopping a moment at each (the dashed circle).',
		follow: 'It comes after you while you\'re this close, stopping just short of you, and goes back home when you\'re further.',
		flee: 'It backs away from you while you\'re this close, and wanders home again when you\'re further.',
		fly: 'It flies that way (the arrow on the map) across the whole dream and comes back in at the other side, at the height where you put it. Give it a Hover to fly above the ground.',
		circle: 'It flies round a circle this big around where you put it.',
	}[k.move] + (k.move === 'pace' || k.move === 'wander' || k.move === 'follow' || k.move === 'flee'
		? ' Walkers stay on floors (stepping up or down at most 0.4, like you) and never walk into you.' : '') }));
	const num = (key, step, ok, label, hint) => row(label, numInput(k[key], step, v => { if (ok(v)) editThing(x => { x[key] = v; }); else drawThingsPane(); },
		{ 'data-key': key, title: key }), el('span', { class: 'hint', text: hint }));
	box.append(num('spin', 15, () => true, 'Spin', 'degrees a second'));
	box.append(num('hover', 0.25, () => true, 'Hover', 'floats this high'));
	box.append(num('bob', 0.05, v => v >= 0, 'Bob', 'up and down'));
	box.append(num('pulse', 0.05, v => v >= 0 && v <= 1, 'Pulse', 'grows, shrinks'));
	box.append(num('shy', 0.25, v => v >= 0, 'Shy', 'vanishes this close'));
	if (!isModel && sheetExtra(k.pic)) {
		box.append(num('fps', 1, v => v > 0, 'Frames', 'a second (a sprite sheet)'));
		box.append(row('', el('label', {}, el('input', { type: 'checkbox', id: 'thingRandomFrames', checked: k.random_frames,
			onchange: e => editThing(x => { x.random_frames = e.target.checked; }) }), ' frames in a random order')));
	}

	// Where it leads.
	box.append(el('h2', { text: 'Leads to' }));
	const chips = el('div', { class: 'chips' });
	k.links.forEach((l, i) => {
		const missing = !SPECIAL_LINKS[l] && !S.dreams.has(l);
		chips.append(el('span', { class: 'chip' + (missing ? ' missing' : '') }, SPECIAL_LINKS[l] || l,
			el('button', { text: 'x', title: 'Remove', onclick: () => editThing(x => { x.links.splice(i, 1); }) })));
	});
	if (!k.links.length) chips.append(el('span', { class: 'hint', text: 'Nowhere: touching it does nothing.' }));
	box.append(chips);
	if (k.links.length < LIM.LINKS)
		box.append(el('div', { class: 'row' }, el('select', { id: 'thingLink', onchange: e => { const v = e.target.value; if (v) editThing(x => { x.links.push(v); }); } },
			el('option', { value: '', text: '+ add a destination...' }),
			el('option', { value: 'any', text: 'any other dream (random)' }),
			el('option', { value: 'wake', text: 'wake up (ends the night)' }),
			...[...S.dreams.values()].map(o => el('option', { value: o.file, text: `${o.file} - ${o.set.name}` })))));
	box.append(el('div', { class: 'hint', text: 'Touching it (bumping into it, or walking through a ghost) takes you there, wherever it has wandered.' }));

	const note = el('input', { value: k.comment.replace(/^#\s?/, ''), placeholder: 'a note for yourself', style: 'flex:1' });
	note.onchange = () => editThing(x => { x.comment = note.value.trim() ? '# ' + note.value.trim() : ''; });
	box.append(row('Note', note));
	if (k.extra.length) box.append(el('div', { class: 'hint', text: `Kept as written (the game doesn't know them): ${k.extra.join(' ')}` }));
	box.append(el('div', { class: 'row' },
		el('button', { text: 'Copy as new thing', onclick: () => newThing(k) }),
		el('button', { text: 'Delete thing', onclick: () => deleteThing(k) })));

	// The copy picked on the map.
	const p = d.places[S.placeSel];
	if (p && p.name === k.name) {
		box.append(el('h2', { text: 'This copy' }));
		box.append(row('Where', 'x', numInput(p.x, 0.5, v => editPlace(q => { q.x = Math.min(Math.max(v, 0), d.w); }), { id: 'placeX', style: 'width:60px' }),
			'z', numInput(p.z, 0.5, v => editPlace(q => { q.z = Math.min(Math.max(v, 0), d.h); }), { id: 'placeZ', style: 'width:60px' })));
		box.append(row('Turned', numInput(p.turn, 15, v => editPlace(q => { q.turn = ((v % 360) + 360) % 360; }), { id: 'placeTurn', style: 'width:60px' }),
			el('button', { text: '↺', title: '45° to the left', onclick: () => editPlace(q => { q.turn = (q.turn + 315) % 360; }) }),
			el('button', { text: '↻', title: '45° to the right', onclick: () => editPlace(q => { q.turn = (q.turn + 45) % 360; }) }),
			el('span', { class: 'hint', text: 'degrees (0 = north); or press R (Shift+R the other way)' })));
		box.append(el('div', { class: 'row' }, el('button', { text: 'Remove this copy', onclick: () => removePlace(S.placeSel) })));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Right: settings and problems
// ---------------------------------------------------------------------------------------------------------------------
function colorRow(label, key, hint, fallback) {
	const v = S.cur.set[key] ?? fallback;
	const pick = el('input', { type: 'color', value: '#' + v.toLowerCase(), onchange: e => editSetting(key, e.target.value.slice(1).toUpperCase()) });
	const txt = el('input', { value: v, maxlength: 6, style: 'width:70px', onchange: e => {
		const s = e.target.value.replace('#', '').trim();
		if (/^[0-9a-fA-F]{6}$/.test(s)) editSetting(key, s.toUpperCase()); else e.target.value = v;
	} });
	return [el('div', { class: 'row' }, el('label', { text: label }), pick, txt), el('div', { class: 'hint', text: hint })];
}

// Music / Ambient: a picker of the WAVs in romfs/audio/<key> (plus adding one), the volume, and Play.
function soundRow(label, key) {
	const v = S.cur.set[key], names = S.sounds ? [...S.sounds[key].keys()].sort() : [];
	const sel = el('select', { id: key + 'Pick', style: 'flex:1;min-width:0', onchange: e => {
		const n = e.target.value;
		if (n === '+') { e.target.value = v ? v.name : ''; addSounds(key, name => editSetting(key, { name, vol: v ? v.vol : 1 })); return; }
		editSetting(key, n ? { name: n, vol: v ? v.vol : 1 } : null);
	} }, el('option', { value: '', text: 'none', selected: !v }),
		...names.map(n => el('option', { value: n, text: n, selected: !!v && v.name === n })),
		v && !names.includes(v.name) ? el('option', { value: v.name, text: `${v.name} (missing)`, selected: true }) : null,
		el('option', { value: '+', text: 'Add one from the PC...' }));
	return [el('div', { class: 'row' }, el('label', { text: label }), sel),
		v ? el('div', { class: 'row' }, el('label', { text: '' }), 'volume', numInput(v.vol, 0.1, x => {
			if (x >= 0 && x <= 1) editSetting(key, { name: v.name, vol: x }); else drawSettings();
		}, { id: key + 'Vol', min: 0, max: 1, style: 'width:60px', title: 'Volume, 0 to 1' }), playButton(key, v.name)) : null];
}

function drawSettings() {
	const box = $('settings');
	box.textContent = '';
	const d = S.cur;
	if (!d) return;
	const s = d.set;
	const row = (label, ...kids) => el('div', { class: 'row' }, el('label', { text: label }), ...kids);
	box.append(el('div', { class: 'hint', text: `romfs\\dreams\\${d.file}.txt` }));
	box.append(row('Name', el('input', { value: s.name, maxlength: LIM.NAME, style: 'flex:1', onchange: e => editSetting('name', e.target.value.trim() || 'Somewhere') })));
	box.append(...colorRow('Sky', 'sky', 'The background, and the colour things fade into far away.'));
	box.append(...colorRow('Overhead', 'sky_top', 'The sky\'s colour straight up: it fades from Sky at the horizon to this. ' +
		'The same as Sky = a plain sky.', s.sky));
	box.append(row('Sky picture', picButton(s.sky_picture && s.sky_picture.pic, 'textures',
		n => editSetting('sky_picture', n ? { pic: n, n: s.sky_picture ? s.sky_picture.n : 4 } : null), 'none'),
		s.sky_picture ? el('span', {}, ' ', numInput(s.sky_picture.n, 1, v => { if (v >= 1 && v <= 8) editSetting('sky_picture', { pic: s.sky_picture.pic, n: Math.round(v) }); else drawSettings(); },
			{ id: "skyPicN", min: 1, max: 8, style: "width:50px" }), ' times around') : null));
	box.append(el('div', { class: 'hint', text: 'Around the horizon, up to the top of the view, turning with the world. See-through pixels show the sky behind (clouds, far-off shapes).' }));
	box.append(...colorRow('Light', 'light', 'Every surface is tinted by this (FFFFFF = as painted).'));
	box.append(row('Darkness', numInput(s.darkness ?? 0, 0.1, v => {
		if (v <= 0) editSetting('darkness', null); else if (v <= 1) editSetting('darkness', v); else drawSettings();
	}, { id: 'darknessEdit', min: 0, max: 1, style: 'width:60px' })));
	box.append(el('div', { class: 'hint', text: 'How dark it gets away from glowing tiles (0 = no lamp lighting, 1 = black). Give lamps a Glow.' }));
	box.append(...colorRow('Lamp light', 'lamp_colour', 'The colour of lamp light (FFFFFF = white).', 'FFFFFF'));
	// The dream's colours: each number as painted (1, 1, 0, 0) removes its line.
	const gradeRow = (label, key, step) => {
		const [lo, hi, , plain] = GRADE[key];
		return row(label, numInput(s[key] ?? plain, step, v => {
			if (v === plain) editSetting(key, null); else if (v >= lo && v <= hi) editSetting(key, v); else drawSettings();
		}, { id: key + 'Edit', min: lo, max: hi, style: 'width:60px' }));
	};
	box.append(gradeRow('Contrast', 'contrast', 0.05), gradeRow('Saturation', 'saturation', 0.05), gradeRow('Hue turn', 'hue', 5), gradeRow('Invert', 'invert', 0.02));
	box.append(el('div', { class: 'hint', text: 'The whole dream\'s colours: contrast and saturation 1 = as painted (0.9 or 1.1 is already ' +
		'noticeable; 0 saturation = grey), hue turns every colour this many degrees, invert leans toward a negative (0.05 is a faint ' +
		'wrongness). Pictures, sky, fog, lamps and clips all change.' }));
	box.append(row('Fog', 'from', numInput(s.fog[0], 0.5, v => { if (v >= 0 && v < s.fog[1]) editSetting('fog', [v, s.fog[1]]); else drawSettings(); }),
		'to', numInput(s.fog[1], 0.5, v => { if (v > s.fog[0]) editSetting('fog', [s.fog[0], v]); else drawSettings(); })));
	box.append(el('div', { class: 'hint', text: 'In tiles: where things start fading into the sky, and where they\'re gone.' }));
	const br = s.breathe;
	box.append(row('Breathe', numInput(br ? br[0] : 0, 0.05, v => {
		if (v <= 0) editSetting('breathe', null); else if (v <= 0.8) editSetting('breathe', [v, br ? br[1] : 6]); else drawSettings();
	}, { id: "breatheAmt", min: 0, max: 0.8, style: "width:60px" }), 'every', numInput(br ? br[1] : 6, 0.5, v => {
		if (v >= 0.5 && br) editSetting('breathe', [br[0], v]); else drawSettings();
	}, { min: 0.5, style: "width:60px" }), "s"));
	box.append(el('div', { class: 'hint', text: 'The fog and light slowly swell and fade, once every so many seconds (0 = still, up to 0.8).' }));
	box.append(...soundRow('Music', 'music').filter(Boolean));
	box.append(el('div', { class: 'hint', text: 'A song from romfs\\audio\\music, looping while you\'re here, at this volume (0 to 1). ' +
		'If the next dream has the same song it keeps playing; a different one fades over.' }));
	box.append(...soundRow('Ambient', 'ambient').filter(Boolean));
	box.append(el('div', { class: 'hint', text: 'A background loop from romfs\\audio\\ambient (crickets, a hum, water...), along with the music.' }));
	box.append(el('div', { class: 'hint', text: '"Add one from the PC...": use Ogg Vorbis files (.ogg), about a tenth the size of a WAV. ' +
		'Audacity makes them: open the song, File > Export Audio, "Ogg Vorbis" (mono and quality 3 keep it small). ' +
		'Other files (mp3, wav, flac...) can go in as a big WAV instead, at this quality:' }));
	box.append(row('WAV as', el('select', { id: 'soundQuality', style: 'flex:1;min-width:0', onchange: e => localStorage.setItem('ijhh-dm-quality', e.target.value) },
		...Object.entries(SOUND_QUALITY).map(([k, q]) => el('option', { value: k, text: q.text, selected: k === soundQuality() })))));
	box.append(row('Facing', el('select', { title: 'Which way you face when you arrive', onchange: e => editSetting('facing', e.target.value) },
		...DIRS.map(dir => el('option', { value: dir, text: dir === 'north' ? 'north (up the map)' : dir, selected: dir === s.facing })))));
	box.append(row('Edges', el('select', { onchange: e => editSetting('edges', e.target.value) },
		el('option', { value: 'solid', text: 'solid: you can\'t walk off', selected: s.edges === 'solid' }),
		el('option', { value: 'fall', text: 'fall: walk off and wake up', selected: s.edges === 'fall' }))));
	box.append(row('Mood', el('span', { id: 'moodLabel', text: `calm ${fmt(s.mood[0])}, bright ${fmt(s.mood[1])}` })));
	const cv = el('canvas', { id: 'moodChart', width: 250, height: 250, title: 'Click to set this dream\'s mood' });
	box.append(cv);
	box.append(el('div', { class: 'hint', text: 'Where this dream sits on the mood chart (other dreams are grey). Your day\'s dot is the average of the dreams you were in; the next night tends to begin in a dream near your recent days.' }));
	const first = el('input', { type: 'checkbox', checked: S.firstDream === d.file, disabled: S.firstDream === d.file,
		onchange: () => { S.firstDream = d.file; S.firstDirty = true; refreshAll(); } });
	box.append(row('', el('label', {}, first, ` ${firstWhen()} starts here (game.txt)`)));
	drawMood(cv);
	cv.onmousedown = e => { pushUndo(); S.moodDrag = true; moodAt(e); };
}

// Dragging on the mood chart: one undo step for the whole drag; the panel is rebuilt when the drag ends.
function moodAt(e) {
	const cv = $('moodChart'), d = S.cur;
	if (!cv || !d) return;
	const r = cv.getBoundingClientRect(), h = cv.width / 2, R = h - MOOD_PAD;
	const snap = v => Math.max(-10, Math.min(10, Math.round(v * 2) / 2));
	const m = [snap((e.clientX - r.left - h) / R * 10), snap(-(e.clientY - r.top - h) / R * 10)];
	if (m[0] === d.set.mood[0] && m[1] === d.set.mood[1]) return;
	d.set.mood = m;
	d.setDirty.mood = true;
	$('moodLabel').textContent = `calm ${fmt(m[0])}, bright ${fmt(m[1])}`;
	drawMood(cv);
}
window.addEventListener('mousemove', e => { if (S.moodDrag) moodAt(e); });
window.addEventListener('mouseup', () => {
	if (!S.moodDrag) return;
	S.moodDrag = false;
	const d = S.cur;
	if (d.undo.length && d.undo[d.undo.length - 1] === snapshot(d)) d.undo.pop();
	refreshAll();
});

// The mood chart: the axis words sit in a MOOD_PAD margin outside the plot, and each other dream's name goes beside
// its dot, on whichever side has room, nudged up or down past names already placed, so none overlap (the user found
// the labels overlapping, 2026-12-06).
const MOOD_PAD = 16;
function drawMood(cv) {
	const g = cv.getContext('2d'), N = cv.width, h = N / 2, P = MOOD_PAD, R = h - P;
	g.fillStyle = '#221a34'; g.fillRect(0, 0, N, N);
	g.strokeStyle = '#342a4c'; g.lineWidth = 1;
	for (let i = 1; i < 4; i++) { const o = P + 2 * R * i / 4; g.beginPath(); g.moveTo(o, P); g.lineTo(o, N - P); g.moveTo(P, o); g.lineTo(N - P, o); g.stroke(); }
	g.strokeStyle = '#55487a'; g.beginPath(); g.moveTo(h, P); g.lineTo(h, N - P); g.moveTo(P, h); g.lineTo(N - P, h); g.stroke();
	g.strokeRect(P + 0.5, P + 0.5, N - 2 * P - 1, N - 2 * P - 1);
	g.fillStyle = '#9c92b8'; g.font = '10px Segoe UI'; g.textAlign = 'center'; g.textBaseline = 'middle';
	g.fillText('bright', h, P / 2); g.fillText('dark', h, N - P / 2);
	g.save(); g.translate(N - P / 2, h); g.rotate(Math.PI / 2); g.fillText('calm', 0, 0); g.restore();
	g.save(); g.translate(P / 2, h); g.rotate(-Math.PI / 2); g.fillText('uneasy', 0, 0); g.restore();
	const pos = m => [h + m[0] / 10 * R, h - m[1] / 10 * R];
	const placed = [], hits = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
	const [cx, cy] = pos(S.cur.set.mood);
	placed.push({ x: cx - 5, y: cy - 5, w: 10, h: 10 });                     // keep names off this dream's own dot
	g.textAlign = 'left';
	for (const o of [...S.dreams.values()].sort((a, b) => a.file.localeCompare(b.file))) {
		if (o === S.cur) continue;
		const [x, y] = pos(o.set.mood);
		g.fillStyle = '#8a80a8'; g.fillRect(x - 2, y - 2, 4, 4);
		const w = g.measureText(o.file).width + 2, lh = 11;
		const lx = x + 5 + w <= N - P ? x + 5 : Math.max(P + 1, x - 5 - w);      // right of the dot, or left if no room
		let box = null;
		for (const dy of [0, lh, -lh, 2 * lh, -2 * lh, 3 * lh, -3 * lh]) {
			const ty = Math.max(P + lh / 2, Math.min(N - P - lh / 2, y + dy));
			const b = { x: lx, y: ty - lh / 2, w, h: lh };
			if (!placed.some(p => hits(p, b))) { box = b; break; }
		}
		if (!box) continue;                                                     // no room: the dot alone
		placed.push(box);
		if (Math.abs(box.y + lh / 2 - y) > 1) {                                // moved: a faint line back to its dot
			g.strokeStyle = '#4a3f66'; g.beginPath(); g.moveTo(x, y); g.lineTo(lx < x ? box.x + w : box.x, box.y + lh / 2); g.stroke();
		}
		g.fillStyle = '#8a80a8'; g.fillText(o.file, box.x, box.y + lh / 2);
	}
	g.fillStyle = '#ff6a8a'; g.fillRect(cx - 4, cy - 4, 8, 8);
}

function drawProblems() {
	const ul = $('problems');
	ul.textContent = '';
	if (!S.cur) return;
	const all = [...globalProblems(), ...(S.cur.problems || [])];
	const shown = all.filter(p => !p.dismissed), hidden = all.filter(p => p.dismissed);
	const item = (p, cls, btn) => {
		const li = el('li', { class: cls, title: p.ch ? 'Click to select that tile kind' : p.cellCh ? 'Click to show those cells' : '',
			onclick: () => {
				if (p.ch && tileOf(S.cur, p.ch)) { setMode('tiles'); S.sel = S.brush = p.ch; refreshAll(); }
				if (p.thing && thingOf(S.cur, p.thing)) { setMode('things'); S.thingSel = p.thing; S.placeSel = -1; refreshAll(); }
				const ch = p.cellCh || p.ch;
				if (ch) { S.flash = { ch, until: performance.now() + 1500 }; drawMap(); setTimeout(drawMap, 1600); }
			} }, el('span', { text: p.msg }));
		if (btn) li.prepend(btn);
		return li;
	};
	if (!shown.length) ul.append(el('li', { class: 'ok', text: hidden.length ? 'None (apart from the ones you dismissed).' : 'None. The game will load this dream without complaints.' }));
	for (const p of shown)
		ul.append(item(p, p.bad ? 'bad' : '', p.canDismiss && S.cur.problems.includes(p) ?
			el('button', { class: 'dismiss', text: '✕', title: 'Dismiss: stop showing this one (here and on the 3DS). It goes into the dream file as an "ignore" line when you save.',
				onclick: e => { e.stopPropagation(); dismissProblem(p, true); } }) : null));
	if (hidden.length) {
		ul.append(el('li', { class: 'ok dismissedToggle', text: `${hidden.length} dismissed: ${S.showDismissed ? 'hide them' : 'show them'}`,
			onclick: () => { S.showDismissed = !S.showDismissed; drawProblems(); } }));
		if (S.showDismissed)
			for (const p of hidden)
				ul.append(item(p, 'dismissed', el('button', { class: 'dismiss', text: '↺', title: 'Bring it back (deletes its "ignore" line when you save)',
					onclick: e => { e.stopPropagation(); dismissProblem(p, false); } })));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Where dreams lead (the graph)
// ---------------------------------------------------------------------------------------------------------------------
function linkLabel(t) { return `${t.object || t.side || t.top || '?'} '${t.ch}'`; }

function graphData() {
	const nodes = new Map(), edges = new Map();
	for (const d of S.dreams.values()) nodes.set(d.file, { id: d.file, kind: 'dream', d });
	for (const d of S.dreams.values())
		for (const t of [...d.tiles, ...d.things])
			for (const l of t.links) {
				const to = SPECIAL_LINKS[l] ? '*' + l : l;
				if (SPECIAL_LINKS[l]) nodes.set(to, nodes.get(to) || { id: to, kind: l });
				else if (!S.dreams.has(l) && !nodes.has('?' + l)) nodes.set('?' + l, { id: '?' + l, kind: 'missing', name: l, src: d.file });
				const id = S.dreams.has(l) || SPECIAL_LINKS[l] ? to : '?' + l;
				const key = d.file + '>' + id;
				if (!edges.has(key)) edges.set(key, { from: d.file, to: id, labels: [] });
				const e = edges.get(key);
				if (t.ch === undefined) { if (!e.labels.some(x => x.thing === t.name)) e.labels.push({ thing: t.name, text: `thing ${t.name}` }); }
				else if (!e.labels.some(x => x.ch === t.ch)) e.labels.push({ ch: t.ch, text: linkLabel(t) });
			}
	return { nodes, edges: [...edges.values()] };
}

function drawGraph() {
	const wrap = $('graphWrap'), cv = $('graph');
	// The help text sits under the graph, not over it (boxes dragged low used to end up under its words).
	const W = wrap.clientWidth, H = Math.max(120, wrap.clientHeight - $('graphHelp').offsetHeight - 20), dpr = devicePixelRatio || 1;
	cv.width = W * dpr; cv.height = H * dpr;
	cv.style.width = W + 'px'; cv.style.height = H + 'px';
	const g = cv.getContext('2d');
	g.setTransform(dpr, 0, 0, dpr, 0, 0);
	g.fillStyle = '#15111f'; g.fillRect(0, 0, W, H);
	g.translate(S.gpan.x, S.gpan.y);   // everything below (and the hits) is in graph space, before the pan
	const G = graphData();
	const dreams = [...G.nodes.values()].filter(n => n.kind === 'dream');
	const incoming = new Set(G.edges.filter(e => e.from !== e.to).map(e => e.to));
	const outgoing = new Set(G.edges.map(e => e.from));

	// Positions are kept as fractions of the view so they survive resizing.
	const R = Math.min(W, H) * 0.34;
	dreams.forEach((n, i) => {
		if (!S.gpos[n.id]) {
			const a = -Math.PI / 2 + i / dreams.length * Math.PI * 2;
			S.gpos[n.id] = { x: (W / 2 + Math.cos(a) * R * 1.3) / W, y: (H / 2 - 30 + Math.sin(a) * R) / H };
		}
	});
	for (const n of G.nodes.values()) {
		if (n.kind === 'any' && !S.gpos[n.id]) S.gpos[n.id] = { x: 0.5, y: 0.45 };
		if (n.kind === 'wake' && !S.gpos[n.id]) S.gpos[n.id] = { x: 0.88, y: 0.9 };
		if (n.kind === 'missing' && !S.gpos[n.id]) { const s = S.gpos[n.src]; S.gpos[n.id] = { x: s.x + 0.1, y: s.y + 0.12 }; }
		const p = S.gpos[n.id];
		n.x = p.x * W; n.y = p.y * H;
		g.font = 'bold 13px Segoe UI';
		const t1 = n.kind === 'dream' ? n.id : n.kind === 'any' ? 'any other dream' : n.kind === 'wake' ? 'wake up' : n.name;
		const t2 = n.kind === 'dream' ? n.d.set.name : n.kind === 'any' ? '(picked at random)' : n.kind === 'wake' ? '(the night ends)' : 'no such dream!';
		const w1 = g.measureText(t1).width;
		g.font = '11px Segoe UI';
		n.tags = [];
		if (n.kind === 'dream') {
			if (n.id === S.firstDream) n.tags.push([`☾ ${firstWhen()}`, '#ffd85a']);
			if (!outgoing.has(n.id)) n.tags.push(['no way out', '#ff9a7a']);
			if (!incoming.has(n.id) && n.id !== S.firstDream) n.tags.push(['nothing leads here', '#9c92b8']);
		}
		const t3 = n.tags.map(t => t[0]).join('  ');
		n.w = Math.max(w1 + 22, g.measureText(t2).width, g.measureText(t3).width) + 16;
		n.h = n.tags.length ? 54 : 40;
		n.t1 = t1; n.t2 = t2;
	}
	const hits = { nodes: [], labels: [] };
	// Arrow labels never cover each other or a box: each stack of labels moves along until it's clear.
	const taken = [...G.nodes.values()].map(n => ({ x: n.x - n.w / 2, y: n.y - n.h / 2, w: n.w, h: n.h }));
	const overlaps = r => taken.some(t => r.x < t.x + t.w && t.x < r.x + r.w && r.y < t.y + t.h && t.y < r.y + r.h);

	const clip = (n, px, py) => {             // where the line from (px,py) to n's centre meets its box
		const dx = px - n.x, dy = py - n.y;
		const s = Math.min((n.w / 2 + 3) / Math.max(Math.abs(dx), 1e-6), (n.h / 2 + 3) / Math.max(Math.abs(dy), 1e-6));
		return [n.x + dx * Math.min(s, 1), n.y + dy * Math.min(s, 1)];
	};
	for (const e of G.edges) {
		const a = G.nodes.get(e.from), b = G.nodes.get(e.to);
		const col = b.kind === 'missing' ? '#ff5a6a' : b.kind === 'any' ? '#7f74a0' : b.kind === 'wake' ? '#e8d49a' : '#b9a8e6';
		g.strokeStyle = col; g.fillStyle = col; g.lineWidth = 1.6;
		g.setLineDash(b.kind === 'any' ? [6, 5] : b.kind === 'wake' ? [2, 4] : []);
		let lx, ly;
		if (a === b) {                         // a link back into the same dream: a loop above it
			const cx = a.x + a.w / 2 - 6, cy = a.y - a.h / 2;
			g.beginPath(); g.arc(cx, cy, 12, Math.PI * 0.9, Math.PI * 2.4); g.stroke();
			lx = cx + 14; ly = cy - 16;
		} else {
			const rev = G.edges.some(o => o.from === e.to && o.to === e.from);
			const mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2, len = Math.hypot(b.x - a.x, b.y - a.y) || 1;
			const off = rev ? 44 : 0;
			const qx = mx - (b.y - a.y) / len * off, qy = my + (b.x - a.x) / len * off;
			const [sx, sy] = clip(a, qx, qy), [ex, ey] = clip(b, qx, qy);
			g.beginPath(); g.moveTo(sx, sy); g.quadraticCurveTo(qx, qy, ex, ey); g.stroke();
			g.setLineDash([]);
			const ang = Math.atan2(ey - qy, ex - qx);
			g.beginPath(); g.moveTo(ex, ey);
			g.lineTo(ex - Math.cos(ang - 0.4) * 10, ey - Math.sin(ang - 0.4) * 10);
			g.lineTo(ex - Math.cos(ang + 0.4) * 10, ey - Math.sin(ang + 0.4) * 10);
			g.closePath(); g.fill();
			lx = 0.25 * sx + 0.5 * qx + 0.25 * ex; ly = 0.25 * sy + 0.5 * qy + 0.25 * ey;
		}
		g.setLineDash([]);
		g.font = '11px Segoe UI'; g.textAlign = 'center'; g.textBaseline = 'middle';
		const lw = Math.max(...e.labels.map(l => g.measureText(l.text).width + 10)), lh = e.labels.length * 16;
		let shift = 0;
		for (const dy of [0, 18, -18, 36, -36, 54, -54, 72, -72]) {
			const r = { x: lx - lw / 2 - 2, y: ly - lh / 2 + dy - 1, w: lw + 4, h: lh + 2 };
			if (!overlaps(r)) { shift = dy; break; }
		}
		ly += shift;
		taken.push({ x: lx - lw / 2 - 2, y: ly - lh / 2 - 1, w: lw + 4, h: lh + 2 });
		let y = ly - (e.labels.length - 1) * 8;
		for (const l of e.labels) {
			const w = g.measureText(l.text).width + 10;
			g.fillStyle = '#211a30'; g.fillRect(lx - w / 2, y - 8, w, 16);
			g.strokeStyle = col; g.lineWidth = 1; g.strokeRect(lx - w / 2 + 0.5, y - 7.5, w - 1, 15);
			g.fillStyle = '#efe8ff'; g.fillText(l.text, lx, y);
			hits.labels.push({ x: lx - w / 2, y: y - 8, w, h: 16, from: e.from, ch: l.ch, thing: l.thing });
			y += 16;
		}
	}

	for (const n of G.nodes.values()) {
		const x = n.x - n.w / 2, y = n.y - n.h / 2;
		g.fillStyle = n.kind === 'dream' ? '#241c38' : '#1b1528';
		g.fillRect(x, y, n.w, n.h);
		g.setLineDash(n.kind === 'dream' ? [] : [4, 3]);
		g.strokeStyle = n.kind === 'missing' ? '#ff5a6a' : n.kind === 'any' ? '#7f74a0' : n.kind === 'wake' ? '#e8d49a' : n.d === S.cur ? '#ff6a8a' : '#5a4c80';
		g.lineWidth = n.d === S.cur ? 2 : 1;
		g.strokeRect(x + 0.5, y + 0.5, n.w - 1, n.h - 1);
		g.setLineDash([]);
		g.textAlign = 'left'; g.textBaseline = 'middle';
		let tx = x + 8;
		if (n.kind === 'dream') {
			if (n.d.set.sky_top) {   // a gradient sky: overhead at the top of the swatch, the horizon at the bottom
				const gr = g.createLinearGradient(0, y + 7, 0, y + 19);
				gr.addColorStop(0, '#' + n.d.set.sky_top); gr.addColorStop(1, '#' + n.d.set.sky);
				g.fillStyle = gr;
			} else g.fillStyle = '#' + n.d.set.sky;
			g.fillRect(x + 8, y + 7, 12, 12);
			g.strokeStyle = '#9c92b8'; g.strokeRect(x + 8.5, y + 7.5, 11, 11);
			tx = x + 26;
		}
		g.font = 'bold 13px Segoe UI'; g.fillStyle = n.kind === 'missing' ? '#ff5a6a' : '#efe8ff';
		g.fillText(n.t1, tx, y + 13);
		g.font = '11px Segoe UI'; g.fillStyle = '#9c92b8';
		g.fillText(n.t2, x + 8, y + 30);
		let tx3 = x + 8;
		for (const [txt, c] of n.tags) { g.fillStyle = c; g.fillText(txt, tx3, y + 45); tx3 += g.measureText(txt).width + 10; }
		hits.nodes.push(n);
	}
	S.graphHits = hits;
}

function initGraphMouse() {
	const cv = $('graph');
	const at = e => { const r = cv.getBoundingClientRect(); return [e.clientX - r.left - S.gpan.x, e.clientY - r.top - S.gpan.y]; };
	cv.addEventListener('mousedown', e => {
		if (e.button === 1) {   // middle button: move the view (and no browser autoscroll)
			e.preventDefault();
			S.gpanDrag = { x: e.clientX, y: e.clientY, px: S.gpan.x, py: S.gpan.y };
			return;
		}
		if (e.button !== 0 || !S.graphHits) return;
		const [x, y] = at(e);
		const lab = S.graphHits.labels.find(l => x >= l.x && x <= l.x + l.w && y >= l.y && y <= l.y + l.h);
		if (lab) {
			openDream(lab.from);
			if (lab.thing) { setMode('things'); S.thingSel = lab.thing; S.placeSel = -1; } else { setMode('tiles'); S.sel = S.brush = lab.ch; }
			setView('map');
			return;
		}
		const n = [...S.graphHits.nodes].reverse().find(n => Math.abs(x - n.x) <= n.w / 2 && Math.abs(y - n.y) <= n.h / 2);
		if (n) S.gdrag = { n, dx: x - n.x, dy: y - n.y, moved: false };
	});
	window.addEventListener('mousemove', e => {
		if (S.gpanDrag) {
			S.gpan = { x: S.gpanDrag.px + e.clientX - S.gpanDrag.x, y: S.gpanDrag.py + e.clientY - S.gpanDrag.y };
			drawGraph();
			return;
		}
		if (!S.gdrag) return;
		// A box stays inside what you can see now (the pan moves that window).
		const [x, y] = at(e), W = cv.clientWidth, H = cv.clientHeight, px = S.gpan.x, py = S.gpan.y;
		S.gpos[S.gdrag.n.id] = { x: Math.min(Math.max(x - S.gdrag.dx, 20 - px), W - 20 - px) / W, y: Math.min(Math.max(y - S.gdrag.dy, 20 - py), H - 20 - py) / H };
		S.gdrag.moved = true;
		drawGraph();
	});
	window.addEventListener('mouseup', () => {
		if (S.gpanDrag) { S.gpanDrag = null; localStorage.setItem('ijhh-dm-graph-pan', JSON.stringify(S.gpan)); return; }
		if (!S.gdrag) return;
		const { n, moved } = S.gdrag;
		S.gdrag = null;
		if (moved) localStorage.setItem('ijhh-dm-graph', JSON.stringify(S.gpos));
		else if (n.kind === 'dream') { openDream(n.id); setView('map'); }
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// Dreams: open, new, duplicate, rename, delete, save
// ---------------------------------------------------------------------------------------------------------------------
function openDream(file) {
	S.cur = file ? S.dreams.get(file) : null;
	if (S.cur && S.sel && !tileOf(S.cur, S.sel)) S.sel = null;
	if (S.cur && S.brush !== ' ' && !tileOf(S.cur, S.brush)) S.brush = (S.cur.tiles[0] || {}).ch || ' ';
	refreshAll();
}

function askName(question, suggestion) {
	for (;;) {
		const n = prompt(question, suggestion);
		if (n === null) return null;
		const name = n.trim();
		if (!/^[A-Za-z0-9_-]+$/.test(name)) { alert('Use only letters, numbers, - and _ (no spaces): links use this name.'); suggestion = name.replace(/[^A-Za-z0-9_-]+/g, '_'); continue; }
		if (name.length > LIM.FILE) { alert(`At most ${LIM.FILE} letters.`); suggestion = name.slice(0, LIM.FILE); continue; }
		if (SPECIAL_LINKS[name]) { alert(`"${name}" is taken: in links it means "${SPECIAL_LINKS[name]}".`); continue; }
		if (S.dreams.has(name)) { alert(`There's already a dream called "${name}".`); continue; }
		return name;
	}
}

function addDream(file, text) {
	const d = parseDream(file, text, picSet());
	d.isNew = true;
	d.savedText = null;
	S.dreams.set(file, d);
	openDream(file);
}

function newDream() {
	if (S.dreams.size >= LIM.DREAMS) { alert(`The game reads at most ${LIM.DREAMS} dreams.`); return; }
	const file = askName('File name for the new dream (letters, numbers, - and _; links use it):', 'dream' + (S.dreams.size + 1));
	if (!file) return;
	const title = (prompt('What should the bottom screen call it?', 'Somewhere New') || 'Somewhere New').trim().slice(0, LIM.NAME);
	addDream(file, newDreamText(file, title, picSet()));
	status(`Made "${file}". Nothing leads to it yet: give some tile in another dream a link to it (or it can still begin a night).`);
}

function duplicateDream() {
	const d = S.cur;
	if (!d) return;
	const file = askName(`File name for the copy of "${d.file}":`, d.file + '2');
	if (!file) return;
	addDream(file, serializeDream(d).replace(/^\s*/, m => m.replace(String.fromCharCode(0xFEFF), '')));
}

function renameDream() {
	const d = S.cur;
	if (!d) return;
	const file = askName(`New file name for "${d.file}" (links to it in other dreams are updated too):`, d.file);
	if (!file || file === d.file) return;
	const old = d.file;
	S.dreams.delete(old);
	if (!d.isNew && !d.renamedFrom) d.renamedFrom = old;
	d.file = file;
	S.dreams.set(file, d);
	let changed = 0;
	for (const o of S.dreams.values())
		for (const t of [...o.tiles, ...o.things])
			if (t.links.includes(old)) { t.links = t.links.map(l => l === old ? file : l); t.dirty = true; changed++; }
	if (S.firstDream === old) { S.firstDream = file; S.firstDirty = true; }
	if (S.gpos[old]) { S.gpos[file] = S.gpos[old]; delete S.gpos[old]; localStorage.setItem('ijhh-dm-graph', JSON.stringify(S.gpos)); }
	refreshAll();
	status(`Renamed to "${file}"${changed ? `; updated ${changed} link line${changed > 1 ? 's' : ''}` : ''}. Save to write it.`);
}

async function deleteDream() {
	const d = S.cur;
	if (!d) return;
	const linking = [...S.dreams.values()].filter(o => o !== d && [...o.tiles, ...o.things].some(t => t.links.includes(d.file))).map(o => o.file);
	if (!confirm(`Delete "${d.file}" (romfs\\dreams\\${d.file}.txt)? This can't be undone.` +
		(linking.length ? `\n\nThese dreams lead to it and will show a problem: ${linking.join(', ')}` : ''))) return;
	try {
		if (!d.isNew) await S.fs.remove(dreamPath(d.renamedFrom || d.file));
	} catch (e) { alert('Could not delete: ' + e.message); return; }
	S.dreams.delete(d.file);
	openDream(S.dreams.has(S.firstDream) ? S.firstDream : [...S.dreams.keys()][0] || null);
	status(`Deleted ${d.file}.`);
}

async function saveAll() {
	if (!S.fs) return;
	const saved = [];
	try {
		for (const m of [...S.models.values()]) {   // models first: the dreams' problems look them up
			if (!modelDirty(m)) continue;
			const path = `romfs/models/${m.name}.txt`, text = MD.serializeModel(m);
			if (!m.isNew && !m.renamedFrom) {
				const t = await S.fs.modified(path).catch(() => 0);
				if (t && t !== m.mtime && !confirm(`models\\${m.name}.txt was changed by another program since it was opened. Overwrite it?`)) continue;
			}
			await S.fs.writeText(path, text);
			if (await S.fs.readText(path) !== text) throw new Error(`${m.name}.txt didn't read back the same after saving`);
			if (m.renamedFrom) await S.fs.remove(`romfs/models/${m.renamedFrom}.txt`).catch(() => {});
			const fresh = MD.parseModel(m.name, text, picSet());
			fresh.mtime = await S.fs.modified(path);
			S.models.set(m.name, fresh);
			saved.push(`models\\${m.name}.txt`);
		}
		S.modelSig = JSON.stringify(await modelFiles());
		for (const d of S.dreams.values()) {
			if (!isDirty(d)) continue;
			const path = dreamPath(d.file);
			const text = serializeDream(d);
			if (!d.isNew && !d.renamedFrom) {
				const m = await S.fs.modified(path).catch(() => 0);
				if (m && m !== d.mtime && !confirm(`${d.file}.txt was changed by another program since it was opened. Overwrite it?`)) continue;
			}
			await S.fs.writeText(path, text);
			if (await S.fs.readText(path) !== text) throw new Error(`${d.file}.txt didn't read back the same after saving`);
			if (d.renamedFrom) await S.fs.remove(dreamPath(d.renamedFrom)).catch(() => {});
			const fresh = parseDream(d.file, text, picSet());
			fresh.mtime = await S.fs.modified(path);
			// Undo steps remember line numbers of the old text, so they can't carry over a save.
			S.dreams.set(d.file, fresh);
			if (S.cur === d) S.cur = fresh;
			saved.push(d.file + '.txt');
		}
		if (S.firstDirty && S.gameTxt !== null) {
			let t = S.gameTxt;
			const lines = t.split('\n');
			const i = lines.findIndex(l => /^[ \t]*first_dream[ \t]*=/.test(l));
			if (i >= 0) { const cr = lines[i].endsWith('\r'); lines[i] = replaceValue(lines[i].replace(/\r$/, ''), S.firstDream) + (cr ? '\r' : ''); t = lines.join('\n'); }
			else t = t.replace(/\s*$/, '\n') + `first_dream = ${S.firstDream}\n`;
			await S.fs.writeText('romfs/game.txt', t);
			S.gameTxt = t;
			S.gameMtime = await S.fs.modified('romfs/game.txt');
			S.firstDirty = false;
			saved.push('game.txt');
		}
	} catch (e) {
		alert('Saving failed: ' + e.message);
	}
	refreshAll();
	status(saved.length ? `Saved ${saved.join(', ')}. To try it: double-click build_cia.bat, then copy ijusthitmyhead.cia to your 3DS.` : 'Nothing to save.');
}

// Pick up edits made in a text editor (only for dreams with no unsaved changes here).
async function poll() {
	if (!S.fs || S.test || document.hidden || S.drag || S.gdrag) return;
	try {
		const pics = await pictureFiles();
		if (JSON.stringify(pics) !== S.picSig) {
			await loadPictures(pics);
			refreshAll();
			status('Picked up new or changed pictures.');
		}
		const snd = await soundFiles();
		if (JSON.stringify(snd) !== S.soundSig) { await loadSounds(snd); refreshAll(); }
		const mods = await modelFiles();
		if (JSON.stringify(mods) !== S.modelSig) { await loadModels(mods); refreshAll(); }
		const files = (await S.fs.list('romfs/dreams')).filter(n => /\.txt$/.test(n)).map(n => n.slice(0, -4));
		let changed = false;
		for (const f of files) {
			const d = S.dreams.get(f);
			if (d && (isDirty(d) || d.renamedFrom)) continue;
			const m = await S.fs.modified(dreamPath(f));
			if (!d || m !== d.mtime) {
				const fresh = await loadDream(f);
				S.dreams.set(f, fresh);
				if (S.cur === d) S.cur = fresh;
				changed = true;
			}
		}
		for (const [f, d] of [...S.dreams]) if (!files.includes(f) && !d.isNew && !d.renamedFrom && !isDirty(d)) { S.dreams.delete(f); changed = true; if (S.cur === d) S.cur = null; }
		if (changed) { if (!S.cur) openDream([...S.dreams.keys()][0] || null); else refreshAll(); status('Picked up changes made outside the editor.'); }
	} catch (e) { /* folder went away; try again later */ }
}

// ---------------------------------------------------------------------------------------------------------------------
// Refreshing the page
// ---------------------------------------------------------------------------------------------------------------------
function refreshMapOnly() { drawMap(); }

function refreshAll() {
	const d = S.cur;
	if (d) d.problems = checkDream(d);
	const sel = $('dreamSelect');
	sel.textContent = '';
	for (const o of [...S.dreams.values()].sort((a, b) => a.file.localeCompare(b.file))) {
		const n = checkDream(o).filter(p => !p.dismissed).length;
		sel.append(el('option', { value: o.file, selected: o === d,
			text: `${o.file} - ${o.set.name}${isDirty(o) ? '  *' : ''}${n ? `  (${n} problem${n > 1 ? 's' : ''})` : ''}` }));
	}
	const dirty = anyDirty();
	$('saveState').textContent = dirty ? 'unsaved changes' : S.fs ? 'all saved' : '';
	$('saveState').className = dirty ? 'dirty' : '';
	$('saveBtn').disabled = !dirty;
	$('undoBtn').disabled = !d || !d.undo.length;
	$('redoBtn').disabled = !d || !d.redo.length;
	for (const id of ['dupBtn', 'renameBtn', 'deleteBtn']) $(id).disabled = !d;
	$('newBtn').disabled = !S.fs;
	document.title = `${d ? d.file + (isDirty(d) ? '*' : '') + ' - ' : ''}Dream Maker`;
	if (S.view === 'models') { MM.refresh(); return; }
	if (d && S.placeSel >= d.places.length) S.placeSel = -1;
	if (d && S.thingSel && !thingOf(d, S.thingSel)) S.thingSel = null;
	drawPalette();
	drawTileEditor();
	drawThingsPane();
	drawSettings();
	drawProblems();
	if (S.view === 'map') drawMap(); else drawGraph();
}

function setView(v) {
	S.view = v;
	$('tabMap').classList.toggle('on', v === 'map');
	$('tabGraph').classList.toggle('on', v === 'graph');
	$('tabModels').classList.toggle('on', v === 'models');
	$('mapTools').style.display = v === 'map' ? '' : 'none';
	$('mapWrap').style.display = v === 'map' ? '' : 'none';
	$('graphWrap').style.display = v === 'graph' ? 'block' : 'none';
	$('modelWrap').style.display = v === 'models' ? 'flex' : 'none';
	// The side panels: the dream's (tiles or things, settings) or the model's (its boxes, about it).
	$('dreamLeft').style.display = $('dreamRight').style.display = v === 'models' ? 'none' : '';
	$('modelLeft').style.display = $('modelRight').style.display = v === 'models' ? '' : 'none';
	if (typeof DV !== 'undefined') { $('viewWrap').style.display = v === 'map' && DV.on() ? '' : 'none'; DV.start(); }
	MM.shown(v === 'models');
	refreshAll();
}

// The left panel: painting tiles, or placing things.
function setMode(m) {
	S.mode = m;
	$('modeTiles').classList.toggle('on', m === 'tiles');
	$('modeThings').classList.toggle('on', m === 'things');
	$('tilesPane').style.display = m === 'tiles' ? '' : 'none';
	$('thingsPane').style.display = m === 'things' ? '' : 'none';
	$('map').style.cursor = m === 'things' ? 'pointer' : '';
	if (m === 'things') status('Things: click the map to put the picked thing there (Shift = finer), drag one to move it, right-click one to take it away.');
}

function setTool(t) {
	S.tool = t;
	for (const b of document.querySelectorAll('[data-tool]')) b.classList.toggle('on', b.dataset.tool === t);
}

// ---------------------------------------------------------------------------------------------------------------------
// Start-up
// ---------------------------------------------------------------------------------------------------------------------
function init() {
	$('openBtn').onclick = async () => {
		if (!window.showDirectoryPicker) { alert('This browser can\'t open folders. Use Chrome or Edge.'); return; }
		if (anyDirty() && !confirm('You have unsaved changes. Open another folder anyway?')) return;
		try { await openFolder(await showDirectoryPicker({ id: 'ijhh', mode: 'readwrite' })); } catch (e) { if (e.name !== 'AbortError') alert(e.message); }
	};
	$('dreamSelect').onchange = e => openDream(e.target.value);
	$('newBtn').onclick = newDream;
	$('dupBtn').onclick = duplicateDream;
	$('renameBtn').onclick = renameDream;
	$('deleteBtn').onclick = deleteDream;
	$('saveBtn').onclick = saveAll;
	$('undoBtn').onclick = undo;
	$('redoBtn').onclick = redo;
	$('newTileBtn').onclick = () => newTile(null);
	$('tabMap').onclick = () => setView('map');
	$('tabGraph').onclick = () => setView('graph');
	$('tabModels').onclick = () => setView('models');
	$('modeTiles').onclick = () => { setMode('tiles'); refreshAll(); };
	$('modeThings').onclick = () => { setMode('things'); refreshAll(); };
	$('newThingBtn').onclick = () => newThing(null);
	MM.init();
	$('zoomIn').onclick = () => setZoom(S.zoom + 2);
	$('zoomOut').onclick = () => setZoom(S.zoom - 2);
	for (const b of document.querySelectorAll('[data-tool]')) b.onclick = () => setTool(b.dataset.tool);
	for (const c of document.querySelectorAll('[data-layer]')) c.onchange = () => { S.layers[c.dataset.layer] = c.checked; drawMap(); };
	for (const b of document.querySelectorAll('[data-resize]')) b.onclick = () => S.cur && resizeMap(b.dataset.resize);
	window.addEventListener('resize', () => { if (S.view === 'graph') drawGraph(); });
	window.addEventListener('beforeunload', e => { if (anyDirty()) { e.preventDefault(); e.returnValue = ''; } });
	window.addEventListener('keydown', e => {
		const typing = /INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName);
		// Ctrl+S while typing in a box: finish that edit first (its change event only fires when the box loses focus),
		// or the save would miss it.
		if (e.ctrlKey && e.key.toLowerCase() === 's') {
			e.preventDefault();
			const box = document.activeElement;
			if (typing) {   // the edit re-draws the panel, so the old box is gone and its blur can't apply it twice
				box.dispatchEvent(new Event('change', { bubbles: true }));
				if (box.isConnected) box.blur();
			}
			saveAll();
			return;
		}
		if (typing) return;
		if (e.ctrlKey && e.key.toLowerCase() === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); return; }
		if (e.ctrlKey && e.key.toLowerCase() === 'y') { e.preventDefault(); redo(); return; }
		if (S.view === 'models') { MM.key(e); return; }
		if ((e.key === 'Delete' || e.key === 'Backspace') && S.mode === 'things' && S.cur && S.cur.places[S.placeSel]) { e.preventDefault(); removePlace(S.placeSel); return; }
		if (e.ctrlKey || e.altKey) return;
		// Things: R turns the picked copy 45 degrees to the right, Shift+R to the left (the user asked for an easy way to turn).
		if (e.key.toLowerCase() === 'r' && S.mode === 'things' && S.cur && S.cur.places[S.placeSel]) {
			const by = e.shiftKey ? 315 : 45;
			editPlace(q => { q.turn = (q.turn + by) % 360; });
			return;
		}
		const tools = { b: 'brush', r: 'rect', f: 'fill', i: 'pick' };
		if (tools[e.key]) setTool(tools[e.key]);
		else if (e.key === '+' || e.key === '=') setZoom(S.zoom + 2);
		else if (e.key === '-') setZoom(S.zoom - 2);
	});
	initMapMouse();
	initGraphMouse();
	if (typeof DV !== 'undefined') DV.init();
	setInterval(poll, 1500);
	refreshAll();

	if (S.test) {                       // tests: files in memory; ?dream=&view=&sel=
		S.fs = memoryProvider(window.DM_FILES);
		loadAll().then(() => {
			const q = new URLSearchParams(location.search);
			if (q.get('sel')) { S.sel = S.brush = q.get('sel'); }
			if (q.get('layers')) for (const l of q.get('layers').split(',')) S.layers[l] = true;
			setView(q.get('view') === 'graph' ? 'graph' : 'map');
			document.title = 'ready';
		});
		return;
	}
	idb.get('dir').then(async dir => {
		if (!dir) return;
		if (await dir.queryPermission({ mode: 'readwrite' }) === 'granted') { openFolder(dir); return; }
		$('reopenRow').style.display = '';
		$('reopenBtn').textContent = `Open "${dir.name}" again`;
		$('reopenBtn').onclick = async () => { if (await dir.requestPermission({ mode: 'readwrite' }) === 'granted') openFolder(dir); };
	}).catch(() => {});
}

window.DM = { parseDream, serializeDream, checkDream, lightGrid, importSound, loadSounds, floorSteps, newDreamText, S, refreshAll, resizeMap, openDream, renameDream, saveAll, undo,
              importPicture, globalProblems, graphData, setZoom, setMode, setView, newThing, thingSize, drawModelIcon, loadModels, drawMap, drawTop };
init();
