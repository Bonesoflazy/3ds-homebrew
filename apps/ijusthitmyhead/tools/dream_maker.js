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

const LIM = { W: 64, H: 64, TILES: 64, LINKS: 8, OBJECTS: 256, SPAWNS: 32, DREAMS: 64, FILE: 23, NAME: 47, MOOD: 10,
              FRAMES: 8, CAPTIONS: 16, CAPTION: 47, CAPTION_SPOTS: 32, FX_CELLS: 128,
              CHATS: 16, CHAT: 399, CHAT_NAME: 23, CHAT_SPOTS: 32,   // game.h MAX_CHATS, CHAT_LEN - 1, ...
              SOUND: 31, STEPS: 95 };   // game.h SOUND_NAME_LEN - 1, STEPS_LEN - 1
// Link names that are not dreams (main.c pick_link): "any" picks another dream, "wake" ends the night. Also reserved
// as file names. Values are how the editor shows them.
const SPECIAL_LINKS = { any: 'any other dream', wake: 'wake up' };
// Does the tile itself move or fade (wall_bob ... wall_fade)? The game draws each such cell on its own.
const tileHasFx = t => !!(t.wall_bob || t.wall_hover || t.wall_pulse || t.wall_shy || t.wall_fade);
const PIC = { MAX: 128, NAME: 31, SHEET: 1024 };   // render.c MAX_TEX / TEX_NAME_LEN - 1; tex3ds's largest atlas
const DIRS = ['north', 'east', 'south', 'west'];
const SETTINGS = ['name', 'sky', 'sky_top', 'sky_picture', 'fog', 'light', 'darkness', 'lamp_colour', 'music', 'ambient', 'breathe', 'facing', 'mood', 'edges'];
// sky_top, sky_picture ({ pic, n }), darkness, lamp_colour, music and ambient ({ name, vol }) and breathe ([how much,
// seconds]) are optional: null = not in the file (a line set back to null is deleted on save).
const defaultSettings = () => ({ name: 'Somewhere', sky: '3A2550', sky_top: null, sky_picture: null, light: 'FFFFFF', fog: [4, 14],
	darkness: null, lamp_colour: null, music: null, ambient: null, breathe: null, facing: 'north', mood: [0, 0], edges: 'solid' });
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
	return { ch, height: 0, top: null, side: null, ceiling: null, object: null, size: 1, ghost: false, links: [], spawn: false, start: false,
	         frames: [], objFrames: [], fps: 4, scroll: null, bob: 0, hover: 0, pulse: 0, shy: 0, caption_range: 0,
	         wall_bob: 0, wall_hover: 0, wall_pulse: 0, wall_shy: 0, wall_fade: null,   // wall_fade: [how much, seconds]
	         glow: 0, steps: '',   // steps: its own footsteps ("a,b" or "none"; '' = by the floor's picture)
	         caption: null, capLine: -1, capComment: '', capDirty: false,
	         chat: null, chatLine: -1, chatComment: '', chatDirty: false,   // chat: the pages, '|' between them
	         chat_range: 0, chat_auto: false, chat_name: '',               // chat_name as written (_ for spaces)
	         comment: '', extra: [], line: -1, dirty: false };
}

// pics: a Set of picture names (gfx/textures + gfx/objects), or null to skip picture checks.
function parseDream(file, text, pics) {
	const d = { file, bom: false, eol: '\n', finalNewline: false, lines: [], set: defaultSettings(), setLine: {}, setDirty: {},
	            tiles: [], grid: [], w: 0, h: 0, mapLine: -1, endLine: -1, hasMap: false, warnings: [], deletedLines: [],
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
	d.spawnCells = spawns;
	d.startCells = starts;
	return d;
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
			for (const s of v.split(',')) {
				if (!s) continue;
				if (list.length >= LIM.FRAMES) { w(`${tok}: more than ${LIM.FRAMES} pictures`); break; }
				if (pics && !pics.has(s)) w(`no picture "${s}"`); else list.push(s);
			}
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
	if (t.ceiling && t.ceiling.h < t.height + 0.5)
		w(`tile '${ch}' ceiling ${t.ceiling.h} is too low: a ceiling goes at least 0.5 above the tile's own height (${t.height})`);
	if (t.size <= 0) { w('size must be above 0'); t.size = 1; }
	if (t.fps <= 0) { w('fps must be above 0'); t.fps = 4; }
	if (t.pulse < 0 || t.pulse > 1) { w('pulse must be 0 to 1'); t.pulse = 0; }
	if (t.shy < 0) { w('shy must be 0 or more'); t.shy = 0; }
	if (t.caption_range < 0) { w('caption_range must be 0 or more'); t.caption_range = 0; }
	if (t.chat_range < 0) { w('chat_range must be 0 or more'); t.chat_range = 0; }
	if ((t.bob || t.hover || t.pulse || t.shy || t.objFrames.length) && !t.object) w(`tile '${ch}' has bob/hover/pulse/shy/object_frames but no object`);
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
	if (key === 'darkness') return fmt(v);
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
	if (t.object) {
		parts.push(`object ${t.object}`);
		if (t.size !== 1) parts.push(`size ${fmt(t.size)}`);
		if (t.ghost) parts.push('ghost');
		if (t.objFrames.length) parts.push(`object_frames ${t.objFrames.join(',')}`);
		for (const k of ['bob', 'hover', 'pulse', 'shy']) if (t[k]) parts.push(`${k} ${fmt(t[k])}`);
	}
	if (t.fps !== 4 && (frames.length || t.objFrames.length)) parts.push(`fps ${fmt(t.fps)}`);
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
	const newSet = [];
	for (const key of SETTINGS) {
		if (!d.setDirty[key]) continue;
		if (d.set[key] === null) { if (d.setLine[key] !== undefined) repl.set(d.setLine[key], null); continue; }
		const val = formatSetting(key, d.set[key]);
		if (d.setLine[key] !== undefined) repl.set(d.setLine[key], replaceValue(d.lines[d.setLine[key]], val));
		else newSet.push(`${key.padEnd(6)} = ${val}`);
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
	for (const i of d.deletedLines) repl.set(i, null);

	const appendEnd = [];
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
	async function folder(parts) { let d = dir; for (const p of parts) d = await d.getDirectoryHandle(p); return d; }
	async function handle(path, create) {
		const parts = path.split('/');
		return (await folder(parts.slice(0, -1))).getFileHandle(parts[parts.length - 1], { create: !!create });
	}
	return {
		name: dir.name,
		async list(path) { const out = []; for await (const [name, h] of (await folder(path.split('/'))).entries()) if (h.kind === 'file') out.push(name); return out.sort(); },
		async readText(p) { return (await (await handle(p)).getFile()).text(); },
		async modified(p) { return (await (await handle(p)).getFile()).lastModified; },
		async imageURL(p) { return URL.createObjectURL(await (await handle(p)).getFile()); },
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
	zoom: 22,
	layers: { sides: true, objects: true, roofs: true, light: true, letters: false, heights: false, grid: true },
	hover: null, drag: null,
	gameTxt: null, gameMtime: 0, firstDream: 'garden', firstDirty: false,
	sounds: null,             // { music, ambient, steps }: Maps of sound name -> 'ogg' or 'wav' in romfs/audio/<folder>
	soundSig: '', stepRules: new Map(),   // steps.txt: picture (or "default") -> "sound, sound"
	preview: null,            // { id, audio } while a sound plays here
	gpos: JSON.parse(localStorage.getItem('ijhh-dm-graph') || '{}'),
	graphHits: null, gdrag: null,
};
const $ = id => document.getElementById(id);
const picSet = () => new Set(S.pics.keys());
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
				else S.pics.set(name, { img, w: img.naturalWidth, h: img.naturalHeight, folder });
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

async function loadDream(file) {
	const p = dreamPath(file);
	const d = parseDream(file, await S.fs.readText(p), picSet());
	d.mtime = await S.fs.modified(p);
	return d;
}

async function loadAll() {
	await loadPictures();
	await loadSounds();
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
	const out = p.warnings.map(w => ({ msg: (w.line > 0 ? `line ${w.line}: ` : '') + w.msg, ch: w.ch, cellCh: w.cellCh }));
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
	return out;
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
		if (p.w > PIC.SHEET || p.h > PIC.SHEET) out.push({ msg: `${file} is bigger than ${PIC.SHEET}x${PIC.SHEET}, the largest the 3DS can use`, bad: true });
		area += p.w * p.h;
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
	S.pics.set(name, { img, w, h, folder });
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
const snapshot = d => JSON.stringify({ set: d.set, setDirty: d.setDirty, tiles: d.tiles, grid: d.grid, deleted: d.deletedLines });
function pushUndo() {
	const d = S.cur;
	d.undo.push(snapshot(d));
	if (d.undo.length > 300) d.undo.shift();
	d.redo = [];
}
function restore(d, snap) {
	const o = JSON.parse(snap);
	Object.assign(d, { set: o.set, setDirty: o.setDirty, tiles: o.tiles, grid: o.grid, deletedLines: o.deleted });
	d.h = d.grid.length;
	d.w = d.h ? d.grid[0].length : 0;
}
function undo() { const d = S.cur; if (!d || !d.undo.length) return; d.redo.push(snapshot(d)); restore(d, d.undo.pop()); if (S.sel && !tileOf(d, S.sel)) S.sel = null; refreshAll(); }
function redo() { const d = S.cur; if (!d || !d.redo.length) return; d.undo.push(snapshot(d)); restore(d, d.redo.pop()); refreshAll(); }

const isDirty = d => d.isNew || !!d.renamedFrom || serializeDream(d) !== d.savedText;
const anyDirty = () => S.firstDirty || [...S.dreams.values()].some(isDirty);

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
	if (!fit) { g.drawImage(p.img, x, y, w, h); return true; }   // floors: the whole picture on one tile, like the game
	const s = Math.min(w / p.w, h / p.h);
	g.drawImage(p.img, x + (w - p.w * s) / 2, y + (h - p.h * s) / 2, p.w * s, p.h * s);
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

	// The selected kind's cells, the rectangle being dragged, the cursor.
	if (S.flash && S.flash.until > performance.now()) {
		g.strokeStyle = '#ffd85a'; g.lineWidth = 2;
		for (let z = 0; z < d.h; z++) for (let x = 0; x < d.w; x++) if (d.grid[z][x] === S.flash.ch) g.strokeRect(x * cs + 1, z * cs + 1, cs - 2, cs - 2);
	}
	if (S.drag && S.drag.tool === 'rect') {
		const [x0, x1] = [S.drag.x0, S.drag.x1].sort((a, b) => a - b), [z0, z1] = [S.drag.z0, S.drag.z1].sort((a, b) => a - b);
		g.strokeStyle = '#ff6a8a'; g.lineWidth = 2;
		g.strokeRect(x0 * cs + 1, z0 * cs + 1, (x1 - x0 + 1) * cs - 2, (z1 - z0 + 1) * cs - 2);
	}
	if (S.hover) { g.strokeStyle = 'rgba(255,255,255,0.8)'; g.lineWidth = 1; g.strokeRect(S.hover.x * cs + 0.5, S.hover.z * cs + 0.5, cs - 1, cs - 1); }
	$('zoomLabel').textContent = `${cs}px`;
	$('sizeLabel').textContent = `${d.w} x ${d.h} tiles (max ${LIM.W} x ${LIM.H})`;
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
		const c = cellAt(e);
		if (S.drag && c) {
			if (S.drag.tool === 'brush') { paintLine(S.drag.last, c, S.brush); S.drag.last = c; }
			S.drag.x1 = c.x; S.drag.z1 = c.z;
		}
		const same = c && S.hover && c.x === S.hover.x && c.z === S.hover.z;
		if (!same || S.drag) {
			S.hover = c;
			if (c) status(hoverText(c));
			drawMap();
		}
	});
	window.addEventListener('mouseup', () => {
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
	cv.addEventListener('mouseleave', () => { S.hover = null; drawMap(); });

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
	const probs = new Set((d.problems || []).filter(p => p.ch).map(p => p.ch));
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
			grid.append(opt(n, `${n} ${p.w}x${p.h}`));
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
	} else if (moveMode === 'scroll') {
		box.append(row('Right', numInput(t.scroll[0], 0.05, v => editTile(x => { x.scroll = [v, x.scroll[1]]; })), el('span', { class: 'hint', text: 'tiles a second' })));
		box.append(row('Down', numInput(t.scroll[1], 0.05, v => editTile(x => { x.scroll = [x.scroll[0], v]; })), el('span', { class: 'hint', text: 'tiles a second' })));
		box.append(el('div', { class: 'hint', text: 'Tiles a second; negative goes the other way. On a floor, right = east and down = south. The top picture must be from gfx\\textures with sides of 8, 16, 32... pixels. The sides slide too if they use the same picture.' }));
	}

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
	if (t.object) {
		const p = S.pics.get(t.object);
		const tall = p ? fmt(p.h / 32 * t.size) : '?';
		box.append(row('Size', numInput(t.size, 0.05, v => { if (v > 0) editTile(x => { x.size = v; }); }, { min: 0.05 }),
			el('span', { class: 'hint', text: `${tall} tiles tall` })));
		box.append(row('', el('label', {}, el('input', { type: 'checkbox', checked: t.ghost, onchange: e => editTile(x => { x.ghost = e.target.checked; }) }),
			' ghost (you walk through it)')));
		box.append(row('Frames', framesChips(t, 'objFrames', 'objects')));
		if (t.objFrames.length) box.append(row('Speed', numInput(t.fps, 1, v => { if (v > 0) editTile(x => { x.fps = v; }); }, { min: 0.5 }), el('span', { class: 'hint', text: 'pictures a second' })));
		const num = (key, step, ok) => numInput(t[key], step, v => { if (ok(v)) editTile(x => { x[key] = v; }); else drawTileEditor(); }, { min: 0, title: key, "data-key": key });
		box.append(row('Bob', num('bob', 0.05, v => v >= 0), el('span', { class: 'hint', text: 'up and down' })));
		box.append(row('Hover', num('hover', 0.25, () => true), el('span', { class: 'hint', text: 'floats this high' })));
		box.append(row('Pulse', num('pulse', 0.05, v => v >= 0 && v <= 1), el('span', { class: 'hint', text: 'grows, shrinks' })));
		box.append(row('Shy', num('shy', 0.25, v => v >= 0), el('span', { class: 'hint', text: 'vanishes this close' })));
		box.append(el('div', { class: 'hint', text: 'Frames: the object takes turns with these pictures. Sizes are in tiles; 0 = off. A shy object can be walked through.' }));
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
	if (!all.length) { ul.append(el('li', { class: 'ok', text: 'None. The game will load this dream without complaints.' })); return; }
	for (const p of all) {
		ul.append(el('li', { class: p.bad ? 'bad' : '', text: p.msg, title: p.ch ? 'Click to select that tile kind' : p.cellCh ? 'Click to show those cells' : '',
			onclick: () => {
				if (p.ch && tileOf(S.cur, p.ch)) { S.sel = S.brush = p.ch; refreshAll(); }
				const ch = p.cellCh || p.ch;
				if (ch) { S.flash = { ch, until: performance.now() + 1500 }; drawMap(); setTimeout(drawMap, 1600); }
			} }));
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
		for (const t of d.tiles)
			for (const l of t.links) {
				const to = SPECIAL_LINKS[l] ? '*' + l : l;
				if (SPECIAL_LINKS[l]) nodes.set(to, nodes.get(to) || { id: to, kind: l });
				else if (!S.dreams.has(l) && !nodes.has('?' + l)) nodes.set('?' + l, { id: '?' + l, kind: 'missing', name: l, src: d.file });
				const id = S.dreams.has(l) || SPECIAL_LINKS[l] ? to : '?' + l;
				const key = d.file + '>' + id;
				if (!edges.has(key)) edges.set(key, { from: d.file, to: id, labels: [] });
				const e = edges.get(key);
				if (!e.labels.some(x => x.ch === t.ch)) e.labels.push({ ch: t.ch, text: linkLabel(t) });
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
			hits.labels.push({ x: lx - w / 2, y: y - 8, w, h: 16, from: e.from, ch: l.ch });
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
	const at = e => { const r = cv.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
	cv.addEventListener('mousedown', e => {
		if (!S.graphHits) return;
		const [x, y] = at(e);
		const lab = S.graphHits.labels.find(l => x >= l.x && x <= l.x + l.w && y >= l.y && y <= l.y + l.h);
		if (lab) { openDream(lab.from); S.sel = S.brush = lab.ch; setView('map'); return; }
		const n = [...S.graphHits.nodes].reverse().find(n => Math.abs(x - n.x) <= n.w / 2 && Math.abs(y - n.y) <= n.h / 2);
		if (n) S.gdrag = { n, dx: x - n.x, dy: y - n.y, moved: false };
	});
	window.addEventListener('mousemove', e => {
		if (!S.gdrag) return;
		const [x, y] = at(e), W = cv.clientWidth, H = cv.clientHeight;
		S.gpos[S.gdrag.n.id] = { x: Math.min(Math.max(x - S.gdrag.dx, 20), W - 20) / W, y: Math.min(Math.max(y - S.gdrag.dy, 20), H - 20) / H };
		S.gdrag.moved = true;
		drawGraph();
	});
	window.addEventListener('mouseup', () => {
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
		for (const t of o.tiles)
			if (t.links.includes(old)) { t.links = t.links.map(l => l === old ? file : l); t.dirty = true; changed++; }
	if (S.firstDream === old) { S.firstDream = file; S.firstDirty = true; }
	if (S.gpos[old]) { S.gpos[file] = S.gpos[old]; delete S.gpos[old]; localStorage.setItem('ijhh-dm-graph', JSON.stringify(S.gpos)); }
	refreshAll();
	status(`Renamed to "${file}"${changed ? `; updated ${changed} link line${changed > 1 ? 's' : ''}` : ''}. Save to write it.`);
}

async function deleteDream() {
	const d = S.cur;
	if (!d) return;
	const linking = [...S.dreams.values()].filter(o => o !== d && o.tiles.some(t => t.links.includes(d.file))).map(o => o.file);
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
		const n = checkDream(o).length;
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
	drawPalette();
	drawTileEditor();
	drawSettings();
	drawProblems();
	if (S.view === 'map') drawMap(); else drawGraph();
}

function setView(v) {
	S.view = v;
	$('tabMap').classList.toggle('on', v === 'map');
	$('tabGraph').classList.toggle('on', v === 'graph');
	$('mapTools').style.display = v === 'map' ? '' : 'none';
	$('mapWrap').style.display = v === 'map' ? '' : 'none';
	$('graphWrap').style.display = v === 'graph' ? 'block' : 'none';
	refreshAll();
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
		if (e.ctrlKey || e.altKey) return;
		const tools = { b: 'brush', r: 'rect', f: 'fill', i: 'pick' };
		if (tools[e.key]) setTool(tools[e.key]);
		else if (e.key === '+' || e.key === '=') setZoom(S.zoom + 2);
		else if (e.key === '-') setZoom(S.zoom - 2);
	});
	initMapMouse();
	initGraphMouse();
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
              importPicture, globalProblems, graphData, setZoom };
init();
