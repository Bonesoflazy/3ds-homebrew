// Meadowvale dialogue editor. Edits romfs/dialogue.txt, and the `say` lines in romfs/cutscenes.txt, through a tree: who is
// talking (each villager, everyone, the festivals, Gerald and the rocks, the story), then the situation (meeting them,
// chatting at each reputation tier, selling, gifts, quests, each festival, cutscenes).
//
// It reads the files the way the game does (content.c load_dialogue: [section], entries split by ---, one text box per line,
// # comments), shows each line in the 3DS text box as you type, and checks it. Saving rewrites only the sections you
// changed: every other line of the file (comments, banners, spacing) stays byte for byte.
//
// Which situation uses which section copies play.c: npc_say() tries [<villager>.<what>] then [default.<what>]; chat() picks
// tired > Pip's rock reminder > wary > night > Tobin's all_met > friendly/neutral; festival lines try
// [<festival>.<what>.<villager>], [<festival>.<what>], then [festival.<what>]. Change both together.
const DE = (() => {

const { need, stripComments, parseProject, dirProvider, idb, loadImage, defNum, parseIni, iniOne, parseFestivals, formatClock,
        expandVars, textWidth, wrapText, drawText, drawPanel, parseUiColors, css } = MVP;
const $ = id => document.getElementById(id);

// Tiny element builder: h('div', { cls: 'x', onclick: f }, 'text', child...)
function h(tag, attrs, ...kids) {
	const e = document.createElement(tag);
	for (const [k, v] of Object.entries(attrs || {})) {
		if (v === undefined || v === null || v === false) continue;
		if (k.startsWith('on')) e[k] = v;
		else if (k === 'cls') e.className = v;
		else if (k === 'text') e.textContent = v;
		else if (k === 'value') e.value = v;
		else e.setAttribute(k, v === true ? '' : v);
	}
	for (const c of kids.flat()) if (c !== null && c !== undefined && c !== false) e.append(c instanceof Node ? c : String(c));
	return e;
}

// ================================================================================================
// Text files: keep the BOM and line endings so an untouched file saves byte for byte
// ================================================================================================
function splitFile(text) {
	const bom = text.charCodeAt(0) === 0xFEFF, body = bom ? text.slice(1) : text;
	return { bom, eol: body.includes('\r\n') ? '\r\n' : '\n', lines: body.split(/\r?\n/) };
}
const joinFile = (f, lines) => (f.bom ? '\uFEFF' : '') + lines.join(f.eol);

// One line as content.c sees it: trailing spaces/\r trimmed, leading spaces skipped
function readLine(raw) {
	const s = raw.replace(/[\r \t]+$/, '').replace(/^[ \t]+/, '');
	if (!s || s[0] === '#') return { k: 'note', s };
	if (s[0] === '[') return { k: 'head', s };
	if (s === '---') return { k: 'sep', s };
	return { k: 'text', s };
}

// ================================================================================================
// dialogue.txt
// ================================================================================================
// doc = { f, head: [raw lines before the first section], sections: [...] }
// section = { name, header (its raw "[...]" line), rawBody (raw lines up to its last text line), entries, tail (raw lines
// after its last text line: blank lines, banners, the next section's comment), dirty }
// entry = { notes: [comment text], lines: [text, one per box] }
function parseDialogue(text) {
	const f = splitFile(text);
	const doc = { f, head: [], sections: [], warnings: [] };
	let cur = null, body = [];
	const close = () => { if (cur) buildSection(cur, body); };
	f.lines.forEach((raw, i) => {
		const t = readLine(raw);
		if (t.k === 'head') {
			const end = t.s.indexOf(']');
			if (end >= 0) {
				close();
				cur = { name: t.s.slice(1, end).replace(/^[ \t]+/, ''), header: raw, line: i + 1 };
				body = [];
				doc.sections.push(cur);
				return;
			}
			doc.warnings.push({ line: i + 1, msg: 'missing ] in a section name, so the game skips this line' });
			t.k = 'note';
		}
		if (!cur) {
			if (t.k === 'text' || t.k === 'sep') doc.warnings.push({ line: i + 1, msg: 'text before the first [section] (the game ignores it)' });
			doc.head.push(raw);
			return;
		}
		body.push({ raw, k: t.k, s: t.s, line: i + 1 });
	});
	close();
	return doc;
}

function buildSection(sec, body) {
	let last = -1;
	body.forEach((b, i) => { if (b.k === 'text') last = i; });
	sec.rawBody = body.slice(0, last + 1).map(b => b.raw);
	sec.tail = body.slice(last + 1).map(b => b.raw);
	sec.entries = [];
	sec.dirty = false;
	let fresh = true, notes = [];
	for (const b of body.slice(0, last + 1)) {
		if (b.k === 'sep') { fresh = true; continue; }
		if (b.k === 'note') { if (b.s) notes.push(b.s.replace(/^#\s?/, '')); continue; }
		if (fresh) { sec.entries.push({ notes, lines: [], line: b.line }); notes = []; fresh = false; }
		else if (notes.length) { sec.entries[sec.entries.length - 1].notes.push(...notes); notes = []; }
		sec.entries[sec.entries.length - 1].lines.push(b.s);
	}
}

// The boxes of an entry as the game will store them (blank lines are skipped by the game)
const entryLines = e => e.lines.map(l => l.trim()).filter(Boolean);
const sectionLines = sec => sec ? sec.entries.reduce((n, e) => n + entryLines(e).length, 0) : 0;

function serializeDialogue(doc) {
	const out = [...doc.head];
	for (const sec of doc.sections) {
		out.push(sec.header);
		if (!sec.dirty) out.push(...sec.rawBody);
		else {
			let first = true;
			for (const e of sec.entries) {
				const ls = entryLines(e);
				if (!ls.length) continue;
				if (!first) out.push('---');
				first = false;
				for (const n of e.notes) if (n.trim()) out.push('# ' + n.trim());
				out.push(...ls);
			}
		}
		out.push(...sec.tail);
	}
	return joinFile(doc.f, out);
}

const BANNER = /^\s*#\s*(--|==)/;   // "# -----" rules and "# ---- Group ----" headings belong to no one section
const isComment = raw => { const t = readLine(raw); return t.k === 'note' && t.s !== ''; };
// The comment written just above a section (e.g. "# Pip gets Gerald's pebble"): the end of the previous section's tail
function sectionDesc(doc, sec) {
	const i = doc.sections.indexOf(sec), prev = i > 0 ? doc.sections[i - 1].tail : doc.head, out = [];
	for (let k = prev.length - 1; k >= 0 && isComment(prev[k]) && !BANNER.test(prev[k]); k--) out.unshift(readLine(prev[k]).s.replace(/^#\s?/, ''));
	return out;
}

// A new section goes after the last one sharing the longest prefix: [mira.sell] after the last [mira.*],
// [derby.chat.mira] after the last [derby.chat.*]. It takes over that section's tail, so banners stay in front of the
// next group.
function addSection(doc, name, entries) {
	const parts = name.split('.');
	let after = null;
	for (let n = parts.length - 1; n >= 1 && !after; n--) {
		const pre = parts.slice(0, n).join('.').toLowerCase() + '.';
		for (const s of doc.sections) if (s.name.toLowerCase().startsWith(pre)) after = s;
	}
	after = after || doc.sections[doc.sections.length - 1];
	const sec = { name, header: `[${name}]`, rawBody: [], entries, dirty: true, line: 0, tail: [''] };
	if (after) { sec.tail = after.tail; after.tail = ['']; doc.sections.splice(doc.sections.indexOf(after) + 1, 0, sec); }
	else doc.sections.push(sec);
	return sec;
}

function removeSection(doc, sec) {
	const i = doc.sections.indexOf(sec);
	if (i < 0) return;
	const prev = i > 0 ? doc.sections[i - 1].tail : doc.head;
	const desc = sectionDesc(doc, sec).length;
	prev.splice(prev.length - desc, desc);
	while (prev.length && readLine(prev[prev.length - 1]).s === '' && sec.tail.length && readLine(sec.tail[0]).s === '') prev.pop();
	prev.push(...sec.tail);
	doc.sections.splice(i, 1);
}

// talk_find: the first section with that name that has lines
const findLive = (doc, name) => doc.sections.find(s => s.name.toLowerCase() === name.toLowerCase() && sectionLines(s) > 0) || null;
// The one to edit: the live one, or else the first with that name (an empty one the user just made)
const findOwn = (doc, name) => findLive(doc, name) || doc.sections.find(s => s.name.toLowerCase() === name.toLowerCase()) || null;

// ================================================================================================
// cutscenes.txt: only the text of `say <who> <text>` lines is edited; every other line is left alone
// ================================================================================================
function parseSays(text) {
	const f = splitFile(text), says = [];
	let scene = null;
	f.lines.forEach((raw, i) => {
		const t = readLine(raw);
		if (t.k === 'note') return;
		const hm = t.s.match(/^\[([^\]]*)\]/);
		if (hm) { scene = hm[1].trim(); return; }
		const m = raw.match(/^([ \t]*say[ \t]+(\S+)[ \t]+)(.*?)[ \t\r]*$/i);
		if (m && scene) says.push({ i, line: i + 1, scene, prefix: m[1], who: m[2].toLowerCase(), text: m[3], orig: m[3] });
	});
	return { f, says };
}
function serializeSays(cs) {
	const lines = cs.f.lines.slice();
	for (const s of cs.says) if (s.text !== s.orig) lines[s.i] = s.prefix + s.text.trim();
	return joinFile(cs.f, lines);
}

// ================================================================================================
// Reading the game
// ================================================================================================
const FILES = {
	gameH: 'source/game.h', mapC: 'source/map.c', npcsC: 'source/npcs.c', playC: 'source/play.c', contentC: 'source/content.c',
	gfxC: 'source/gfx.c', farmC: 'source/farm.c',
	dialogue: 'romfs/dialogue.txt', cutscenes: 'romfs/cutscenes.txt', festivals: 'romfs/festivals.txt', items: 'romfs/items.txt',
	gifts: 'romfs/gifts.txt', tuning: 'romfs/tuning.txt', uiColors: 'romfs/ui_colors.txt',
};
const EDITED = ['romfs/dialogue.txt', 'romfs/cutscenes.txt'];

async function readGame(fs) {
	need(await fs.exists('romfs/dialogue.txt'), `"${fs.name}" isn't the meadowvale folder (no romfs/dialogue.txt). Choose apps\\meadowvale.`);
	const txt = {};
	for (const [k, p] of Object.entries(FILES)) txt[k] = await fs.readText(p);
	const proj = parseProject({ mapC: txt.mapC, gameH: txt.gameH, npcsC: txt.npcsC, reference: null });
	const num = (src, file, names) => Object.fromEntries(names.map(n => [n, defNum(src, n, file)]));
	const K = {
		...num(txt.gameH, 'game.h', ['TOP_W', 'TOP_H', 'BOT_W', 'PLAYER_SHEET']),
		...num(txt.playC, 'play.c', ['BOX_TEXT_SCALE', 'BOX_TEXT_WIDTH', 'TOAST_SCALE', 'TOAST_WIDTH', 'MAX_BOXES']),
		...num(txt.gfxC, 'gfx.c', ['UI_CELL', 'UI_CORNER', 'UI_SCALE']),
	};
	const idx = (name, dflt) => { try { return defNum(txt.gameH, name, 'game.h'); } catch (e) { return dflt; } };
	K.ELDER = idx('ELDER_INDEX', 0); K.PIP = idx('PIP_INDEX', 2); K.WREN = idx('WREN_INDEX', 3);
	// content.c's limits for dialogue.txt
	K.limits = num(txt.contentC, 'content.c', ['MAX_SECTIONS', 'MAX_ENTRIES', 'MAX_LINES', 'MAX_ENTRY_LINES']);

	// Crops (farm.c crop_defs) and items (items.txt): the "things" you can sell and give
	const cropBlock = (stripComments(txt.farmC).match(/crop_defs\s*\[[^\]]*\]\s*=\s*\{([\s\S]*?)\};/) || [])[1] || '';
	const crops = [...cropBlock.matchAll(/\{\s*"(\w+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"/g)].map(m => ({ key: m[1], name: m[2], plural: m[3], crop: true }));
	need(crops.length, "farm.c: can't find crop_defs");
	const items = parseIni(txt.items).map(s => ({ key: s.key, name: iniOne(s, 'name', s.key), plural: iniOne(s, 'plural', iniOne(s, 'name', s.key)) }));
	const things = [...crops, ...items];
	const thing = key => things.find(t => t.key.toLowerCase() === String(key).toLowerCase()) || null;

	// Villagers (npcs.c): name, key, sprite, favourite crop, and whether they can pay you
	const npcSrc = stripComments(txt.npcsC);
	const npcs = proj.npcs.map(n => {
		const row = (npcSrc.match(new RegExp(`\\{\\s*"${n.name}"\\s*,\\s*"${n.key}"[^\\n]*`)) || [''])[0];
		const m = row.match(/DIR_\w+\s*,\s*(true|false)\s*,\s*(\d+)\s*,(.*)\}/);
		return { ...n, fav: m ? +m[2] : 0, noMoney: m ? /\btrue\s*$/.test(m[3].trim()) : false };
	});
	need(npcs.length, "npcs.c: can't find the villagers");
	const gifts = new Map(parseIni(txt.gifts).map(s => [s.key.toLowerCase(), {
		love: (iniOne(s, 'love', '')).split(/\s+/).filter(Boolean), like: (iniOne(s, 'like', '')).split(/\s+/).filter(Boolean),
		hate: (iniOne(s, 'hate', '')).split(/\s+/).filter(Boolean) }]));
	const tuning = {};
	for (const m of txt.tuning.matchAll(/^\s*(\w+)\s*=\s*(-?[\d.]+)/gm)) tuning[m[1]] = +m[2];
	const festivals = parseFestivals(txt.festivals, npcs);
	// Every {variable} the game fills in somewhere
	const knownVars = new Set([...(txt.playC + txt.contentC).matchAll(/talk_var\(\s*"(\w+)"/g)].map(m => m[1].toLowerCase()));
	const world = proj.maps && proj.maps.world ? proj.maps.world.rows : [];
	const rockCount = world.join('').split('').filter(c => c === 'o' || c === 'G' || c === 'a').length;

	const doc = parseDialogue(txt.dialogue), cs = parseSays(txt.cutscenes);
	const G = {
		K, txt, npcs, things, thing, crops, gifts, tuning, festivals, knownVars, rockCount, doc, cs,
		col: parseUiColors(txt.uiColors), img: {},
		// What a clean save of the files would write: "dirty" means different from this
		base: { dialogue: serializeDialogue(doc), cutscenes: serializeSays(cs) },
		mixedEol: serializeDialogue(doc) !== txt.dialogue,
	};
	for (const k of ['ui', 'chars']) G.img[k] = await loadImage(await fs.imageURL(`gfx/${k}.png`));
	buildTree(G);
	return G;
}

// ================================================================================================
// The tree: who, then which situation. Every leaf is a "slot": the section the game looks for, and what it falls back to.
// ================================================================================================
const T_ = (G, k, d) => G.tuning[k] ?? d;
const listThings = (G, keys) => keys.length ? keys.map(k => (G.thing(k) || { name: k }).name).join(', ') : 'nothing listed yet';

const VS = {   // a villager's own situations: [label, help]
	first:         ['First time you talk', (G, n) => `The very first time you talk to ${n.name} (after Tobin has given you the farm). Meeting someone raises your reputation.`],
	before_elder:  ['Before you\'ve met Tobin', (G, n) => `Before Tobin gives you the farm, ${n.name} sends you to him. It doesn't count as meeting them.`],
	all_met:       ['Once you\'ve met everyone', () => 'One chat in three, once you\'ve met every villager.'],
	wary:          ['Wary or Distrusted', G => `Chat while your reputation is below ${T_(G, 'neutral_at', 0)} (Wary from ${T_(G, 'wary_at', -12)}, Distrusted below that).`],
	neutral:       ['Neutral', G => `Chat while your reputation is ${T_(G, 'neutral_at', 0)} to ${T_(G, 'friendly_at', 25) - 1}. Also used half the time at Friendly and Trusted, and whenever nothing else fits.`],
	friendly:      ['Friendly or Trusted', G => `Chat while your reputation is ${T_(G, 'friendly_at', 25)} or more (Trusted from ${T_(G, 'trusted_at', 50)}), half the time. The other half uses Neutral.`],
	night:         ['At night', () => 'Chat after dark, half the time, instead of the reputation lines. Not used while you\'re Wary.'],
	tired:         ['When you\'re tired', () => 'Chat when you haven\'t been sleeping in your bed. This wins over everything else.'],
	sell:          ['Buying from you', (G, n) => `You sell ${n.name} something. {item} is what you sold, {amount} what they paid.`],
	sell_favorite: ['Buying their favourite crop', (G, n) => `You sell ${n.name} their favourite crop (${favOf(G, n).plural}), which pays 1.5 times as much.`],
	no_sale:       ['Won\'t buy from you', G => `You try to sell while you're Distrusted (reputation below ${T_(G, 'wary_at', -12)}).`],
	no_money:      ['Can\'t pay you', (G, n) => `You try to sell to ${n.name}, who has no money.`],
	gift_love:     ['They love it', (G, n) => `You give ${n.name} something they love (gifts.txt): ${listThings(G, giftList(G, n, 'love'))}.`],
	gift_like:     ['They like it', (G, n) => `You give ${n.name} something they like (gifts.txt): ${listThings(G, giftList(G, n, 'like'))}.`],
	gift_neutral:  ['They don\'t mind it', (G, n) => `You give ${n.name} anything that isn't on their love, like or hate lists in gifts.txt.`],
	gift_hate:     ['They hate it', (G, n) => `You give ${n.name} something they hate (gifts.txt): ${listThings(G, giftList(G, n, 'hate'))}.`],
	gift_already:  ['Already had a gift today', (G, n) => `You try to give ${n.name} a second gift on the same day.`],
	rocks_offer:   ['Offering the rock quest', () => 'Once you\'re Friendly, the next time you talk to Pip. {rocks} is how many rocks there are.'],
	rocks_reminder:['Rock quest reminder', () => 'Half of Pip\'s chats while the rock quest is going.'],
	rocks_done:    ['Rock quest finished', () => 'The first talk after you\'ve said hi to every rock. Pip pays the reward.'],
	first_fish:    ['After your first lava fish', () => 'The first time you talk to Wren after you\'ve caught any fish.'],
};
const GROUPS = [
	['Meeting', ['first', 'before_elder', 'all_met']],
	['Chatting', ['wary', 'neutral', 'friendly', 'night', 'tired']],
	['Selling', ['sell', 'sell_favorite', 'no_sale', 'no_money']],
	['Gifts', ['gift_love', 'gift_like', 'gift_neutral', 'gift_hate', 'gift_already']],
];
const NOT_DEFAULT = new Set(['all_met', 'rocks_offer', 'rocks_reminder', 'rocks_done', 'first_fish']);
const SHARED_HELP = {
	sell_favorite: 'You sell a villager their favourite crop ({fav}), which pays 1.5 times as much.',
	gift_love: 'You give a villager something on their love list in gifts.txt.',
	gift_like: 'You give a villager something on their like list in gifts.txt.',
	gift_hate: 'You give a villager something on their hate list in gifts.txt.',
};

const FW = {   // festival situations: [label, help]
	announce:     ['The day before', 'The festival is tomorrow: the first time you talk to each villager that day.'],
	today:        ['Festival day, before it starts', 'Festival day, before the finale: the first time you talk to each villager.'],
	chat:         ['Chat on the grounds', 'Chat with a villager on the festival grounds.'],
	afterparty:   ['Chat after the finale', 'Chat on the grounds after the finale.'],
	after:        ['The day after (you were there)', 'The day after, if you watched the finale: the first talk with each villager.'],
	missed:       ['The day after (you missed it)', 'The day after, if you missed the finale: the first talk with each villager.'],
	entered:      ['Taking your entry', 'The host takes the crop you entered. {entry} is the crop.'],
	voted_gerald: ['You voted for Gerald', 'You cast your vote for Gerald.'],
	voted_tobin:  ['You voted for Tobin', 'You cast your vote for Tobin.'],
	morning:      ['Festival morning', 'Narration when the festival day starts. Only the first line of each version is used.'],
	opened:       ['The gate opens', 'Narration when the festival gate opens. Only the first line of each version is used.'],
	welcome:      ['You arrive', 'Narration when you arrive on the grounds; the host explains the activity. Only the first line is used.'],
	soon:         ['Finale soon (you\'re away)', 'An hour before the finale, if you\'re not on the grounds. Only the first line is used.'],
	soon_here:    ['Finale soon (you\'re there)', 'An hour before the finale, on the grounds. Only the first line is used.'],
	missed_now:   ['The finale starts without you', 'The finale happens while you\'re away. Only the first line is used.'],
};
const TALKS = ['announce', 'today', 'chat', 'afterparty', 'after', 'missed'];
const NOTICES = ['morning', 'opened', 'welcome', 'soon', 'soon_here', 'missed_now'];
const hostWhats = f => f.activity === 'judging' ? ['entered'] : f.activity === 'campaign' ? ['voted_gerald', 'voted_tobin'] : [];

const favOf = (G, n) => G.crops[n.fav] || G.crops[0];
const giftList = (G, n, kind) => (G.gifts.get(n.key.toLowerCase()) || { love: [], like: [], hate: [] })[kind];
function reactionOf(G, n, key) {
	for (const [kind, sec] of [['love', 'gift_love'], ['like', 'gift_like'], ['hate', 'gift_hate']])
		if (giftList(G, n, kind).some(k => k.toLowerCase() === key.toLowerCase())) return sec;
	return 'gift_neutral';
}

// The {variables} each situation really gets, with example values (the panel on the right can change them). These copy
// play.c: npc_say sets npc/fav/day/credits/rocks; selling adds amount and item; gifts add item; fest_vars sets the festival
// ones (fest_say adds npc); the finale adds the results; gift swaps set giver/receiver/item. A variable the game didn't set
// for a line shows whatever it was last set to (or stays as typed), so the checks warn about those.
function baseVars(G, n) {
	const fav = n ? favOf(G, n) : G.crops[1] || G.crops[0];
	return { npc: n ? n.name : 'Mira', fav: fav.plural, day: '12', credits: '840', rocks: String(G.rockCount || 12) };
}
function villagerVars(G, n, what) {
	const v = baseVars(G, n), fav = n ? favOf(G, n) : G.crops[1] || G.crops[0];
	if (what === 'sell') return { ...v, item: (G.crops.find(c => c !== fav) || fav).plural, amount: '34' };
	if (what === 'sell_favorite') return { ...v, item: fav.plural, amount: '51' };
	if (/^gift_(love|like|neutral|hate)$/.test(what)) return { ...v, item: 'Moon Crystal' };
	return v;
}
// talk: a villager says it (fest_say also sets {npc}); otherwise narration or a prop
function festVars(G, f, n, talk) {
	const v = { festival: f.name, opens: formatClock(f.opens), finale: formatClock(f.finale), host: G.npcs[f.host] ? G.npcs[f.host].name : '?', score: '42' };
	if (talk) v.npc = n ? n.name : 'Mira';
	if (f.activity === 'hunt' && f.huntItem) { v.item = (G.thing(f.huntItem) || { plural: f.huntItem }).plural; v.total = String(f.huntCount || 10); }
	if (f.activity === 'judging') v.entry = 'Lava Pepper';
	return v;
}
const sceneVars = (G, f) => !f ? {} : f.activity === 'campaign' ? { ...festVars(G, f, null, false), gerald_votes: '1', tobin_votes: '4' }
	: f.activity !== 'none' ? { ...festVars(G, f, null, false), winner: 'Wren', best: '12', place: '2nd', prize: '150' } : festVars(G, f, null, false);

// The "What you can type" table: what each {variable} is
const VAR_HELP = {
	npc: 'the name of whoever is talking', fav: 'their favourite crop (plural), e.g. Glowberries', day: 'today\'s day number',
	credits: 'how many credits you have', rocks: 'how many rocks there are (Pip\'s quest)', amount: 'the credits they paid you',
	festival: 'the festival\'s name', opens: 'when the gate opens, e.g. 17:00', finale: 'when the finale starts, e.g. 22:00',
	host: 'who runs the festival', score: 'your score in the activity', total: 'how many there are to find', entry: 'the crop you entered',
	winner: 'who won ("you" if you did)', best: 'the winning score', place: 'your place, e.g. 2nd', prize: 'the credits you won',
	gerald_votes: 'Gerald\'s vote count', tobin_votes: 'Tobin\'s vote count', giver: 'who gives the present', receiver: 'who gets it',
};
function itemHelp(slot) {
	if (!slot || !slot.vars || !('item' in slot.vars)) return 'an item: what it is depends on the situation';
	if (slot.mode === 'toast') return 'the present';
	if ('amount' in slot.vars) return 'what you sold (plural), or "everything"';
	if ('festival' in slot.vars) return 'what you\'re hunting for (plural)';
	return 'the thing you gave them';
}

function buildTree(G) {
	const D = G.doc, slots = new Map(), used = new Set(), roots = [];
	const group = (label, kids, extra) => ({ label, kids: kids.flat().filter(Boolean), ...extra });
	const leaf = s => {
		const id = s.kind === 'scene' ? 'scene:' + s.scene : s.sec.toLowerCase();
		if (!slots.has(id)) slots.set(id, { ...s, id, fb: s.fb || [], mode: s.mode || 'box', vars: s.vars || {}, checkVars: !s.unused });
		if (s.sec) used.add(s.sec.toLowerCase());
		return { label: s.label, slot: slots.get(id) };
	};
	const has = name => !!findOwn(D, name);
	const sceneNames = [...new Set(G.cs.says.map(s => s.scene))];
	const sceneLeaf = (name, label) => leaf({ kind: 'scene', scene: name, label: label || name, vars: sceneVars(G, festivalOfScene(G, name)),
		help: 'A cutscene from cutscenes.txt. Each say line is one text box. Only the words are edited here; who says it, the order, ' +
		      'walking and timing stay as they are (change those in cutscenes.txt, and watch it in the cutscene viewer).' });

	const villagerLeaf = (n, i, what) => {
		const [label, help] = VS[what] || [what.replace(/_/g, ' '), () => 'A section only this villager has.'];
		return leaf({ sec: `${n.key}.${what}`, fb: NOT_DEFAULT.has(what) ? [] : [`default.${what}`], label, help: help(G, n),
		              speaker: n.name, sprite: n.sheet, vars: villagerVars(G, n, what) });
	};
	const festVillagerLeaf = (f, n, what) => {
		const [label, help] = FW[what] || [what.replace(/_/g, ' '), 'A festival section only this villager has.'];
		return leaf({ sec: `${f.key}.${what}.${n.key}`, fb: [`${f.key}.${what}`, `festival.${what}`], label, help,
		              speaker: n.name, sprite: n.sheet, vars: festVars(G, f, n, true) });
	};
	const festVillagerKids = (f, n, i) => {
		const whats = [...TALKS, ...(f.host === i ? hostWhats(f) : [])];
		const pre = f.key.toLowerCase() + '.', suf = '.' + n.key.toLowerCase();
		for (const s of D.sections) {   // anything else written for this villager at this festival
			const l = s.name.toLowerCase();
			if (l.startsWith(pre) && l.endsWith(suf)) { const w = l.slice(pre.length, -suf.length); if (w && !w.includes('.') && !whats.includes(w) && !w.startsWith('prop')) whats.push(w); }
		}
		return whats.map(w => festVillagerLeaf(f, n, w));
	};

	// ---- Each villager ----
	G.npcs.forEach((n, i) => {
		const key = n.key.toLowerCase(), special = [];
		if (i === K_(G, 'PIP')) special.push('rocks_offer', 'rocks_reminder', 'rocks_done');
		if (i === K_(G, 'WREN')) special.push('first_fish');
		// (Any other [<villager>.<something>] is a section the game never asks for: it shows up under Other.)
		const itemGifts = D.sections.filter(s => s.name.toLowerCase().startsWith(key + '.gift.')).map(s => {
			const k = s.name.slice(key.length + 6), t = G.thing(k), r = reactionOf(G, n, k);
			return leaf({ sec: s.name, fb: [`${n.key}.${r}`, `default.${r}`], label: `Given ${t ? t.name : k}`, speaker: n.name, sprite: n.sheet,
			              help: `A reaction to ${t ? 'this one item' : `an item with the key "${k}"`}. It wins over their usual "${VS[r][0].toLowerCase()}" lines.`,
			              vars: { ...baseVars(G, n), item: t ? t.name : k }, giftKey: k });
		});
		const scenes = sceneNames.filter(sc => G.cs.says.some(s => s.scene === sc && s.who === key));
		roots.push(group(n.name, [
			group('Meeting', [...['first', 'before_elder', ...(i === K_(G, 'ELDER') ? ['all_met'] : [])].map(w => villagerLeaf(n, i, w)),
			      i === K_(G, 'ELDER') ? leaf({ sec: 'story.elder_gift', label: 'Giving you the farm', speaker: n.name, sprite: n.sheet,
			                                     help: 'The first time you talk to Tobin: he gives you the farm, the gate key, seeds and credits.' }) : null]),
			group('Chatting', GROUPS[1][1].map(w => villagerLeaf(n, i, w))),
			group('Selling', GROUPS[2][1].filter(w => w !== 'no_money' || n.noMoney || has(`${n.key}.no_money`)).map(w => villagerLeaf(n, i, w))),
			group('Gifts', [...GROUPS[3][1].map(w => villagerLeaf(n, i, w)), ...itemGifts, { label: '+ React to one item...', action: 'addGift', npc: i }]),
			special.length ? group('Quests and special moments', special.map(w => villagerLeaf(n, i, w))) : null,
			group('Festivals', G.festivals.map(f => group(f.name, festVillagerKids(f, n, i)))),
			scenes.length ? group('Cutscenes', scenes.map(sc => sceneLeaf(sc))) : null,
		], { who: i }));
	});

	// ---- Everyone: the [default.*] lines any villager without their own uses ----
	roots.push(group('Everyone (shared lines)', GROUPS.map(([label, whats]) => group(label, whats.filter(w => !NOT_DEFAULT.has(w)).map(w => {
		const [l, help] = VS[w];
		const text = SHARED_HELP[w] || help(G, { name: 'a villager', key: '', fav: 1 });
		return leaf({ sec: `default.${w}`, label: l, speaker: '(villager)', vars: villagerVars(G, null, w), shared: w,
		              help: text + ' Used by every villager who has no lines of their own here.' });
	})))));

	// ---- Festivals ----
	// The shared [festival.*] lines can play at any festival: {item}/{total} (hunts) and {entry} (judging) only at some
	const sharedFestVars = talk => { const f = G.festivals[0] || { name: 'Lava Fishing Derby', opens: 540, finale: 900, host: 0 }; const v = festVars(G, f, null, talk); delete v.item; delete v.total; delete v.entry; return v; };
	roots.push(group('Festivals', [
		...G.festivals.map(f => group(f.name, [
			group('Narration', NOTICES.map(w => leaf({ sec: `${f.key}.${w}`, fb: [`festival.${w}`], label: FW[w][0], help: FW[w][1], mode: 'notice', vars: festVars(G, f, null, false) }))),
			group('What everyone says', [...TALKS, ...hostWhats(f)].map(w => leaf({ sec: `${f.key}.${w}`, fb: [`festival.${w}`], label: FW[w][0], speaker: '(villager)',
				help: FW[w][1] + ' Used by every villager who has no lines of their own for this.', vars: festVars(G, f, null, true) }))),
			...G.npcs.map((n, i) => group(n.name, festVillagerKids(f, n, i))),
			f.props.length ? group('Props', f.props.map(p => leaf({ sec: `${f.key}.prop.${p.name}`, fb: [`${f.key}.prop`, 'festival.prop'],
				label: `Looking at the ${p.name.replace(/_/g, ' ')}`, help: `Pressing A at the "${p.name}" prop (festivals.txt).`, vars: festVars(G, f, null, false) }))) : null,
			group('Finale cutscenes', sceneNames.filter(sc => sc.toLowerCase().startsWith(f.key.toLowerCase() + '.')).map(sc => sceneLeaf(sc))),
		])),
		group('Every festival (shared lines)', [
			group('Narration', NOTICES.map(w => leaf({ sec: `festival.${w}`, label: FW[w][0], help: FW[w][1] + ' Used by any festival without its own.', mode: 'notice', vars: sharedFestVars(false) }))),
			group('What everyone says', [...TALKS, 'entered', 'voted_gerald', 'voted_tobin'].map(w => leaf({ sec: `festival.${w}`, label: FW[w][0], speaker: '(villager)',
				help: FW[w][1] + ' Used by any festival without its own.', vars: sharedFestVars(true) }))),
			leaf({ sec: 'festival.prop', label: 'Looking at a prop', help: 'Pressing A at any prop without lines of its own.', vars: sharedFestVars(false) }),
			leaf({ sec: 'festival.swap', label: 'Villagers swapping gifts', mode: 'toast', vars: { giver: 'Pip', receiver: 'Mira', item: 'Moon Crystal' },
			       help: 'A notification now and then on the grounds: one villager gives another a little present. {giver}, {receiver} and {item} are filled in. Only the first line is used.' }),
		]),
	]));

	// ---- Gerald and the rocks; the story ----
	roots.push(group('Gerald and the rocks', [
		leaf({ sec: 'gerald.first', label: 'Meeting Gerald', help: 'The first time you talk to Gerald (the G rock).' }),
		leaf({ sec: 'gerald.chatter', label: 'Talking to Gerald again', speaker: 'Gerald', help: 'Every time after the first.', vars: baseVars(G, null) }),
		leaf({ sec: 'aaron.rock', label: 'Aaron, the top-left rock', help: 'Pressing A at the top-left rock (map letter a), any time.' }),
		leaf({ sec: 'rock.hello', label: 'Saying hi to a rock', help: 'Pressing A at any other rock during Pip\'s rock quest.' }),
	]));
	roots.push(group('Story and your house', [
		leaf({ sec: 'story.intro', label: 'The very start', help: 'Narration when you start a new world.' }),
		leaf({ sec: 'story.elder_gift', label: 'Tobin gives you the farm', speaker: G.npcs[K_(G, 'ELDER')] ? G.npcs[K_(G, 'ELDER')].name : 'Tobin',
		       sprite: G.npcs[K_(G, 'ELDER')] ? G.npcs[K_(G, 'ELDER')].sheet : null,
		       help: 'The first time you talk to Tobin: he gives you the farm, the gate key, seeds and credits.' }),
		leaf({ sec: 'home.intro', label: 'First time inside the house', help: 'Shown once, the first time you go inside.' }),
		leaf({ sec: 'home.note', label: 'The note on the wall', speaker: 'Note', help: 'Pressing A at the note by the bed.' }),
		leaf({ sec: 'home.nap', label: 'Taking a nap', help: 'Lying down on the bed in the daytime.' }),
		leaf({ sec: 'fish.first_catch', label: 'Your first lava fish', help: 'Right after you catch your first fish.' }),
	]));

	// ---- Anything the game never asks for, and cutscenes outside the festivals ----
	const other = D.sections.filter(s => !used.has(s.name.toLowerCase()));
	const seen = new Set();
	const otherLeaves = other.filter(s => !seen.has(s.name.toLowerCase()) && seen.add(s.name.toLowerCase())).map(s => leaf({ sec: s.name, label: `[${s.name}]`, unused: true,
		help: 'The game never looks for a section with this name, so these lines are never shown. Is the name a typo, or for something not built yet?', vars: {} }));
	const otherScenes = sceneNames.filter(sc => !G.festivals.some(f => sc.toLowerCase().startsWith(f.key.toLowerCase() + '.'))).map(sc => sceneLeaf(sc));
	if (otherLeaves.length || otherScenes.length) roots.push(group('Other', [...otherLeaves, ...otherScenes]));

	G.tree = roots;
	G.slots = slots;
}
const K_ = (G, k) => G.K[k];
const festivalOfScene = (G, name) => G.festivals.find(f => name.toLowerCase().startsWith(f.key.toLowerCase() + '.')) || null;

// Which section the game would actually use for a slot right now
function resolve(G, slot) {
	if (slot.kind === 'scene') return null;
	for (const n of [slot.sec, ...slot.fb]) { const s = findLive(G.doc, n); if (s) return s; }
	return null;
}

// ================================================================================================
// Checks (the way the game reads things)
// ================================================================================================
function lineProblems(G, s, slot) {
	const out = [], bad = msg => out.push({ cls: 'w-bad', msg }), warn = msg => out.push({ cls: 'w-warn', msg });
	if (s[0] === '#') bad('starts with #, so the game reads it as a comment and skips it');
	else if (s[0] === '[') bad('starts with [, so the game reads it as the start of a new section');
	else if (s === '---') warn('a line of just --- splits this into two versions (use "Add a version" instead)');
	let i = 0;
	while ((i = s.indexOf('{', i)) >= 0) {
		const close = s.indexOf('}', i);
		if (close < 0) { warn('a { with no } after it: it shows as typed'); break; }
		const inner = s.slice(i + 1, close);
		if (inner.includes('{')) bad('a {variable} inside a {choice|...} isn\'t filled in (the game doesn\'t nest them)');
		else if (!inner.includes('|') && !G.knownVars.has(inner.toLowerCase())) warn(`the game never fills in {${inner}}, so it shows as typed`);
		else if (!inner.includes('|') && slot.checkVars && !Object.keys(slot.vars).some(k => k.toLowerCase() === inner.toLowerCase()))
			warn(`{${inner}} isn't filled in here: it would show whatever it was last set to (or {${inner}} as typed). See "What you can type"`);
		i = close + 1;
	}
	const vars = { ...slot.vars, ...V.over };
	const longest = expandVars(s, vars, 'longest');
	if (longest.length > 500) bad('too long: the game cuts a line off after 511 characters');
	if (slot.mode === 'toast') {
		const rows = wrapText(longest, G.K.TOAST_SCALE, G.K.TOAST_WIDTH).split('\n').length;
		if (rows > 2) warn(`needs ${rows} rows; notifications show 2`);
	} else {
		const rows = wrapText(longest, G.K.BOX_TEXT_SCALE, G.K.BOX_TEXT_WIDTH).split('\n').length;
		if (rows > 3) warn(`needs ${rows} rows at its longest; the text box shows 3 (split it over two lines)`);
	}
	return out;
}
function entryProblems(G, e, slot) {
	const ls = entryLines(e), out = [];
	const max = Math.min(G.K.MAX_BOXES, G.K.limits.MAX_ENTRY_LINES);
	if (ls.length > max) out.push({ cls: 'w-bad', msg: `${ls.length} boxes: the game plays only the first ${max}` });
	if ((slot.mode === 'notice' || slot.mode === 'toast') && ls.length > 1) out.push({ cls: 'w-warn', msg: 'only the first line of each version is used here' });
	return out;
}

// Every problem in both files: { cls, msg, where, slotId, entry, box }
function allProblems(G) {
	const out = [], D = G.doc, bySec = new Map();
	for (const s of G.slots.values()) if (s.sec && !bySec.has(s.sec.toLowerCase())) bySec.set(s.sec.toLowerCase(), s);
	for (const w of D.warnings) out.push({ cls: 'w-bad', msg: w.msg, where: `dialogue.txt line ${w.line}` });
	const live = new Set();
	for (const sec of D.sections) {
		const l = sec.name.toLowerCase(), slot = bySec.get(l) || { vars: {}, mode: 'box', id: l };
		if (sectionLines(sec) > 0) {
			if (live.has(l)) out.push({ cls: 'w-warn', msg: `there are two [${sec.name}] sections with lines: the game only uses the first`, where: `[${sec.name}]`, slotId: slot.id });
			live.add(l);
		}
		const gm = l.match(/^(\w+)\.gift\.(.+)$/);
		if (gm && !G.thing(gm[2])) out.push({ cls: 'w-warn', msg: `no crop or item has the key "${gm[2]}" (items.txt), so this never plays`, where: `[${sec.name}]`, slotId: slot.id });
		sec.entries.forEach((e, ei) => {
			for (const p of entryProblems(G, e, slot)) out.push({ ...p, where: `[${sec.name}] version ${ei + 1}`, slotId: slot.id, entry: ei });
			e.lines.forEach((raw, bi) => { const s = raw.trim(); if (s) for (const p of lineProblems(G, s, slot)) out.push({ ...p, where: `[${sec.name}] version ${ei + 1}, line ${bi + 1}`, slotId: slot.id, entry: ei, box: bi }); });
		});
	}
	for (const s of G.cs.says) {
		const slot = G.slots.get('scene:' + s.scene) || { vars: {}, mode: 'box' };
		for (const p of lineProblems(G, s.text.trim(), slot)) out.push({ ...p, where: `cutscene ${s.scene}, line ${s.line}`, slotId: slot.id, say: G.cs.says.indexOf(s) });
	}
	const L = G.K.limits, nSec = D.sections.length, nEnt = D.sections.reduce((n, s) => n + s.entries.filter(e => entryLines(e).length).length, 0),
	      nLines = D.sections.reduce((n, s) => n + sectionLines(s), 0);
	if (nSec > L.MAX_SECTIONS) out.push({ cls: 'w-bad', msg: `${nSec} sections: the game reads only ${L.MAX_SECTIONS} (MAX_SECTIONS in content.c)`, where: 'dialogue.txt' });
	if (nEnt > L.MAX_ENTRIES) out.push({ cls: 'w-bad', msg: `${nEnt} versions: the game reads only ${L.MAX_ENTRIES} (MAX_ENTRIES in content.c)`, where: 'dialogue.txt' });
	if (nLines > L.MAX_LINES) out.push({ cls: 'w-bad', msg: `${nLines} lines: the game reads only ${L.MAX_LINES} (MAX_LINES in content.c)`, where: 'dialogue.txt' });
	G.usage = { nSec, nEnt, nLines };
	return out;
}

// ================================================================================================
// The preview: the 3DS top screen with the text box, as play.c draws it (a PC font stands in for the 3DS one)
// ================================================================================================
function drawPreview(G, ctx, item) {
	const K = G.K, W = K.TOP_W, H = K.TOP_H;
	ctx.imageSmoothingEnabled = false;
	ctx.clearRect(0, 0, W, H);
	if (!item) { ctx.fillStyle = '#15131f'; ctx.fillRect(0, 0, W, H); drawText(ctx, 'Pick a line to see it here', W / 2, H / 2 - 8, 0.5, [154, 147, 181, 255], 'center'); return; }
	const vars = { ...item.vars, ...V.over };
	const text = expandVars(item.text, vars, V.pick === 'longest' ? 'longest' : V.roll);
	if (item.mode === 'toast') {   // a notification at the top of the bottom screen
		ctx.fillStyle = css(G.col.bottom_bg || [36, 40, 56, 255]); ctx.fillRect(0, 0, W, H);
		const x0 = (W - K.BOT_W) / 2;
		ctx.fillStyle = '#0d0c13'; ctx.fillRect(0, 0, x0, H); ctx.fillRect(W - x0, 0, x0, H);
		ctx.fillStyle = 'rgba(0,0,0,0.35)'; ctx.fillRect(x0, 0, K.BOT_W, 56);
		const t = wrapText(text, K.TOAST_SCALE, K.TOAST_WIDTH);
		drawText(ctx, t, W / 2, t.includes('\n') ? 14 : 22, K.TOAST_SCALE, G.col.accent || [250, 214, 110, 255], 'center');
		drawText(ctx, '(a notification on the bottom screen)', W / 2, 120, 0.45, G.col.hud_dim, 'center');
		return;
	}
	// A plain stand-in for the world behind the box: night sky, ground, and whoever is talking
	const sky = ctx.createLinearGradient(0, 0, 0, 150);
	sky.addColorStop(0, '#0e0d1c'); sky.addColorStop(1, '#2b2747');
	ctx.fillStyle = sky; ctx.fillRect(0, 0, W, 150);
	ctx.fillStyle = '#3d3852'; ctx.fillRect(0, 120, W, H - 120);
	ctx.fillStyle = '#4a4463'; for (let x = 0; x < W; x += 16) ctx.fillRect(x + ((x / 16) % 2) * 4, 128 + ((x / 16) % 3) * 5, 3, 2);
	if (item.sprite !== null && item.sprite !== undefined) ctx.drawImage(G.img.chars, item.sprite * 48, 0, 16, 16, W / 2 - 32, 66, 64, 64);
	drawPanel(ctx, G.img.ui, 0, 8, 158, W - 16, 74, K.UI_CELL, K.UI_CORNER, K.UI_SCALE);
	if (item.speaker) {
		drawPanel(ctx, G.img.ui, 1, 16, 144, textWidth(item.speaker, 0.5) + 16, 20, K.UI_CELL, K.UI_CORNER, K.UI_SCALE);
		drawText(ctx, item.speaker, 24, 146, 0.5, G.col.name_text);
	}
	const wrapped = wrapText(text, K.BOX_TEXT_SCALE, K.BOX_TEXT_WIDTH);
	drawText(ctx, wrapped, 20, 166, K.BOX_TEXT_SCALE, G.col.box_text);
	if (wrapped.split('\n').length > 3) {   // the game would run off the bottom of the box
		ctx.strokeStyle = '#ff5c7a'; ctx.lineWidth = 2; ctx.strokeRect(9, 159, W - 18, 72);
	} else {
		const per = Math.floor(G.img.ui.width / 16);   // ICON_MORE, ui.png cell 9
		ctx.drawImage(G.img.ui, (9 % per) * 16, Math.floor(9 / per) * 16, 16, 16, W - 34, 210, 16, 16);
	}
}

// ================================================================================================
// The page
// ================================================================================================
const V = {
	fs: null, G: null, slot: null, path: null, open: new Set(JSON.parse(localStorage.getItem('mv-de-open') || '[]')),
	sel: null,          // { entry, box } or { say }
	roll: 0, pick: 'step', over: {},
	stamps: {}, warnedChange: false, problems: [],
};
function status(msg, cls) { const el = $('status'); el.textContent = msg; el.className = cls || ''; }
const saveOpen = () => localStorage.setItem('mv-de-open', JSON.stringify([...V.open]));

const dirtyDialogue = () => V.G && serializeDialogue(V.G.doc) !== V.G.base.dialogue;
const dirtyCutscenes = () => V.G && serializeSays(V.G.cs) !== V.G.base.cutscenes;
const isDirty = () => dirtyDialogue() || dirtyCutscenes();

async function openGame(fs, keep) {
	const G = await readGame(fs);
	V.fs = fs; V.G = G; V.warnedChange = false;
	V.stamps = {};
	if (fs.modified) for (const p of EDITED) V.stamps[p] = await fs.modified(p);
	$('start').style.display = 'none';
	['btnReload', 'search'].forEach(id => $(id).disabled = false);
	const want = keep && V.slot ? V.slot.id : null;
	V.slot = want && G.slots.get(want) ? G.slots.get(want) : null;
	if (!V.slot) V.sel = null;
	refreshAll();
	status(`Opened ${fs.name}: ${G.doc.sections.length} dialogue sections, ${G.cs.says.length} cutscene lines.` +
	       (G.mixedEol ? ' dialogue.txt mixes line endings; saving will make them all the same.' : ''), 'w-ok');
}

function refreshAll() {
	V.problems = allProblems(V.G);
	renderTree();
	renderEditor();
	renderSide();
	markDirty();
}
let refreshTimer = 0;
function refreshSoon() {   // after typing: the tree's marks and the problem list can wait a moment
	clearTimeout(refreshTimer);
	refreshTimer = setTimeout(() => { V.problems = allProblems(V.G); renderTree(); renderProblems(); markDirty(); }, 300);
	markDirty();
}
function markDirty() {
	const d = isDirty();
	$('btnSave').disabled = !d;
	$('btnSave').textContent = d ? 'Save' : 'Saved';
	document.title = (d ? '* ' : '') + 'Meadowvale Dialogue Editor';
}

// ---- Tree ----
function nodeMatches(G, nd, q) {
	if (nd.label.toLowerCase().includes(q)) return true;
	if (nd.kids) return nd.kids.some(k => nodeMatches(G, k, q));
	const s = nd.slot;
	if (!s) return false;
	if (s.kind === 'scene') return G.cs.says.some(x => x.scene === s.scene && x.text.toLowerCase().includes(q)) || s.scene.toLowerCase().includes(q);
	if (s.sec.toLowerCase().includes(q)) return true;
	const own = findOwn(G.doc, s.sec);
	return !!own && own.entries.some(e => e.lines.some(l => l.toLowerCase().includes(q)));
}
function slotState(G, s) {
	if (s.kind === 'scene') return { cls: 'own', count: G.cs.says.filter(x => x.scene === s.scene).length, tip: 'cutscene lines' };
	const own = findLive(G.doc, s.sec);
	if (own) return { cls: s.unused ? 'unused' : 'own', count: own.entries.filter(e => entryLines(e).length).length, tip: `${own.entries.length} version(s) in [${own.name}]` };
	const r = resolve(G, s);
	return r ? { cls: 'fallback', count: 0, tip: `nothing of its own: uses [${r.name}]` } : { cls: 'none', count: 0, tip: 'nothing written: nothing is said' };
}
function renderTree() {
	const G = V.G, box = $('tree'), q = $('search').value.trim().toLowerCase();
	const scroll = box.scrollTop;
	box.innerHTML = '';
	const probSlots = new Set(V.problems.map(p => p.slotId).filter(Boolean));
	const hasProb = nd => nd.kids ? nd.kids.some(hasProb) : nd.slot && probSlots.has(nd.slot.id);
	const walk = (nodes, depth, path) => {
		for (const nd of nodes) {
			const id = path + '/' + nd.label;
			if (q && !nodeMatches(G, nd, q)) continue;
			const pad = `padding-left:${8 + depth * 14}px`;
			if (nd.kids) {
				const open = q ? true : V.open.has(id);
				box.append(h('div', { cls: 'tn grp' + (depth === 0 ? ' top' : ''), style: pad, onclick: () => { V.open.has(id) ? V.open.delete(id) : V.open.add(id); saveOpen(); renderTree(); } },
					h('span', { cls: 'car' }, open ? '\u25BE' : '\u25B8'), nd.label, hasProb(nd) ? h('span', { cls: 'bang', title: 'something in here needs a look' }, '!') : null));
				if (open) walk(nd.kids, depth + 1, id);
			} else if (nd.action) {
				box.append(h('div', { cls: 'tn act' + (V.path === id ? ' sel' : ''), style: pad, onclick: () => { V.slot = null; V.path = id; V.action = nd; V.sel = null; renderTree(); renderEditor(); renderSide(); } }, nd.label));
			} else {
				const st = slotState(G, nd.slot);
				box.append(h('div', { cls: `tn leaf ${st.cls}` + (V.slot && V.slot.id === nd.slot.id ? ' sel' : ''), style: pad, title: st.tip,
				                      onclick: () => selectSlot(nd.slot, id) },
					h('span', { cls: 'dot' }), h('span', { cls: 'lbl' }, nd.label),
					probSlots.has(nd.slot.id) ? h('span', { cls: 'bang' }, '!') : null,
					st.count ? h('span', { cls: 'cnt' }, st.count) : null));
			}
		}
	};
	walk(G.tree, 0, '');
	if (!box.children.length) box.append(h('div', { cls: 'hint', style: 'padding:10px' }, 'Nothing matches.'));
	box.scrollTop = scroll;
}
function selectSlot(slot, path) {
	V.slot = slot; V.path = path || V.path; V.action = null; V.roll = 0;
	V.sel = slot.kind === 'scene' ? { say: 0 } : { entry: 0, box: 0 };
	renderTree(); renderEditor(); renderSide();
}
// Open the tree down to a slot (for links between slots and the problem list)
function goToSlot(id, sel) {
	const G = V.G, slot = G.slots.get(id);
	if (!slot) return;
	const find = (nodes, path) => {
		for (const nd of nodes) {
			const p = path + '/' + nd.label;
			if (nd.slot && nd.slot.id === id) return [p];
			if (nd.kids) { const r = find(nd.kids, p); if (r) return [p, ...r]; }
		}
		return null;
	};
	const chain = find(G.tree, '') || [];
	chain.slice(0, -1).forEach(p => V.open.add(p));
	saveOpen();
	$('search').value = '';
	selectSlot(slot, chain[chain.length - 1]);
	if (sel) { V.sel = sel; renderEditor(); renderSide(); }
	const s = document.querySelector('#tree .sel');
	if (s) s.scrollIntoView({ block: 'center' });
}

// ---- Editor (middle) ----
function autoGrow(ta) { ta.style.height = 'auto'; ta.style.height = (ta.scrollHeight + 2) + 'px'; }
function caretLine(ta) { return ta.value.slice(0, ta.selectionStart).split('\n').length - 1; }

function renderEditor() {
	const G = V.G, box = $('editor');
	box.innerHTML = '';
	if (V.action && V.action.action === 'addGift') return renderAddGift(box, V.action);
	const slot = V.slot;
	if (!slot) {
		box.append(h('div', { cls: 'empty' },
			h('h2', {}, 'Pick something on the left'),
			h('p', {}, 'Open a villager (or Everyone, Festivals, Gerald, the Story) and choose a situation. Filled dots have lines of their own; hollow dots borrow someone else\'s lines; ! marks something to look at.'),
			h('p', {}, 'Each line you type is one text box. A situation can have several versions, and the game picks one at random each time.')));
		return;
	}
	const crumbs = (V.path || '').split('/').filter(Boolean);
	box.append(h('div', { cls: 'crumbs' }, crumbs.slice(0, -1).join('  \u203A  ')));
	box.append(h('h2', {}, slot.label, slot.sec ? h('code', { cls: 'secname' }, `[${slot.sec}]`) : h('code', { cls: 'secname' }, slot.scene)));
	box.append(h('p', { cls: 'help' }, slot.help || ''));
	if (slot.kind === 'scene') return renderScene(box, slot);

	const own = findOwn(G.doc, slot.sec);
	if (own) {
		const desc = sectionDesc(G.doc, own);
		if (desc.length) box.append(h('p', { cls: 'hint' }, 'Comment above it in the file: ', h('i', {}, desc.join(' / '))));
		const fbSec = slot.fb.map(n => findLive(G.doc, n)).find(Boolean);
		if (fbSec) box.append(h('p', { cls: 'hint' }, 'Without these, the game would use ', link(fbSec.name), '.'));
		own.entries.forEach((e, ei) => box.append(entryCard(G, slot, own, e, ei)));
		const bar = h('div', { cls: 'row' },
			h('button', { cls: 'primary', onclick: () => { own.entries.push({ notes: [], lines: [''] }); own.dirty = true; V.sel = { entry: own.entries.length - 1, box: 0 }; changed(true); focusEntry(own.entries.length - 1); } }, '+ Add a version'),
			(slot.fb.length || slot.unused) ? h('button', { onclick: () => {
				const msg = fbSec ? `Remove [${own.name}]? The game will use [${fbSec.name}] here instead.` : `Remove [${own.name}]? Nothing will be said here then.`;
				if (!confirm(msg)) return;
				removeSection(G.doc, own); rebuild(); } }, fbSec ? 'Remove (use the shared lines again)' : 'Remove this section') : null);
		box.append(bar);
		if (own.entries.length > 1) box.append(h('p', { cls: 'hint' }, `The game picks one of these ${own.entries.length} versions at random (never the same one twice in a row).`));
	} else {
		const r = resolve(G, slot);
		const who = slot.speaker && slot.speaker[0] !== '(' ? slot.speaker : null;
		box.append(h('div', { cls: 'missing' },
			h('p', {}, r ? [`${who ? who + ' has' : 'There are'} no lines of ${who ? 'their' : 'its'} own here, so the game uses `, link(r.name), ' (shown below, read only).']
			              : 'Nothing is written for this yet, so nothing is said.'),
			h('div', { cls: 'row' },
				r ? h('button', { cls: 'primary', onclick: () => makeOwn(slot, r) }, who ? `Write lines just for ${who} (start from these)` : 'Write lines of its own (start from these)') : null,
				h('button', { cls: r ? '' : 'primary', onclick: () => makeOwn(slot, null) }, r ? 'Start from nothing' : 'Write lines for this'))));
		if (r) r.entries.forEach((e, ei) => box.append(h('div', { cls: 'entry ro' + (V.sel && V.sel.entry === ei ? ' cur' : ''), onclick: () => { V.sel = { entry: ei, box: 0 }; renderSide(); renderEditor(); } },
			h('div', { cls: 'ehead' }, `Version ${ei + 1} of ${r.entries.length}`), h('pre', {}, entryLines(e).join('\n')))));
	}
}
function link(name) {
	const id = name.toLowerCase();
	return V.G.slots.has(id) ? h('a', { href: '#', onclick: ev => { ev.preventDefault(); goToSlot(id); } }, `[${name}]`) : h('code', {}, `[${name}]`);
}
function makeOwn(slot, from) {
	const entries = from ? from.entries.map(e => ({ notes: [], lines: entryLines(e).slice() })) : [{ notes: [], lines: [''] }];
	addSection(V.G.doc, slot.sec, entries);
	rebuild();
	focusEntry(0);
}
function rebuild() {   // the sections changed: the tree, slots and everything else follow
	const id = V.slot && V.slot.id;
	buildTree(V.G);
	V.slot = id ? V.G.slots.get(id) || null : null;
	refreshAll();
}
function changed(redraw) {
	if (redraw) renderEditor();
	renderPreview();
	refreshSoon();
}
function focusEntry(ei) {
	const ta = document.querySelectorAll('#editor textarea.lines')[ei];
	if (ta) { ta.focus(); ta.selectionStart = ta.selectionEnd = ta.value.length; ta.scrollIntoView({ block: 'nearest' }); }
}

function entryCard(G, slot, sec, e, ei) {
	const n = sec.entries.length;
	const probs = h('div', { cls: 'probs' });
	const showProbs = () => {
		probs.innerHTML = '';
		for (const p of entryProblems(G, e, slot)) probs.append(h('div', { cls: p.cls }, p.msg));
		e.lines.forEach((raw, bi) => { const s = raw.trim(); if (s) for (const p of lineProblems(G, s, slot)) probs.append(h('div', { cls: p.cls }, `Line ${bi + 1}: ${p.msg}`)); });
	};
	const ta = h('textarea', { cls: 'lines', spellcheck: 'true', rows: Math.max(1, e.lines.length), placeholder: 'Type what they say. Each line is one text box.' });
	ta.value = e.lines.join('\n');
	const pickBox = () => { V.sel = { entry: ei, box: caretLine(ta) }; document.querySelectorAll('#editor .entry').forEach((c, i) => c.classList.toggle('cur', i === ei)); renderPreview(); };
	ta.oninput = () => { e.lines = ta.value.split('\n'); sec.dirty = true; autoGrow(ta); showProbs(); pickBox(); refreshSoon(); };
	ta.onclick = ta.onkeyup = ta.onfocus = pickBox;
	requestAnimationFrame(() => autoGrow(ta));
	const note = h('input', { type: 'text', cls: 'note', placeholder: 'A note for yourself (saved as a # comment, never shown in the game)', value: e.notes.join(' / ') });
	note.oninput = () => { e.notes = note.value.trim() ? [note.value] : []; sec.dirty = true; refreshSoon(); };
	const move = d => { const j = ei + d; if (j < 0 || j >= n) return; [sec.entries[ei], sec.entries[j]] = [sec.entries[j], sec.entries[ei]]; sec.dirty = true; V.sel = { entry: j, box: 0 }; changed(true); };
	const card = h('div', { cls: 'entry' + (V.sel && V.sel.entry === ei ? ' cur' : '') },
		h('div', { cls: 'ehead' }, h('b', {}, n > 1 ? `Version ${ei + 1} of ${n}` : 'Lines'),
			h('span', { cls: 'tools' },
				h('button', { title: 'Move up', disabled: ei === 0, onclick: () => move(-1) }, '\u2191'),
				h('button', { title: 'Move down', disabled: ei === n - 1, onclick: () => move(1) }, '\u2193'),
				h('button', { title: 'Make a copy of this version', onclick: () => { sec.entries.splice(ei + 1, 0, { notes: [], lines: e.lines.slice() }); sec.dirty = true; V.sel = { entry: ei + 1, box: 0 }; changed(true); } }, 'Copy'),
				h('button', { title: 'Delete this version', onclick: () => { if (entryLines(e).length && !confirm('Delete this version?')) return; sec.entries.splice(ei, 1); sec.dirty = true; V.sel = { entry: Math.max(0, ei - 1), box: 0 }; changed(true); } }, 'Delete'))),
		ta, note, probs);
	showProbs();
	return card;
}

function renderScene(box, slot) {
	const G = V.G, says = G.cs.says.map((s, i) => ({ s, i })).filter(x => x.s.scene === slot.scene);
	box.append(h('p', { cls: 'hint' }, 'Tip: the cutscene viewer reloads by itself when you save, so you can watch the scene with your new lines.'));
	const name = who => { const n = G.npcs.find(n => n.key.toLowerCase() === who); return n ? n.name : who === 'player' || who === 'you' ? 'You' : who === 'narrator' ? '(narration)' : who; };
	for (const { s, i } of says) {
		const probs = h('div', { cls: 'probs' });
		const show = () => { probs.innerHTML = ''; for (const p of lineProblems(G, s.text.trim(), slot)) probs.append(h('div', { cls: p.cls }, p.msg)); };
		const inp = h('textarea', { cls: 'sayline', rows: 1, spellcheck: 'true' });
		inp.value = s.text;
		const pick = () => { V.sel = { say: i }; document.querySelectorAll('#editor .say').forEach(c => c.classList.toggle('cur', c.dataset.i === String(i))); renderPreview(); };
		inp.oninput = () => { s.text = inp.value.replace(/\n/g, ' '); if (inp.value.includes('\n')) inp.value = s.text; autoGrow(inp); show(); pick(); refreshSoon(); };
		inp.onclick = inp.onfocus = pick;
		requestAnimationFrame(() => autoGrow(inp));
		const row = h('div', { cls: 'say' + (V.sel && V.sel.say === i ? ' cur' : ''), 'data-i': i }, h('span', { cls: 'who' + (s.text !== s.orig ? ' edited' : '') }, name(s.who)), h('div', {}, inp, probs));
		show();
		box.append(row);
	}
}

function renderAddGift(box, act) {
	const G = V.G, n = G.npcs[act.npc];
	const taken = new Set(G.doc.sections.map(s => s.name.toLowerCase()));
	box.append(h('h2', {}, `${n.name}: react to one item`));
	box.append(h('p', { cls: 'help' }, `Lines for when you give ${n.name} one particular crop or item. They win over the usual love / like / hate lines. ` +
		`(Whether ${n.name} loves, likes or hates it is set in gifts.txt.)`));
	const sel = h('select', {});
	for (const t of G.things) {
		const sec = `${n.key}.gift.${t.key}`;
		if (taken.has(sec.toLowerCase())) continue;
		const r = VS[reactionOf(G, n, t.key)][0].toLowerCase();
		sel.append(h('option', { value: t.key }, `${t.name}  (${t.crop ? 'crop' : 'item'}; ${r})`));
	}
	if (!sel.options.length) { box.append(h('p', {}, `${n.name} already has a reaction to every crop and item.`)); return; }
	box.append(h('div', { cls: 'row' }, sel, h('button', { cls: 'primary', onclick: () => {
		const t = G.thing(sel.value), r = reactionOf(G, n, t.key), from = findLive(G.doc, `${n.key}.${r}`) || findLive(G.doc, `default.${r}`);
		const name = `${n.key}.gift.${t.key}`;
		addSection(G.doc, name, from ? from.entries.map(e => ({ notes: [], lines: entryLines(e).slice() })) : [{ notes: [], lines: [''] }]);
		buildTree(G);
		goToSlot(name.toLowerCase(), { entry: 0, box: 0 });
		refreshAll();
		focusEntry(0);
	} }, 'Add')));
	box.append(h('p', { cls: 'hint' }, 'It starts as a copy of their usual reaction, ready to change.'));
}

// ---- Right side: preview, variables, problems ----
function previewItems() {   // every box of the slot in order, for stepping through
	const G = V.G, slot = V.slot, out = [];
	if (!slot) return out;
	const base = { vars: slot.vars, mode: slot.mode, speaker: slot.speaker, sprite: slot.sprite };
	if (slot.kind === 'scene') {
		G.cs.says.forEach((s, i) => {
			if (s.scene !== slot.scene) return;
			const n = G.npcs.find(n => n.key.toLowerCase() === s.who);
			const player = s.who === 'player' || s.who === 'you';
			out.push({ ...base, text: s.text.trim(), sel: { say: i }, speaker: n ? n.name : player ? 'You' : null, sprite: n ? n.sheet : player ? G.K.PLAYER_SHEET : null, label: `line ${s.line}` });
		});
		return out;
	}
	const sec = findOwn(G.doc, slot.sec) || resolve(G, slot);
	if (!sec) return out;
	sec.entries.forEach((e, ei) => {
		const ls = e.lines.map(l => l.trim());
		ls.forEach((t, bi) => { if (t || ls.length === 1) out.push({ ...base, text: t, sel: { entry: ei, box: bi }, label: `version ${ei + 1} of ${sec.entries.length}, line ${bi + 1}` }); });
	});
	return out;
}
function currentIndex(items) {
	const s = V.sel;
	if (!s) return 0;
	let k = items.findIndex(it => (s.say !== undefined ? it.sel.say === s.say : it.sel.entry === s.entry && it.sel.box === s.box));
	if (k < 0 && s.entry !== undefined) k = items.findIndex(it => it.sel.entry === s.entry && it.sel.box >= s.box);
	if (k < 0 && s.entry !== undefined) k = items.findIndex(it => it.sel.entry === s.entry);
	return Math.max(0, k);
}
function renderPreview() {
	const items = previewItems(), k = currentIndex(items), it = items[k];
	drawPreview(V.G, $('pv').getContext('2d'), it && it.text !== '' ? it : it ? { ...it, text: '(an empty line: the game skips it)' } : null);
	$('pvInfo').textContent = it ? `${it.label[0].toUpperCase() + it.label.slice(1)}  (box ${k + 1} of ${items.length} here)` : '';
	$('btnPrev').disabled = $('btnNext').disabled = items.length < 2;
}
function stepPreview(d) {
	const items = previewItems();
	if (!items.length) return;
	const k = (currentIndex(items) + d + items.length) % items.length;
	V.sel = { ...items[k].sel };
	document.querySelectorAll('#editor .entry').forEach((c, i) => c.classList.toggle('cur', V.sel.entry === i));
	document.querySelectorAll('#editor .say').forEach(c => c.classList.toggle('cur', c.dataset.i === String(V.sel.say)));
	renderPreview();
}
function renderVars() {
	const box = $('vars'), slot = V.slot;
	box.innerHTML = '';
	if (!slot) return;
	const vars = { ...slot.vars, ...V.over };
	for (const k of Object.keys(slot.vars).sort()) {
		const inp = h('input', { type: 'text', value: vars[k] });
		inp.oninput = () => { V.over[k] = inp.value; renderPreview(); };
		box.append(h('label', {}, `{${k}}`), inp);
	}
}
function renderProblems() {
	const box = $('problems'), P = V.problems;
	box.innerHTML = '';
	$('probCount').textContent = P.length ? `(${P.length})` : '';
	if (!P.length) { box.append(h('div', { cls: 'w-ok' }, 'No problems found.')); }
	for (const p of P.slice(0, 200)) box.append(h('div', { cls: 'prob ' + p.cls, onclick: () => p.slotId && goToSlot(p.slotId, p.say !== undefined ? { say: p.say } : { entry: p.entry || 0, box: p.box || 0 }) },
		h('span', { cls: 'where' }, p.where), ' ', p.msg));
	if (P.length > 200) box.append(h('div', { cls: 'hint' }, `...and ${P.length - 200} more.`));
	const u = V.G.usage, L = V.G.K.limits;
	$('usage').textContent = `dialogue.txt uses ${u.nSec} of ${L.MAX_SECTIONS} sections, ${u.nEnt} of ${L.MAX_ENTRIES} versions, ${u.nLines} of ${L.MAX_LINES} lines.`;
}
// "What you can type": the tricks, then every {variable}, marking the ones this situation gets. Clicking one types it
// into the line you were last in.
function renderCheat() {
	const box = $('cheat'), slot = V.slot;
	box.innerHTML = '';
	const ins = (text, sel) => h('button', { cls: 'ins', title: 'Type this into the line you were last in', onclick: () => insertText(text, sel) }, 'Insert');
	const row = (code, what, extra, cls) => h('tr', { cls }, h('td', {}, h('code', {}, code)), h('td', {}, what), h('td', {}, extra || ''));
	box.append(h('table', {},
		row('{one|two|three}', 'Picks one of the options at random, each time the line is shown. Any number of options, split by |.', ins('{one|two|three}', 'one|two|three')),
		row('Enter', 'A new line is a new text box: the player presses A to see the next one.'),
		row('+ Add a version', 'Another whole version of what they say. The game picks one version at random (never the same one twice in a row).'),
		row('Note', 'The box under each version: a note for yourself, saved as a # comment. The game ignores it.')));
	const here = slot ? slot.vars : {};
	const names = [...V.G.knownVars].sort((a, b) => (b in here) - (a in here) || a.localeCompare(b));
	box.append(h('div', { cls: 'cheat-sub' }, 'Words the game fills in', slot ? h('span', { cls: 'hint' }, ` (green ones work in "${slot.label}")`) : null));
	const varRow = k => {
		const tr = row(`{${k}}`, k === 'item' ? itemHelp(slot) : VAR_HELP[k] || '',
		               slot ? (k in here ? h('span', { cls: 'w-ok' }, 'works here') : h('span', { cls: 'hint' }, 'not here')) : '', slot && !(k in here) ? 'off' : '');
		const code = tr.querySelector('code');
		code.onclick = () => insertText(`{${k}}`);
		code.title = 'Click to type it into the line you were last in';
		return tr;
	};
	const yes = slot ? names.filter(k => k in here) : names, no = slot ? names.filter(k => !(k in here)) : [];
	if (slot && !yes.length) box.append(h('div', { cls: 'hint' }, 'The game fills in no {words} for this one.'));
	box.append(h('table', {}, yes.map(varRow)));
	if (no.length) box.append(h('details', {}, h('summary', { cls: 'hint' }, `${no.length} more that only work in other situations`), h('table', {}, no.map(varRow))));
	box.append(h('div', { cls: 'cheat-sub' }, 'Avoid'));
	box.append(h('table', {},
		row('# or [ at the start', 'The game reads a line starting with # as a comment and [ as a new section.'),
		row('{a {npc} b|c}', 'A {word} inside a {choice} isn\'t filled in. Put it outside: {npc}, {hi|hello}.'),
		row('Long lines', 'The text box holds 3 rows. The preview and the checks tell you when a line runs over.')));
}
// Remember the last line you were typing in, and where, for the Insert buttons
document.addEventListener('focusin', e => { if (e.target.matches && e.target.matches('#editor textarea')) V.lastInput = e.target; });
function insertText(text, select) {
	const ta = V.lastInput;
	if (!ta || !document.body.contains(ta)) { status('Click into a line first, then Insert puts it where your cursor is.', 'w-warn'); return; }
	const start = ta.selectionStart, end = ta.selectionEnd;
	ta.focus();
	ta.setRangeText(text, start, end, 'end');
	if (select) { const at = start + text.indexOf(select); ta.setSelectionRange(at, at + select.length); }
	ta.dispatchEvent(new Event('input'));
}
function renderSide() { renderPreview(); renderCheat(); renderVars(); renderProblems(); }

// ---- Files ----
async function save() {
	if (!V.G || !isDirty()) return;
	const G = V.G, todo = [];
	if (dirtyDialogue()) todo.push(['romfs/dialogue.txt', serializeDialogue(G.doc)]);
	if (dirtyCutscenes()) todo.push(['romfs/cutscenes.txt', serializeSays(G.cs)]);
	try {
		if (V.fs.modified) for (const [p] of todo) {
			if ((await V.fs.modified(p)) !== V.stamps[p] &&
			    !confirm(`${p} was changed by another program since this page read it. Save anyway, replacing those changes?`)) return;
		}
		for (const [p, t] of todo) {
			await V.fs.writeText(p, t);
			need((await V.fs.readText(p)) === t, `${p} didn't read back the same after saving`);
		}
		await openGame(V.fs, true);
		status(`Saved ${todo.map(t => t[0].replace('romfs/', '')).join(' and ')}. Rebuild the game (make cia) to play with the new lines.`, 'w-ok');
	} catch (err) { status('Could not save: ' + err.message, 'w-bad'); alert('Could not save: ' + err.message); }
}
async function pickFolder() {
	try {
		const dir = await window.showDirectoryPicker({ id: 'meadowvale', mode: 'readwrite' });
		try { await idb.set('dir', dir); } catch (e) { /* fine */ }
		await openGame(await dirProvider(dir));
	} catch (err) { if (err.name !== 'AbortError') { status('Could not open: ' + err.message, 'w-bad'); alert(err.message); } }
}
async function reopen() {
	const dir = await idb.get('dir');
	if (!dir) return pickFolder();
	try {
		if ((await dir.requestPermission({ mode: 'readwrite' })) !== 'granted') return;
		await openGame(await dirProvider(dir));
	} catch (err) { status('Could not reopen: ' + err.message, 'w-bad'); }
}
async function reload() {
	if (isDirty() && !confirm('Throw away your unsaved changes and read the files again?')) return;
	try { await openGame(V.fs, true); } catch (err) { status('Reload failed: ' + err.message, 'w-bad'); }
}
// Someone edited the files in a text editor? Read them again if nothing here is unsaved; otherwise just say so.
let busy = false;
async function watch() {
	if (!V.fs || !V.fs.modified || busy) return;
	busy = true;
	try {
		let changedOnDisk = false;
		for (const p of EDITED) if ((await V.fs.modified(p)) !== V.stamps[p]) changedOnDisk = true;
		if (changedOnDisk) {
			if (!isDirty()) { await openGame(V.fs, true); status('The files changed on disk: read them again.', 'w-ok'); }
			else if (!V.warnedChange) { V.warnedChange = true; status('Careful: the files were changed by another program. Saving will ask before replacing those changes.', 'w-warn'); }
		}
	} catch (e) { /* try again next time */ }
	busy = false;
}

function memProvider(files) {
	return {
		name: 'test', written: {},
		async readText(p) { need(p in files, 'missing ' + p); return files[p]; },
		async exists(p) { return p in files; },
		async imageURL(p) { need(p in files, 'missing ' + p); return files[p]; },
		async writeText(p, t) { files[p] = t; this.written[p] = t; },
	};
}

function wireUi() {
	$('btnOpen').onclick = pickFolder;
	$('btnReopen').onclick = reopen;
	$('btnReload').onclick = reload;
	$('btnSave').onclick = save;
	$('search').oninput = () => renderTree();
	$('btnPrev').onclick = () => stepPreview(-1);
	$('btnNext').onclick = () => stepPreview(1);
	$('pv').onclick = () => stepPreview(1);
	$('btnRoll').onclick = () => { V.roll++; renderPreview(); };
	$('pick').onchange = () => { V.pick = $('pick').value; renderPreview(); };
	$('btnVarsReset').onclick = () => { V.over = {}; renderVars(); renderPreview(); };
	window.addEventListener('keydown', e => { if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') { e.preventDefault(); save(); } });
	window.addEventListener('beforeunload', e => { if (isDirty()) { e.preventDefault(); e.returnValue = ''; } });
	if (!window.MV_FILES) setInterval(watch, 1500);
}

async function boot() {
	wireUi();
	if (window.MV_FILES) {   // test page: ?slot=<id>&entry=&box=
		const fs = memProvider(window.MV_FILES);
		await openGame(fs);
		const q = new URLSearchParams(location.search);
		if (q.get('slot')) goToSlot(q.get('slot'), q.get('say') !== null ? { say: +q.get('say') } : { entry: +(q.get('entry') || 0), box: +(q.get('box') || 0) });
		if (q.get('search')) { $('search').value = q.get('search'); renderTree(); }
		document.title = 'ready';
		return;
	}
	if (!window.showDirectoryPicker) { $('noApi').style.display = ''; $('btnOpen').disabled = true; return; }
	try { if (await idb.get('dir')) $('reopenBox').style.display = ''; } catch (e) { /* no IndexedDB: just use Open */ }
}
boot();

return { V, insertText, parseDialogue, serializeDialogue, parseSays, serializeSays, addSection, removeSection, findOwn, entryLines, save, goToSlot,
         makeOwn, rebuild, allProblems };
})();
