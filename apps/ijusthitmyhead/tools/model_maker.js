// =====================================================================================================================
// The Dream Maker's model maker (the Models tab; the user's request, 2026-12-08: PS1-style 3D models "made as good as
// blockbench", built into the editor). A model is boxes (models.js has the file format): each box has a corner and a
// size in sixteenths of a tile, a turn, a tint and a picture per face. Here you orbit around it, click boxes, drag the
// arrows to move or resize them, paint faces with the game's pictures, and type exact numbers on the left.
// Uses the Dream Maker's globals (S, el, picButton, numInput, drawPic, ...); models are saved with Save.
// =====================================================================================================================
'use strict';

const MM = (() => {
	const M = {
		name: null, sel: -1, tool: 'move', snap: 1, brush: null, spin: false, gl: null, prog: null, loc: {}, tex: new Map(),
		cam: { yaw: 0.65, pitch: 0.45, dist: 52, target: [0, 8, 0] }, drag: null, hover: null, raf: 0, shown: false,
	};
	const $ = id => document.getElementById(id);
	const model = () => (M.name && S.models.get(M.name)) || null;
	const box = () => { const m = model(); return m && m.boxes[M.sel] || null; };

	// ---- small 3D maths (column-major 4x4, as WebGL wants) -------------------------------------------------------
	const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
	const addv = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
	const scl = (a, s) => [a[0] * s, a[1] * s, a[2] * s];
	const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
	const norm = a => { const l = Math.hypot(...a) || 1; return scl(a, 1 / l); };
	const FOV = 45 * Math.PI / 180;
	function camera() {
		const c = M.cam, cp = Math.cos(c.pitch);
		const eye = addv(c.target, scl([Math.sin(c.yaw) * cp, Math.sin(c.pitch), -Math.cos(c.yaw) * cp], c.dist));
		const f = norm(sub(c.target, eye)), r = norm(cross(f, [0, 1, 0])), u = cross(r, f);
		const cv = $('modelView'), aspect = cv.width / Math.max(cv.height, 1);
		const view = new Float32Array([r[0], u[0], -f[0], 0, r[1], u[1], -f[1], 0, r[2], u[2], -f[2], 0, -dot(r, eye), -dot(u, eye), dot(f, eye), 1]);
		const t = 1 / Math.tan(FOV / 2), near = 0.5, far = 2000;
		const proj = new Float32Array([t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]);
		return { eye, f, r, u, view, proj, aspect, w: cv.width, h: cv.height };
	}
	// Where a point lands on the canvas (CSS pixels), and the ray under a canvas point.
	function toScreen(C, p) {
		const d = sub(p, C.eye), z = dot(d, C.f);
		if (z <= 0.01) return null;
		const t = Math.tan(FOV / 2);
		return [(dot(d, C.r) / (z * t * C.aspect) + 1) / 2 * C.w, (1 - dot(d, C.u) / (z * t)) / 2 * C.h, z];
	}
	function ray(C, sx, sy) {
		const t = Math.tan(FOV / 2), nx = sx / C.w * 2 - 1, ny = 1 - sy / C.h * 2;
		return { o: C.eye, d: norm(addv(C.f, addv(scl(C.r, nx * t * C.aspect), scl(C.u, ny * t)))) };
	}
	// A point turned the way box b is turned (models.js boxCorner), and back.
	function turn(b, p, back) {
		const pv = MD.pivotOf(b), q = sub(p, pv);
		const rot = (i, j, deg) => { const a = deg * Math.PI / 180, c = Math.cos(a), s = Math.sin(a); const x = q[i] * c - q[j] * s, y = q[i] * s + q[j] * c; q[i] = x; q[j] = y; };
		if (!back) { rot(1, 2, b.rot[0]); rot(2, 0, b.rot[1]); rot(0, 1, b.rot[2]); }
		else { rot(0, 1, -b.rot[2]); rot(2, 0, -b.rot[1]); rot(1, 2, -b.rot[0]); }
		return addv(q, pv);
	}
	const turnDir = (b, v) => sub(turn(b, v), turn(b, [0, 0, 0]));
	const centre = b => turn(b, b.from.map((v, k) => v + b.size[k] / 2));
	// The box under a ray: { i, t, face }.
	function pick(R) {
		const m = model();
		if (!m) return null;
		let best = null;
		m.boxes.forEach((b, i) => {
			if (b.bad) return;
			const o = turn(b, R.o, true), d = sub(turn(b, addv(R.o, R.d), true), o);
			let t0 = -1e9, t1 = 1e9, face0 = null;
			for (let k = 0; k < 3; k++) {
				const lo = b.from[k], hi = b.from[k] + b.size[k];
				if (Math.abs(d[k]) < 1e-9) { if (o[k] < lo || o[k] > hi) return; continue; }
				let a = (lo - o[k]) / d[k], c = (hi - o[k]) / d[k], fa = ['west', 'bottom', 'north'][k], fc = ['east', 'top', 'south'][k];
				if (a > c) { [a, c] = [c, a]; [fa, fc] = [fc, fa]; }
				if (a > t0) { t0 = a; face0 = fa; }
				t1 = Math.min(t1, c);
			}
			if (t0 > t1 || t1 < 0) return;
			if (!best || t0 < best.t) best = { i, t: t0, face: face0 };
		});
		return best;
	}

	// ---- drawing -----------------------------------------------------------------------------------------------------
	const VS = `#version 300 es
in vec3 aPos; in vec2 aUv; in vec3 aCol;
uniform mat4 uProj, uView;
out vec2 vUv; out vec3 vCol;
void main() { gl_Position = uProj * uView * vec4(aPos, 1.0); vUv = aUv; vCol = aCol; }`;
	const FS = `#version 300 es
precision highp float;
in vec2 vUv; in vec3 vCol;
uniform sampler2D uTex; uniform bool uTextured; uniform float uAlpha;
out vec4 o;
void main() {
	if (uTextured) { vec4 t = texture(uTex, vUv); if (t.a <= 0.5) discard; o = vec4(t.rgb * vCol, 1.0); }
	else o = vec4(vCol, uAlpha);
}`;
	function initGL() {
		const gl = $('modelView').getContext('webgl2', { antialias: true, alpha: false, powerPreference: 'low-power' });
		if (!gl) return false;
		const sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
		const p = gl.createProgram();
		gl.attachShader(p, sh(gl.VERTEX_SHADER, VS));
		gl.attachShader(p, sh(gl.FRAGMENT_SHADER, FS));
		gl.bindAttribLocation(p, 0, 'aPos'); gl.bindAttribLocation(p, 1, 'aUv'); gl.bindAttribLocation(p, 2, 'aCol');
		gl.linkProgram(p);
		if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p));
		M.gl = gl; M.prog = p;
		for (const n of ['uProj', 'uView', 'uTex', 'uTextured', 'uAlpha']) M.loc[n] = gl.getUniformLocation(p, n);
		M.vao = gl.createVertexArray(); M.buf = gl.createBuffer();
		const t = gl.createTexture();
		gl.bindTexture(gl.TEXTURE_2D, t);
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([255, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255]));
		texParams(gl);
		M.missing = t;
		return true;
	}
	function texParams(gl) {
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
	}
	function texOf(name) {
		const p = name && S.pics.get(name);
		if (!p) return M.missing;
		let e = M.tex.get(name);
		if (e && e.img === p.img) return e.t;
		const gl = M.gl;
		if (e) gl.deleteTexture(e.t);
		const t = gl.createTexture();
		gl.bindTexture(gl.TEXTURE_2D, t);
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, p.img);
		texParams(gl);
		M.tex.set(name, { t, img: p.img });
		return t;
	}
	function drawVerts(data, mode, textured, alpha) {
		const gl = M.gl;
		if (!data.length) return;
		gl.bindBuffer(gl.ARRAY_BUFFER, M.buf);
		gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(data), gl.STREAM_DRAW);
		gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 32, 0);
		gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 32, 12);
		gl.vertexAttribPointer(2, 3, gl.FLOAT, false, 32, 20);
		gl.uniform1i(M.loc.uTextured, textured ? 1 : 0);
		gl.uniform1f(M.loc.uAlpha, alpha === undefined ? 1 : alpha);
		gl.drawArrays(mode, 0, data.length / 8);
	}
	const line = (out, a, b, c) => out.push(...a, 0, 0, ...c, ...b, 0, 0, ...c);

	// The handles of the selected box: move = arrows along the world's axes from its middle; size = one arrow out of
	// each face, along the box's own (turned) axes.
	const AXIS_COL = [[1, 0.35, 0.4], [0.45, 1, 0.45], [0.35, 0.6, 1]];
	function handles() {
		const b = box();
		if (!b || b.bad || M.tool === 'paint' || M.tool === 'rotate') return [];
		const c = centre(b), len = Math.max(6, M.cam.dist * 0.16), out = [];
		if (M.tool === 'move') for (let k = 0; k < 3; k++) {
			const a = [0, 0, 0]; a[k] = 1;
			out.push({ k, sign: 1, o: c, dir: a, len, col: AXIS_COL[k] });
		} else for (let k = 0; k < 3; k++) for (const sign of [1, -1]) {
			const a = [0, 0, 0]; a[k] = sign;
			const dir = norm(turnDir(b, a)), o = addv(c, scl(dir, b.size[k] / 2));
			out.push({ k, sign, o, dir, len: len * 0.6, col: AXIS_COL[k] });
		}
		return out;
	}

	// The Rotate tool's rings (the user's request, 2026-12-08: "a easy rotate tool"): one per turn of the box, around
	// its pivot. A box turns about x, then y, then z (models.js boxCorner), so z turns about the world's z axis, y
	// about y as z has turned it, and x about x as y and z have turned it: dragging a ring changes just its number.
	const turnAbout = (v, i, j, deg) => { const a = deg * Math.PI / 180, c = Math.cos(a), s = Math.sin(a), q = v.slice(); q[i] = v[i] * c - v[j] * s; q[j] = v[i] * s + v[j] * c; return q; };
	function rings() {
		const b = box();
		if (!b || b.bad || M.tool !== 'rotate') return [];
		const z = v => turnAbout(v, 0, 1, b.rot[2]), y = v => turnAbout(v, 2, 0, b.rot[1]);
		const axes = [z(y([1, 0, 0])), z([0, 1, 0]), [0, 0, 1]];
		const c = MD.pivotOf(b), R = Math.max(M.cam.dist * 0.13, Math.max(...b.size) * 0.62 + 2);
		return axes.map((n, k) => {
			n = norm(n);
			const u = norm(cross(n, Math.abs(n[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0])), v = cross(n, u), pts = [];
			for (let i = 0; i <= 64; i++) { const a = i / 64 * 2 * Math.PI; pts.push(addv(c, addv(scl(u, R * Math.cos(a)), scl(v, R * Math.sin(a))))); }
			return { k, n, u, v, c, R, pts, col: AXIS_COL[k] };
		});
	}
	function ringAt(C, sx, sy) {
		let best = null, bd = 8;
		for (const r of rings()) {
			for (let i = 0; i < r.pts.length - 1; i++) {
				const a = toScreen(C, r.pts[i]), b = toScreen(C, r.pts[i + 1]);
				if (!a || !b) continue;
				const dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy || 1;
				const t = Math.min(Math.max(((sx - a[0]) * dx + (sy - a[1]) * dy) / l2, 0), 1);
				const d = Math.hypot(sx - a[0] - dx * t, sy - a[1] - dy * t);
				if (d < bd) { bd = d; best = r; }
			}
		}
		return best;
	}
	// Where on ring r (degrees) the mouse is, or null when the ring is seen edge-on.
	function ringAngle(C, r, sx, sy) {
		const R = ray(C, sx, sy), den = dot(R.d, r.n);
		if (Math.abs(den) < 0.12) return null;
		const p = sub(addv(R.o, scl(R.d, dot(sub(r.c, R.o), r.n) / den)), r.c);
		return Math.atan2(dot(p, r.v), dot(p, r.u)) * 180 / Math.PI;
	}
	const wrapDeg = a => { a = ((a + 180) % 360 + 360) % 360 - 180; return a === -180 ? 180 : a; };

	function draw() {
		M.raf = 0;
		if (!M.shown || !M.gl) return;
		const cv = $('modelView'), wrap = cv.parentElement;
		const w = wrap.clientWidth, h = wrap.clientHeight, dpr = 1;
		if (cv.width !== w * dpr || cv.height !== h * dpr) { cv.width = w * dpr; cv.height = h * dpr; }
		if (M.spin) M.cam.yaw += 0.01;
		const gl = M.gl, C = camera(), m = model();
		gl.viewport(0, 0, cv.width, cv.height);
		gl.clearColor(0.08, 0.065, 0.12, 1);
		gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
		gl.useProgram(M.prog);
		gl.bindVertexArray(M.vao);
		for (let i = 0; i < 3; i++) gl.enableVertexAttribArray(i);
		gl.uniformMatrix4fv(M.loc.uProj, false, C.proj);
		gl.uniformMatrix4fv(M.loc.uView, false, C.view);
		gl.uniform1i(M.loc.uTex, 0);
		gl.enable(gl.DEPTH_TEST);
		gl.disable(gl.CULL_FACE);
		gl.disable(gl.BLEND);

		// The boxes, a picture at a time (each face shows its whole picture: a sheet's first frame).
		if (m) {
			const by = new Map();
			for (const f of MD.faces(m)) {
				const p = S.pics.get(f.pic), n = p ? p.n || 1 : 1, du = p ? 0.5 / p.fullW : 0, dv = p ? 0.5 / p.h : 0;
				const uv = [[du, dv], [1 / n - du, dv], [du, 1 - dv], [1 / n - du, 1 - dv]];
				const col = f.tint.map(v => v * f.shade);
				let list = by.get(f.pic);
				if (!list) by.set(f.pic, list = []);
				for (const k of [0, 2, 3, 0, 3, 1]) list.push(...f.p[k], ...uv[k], ...col);
			}
			for (const [pic, list] of by) { gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, texOf(pic)); drawVerts(list, gl.TRIANGLES, true); }
		}

		// The floor: a one-tile square (where the thing stands), a faint grid every 4, north marked, and a "you" for size.
		gl.enable(gl.BLEND);
		gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
		const L = [];
		for (let v = -32; v <= 32; v += 4) { line(L, [v, 0, -32], [v, 0, 32], [0.3, 0.26, 0.42]); line(L, [-32, 0, v], [32, 0, v], [0.3, 0.26, 0.42]); }
		drawVerts(L, gl.LINES, false, 0.6);
		const T = [];
		for (const [a, b] of [[[-8, 0, -8], [8, 0, -8]], [[8, 0, -8], [8, 0, 8]], [[8, 0, 8], [-8, 0, 8]], [[-8, 0, 8], [-8, 0, -8]]]) line(T, a, b, [0.75, 0.68, 0.95]);
		line(T, [0, 0, -8], [0, 0, -20], [1, 0.85, 0.35]);   // north
		line(T, [0, 0, -20], [-2, 0, -17], [1, 0.85, 0.35]); line(T, [0, 0, -20], [2, 0, -17], [1, 0.85, 0.35]);
		const yx = 15, yr = 3.2, yh = 16, ye = 0.7 * 16, yc = [0.5, 0.85, 0.7];   // you: 0.4 tiles wide, your eyes 0.7 up
		for (const [a, b] of [[[yx - yr, 0, -yr], [yx - yr, yh, -yr]], [[yx + yr, 0, -yr], [yx + yr, yh, -yr]], [[yx - yr, 0, yr], [yx - yr, yh, yr]], [[yx + yr, 0, yr], [yx + yr, yh, yr]],
		                      [[yx - yr, yh, -yr], [yx + yr, yh, -yr]], [[yx - yr, yh, yr], [yx + yr, yh, yr]], [[yx - yr, yh, -yr], [yx - yr, yh, yr]], [[yx + yr, yh, -yr], [yx + yr, yh, yr]],
		                      [[yx - yr, ye, -yr], [yx + yr, ye, -yr]]]) line(T, a, b, yc);
		drawVerts(T, gl.LINES, false, 0.9);

		// The selected box's edges and its handles, over everything.
		gl.disable(gl.DEPTH_TEST);
		const b = box();
		if (b && !b.bad) {
			const cs = []; for (let c = 0; c < 8; c++) cs.push(MD.boxCorner(b, c));
			const E = [];
			for (const [i, j] of [[0, 1], [2, 3], [4, 5], [6, 7], [0, 2], [1, 3], [4, 6], [5, 7], [0, 4], [1, 5], [2, 6], [3, 7]]) line(E, cs[i], cs[j], [1, 0.42, 0.54]);
			drawVerts(E, gl.LINES, false, 1);
			const H = [];
			for (const h of handles()) {
				const tip = addv(h.o, scl(h.dir, h.len)), hot = M.hover === h.k * 2 + (h.sign > 0 ? 0 : 1) || (M.drag && M.drag.h && M.drag.h.k === h.k && M.drag.h.sign === h.sign);
				const col = hot ? [1, 1, 0.6] : h.col;
				line(H, h.o, tip, col);
				const side = norm(cross(h.dir, Math.abs(h.dir[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0])), back = addv(tip, scl(h.dir, -h.len * 0.18));
				line(H, tip, addv(back, scl(side, h.len * 0.09)), col); line(H, tip, addv(back, scl(side, -h.len * 0.09)), col);
				if (M.tool === 'size') { const s2 = scl(cross(h.dir, side), h.len * 0.06); line(H, addv(tip, s2), addv(tip, scl(s2, -1)), col); }
			}
			for (const r of rings()) {
				const hot = M.hover === 10 + r.k || (M.drag && M.drag.ring === r.k), col = hot ? [1, 1, 0.6] : r.col;
				for (let i = 0; i < r.pts.length - 1; i++) line(H, r.pts[i], r.pts[i + 1], col);
			}
			drawVerts(H, gl.LINES, false, 1);
		}
		gl.disable(gl.BLEND);
		drawLabels(C);
		if (M.spin) M.raf = requestAnimationFrame(draw);
	}
	function redraw() { if (!M.raf) M.raf = requestAnimationFrame(draw); }

	// Words over the picture: north, "you", and the selected box's size while dragging.
	function drawLabels(C) {
		const cv = $('modelText');
		if (cv.width !== C.w || cv.height !== C.h) { cv.width = C.w; cv.height = C.h; }
		const g = cv.getContext('2d');
		g.clearRect(0, 0, cv.width, cv.height);
		g.font = '12px "Segoe UI", sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
		const label = (p, text, col) => { const s = toScreen(C, p); if (!s) return; g.fillStyle = '#000a'; g.fillText(text, s[0] + 1, s[1] + 1); g.fillStyle = col; g.fillText(text, s[0], s[1]); };
		label([0, 0, -23], 'N (front)', '#ffd85a');
		label([15, 18, 0], 'you', '#80d8b3');
		const b = box();
		if (b && M.drag && M.drag.h) {
			const c = centre(b);
			label(addv(c, [0, b.size[1] / 2 + 3, 0]), `${b.size.map(fmt).join(' x ')}  at ${b.from.map(fmt).join(', ')}`, '#fff');
		}
		if (b && M.drag && M.drag.ring !== undefined) {
			const c = centre(b);
			label(addv(c, [0, b.size[1] / 2 + 3, 0]), `turn ${'xyz'[M.drag.ring]} ${fmt(b.rot[M.drag.ring])}°` + (M.drag.fine ? '' : '   (Shift: 1° steps)'), '#fff');
		}
	}

	// ---- editing ---------------------------------------------------------------------------------------------------
	const snapshot = m => JSON.stringify({ boxes: m.boxes, deleted: m.deletedLines });
	function pushUndo(m) { m.undo.push(snapshot(m)); if (m.undo.length > 300) m.undo.shift(); m.redo = []; }
	function after(m) {   // its problems, as the game would list them
		m.warnings = MD.parseModel(m.name, MD.serializeModel(m), picSet()).warnings;
		refreshAll();
	}
	function edit(fn) {   // one undoable change to the selected box
		const m = model(), b = box();
		if (!m || !b) return;
		pushUndo(m);
		fn(b);
		b.dirty = true;
		after(m);
	}
	function undo() { const m = model(); if (!m || !m.undo.length) return; m.redo.push(snapshot(m)); restore(m, m.undo.pop()); }
	function redo() { const m = model(); if (!m || !m.redo.length) return; m.undo.push(snapshot(m)); restore(m, m.redo.pop()); }
	function restore(m, snap) { const o = JSON.parse(snap); m.boxes = o.boxes; m.deletedLines = o.deleted; if (M.sel >= m.boxes.length) M.sel = m.boxes.length - 1; after(m); }

	const firstTexture = () => M.brush || (S.pics.has('boards') ? 'boards' : [...S.pics.keys()].find(n => S.pics.get(n).folder === 'textures') || [...S.pics.keys()][0] || null);
	function addBox() {
		const m = model();
		if (!m) return;
		if (MD.usable(m).length >= MD.MAX_BOXES) { status(`A model can have at most ${MD.MAX_BOXES} boxes.`); return; }
		pushUndo(m);
		const b = MD.freshBox(), pic = firstTexture();
		for (const f of MD.FACES) b.faces[f] = pic;
		const s = box();   // on top of the selected one, else on the floor in the middle
		if (s && !s.bad) { b.size = [Math.min(s.size[0], 16), 8, Math.min(s.size[2], 16)]; b.from = [s.from[0], s.from[1] + s.size[1], s.from[2]]; }
		else { b.from = [-8, 0, -8]; b.size = [16, 16, 16]; }
		m.boxes.push(b);
		M.sel = m.boxes.length - 1;
		after(m);
	}
	function duplicateBox() {
		const m = model(), s = box();
		if (!m || !s) return;
		if (MD.usable(m).length >= MD.MAX_BOXES) { status(`A model can have at most ${MD.MAX_BOXES} boxes.`); return; }
		pushUndo(m);
		const b = Object.assign(JSON.parse(JSON.stringify(s)), { line: -1, dirty: true, extra: [] });
		b.from[0] += s.size[0];   // right beside it, to the east
		if (b.pivot) b.pivot[0] += s.size[0];
		m.boxes.splice(M.sel + 1, 0, b);
		M.sel++;
		after(m);
	}
	function deleteBox() {
		const m = model(), b = box();
		if (!m || !b) return;
		pushUndo(m);
		if (b.line >= 0) m.deletedLines.push(b.line);
		m.boxes.splice(M.sel, 1);
		M.sel = Math.min(M.sel, m.boxes.length - 1);
		after(m);
	}
	// Moves the box (and its own pivot) by v.
	const moveBy = (b, v) => { for (let k = 0; k < 3; k++) { b.from[k] += v[k]; if (b.pivot) b.pivot[k] += v[k]; } };
	const snapV = v => Math.round(v / M.snap) * M.snap;

	// ---- models: new, copy, rename, delete -----------------------------------------------------------------------
	function askModelName(question, suggestion) {
		for (;;) {
			const n = prompt(question, suggestion);
			if (n === null) return null;
			const name = n.trim();
			if (!/^[A-Za-z0-9_-]+$/.test(name)) { alert('Use only letters, numbers, - and _ (no spaces).'); suggestion = name.replace(/[^A-Za-z0-9_-]+/g, '_'); continue; }
			if (name.length > MD.NAME) { alert(`At most ${MD.NAME} letters.`); suggestion = name.slice(0, MD.NAME); continue; }
			if (S.models.has(name)) { alert(`There's already a model called "${name}".`); continue; }
			return name;
		}
	}
	function newModel(from) {
		if (!S.fs) return null;
		const name = askModelName(from ? `Name for the copy of "${from.name}":` : 'Name for the new model (romfs\\models\\<name>.txt):', from ? from.name + '2' : 'model');
		if (!name) return null;
		const m = MD.parseModel(name, MD.newModelText(name), picSet());
		m.isNew = true;
		if (from) m.boxes = JSON.parse(JSON.stringify(MD.usable(from))).map(b => Object.assign(b, { line: -1, dirty: true }));
		else { const b = MD.freshBox(), pic = firstTexture(); for (const f of MD.FACES) b.faces[f] = pic; m.boxes.push(b); }
		m.warnings = MD.parseModel(name, MD.serializeModel(m), picSet()).warnings;
		S.models.set(name, m);
		M.name = name;
		M.sel = 0;
		refreshAll();
		status(`Made the model "${name}". It's written to romfs\\models\\${name}.txt when you save.`);
		return name;
	}
	const usersOf = name => [...S.dreams.values()].filter(d => d.things.some(k => k.model === name)).map(d => d.file);
	function renameModel() {
		const m = model();
		if (!m) return;
		const name = askModelName(`New name for "${m.name}" (things that use it are updated too):`, m.name);
		if (!name) return;
		const old = m.name;
		S.models.delete(old);
		if (!m.isNew && !m.renamedFrom) m.renamedFrom = old;
		m.name = name;
		S.models.set(name, m);
		for (const d of S.dreams.values()) for (const k of d.things) if (k.model === old) { k.model = name; k.dirty = true; }
		M.name = name;
		refreshAll();
		status(`Renamed to "${name}". Save to write it.`);
	}
	async function deleteModel() {
		const m = model();
		if (!m) return;
		const users = usersOf(m.name);
		if (!confirm(`Delete the model "${m.name}" (romfs\\models\\${m.name}.txt)? This can't be undone.` +
			(users.length ? `\n\nThings in these dreams use it and will show a problem: ${users.join(', ')}` : ''))) return;
		try { if (!m.isNew) await S.fs.remove(`romfs/models/${m.renamedFrom || m.name}.txt`); } catch (e) { alert('Could not delete: ' + e.message); return; }
		S.models.delete(m.name);
		S.modelSig = '';
		M.name = [...S.models.keys()][0] || null;
		M.sel = 0;
		refreshAll();
		status(`Deleted ${m.name}.`);
	}

	// ---- the side panels -------------------------------------------------------------------------------------------
	function drawLeft() {
		const top = $('modelPick'), list = $('boxList'), ed = $('boxEditor');
		top.textContent = ''; list.textContent = ''; ed.textContent = '';
		const names = [...S.models.keys()].sort();
		if (M.name && !S.models.has(M.name)) M.name = null;
		if (!M.name && names.length) { M.name = names[0]; M.sel = 0; }
		const m = model();
		top.append(el('div', { class: 'row' }, el('select', { id: 'modelSelect', style: 'flex:1;min-width:0', onchange: e => { M.name = e.target.value; M.sel = 0; refreshAll(); } },
			...names.map(n => el('option', { value: n, text: n + (modelDirty(S.models.get(n)) ? '  *' : ''), selected: n === M.name })))));
		top.append(el('div', { class: 'row' },
			el('button', { text: 'New', title: 'Start a new model', onclick: () => newModel(null) }),
			el('button', { text: 'Copy', disabled: !m, title: 'Copy this model under a new name', onclick: () => newModel(m) }),
			el('button', { text: 'Rename', disabled: !m, onclick: renameModel }),
			el('button', { text: 'Delete', disabled: !m, onclick: deleteModel })));
		if (!m) { list.append(el('div', { class: 'hint', text: 'No models yet. Click New to make one.' })); return; }

		m.boxes.forEach((b, i) => {
			const c = el('canvas', { width: 20, height: 20 }), g = c.getContext('2d');
			g.imageSmoothingEnabled = false;
			drawPic(g, b.faces.north || b.faces.top || Object.values(b.faces).find(Boolean), 0, 0, 20, 20, false);
			list.append(el('div', { class: 'tile' + (i === M.sel ? ' sel' : ''), onclick: () => { M.sel = i; refreshAll(); } }, c,
				el('span', { class: 'desc' }, el('b', { text: b.comment ? b.comment.replace(/^#\s?/, '') : `box ${i + 1}` }),
					el('span', { text: b.bad ? '  (not understood)' : `  ${b.size.map(fmt).join('x')}` }))));
		});
		$('boxCount').textContent = `${MD.usable(m).length} / ${MD.MAX_BOXES}`;

		const b = box();
		if (!b) { ed.append(el('div', { class: 'hint', text: 'Click a box (here or in the picture) to change it.' })); return; }
		const row = (label, ...kids) => el('div', { class: 'row' }, el('label', { text: label, style: 'width:52px' }), ...kids);
		const trio = (key, step, id, ok) => b[key].map((v, k) => numInput(v, step, x => { if (!ok || ok(x)) edit(q => { if (key === 'from') moveBy(q, [k === 0 ? x - q.from[0] : 0, k === 1 ? x - q.from[1] : 0, k === 2 ? x - q.from[2] : 0]); else q[key][k] = x; }); else refreshAll(); },
			{ id: `${id}${'XYZ'[k]}`, style: 'width:44px;flex:none', title: 'xyz'[k] }));
		ed.append(el('h2', { text: b.comment ? b.comment.replace(/^#\s?/, '') : `Box ${M.sel + 1}` }));
		const nm = el('input', { id: 'boxName', value: b.comment.replace(/^#\s?/, ''), placeholder: 'a name (kept as a note)', style: 'flex:1' });
		nm.onchange = () => edit(q => { q.comment = nm.value.trim() ? '# ' + nm.value.trim() : ''; });
		ed.append(row('Name', nm));
		ed.append(row('Corner', ...trio('from', 1, 'boxFrom')));
		ed.append(row('Size', ...trio('size', 1, 'boxSize', v => v >= 0)));
		ed.append(el('div', { class: 'hint', text: 'In sixteenths of a tile (16 = one tile, a 16-pixel texture\'s pixels): x east, y up, z south. The corner is the box\'s north-west bottom one. The model stands on 0, 0, 0 and its front faces north.' }));
		ed.append(row('Turn', ...trio('rot', 15, 'boxRot')));
		ed.append(row('', el('button', { text: 'y -15', onclick: () => edit(q => { q.rot[1] -= 15; }) }), el('button', { text: 'y +15', onclick: () => edit(q => { q.rot[1] += 15; }) }),
			el('button', { text: 'none', onclick: () => edit(q => { q.rot = [0, 0, 0]; }) })));
		ed.append(row('Pivot', el('label', {}, el('input', { type: 'checkbox', id: 'boxPivotMid', checked: !b.pivot, onchange: e => edit(q => { q.pivot = e.target.checked ? null : MD.pivotOf(q).slice(); }) }), ' its middle')));
		if (b.pivot) ed.append(row('', ...trio('pivot', 1, 'boxPivot')));
		ed.append(el('div', { class: 'hint', text: 'Turn: degrees about x (tips it forward), then y (turns it), then z (leans it), around the pivot.' }));
		const tint = '#' + (b.tint || 'FFFFFF').toLowerCase();
		ed.append(row('Tint', el('input', { type: 'color', id: 'boxTint', value: tint, onchange: e => edit(q => { q.tint = e.target.value.slice(1).toUpperCase(); }) }),
			el('button', { text: 'none', onclick: () => edit(q => { q.tint = 'FFFFFF'; }) }), el('span', { class: 'hint', text: 'multiplies its colours' })));
		ed.append(el('h2', { text: 'Faces' }));
		ed.append(row('All', picButton(null, 'textures', n => edit(q => { for (const f of MD.FACES) q.faces[f] = n; }), 'set every face...')));
		for (const f of ['top', 'north', 'east', 'south', 'west', 'bottom'])
			ed.append(row(f[0].toUpperCase() + f.slice(1) + (f === 'north' ? ' (front)' : ''), picButton(b.faces[f], 'textures', n => edit(q => { q.faces[f] = n; }), 'not drawn')));
		ed.append(el('div', { class: 'hint', text: 'Each face shows a whole picture (a sprite sheet: its first frame). "Not drawn" leaves the face open. Or use Paint above the picture.' }));
		ed.append(el('div', { class: 'row' },
			el('button', { text: 'Duplicate', title: 'Ctrl+D', onclick: duplicateBox }),
			el('button', { text: 'Delete box', title: 'Delete', onclick: deleteBox }),
			el('button', { text: 'Up', disabled: M.sel <= 0, onclick: () => reorder(-1) }),
			el('button', { text: 'Down', disabled: M.sel >= m.boxes.length - 1, onclick: () => reorder(1) })));
	}
	function reorder(dir) {
		const m = model(), i = M.sel, j = i + dir;
		if (!m || j < 0 || j >= m.boxes.length) return;
		pushUndo(m);
		// Lines swap too, so the file keeps the new order.
		const a = m.boxes[i], b = m.boxes[j];
		[a.line, b.line] = [b.line, a.line];
		a.dirty = b.dirty = true;
		m.boxes[i] = b; m.boxes[j] = a;
		if (a.line < 0 || b.line < 0) { const t = a.line; a.line = b.line; b.line = t; }   // a new box keeps its place at the end
		M.sel = j;
		after(m);
	}

	function drawRight() {
		const box2 = $('modelInfo'), ul = $('modelProblems');
		box2.textContent = ''; ul.textContent = '';
		const m = model();
		if (!m) return;
		const e = MD.extent(m), users = usersOf(m.name);
		box2.append(el('div', { class: 'hint', text: `romfs\\models\\${m.name}.txt${modelDirty(m) ? ' (unsaved)' : ''}` }));
		box2.append(el('div', { class: 'hint', text: `${fmt(e.height)} tiles tall, reaching ${fmt(e.radius)} from its middle, at size 1. ` +
			(users.length ? `Used by things in: ${users.join(', ')}.` : 'No thing uses it yet: in a dream, make a thing (Things, on the left of the Map) and choose "a 3D model".') }));
		if (!m.warnings.length) ul.append(el('li', { class: 'ok', text: 'None. The game will read this model without complaints.' }));
		for (const w of m.warnings) ul.append(el('li', { text: w }));
	}

	// ---- the toolbar and the mouse -----------------------------------------------------------------------------------
	function setTool(t) {
		M.tool = t;
		for (const b of document.querySelectorAll('[data-mtool]')) b.classList.toggle('on', b.dataset.mtool === t);
		$('paintRow').style.display = t === 'paint' ? '' : 'none';
		redraw();
	}
	function drawBrush() {
		const r = $('paintPick');
		r.textContent = '';
		r.append(picButton(M.brush, 'textures', n => { if (n) { M.brush = n; drawBrush(); } }));
	}
	function canvasPos(e) { const r = $('modelView').getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; }
	function handleAt(C, sx, sy) {
		let best = null, bd = 9;
		for (const h of handles()) {
			const a = toScreen(C, h.o), b = toScreen(C, addv(h.o, scl(h.dir, h.len)));
			if (!a || !b) continue;
			const dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy || 1;
			const t = Math.min(Math.max(((sx - a[0]) * dx + (sy - a[1]) * dy) / l2, 0.25), 1);
			const d = Math.hypot(sx - a[0] - dx * t, sy - a[1] - dy * t);
			if (d < bd) { bd = d; best = h; }
		}
		return best;
	}
	function initMouse() {
		const cv = $('modelView');
		cv.addEventListener('contextmenu', e => e.preventDefault());
		cv.addEventListener('mousedown', e => {
			const [sx, sy] = canvasPos(e), C = camera(), m = model();
			e.preventDefault();
			cv.focus();
			const ring = e.button === 0 && ringAt(C, sx, sy);
			if (ring && m) {   // drag a ring round
				M.drag = { ring: ring.k, r: ring, x: sx, a0: ringAngle(C, ring, sx, sy), rot0: box().rot[ring.k], moved: false };
				return;
			}
			if (e.button === 1 || (e.button === 0 && e.shiftKey && M.tool !== 'paint')) { M.drag = { pan: true, x: e.clientX, y: e.clientY, t: M.cam.target.slice() }; return; }
			if (e.button === 2) { M.drag = { orbit: true, x: e.clientX, y: e.clientY, yaw: M.cam.yaw, pitch: M.cam.pitch, still: true }; return; }
			const h = e.button === 0 && handleAt(C, sx, sy);
			if (h && m) {   // drag an arrow
				const a = toScreen(C, h.o), b = toScreen(C, addv(h.o, scl(h.dir, h.len)));
				const px = Math.hypot(b[0] - a[0], b[1] - a[1]) / h.len;
				M.drag = { h, x: sx, y: sy, sdir: [(b[0] - a[0]) / (px * h.len), (b[1] - a[1]) / (px * h.len)], px, start: JSON.stringify(box()), moved: false };
				return;
			}
			const hit = pick(ray(C, sx, sy));
			if (M.tool === 'paint' && hit && m) {
				const b = m.boxes[hit.i];
				if (e.altKey) { M.brush = b.faces[hit.face]; drawBrush(); return; }   // pick the face's picture up
				M.sel = hit.i;
				pushUndo(m);
				if (e.ctrlKey) b.faces[hit.face] = null; else if (e.shiftKey) for (const f of MD.FACES) b.faces[f] = M.brush; else b.faces[hit.face] = M.brush;
				b.dirty = true;
				after(m);
				return;
			}
			// Click a box to pick it; drag anywhere else to look around.
			M.drag = { orbit: true, x: e.clientX, y: e.clientY, yaw: M.cam.yaw, pitch: M.cam.pitch, still: true, hit };
		});
		window.addEventListener('mousemove', e => {
			if (!M.shown) return;
			const dr = M.drag;
			if (!dr) {
				if (e.target !== cv) return;
				const [sx, sy] = canvasPos(e), C = camera(), h = handleAt(C, sx, sy), rg = !h && ringAt(C, sx, sy);
				const hv = h ? h.k * 2 + (h.sign > 0 ? 0 : 1) : rg ? 10 + rg.k : null;
				if (hv !== M.hover) { M.hover = hv; redraw(); }
				cv.style.cursor = h || rg ? 'grab' : M.tool === 'paint' ? 'crosshair' : '';
				return;
			}
			if (dr.ring !== undefined) {
				const m = model(), b = box(), [sx, sy] = canvasPos(e), C = camera();
				// Round the ring where it faces you; seen edge-on, sideways drags turn it (half a degree a pixel).
				const a = dr.a0 === null ? null : ringAngle(C, dr.r, sx, sy);
				let delta = a === null ? (sx - dr.x) * 0.5 : wrapDeg(a - dr.a0);
				if (a !== null) { if (dr.last !== undefined) { while (delta - dr.last > 180) delta -= 360; while (delta - dr.last < -180) delta += 360; } dr.last = delta; }
				dr.fine = e.shiftKey;
				const step = e.shiftKey ? 1 : 15, v = wrapDeg(Math.round((dr.rot0 + delta) / step) * step);
				if (v !== b.rot[dr.ring]) {
					if (!dr.moved) { pushUndo(m); dr.moved = true; }
					b.rot[dr.ring] = v;
					b.dirty = true;
					const i = $(`boxRot${'XYZ'[dr.ring]}`);
					if (i) i.value = fmt(v);
				}
				redraw();
				return;
			}
			if (dr.orbit) {
				const dx = e.clientX - dr.x, dy = e.clientY - dr.y;
				if (Math.abs(dx) + Math.abs(dy) > 3) dr.still = false;
				if (dr.still) return;
				M.cam.yaw = dr.yaw + dx * 0.008;
				M.cam.pitch = Math.min(Math.max(dr.pitch + dy * 0.008, -1.45), 1.45);
				redraw();
			} else if (dr.pan) {
				const C = camera(), k = M.cam.dist * Math.tan(FOV / 2) * 2 / C.h;
				M.cam.target = addv(dr.t, addv(scl(C.r, -(e.clientX - dr.x) * k), scl(C.u, (e.clientY - dr.y) * k)));
				redraw();
			} else if (dr.h) {
				const m = model(), b = box();
				const [sx, sy] = canvasPos(e);
				const along = snapV(((sx - dr.x) * dr.sdir[0] + (sy - dr.y) * dr.sdir[1]) / dr.px);
				const o = JSON.parse(dr.start);
				if (!dr.moved && along) { pushUndo(m); dr.moved = true; }
				b.from = o.from.slice(); b.size = o.size.slice(); b.pivot = o.pivot && o.pivot.slice();
				if (M.tool === 'move') { const v = [0, 0, 0]; v[dr.h.k] = along; moveBy(b, v); }
				else {   // grow (or shrink) out of that face; the other face stays where it is
					const k = dr.h.k, n = Math.max(o.size[k] + along, 0) - o.size[k];
					b.size[k] = o.size[k] + n;
					if (dr.h.sign < 0) b.from[k] = o.from[k] - n;
					if (!b.pivot) {   // turning about its middle, which moved: keep the opposite face where it was
						const opposite = q => { const a = [0, 0, 0]; a[k] = -dr.h.sign * q.size[k] / 2; return addv(centre(q), turnDir(q, a)); };
						moveBy(b, sub(opposite(o), opposite(b)));
					}
				}
				b.dirty = true;
				drawLeftNumbers();
				redraw();
			}
		});
		window.addEventListener('mouseup', () => {
			const dr = M.drag;
			if (!dr) return;
			M.drag = null;
			if (dr.orbit && dr.still) { M.sel = dr.hit ? dr.hit.i : M.sel; refreshAll(); return; }
			if ((dr.h || dr.ring !== undefined) && dr.moved) after(model());
			redraw();
		});
		cv.addEventListener('wheel', e => {
			e.preventDefault();
			M.cam.dist = Math.min(Math.max(M.cam.dist * (e.deltaY > 0 ? 1.12 : 1 / 1.12), 8), 400);
			redraw();
		}, { passive: false });
	}
	// While dragging, only the number boxes change (redrawing the whole panel would drop the drag's focus).
	function drawLeftNumbers() {
		const b = box();
		if (!b) return;
		for (const [key, id] of [['from', 'boxFrom'], ['size', 'boxSize'], ['pivot', 'boxPivot']])
			if (b[key]) b[key].forEach((v, k) => { const i = $(`${id}${'XYZ'[k]}`); if (i) i.value = fmt(v); });
	}

	function key(e) {
		const m = model(), b = box();
		if (e.ctrlKey && e.key.toLowerCase() === 'd') { e.preventDefault(); duplicateBox(); return; }
		if (e.ctrlKey || e.altKey) return;
		if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); deleteBox(); return; }
		const tools = { g: 'move', s: 'size', r: 'rotate', p: 'paint' };
		if (tools[e.key]) { setTool(tools[e.key]); return; }
		if (e.key === 'f' && b) { M.cam.target = centre(b); redraw(); return; }
		const step = M.snap * (e.shiftKey ? 4 : 1);
		const nudge = { ArrowLeft: [-step, 0, 0], ArrowRight: [step, 0, 0], ArrowUp: [0, 0, -step], ArrowDown: [0, 0, step], PageUp: [0, step, 0], PageDown: [0, -step, 0] }[e.key];
		if (nudge && m && b) { e.preventDefault(); edit(q => moveBy(q, nudge)); }
	}

	function refresh() {
		drawLeft();
		drawRight();
		redraw();
	}
	function setCam(yaw, pitch) { M.cam.yaw = yaw; M.cam.pitch = pitch; redraw(); }

	function init() {
		for (const b of document.querySelectorAll('[data-mtool]')) b.onclick = () => setTool(b.dataset.mtool);
		$('snapPick').onchange = e => { M.snap = +e.target.value; };
		$('spinBox').onchange = e => { M.spin = e.target.checked; redraw(); };
		$('camFront').onclick = () => setCam(0, 0.12);
		$('camSide').onclick = () => setCam(-Math.PI / 2, 0.12);
		$('camTop').onclick = () => setCam(0, 1.45);
		$('camReset').onclick = () => { M.cam = { yaw: 0.65, pitch: 0.45, dist: 52, target: [0, 8, 0] }; redraw(); };
		$('addBoxBtn').onclick = addBox;
		initMouse();
		window.addEventListener('resize', () => { if (M.shown) redraw(); });
	}
	function shown(on) {
		M.shown = on;
		if (!on) return;
		if (!M.gl && !initGL()) { alert('This browser has no WebGL 2, which the model maker needs.'); return; }
		if (!M.brush) M.brush = firstTexture();
		drawBrush();
		setTool(M.tool);
		redraw();
	}
	function open(name) { if (name && S.models.has(name)) { M.name = name; M.sel = 0; } }

	return { init, shown, refresh, open, newModel, undo, redo, key, state: M, pick, ray, camera, addBox, setTool, draw, rings };
})();
