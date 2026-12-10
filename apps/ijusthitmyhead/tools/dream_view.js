// =====================================================================================================================
// The Dream Maker's 3DS view: the dream you're editing, drawn the way the game's top screen draws it, and walkable.
//
// It copies the game, not just its idea: render.c's mesh (columns, walls stacked from texture-sized pieces, roofs,
// shading by facing, the atlas's half-texel inset), world.v.pica's per-vertex fog, wobble and warp, the texture
// stages (picture x light, breathing, fog toward the sky), lamp light (light_update, lamps that flicker with their
// pictures), the gradient sky and sky picture, standing objects and their bob / hover / pulse / shy / frames, moving
// floors (frames, scroll), wall effects (bob, hover, pulse, shy, fade, and the floor left behind), floating captions,
// game.txt's pixel_size / wobble / warp / frame_rate / lamp_pictures, and player.c's walking (step up 0.4, headroom,
// solid objects, gravity, head bob), and things (things.c: moving pictures and box models placed anywhere; render.c
// draw_models). Keep it in step with those files when they change.
// Not shown: the 3D slider, chat boxes, the end-of-night effects, the bottom screen.
// =====================================================================================================================
'use strict';

const DV = (() => {
	// render.c
	const FOV = 60 * Math.PI / 180, NEAR = 0.02, FAR = 64, WARP_MIN_W = 1.0, WOBBLE_NEAR = 1.5, WOBBLE_RAMP = 1.0;   // render.c
	const SKY_SIDES = 12, SKY_R = 8, SKY_TOP_Y = 0.6 * SKY_R;
	const SHADE_TOP = 1.0, SHADE_NS = 0.82, SHADE_EW = 0.66, SHADE_CEIL = 0.55;
	const TOP_W = 400, TOP_H = 240;
	// game.h
	const PPT = 32, EYE_HEIGHT = 0.7, MAX_OBJECTS = 4096, MAX_FX = 128, MAX_SPOTS = 32, MAX_THINGS = 64;
	// player.c
	const WALK = 2.2, RUN = 4.0, TURN = 2.4, RADIUS = 0.2, STEP_UP = 0.4, HEADROOM = 1.0, GRAVITY = 12, STEP_EASE = 10;
	const PITCH_SPEED = 1.5, PITCH_MAX = 1.05;   // player.c: looking up and down (X / B on the 3DS; R / F here)
	const TOUCH_REACH = 0.08;

	const V = {
		on: false, scale: 0, gl: null, prog: null, loc: {}, tex: new Map(), clips: new Map(), missing: null,
		world: null, sig: '', player: null, keys: new Set(), raf: 0, last: 0,
		look: { pixel: 1, wobble: 0, warp: 0, fps: 60, lamps: ['lamp'] }, touched: '', time: null,
	};
	const $ = id => document.getElementById(id);

	// ---- matrices (column-major, as WebGL wants) ----------------------------------------------------------------
	const ident = () => { const m = new Float32Array(16); m[0] = m[5] = m[10] = m[15] = 1; return m; };
	function mul(a, b) {
		const o = new Float32Array(16);
		for (let c = 0; c < 4; c++)
			for (let r = 0; r < 4; r++) {
				let s = 0;
				for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
				o[c * 4 + r] = s;
			}
		return o;
	}
	const translate = (x, y, z) => { const m = ident(); m[12] = x; m[13] = y; m[14] = z; return m; };
	const scaleM = s => { const m = ident(); m[0] = m[5] = m[10] = s; return m; };
	function rotX(a) {   // citro3d's Mtx_RotateX: the standard right-handed turn
		const m = ident(), c = Math.cos(a), s = Math.sin(a);
		m[5] = c; m[9] = -s; m[6] = s; m[10] = c;
		return m;
	}
	// render.c make_view's turn: the tilt (looking up turns the world down), then the yaw.
	const lookOf = p => mul(rotX(-(p.pitch || 0)), rotY(p.yaw));
	function rotY(a) {   // citro3d's Mtx_RotateY: the standard right-handed turn
		const m = ident(), c = Math.cos(a), s = Math.sin(a);
		m[0] = c; m[8] = s; m[2] = -s; m[10] = c;
		return m;
	}
	function persp(fovy, aspect, near, far) {
		const f = 1 / Math.tan(fovy / 2), m = new Float32Array(16);
		m[0] = f / aspect; m[5] = f; m[10] = (far + near) / (near - far); m[11] = -1; m[14] = 2 * far * near / (near - far);
		return m;
	}
	function apply(m, x, y, z) {
		return [m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13],
		        m[2] * x + m[6] * y + m[10] * z + m[14], m[3] * x + m[7] * y + m[11] * z + m[15]];
	}

	// ---- shaders: world.v.pica, and the texture stages of bind_state --------------------------------------------
	const VS = `#version 300 es
in vec3 aPos; in vec2 aUv; in vec3 aCol;
uniform mat4 uProj, uView;
uniform vec2 uFog;     // start, 1 / (end - start)
uniform vec3 uFogDir;  // straight ahead along the ground, in eye space: fog goes by how far ahead (world.v.pica)
uniform vec4 uSnap;    // wobble grid x, y, 1/x, 1/y
uniform vec4 uWarp;    // how affine, smallest w, wobble from depth z, whole 1 / w further
uniform vec4 uUvXf;    // uv * xy + zw: render.c's uvoff (frames, scroll), plus a scale (pictures here aren't in an atlas)
uniform vec3 uTint;    // a model's light (render.c draw_models puts it in texture stage 1); 1 otherwise
out vec3 vUvk; out vec4 vCol;
void main() {
	vec4 r1 = uView * vec4(aPos, 1.0);
	vec4 r3 = uProj * r1;
	float a = clamp((r3.w - uWarp.z) * uWarp.w, 0.0, 1.0);             // wobble, none near you (world.v.pica)
	if (a > 0.0) r3.xy = mix(r3.xy, floor(r3.xy * (1.0 / r3.w) * uSnap.xy + 0.5) * uSnap.zw * r3.w, a);
	gl_Position = r3;
	float k = 1.0 + uWarp.x * (max(uWarp.y, r3.w) - 1.0);              // warp: send (uv * k, k)
	vUvk = vec3((aUv * uUvXf.xy + uUvXf.zw) * k, k);
	float fog = clamp((dot(uFogDir, r1.xyz) - uFog.x) * uFog.y, 0.0, 1.0);
	vCol = vec4(aCol * uTint, 1.0 - fog);
}`;
	const FS = `#version 300 es
precision highp float;
in vec3 vUvk; in vec4 vCol;
uniform sampler2D uTex;
uniform bool uTextured;
uniform float uBright;     // stage 1: breathing
uniform vec3 uSky;         // stage 2: fog toward the sky colour
uniform float uAlphaMul;   // stage 4 (see-through wall effects)
uniform float uAlphaRef;   // alpha test: keep alpha > this
uniform vec4 uGrade[3];    // the dream's colours (grade.c): each row, applied to the picture as render.c does to its atlas
out vec4 outColor;
void main() {
	vec3 c; float a;
	if (uTextured) {
		vec4 t = texture(uTex, vUvk.xy / vUvk.z);
		vec4 p = vec4(t.rgb, 1.0);
		vec3 g = clamp(vec3(dot(uGrade[0], p), dot(uGrade[1], p), dot(uGrade[2], p)), 0.0, 1.0);
		c = g * vCol.rgb; a = t.a;
	}
	else { c = vCol.rgb; a = vCol.a; }
	c *= uBright;
	c = c * vCol.a + uSky * (1.0 - vCol.a);
	a *= uAlphaMul;
	if (a <= uAlphaRef) discard;
	outColor = vec4(c, a);
}`;

	function initGL() {
		const cv = $('view3d');
		const gl = cv.getContext('webgl2', { antialias: false, preserveDrawingBuffer: false, alpha: false, powerPreference: 'low-power' });
		if (!gl) return false;
		const sh = (type, src) => {
			const s = gl.createShader(type);
			gl.shaderSource(s, src);
			gl.compileShader(s);
			if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
			return s;
		};
		const p = gl.createProgram();
		gl.attachShader(p, sh(gl.VERTEX_SHADER, VS));
		gl.attachShader(p, sh(gl.FRAGMENT_SHADER, FS));
		gl.bindAttribLocation(p, 0, 'aPos');
		gl.bindAttribLocation(p, 1, 'aUv');
		gl.bindAttribLocation(p, 2, 'aCol');
		gl.linkProgram(p);
		if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p));
		V.gl = gl;
		V.prog = p;
		for (const n of ['uProj', 'uView', 'uFog', 'uFogDir', 'uSnap', 'uWarp', 'uUvXf', 'uTex', 'uTextured', 'uBright', 'uSky', 'uAlphaMul', 'uAlphaRef', 'uTint', 'uGrade'])
			V.loc[n] = gl.getUniformLocation(p, n);
		V.vao = gl.createVertexArray();
		V.buf = gl.createBuffer();
		const t = gl.createTexture();   // a missing picture: magenta and black, as a loud placeholder
		gl.bindTexture(gl.TEXTURE_2D, t);
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE,
			new Uint8Array([255, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255]));
		texParams(gl, gl.REPEAT);
		V.missing = { t, w: 16, h: 16 };
		return true;
	}
	function texParams(gl, wrap) {
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
	}
	// A picture's texture (clamped; or repeating, for a scrolling floor). Pictures are kept apart instead of in an
	// atlas, with the atlas's half-texel inset copied into their corners.
	// Sprite sheets (pictures named like flower_x4): frame j of one is "name#j" here (j 1..n-1; the name alone is
	// frame 0), the way render.c adds a sheet's frames as pictures of their own.
	const baseOf = id => id ? id.split('#')[0] : id;
	const frameOf = id => { const i = id ? id.indexOf('#') : -1; return i < 0 ? 0 : +id.slice(i + 1); };
	const sheetN = name => { const p = name && S.pics.get(baseOf(name)); return p ? p.n || 1 : 1; };
	const extra = name => { const n = sheetN(name), out = []; for (let j = 1; j < n; j++) out.push(`${name}#${j}`); return out; };
	const expand = name => [name, ...extra(name)];
	const MAX_FRAMES = 16;
	// The frames a tile kind plays, as dream.c fills them in (roughly: an over-long list is just cut).
	const framesOf = t => [...extra(t.top), ...t.frames.flatMap(expand)].slice(0, MAX_FRAMES);
	const objFramesOf = t => t.object ? [...extra(t.object), ...t.objFrames.flatMap(expand)].slice(0, MAX_FRAMES) : [];
	const sideFramesOf = t => t.side && t.side !== t.top ? extra(t.side) : [];
	const scrolls = t => !!t.scroll;   // a sheet slides too: each frame its own repeating texture (texOf "name#j", true)
	// Video clips (romfs/video/NAME.ijv; video.c): "@NAME" as a picture name is that clip, decoded here as the game
	// does (tokens: 0x00-0x7F skip n+1 pixels, 0x80-0xBF n+1 pixels of the next byte's colour, 0xC0-0xFF n+1
	// pixels packed two a byte, high nibble first), playing in a loop at its own speed. No colour effects here.
	const isClip = name => typeof name === 'string' && name[0] === '@';
	function clipOf(name) {
		const b = S.videos && S.videos.get(name.slice(1));
		if (!b) return null;
		let c = V.clips.get(name);
		if (c && c.b === b) return c;
		const gl = V.gl;
		if (c) gl.deleteTexture(c.t);
		const w = b[4] | b[5] << 8, h = b[6] | b[7] << 8, ncol = b[9];
		c = { b, w, h, fps: b[8] || 1, frames: b[10] | b[11] << 8, pal: b.subarray(16, 16 + 3 * ncol), data: 16 + 3 * ncol,
		      idx: new Uint8Array(w * h), rgba: new Uint8Array(w * h * 4), frame: 0, pos: 16 + 3 * ncol, shown: -1, t: gl.createTexture() };
		gl.bindTexture(gl.TEXTURE_2D, c.t);
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
		texParams(gl, gl.CLAMP_TO_EDGE);
		V.clips.set(name, c);
		return c;
	}
	function clipDecode(c) {
		const b = c.b;
		if (c.pos + 4 > b.length) return false;
		const len = b[c.pos] | b[c.pos + 1] << 8 | b[c.pos + 2] << 16 | b[c.pos + 3] << 24;
		let p = c.pos + 4, i = 0;
		const end = p + len, n = c.w * c.h;
		while (p < end && i < n) {
			const t = b[p++];
			if (t < 0x80) i += t + 1;
			else if (t < 0xC0) { const col = b[p++] & 15; for (let k = t - 0x7F; k > 0 && i < n; k--) c.idx[i++] = col; }
			else { const k = t - 0xBF; for (let j = 0; j < k && i < n; j++) c.idx[i++] = (j & 1) ? b[p + (j >> 1)] & 15 : b[p + (j >> 1)] >> 4; p += (k + 1) >> 1; }
		}
		c.pos = end;
		return true;
	}
	function clipTex(name, time) {
		const c = clipOf(name);
		if (!c) return V.missing;
		const want = Math.floor(time * c.fps) % c.frames;
		if (want < c.frame - 1 || c.frame === 0) { c.pos = c.data; c.frame = 0; c.idx.fill(0); }
		while (c.frame <= want && clipDecode(c)) c.frame++;
		const gl = V.gl;
		if (c.shown !== want) {
			for (let i = 0; i < c.idx.length; i++) {
				const k = c.idx[i] * 3;
				c.rgba[i * 4] = c.pal[k]; c.rgba[i * 4 + 1] = c.pal[k + 1]; c.rgba[i * 4 + 2] = c.pal[k + 2]; c.rgba[i * 4 + 3] = 255;
			}
			gl.bindTexture(gl.TEXTURE_2D, c.t);
			gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, c.w, c.h, gl.RGBA, gl.UNSIGNED_BYTE, c.rgba);
			c.shown = want;
		}
		return { t: c.t, w: c.w, h: c.h };
	}
	const clipShape = name => { const b = S.videos && S.videos.get(name); return b ? [b[4] | b[5] << 8, b[6] | b[7] << 8] : [4, 3]; };
	function texOf(name, repeat) {
		if (isClip(name)) return clipTex(name, (V.clipTime || 0));
		name = baseOf(name);
		const p = name && S.pics.get(name);
		if (!p) return V.missing;
		// Repeating, a sheet's frame is cut out on its own (render.c cut_scroll_sheet); clamped, the whole sheet.
		const j = repeat && (p.n || 1) > 1 ? frameOf(arguments[0]) : -1;
		const key = name + (repeat ? '/r' : '') + (j >= 0 ? '#' + j : '');
		let e = V.tex.get(key);
		if (e && e.img === p.img) return e;
		const gl = V.gl;
		if (e) gl.deleteTexture(e.t);
		const t = gl.createTexture();
		gl.bindTexture(gl.TEXTURE_2D, t);
		gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
		let src = p.img;
		if (j >= 0) {
			src = document.createElement('canvas');
			src.width = p.w; src.height = p.h;
			src.getContext('2d').drawImage(p.img, j * p.w, 0, p.w, p.h, 0, 0, p.w, p.h);
		}
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, src);
		texParams(gl, repeat ? gl.REPEAT : gl.CLAMP_TO_EDGE);
		e = { t, w: p.w, h: p.h, img: p.img };
		V.tex.set(key, e);
		return e;
	}
	const picSize = name => { const p = name && S.pics.get(baseOf(name)); return p ? [p.w, p.h] : [32, 32]; };
	// Top-left, top-right, bottom-left, bottom-right; v = 0 is the picture's top row. Pulled in half a texel (render.c
	// inset) so the nearest texel at each edge is the same one the 3DS picks. A sheet's frame: its slice.
	function corners(name) {
		if (isClip(name)) {
			const [w, h] = clipShape(name.slice(1)), du = 0.5 / w, dv = 0.5 / h;
			return { u: [du, 1 - du, du, 1 - du], v: [dv, dv, 1 - dv, 1 - dv] };
		}
		const [w, h] = picSize(name), n = sheetN(name), j = frameOf(name), du = 0.5 / (w * n), dv = 0.5 / h;
		const u0 = j / n + du, u1 = (j + 1) / n - du;
		return { u: [u0, u1, u0, u1], v: [dv, dv, 1 - dv, 1 - dv] };
	}
	// The uUvXf that moves a face made with picture "from"'s corners onto picture "to" (frames).
	function uvTo(from, to) {
		const a = corners(from), b = corners(to);
		const sx = (b.u[1] - b.u[0]) / (a.u[1] - a.u[0]), sy = (b.v[2] - b.v[0]) / (a.v[2] - a.v[0]);
		return [sx, sy, b.u[0] - a.u[0] * sx, b.v[0] - a.v[0] * sy];
	}
	const SCROLL_CORNERS = { u: [0, 1, 0, 1], v: [0, 0, 1, 1] };

	// ---- the dream, as dream_load would hold it -------------------------------------------------------------------
	function readLook() {
		const t = S.gameTxt || '';
		const num = (k, d) => { const m = new RegExp(`^[ \\t]*${k}[ \\t]*=[ \\t]*([-+0-9.]+)`, 'm').exec(t); return m ? parseFloat(m[1]) : d; };
		const px = num('pixel_size', 1), wo = num('wobble', 0), wa = num('warp', 0), fr = num('frame_rate', 60);
		const lm = /^[ \t]*lamp_pictures[ \t]*=([^#\r\n]*)/m.exec(t);
		V.look = {
			pixel: px < 1 ? 1 : px > 4 ? 4 : Math.floor(px + 0.5), wobble: Math.min(Math.max(wo, 0), 8), warp: Math.min(Math.max(wa, 0), 1),
			fps: fr < 45 ? 30 : 60, lamps: lm ? lm[1].split(/[, \t]+/).filter(Boolean) : ['lamp'],
		};
	}
	const hex = s => { const v = parseInt(s || 'FFFFFF', 16); return [(v >> 16 & 255) / 255, (v >> 8 & 255) / 255, (v & 255) / 255]; };
	// The dream's colours as one affine matrix (rows of 4): a copy of grade.c's grade_make (keep them in step).
	function gradeOf(contrast, saturation, hue, invert) {
		const mul = (a, b) => a.map(r => [0, 1, 2, 3].map(j => r[0] * b[0][j] + r[1] * b[1][j] + r[2] * b[2][j] + (j === 3 ? r[3] : 0)));
		let m = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0]];
		const L = [0.299, 0.587, 0.114];
		if (hue) {
			const a = hue * Math.PI / 180, c = Math.cos(a), s = Math.sin(a);
			const T = [[0.299, 0.587, 0.114], [0.596, -0.274, -0.322], [0.211, -0.523, 0.312]];
			const Ti = [[1, 0.956, 0.621], [1, -0.272, -0.647], [1, -1.106, 1.703]];
			const R = [[1, 0, 0], [0, c, -s], [0, s, c]];
			const RT = R.map(r => [0, 1, 2].map(j => r[0] * T[0][j] + r[1] * T[1][j] + r[2] * T[2][j]));
			m = mul(Ti.map(r => [0, 1, 2].map(j => r[0] * RT[0][j] + r[1] * RT[1][j] + r[2] * RT[2][j]).concat(0)), m);
		}
		if (saturation !== 1) m = mul([0, 1, 2].map(i => [0, 1, 2].map(j => (1 - saturation) * L[j] + (i === j ? saturation : 0)).concat(0)), m);
		if (contrast !== 1) m = mul([0, 1, 2].map(i => [0, 1, 2].map(j => i === j ? contrast : 0).concat(0.5 * (1 - contrast))), m);
		if (invert) m = mul([0, 1, 2].map(i => [0, 1, 2].map(j => i === j ? 1 - 2 * invert : 0).concat(invert)), m);
		return { m, on: !!hue || saturation !== 1 || contrast !== 1 || !!invert };
	}
	const gradeRgb = (g, c) => !g.on ? c : g.m.map(r => Math.min(1, Math.max(0, Math.round((r[0] * c[0] + r[1] * c[1] + r[2] * c[2] + r[3]) * 255) / 255)));

	function buildWorld(d) {
		const W = { d, w: d.w, h: d.h, tiles: d.tiles };
		const index = new Map();
		d.tiles.forEach((t, i) => index.set(t.ch, i));
		W.cells = d.grid.map(r => r.map(ch => index.has(ch) ? index.get(ch) : -1));
		W.kind = (x, z) => (x < 0 || z < 0 || x >= W.w || z >= W.h) ? -1 : W.cells[z][x];
		W.tile = (x, z) => { const k = W.kind(x, z); return k < 0 ? null : d.tiles[k]; };
		let lo = 1e9, hi = -1e9;
		for (let z = 0; z < W.h; z++) for (let x = 0; x < W.w; x++) { const t = W.tile(x, z); if (t) { lo = Math.min(lo, t.height); hi = Math.max(hi, t.height); } }
		if (lo > hi) lo = hi = 0;
		W.bottom = lo - 2;
		const s = d.set;
		W.sky = hex(s.sky); W.skyTop = s.sky_top ? hex(s.sky_top) : null; W.skyHex = s.sky; W.skyTopHex = s.sky_top;
		W.light = hex(s.light); W.lamp = hex(s.lamp_colour || 'FFFFFF'); W.dark = s.darkness || 0;
		// Its colours (dream.c's end of dream_load): the sky like the pictures, light and lamps only hue and saturation.
		W.grade = gradeOf(s.contrast ?? 1, s.saturation ?? 1, s.hue ?? 0, s.invert ?? 0);
		if (W.grade.on) {
			const tint = gradeOf(1, s.saturation ?? 1, s.hue ?? 0, 0);
			W.sky = gradeRgb(W.grade, W.sky);
			if (W.skyTop) W.skyTop = gradeRgb(W.grade, W.skyTop);
			W.light = gradeRgb(tint, W.light); W.lamp = gradeRgb(tint, W.lamp);
			W.tintGrade = tint;   // box tints (render.c build_models)
		}
		W.fog = s.fog; W.breathe = s.breathe ? s.breathe[0] : 0; W.breathePeriod = s.breathe ? s.breathe[1] : 1;
		W.skyPic = s.sky_picture; W.fall = s.edges === 'fall';
		W.yaw = Math.max(0, ['north', 'east', 'south', 'west'].indexOf(s.facing)) * Math.PI / 2;
		// Arrival cells (the last kind marked spawn / start counts), in row order.
		const sp = d.tiles.filter(t => t.spawn).pop(), st = d.tiles.filter(t => t.start).pop();
		W.spawns = []; W.starts = [];
		for (let z = 0; z < W.h; z++)
			for (let x = 0; x < W.w; x++) {
				const t = W.tile(x, z);
				if (sp && t === sp && W.spawns.length < 32) W.spawns.push([x, z]);
				if (st && t === st && W.starts.length < 32) W.starts.push([x, z]);
			}
		// Cells with wall effects (the first MAX_FX in row order), standing objects, caption spots.
		W.fx = d.grid.map(r => r.map(() => false));
		let nfx = 0;
		for (let z = 0; z < W.h; z++) for (let x = 0; x < W.w; x++) { const t = W.tile(x, z); if (t && tileHasFx(t) && nfx < MAX_FX) { W.fx[z][x] = true; nfx++; } }
		W.floors = floorsOf(W);
		W.objects = [];
		for (let z = 0; z < W.h; z++)
			for (let x = 0; x < W.w; x++) {
				const t = W.tile(x, z);
				if (!t || (!t.object && !t.video) || W.objects.length >= MAX_OBJECTS) continue;
				const [pw, ph] = t.video ? clipShape(t.video) : picSize(t.object);
				const w = t.video ? t.size : pw / PPT * t.size, h = t.video ? t.size * ph / pw : ph / PPT * t.size;
				W.objects.push({ x: x + 0.5, z: z + 0.5, y: t.height, w, h, r: Math.min(Math.max(w * 0.35, 0.12), 0.45), t });
			}
		W.spots = [];
		const capTiles = d.tiles.filter(t => t.caption).sort((a, b) => (a.capLine < 0 ? 1e9 : a.capLine) - (b.capLine < 0 ? 1e9 : b.capLine));
		for (const t of capTiles) {
			let above = 1;
			if (t.video) { const [vw, vh] = clipShape(t.video); above = t.size * vh / vw + t.hover + t.bob + 0.25; }
			else if (t.object) above = picSize(t.object)[1] / PPT * t.size + t.hover + t.bob + 0.25;
			for (let z = 0; z < W.h; z++)
				for (let x = 0; x < W.w; x++)
					if (W.tile(x, z) === t && W.spots.length < MAX_SPOTS)
						W.spots.push({ x: x + 0.5, z: z + 0.5, y: t.height + above + t.wall_hover + Math.abs(t.wall_bob), text: t.caption, range: t.caption_range });
		}
		// Things (dream.c): the kinds the file defines (with a picture or a model there is), the copies placed in the map.
		W.models = new Map();
		const kinds = new Map();
		for (const k of d.things) {
			if (!k.counted || kinds.has(k.name)) continue;
			const m = k.model && S.models.get(k.model);
			if (k.model ? !m : !k.pic && !(k.video && S.videos && S.videos.has(k.video))) continue;
			if (m && !W.models.has(k.model)) W.models.set(k.model, { m, ext: MD.extent(m) });
			kinds.set(k.name, k);
		}
		W.things = [];
		for (const p of d.places.slice(0, MAX_THINGS)) {
			const k = kinds.get(p.name);
			if (!k || p.x < 0 || p.z < 0 || p.x > W.w || p.z > W.h) continue;
			W.things.push({ k, home_x: p.x, home_z: p.z, turn: p.turn * Math.PI / 180 });
		}
		thingsStart(W);
		W.groups = null;   // the mesh, made by buildMesh
		return W;
	}

	// ---- things (things.c) -----------------------------------------------------------------------------------------
	const THING_STEP = 0.4, TURN_RATE = 6;
	// dream.c set_floors (keep in step): where you stand on each cell; a walk_through cell takes the lowest solid
	// floor next to it, spread through thick walk_through walls; none near: its own height.
	function floorsOf(W) {
		const f = Array.from({ length: W.h }, (_, z) => Array.from({ length: W.w }, (_, x) => {
			const t = W.tile(x, z);
			return !t ? 0 : t.walk_through ? Infinity : t.height;
		}));
		// The tile whose top that floor is (floor_kind), for drawing the inside.
		W.floorTile = Array.from({ length: W.h }, (_, z) => Array.from({ length: W.w }, (_, x) => W.tile(x, z)));
		for (let changed = true; changed; ) {
			changed = false;
			for (let z = 0; z < W.h; z++) for (let x = 0; x < W.w; x++) {
				const t = W.tile(x, z);
				if (!t || !t.walk_through) continue;
				for (const [dx, dz] of [[0, -1], [0, 1], [-1, 0], [1, 0]]) {
					if (!W.tile(x + dx, z + dz)) continue;
					const n = f[z + dz][x + dx];
					if (n < f[z][x] - 0.0001) { f[z][x] = n; W.floorTile[z][x] = W.floorTile[z + dz][x + dx]; changed = true; }
				}
			}
		}
		for (let z = 0; z < W.h; z++) for (let x = 0; x < W.w; x++) if (f[z][x] === Infinity) f[z][x] = W.tile(x, z).height;
		return f;
	}
	const floorOf = (W, x, z) => W.floors[z][x];   // dream_floor: needs a tile there
	const floorAt = (W, x, z) => { const cx = Math.floor(x), cz = Math.floor(z); return W.tile(cx, cz) ? floorOf(W, cx, cz) : W.bottom; };
	function thingsStart(W) {
		for (const t of W.things) {
			const k = t.k;
			Object.assign(t, { x: t.home_x, z: t.home_z, yaw: t.turn, vx: 0, vz: 0, dir: 1, wait: Math.random(), angle: 0, lift: k.hover, scale: 1 });
			t.y = floorAt(W, t.x, t.z);
			t.tx = t.x; t.tz = t.z;
			const mm = k.model && W.models.get(k.model);
			if (mm) {
				t.w = 2 * mm.ext.radius * k.size; t.h = mm.ext.height * k.size;
				t.r = Math.min(Math.max(mm.ext.radius * k.size * 0.8, 0.12), 1.5);
				t.boxed = true;
				t.foot = mm.ext.foot.map(v => v * k.size);
			} else if (k.video) {
				const [vw, vh] = clipShape(k.video);
				t.w = k.size; t.h = k.size * vh / vw;
				t.r = Math.min(Math.max(t.w * 0.35, 0.12), 0.45);
			} else {
				const [pw, ph] = picSize(k.pic);
				t.w = pw / PPT * k.size; t.h = ph / PPT * k.size;
				t.r = Math.min(Math.max(t.w * 0.35, 0.12), 0.45);
			}
		}
	}
	function canGo(W, t, x, z) {
		const r = Math.min(t.r, 0.45), p = V.player;
		for (let cz = Math.floor(z - r); cz <= Math.floor(z + r); cz++)
			for (let cx = Math.floor(x - r); cx <= Math.floor(x + r); cx++) {
				if (!W.tile(cx, cz) || Math.abs(floorOf(W, cx, cz) - t.y) > THING_STEP + 0.001) return false;
			}
		if (!t.k.ghost && t.k.shy <= 0 && p) { const rr = t.r + RADIUS + 0.02; if ((x - p.x) ** 2 + (z - p.z) ** 2 < rr * rr) return false; }
		return true;
	}
	function walkTo(W, t, gx, gz, step) {
		let dx = gx - t.x, dz = gz - t.z;
		const len = Math.hypot(dx, dz);
		if (len < 1e-4) return false;
		if (len > step) { dx *= step / len; dz *= step / len; }
		let moved = false;
		if (dx && canGo(W, t, t.x + dx, t.z)) { t.x += dx; moved = true; }
		if (dz && canGo(W, t, t.x, t.z + dz)) { t.z += dz; moved = true; }
		return moved;
	}
	function newTarget(W, t) {
		for (let i = 0; i < 8; i++) {
			const a = Math.random() * 2 * Math.PI, r = t.k.range * Math.sqrt(Math.random());
			const x = t.home_x + r * Math.sin(a), z = t.home_z - r * Math.cos(a);
			if (W.tile(Math.floor(x), Math.floor(z))) { t.tx = x; t.tz = z; return; }
		}
		t.tx = t.home_x; t.tz = t.home_z;
	}
	function thingsUpdate(W, dt, time) {
		if (dt <= 0) return;
		const p = V.player;
		for (const t of W.things) {
			const k = t.k, ox = t.x, oz = t.z, step = k.speed * dt;
			const px = p.x - t.x, pz = p.z - t.z, pd = Math.hypot(px, pz);
			if (k.move === 'pace') {
				const gx = t.home_x + (t.dir > 0 ? k.mx : 0), gz = t.home_z + (t.dir > 0 ? k.mz : 0);
				const d2 = (gx - t.x) ** 2 + (gz - t.z) ** 2;
				if (d2 <= step * step || !walkTo(W, t, gx, gz, step)) { if (d2 <= step * step) { t.x = gx; t.z = gz; } t.dir = -t.dir; }
			} else if (k.move === 'wander') {
				if (t.wait > 0) t.wait -= dt;
				else if ((t.tx - t.x) ** 2 + (t.tz - t.z) ** 2 <= step * step || !walkTo(W, t, t.tx, t.tz, step)) { t.wait = 0.5 + 1.5 * Math.random(); newTarget(W, t); }
			} else if (k.move === 'follow') {
				const stop = t.r + RADIUS + 0.15;
				if (pd < k.range) { if (pd > stop) walkTo(W, t, p.x, p.z, Math.min(step, pd - stop)); }
				else walkTo(W, t, t.home_x, t.home_z, step);
			} else if (k.move === 'flee') {
				if (pd < k.range && pd > 1e-3) {
					const ax = -px / pd, az = -pz / pd;
					if (!walkTo(W, t, t.x + ax, t.z + az, step) && !walkTo(W, t, t.x - az, t.z + ax, step)) walkTo(W, t, t.x + az, t.z - ax, step);
				} else if (pd > k.range + 0.5) walkTo(W, t, t.home_x, t.home_z, step * 0.5);
			} else if (k.move === 'fly') {
				const len = Math.hypot(k.mx, k.mz);
				t.x += k.mx / len * step; t.z += k.mz / len * step;
				if (t.x < -2) t.x += W.w + 4; if (t.x > W.w + 2) t.x -= W.w + 4;
				if (t.z < -2) t.z += W.h + 4; if (t.z > W.h + 2) t.z -= W.h + 4;
			} else if (k.move === 'circle') {
				t.angle += step / k.range;
				if (t.angle > 2 * Math.PI) t.angle -= 2 * Math.PI;
				t.x = t.home_x + k.range * Math.sin(t.angle); t.z = t.home_z - k.range * Math.cos(t.angle);
			}
			t.vx = (t.x - ox) / dt; t.vz = (t.z - oz) / dt;
			if (k.move === 'pace' || k.move === 'wander' || k.move === 'follow' || k.move === 'flee') t.y += (floorAt(W, t.x, t.z) - t.y) * Math.min(1, 12 * dt);
			if (k.face && t.vx * t.vx + t.vz * t.vz > 0.0025) {
				let diff = Math.atan2(t.vx, -t.vz) - t.yaw;
				while (diff > Math.PI) diff -= 2 * Math.PI;
				while (diff < -Math.PI) diff += 2 * Math.PI;
				const tr = TURN_RATE * dt;
				t.yaw += diff > tr ? tr : diff < -tr ? -tr : diff;
			}
			const phase = t.home_x * 1.7 + t.home_z * 2.3;
			t.lift = k.hover + k.bob * Math.sin(2 * Math.PI * time / 3 + phase);
			let s = 1 + k.pulse * Math.sin(2 * Math.PI * time / 2.2 + phase);
			if (k.shy > 0) s *= Math.min(Math.max((Math.hypot(p.x - t.x, p.z - t.z) - k.shy) / 0.75, 0), 1);
			t.scale = s;
			t.yaw += k.spin * Math.PI / 180 * dt;
			if (t.yaw > Math.PI) t.yaw -= 2 * Math.PI;
			if (t.yaw < -Math.PI) t.yaw += 2 * Math.PI;
		}
	}
	// A model's faces in tiles, a batch per picture (render.c build_models), sent to the graphics card once.
	function buildModels(W) {
		for (const [, mm] of W.models) {
			const e = { batches: new Map(), rgb: [1, 1, 1], tex: null };
			for (const f of MD.faces(mm.m)) {
				e.tex = f.pic;
				e.rgb = W.tintGrade ? gradeRgb(W.tintGrade, f.tint) : f.tint;
				const c = corners(f.pic);
				quad(e, f.p.map(q => q.map(v => v / 16)), [0, 1, 2, 3].map(i => [c.u[i], c.v[i]]), f.shade);
			}
			mm.batches = [...e.batches].map(([pic, a]) => ({ pic, data: new Float32Array(a), count: a.length / 8 }));
			if (V.gl) for (const b of mm.batches) {
				b.buf = V.gl.createBuffer();
				V.gl.bindBuffer(V.gl.ARRAY_BUFFER, b.buf);
				V.gl.bufferData(V.gl.ARRAY_BUFFER, b.data, V.gl.STATIC_DRAW);
			}
		}
	}
	const thingLevel = (t, y) => { const bottom = t.y + t.lift; return bottom < y + HEADROOM && bottom + t.h * t.scale > y + 0.05; };

	// ---- lamp light (render.c light_setup / light_update / glow_on) ---------------------------------------------
	const frameNow = (time, fps, n) => n ? Math.floor(time * fps) % (n + 1) : 0;
	// random_frames: render.c frame_pick (keep in step): a hash of the step and a salt (a tile's letter, a thing's name).
	function framePick(time, fps, n, rnd, salt) {
		if (!n || !rnd) return frameNow(time, fps, n);
		let x = (Math.imul(Math.floor(time * fps), 2654435761 | 0) ^ Math.imul(salt, 40503)) >>> 0;
		x = (x ^ (x >>> 15)) >>> 0;
		x = Math.imul(x, 2246822519 | 0) >>> 0;
		x = (x ^ (x >>> 13)) >>> 0;
		return x % (n + 1);
	}
	const tileFrame = (time, t, n) => framePick(time, t.fps, n, t.random_frames, t.ch.charCodeAt(0) & 255);
	// render.c's variants (keep in step): a random_frames kind's cells in VARIANTS scattered groups, each its own pick.
	const VARIANTS = 8, MAP_MAX_W = 64;
	function cellVariant(x, z) {
		let h = (Math.imul(x, 73856093) ^ Math.imul(z, 19349663)) >>> 0;
		h = (h ^ (h >>> 13)) >>> 0;
		h = Math.imul(h, 0x5bd1e995) >>> 0;
		h = (h ^ (h >>> 15)) >>> 0;
		return h % VARIANTS;
	}
	// render.c piece_variant (keep in step): each picture-sized piece of a wall its own variant.
	function pieceVariant(ax, az, bx, bz, bot) {
		const a = Math.floor((ax + bx) * 2 + 0.5), b = Math.floor((az + bz) * 2 + 0.5), c = Math.floor(bot * 4 + 0.5);
		let h = (Math.imul(a, 73856093) ^ Math.imul(b, 19349663) ^ Math.imul(c, 83492791)) >>> 0;
		h = (h ^ (h >>> 13)) >>> 0;
		h = Math.imul(h, 0x5bd1e995) >>> 0;
		h = (h ^ (h >>> 15)) >>> 0;
		return h % 8;
	}
	const variantFrame = (time, t, n, v) => framePick(time, t.fps, n, t.random_frames, (t.ch.charCodeAt(0) & 255) + (v >= 0 ? 256 * (v + 1) : 0));
	const thingSalt = k => 1000 + (k.name.charCodeAt(0) & 255) * 31 + ((k.name.charCodeAt(1) || 0) & 255);
	const isLamp = name => !!name && V.look.lamps.includes(baseOf(name));   // every frame of a lamp sheet is a lamp
	function glowOn(t, time) {
		if (t.glow <= 0) return false;
		const of = objFramesOf(t), tf = framesOf(t);
		const switches = isLamp(t.object) || isLamp(t.top) || of.some(isLamp) || tf.some(isLamp);
		if (!switches) return true;
		let f = tileFrame(time, t, of.length);
		if (t.object && isLamp(f ? of[f - 1] : t.object)) return true;
		f = tileFrame(time, t, tf.length);
		return isLamp(f ? tf[f - 1] : t.top);
	}
	const glowMask = (W, time) => W.tiles.map(t => glowOn(t, time) ? 1 : 0).join('');
	function lightUpdate(W, mask) {
		const lit = W.cells.map(r => r.map(() => 0)), spread = W.cells.map(r => r.map(() => 0));
		for (let z = 0; z < W.h; z++)
			for (let x = 0; x < W.w; x++) { const k = W.kind(x, z); if (k >= 0 && mask[k] === '1') lit[z][x] = spread[z][x] = W.tiles[k].glow; }
		for (let L = 15; L > 1; L--)
			for (let z = 0; z < W.h; z++)
				for (let x = 0; x < W.w; x++) {
					if (spread[z][x] !== L) continue;
					const a = W.tile(x, z);
					for (const [dx, dz] of [[0, -1], [0, 1], [-1, 0], [1, 0]]) {
						const nx = x + dx, nz = z + dz, b = W.tile(nx, nz);
						if (!b) continue;
						if (lit[nz][nx] < L - 1) lit[nz][nx] = L - 1;
						if (b.height <= a.height + 1 && spread[nz][nx] < L - 1) spread[nz][nx] = L - 1;
					}
				}
		W.lit = lit;
		W.levels = [];
		for (let L = 0; L <= 15; L++) {
			const f = 1 - L / 15, b = (1 - f) / (f * 3 + 1);
			W.levels.push([0, 1, 2].map(i => W.light[i] * ((1 - W.dark) + W.dark * b * W.lamp[i])));
		}
	}

	// ---- the mesh (render.c build, with its groups) ------------------------------------------------------------
	// An emitter collects faces per picture: { name -> numbers (x y z u v r g b per vertex) }.
	function emitter(W) { return { W, batches: new Map(), rgb: W.levels[0], tex: null }; }
	function put(e, x, y, z, u, v, shade) {
		let b = e.batches.get(e.tex);
		if (!b) e.batches.set(e.tex, b = []);
		b.push(x, y, z, u, v, e.rgb[0] * shade, e.rgb[1] * shade, e.rgb[2] * shade);
	}
	const ORDER = [0, 2, 3, 0, 3, 1];
	function quad(e, p, uv, shade) { for (const k of ORDER) put(e, p[k][0], p[k][1], p[k][2], uv[k][0], uv[k][1], shade); }
	function flat(e, x, z, y, c, shade) {
		quad(e, [[x, y, z], [x + 1, y, z], [x, y, z + 1], [x + 1, y, z + 1]], [0, 1, 2, 3].map(i => [c.u[i], c.v[i]]), shade);
	}
	function wall(e, ax, az, bx, bz, lo, hi, pic, c, shade) {
		const [pw, ph] = picSize(pic);
		const seg = Math.max(ph / (pw || 1), 0.25);
		let bot = lo;
		while (bot < hi - 0.001) {
			const top = Math.min(bot + seg, hi), f = (top - bot) / seg;
			if (e.pick && pieceVariant(ax, az, bx, bz, bot) !== e.pick - 1) { bot = top; continue; }
			quad(e, [[ax, top, az], [bx, top, bz], [ax, bot, az], [bx, bot, bz]], [
				[c.u[2] + (c.u[0] - c.u[2]) * f, c.v[2] + (c.v[0] - c.v[2]) * f],
				[c.u[3] + (c.u[1] - c.u[3]) * f, c.v[3] + (c.v[1] - c.v[3]) * f],
				[c.u[2], c.v[2]], [c.u[3], c.v[3]]], shade);
			bot = top;
		}
	}
	const moving = t => framesOf(t).length > 0 || scrolls(t);
	// Which group a kind's sides go in (render.c side_anim): 1 with the top's frames, 2 their own (a sheet side), 0 still.
	const sideAnim = t => moving(t) && !t.side ? 1 : sideFramesOf(t).length ? 2 : 0;
	const sideOf = t => t.side || t.top;

	function lightCell(e, x, z, ox, oz) {
		const W = e.W;
		if (!W.tile(x, z)) { x = ox; z = oz; }
		e.rgb = W.levels[W.lit[z][x]];
	}
	const cornersFor = (t, pic) => (scrolls(t) && pic === t.top) ? SCROLL_CORNERS : corners(pic);
	const neighbourTop = (W, x, z) => { const t = W.tile(x, z); return t ? t.height : W.bottom; };

	function cellBase(e, x, z, t) {
		const W = e.W, D = [[0, -1], [0, 1], [-1, 0], [1, 0]];
		let low = null;
		for (const [dx, dz] of D) { const n = W.tile(x + dx, z + dz); if (n && (!low || n.height < low.height)) low = n; }
		if (!low || low.height >= t.height - 0.01) return;
		const base = low.height;
		lightCell(e, x, z, x, z);
		e.tex = low.top;
		flat(e, x, z, base, corners(low.top), SHADE_TOP);
		D.forEach(([dx, dz], i) => {
			const nx = x + dx, nz = z + dz, n = W.tile(nx, nz);
			if (!n || W.fx[nz][nx] || n.height <= base + 0.01) return;
			const top = Math.min(n.height, t.height), s = sideOf(n), c = corners(s);
			e.tex = s;
			if (i === 0) wall(e, x, z, x + 1, z, base, top, s, c, SHADE_NS);
			else if (i === 1) wall(e, x + 1, z + 1, x, z + 1, base, top, s, c, SHADE_NS);
			else if (i === 2) wall(e, x, z + 1, x, z, base, top, s, c, SHADE_EW);
			else wall(e, x + 1, z, x + 1, z + 1, base, top, s, c, SHADE_EW);
		});
	}

	// render.c walk_inside (keep in step): a walk_through cell's floor and its solid neighbours' sides inside it.
	function walkInside(e, x, z, t) {
		const W = e.W, base = floorOf(W, x, z);
		if (base >= t.height - 0.01) return;
		lightCell(e, x, z, x, z);
		const ft = W.floorTile[z][x];
		e.tex = ft.top;
		flat(e, x, z, base, corners(ft.top), SHADE_TOP);
		[[0, -1], [0, 1], [-1, 0], [1, 0]].forEach(([dx, dz], i) => {
			const nx = x + dx, nz = z + dz, n = W.tile(nx, nz);
			if (!n || n.walk_through || W.fx[nz][nx] || n.height <= base + 0.01) return;
			const top = Math.min(n.height, t.height), s = sideOf(n), c = corners(s);
			e.tex = s;
			if (i === 0) wall(e, x, z, x + 1, z, base, top, s, c, SHADE_NS);
			else if (i === 1) wall(e, x + 1, z + 1, x, z + 1, base, top, s, c, SHADE_NS);
			else if (i === 2) wall(e, x, z + 1, x, z, base, top, s, c, SHADE_EW);
			else wall(e, x + 1, z, x + 1, z + 1, base, top, s, c, SHADE_EW);
		});
	}

	function buildGroup(W, g) {
		const e = emitter(W);
		e.pick = g.variant >= 0 && g.x < 0 ? g.variant + 1 : 0;
		for (let z = 0; z < W.h; z++)
			for (let x = 0; x < W.w; x++) {
				const t = W.tile(x, z);
				if (!t) continue;
				if (W.fx[z][x] && g.kind === -1 && g.x < 0) cellBase(e, x, z, t);
				else if (t.walk_through && g.kind === -1 && g.x < 0) walkInside(e, x, z, t);
				if (W.fx[z][x] ? (g.x !== x || g.z !== z) : g.x >= 0) continue;
				const topHere = !e.pick || cellVariant(x, z) === g.variant;
				const ti = W.cells[z][x], kind = W.fx[z][x] ? ti : -1;
				const topAnim = moving(t) ? 1 : 0, sides = sideAnim(t), h = t.height;
				lightCell(e, x, z, x, z);
				if (topHere && g.anim === topAnim && g.kind === (topAnim ? ti : kind)) { e.tex = t.top; flat(e, x, z, h, cornersFor(t, t.top), SHADE_TOP); }
				// render.c: a roof with the top's picture moves with it, and picks on its own.
				const ceilAnim = topAnim && t.ceiling && t.ceiling.tex === t.top ? 1 : 0;
				const roofHere = t.ceiling && (!e.pick || pieceVariant(x, z, x + 1, z + 1, t.ceiling.h) === e.pick - 1);
				if (roofHere && g.anim === ceilAnim && g.kind === (ceilAnim ? ti : kind)) {
					e.tex = t.ceiling.tex;
					flat(e, x, z, t.ceiling.h, ceilAnim ? cornersFor(t, t.ceiling.tex) : corners(t.ceiling.tex), SHADE_CEIL);
				}
				if (g.anim !== sides || g.kind !== (sides ? ti : kind)) continue;
				const s = sideOf(t), c = cornersFor(t, s), drop = W.fx[z][x] ? Math.abs(t.wall_bob) : 0;
				e.tex = s;
				let n;
				if ((n = neighbourTop(W, x, z - 1)) < h) {
					lightCell(e, x, z - 1, x, z);
					wall(e, x + 1, z, x, z, n, h, s, c, SHADE_NS);
					if (drop > 0) wall(e, x + 1, z, x, z, n - drop, n, s, c, SHADE_NS);
				}
				if ((n = neighbourTop(W, x, z + 1)) < h) {
					lightCell(e, x, z + 1, x, z);
					wall(e, x, z + 1, x + 1, z + 1, n, h, s, c, SHADE_NS);
					if (drop > 0) wall(e, x, z + 1, x + 1, z + 1, n - drop, n, s, c, SHADE_NS);
				}
				if ((n = neighbourTop(W, x - 1, z)) < h) {
					lightCell(e, x - 1, z, x, z);
					wall(e, x, z, x, z + 1, n, h, s, c, SHADE_EW);
					if (drop > 0) wall(e, x, z, x, z + 1, n - drop, n, s, c, SHADE_EW);
				}
				if ((n = neighbourTop(W, x + 1, z)) < h) {
					lightCell(e, x + 1, z, x, z);
					wall(e, x + 1, z + 1, x + 1, z, n, h, s, c, SHADE_EW);
					if (drop > 0) wall(e, x + 1, z + 1, x + 1, z, n - drop, n, s, c, SHADE_EW);
				}
			}
		return [...e.batches].map(([pic, a]) => ({ pic, data: new Float32Array(a), count: a.length / 8 }));
	}

	function buildMesh(W, time) {
		W.mask = glowMask(W, time);
		lightUpdate(W, W.mask);
		freeBuffers(W);
		W.groups = [];
		const add = g => { g.batches = buildGroup(W, g); if (g.batches.length) W.groups.push(g); };
		add({ kind: -1, x: -1, z: -1, anim: 0, variant: -1 });
		W.tiles.forEach((t, k) => {
			for (let v = t.random_frames ? 0 : -1; v < (t.random_frames ? VARIANTS : 0); v++) {
				if (moving(t)) add({ kind: k, x: -1, z: -1, anim: 1, variant: v });
				if (sideAnim(t) === 2) add({ kind: k, x: -1, z: -1, anim: 2, variant: v });
			}
		});
		for (let z = 0; z < W.h; z++)
			for (let x = 0; x < W.w; x++)
				if (W.fx[z][x]) for (const anim of [0, 1, 2]) add({ kind: W.cells[z][x], x, z, anim, variant: cellVariant(x, z) });
		// Sent to the graphics card once, not every frame.
		if (V.gl) for (const g of W.groups) for (const b of g.batches) {
			b.buf = V.gl.createBuffer();
			V.gl.bindBuffer(V.gl.ARRAY_BUFFER, b.buf);
			V.gl.bufferData(V.gl.ARRAY_BUFFER, b.data, V.gl.STATIC_DRAW);
		}
	}
	function freeBuffers(W) {
		if (V.gl && W && W.groups) for (const g of W.groups) for (const b of g.batches) if (b.buf) V.gl.deleteBuffer(b.buf);
	}
	function freeModels(W) {
		if (V.gl && W && W.models) for (const [, mm] of W.models) for (const b of mm.batches || []) if (b.buf) { V.gl.deleteBuffer(b.buf); b.buf = null; }
	}

	// ---- the player (player.c) -----------------------------------------------------------------------------------
	function cellOk(W, cx, cz, y) {
		const t = W.tile(cx, cz);
		if (!t) return W.fall;
		const h = floorOf(W, cx, cz);   // a walk_through cell's floor is its neighbours'
		let ok = h <= y + STEP_UP + 0.001;
		if (t.ceiling && t.ceiling.h - Math.max(h, y) < HEADROOM) ok = false;
		if (!ok) touch(t);
		return ok;
	}
	function canStand(W, x, z, y) {
		const x0 = Math.floor(x - RADIUS), x1 = Math.floor(x + RADIUS), z0 = Math.floor(z - RADIUS), z1 = Math.floor(z + RADIUS);
		let ok = true;
		for (let cz = z0; cz <= z1; cz++) for (let cx = x0; cx <= x1; cx++) if (!cellOk(W, cx, cz, y)) ok = false;
		return ok;
	}
	// Solid objects and things push you out sideways, so you slide around them (player.c push_out): pictures are
	// circles, a model its outline from above turned with it.
	function circleOut(q, cx, cz, r) {
		let dx = q.x - cx, dz = q.z - cz;
		const d2 = dx * dx + dz * dz;
		if (d2 >= r * r) return false;
		let dist = Math.sqrt(d2);
		if (dist < 1e-4) { dx = 0; dz = 1; dist = 1; }
		q.x = cx + dx / dist * (r + 1e-3); q.z = cz + dz / dist * (r + 1e-3);
		return true;
	}
	function boxLocal(t, x, z) {
		const s = Math.sin(t.yaw), c = Math.cos(t.yaw), dx = x - t.x, dz = z - t.z, f = t.foot.map(v => v * t.scale);
		const lx = dx * c + dz * s, lz = -dx * s + dz * c;
		return { lx, lz, f, qx: Math.min(Math.max(lx, f[0]), f[1]), qz: Math.min(Math.max(lz, f[2]), f[3]) };
	}
	const boxGap = (t, x, z) => { const b = boxLocal(t, x, z); return Math.hypot(b.lx - b.qx, b.lz - b.qz); };
	function boxOut(t, q) {
		let { lx, lz, f, qx, qz } = boxLocal(t, q.x, q.z);
		const ex = lx - qx, ez = lz - qz, d2 = ex * ex + ez * ez;
		if (d2 >= RADIUS * RADIUS) return false;
		if (d2 > 1e-8) { const dist = Math.sqrt(d2); lx = qx + ex / dist * (RADIUS + 1e-3); lz = qz + ez / dist * (RADIUS + 1e-3); }
		else {
			const out = [lx - f[0], f[1] - lx, lz - f[2], f[3] - lz];
			const m = out.indexOf(Math.min(...out));
			if (m === 0) lx = f[0] - RADIUS - 1e-3; else if (m === 1) lx = f[1] + RADIUS + 1e-3;
			else if (m === 2) lz = f[2] - RADIUS - 1e-3; else lz = f[3] + RADIUS + 1e-3;
		}
		const s = Math.sin(t.yaw), c = Math.cos(t.yaw);
		q.x = t.x + lx * c - lz * s; q.z = t.z + lx * s + lz * c;
		return true;
	}
	function pushOut(W, q, y) {
		for (let pass = 0; pass < 3; pass++) {
			let moved = false;
			for (const o of W.objects) {
				if (o.t.ghost || o.t.shy > 0) continue;
				if (circleOut(q, o.x, o.z, o.r + RADIUS)) { touch(o.t); moved = true; }
			}
			for (const t of W.things) {
				if (t.k.ghost || t.k.shy > 0 || t.scale < 0.02 || !thingLevel(t, y)) continue;
				if (t.boxed ? boxOut(t, q) : circleOut(q, t.x, t.z, t.r + RADIUS)) { touch(t.k); moved = true; }
			}
			if (!moved) break;
		}
	}
	function tryMove(W, p, x, z) {
		const q = { x, z };
		pushOut(W, q, p.y);
		if (canStand(W, q.x, q.z, p.y)) { p.x = q.x; p.z = q.z; }
	}
	function ground(W, x, z) {
		const x0 = Math.floor(x - RADIUS), x1 = Math.floor(x + RADIUS), z0 = Math.floor(z - RADIUS), z1 = Math.floor(z + RADIUS);
		let g = -1e9;
		for (let cz = z0; cz <= z1; cz++) for (let cx = x0; cx <= x1; cx++) if (W.tile(cx, cz) && floorOf(W, cx, cz) > g) g = floorOf(W, cx, cz);
		return g > -1e8 ? g : W.fall ? -1e9 : W.bottom;
	}
	let touchedNow = null;
	function touch(t) { if (!touchedNow && t && t.links.length) touchedNow = t; }

	function spawn(W, x, z) {
		const cells = W.starts.length ? W.starts : W.spawns;
		let yaw = W.yaw;
		if (x === undefined) {
			const c = cells[0];
			if (c) { x = c[0]; z = c[1]; }
			else {   // dream.c: no spawn = the first cell with a tile
				x = z = 0;
				outer: for (let zz = 0; zz < W.h; zz++) for (let xx = 0; xx < W.w; xx++) if (W.tile(xx, zz)) { x = xx; z = zz; break outer; }
			}
		} else if (V.player) yaw = V.player.yaw;
		const t = W.tile(x, z), y = t ? floorOf(W, x, z) : 0;
		V.player = { x: x + 0.5, z: z + 0.5, y, cam_y: y, vy: 0, yaw, pitch: 0, bob: 0, bob_amt: 0 };
		V.touched = '';
	}

	function updatePlayer(W, dt) {
		const p = V.player, k = V.keys;
		touchedNow = null;
		let fwd = 0, turn = 0, side = 0;
		if (k.has('ArrowUp') || k.has('KeyW')) fwd = 1;
		if (k.has('ArrowDown') || k.has('KeyS')) fwd = -1;
		if (k.has('ArrowLeft') || k.has('KeyA')) turn = -1;
		if (k.has('ArrowRight') || k.has('KeyD')) turn = 1;
		if (k.has('KeyQ')) side -= 1;
		if (k.has('KeyE')) side += 1;
		const run = k.has('ShiftLeft') || k.has('ShiftRight');
		if (k.has('KeyR')) p.pitch = (p.pitch || 0) + PITCH_SPEED * dt;
		if (k.has('KeyF')) p.pitch = (p.pitch || 0) - PITCH_SPEED * dt;
		p.pitch = Math.min(Math.max(p.pitch || 0, -PITCH_MAX), PITCH_MAX);
		p.yaw += turn * TURN * dt;
		if (p.yaw > Math.PI) p.yaw -= 2 * Math.PI;
		if (p.yaw < -Math.PI) p.yaw += 2 * Math.PI;
		let len = Math.hypot(fwd, side);
		if (len > 1) { fwd /= len; side /= len; len = 1; }
		const speed = run ? RUN : WALK, s = Math.sin(p.yaw), c = Math.cos(p.yaw);
		const dx = (s * fwd + c * side) * speed * dt, dz = (-c * fwd + s * side) * speed * dt;
		tryMove(W, p, p.x, p.z);
		if (dx) tryMove(W, p, p.x + dx, p.z);
		if (dz) tryMove(W, p, p.x, p.z + dz);
		for (const o of W.objects) {
			const ox = p.x - o.x, oz = p.z - o.z, r = o.r + RADIUS + TOUCH_REACH;
			if (ox * ox + oz * oz < r * r) touch(o.t);
		}
		for (const t of W.things) {
			if (t.scale < 0.02 || !thingLevel(t, p.y)) continue;
			const ox = p.x - t.x, oz = p.z - t.z, r = t.r + RADIUS + TOUCH_REACH;
			if (t.boxed ? boxGap(t, p.x, p.z) < RADIUS + TOUCH_REACH : ox * ox + oz * oz < r * r) touch(t.k);
		}
		const under = W.tile(Math.floor(p.x), Math.floor(p.z));
		if (under && !under.object && p.y <= floorOf(W, Math.floor(p.x), Math.floor(p.z)) + 0.05) touch(under);
		const g = ground(W, p.x, p.z);
		if (p.y > g + 0.001) {
			p.vy -= GRAVITY * dt;
			p.y += p.vy * dt;
			if (p.y < g) { p.y = g; p.vy = 0; }
			p.cam_y = p.y;
		} else { p.y = g; p.vy = 0; }
		if (p.cam_y < p.y) {
			p.cam_y += (p.y - p.cam_y) * Math.min(1, STEP_EASE * dt);
			if (p.y - p.cam_y < 0.002) p.cam_y = p.y;
		} else p.cam_y = p.y;
		const target = len > 0.05 ? 1 : 0;
		p.bob_amt += (target - p.bob_amt) * Math.min(1, 6 * dt);
		p.bob += dt * speed * 4 * (len > 0.05 ? 1 : 0);
		if (p.y < W.bottom - 30) spawn(W);   // fell off the world: the game would wake you up
		// What touching would do in the game (the preview stays in this dream).
		if (touchedNow) {
			const names = touchedNow.links.map(l => l === 'wake' ? 'waking up' : l === 'any' ? 'any other dream' : l);
			V.touched = `${touchedNow.ch !== undefined ? `'${touchedNow.ch}'` : `"${touchedNow.name}"`} would take you to ${names.join(' or ')}`;
			V.touchedUntil = performance.now() + 1500;
		} else if (V.touchedUntil && performance.now() > V.touchedUntil) V.touched = '';
	}

	// ---- drawing (render.c draw_view) ----------------------------------------------------------------------------
	function pointAt(buf) {
		const gl = V.gl;
		gl.bindBuffer(gl.ARRAY_BUFFER, buf);
		gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 32, 0);
		gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 32, 12);
		gl.vertexAttribPointer(2, 3, gl.FLOAT, false, 32, 20);
	}
	function drawArrays(data, count) {   // things that change every frame (objects, the sky)
		if (!count) return;
		const gl = V.gl;
		pointAt(V.buf);
		gl.bufferData(gl.ARRAY_BUFFER, data, gl.STREAM_DRAW);
		gl.drawArrays(gl.TRIANGLES, 0, count);
	}
	function drawBatch(b) {
		if (!b.buf) { drawArrays(b.data, b.count); return; }
		pointAt(b.buf);
		V.gl.drawArrays(V.gl.TRIANGLES, 0, b.count);
	}
	function bindTex(e) { const gl = V.gl; gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, e.t); }

	function drawGroup(W, g, time) {
		const gl = V.gl;
		let xf = [1, 1, 0, 0], scrollTex = null, framePic = null;
		if (g.anim) {
			const t = W.tiles[g.kind], list = g.anim === 2 ? sideFramesOf(t) : framesOf(t);
			if (g.anim === 1 && scrolls(t)) {
				const f = list.length ? variantFrame(time, t, list.length, g.variant) : 0;   // a sheet's frames (frames lists are left out)
				scrollTex = texOf(f ? list[f - 1] : t.top, true);
				xf = [1, 1, -((t.scroll[0] * time) % 1), -((t.scroll[1] * time) % 1)];
			} else if (list.length) {
				const f = variantFrame(time, t, list.length, g.variant);
				if (f) framePic = list[f - 1];
			}
		}
		for (const b of g.batches) {
			gl.uniform4fv(V.loc.uUvXf, framePic ? uvTo(b.pic, framePic) : xf);
			bindTex(scrollTex || texOf(framePic || b.pic, false));
			drawBatch(b);
		}
		gl.uniform4f(V.loc.uUvXf, 1, 1, 0, 0);
	}

	const cellPhase = (x, z) => (x + 0.5) * 1.7 + (z + 0.5) * 2.3;
	const cellLift = (t, x, z, time) => t.wall_hover + t.wall_bob * Math.sin(2 * Math.PI * time / 3 + cellPhase(x, z));
	function cellFx(W, g, view, time) {
		const t = W.tiles[g.kind], p = V.player;
		const cx = g.x + 0.5, cz = g.z + 0.5, phase = cellPhase(g.x, g.z);
		const s = 1 + t.wall_pulse * Math.sin(2 * Math.PI * time / 2.2 + phase);
		const mv = mul(mul(mul(view, translate(cx, t.height + cellLift(t, g.x, g.z, time), cz)), scaleM(s)), translate(-cx, -t.height, -cz));
		let a = 1;
		if (t.wall_shy > 0) { const k = (Math.hypot(p.x - cx, p.z - cz) - t.wall_shy) / 0.75; a *= Math.min(Math.max(k, 0), 1); }
		if (t.wall_fade) a *= 1 - t.wall_fade[0] * 0.5 * (1 - Math.cos(2 * Math.PI * time / t.wall_fade[1] + phase));
		return { mv, a };
	}

	function billboards(W, time) {
		const p = V.player, rx = Math.cos(p.yaw), rz = Math.sin(p.yaw), out = new Map();
		for (const o of W.objects) {
			const t = o.t, phase = o.x * 1.7 + o.z * 2.3;
			let scale = 1 + t.pulse * Math.sin(2 * Math.PI * time / 2.2 + phase);
			if (t.shy > 0) scale *= Math.min(Math.max((Math.hypot(p.x - o.x, p.z - o.z) - t.shy) / 0.75, 0), 1);
			if (scale < 0.02) continue;
			let y = o.y + t.hover + t.bob * Math.sin(2 * Math.PI * time / 3 + phase);
			const cx = Math.floor(o.x), cz = Math.floor(o.z);
			if (W.fx[cz][cx]) y += cellLift(t, cx, cz, time);
			const clip = t.video && S.videos && S.videos.has(t.video);   // a clip: at full light, like a screen
			const level = clip || glowOn(t, time) ? 15 : W.lit[cz][cx], rgb = W.levels[level];
			const of = objFramesOf(t), w = o.w * scale, h = o.h * scale;
			const f = framePick(time, t.fps, of.length, t.random_frames, (t.ch.charCodeAt(0) & 255) + 256 * (VARIANTS + 1 + Math.floor(o.z) * MAP_MAX_W + Math.floor(o.x)));
			const pic = clip ? '@' + t.video : f ? of[f - 1] : t.object, c = corners(pic);
			const hx = rx * w / 2, hz = rz * w / 2;
			const e = { batches: out, rgb, tex: pic };
			quad(e, [[o.x - hx, y + h, o.z - hz], [o.x + hx, y + h, o.z + hz], [o.x - hx, y, o.z - hz], [o.x + hx, y, o.z + hz]],
				[0, 1, 2, 3].map(i => [c.u[i], c.v[i]]), SHADE_TOP);
		}
		// Things with a picture; one that faces where it goes is mirrored while heading left across the view.
		for (const [ti, t] of W.things.entries()) {
			const k = t.k;
			const clip = k.video && S.videos && S.videos.has(k.video);
			if ((!k.pic && !clip) || k.model || t.scale < 0.02) continue;
			const cx = Math.floor(t.x), cz = Math.floor(t.z), rgb = W.levels[clip ? 15 : W.tile(cx, cz) ? W.lit[cz][cx] : 0];
			const fr = clip ? [] : extra(k.pic), f = framePick(time, k.fps, fr.length, k.random_frames, thingSalt(k) + 7919 * ti), pic = clip ? '@' + k.video : f ? fr[f - 1] : k.pic, c = corners(pic);
			const w = t.w * t.scale, h = t.h * t.scale, y = t.y + t.lift, hx = rx * w / 2, hz = rz * w / 2;
			const flip = k.face && Math.sin(t.yaw) * rx - Math.cos(t.yaw) * rz < 0, o = flip ? [1, 0, 3, 2] : [0, 1, 2, 3];
			quad({ batches: out, rgb, tex: pic }, [[t.x - hx, y + h, t.z - hz], [t.x + hx, y + h, t.z + hz], [t.x - hx, y, t.z - hz], [t.x + hx, y, t.z + hz]],
				o.map(i => [c.u[i], c.v[i]]), SHADE_TOP);
		}
		return out;
	}
	// Things with a model (render.c draw_models): each with its own model-view and its cell's light.
	function drawModels(W, view) {
		const gl = V.gl;
		let drew = false;
		for (const t of W.things) {
			const mm = t.k.model && W.models.get(t.k.model);
			if (!mm || !mm.batches || t.scale < 0.02) continue;
			const s = t.k.size * t.scale;
			gl.uniformMatrix4fv(V.loc.uView, false, mul(mul(mul(view, translate(t.x, t.y + t.lift, t.z)), rotY(-t.yaw)), scaleM(s)));
			const cx = Math.floor(t.x), cz = Math.floor(t.z), rgb = W.levels[W.tile(cx, cz) ? W.lit[cz][cx] : 0];
			gl.uniform3f(V.loc.uTint, rgb[0], rgb[1], rgb[2]);
			for (const b of mm.batches) { bindTex(texOf(b.pic, false)); drawBatch(b); }
			drew = true;
		}
		if (drew) { gl.uniformMatrix4fv(V.loc.uView, false, view); gl.uniform3f(V.loc.uTint, 1, 1, 1); }
	}

	function skyData(W) {
		const out = { grad: null, band: null };
		if (W.skyPic) {
			const c = corners(W.skyPic.pic), segs = W.skyPic.n * 4, r = SKY_R * 0.98;
			const e = { batches: new Map(), rgb: [1, 1, 1], tex: W.skyPic.pic };
			for (let i = 0; i < segs; i++) {
				const a0 = 2 * Math.PI * i / segs, a1 = 2 * Math.PI * (i + 1) / segs, f0 = (i % 4) / 4, f1 = (i % 4 + 1) / 4;
				quad(e, [[r * Math.cos(a0), SKY_TOP_Y, r * Math.sin(a0)], [r * Math.cos(a1), SKY_TOP_Y, r * Math.sin(a1)],
				         [r * Math.cos(a0), 0, r * Math.sin(a0)], [r * Math.cos(a1), 0, r * Math.sin(a1)]],
					[[c.u[0] + (c.u[1] - c.u[0]) * f0, c.v[0]], [c.u[0] + (c.u[1] - c.u[0]) * f1, c.v[0]],
					 [c.u[2] + (c.u[3] - c.u[2]) * f0, c.v[2]], [c.u[2] + (c.u[3] - c.u[2]) * f1, c.v[2]]], 1);
			}
			const b = e.batches.get(W.skyPic.pic);
			out.band = { pic: W.skyPic.pic, data: new Float32Array(b), count: b.length / 8 };
		}
		if (W.skyTop && W.skyTopHex !== W.skyHex) {
			const v = [], H = W.sky, T = W.skyTop;
			const vx = (x, y, z, c) => v.push(x, y, z, 0, 0, c[0], c[1], c[2]);
			for (let i = 0; i < SKY_SIDES; i++) {
				const a0 = 2 * Math.PI * i / SKY_SIDES, a1 = 2 * Math.PI * (i + 1) / SKY_SIDES;
				const h0 = [SKY_R * Math.cos(a0), 0, SKY_R * Math.sin(a0)], h1 = [SKY_R * Math.cos(a1), 0, SKY_R * Math.sin(a1)];
				const u0 = [h0[0], SKY_TOP_Y, h0[2]], u1 = [h1[0], SKY_TOP_Y, h1[2]];
				vx(...h0, H); vx(...h1, H); vx(...u1, T);
				vx(...h0, H); vx(...u1, T); vx(...u0, T);
				vx(...u0, T); vx(...u1, T); vx(0, SKY_R, 0, T);
				vx(...h0, H); vx(0, -SKY_R, 0, H); vx(...h1, H);
			}
			out.grad = { data: new Float32Array(v), count: v.length / 8 };
		}
		return out;
	}

	function render(time) {
		const W = V.world, gl = V.gl, p = V.player, L = V.look, cv = $('view3d');
		const rw = Math.ceil(TOP_W / L.pixel), rh = Math.ceil(TOP_H / L.pixel);
		if (cv.width !== rw || cv.height !== rh) { cv.width = rw; cv.height = rh; }
		if (glowMask(W, time) !== W.mask) buildMesh(W, time);   // a lamp switched (light_refresh)
		gl.viewport(0, 0, rw, rh);
		gl.clearColor(W.sky[0], W.sky[1], W.sky[2], 1);
		gl.clearDepth(1);
		gl.depthMask(true);
		gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
		gl.useProgram(V.prog);
		gl.bindVertexArray(V.vao);
		gl.bindBuffer(gl.ARRAY_BUFFER, V.buf);
		gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 32, 0);
		gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 32, 12);
		gl.enableVertexAttribArray(2); gl.vertexAttribPointer(2, 3, gl.FLOAT, false, 32, 20);
		gl.uniform1i(V.loc.uTex, 0);
		gl.disable(gl.CULL_FACE);
		gl.disable(gl.BLEND);
		gl.enable(gl.DEPTH_TEST);
		gl.depthFunc(gl.LESS);

		// bind_state: breathing, fog, wobble, warp.
		const swell = W.breathe > 0 ? Math.sin(2 * Math.PI * time / W.breathePeriod) : 0;
		const bright = 1 - W.breathe * 0.5 * (1 - swell), breath = 1 + W.breathe * swell;
		const range = W.fog[1] - W.fog[0];
		const fogStart = W.fog[0] * breath, fogScale = 1 / (Math.max(range, 0.01) * breath);
		const gx = L.wobble > 0 ? rw / (2 * L.wobble) : 65536, gy = L.wobble > 0 ? rh / (2 * L.wobble) : 65536;
		gl.uniform4f(V.loc.uSnap, gx, gy, 1 / gx, 1 / gy);
		gl.uniform3f(V.loc.uSky, W.sky[0], W.sky[1], W.sky[2]);
		gl.uniform4fv(V.loc.uGrade, W.grade.m.flat());
		gl.uniform1f(V.loc.uAlphaMul, 1);
		gl.uniform1f(V.loc.uAlphaRef, 127 / 255);
		gl.uniform4f(V.loc.uUvXf, 1, 1, 0, 0);
		gl.uniform3f(V.loc.uTint, 1, 1, 1);

		const proj = persp(FOV, TOP_W / TOP_H, NEAR, FAR);
		gl.uniformMatrix4fv(V.loc.uProj, false, proj);
		const eye = p.cam_y + EYE_HEIGHT + 0.03 * p.bob_amt * Math.sin(p.bob);
		const turn = lookOf(p), view = mul(turn, translate(-p.x, -eye, -p.z));
		gl.uniform3f(V.loc.uFogDir, 0, Math.sin(-(p.pitch || 0)), -Math.cos(-(p.pitch || 0)));

		// The sky: turns only, no fog, no breathing, no warp, no depth.
		const sky = W.skyMesh || (W.skyMesh = skyData(W));
		if (sky.grad || sky.band) {
			gl.uniformMatrix4fv(V.loc.uView, false, turn);
			gl.uniform2f(V.loc.uFog, 1000, 1);
			gl.uniform4f(V.loc.uWarp, 0, WARP_MIN_W, WOBBLE_NEAR, 1 / WOBBLE_RAMP);
			gl.uniform1f(V.loc.uBright, 1);
			gl.disable(gl.DEPTH_TEST);
			if (sky.grad) { gl.uniform1i(V.loc.uTextured, 0); drawArrays(sky.grad.data, sky.grad.count); }
			gl.uniform1i(V.loc.uTextured, 1);
			if (sky.band) {   // a sheet plays its frames, 4 a second
				const fr = extra(sky.band.pic), f = frameNow(time, 4, fr.length);
				if (f) gl.uniform4fv(V.loc.uUvXf, uvTo(sky.band.pic, fr[f - 1]));
				bindTex(texOf(sky.band.pic, false));
				drawArrays(sky.band.data, sky.band.count);
				gl.uniform4f(V.loc.uUvXf, 1, 1, 0, 0);
			}
			gl.enable(gl.DEPTH_TEST);
		}
		gl.uniform1i(V.loc.uTextured, 1);
		gl.uniform1f(V.loc.uBright, bright);
		gl.uniform4f(V.loc.uWarp, L.warp, WARP_MIN_W, WOBBLE_NEAR, 1 / WOBBLE_RAMP);
		gl.uniform2f(V.loc.uFog, fogStart, fogScale);

		// The mesh; cells with wall effects that look solid; the see-through ones afterwards.
		const faded = [];
		for (const g of W.groups) {
			if (g.x < 0) { gl.uniformMatrix4fv(V.loc.uView, false, view); drawGroup(W, g, time); continue; }
			const fx = cellFx(W, g, view, time);
			if (fx.a < 0.02) continue;
			if (fx.a < 0.99) { faded.push({ g, a: fx.a, mv: fx.mv, d2: (p.x - g.x - 0.5) ** 2 + (p.z - g.z - 0.5) ** 2 }); continue; }
			gl.uniformMatrix4fv(V.loc.uView, false, fx.mv);
			drawGroup(W, g, time);
		}
		gl.uniformMatrix4fv(V.loc.uView, false, view);
		gl.uniform4f(V.loc.uUvXf, 1, 1, 0, 0);
		drawModels(W, view);
		V.clipTime = time;
		for (const [pic, a] of billboards(W, time)) { bindTex(texOf(pic, false)); drawArrays(new Float32Array(a), a.length / 8); }
		if (faded.length) {
			faded.sort((a, b) => b.d2 - a.d2);
			gl.depthMask(false);
			gl.enable(gl.BLEND);
			gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE);
			gl.uniform1f(V.loc.uAlphaRef, 0);
			for (const f of faded) {
				gl.uniformMatrix4fv(V.loc.uView, false, f.mv);
				gl.uniform1f(V.loc.uAlphaMul, f.a);
				drawGroup(W, f.g, time);
			}
			gl.depthMask(true);
			gl.disable(gl.BLEND);
		}
		drawCaptions(W, mul(proj, mul(lookOf(p), translate(-p.x, -(p.cam_y + EYE_HEIGHT), -p.z))));
	}

	// Floating captions (render.c draw_captions): sharp text over the stretched picture.
	function inSight(W, ex, ey, ez, x, y, z) {
		const dx = x - ex, dz = z - ez, steps = Math.floor(Math.hypot(dx, dz) / 0.2), lo = Math.min(ey, y);
		for (let i = 1; i < steps; i++) {
			const f = i / steps, t = W.tile(Math.floor(ex + dx * f), Math.floor(ez + dz * f));
			if (t && t.height > lo + (y > ey ? (y - ey) * f : (ey - y) * (1 - f))) return false;
		}
		return true;
	}
	function drawCaptions(W, pv) {
		const cv = $('view3dText'), k = V.scale, p = V.player;
		if (cv.width !== TOP_W * k || cv.height !== TOP_H * k) { cv.width = TOP_W * k; cv.height = TOP_H * k; }
		if (!W.spots.length && !V.capInk) return;   // nothing to clear or draw
		V.capInk = W.spots.length > 0;
		const g = cv.getContext('2d');
		g.clearRect(0, 0, cv.width, cv.height);
		const eyeY = p.cam_y + EYE_HEIGHT;
		for (const sp of W.spots) {
			const c = apply(pv, sp.x, sp.y, sp.z);
			if (c[3] < 0.3) continue;
			const nx = c[0] / c[3], ny = c[1] / c[3];
			if (nx < -1.5 || nx > 1.5 || ny < -1.5 || ny > 1.5) continue;
			const fog = (c[3] - W.fog[0]) / (W.fog[1] - W.fog[0]);
			let a = 1 - Math.min(Math.max(fog, 0), 1);
			if (sp.range > 0) a *= Math.min(Math.max(sp.range - Math.hypot(sp.x - p.x, sp.z - p.z), 0), 1);
			if (a <= 0.02 || !inSight(W, p.x, eyeY, p.z, sp.x, sp.y, sp.z)) continue;
			const scale = Math.min(Math.max(1.6 / c[3], 0.42), 0.75);
			const sx = (nx + 1) * 0.5 * TOP_W, sy = (1 - ny) * 0.5 * TOP_H - 15 * scale;
			// Sized and spaced to look like the 3DS system font (compared with the game in Azahar).
			g.font = `${Math.max(1, Math.round(22 * scale * k))}px "Segoe UI", Arial, sans-serif`;
			g.letterSpacing = `${(2.6 * scale * k).toFixed(1)}px`;
			g.textAlign = 'center'; g.textBaseline = 'top';
			g.fillStyle = `rgba(16,8,24,${a * 170 / 255})`; g.fillText(sp.text, (sx + 1) * k, (sy + 1) * k);
			g.fillStyle = `rgba(244,236,255,${a})`; g.fillText(sp.text, sx * k, sy * k);
		}
	}

	// ---- running it ------------------------------------------------------------------------------------------------
	const now = () => V.time !== null ? V.time : (performance.now() / 1000) % 3600;
	function sync() {
		const d = S.cur;
		if (!d) return false;
		const used = [...new Set(d.things.map(k => k.model).filter(Boolean))].map(n => { const m = S.models.get(n); return m ? [n, m.boxes] : n; });
		const sig = JSON.stringify([d.file, d.tiles, d.grid, d.set, S.gameTxt, S.pics.size, d.things, d.places, used]);
		if (sig !== V.sig || !V.world) {
			const fresh = !V.world || V.world.d.file !== d.file;
			V.sig = sig;
			readLook();
			freeBuffers(V.world);
			freeModels(V.world);
			V.world = buildWorld(d);
			buildMesh(V.world, now());
			buildModels(V.world);
			if (fresh || !V.player) spawn(V.world);
		}
		return true;
	}
	// Kept light, so it doesn't slow down the rest of the PC (the user's request, 2026-12-08): 30 frames a second
	// while you walk in it (the picture has focus), 8 otherwise (moving pictures still move, more coarsely); edits
	// are looked for 4 times a second; the map's arrow moves 6 times a second.
	const FPS_ACTIVE = 30, FPS_IDLE = 8;
	function frame(ms) {
		V.raf = 0;
		if (!V.on || S.view !== 'map' || document.hidden) return;
		V.raf = requestAnimationFrame(frame);
		const active = document.activeElement === $('view3d');
		if (V.last && ms - V.last < 1000 / (active ? FPS_ACTIVE : FPS_IDLE) - 4) return;
		const dt = Math.min((ms - (V.last || ms)) / 1000, 0.15);
		V.last = ms;
		if (!V.world || V.world.d !== S.cur || ms - (V.lastSync || 0) > 250) {
			V.lastSync = ms;
			if (!sync()) return;
		}
		updatePlayer(V.world, dt);
		thingsUpdate(V.world, dt, now());
		render(now());
		const p = V.player, info = $('view3dInfo');
		const txt = V.touched || `x ${p.x.toFixed(1)}  z ${p.z.toFixed(1)}  standing at ${fmt(p.y)}`;
		if (info.textContent !== txt) info.textContent = txt;
		// The arrow (and the things' spots) on the see-through layer over the map: cheap, so every frame something moves.
		if (V.keys.size || V.world.things.length || V.mapStale) { V.mapStale = false; drawTop(); }
	}
	function start() { if (!V.raf && V.on) { V.last = 0; V.raf = requestAnimationFrame(frame); } }

	function setOn(on) {
		if (on && !V.gl && !initGL()) { alert('This browser has no WebGL 2, which the 3DS view needs.'); on = false; }
		V.on = on;
		$('viewBtn').classList.toggle('on', on);
		$('viewWrap').style.display = on ? '' : 'none';
		if (on) {
			// 2x when the centre column has room for it and the map (the user can switch), else 1x.
			if (!V.scale) { const c = $('center'); V.scale = c.clientWidth >= 2 * TOP_W + 240 && c.clientHeight >= 2 * TOP_H + 420 ? 2 : 1; }
			setScale(V.scale);
			$('view3d').focus();
			start();
		}
		drawMap();
	}
	function setScale(k) {
		V.scale = k;
		for (const id of ['view3d', 'view3dText']) { $(id).style.width = TOP_W * k + 'px'; $(id).style.height = TOP_H * k + 'px'; }
		$('viewBox').style.width = TOP_W * k + 'px';
		$('viewBox').style.height = TOP_H * k + 'px';
		for (const b of document.querySelectorAll('[data-vscale]')) b.classList.toggle('on', +b.dataset.vscale === k);
	}

	function init() {
		$('viewBtn').onclick = () => setOn(!V.on);
		for (const b of document.querySelectorAll('[data-vscale]')) b.onclick = () => { setScale(+b.dataset.vscale); $('view3d').focus(); };
		$('viewStart').onclick = () => { if (sync()) spawn(V.world); drawTop(); $('view3d').focus(); };
		const cv = $('view3d');
		const KEYS = ['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'KeyW', 'KeyA', 'KeyS', 'KeyD', 'KeyQ', 'KeyE', 'KeyR', 'KeyF', 'ShiftLeft', 'ShiftRight'];
		cv.addEventListener('keydown', e => {
			if (e.ctrlKey || e.altKey) return;           // Ctrl+S, Ctrl+Z still work while walking
			if (!KEYS.includes(e.code)) return;
			e.preventDefault();
			e.stopPropagation();                         // not the editor's tool keys
			V.keys.add(e.code);
		});
		cv.addEventListener('keyup', e => { V.keys.delete(e.code); if (!V.keys.size) V.mapStale = true; });   // the arrow's last spot
		cv.addEventListener('blur', () => { V.keys.clear(); $('viewWrap').classList.remove('focus'); });
		cv.addEventListener('focus', () => $('viewWrap').classList.add('focus'));
		document.addEventListener('visibilitychange', start);
	}

	return {
		init, start, setOn, sync, spawn, render, buildWorld, buildMesh, buildGroup,
		step(dt) { if (sync()) { updatePlayer(V.world, dt); thingsUpdate(V.world, dt, now()); } },   // for the tests: one frame's walking
		on: () => V.on,
		// From the map: Alt+click stands there (facing the same way).
		standAt(x, z) { if (sync()) { spawn(V.world, x, z); drawTop(); $('view3d').focus(); } },
		// After the map is drawn: the player's spot and facing, and any edit is picked up next frame.
		mapDrawn(g, cs) {
			if (!V.on || !V.player || !V.world || V.world.d !== S.cur) return;
			const p = V.player, x = p.x * cs, z = p.z * cs, r = Math.max(cs * 0.45, 5);
			const fx = Math.sin(p.yaw), fz = -Math.cos(p.yaw);
			g.save();
			g.fillStyle = '#ff6a8a'; g.strokeStyle = '#000'; g.lineWidth = 1.5;
			g.beginPath();
			g.moveTo(x + fx * r, z + fz * r);
			g.lineTo(x - fx * r * 0.6 - fz * r * 0.55, z - fz * r * 0.6 + fx * r * 0.55);
			g.lineTo(x - fx * r * 0.6 + fz * r * 0.55, z - fz * r * 0.6 - fx * r * 0.55);
			g.closePath(); g.fill(); g.stroke();
			// Where the things are now (the map draws where they were put).
			g.fillStyle = '#7fe0ff';
			for (const t of V.world.things) { g.beginPath(); g.arc(t.x * cs, t.z * cs, Math.max(2, cs * 0.12), 0, Math.PI * 2); g.fill(); g.stroke(); }
			g.restore();
		},
		state: V,   // for the tests
		framePick, pieceVariant,
	};
})();
