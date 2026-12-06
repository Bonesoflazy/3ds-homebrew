// Meadowvale cutscene viewer. Plays the scripts in romfs/cutscenes.txt the way the game does, on both screens, so
// cutscenes can be written and checked without waiting for a festival on the 3DS.
//
// What it reads (and never writes): the world map, tiles and villagers through project.js (shared with the map
// editor); festivals.txt (where everyone stands, props, times); items.txt (item names); ui_colors.txt; the
// sprite sheets; and the numbers that matter from the source (text speed, walk speed, backdrop layout...).
//
// The cutscene runner below is a copy of play.c's (cutscene_update, dialogue, draw_effects, backdrop_*), frame for
// frame at 60 frames a second. If you change how cutscenes run or draw in play.c, change it here too.
'use strict';

const CV = (() => {

const { need, parseProject, dirProvider, idb, loadImage } = MVP;
const $ = id => document.getElementById(id);

const WHO_PLAYER = -1, WHO_NARRATOR = -2, WHO_CAMERA_PLAYER = -3;
const DIR_DOWN = 0, DIR_LEFT = 1, DIR_RIGHT = 2, DIR_UP = 3;
const DIR_NAMES = { down: DIR_DOWN, left: DIR_LEFT, right: DIR_RIGHT, up: DIR_UP };
const FX = { none: 0, confetti: 1, sparkle: 2 };
const BD = { none: 0, earthrise: 1, eclipse: 2 };
const FONT = '"Segoe UI", Arial, sans-serif', FONT_PX = 24, LINE_PX = 30;   // the 3DS system font at scale 1, roughly

// ================================================================================================
// Reading the game
// ================================================================================================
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

async function readGame(fs) {
	need(await fs.exists('romfs/cutscenes.txt'), `"${fs.name}" isn't the meadowvale folder (no romfs/cutscenes.txt). Choose apps\\meadowvale.`);
	const txt = {};
	for (const [k, p] of Object.entries({
		gameH: 'source/game.h', mapC: 'source/map.c', npcsC: 'source/npcs.c', playC: 'source/play.c', gfxC: 'source/gfx.c',
		cutscenes: 'romfs/cutscenes.txt', festivals: 'romfs/festivals.txt', items: 'romfs/items.txt', uiColors: 'romfs/ui_colors.txt',
	})) txt[k] = await fs.readText(p);
	const proj = parseProject({ mapC: txt.mapC, gameH: txt.gameH, npcsC: txt.npcsC, reference: null });
	const num = (src, file, names) => Object.fromEntries(names.map(n => [n, defNum(src, n, file)]));
	const K = {
		...num(txt.gameH, 'game.h', ['TILE', 'SCALE', 'TOP_W', 'TOP_H', 'BOT_W', 'PLAYER_SHEET']),
		...num(txt.playC, 'play.c', ['TEXT_SPEED', 'BOX_TEXT_SCALE', 'BOX_TEXT_WIDTH', 'STEP_DIST', 'CS_WALK_SPEED', 'BD_BOTTOM_X', 'BD_MOON_X', 'BD_MOON_Y',
		                             'BD_SUN_X', 'BD_SUN_Y', 'BD_EARTH_R', 'BD_SUN_R', 'BD_HOLD']),
		...num(txt.gfxC, 'gfx.c', ['GLOW_R', 'GLOW_G', 'GLOW_B', 'GLOW_A', 'NIGHT_R', 'NIGHT_G', 'NIGHT_B', 'NIGHT_A', 'UI_CELL', 'UI_CORNER', 'UI_SCALE']),
	};
	// Earth's path in the Earthrise backdrop: play.c bd_path
	const pm = txt.playC.match(/bd_path\[3\]\[2\]\s*=\s*\{([^;]*)\};/);
	need(pm, "play.c: can't find bd_path");
	const tok = pm[1].match(/-?[\d.]+f?|BD_\w+/g).map(t => /^BD_/.test(t) ? K[t] : parseFloat(t));
	need(tok.length === 6 && tok.every(v => typeof v === 'number' && !isNaN(v)), 'play.c: bd_path looks wrong');
	K.bdPath = [[tok[0], tok[1]], [tok[2], tok[3]], [tok[4], tok[5]]];
	// Where each picture sits in cutscene.png: gfx.c grid_cell(cutscene_sheet, x, y, w, h, &cs_sub[CSI_...])
	const csImg = {};
	for (const m of txt.gfxC.matchAll(/grid_cell\(\s*cutscene_sheet\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*&cs_sub\[(CSI_\w+)\]/g))
		csImg[m[5]] = { x: +m[1], y: +m[2], w: +m[3], h: +m[4] };
	need(csImg.CSI_MOON && csImg.CSI_EARTH && csImg.CSI_SUN, "gfx.c: can't find where the cutscene pictures are");
	// Text colours
	const col = { box_text: [34, 28, 40, 255], name_text: [34, 28, 40, 255], bottom_bg: [36, 40, 56, 255], hud_dim: [170, 190, 170, 255] };
	for (const raw of txt.uiColors.split(/\r?\n/)) {
		const m = raw.replace(/#.*/, '').match(/^\s*([a-z_]+)\s*=\s*(\d+)\s+(\d+)\s+(\d+)(?:\s+(\d+))?/);
		if (m) col[m[1]] = [+m[2], +m[3], +m[4], m[5] === undefined ? 255 : +m[5]];
	}
	const itemNames = new Map(parseIni(txt.items).map(s => [s.key, iniOne(s, 'name', s.key)]));
	const npcs = proj.npcs;
	const cs = parseCutscenes(txt.cutscenes, npcs);
	const img = {};
	for (const [k, p] of Object.entries({ tiles: 'gfx/tiles.png', chars: 'gfx/chars.png', ui: 'gfx/ui.png', cutscene: 'gfx/cutscene.png' }))
		img[k] = await loadImage(await fs.imageURL(p));
	return { proj, K, csImg, col, itemNames, npcs, festivals: parseFestivals(txt.festivals, npcs), scripts: cs.scripts, parseWarnings: cs.warnings, img };
}

// ================================================================================================
// Example values for the {variables}, matching the cutscene picked (the game fills these in at the finale)
// ================================================================================================
function festivalOf(G, name) { return G.festivals.find(f => f.key.toLowerCase() === name.split('.')[0].toLowerCase()) || null; }

function exampleVars(G, scene) {
	const f = festivalOf(G, scene.name);
	const result = (scene.name.split('.')[2] || '').toLowerCase();
	const rival = f && f.rivals.length ? (G.npcs[npcIndex(G.npcs, f.rivals[0])] || {}).name || 'Tobin' : 'Tobin';
	const v = {
		festival: f ? f.name : 'Festival', host: f && f.host >= 0 ? G.npcs[f.host].name : 'Tobin',
		opens: formatClock(f ? f.opens : 540), finale: formatClock(f ? f.finale : 900),
		item: f && f.huntItem ? G.itemNames.get(f.huntItem) || f.huntItem : 'Star-shard', total: String(f ? f.huntCount : 10),
		entry: 'Starroot', score: '6', best: '6', winner: 'you', place: '1st', prize: String(f ? f.prize[0] || 0 : 0),
	};
	if (result === 'place') Object.assign(v, { score: '5', best: '7', winner: rival, place: '2nd', prize: String(f ? f.prize[1] || 0 : 0) });
	if (result === 'lose')  Object.assign(v, { score: '1', best: '7', winner: rival, place: '4th', prize: '0' });
	if (result === 'none')  Object.assign(v, { score: '0', best: '7', winner: rival, place: 'no', prize: '0' });
	if (!result && f && f.activity !== 'none') Object.assign(v, { score: '4', best: '7', winner: rival, place: '3rd', prize: String(f.prize[2] || 0) });
	if (f && f.activity === 'campaign') {
		const g = f.votes[0] || 0, t = f.votes[1] || 0;
		v.gerald_votes = String(g + (result === 'gerald')); v.tobin_votes = String(t + (result === 'tobin'));
	}
	return v;
}

// talk_expand from content.c: {a|b|c} picks one at random, {name} is a variable, anything else stays as typed
function expand(s, vars) {
	let out = '', i = 0;
	while (i < s.length) {
		const close = s[i] === '{' ? s.indexOf('}', i) : -1;
		if (close < 0) { out += s[i++]; continue; }
		const inner = s.slice(i + 1, close);
		let rep = null;
		if (inner.includes('|')) { const o = inner.split('|'); rep = o[Math.floor(Math.random() * o.length)]; }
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
const measureCtx = document.createElement('canvas').getContext('2d');
function textWidth(s, scale) { measureCtx.font = `${FONT_PX * scale}px ${FONT}`; return measureCtx.measureText(s).width; }
// wrap_text from play.c: words go on the line until it would be wider than width
function wrap(s, scale, width) {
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

// ================================================================================================
// Running a cutscene (play.c's cutscene_update, frame for frame)
// ================================================================================================
// Where you stand when a cutscene starts: in front of the host (scripts usually place you anyway)
function startSpot(f) {
	const hs = f && f.host >= 0 ? f.spots.get(f.host) : null;
	return hs ? { x: hs.x, y: hs.y + 3 } : { x: 32, y: 35 };
}

function startSim(G, scene, vars) {
	const K = G.K, T = K.TILE;
	const f = festivalOf(G, scene.name);
	const actors = [];
	const ps = startSpot(f);
	actors.push({ x: ps.x * T, y: ps.y * T, facing: DIR_UP, sheet: K.PLAYER_SHEET, moving: false, walkDist: 0 });
	G.npcs.forEach((n, i) => {
		const sp = f && f.spots.get(i);   // villagers with no spot at this festival stay at home
		actors.push({ x: (sp ? sp.x : n.x) * T, y: (sp ? sp.y : n.y) * T, facing: n.dir, sheet: n.sheet, moving: false, walkDist: 0 });
	});
	const p = actors[0];
	return {
		G, f, scene, vars, cmds: scene.cmds, pc: 0, wait: 0, walkWait: -1, fade: 0, fadeTo: 0,
		camFixed: false, camX: p.x + 8, camY: p.y + 8, camTx: 0, camTy: 0, active: true,
		actors, walkers: actors.map(() => ({ on: false, x: 0, y: 0 })), dlg: null,
		fx: { kind: 0, frames: 0, total: 0 }, bd: { on: false, p: 0, target: 0, frames: 0 },
		frame: 0, minutes: f ? f.finale : 22 * 60, readFrames: 0,
	};
}
const actorOf = (s, who) => who === WHO_PLAYER ? s.actors[0] : who >= 0 && who + 1 < s.actors.length ? s.actors[who + 1] : null;

function faceToward(a, dx, dy) {
	if (Math.abs(dx) > Math.abs(dy)) a.facing = dx < 0 ? DIR_LEFT : DIR_RIGHT;
	else a.facing = dy < 0 ? DIR_UP : DIR_DOWN;
}

function openDialogue(s, c) {
	const K = s.G.K;
	const text = wrap(expand(c.text, s.vars), K.BOX_TEXT_SCALE, K.BOX_TEXT_WIDTH);
	s.dlg = { speaker: c.speaker, text, length: text.length, shown: 0, cmd: c };
	s.readFrames = 0;
}

function backdropSet(s, kind) {
	if (kind === BD.none) { s.bd.on = false; return; }
	if (!s.bd.on) { s.bd.p = 0; s.bd.frames = 0; }
	s.bd.on = true;
	s.bd.target = kind === BD.eclipse ? 1 : s.G.K.BD_HOLD;
}
function backdropUpdate(s) {
	const b = s.bd;
	if (!b.on) return;
	b.frames++;
	const d = b.target - b.p;
	if (d > 0) b.p = Math.min(b.target, b.p + Math.min(Math.max(d * 0.02, 0.0004), 0.0016));
}

function endCutscene(s) {
	s.walkers.forEach((w, i) => { if (w.on) { s.actors[i].x = w.x; s.actors[i].y = w.y; w.on = false; } });
	s.actors.forEach(a => a.moving = false);
	backdropSet(s, BD.none);
	s.active = false;
}

// One frame. a = A was pressed this frame.
function step(s, a) {
	const K = s.G.K;
	if (s.fx.frames > 0) s.fx.frames--;
	s.frame++;
	if (!s.active) return;
	s.walkers.forEach((w, i) => {
		if (!w.on) return;
		const ac = s.actors[i], dx = w.x - ac.x, dy = w.y - ac.y;
		if (Math.abs(dx) > 0.01) {
			const m = Math.min(K.CS_WALK_SPEED, Math.abs(dx));
			ac.x += dx > 0 ? m : -m; ac.facing = dx > 0 ? DIR_RIGHT : DIR_LEFT; ac.walkDist += m; ac.moving = true;
		} else if (Math.abs(dy) > 0.01) {
			const m = Math.min(K.CS_WALK_SPEED, Math.abs(dy));
			ac.y += dy > 0 ? m : -m; ac.facing = dy > 0 ? DIR_DOWN : DIR_UP; ac.walkDist += m; ac.moving = true;
		} else { ac.x = w.x; ac.y = w.y; ac.moving = false; w.on = false; }
	});
	backdropUpdate(s);
	if (s.fade < s.fadeTo) s.fade = Math.min(s.fadeTo, s.fade + 1 / 30);
	else if (s.fade > s.fadeTo) s.fade = Math.max(s.fadeTo, s.fade - 1 / 30);
	const p = s.actors[0];
	const ctx = s.camFixed ? s.camTx : p.x + 8, cty = s.camFixed ? s.camTy : p.y + 8;
	if (s.fade >= 0.999) { s.camX = ctx; s.camY = cty; }
	else { s.camX += (ctx - s.camX) * 0.08; s.camY += (cty - s.camY) * 0.08; }

	if (s.dlg) {   // dialogue_update
		const d = s.dlg;
		if (d.shown < d.length) { d.shown += K.TEXT_SPEED; if (a) d.shown = d.length; return; }
		s.readFrames++;
		if (a) s.dlg = null;
		return;
	}
	if (s.wait > 0) { s.wait--; return; }
	if (s.walkWait >= 0 && s.walkers[s.walkWait].on) return;
	s.walkWait = -1;
	if (s.fade !== s.fadeTo) return;

	while (s.pc < s.cmds.length) {
		const c = s.cmds[s.pc++];
		const ac = actorOf(s, c.who), w = c.who === WHO_PLAYER ? 0 : c.who + 1;
		switch (c.op) {
		case 'say': openDialogue(s, c); return;
		case 'wait': s.wait = c.a; return;
		case 'walk':
			if (!ac) break;
			s.walkers[w] = { on: true, x: c.a * K.TILE, y: c.b * K.TILE };
			if (!c.nowait) { s.walkWait = w; return; }
			break;
		case 'place':
			if (!ac) break;
			s.walkers[w].on = false; ac.x = c.a * K.TILE; ac.y = c.b * K.TILE; ac.moving = false;
			break;
		case 'face':
			if (!ac) break;
			if (c.other === -100) ac.facing = c.a;
			else { const b = actorOf(s, c.other); if (b) faceToward(ac, b.x - ac.x, b.y - ac.y); }
			break;
		case 'effect': s.fx = { kind: c.other, total: 0, frames: 0 }; s.fx.total = s.fx.frames = c.other === FX.confetti ? 420 : c.other === FX.sparkle ? 300 : 0; break;
		case 'backdrop': backdropSet(s, c.other); break;
		case 'camera': s.camFixed = c.other !== WHO_CAMERA_PLAYER; s.camTx = c.a * K.TILE + 8; s.camTy = c.b * K.TILE + 8; break;
		case 'fade': s.fadeTo = c.other ? 1 : 0; return;
		}
	}
	endCutscene(s);
}

// How long auto-advance leaves a finished line up: about long enough to read it
const readTime = d => 60 + d.length * 2;

// ================================================================================================
// Drawing (play_draw_top / play_draw_bottom while a cutscene runs)
// ================================================================================================
const scratch = document.createElement('canvas');
// C2D_PlainImageTint: blend the picture towards a colour (alpha kept). blend 0 = untouched.
function drawSprite(ctx, im, sx, sy, sw, sh, dx, dy, scale, tint, alpha) {
	const w = sw * scale, h = sh * scale;
	if (!tint || tint.blend <= 0.001) {
		if (alpha !== undefined) ctx.globalAlpha = alpha;
		ctx.drawImage(im, sx, sy, sw, sh, dx, dy, w, h);
		ctx.globalAlpha = 1;
		return;
	}
	scratch.width = w; scratch.height = h;
	const g = scratch.getContext('2d');
	g.imageSmoothingEnabled = false;
	g.drawImage(im, sx, sy, sw, sh, 0, 0, w, h);
	g.globalCompositeOperation = 'source-atop'; g.globalAlpha = tint.blend; g.fillStyle = css(tint.color);
	g.fillRect(0, 0, w, h);
	ctx.drawImage(scratch, dx, dy);
}
function tile(ctx, G, id, x, y) {
	const cols = Math.floor(G.img.tiles.width / 16);
	ctx.drawImage(G.img.tiles, (id % cols) * 16, Math.floor(id / cols) * 16, 16, 16, x, y, 32, 32);
}
function circle(ctx, x, y, r, rgba) { ctx.fillStyle = css(rgba); ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill(); }

// draw_panel from gfx.c: 9-slice box out of ui.png
function panel(ctx, G, p, x, y, w, h) {
	const K = G.K, C = K.UI_CORNER, CELL = K.UI_CELL, per = Math.floor(G.img.ui.width / CELL);
	let s = K.UI_SCALE;
	if (w < 2 * C * s || h < 2 * C * s) s = 1;
	const cw = Math.min(C * s, w / 2), ch = Math.min(C * s, h / 2);
	const px = (p % per) * CELL, py = Math.floor(p / per) * CELL, m = CELL - 2 * C;
	const sxs = [0, C, CELL - C], sws = [C, m, C];
	const dxs = [x, x + cw, x + w - cw], dws = [cw, w - 2 * cw, cw];
	const dys = [y, y + ch, y + h - ch], dhs = [ch, h - 2 * ch, ch];
	for (let r = 0; r < 3; r++) for (let k = 0; k < 3; k++)
		if (dws[k] > 0 && dhs[r] > 0) ctx.drawImage(G.img.ui, px + sxs[k], py + sxs[r], sws[k], sws[r], dxs[k], dys[r], dws[k], dhs[r]);
}

function nightAmount(m) {
	const h = m / 60;
	if (h >= 7 && h < 17) return 0;
	if (h >= 17 && h < 19) return (h - 17) / 2;
	if (h >= 5 && h < 7) return 1 - (h - 5) / 2;
	return 1;
}
function actorTint(K, minutes) {   // lighting_actor_tint
	const n = nightAmount(minutes);
	const a1 = K.GLOW_A / 255 * 4 * n * (1 - n), a2 = K.NIGHT_A / 255 * n;
	const blend = 1 - (1 - a1) * (1 - a2);
	if (blend < 0.01) return null;
	const w1 = a1 * (1 - a2) / blend, w2 = a2 / blend;
	return { color: [K.GLOW_R * w1 + K.NIGHT_R * w2, K.GLOW_G * w1 + K.NIGHT_G * w2, K.GLOW_B * w1 + K.NIGHT_B * w2, 255], blend };
}

// Which tile the game draws at a map cell on festival day (gfx.c draw_tiles)
function tileAt(s, tx, ty) {
	const G = s.G, m = G.proj.maps.world, T = G.proj.T;
	if (tx < 0 || ty < 0 || tx >= m.w || ty >= m.h) return -1;
	const ch = m.rows[ty][tx];
	let id = m.tiles.map.has(ch) ? m.tiles.map.get(ch) : m.tiles.def;
	if (id === T.T_GATE) id = T.T_PATH;                                  // festival gate open, farm gate unlocked
	if (ch === 'G' && s.f && s.f.gerald) id = T.T_GRASS;                 // Gerald went to the festival
	return id;
}

function drawWorld(ctx, s, showGrid) {
	const G = s.G, K = G.K, T = G.proj.T, m = G.proj.maps.world, ts = K.TILE * K.SCALE;
	const mw = m.w * ts, mh = m.h * ts;
	let camx = Math.round(s.camX * K.SCALE) - K.TOP_W / 2, camy = Math.round(s.camY * K.SCALE) - K.TOP_H / 2;
	camx = mw <= K.TOP_W ? (mw - K.TOP_W) / 2 : Math.max(0, Math.min(camx, mw - K.TOP_W));
	camy = mh <= K.TOP_H ? (mh - K.TOP_H) / 2 : Math.max(0, Math.min(camy, mh - K.TOP_H));
	s.cam = { x: camx, y: camy };
	const lavaAlt = Math.floor(s.frame / 40) % 2 === 1;
	const x0 = Math.floor(camx / ts), y0 = Math.floor(camy / ts);
	for (let ty = y0; ty <= y0 + K.TOP_H / ts + 1; ty++) for (let tx = x0; tx <= x0 + K.TOP_W / ts + 1; tx++) {
		let id = tileAt(s, tx, ty);
		if (id < 0) continue;
		if (id === T.T_LAVA0 && lavaAlt) id = T.T_LAVA1;
		const base = G.proj.base.get(id);
		if (base !== undefined) tile(ctx, G, base, tx * ts - camx, ty * ts - camy);
		tile(ctx, G, id, tx * ts - camx, ty * ts - camy);
	}
	if (s.f) for (const p of s.f.props) tile(ctx, G, p.tile, p.x * ts - camx, p.y * ts - camy);

	// draw_lighting: sunset glow, night, then the lava glowing through
	const n = nightAmount(s.minutes), glow = 4 * n * (1 - n);
	if (glow > 0.01) { ctx.fillStyle = css([K.GLOW_R, K.GLOW_G, K.GLOW_B, K.GLOW_A * glow]); ctx.fillRect(0, 0, K.TOP_W, K.TOP_H); }
	if (n > 0.01) {
		ctx.fillStyle = css([K.NIGHT_R, K.NIGHT_G, K.NIGHT_B, K.NIGHT_A * n]); ctx.fillRect(0, 0, K.TOP_W, K.TOP_H);
		ctx.globalAlpha = 0.8 * n;
		for (let ty = y0; ty <= y0 + K.TOP_H / ts + 1; ty++) for (let tx = x0; tx <= x0 + K.TOP_W / ts + 1; tx++) {
			const id = tileAt(s, tx, ty);
			if (id === T.T_LAVA0 || id === T.T_LAVA1) tile(ctx, G, lavaAlt ? T.T_LAVA1 : T.T_LAVA0, tx * ts - camx, ty * ts - camy);
		}
		ctx.globalAlpha = 1;
	}
	if (showGrid) {
		ctx.strokeStyle = 'rgba(255,255,255,0.18)'; ctx.lineWidth = 1; ctx.beginPath();
		for (let x = x0; x <= x0 + K.TOP_W / ts + 1; x++) { ctx.moveTo(x * ts - camx + 0.5, 0); ctx.lineTo(x * ts - camx + 0.5, K.TOP_H); }
		for (let y = y0; y <= y0 + K.TOP_H / ts + 1; y++) { ctx.moveTo(0, y * ts - camy + 0.5); ctx.lineTo(K.TOP_W, y * ts - camy + 0.5); }
		ctx.stroke();
	}

	// Characters back to front, with a shadow, tinted for the time of day
	const tint = actorTint(K, s.minutes);
	const order = s.actors.slice().sort((a, b) => a.y - b.y);
	for (const a of order) {
		const sx = Math.round(a.x * K.SCALE) - camx, sy = Math.round(a.y * K.SCALE) - camy;
		if (sx < -32 || sy < -32 || sx > K.TOP_W || sy > K.TOP_H) continue;
		ctx.fillStyle = 'rgba(0,0,0,0.275)'; ctx.beginPath(); ctx.ellipse(sx + 16, sy + 29.5, 10, 3.5, 0, 0, Math.PI * 2); ctx.fill();
		const frame = a.moving ? [1, 0, 2, 0][Math.floor(a.walkDist / K.STEP_DIST) % 4] : 0;
		drawSprite(ctx, G.img.chars, a.sheet * 48 + frame * 16, a.facing * 16, 16, 16, sx, sy, K.SCALE, tint);
	}
}

function drawEffects(ctx, s) {   // draw_effects
	const K = s.G.K, fx = s.fx;
	if (fx.frames <= 0 || fx.kind === FX.none) return;
	const t = 1 - fx.frames / fx.total;
	if (fx.kind === FX.confetti) {
		const cols = [[255, 216, 107], [255, 110, 140], [120, 220, 250], [140, 230, 120], [200, 150, 255]];
		const age = fx.total - fx.frames, alpha = fx.frames < 60 ? fx.frames / 60 : 1;
		for (let i = 0; i < 70; i++) {
			const h = Math.imul(i, 2654435761) >>> 0;
			const speed = 0.8 + (h >>> 24) / 255 * 1.4;
			const x = (h % K.TOP_W) + Math.sin((age + i * 13) * 0.05) * 10;
			const y = ((age * speed + ((h >>> 8) % 260)) % 260) - 20;
			ctx.fillStyle = css([...cols[i % 5], 255 * alpha]); ctx.fillRect(x, y, 4, 3);
		}
	} else if (fx.kind === FX.sparkle) {
		for (let i = 0; i < 30; i++) {
			const h = Math.imul(i + 7, 2246822519) >>> 0;
			const x = h % K.TOP_W, y = (h >>> 9) % 150;
			let a = Math.sin(t * 18 + i) * 0.5 + 0.5;
			if (fx.frames < 60) a *= fx.frames / 60;
			ctx.fillStyle = css([255, 250, 200, 230 * a]);
			ctx.fillRect(x - 3, y, 7, 1); ctx.fillRect(x, y - 3, 1, 7);
		}
	}
}

function drawBackdrop(ctx, s, bottom) {   // backdrop_draw
	const G = s.G, K = G.K, b = s.bd;
	const ox = bottom ? K.BD_BOTTOM_X : 0, oy = bottom ? K.TOP_H : 0, w = bottom ? K.BOT_W : K.TOP_W;
	const leg = b.p < K.BD_HOLD ? 0 : 1;
	const k = leg === 0 ? b.p / K.BD_HOLD : (b.p - K.BD_HOLD) / (1 - K.BD_HOLD);
	const P = K.bdPath;
	const ex = P[leg][0] + (P[leg + 1][0] - P[leg][0]) * k, ey = P[leg][1] + (P[leg + 1][1] - P[leg][1]) * k;
	let cover = (K.BD_EARTH_R + K.BD_SUN_R - Math.hypot(ex - K.BD_SUN_X, ey - K.BD_SUN_Y)) / (2 * K.BD_SUN_R);
	cover = Math.min(Math.max(cover, 0), 1);
	const dark = cover * cover;
	ctx.fillStyle = css([6, 7, 18, 255]); ctx.fillRect(0, 0, w, K.TOP_H);
	for (let i = 0; i < 140; i++) {
		const h = Math.imul(i + 1, 2654435761) >>> 0;
		const x = (h % 400) - ox, y = ((h >>> 10) % 480) - oy;
		if (x < 0 || y < 0 || x >= w || y >= K.TOP_H) continue;
		const a = (0.3 + 0.7 * dark) * (0.75 + 0.25 * Math.sin(b.frames * 0.05 + i));
		const sz = (h >>> 28) === 0 ? 2 : 1;
		ctx.fillStyle = css([230, 235, 255, 255 * a]); ctx.fillRect(x, y, sz, sz);
	}
	const im = G.csImg, sheet = G.img.cutscene;
	if (!bottom) {
		for (let r = 6; r >= 1; r--) circle(ctx, K.BD_SUN_X, K.BD_SUN_Y, K.BD_SUN_R + r * 9, [255, 220, 150, 22 * (1 - cover)]);
		const S = im.CSI_SUN;
		drawSprite(ctx, sheet, S.x, S.y, S.w, S.h, K.BD_SUN_X - K.BD_SUN_R, K.BD_SUN_Y - K.BD_SUN_R, 2, null);
		const ring = cover > 0.8 ? (cover - 0.8) / 0.2 : 0;
		if (ring > 0) {
			circle(ctx, ex, ey, K.BD_EARTH_R + 8, [255, 110, 60, 70 * ring]);
			circle(ctx, ex, ey, K.BD_EARTH_R + 3, [255, 150, 80, 210 * ring]);
		}
		const E = im.CSI_EARTH;
		drawSprite(ctx, sheet, E.x, E.y, E.w, E.h, ex - K.BD_EARTH_R, ey - K.BD_EARTH_R, 2, { color: [4, 6, 20, 255], blend: 0.75 * dark });
	}
	const M = im.CSI_MOON;
	drawSprite(ctx, sheet, M.x, M.y, M.w, M.h, K.BD_MOON_X - ox, K.BD_MOON_Y - oy, 2, { color: [0, 0, 0, 255], blend: 0.45 * dark });
}

function drawTop(ctx, s, showGrid) {
	const G = s.G, K = G.K;
	ctx.imageSmoothingEnabled = false;
	ctx.clearRect(0, 0, K.TOP_W, K.TOP_H);
	ctx.fillStyle = 'rgb(20,24,20)'; ctx.fillRect(0, 0, K.TOP_W, K.TOP_H);
	if (s.bd.on) { drawBackdrop(ctx, s, false); s.cam = null; } else drawWorld(ctx, s, showGrid);
	drawEffects(ctx, s);
	if (s.fade > 0.001) { ctx.fillStyle = css([0, 0, 0, 255 * Math.min(s.fade, 1)]); ctx.fillRect(0, 0, K.TOP_W, K.TOP_H); }
	if (s.dlg) {
		const d = s.dlg;
		panel(ctx, G, 0, 8, 158, K.TOP_W - 16, 74);
		if (d.speaker) {
			panel(ctx, G, 1, 16, 144, textWidth(d.speaker, 0.5) + 16, 20);
			drawText(ctx, d.speaker, 24, 146, 0.5, G.col.name_text);
		}
		drawText(ctx, d.text.slice(0, Math.min(Math.floor(d.shown), d.length)), 20, 166, K.BOX_TEXT_SCALE, G.col.box_text);
		if (d.shown >= d.length && Math.floor(s.frame / 20) % 2 === 0) {   // ICON_MORE (ui.png cell 9)
			const per = Math.floor(G.img.ui.width / 16);
			ctx.drawImage(G.img.ui, (9 % per) * 16, Math.floor(9 / per) * 16, 16, 16, K.TOP_W - 34, 210, 16, 16);
		}
	}
	if (!s.active && !s.recording) {
		ctx.fillStyle = 'rgba(0,0,0,0.55)'; ctx.fillRect(0, 0, K.TOP_W, 22);
		drawText(ctx, 'End of cutscene  -  R to replay', K.TOP_W / 2, 3, 0.55, [255, 250, 235, 255], 'center');
	}
}

function drawBottom(ctx, s) {
	const G = s.G, K = G.K;
	ctx.imageSmoothingEnabled = false;
	if (s.bd.on) drawBackdrop(ctx, s, true);
	else {
		ctx.fillStyle = css(G.col.bottom_bg); ctx.fillRect(0, 0, K.BOT_W, K.TOP_H);
		if (!s.recording) drawText(ctx, '(the usual bottom screen: day, clock, map)', K.BOT_W / 2, 112, 0.45, G.col.hud_dim, 'center');
	}
	if (s.fade > 0.001) { ctx.fillStyle = css([0, 0, 0, 255 * Math.min(s.fade, 1)]); ctx.fillRect(0, 0, K.BOT_W, K.TOP_H); }
}

// ================================================================================================
// Checks over every cutscene: things that would look wrong in the game
// ================================================================================================
const KNOWN_VARS = ['festival', 'host', 'opens', 'finale', 'item', 'total', 'entry', 'score', 'best', 'winner', 'place', 'prize',
                    'gerald_votes', 'tobin_votes', 'npc', 'day', 'credits', 'fav', 'rocks'];
function runChecks(G) {
	const out = G.parseWarnings.map(w => ({ cls: 'w-bad', line: w.line, msg: w.msg }));
	const T = G.proj.T, solid = id => !G.proj.passable.has(id);
	const name = who => who === WHO_PLAYER ? 'You' : G.npcs[who] ? G.npcs[who].name : '?';
	for (const sc of G.scripts) {
		const f = festivalOf(G, sc.name);
		const fake = { G, f };
		const propAt = (x, y) => f && f.props.find(p => p.x === x && p.y === y);
		const blocked = (x, y) => { const id = tileAt(fake, x, y); return id < 0 || solid(id) || propAt(x, y); };
		const what = (x, y) => { const p = propAt(x, y); if (p) return p.name; const id = tileAt(fake, x, y); const k = Object.keys(T).find(k => T[k] === id); return k ? k.replace(/^T_/, '').toLowerCase() : 'off the map'; };
		const pos = new Map();
		G.npcs.forEach((n, i) => { const sp = f && f.spots.get(i); pos.set(i, sp ? { ...sp } : { x: n.x, y: n.y }); });
		pos.set(WHO_PLAYER, startSpot(f));
		if (!f) out.push({ cls: 'w-warn', line: sc.line, msg: `[${sc.name}]: no festival called "${sc.name.split('.')[0]}" in festivals.txt, so it starts on the map with everyone at home` });
		for (const c of sc.cmds) {
			if (c.op === 'place' || c.op === 'walk') {
				if (blocked(c.a, c.b)) out.push({ cls: 'w-warn', line: c.line, msg: `${name(c.who)} ends up on a ${what(c.a, c.b)} at ${c.a},${c.b}` });
				if (c.op === 'walk') {   // across first, then up/down, straight through anything
					const from = pos.get(c.who) || { x: c.a, y: c.b };
					const hits = [];
					for (let x = from.x; x !== c.a; x += Math.sign(c.a - from.x)) if (blocked(x, from.y) && !(x === from.x)) hits.push(`${what(x, from.y)} at ${x},${from.y}`);
					for (let y = from.y; y !== c.b; y += Math.sign(c.b - from.y)) if (blocked(c.a, y) && !(y === from.y && c.a === from.x)) hits.push(`${what(c.a, y)} at ${c.a},${y}`);
					if (hits.length) out.push({ cls: 'w-warn', line: c.line, msg: `${name(c.who)} walks through ${hits.slice(0, 2).join(', ')}${hits.length > 2 ? '...' : ''}` });
				}
				pos.set(c.who, { x: c.a, y: c.b });
			}
			if (c.op === 'say') {
				for (const m of c.text.matchAll(/\{([^}|]*)\}/g))
					if (!KNOWN_VARS.includes(m[1].toLowerCase())) out.push({ cls: 'w-bad', line: c.line, msg: `{${m[1]}} isn't a variable the game fills in, so it shows up as typed` });
				const longest = c.text.replace(/\{([^}]*)\}/g, (_, v) => v.includes('|') ? v.split('|').reduce((a, b) => a.length > b.length ? a : b) : 'Mmmmmmmm');
				const lines = wrap(longest, G.K.BOX_TEXT_SCALE, G.K.BOX_TEXT_WIDTH).split('\n').length;
				if (lines > 3) out.push({ cls: 'w-warn', line: c.line, msg: `this line may need ${lines} rows in the text box, which fits 3 (split it into two says)` });
			}
		}
	}
	return out.sort((a, b) => a.line - b.line);
}

// ================================================================================================
// GIF export
// ================================================================================================
// A GIF89a writer. Each frame gets its own palette (up to 256 colours, median cut if there are more) and holds only
// the rectangle that changed since the last frame, with unchanged pixels transparent. Identical frames are merged
// into one longer frame. So a cutscene, which is mostly still, stays small.
function quantize(counts, max) {
	const cols = [...counts.keys()];
	if (cols.length <= max) return cols;
	const items = cols.map(c => ({ c, r: c & 255, g: (c >>> 8) & 255, b: (c >>> 16) & 255, n: counts.get(c) }));
	const boxes = [items];
	while (boxes.length < max) {
		let best = -1, bestScore = -1, bestCh = 'r';
		boxes.forEach((box, i) => {
			if (box.length < 2) return;
			let pop = 0;
			const lo = { r: 255, g: 255, b: 255 }, hi = { r: 0, g: 0, b: 0 };
			for (const it of box) { pop += it.n; for (const ch of 'rgb') { if (it[ch] < lo[ch]) lo[ch] = it[ch]; if (it[ch] > hi[ch]) hi[ch] = it[ch]; } }
			for (const ch of 'rgb') { const score = (hi[ch] - lo[ch]) * Math.sqrt(pop); if (score > bestScore) { bestScore = score; best = i; bestCh = ch; } }
		});
		if (best < 0 || bestScore <= 0) break;
		const box = boxes[best].sort((a, b) => a[bestCh] - b[bestCh]);
		const half = box.reduce((s, it) => s + it.n, 0) / 2;
		let acc = 0, cut = 1;
		for (let i = 0; i < box.length - 1; i++) { acc += box[i].n; if (acc >= half) { cut = i + 1; break; } cut = i + 1; }
		boxes.splice(best, 1, box.slice(0, cut), box.slice(cut));
	}
	return boxes.map(box => {
		let n = 0, r = 0, g = 0, b = 0;
		for (const it of box) { n += it.n; r += it.r * it.n; g += it.g * it.n; b += it.b * it.n; }
		return Math.round(r / n) | (Math.round(g / n) << 8) | (Math.round(b / n) << 16);
	});
}

function GifWriter(w, h) {
	const chunks = [];
	let cur = new Uint8Array(1 << 16), n = 0;
	const byte = v => { if (n === cur.length) { chunks.push(cur); cur = new Uint8Array(1 << 16); n = 0; } cur[n++] = v & 255; };
	const word = v => { byte(v); byte(v >> 8); };
	const str = s => { for (const ch of s) byte(ch.charCodeAt(0)); };
	str('GIF89a'); word(w); word(h); byte(0x70); byte(0); byte(0);                    // no global palette
	byte(0x21); byte(0xFF); byte(11); str('NETSCAPE2.0'); byte(3); byte(1); word(0); byte(0);   // loop forever

	function lzw(idx, minCode) {   // LZW in 255-byte sub-blocks (the same scheme as most GIF writers)
		const clear = 1 << minCode, eoi = clear + 1;
		let size = minCode + 1, next = eoi + 1, dict = new Map(), acc = 0, bits = 0;
		const block = [];
		const flushBlock = () => { byte(block.length); for (const b of block) byte(b); block.length = 0; };
		const emit = code => { acc |= code << bits; bits += size; while (bits >= 8) { block.push(acc & 255); if (block.length === 255) flushBlock(); acc >>>= 8; bits -= 8; } };
		byte(minCode);
		emit(clear);
		let prefix = idx[0];
		for (let i = 1; i < idx.length; i++) {
			const k = idx[i], key = (prefix << 8) | k, c = dict.get(key);
			if (c !== undefined) { prefix = c; continue; }
			emit(prefix);
			if (next === 4096) { emit(clear); next = eoi + 1; size = minCode + 1; dict = new Map(); }
			else { if (next >= (1 << size)) size++; dict.set(key, next++); }
			prefix = k;
		}
		emit(prefix); emit(eoi);
		if (bits > 0) { block.push(acc & 255); if (block.length === 255) flushBlock(); }
		if (block.length) flushBlock();
		byte(0);
	}

	function writeFrame(f, delay) {
		const { px, prev, x0, y0, x1, y1 } = f, bw = x1 - x0 + 1, bh = y1 - y0 + 1, trans = !!prev;
		const counts = new Map();
		for (let y = y0; y <= y1; y++) for (let x = x0, i = y * w + x0; x <= x1; x++, i++) {
			if (trans && prev[i] === px[i]) continue;
			const c = px[i] & 0xFFFFFF;
			counts.set(c, (counts.get(c) || 0) + 1);
		}
		const pal = quantize(counts, trans ? 255 : 256);
		const index = new Map(pal.map((c, i) => [c, i]));
		const nearest = c => {
			let v = index.get(c);
			if (v !== undefined) return v;
			const r = c & 255, g = (c >>> 8) & 255, b = (c >>> 16) & 255;
			let best = 0, bd = Infinity;
			pal.forEach((p, i) => { const d = (r - (p & 255)) ** 2 + (g - ((p >>> 8) & 255)) ** 2 + (b - ((p >>> 16) & 255)) ** 2; if (d < bd) { bd = d; best = i; } });
			index.set(c, best);
			return best;
		};
		const T = pal.length, entries = pal.length + (trans ? 1 : 0);
		let bitsPer = 1;
		while ((1 << bitsPer) < entries) bitsPer++;
		const idx = new Uint8Array(bw * bh);
		for (let y = y0, o = 0; y <= y1; y++) for (let x = x0, i = y * w + x0; x <= x1; x++, i++, o++)
			idx[o] = trans && prev[i] === px[i] ? T : nearest(px[i] & 0xFFFFFF);
		byte(0x21); byte(0xF9); byte(4); byte((1 << 2) | (trans ? 1 : 0)); word(delay); byte(trans ? T : 0); byte(0);   // keep the last frame underneath
		byte(0x2C); word(x0); word(y0); word(bw); word(bh); byte(0x80 | (bitsPer - 1));
		for (let i = 0; i < (1 << bitsPer); i++) { const c = pal[i] || 0; byte(c); byte(c >>> 8); byte(c >>> 16); }
		lzw(idx, Math.max(2, bitsPer));
	}

	let last = null, pending = null, time = 0;   // time in 1/100 s
	const flush = () => {
		if (!pending) return;
		const delay = Math.max(2, Math.round(pending.start + pending.dur) - Math.round(pending.start));
		writeFrame(pending, delay);
		pending = null;
	};
	return {
		add(rgba, dur) {   // rgba: ImageData.data of a w x h frame; dur in 1/100 s
			const px = new Uint32Array(rgba.buffer.slice(0));
			let x0 = 0, y0 = 0, x1 = w - 1, y1 = h - 1;
			if (last) {
				x0 = w; y0 = h; x1 = -1; y1 = -1;
				for (let y = 0, i = 0; y < h; y++) for (let x = 0; x < w; x++, i++)
					if (px[i] !== last[i]) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
				if (x1 < 0) { if (pending) pending.dur += dur; time += dur; return; }   // nothing changed: the last frame just stays up longer
			}
			flush();
			pending = { px, prev: last, x0, y0, x1, y1, start: time, dur };
			last = px;
			time += dur;
		},
		finish() {
			flush();
			byte(0x3B);
			chunks.push(cur.slice(0, n));
			return new Blob(chunks, { type: 'image/gif' });
		},
	};
}

// Records the cutscene picked in the viewer, from the start (or from command `from`), with text advancing by itself
// (each finished line stays up long enough to read). opts: { both, scale, fps, from }. Returns a Blob, or null if cancelled.
async function exportGif(opts, progress, cancelled) {
	const G = V.G, sc = G.scripts.find(s => s.name === V.sceneName);
	const s = startSim(G, sc, { ...V.vars });
	s.recording = true;
	for (let i = 0; i < 200000 && s.active && opts.from > 0 && s.pc <= opts.from; i++) step(s, !!s.dlg);
	const K = G.K, H = opts.both ? K.TOP_H * 2 : K.TOP_H, W = K.TOP_W;
	const mk = (w, h) => { const c = document.createElement('canvas'); c.width = w; c.height = h; return c; };
	const top = mk(K.TOP_W, K.TOP_H), bot = mk(K.BOT_W, K.TOP_H), comp = mk(W * opts.scale, H * opts.scale);
	const cx = comp.getContext('2d', { willReadFrequently: true });
	cx.imageSmoothingEnabled = false;
	const gif = GifWriter(comp.width, comp.height);
	const every = 60 / opts.fps, dur = every * 100 / 60;
	let tail = 0;
	for (let f = 0; f < 60 * 60 * 5; f++) {   // at most 5 minutes
		if (f % every === 0) {
			drawTop(top.getContext('2d'), s, false);
			if (opts.both) drawBottom(bot.getContext('2d'), s);
			cx.fillStyle = '#0d0c13'; cx.fillRect(0, 0, comp.width, comp.height);
			cx.drawImage(top, 0, 0, K.TOP_W * opts.scale, K.TOP_H * opts.scale);
			if (opts.both) cx.drawImage(bot, (K.TOP_W - K.BOT_W) / 2 * opts.scale, K.TOP_H * opts.scale, K.BOT_W * opts.scale, K.TOP_H * opts.scale);
			gif.add(cx.getImageData(0, 0, comp.width, comp.height).data, dur);
		}
		if (!s.active && ++tail > 90) break;   // hold the last moment for 1.5 s before it loops
		step(s, !!(s.dlg && s.dlg.shown >= s.dlg.length && s.readFrames >= readTime(s.dlg)));
		if (f % 30 === 0) {
			progress(s.active ? Math.min(s.pc, s.cmds.length) / s.cmds.length : 1, f / 60);
			await new Promise(r => setTimeout(r, 0));
			if (cancelled()) return null;
		}
	}
	return gif.finish();
}

function openGifBox() {
	if (!V.sim) return;
	const cur = V.sim.active ? V.sim.pc - 1 : -1;
	$('gifFrom').options[1].disabled = cur <= 0;
	$('gifFrom').options[1].textContent = cur > 0 ? `From the highlighted line (line ${V.sim.cmds[cur].line})` : 'From the highlighted line';
	if (cur <= 0) $('gifFrom').value = 'start';
	$('gifMsg').textContent = '';
	$('gifBox').style.display = 'flex';
	V.gifFrom = cur;
}
async function makeGif() {
	const opts = { both: $('gifScreens').value === 'both', scale: +$('gifSize').value, fps: +$('gifFps').value,
	               from: $('gifFrom').value === 'here' ? V.gifFrom : 0 };
	V.gifCancel = false;
	$('btnGifGo').disabled = true;
	try {
		const blob = await exportGif(opts, (p, secs) => { $('gifMsg').textContent = `Recording... ${Math.round(p * 100)}% (${secs.toFixed(0)} s of cutscene)`; }, () => V.gifCancel);
		if (!blob) { $('gifMsg').textContent = 'Cancelled.'; return; }
		const name = V.sceneName.replace(/[^\w.-]+/g, '_') + '.gif';
		const a = document.createElement('a');
		a.href = URL.createObjectURL(blob); a.download = name;
		document.body.appendChild(a); a.click(); a.remove();
		setTimeout(() => URL.revokeObjectURL(a.href), 60000);
		const mb = blob.size / 1048576;
		$('gifMsg').textContent = `Saved ${name} (${mb >= 1 ? mb.toFixed(1) + ' MB' : Math.round(blob.size / 1024) + ' KB'}) to your Downloads folder.` +
			(mb > 10 ? ' Big for some chat apps: try Top screen only, 15 fps, or starting from a line.' : '');
	} catch (err) { $('gifMsg').textContent = 'Could not make the GIF: ' + err.message; }
	finally { $('btnGifGo').disabled = false; }
}

// ================================================================================================
// The page
// ================================================================================================
const V = { fs: null, G: null, sim: null, paused: false, acc: 0, last: 0, aPressed: false, stamps: null, sceneName: null, vars: {} };

function status(msg, cls) { const el = $('status'); el.textContent = msg; el.className = cls || ''; }

const WATCH = ['romfs/cutscenes.txt', 'romfs/festivals.txt', 'romfs/items.txt', 'romfs/ui_colors.txt', 'gfx/cutscene.png', 'gfx/tiles.png', 'gfx/chars.png', 'gfx/ui.png',
               'source/map.c', 'source/play.c', 'source/gfx.c', 'source/npcs.c'];
async function stamps(fs) { if (!fs.modified) return null; const o = []; for (const p of WATCH) { try { o.push(await fs.modified(p)); } catch (e) { o.push(0); } } return o.join(','); }

async function openGame(fs, quiet) {
	const G = await readGame(fs);
	V.fs = fs; V.G = G; V.stamps = await stamps(fs);
	$('start').style.display = 'none';
	['btnReload', 'scene', 'btnRestart', 'btnPause', 'btnStep', 'btnGif'].forEach(id => $(id).disabled = false);
	const sel = $('scene');
	sel.innerHTML = '';
	let group = null, lastKey = null;
	for (const sc of G.scripts) {
		const key = sc.name.split('.')[0];
		if (key !== lastKey) { group = document.createElement('optgroup'); const f = festivalOf(G, sc.name); group.label = f ? f.name : key; sel.appendChild(group); lastKey = key; }
		const o = document.createElement('option'); o.value = sc.name; o.textContent = sc.name; group.appendChild(o);
	}
	const keep = G.scripts.find(s => s.name === V.sceneName);
	sel.value = keep ? keep.name : G.scripts.length ? G.scripts[0].name : '';
	const checks = runChecks(G);
	$('warnings').innerHTML = checks.length ? '' : '<div class="w-ok">No problems found.</div>';
	for (const c of checks) { const d = document.createElement('div'); d.className = c.cls; d.textContent = `line ${c.line}: ${c.msg}`; $('warnings').appendChild(d); }
	chooseScene(sel.value, !!keep);
	if (!quiet) status(`Opened ${fs.name}: ${G.scripts.length} cutscenes, ${G.festivals.length} festivals.` + (checks.length ? ` ${checks.length} check(s) to look at (right).` : ''));
}

function chooseScene(name, keepVars) {
	const G = V.G, sc = G.scripts.find(s => s.name === name);
	if (!sc) return;
	const fresh = exampleVars(G, sc);
	if (!keepVars || V.sceneName !== name) V.vars = fresh;
	V.sceneName = name;
	const box = $('vars'); box.innerHTML = '';
	const used = new Set();
	for (const c of sc.cmds) if (c.text) for (const m of c.text.matchAll(/\{([^}|]*)\}/g)) used.add(m[1].toLowerCase());
	const keys = Object.keys(V.vars).filter(k => used.has(k));
	if (!keys.length) box.innerHTML = '<span class="hint" style="grid-column:1/3">This cutscene doesn\'t use any.</span>';
	for (const k of keys) {
		const l = document.createElement('label'); l.textContent = `{${k}}`;
		const i = document.createElement('input'); i.type = 'text'; i.value = V.vars[k];
		i.oninput = () => { V.vars[k] = i.value; };
		box.append(l, i);
	}
	const f = festivalOf(G, name);
	$('scriptInfo').textContent = `line ${sc.line}` + (f ? ` - ${f.name}, ${formatClock(f.finale)}` : '');
	const list = $('script'); list.innerHTML = '';
	sc.cmds.forEach((c, i) => {
		const d = document.createElement('div');
		d.innerHTML = `<span class="ln">${c.line}</span>`;
		d.appendChild(document.createTextNode(c.src));
		d.title = 'Jump here';
		d.onclick = () => seek(i);
		list.appendChild(d);
	});
	restart();
}

function restart() {
	const sc = V.G.scripts.find(s => s.name === V.sceneName);
	if (!sc) return;
	V.sim = startSim(V.G, sc, { ...V.vars });
	V.paused = false; $('btnPause').textContent = 'Pause';
	render();
}

// Fast-forward from the start (pressing A as soon as text is up) until command i has started
function seek(i) {
	restart();
	const s = V.sim;
	for (let n = 0; n < 200000 && s.active && s.pc <= i; n++) step(s, !!s.dlg);   // A finishes the line, then the next A moves on
	render();
}

function render() {
	const s = V.sim;
	if (!s) return;
	drawTop($('top').getContext('2d'), s, $('optGrid').checked);
	drawBottom($('bottom').getContext('2d'), s);
	const rows = $('script').children;
	const cur = s.active ? s.pc - 1 : -1;
	for (let i = 0; i < rows.length; i++) { rows[i].className = i === cur ? 'now' : i < cur || !s.active ? 'done' : ''; }
	if (cur >= 0 && rows[cur] && V.lastCur !== cur) { rows[cur].scrollIntoView({ block: 'nearest' }); V.lastCur = cur; }
}

function frame(now) {
	requestAnimationFrame(frame);
	if (!V.sim) return;
	const dt = Math.min(now - (V.last || now), 100);
	V.last = now;
	if (V.paused) return;
	V.acc += dt * parseFloat($('speed').value);
	let n = 0;
	while (V.acc >= 1000 / 60 && n++ < 16) {
		V.acc -= 1000 / 60;
		const s = V.sim;
		let a = V.aPressed;
		V.aPressed = false;
		if (!a && $('optAuto').checked && s.dlg && s.dlg.shown >= s.dlg.length && s.readFrames >= readTime(s.dlg)) a = true;
		step(s, a);
	}
	render();
}

function pressA() { if (V.sim) { if (V.paused) { step(V.sim, true); render(); } else V.aPressed = true; } }

function showHover(e) {
	const s = V.sim;
	if (!s || !s.cam) { $('hover').textContent = s && s.bd.on ? 'Backdrop (no map tiles)' : ''; return; }
	const r = $('top').getBoundingClientRect(), z = r.width / 400;
	const px = (e.clientX - r.left) / z + s.cam.x, py = (e.clientY - r.top) / z + s.cam.y;
	const tx = Math.floor(px / 32), ty = Math.floor(py / 32);
	const id = tileAt(s, tx, ty), T = s.G.proj.T;
	const tname = Object.keys(T).find(k => T[k] === id);
	const prop = s.f && s.f.props.find(p => p.x === tx && p.y === ty);
	$('hover').textContent = `tile ${tx},${ty}  ${prop ? prop.name + ' (prop)' : tname ? tname.replace(/^T_/, '').toLowerCase() : ''}${id >= 0 && !s.G.proj.passable.has(id) ? '  (solid)' : ''}`;
}

async function pickFolder() {
	try {
		const dir = await window.showDirectoryPicker({ id: 'meadowvale', mode: 'read' });
		try { await idb.set('dir', dir); } catch (e) { /* fine */ }
		await openGame(await dirProvider(dir));
	} catch (err) { if (err.name !== 'AbortError') { status('Could not open: ' + err.message, 'w-bad'); alert(err.message); } }
}
async function reopen() {
	const dir = await idb.get('dir');
	if (!dir) return pickFolder();
	try {
		if ((await dir.requestPermission({ mode: 'read' })) !== 'granted') return;
		await openGame(await dirProvider(dir));
	} catch (err) { status('Could not reopen: ' + err.message, 'w-bad'); }
}
async function reload(quiet) {
	try { await openGame(V.fs, quiet); if (quiet) status('Files changed: reloaded and replaying ' + V.sceneName + '.', 'w-ok'); }
	catch (err) { status('Reload failed: ' + err.message, 'w-bad'); }
}
// Saved a file? Reload and replay by itself.
async function watch() {
	if (!V.fs || V.busy) return;
	V.busy = true;
	try { const st = await stamps(V.fs); if (st && V.stamps && st !== V.stamps) await reload(true); } catch (e) { /* try again next time */ }
	V.busy = false;
}

function setZoom() {
	const z = +$('zoom').value;
	$('top').style.width = 400 * z + 'px'; $('top').style.height = 240 * z + 'px';
	$('bottom').style.width = 320 * z + 'px'; $('bottom').style.height = 240 * z + 'px';
}

function wireUi() {
	$('btnOpen').onclick = pickFolder;
	$('btnReopen').onclick = reopen;
	$('btnReload').onclick = () => reload(false);
	$('scene').onchange = () => chooseScene($('scene').value, false);
	$('btnRestart').onclick = restart;
	$('btnPause').onclick = () => { V.paused = !V.paused; $('btnPause').textContent = V.paused ? 'Play' : 'Pause'; };
	$('btnStep').onclick = () => { if (V.sim) { V.paused = true; $('btnPause').textContent = 'Play'; step(V.sim, V.aPressed); V.aPressed = false; render(); } };
	$('zoom').onchange = setZoom;
	$('btnGif').onclick = openGifBox;
	$('btnGifGo').onclick = makeGif;
	$('btnGifClose').onclick = () => { V.gifCancel = true; $('gifBox').style.display = 'none'; };
	$('optGrid').onchange = render;
	['top', 'bottom'].forEach(id => $(id).addEventListener('mousedown', e => { e.preventDefault(); pressA(); }));
	$('top').addEventListener('mousemove', showHover);
	window.addEventListener('keydown', e => {
		if (e.target.tagName === 'INPUT' || e.target.tagName === 'SELECT' || $('gifBox').style.display === 'flex') return;
		if (e.code === 'Space' || e.key === 'Enter' || e.key === 'a' || e.key === 'x') { e.preventDefault(); pressA(); }
		else if (e.key === 'r') restart();
		else if (e.key === 'p') $('btnPause').click();
		else if (e.key === '.') $('btnStep').click();
	});
	setZoom();
	if (window.MV_FILES) return;   // test page: it steps the cutscene itself
	setInterval(watch, 1500);
	requestAnimationFrame(frame);
}

// Test hook: window.MV_FILES = { 'source/game.h': text, ..., 'gfx/tiles.png': data URL } instead of a folder
function memProvider(files) {
	return {
		name: 'test', async readText(p) { need(p in files, 'missing ' + p); return files[p]; },
		async exists(p) { return p in files; }, async imageURL(p) { need(p in files, 'missing ' + p); return files[p]; },
	};
}

async function boot() {
	wireUi();
	if (window.MV_FILES) {   // test page: open the given files, optionally jump to ?scene=...&at=N&frames=F, then say "ready"
		await openGame(memProvider(window.MV_FILES));
		const q = new URLSearchParams(location.search);
		if (q.get('scene')) { $('scene').value = q.get('scene'); chooseScene(q.get('scene'), false); }
		if (q.get('at')) seek(+q.get('at'));
		V.paused = true;
		for (let n = +(q.get('frames') || 0); n > 0; n--) step(V.sim, false);
		render();
		document.title = 'ready';
		return;
	}
	if (!window.showDirectoryPicker) { $('noApi').style.display = ''; $('btnOpen').disabled = true; return; }
	try { if (await idb.get('dir')) $('reopenBox').style.display = ''; } catch (e) { /* no IndexedDB: just use Open */ }
}
document.addEventListener('DOMContentLoaded', boot);

return { V, step, render, seek, restart, parseCutscenes, runChecks, exportGif };
})();
