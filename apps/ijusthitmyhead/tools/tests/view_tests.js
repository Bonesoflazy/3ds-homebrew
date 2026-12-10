// The 3DS view (dream_view.js): it draws, walks like the game, follows edits. Results go into <pre id="out">.
// With ?shots=1 it also prints "IMG <name> <data URL>" lines (pictures of the view, for looking at; run_tests.sh
// skips them).
(async () => {
	const out = [];
	const ok = (name, cond, info) => out.push((cond ? 'PASS ' : 'FAIL ') + name + (!cond && info !== undefined ? '  :: ' + info : ''));
	const shots = new URLSearchParams(location.search).get('shots');
	try {
		while (document.title !== 'ready') await new Promise(r => setTimeout(r, 50));
		const { S } = DM, V = DV.state, $ = id => document.getElementById(id);
		const shot = name => { if (shots) out.push(`IMG ${name} ${$('view3d').toDataURL('image/png')} ${$('view3dText').toDataURL('image/png')}`); };
		const colours = () => {
			const g = document.createElement('canvas').getContext('2d'), cv = $('view3d');
			g.canvas.width = cv.width; g.canvas.height = cv.height;
			g.drawImage(cv, 0, 0);
			const px = g.getImageData(0, 0, cv.width, cv.height).data, set = new Set();
			for (let i = 0; i < px.length; i += 4) set.add((px[i] << 16) | (px[i + 1] << 8) | px[i + 2]);
			return set;
		};
		const walk = (keys, seconds) => {
			V.keys = new Set(keys);
			for (let i = 0; i < Math.round(seconds * 60); i++) DV.step(1 / 60);
			V.keys = new Set();
		};

		DM.openDream('garden');
		DV.setOn(true);
		ok('WebGL 2 is there', !!V.gl);
		V.time = 1.0;
		DV.sync();
		const W = V.world;
		ok('the garden has a mesh', W.groups.length > 0 && W.groups[0].batches.reduce((n, b) => n + b.count, 0) > 1000);
		const start = W.starts[0];
		ok('a night starts on the start tile', start && Math.floor(V.player.x) === start[0] && Math.floor(V.player.z) === start[1], JSON.stringify(start));
		ok('facing north, as garden.txt says', V.player.yaw === 0);
		ok('game.txt look read', V.look.pixel === 2 && V.look.wobble === 1 && V.look.warp === 1, JSON.stringify(V.look));
		DV.render(1.0);
		ok('the picture is 200 x 120 (pixel_size 2)', $('view3d').width === 200 && $('view3d').height === 120);
		const c1 = colours();
		ok('it draws more than the sky', c1.size > 30, c1.size);
		shot('garden_start');
		// The dream's colours (2026-12-09): saturation 0 in the settings makes the view grey; hue and contrast change it.
		const setNum = (id, v) => { const e = $(id); e.value = v; e.dispatchEvent(new Event('change', { bubbles: true })); };
		setNum('saturationEdit', 0);
		ok('colours: Saturation 0 writes its line', S.cur.set.saturation === 0 && /\nsaturation\s*=\s*0\b/.test(DM.serializeDream(S.cur)), S.cur.set.saturation);
		DV.sync(); DV.render(1.0);
		const grey = [...colours()].every(c => { const r = c >> 16, g = c >> 8 & 255, b = c & 255; return Math.abs(r - g) <= 2 && Math.abs(g - b) <= 2; });
		ok('colours: the view is grey at saturation 0 (models too)', grey, [...colours()].filter(c => { const r = c >> 16, g = c >> 8 & 255, b = c & 255; return Math.abs(r - g) > 2 || Math.abs(g - b) > 2; }).slice(0, 8).map(c => c.toString(16)).join());
		shot('garden_grey');
		setNum('saturationEdit', 1);
		ok('colours: back to 1 removes the line', S.cur.set.saturation === null && !/\nsaturation\s*=/.test(DM.serializeDream(S.cur)));
		setNum('hueEdit', 120); setNum('contrastEdit', 1.3); setNum('invertEdit', 0.1);
		DV.sync(); DV.render(1.0);
		ok('colours: hue, contrast and invert change the picture', colours().size > 30 && [...colours()].join() !== [...c1].join());
		ok('colours: written as the game reads them', /\nhue\s*=\s*120\b/.test(DM.serializeDream(S.cur)) && /\ncontrast\s*=\s*1\.3\b/.test(DM.serializeDream(S.cur)) && /\ninvert\s*=\s*0\.1\b/.test(DM.serializeDream(S.cur)));
		shot('garden_graded');
		for (let i = 0; i < 5; i++) DM.undo();
		ok('colours: undo puts the garden back', S.cur.set.hue === null && S.cur.set.contrast === null && S.cur.set.invert === null && S.cur.set.saturation === null, JSON.stringify([S.cur.set.hue, S.cur.set.contrast, S.cur.set.invert, S.cur.set.saturation]));
		const gw = DM.parseDream('g', 'name = g\nsky = 000000\ncontrast = 5\nhue = -400\ninvert = 2\nsaturation = -1\ntile .  height 0  top grass  spawn\nmap:\n.\nend\n', new Set(S.pics.keys())).warnings.map(w => w.msg).join('|');
		ok('colours: bad values warn as the game does', gw.includes('contrast must be 0 to 3 (like 1.2)') && gw.includes('hue must be -360 to 360 (like 15)') &&
			gw.includes('invert must be 0 to 1 (like 0.1)') && gw.includes('saturation must be 0 to 3 (like 0.7)'), gw);
		DV.sync(); DV.render(1.0);

		// Walking: the hedge pen's wall stops you; turning works; the floor height follows.
		const z0 = V.player.z;
		walk(['KeyS'], 3);
		ok('walking back into the garden wall stops you', V.player.z > z0 && V.player.z < W.h - 1 - 0.19, V.player.z);
		walk(['KeyW'], 0.5);
		ok('walking forward moves you north', V.player.z < z0, V.player.z);
		const yaw0 = V.player.yaw;
		walk(['KeyD'], 0.25);
		ok('turning right', Math.abs(V.player.yaw - yaw0 - 0.6) < 0.05, V.player.yaw);
		// Looking up and down (X / B on the 3DS, R / F here), 60 degrees at most; the floor fills the view looking down.
		DV.render(1.0);
		const level = colours().size;
		walk(['KeyF'], 2);
		ok('F looks down, at most 1.05', Math.abs(V.player.pitch + 1.05) < 1e-9, V.player.pitch);
		DV.render(1.0);
		const down = colours().size;
		shot('look_down');
		walk(['KeyR'], 0.5);
		ok('R looks up', Math.abs(V.player.pitch + 0.3) < 0.02, V.player.pitch);
		walk(['KeyR'], 2);
		ok('R looks up, at most 1.05', Math.abs(V.player.pitch - 1.05) < 1e-9, V.player.pitch);
		DV.render(1.0);
		const up = colours().size;
		shot('look_up');
		ok('the view changes as you look (level / down / up differ)', level !== down && down !== up, `${level} ${down} ${up}`);
		V.player.pitch = 0;

		// The pavilion (row 12): path, steps up 0.25 and 0.5 at x 15 and 16, its floor at 0.75, the stranger at x 19.
		DV.standAt(13, 12);
		V.player.yaw = Math.PI / 2;   // east
		walk(['KeyW'], 3);
		ok('walking up the steps onto the pavilion', Math.abs(V.player.y - 0.75) < 0.01, `${V.player.x} ${V.player.y}`);
		DV.render(1.0);
		shot('pavilion');
		ok('the stranger stops you (solid object)', V.player.x > 18 && V.player.x < 19.5 - 0.2, V.player.x);

		// Captions: 3 tiles from the stranger, "You seem to like visiting here quite often..." shows (closer, it's
		// above the top of the screen, in the game too).
		Object.assign(V.player, { x: 16.5, z: 12.5, yaw: Math.PI / 2 });
		DV.render(1.0);
		const tg = $('view3dText').getContext('2d'), td = tg.getImageData(0, 0, $('view3dText').width, $('view3dText').height).data;
		let ink = 0;
		for (let i = 3; i < td.length; i += 4) if (td[i] > 100) ink++;
		ok('the caption shows near the stranger', ink > 100, ink);

		// Edits show at once: paint the pavilion floor away under you.
		const before = JSON.stringify(W.groups.map(g => g.batches.map(b => b.count)));
		const was = S.cur.grid[12][14];
		S.cur.grid[12][14] = '#';
		DV.sync();
		ok('an edit rebuilds the view', V.world !== W && JSON.stringify(V.world.groups.map(g => g.batches.map(b => b.count))) !== before);
		S.cur.grid[12][14] = was;
		DV.sync();

		// The spots of the Azahar comparison script (pictures only).
		if (shots) {
			DM.openDream('garden');
			DV.sync();
			DV.spawn(V.world);
			DV.render(1.0);
			shot('cmp_garden_start');
			for (const [name, x, z, yaw] of [['cmp_pavilion_near', 16.5, 12.5, 1.5708], ['cmp_pavilion_far', 13.5, 12.5, 1.5708], ['cmp_garden_diag', 5.5, 8.5, 0.7854]]) {
				const t = V.world.tile(Math.floor(x), Math.floor(z));
				Object.assign(V.player, { x, z, yaw, y: t.height, cam_y: t.height, vy: 0, bob_amt: 0 });
				DV.render(1.0);
				shot(name);
			}
		}

		// Sprite sheets: a made-up 64 x 16 sheet, frames red, green, blue, white, as a floor (fps 4).
		{
			const cv = document.createElement('canvas');
			cv.width = 64; cv.height = 16;
			const g = cv.getContext('2d');
			['#ff0000', '#00ff00', '#0000ff', '#ffffff'].forEach((c, i) => { g.fillStyle = c; g.fillRect(i * 16, 0, 16, 16); });
			const img = new Image();
			await new Promise(r => { img.onload = r; img.src = cv.toDataURL(); });
			const savedPics = new Map(S.pics), savedCur = S.cur;
			S.pics.set('test_x4', picEntry('test_x4', img, 'textures'));
			S.pics.set('odd_x3', picEntry('odd_x3', img, 'textures'));
			const e = S.pics.get('test_x4'), o = S.pics.get('odd_x3');
			ok('sheet: test_x4 is 4 frames of 16 x 16', e.n === 4 && e.w === 16 && e.h === 16 && e.fullW === 64, JSON.stringify(e));
			ok('sheet: odd_x3 (64 wide) is one picture, with a problem', o.n === 1 && o.w === 64 && o.badSheet === 3);
			ok('sheet: the problem is listed', globalProblems().some(p => /odd_x3.*says 3 frames/.test(p.msg)));
			const dream = extraTile => parseDream('sheettest', 'name = Sheet test\nsky = 000000\nfog = 20 30\nfacing = north\n' +
				`tile .  height 0  top test_x4  spawn${extraTile}\nmap:\n...\n...\n...\nend\n`, picSet());
			ok('sheet: a sheet as a floor is fine', dream('').warnings.length === 0, JSON.stringify(dream('').warnings));
			ok('sheet: a sheet can slide (2026-12-09)', dream('  scroll 1 0').warnings.length === 0, JSON.stringify(dream('  scroll 1 0').warnings));
			ok('sheet: frames count every frame of a sheet', dream('  frames test_x4,test_x4,test_x4,test_x4').warnings.some(w => /frames: more than 16 pictures/.test(w.msg)));
			ok('sheet: 3 sheets in frames + its own 3 frames fit in 16', !dream('  frames test_x4,test_x4,test_x4').warnings.length);
			S.cur = dream('');
			DV.sync();
			DV.spawn(V.world);
			V.player.yaw = Math.PI;   // look south across the floor
			const seen = t => { DV.render(t); const c = colours(); return ['ff0000', '00ff00', '0000ff', 'ffffff'].map(h => c.has(parseInt(h, 16))); };
			const f0 = seen(0.1), f1 = seen(0.3), f3 = seen(0.8);
			ok('sheet: frame 1 (red) only, at 0.1 s', f0.join() === 'true,false,false,false', f0.join());
			ok('sheet: frame 2 (green) only, at 0.3 s', f1.join() === 'false,true,false,false', f1.join());
			ok('sheet: frame 4 (white) only, at 0.8 s', f3.join() === 'false,false,false,true', f3.join());
			shot('sheet_floor');
			// Sliding, it still plays its frames, one whole frame at a time (no colour from the next one).
			S.cur = dream('  scroll 0.37 0.21');
			DV.sync();
			DV.spawn(V.world);
			V.player.yaw = Math.PI;
			const s0 = seen(0.1), s1 = seen(0.3), s3 = seen(0.8);
			ok('sheet: sliding, frame 1 (red) only at 0.1 s', s0.join() === 'true,false,false,false', s0.join());
			ok('sheet: sliding, frame 2 (green) only at 0.3 s', s1.join() === 'false,true,false,false', s1.join());
			ok('sheet: sliding, frame 4 (white) only at 0.8 s', s3.join() === 'false,false,false,true', s3.join());
			shot('sheet_sliding');
			// random_frames (2026-12-09): read and written back, every frame turns up, not in turn.
			const rd = dream('  random_frames  fps 5');
			ok('random: random_frames read with no warnings', rd.warnings.length === 0 && rd.tiles[0].random_frames && rd.tiles[0].fps === 5, JSON.stringify(rd.warnings));
			rd.tiles[0].dirty = true;
			ok('random: written back', /tile \.  height 0  top test_x4  fps 5  random_frames  spawn/.test(DM.serializeDream(rd)), DM.serializeDream(rd).split('\n').find(l => l.startsWith('tile')));
			const picks = Array.from({ length: 40 }, (_, i) => DV.framePick(i / 5 + 0.01, 5, 3, true, 46));
			ok('random: all 4 frames turn up in 8 s', new Set(picks).size === 4, picks.join(''));
			ok('random: not in turn', picks.join('') !== Array.from({ length: 40 }, (_, i) => i % 4).join(''), picks.join(''));
			ok('random: the same step gives the same frame (both eyes, the game)', DV.framePick(3.21, 5, 3, true, 46) === DV.framePick(3.29, 5, 3, true, 46));
			ok('random: off = in turn', DV.framePick(0.61, 5, 3, false, 46) === 3);
			// Each cell its own (2026-12-09: "a room of binary ... all kinds of different number"): a random floor shows
			// several frames at once, sliding too; in turn, one.
			for (const [extra, label] of [['  random_frames', 'a floor'], ['  random_frames  scroll 0.3 0', 'a sliding floor']]) {
				S.cur = dream(extra);
				DV.sync(); DV.spawn(V.world); V.player.yaw = Math.PI;
				const counts = [0.1, 0.5, 0.9, 1.3].map(t => seen(t).filter(Boolean).length);
				ok(`random: ${label} shows several frames at once`, counts.every(n => n >= 2), counts.join());
			}
			S.cur = dream('');
			DV.sync(); DV.spawn(V.world); V.player.yaw = Math.PI;
			ok('random: in turn, one frame at a time', seen(0.1).filter(Boolean).length === 1);
			// A roof with the top's picture moves too, each square its own (looking straight up at it).
			S.cur = dream('  ceiling 3 test_x4  random_frames');   // high, so several squares are in view
			DV.sync(); DV.spawn(V.world); V.player.pitch = 1.05;
			// Roofs are shaded (0.55), so match each frame's colour by hue, not exactly.
			const seenDim = t => {
				DV.render(t);
				const has = [false, false, false, false];
				for (const c of colours()) {
					const r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
					if (r > 60 && g < 20 && b < 20) has[0] = true;
					else if (g > 60 && r < 20 && b < 20) has[1] = true;
					else if (b > 60 && r < 20 && g < 20) has[2] = true;
					else if (r > 60 && Math.abs(r - g) < 8 && Math.abs(r - b) < 8) has[3] = true;
				}
				return has;
			};
			const roofCounts = [0.1, 0.5, 0.9, 1.3].map(t => seenDim(t).filter(Boolean).length);
			ok('random: a roof shows several frames at once (most moments; few squares are in view)', roofCounts.filter(n => n >= 2).length >= 3, roofCounts.join());
			S.cur = dream('  ceiling 1 test_x4');
			DV.sync(); DV.spawn(V.world); V.player.pitch = 1.05;
			const roofTurn = [0.1, 0.3, 0.8].map(t => seenDim(t).join());
			ok('a roof with the top\'s sheet plays it in turn', roofTurn[0] !== roofTurn[1] && roofTurn[1] !== roofTurn[2], roofTurn.join(' | '));
			V.player.pitch = 0;
			// walk_through (2026-12-09): read, written, and in the view you walk into the wall at the floor's height.
			const wt = parseDream('wttest', 'name = WT\nsky = 000000\nfog = 20 30\nfacing = north\n' +
				'tile .  height 0  top test_x4  spawn\ntile #  height 2  top test_x4\ntile D  height 2  top test_x4  walk_through\n' +
				'map:\n#####\n#.D.#\n#.D.#\n#.D.#\n#####\nend\n', picSet());
			ok('walk_through: read with no warnings', wt.warnings.length === 0 && wt.tiles.find(t => t.ch === 'D').walk_through, JSON.stringify(wt.warnings));
			wt.tiles.find(t => t.ch === 'D').dirty = true;
			ok('walk_through: written back', /tile D  height 2  top test_x4  walk_through/.test(DM.serializeDream(wt)));
			S.cur = wt;
			DV.sync(); DV.standAt(1, 2); V.player.yaw = Math.PI / 2;   // facing east, at the fake wall
			V.keys = new Set(['KeyW']); for (let i = 0; i < 40; i++) DV.step(0.05); V.keys = new Set();
			ok('walk_through: you walk through it to the far side', V.player.x > 3.2 && Math.abs(V.player.y) < 0.01, `x ${V.player.x.toFixed(2)} y ${V.player.y.toFixed(2)}`);
			// Inside it there's a floor (the room's, red at 0.1 s) under you, not the black sky.
			DV.standAt(2, 2); V.player.pitch = -1.05;
			DV.render(0.1);
			const inside = [...colours()];
			ok('walk_through: inside, a floor under you', inside.includes(0xff0000) && !inside.includes(0), inside.slice(0, 8).map(c => c.toString(16)).join());
			V.player.pitch = 0;
			S.cur = parseDream('wttest', DM.serializeDream(wt).replace('  walk_through', ''), picSet());
			DV.sync(); DV.standAt(1, 2); V.player.yaw = Math.PI / 2;
			V.keys = new Set(['KeyW']); for (let i = 0; i < 40; i++) DV.step(0.05); V.keys = new Set();
			ok('without it the wall stops you', V.player.x < 1.85, V.player.x.toFixed(2));
			// A tall wall's pieces pick on their own, not one column each (2026-12-09).
			const cols = Array.from({ length: 12 }, (_, i) => [0, 1, 2].map(b => DV.pieceVariant(i, 3, i + 1, 3, b)));
			ok('random: a tall wall\'s pieces differ up the column', cols.filter(c => new Set(c).size > 1).length >= 8, JSON.stringify(cols));
			S.pics.clear();
			for (const [k, v] of savedPics) S.pics.set(k, v);
			S.cur = savedCur;
		}

		// Other dreams draw too (sky gradient, fog, darkness, wall effects).
		for (const f of [...S.dreams.keys()]) {
			DM.openDream(f);
			DV.sync();
			DV.spawn(V.world);
			DV.render(2.5);
			const n = colours().size;
			ok(`${f}: draws`, n > 8, n);
			shot(f);
		}
	} catch (e) {
		out.push('ERROR ' + e.stack);
	}
	const pre = document.createElement('pre');
	pre.id = 'out';
	pre.textContent = out.join('\n');
	document.body.append(pre);
	document.title = 'done';
})();
