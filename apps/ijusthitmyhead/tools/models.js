// =====================================================================================================================
// Box models (romfs/models/<name>.txt): reading and writing them, shared by the Dream Maker, its model maker and its
// 3DS view. parseModel() mirrors model_load() in source/model.c (its warnings worded the same); keep them in step.
//
//   box  X Y Z  W H D  [rotate RX RY RZ] [pivot PX PY PZ] [tint RRGGBB]
//        [all PIC] [top PIC] [bottom PIC] [north PIC] [south PIC] [east PIC] [west PIC]     (PIC "none" = not drawn)
//
// Units are sixteenths of a tile (a 16-pixel texture's pixels, as Blockbench counts); x east, y up, z south; the model
// stands on (0, 0, 0) and faces north. rotate: degrees about x, then y, then z, around the pivot (default: the box's
// middle). A face without a picture isn't drawn.
// =====================================================================================================================
'use strict';

const MD = (() => {
	const FACES = ['top', 'bottom', 'north', 'south', 'east', 'west'];   // game.h FACE_*
	const MAX_BOXES = 64, MAX_MODELS = 16, NAME = 23;
	// Each face's corners (top-left, top-right, bottom-left, bottom-right as seen from outside) as corner numbers:
	// bit 0 east, bit 1 top, bit 2 south (render.c BOX_FACES).
	const FACE_CORNERS = { top: [2, 3, 6, 7], bottom: [4, 5, 0, 1], north: [3, 2, 1, 0], south: [6, 7, 4, 5], east: [7, 3, 5, 1], west: [2, 6, 0, 4] };
	const SHADE = { top: 1.0, bottom: 0.55, north: 0.82, south: 0.82, east: 0.66, west: 0.66 };   // render.c BOX_SHADE
	const num = s => (s === undefined || !/^[ \t]*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/.test(s)) ? null : parseFloat(s);
	const fmt = n => String(Math.round(n * 1000) / 1000);

	// A '#' at the start or after a space or tab starts a comment (text.c).
	function splitComment(s) {
		for (let i = 0; i < s.length; i++)
			if (s[i] === '#' && (i === 0 || s[i - 1] === ' ' || s[i - 1] === '\t')) return [s.slice(0, i), s.slice(i)];
		return [s, ''];
	}

	const freshBox = () => ({ from: [-8, 0, -8], size: [16, 16, 16], rot: [0, 0, 0], pivot: null, tint: 'FFFFFF',
		faces: { top: null, bottom: null, north: null, south: null, east: null, west: null }, comment: '', extra: [], line: -1, dirty: true });

	// pics: a Set of picture names, or null to skip picture checks.
	function parseModel(name, text, pics) {
		const m = { name, bom: false, eol: '\n', finalNewline: false, lines: [], boxes: [], warnings: [], deletedLines: [],
		            savedText: text, isNew: false, mtime: 0, undo: [], redo: [] };
		if (text.charCodeAt(0) === 0xFEFF) { m.bom = true; text = text.slice(1); }
		if (text.includes('\r\n')) m.eol = '\r\n';
		m.lines = text.split('\n').map(l => l.replace(/\r$/, ''));
		if (m.lines.length > 1 && m.lines[m.lines.length - 1] === '') { m.lines.pop(); m.finalNewline = true; }
		else if (text === '') m.lines = [];
		const warn = msg => m.warnings.push(msg);
		let full = false;
		m.lines.forEach((raw, i) => {
			const line = i + 1;
			const [body, comment] = splitComment(raw);
			const toks = body.split(/[ \t]+/).filter(Boolean);
			if (!toks.length) return;
			if (toks[0] !== 'box') { warn(`model ${name} line ${line}: unknown word "${toks[0]}"`); return; }
			if (full || m.boxes.length >= MAX_BOXES) { if (!full) warn(`model ${name}: more than ${MAX_BOXES} boxes`); full = true; return; }
			const b = freshBox();
			b.line = i; b.dirty = false; b.comment = comment;
			const n6 = toks.slice(1, 7).map(num);
			if (n6.length < 6 || n6.some(v => v === null)) { warn(`model ${name} line ${line}: box needs a corner and a size (6 numbers)`); b.bad = true; m.boxes.push(b); return; }
			b.from = n6.slice(0, 3); b.size = n6.slice(3, 6);
			for (let k = 7; k < toks.length; k++) {
				const t = toks[k];
				if (t === 'rotate' || t === 'pivot') {
					const v = toks.slice(k + 1, k + 4).map(num);
					if (v.length < 3 || v.some(x => x === null)) { warn(`model ${name} line ${line}: ${t} needs 3 numbers`); k = toks.length; continue; }
					if (t === 'rotate') b.rot = v; else b.pivot = v;
					k += 3;
				} else if (t === 'tint') {
					const v = toks[++k];
					if (!v || !/^[0-9a-fA-F]{6}$/.test(v)) warn(`model ${name} line ${line}: tint must be 6 hex digits`); else b.tint = v.toUpperCase();
				} else if (t === 'all' || FACES.includes(t)) {
					const v = toks[++k];
					if (v === undefined) { warn(`model ${name} line ${line}: ${t} needs a picture`); break; }
					const pic = v === 'none' ? null : v;
					if (pic && pics && !pics.has(pic)) warn(`model ${name} line ${line}: no picture "${pic}"`);
					for (const f of FACES) if (t === 'all' || t === f) b.faces[f] = pic;
				} else { warn(`model ${name} line ${line}: unknown word "${t}"`); b.extra.push(t); }
			}
			m.boxes.push(b);
		});
		if (!m.boxes.filter(b => !b.bad).length) warn(`model ${name} has no boxes`);
		return m;
	}

	function formatBox(b, oldLine) {
		const parts = [`box ${b.from.map(fmt).join(' ')}`, b.size.map(fmt).join(' ')];
		if (b.rot.some(v => v)) parts.push(`rotate ${b.rot.map(fmt).join(' ')}`);
		if (b.pivot) parts.push(`pivot ${b.pivot.map(fmt).join(' ')}`);
		if (b.tint && b.tint.toUpperCase() !== 'FFFFFF') parts.push(`tint ${b.tint.toUpperCase()}`);
		// The most common picture as "all", then the faces that differ ("none" for a face left out).
		const count = new Map();
		for (const f of FACES) if (b.faces[f]) count.set(b.faces[f], (count.get(b.faces[f]) || 0) + 1);
		let all = null, best = 0;
		for (const [p, n] of count) if (n > best) { all = p; best = n; }
		if (all && best >= 2) {
			parts.push(`all ${all}`);
			for (const f of FACES) if (b.faces[f] !== all) parts.push(`${f} ${b.faces[f] || 'none'}`);
		} else for (const f of FACES) if (b.faces[f]) parts.push(`${f} ${b.faces[f]}`);
		parts.push(...b.extra);
		const indent = oldLine ? /^[ \t]*/.exec(oldLine)[0] : '';
		const s = indent + parts.join('  ');
		return b.comment ? s + '   ' + b.comment : s;
	}

	// Changed boxes in place, new ones after the last box line (or at the end), deleted ones removed.
	function serializeModel(m) {
		const repl = new Map();
		const kept = m.boxes.filter(b => b.line >= 0);
		const last = kept.length ? Math.max(...kept.map(b => b.line)) : -1;
		for (const b of kept) if (b.dirty) repl.set(b.line, formatBox(b, m.lines[b.line]));
		for (const i of m.deletedLines) repl.set(i, null);
		const fresh = m.boxes.filter(b => b.line < 0).map(b => formatBox(b, null));
		const out = [];
		for (let i = 0; i < m.lines.length; i++) {
			if (repl.has(i)) { const v = repl.get(i); if (v !== null) out.push(v); }
			else out.push(m.lines[i]);
			if (i === last) out.push(...fresh);
		}
		if (last < 0) out.push(...fresh);
		return (m.bom ? String.fromCharCode(0xFEFF) : '') + out.join(m.eol) + (m.finalNewline || m.isNew ? m.eol : '');
	}

	const newModelText = title => [
		`# ${title}: a box model (made with the Dream Maker's model maker).`,
		'# Units are sixteenths of a tile; it stands on (0, 0, 0) and faces north. The format is in source/model.c.',
		'',
	].join('\n');

	// Corner i of box b after its rotation (model.c model_box_corner), in the file's units.
	function boxCorner(b, i) {
		const p = [b.from[0] + (i & 1 ? b.size[0] : 0), b.from[1] + (i & 2 ? b.size[1] : 0), b.from[2] + (i & 4 ? b.size[2] : 0)];
		const pv = pivotOf(b);
		for (let k = 0; k < 3; k++) p[k] -= pv[k];
		let a = b.rot[0] * Math.PI / 180, c = Math.cos(a), s = Math.sin(a), t;
		t = p[1] * c - p[2] * s; p[2] = p[1] * s + p[2] * c; p[1] = t;
		a = b.rot[1] * Math.PI / 180; c = Math.cos(a); s = Math.sin(a);
		t = p[0] * c + p[2] * s; p[2] = -p[0] * s + p[2] * c; p[0] = t;
		a = b.rot[2] * Math.PI / 180; c = Math.cos(a); s = Math.sin(a);
		t = p[0] * c - p[1] * s; p[1] = p[0] * s + p[1] * c; p[0] = t;
		for (let k = 0; k < 3; k++) p[k] += pv[k];
		return p;
	}
	const pivotOf = b => b.pivot || b.from.map((v, k) => v + b.size[k] / 2);
	const usable = m => m.boxes.filter(b => !b.bad);

	// How far it reaches from its centre line and how tall it is, in tiles (model.c).
	// Its reach and height (tiles), and its outline from above (foot: x0, x1, z0, z1 in tiles), as model.c finds them.
	function extent(m) {
		let radius = 0, height = 0;
		const foot = [1e9, -1e9, 1e9, -1e9];
		for (const b of usable(m))
			for (let c = 0; c < 8; c++) {
				const p = boxCorner(b, c);
				radius = Math.max(radius, Math.hypot(p[0], p[2]) / 16);
				height = Math.max(height, p[1] / 16);
				foot[0] = Math.min(foot[0], p[0] / 16); foot[1] = Math.max(foot[1], p[0] / 16);
				foot[2] = Math.min(foot[2], p[2] / 16); foot[3] = Math.max(foot[3], p[2] / 16);
			}
		return { radius, height, foot: foot[0] > foot[1] ? [0, 0, 0, 0] : foot };
	}

	// Every face of the model as quads: { pic, shade, tint [r,g,b], p: 4 corners (file units, TL TR BL BR) }.
	function faces(m) {
		const out = [];
		for (const b of usable(m)) {
			const cs = [];
			for (let c = 0; c < 8; c++) cs.push(boxCorner(b, c));
			const v = parseInt(b.tint || 'FFFFFF', 16), tint = [(v >> 16 & 255) / 255, (v >> 8 & 255) / 255, (v & 255) / 255];
			for (const f of FACES) if (b.faces[f]) out.push({ pic: b.faces[f], shade: SHADE[f], tint, p: FACE_CORNERS[f].map(i => cs[i]), box: b, face: f });
		}
		return out;
	}

	return { FACES, FACE_CORNERS, SHADE, MAX_BOXES, MAX_MODELS, NAME, parseModel, serializeModel, formatBox, freshBox, newModelText,
	         boxCorner, pivotOf, extent, faces, usable };
})();
