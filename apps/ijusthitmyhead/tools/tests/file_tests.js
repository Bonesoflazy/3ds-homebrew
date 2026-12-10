// Headless checks for the Dream Maker. Results go into <pre id="out">; the title becomes "done".
(async () => {
	const out = [];
	const ok = (name, cond, info) => out.push((cond ? 'PASS ' : 'FAIL ') + name + (!cond && info ? '  :: ' + info : ''));
	try {
		while (document.title !== 'ready') await new Promise(r => setTimeout(r, 50));
		const { parseDream, serializeDream, checkDream, graphData, S } = DM;
		const pics = new Set(S.pics.keys());
		const F = window.DM_FILES;
		const diff = (a, b) => {
			const A = a.split('\n'), B = b.split('\n');
			let i = 0; while (i < A.length && i < B.length && A[i] === B[i]) i++;
			let j = 0; while (j < A.length - i && j < B.length - i && A[A.length - 1 - j] === B[B.length - 1 - j]) j++;
			return { removed: A.slice(i, A.length - j), added: B.slice(i, B.length - j) };
		};
		window.alert = m => out.push('ALERT ' + m);
		window.confirm = () => true;

		for (const f of Object.keys(ORIG)) {
			const d = parseDream(f, ORIG[f], pics);
			ok(`${f}: round-trip byte for byte`, serializeDream(d) === ORIG[f]);
			// (apart from ones the dream's "ignore" lines dismiss)
			const ign = new Set(d.ignores.map(g => g.text)), live = d.warnings.filter(w => !ign.has(w.msg));
			ok(`${f}: no warnings (as on the 3DS)`, live.length === 0, JSON.stringify(live));
			// (A thing not placed yet is only a reminder: the user's dreams may have one while they're working on it.)
			const open = checkDream(d).filter(p => !p.dismissed && !/isn't placed anywhere/.test(p.msg));
			ok(`${f}: no problems in the editor`, !open.length, JSON.stringify(open));
		}
		ok('pictures loaded', S.pics.size === Object.keys(window.DM_FILES).filter(p => p.endsWith('.png')).length && S.pics.size > 0, S.pics.size);
		// The user's real dreams (the tests use copies in tools/tests/fixtures): only that the editor reads them and
		// writes them back exactly, whatever is in them, so editing one never changes lines it didn't touch.
		const real = Object.entries(window.REAL_DREAMS || {});
		const badReal = real.filter(([n, t]) => serializeDream(parseDream(n, t, new Set(S.pics.keys()))) !== t).map(([n]) => n);
		ok(`your ${real.length} dreams read and write back exactly`, real.length > 0 && !badReal.length, badReal.join());
		// CRLF + BOM files round-trip too.
		{
			const t = String.fromCharCode(0xFEFF) + ORIG.pier.replace(/\n/g, '\r\n');
			const d = parseDream('pier', t, pics);
			ok('CRLF+BOM round-trip', serializeDream(d) === t);
			d.grid[0][5] = 'L';
			const s = serializeDream(d);
			ok('CRLF+BOM edit keeps CRLF and BOM', s.startsWith(String.fromCharCode(0xFEFF)) && !/[^\r]\n/.test(s) && diff(t.replace(/\r/g, ''), s.replace(/\r/g, '')).added.length === 1);
		}
		{   // a. paint one cell
			const d = parseDream('garden', ORIG.garden, pics);
			d.grid[2][5] = 'f';
			const r = diff(ORIG.garden, serializeDream(d));
			ok('paint one cell -> one row changes', r.removed.length === 1 && r.added.length === 1, JSON.stringify(r));
		}
		{   // b. tile edit keeps its comment
			const d = parseDream('garden', ORIG.garden, pics);
			const t = d.tiles.find(t => t.ch === 'h');
			t.height = 0.75; t.dirty = true;
			const s = serializeDream(d), r = diff(ORIG.garden, s);
			ok('tile edit -> one line, comment kept', r.added.length === 1 && r.added[0].includes('# hedge') && r.added[0].includes('height 0.75'), JSON.stringify(r));
			ok('tile edit re-parses clean', parseDream('garden', s, pics).warnings.length === 0);
		}
		{   // b2. the '#' tile and a ceiling tile rewrite correctly
			const d = parseDream('garden', ORIG.garden, pics);
			for (const t of d.tiles) t.dirty = true;
			const s = serializeDream(d), p = parseDream('garden', s, pics);
			ok('rewriting every tile line re-parses to the same tiles', JSON.stringify(p.tiles.map(t => ({ ...t, line: 0, dirty: false, comment: t.comment.trim() }))) ===
				JSON.stringify(d.tiles.map(t => ({ ...t, line: 0, dirty: false, comment: t.comment.trim() }))) && p.warnings.length === 0, diff(ORIG.garden, s).added.join(' | '));
		}
		{   // b3. an "ignore" line: read, kept byte for byte, and deleted when the warning is brought back
			const text = ORIG.garden.replace('\nfacing = ', '\nignore no picture "nothing_here"   # dismissed in the Dream Maker\nfacing = ');
			const d = parseDream('garden', text, pics);
			ok('ignore line read without a warning', d.ignores.length === 1 && d.ignores[0].text === 'no picture "nothing_here"' && d.warnings.length === 0, JSON.stringify(d.ignores) + JSON.stringify(d.warnings));
			ok('ignore line round-trips', serializeDream(d) === text);
			d.deletedLines.push(d.ignores[0].line); d.ignores = [];
			ok('bringing it back deletes the line', serializeDream(d) === ORIG.garden);
		}
		{   // c. setting edit with a comment
			const d = parseDream('garden', ORIG.garden, pics);
			d.set.mood = [-2, 3.5]; d.setDirty.mood = true;
			const r = diff(ORIG.garden, serializeDream(d));
			ok('setting edit keeps its comment', r.added.length === 1 && /^mood   = -2 3.5 +# calm/.test(r.added[0]), JSON.stringify(r));
		}
		{   // d. a setting the file didn't have
			const d = parseDream('hallway', ORIG.hallway, pics);
			d.set.edges = 'fall'; d.setDirty.edges = true;
			const s = serializeDream(d), r = diff(ORIG.hallway, s);
			const lastSet = ORIG.hallway.split(/\r?\n/).filter(l => /^(?!tile |caption )[a-z_]+ += /.test(l)).pop();   // whatever the user's file ends its settings with
			ok('new setting goes after the last one', r.removed.length === 0 && r.added.length === 1 && s.includes(lastSet + '\nedges  = fall\n'), JSON.stringify(r));
		}
		{   // d2. sky_top: read from the pier, added to the hallway as one new line
			ok('pier has a sky_top', parseDream('pier', ORIG.pier, pics).set.sky_top === '02050C');
			const d = parseDream('hallway', ORIG.hallway, pics);
			ok('hallway has no sky_top', d.set.sky_top === null);
			d.set.sky_top = '1A1030'; d.setDirty.sky_top = true;
			const s = serializeDream(d), r = diff(ORIG.hallway, s);
			ok('new sky_top -> one added line, re-parses clean', r.removed.length === 0 && r.added.length === 1 && r.added[0] === 'sky_top = 1A1030' &&
				parseDream('hallway', s, pics).warnings.length === 0, JSON.stringify(r));
			ok('bad sky_top warns', parseDream('x', 'sky_top = blue\n', pics).warnings.some(w => /sky_top must be 6 hex digits/.test(w.msg || w)));
		}
		{   // d3. start tiles: read, written after spawn, counted, and enough on their own
			const d = parseDream('garden', ORIG.garden, pics);
			const t = d.tiles.find(t => t.ch === 'h');
			t.start = true; t.dirty = true;
			const s = serializeDream(d), p = parseDream('garden', s, pics), r = diff(ORIG.garden, s);
			ok('start: one line changes, ends with "start"', r.added.length === 1 && /\bstart\b/.test(r.added[0]) && p.tiles.find(t => t.ch === 'h').start, JSON.stringify(r));
			ok('start: cells counted, no warnings', p.startCells > 0 && p.warnings.length === 0, `${p.startCells} ${JSON.stringify(p.warnings)}`);
			const only = 'name = X\ntile .  height 0  top grass\ntile s  height 0  top grass  start\nmap:\n..s\nend\n';
			ok('start without spawn: no "no spawn" warning', parseDream('x', only, pics).warnings.length === 0, JSON.stringify(parseDream('x', only, pics).warnings));
		}
		{   // d4. moving pictures, strange objects, sky picture, breathing
			const g = parseDream('garden', ORIG.garden, pics), h = parseDream('hallway', ORIG.hallway, pics);
			const e = g.tiles.find(t => t.ch === 'e'), a = h.tiles.find(t => t.ch === 'a');
			ok('scroll, hover, bob read', e.scroll.join() === '0.05,0.03' && e.hover === 0.5 && e.bob === 0.12 && e.ghost, JSON.stringify(e));
			ok('object_frames and fps read', a.objFrames.join() === 'lamp,lamp,lamp_dim,lamp,lamp_dim' && a.fps === 8);
			const sp = parseDream('x', 'sky_picture = clouds 3\nmap:\n\nend\n', pics).set.sky_picture;
			ok('sky_picture and breathe read', sp && sp.pic === 'clouds' && sp.n === 3 && h.set.breathe.join() === '0.3,7');
			e.pulse = 0.2; e.shy = 1.5; e.dirty = true;
			const r = diff(ORIG.garden, serializeDream(g));
			ok('pulse and shy written after the object words', r.added.length === 1 && /object eye  size 0\.7  ghost  bob 0\.12  hover 0\.5  pulse 0\.2  shy 1\.5  caption_range 5 +# an eye/.test(r.added[0]), JSON.stringify(r));
			const w = parseDream('garden', serializeDream(g), pics).tiles.find(t => t.ch === 'e');
			ok('and read back the same', w.pulse === 0.2 && w.shy === 1.5 && w.scroll.join() === '0.05,0.03');
			const l = g.tiles.find(t => t.ch === 'l');
			l.objFrames = ['lamp_dim']; l.fps = 2; l.dirty = true;
			const t2 = g.tiles.find(t => t.ch === '.');
			t2.frames = ['checker']; t2.dirty = true;
			const s2 = serializeDream(g);
			ok('frames and object_frames written', /\ntile \.  height 0  top grass  frames checker\n/.test(s2) && /tile l .*object lamp  size 0\.75  object_frames lamp_dim  fps 2/.test(s2), s2.split('\n').filter(x => /^tile [.l] /.test(x)).join(' | '));
			const gs = parseDream('garden', ORIG.garden, pics);
			gs.set.sky_picture = { pic: 'clouds', n: 2 }; gs.setDirty.sky_picture = true;
			const added = serializeDream(gs), ra = diff(ORIG.garden, added);
			ok('a sky picture is added as one line', ra.removed.length === 0 && ra.added.length === 1 && /^sky_picture = clouds 2$/.test(ra.added[0]), JSON.stringify(ra));
			const gc = parseDream('garden', added, pics);
			gc.set.sky_picture = null; gc.setDirty.sky_picture = true;
			ok('clearing sky_picture deletes its line', serializeDream(gc) === ORIG.garden);
			h.set.breathe = [0.5, 4]; h.setDirty.breathe = true;
			const rh = diff(ORIG.hallway, serializeDream(h));
			ok('breathe edited in place', rh.added.length === 1 && /^breathe = 0\.5 4/.test(rh.added[0]), JSON.stringify(rh));
			const bad = parseDream('x', 'sky_picture = nothing_here 9\nbreathe = 2 0.1\ntile a top grass frames grass scroll 1 0\ntile b top grass bob 1\nmap:\nab\nend\n', pics);
			ok('bad values warned', ['sky_picture', 'breathe', 'frames left out', 'no object'].every(k => bad.warnings.some(x => x.msg.includes(k))), JSON.stringify(bad.warnings));
		}
		{   // d6. wall effects: the tile itself bobs, hovers, pulses, is shy or fades
			const g = parseDream('garden', ORIG.garden, pics);
			const T = g.tiles.find(t => t.ch === 'T');
			T.wall_bob = 0.4; T.wall_hover = 0.6; T.wall_pulse = 0.1; T.wall_shy = 2; T.wall_fade = [0.8, 3]; T.dirty = true;
			const s = serializeDream(g), r = diff(ORIG.garden, s);
			ok('wall effects written after the picture words', r.added.length === 1 &&
				/^tile T  height 6  top stone  side brick  wall_bob 0\.4  wall_hover 0\.6  wall_pulse 0\.1  wall_shy 2  wall_fade 0\.8 3  link BrickFlowerTeeth/.test(r.added[0]), JSON.stringify(r));
			const b = parseDream('garden', s, pics), T2 = b.tiles.find(t => t.ch === 'T');
			ok('and read back the same, without warnings', T2.wall_bob === 0.4 && T2.wall_hover === 0.6 && T2.wall_pulse === 0.1 && T2.wall_shy === 2 &&
				T2.wall_fade.join() === '0.8,3' && b.warnings.length === 0, JSON.stringify(b.warnings));
			ok('no object needed for wall effects', parseDream('x', 'tile a top grass spawn wall_bob 1\nmap:\na\nend\n', pics).warnings.length === 0);
			const bad = parseDream('x', 'tile a top grass spawn wall_pulse 2 wall_shy -1\ntile b top grass wall_fade 2 4\ntile c top grass wall_fade 0.5\ntile d top grass wall_fade 0.5 0.1\nmap:\nabcd\nend\n', pics);
			ok('bad wall effects warned', ['wall_pulse must', 'wall_shy must', 'wall_fade must', 'wall_fade needs', "wall_fade's seconds"].every(k => bad.warnings.some(x => x.msg.includes(k))), JSON.stringify(bad.warnings));
			const many = parseDream('x', 'tile a top grass spawn wall_bob 0.1\nmap:\n' + ('a'.repeat(12) + '\n').repeat(11) + 'end\n', pics);
			ok('more than 128 moving cells is a problem', DM.checkDream(Object.assign(many, { file: 'x' })).some(p => p.msg.includes('move or fade by themselves')));
		}
		{   // d7. lamp light: glow on tiles, darkness and lamp_colour settings
			const g = parseDream('garden', ORIG.garden, pics), h = parseDream('hallway', ORIG.hallway, pics);
			ok('glow, darkness and lamp_colour read', g.tiles.find(t => t.ch === 'l').glow === 14 && g.set.darkness > 0 && g.set.lamp_colour === 'FFE6B8' &&
				h.tiles.find(t => t.ch === 'a').glow === 12, JSON.stringify([g.set.darkness, g.set.lamp_colour]));
			g.set.darkness = 0.3; g.setDirty.darkness = true;
			g.tiles.find(t => t.ch === 'D').glow = 5; g.tiles.find(t => t.ch === 'D').dirty = true;
			const a = ORIG.garden.split('\n'), b = serializeDream(g).split('\n');
			const changed = b.filter((l, i) => l !== a[i]);
			ok('darkness edited in place, glow added', a.length === b.length && changed.length === 2 && /^darkness = 0\.3 +# away/.test(changed[0]) &&
				/^tile D .*side door  glow 5  link hallway/.test(changed[1]), JSON.stringify(changed));
			g.set.darkness = null; g.setDirty.darkness = true; g.set.lamp_colour = null; g.setDirty.lamp_colour = true;
			ok('clearing them deletes their lines', !/^darkness|^lamp_colour/m.test(serializeDream(g)));
			const p = parseDream('pier', ORIG.pier, pics);
			p.set.lamp_colour = 'FFE0B0'; p.setDirty.lamp_colour = true;
			const rp = diff(ORIG.pier, serializeDream(p));
			ok('a lamp_colour is added as one line', rp.removed.length === 0 && rp.added.length === 1 && /^lamp_colour = FFE0B0$/.test(rp.added[0]), JSON.stringify(rp));
			const bad = parseDream('x', 'darkness = 2\nlamp_colour = red\ntile a top grass spawn glow 20\nmap:\na\nend\n', pics);
			ok('bad light values warned', ['darkness must', 'lamp_colour must', 'glow needs'].every(k => bad.warnings.some(x => x.msg.includes(k))), JSON.stringify(bad.warnings));
			const lg = DM.lightGrid(parseDream('x', 'tile . top grass spawn\ntile l top grass glow 5\ntile # height 2 top stone\ntile s height 0.5 top stone\nmap:\n.l.#..\n.s....\nend\n', pics));
			ok('light spreads one less a tile; a wall is lit but stops it; a low step passes it', lg[0].join() === '4,5,4,3,0,0' && lg[1].join() === '3,4,3,2,1,0', JSON.stringify(lg));
		}
		{   // d8. sound: music and ambient settings, steps on tiles (S.sounds holds the real sound names)
			const g = parseDream('garden', ORIG.garden, pics);
			g.set.music = { name: 'music_box', vol: 0.8 }; g.setDirty.music = true;
			g.set.ambient = { name: 'night_garden', vol: 1 }; g.setDirty.ambient = true;
			const c = g.tiles.find(t => t.ch === ','); c.steps = 'stone1,stone2'; c.dirty = true;
			const s = serializeDream(g), was = ORIG.garden.split(/\r?\n/), now = s.split(/\r?\n/);
			const gone = was.filter(l => !now.includes(l)), added = now.filter(l => !was.includes(l));
			const had = was.filter(l => /^(music|ambient) /.test(l)).length;   // the user may have picked some already (lullaby, 2026-12-06)
			ok('music, ambient and steps written', gone.length === 1 + had && gone.some(l => /^tile ,/.test(l)) && added.length === 3 && added.some(l => /^music += music_box 0.8$/.test(l)) &&
				added.some(l => /^ambient += night_garden$/.test(l)) && added.some(l => /^tile ,  height 0  top checker  steps stone1,stone2 +# path$/.test(l)), JSON.stringify([gone, added]));
			const b = parseDream('garden', s, pics);
			ok('and read back without warnings', b.set.music.name === 'music_box' && b.set.music.vol === 0.8 && b.set.ambient.vol === 1 &&
				b.tiles.find(t => t.ch === ',').steps === 'stone1,stone2' && !b.warnings.length, JSON.stringify(b.warnings));
			b.set.music = null; b.setDirty.music = true;
			ok('music none deletes its line', !/^music/m.test(serializeDream(b)));
			const bad = parseDream('x', 'music = nosuch\nambient = night_garden 3\ntile a top grass spawn steps grass1,nosuch\nmap:\na\nend\n', pics);
			ok('missing sounds and bad volumes warned', ['no sound "nosuch" in audio/music', 'ambient needs', 'no sound "nosuch" in audio/steps'].every(k => bad.warnings.some(x => x.msg.includes(k))), JSON.stringify(bad.warnings));
			ok('steps none and music none are fine', !parseDream('x', 'music = none\ntile a top grass spawn steps none\nmap:\na\nend\n', pics).warnings.length);
			ok('steps.txt: floors by picture, default for the rest', DM.floorSteps('boards') === 'wood1, wood2, wood3' &&
				DM.floorSteps('plaster') === 'soft1, soft2, soft3' && DM.floorSteps('clouds') === 'soft1, soft2, soft3', DM.floorSteps('boards'));
		}
		{   // d5. captions: read, edited in place, added after their tile, renamed and deleted with it
			const g = parseDream('garden', ORIG.garden, pics);
			const S_ = g.tiles.find(t => t.ch === 'S');
			ok('caption belongs to its tile', S_.caption && S_.capLine >= 0 && ORIG.garden.split(/\r?\n/)[S_.capLine] === `caption S ${S_.caption}`);
			ok('caption_range read', S_.caption_range === 5);
			S_.caption_range = 3; S_.dirty = true;
			const rr = diff(ORIG.garden, serializeDream(g));
			ok('caption_range written at the end of the tile line', rr.added.length === 1 && /link pier  caption_range 3$/.test(rr.added[0]), JSON.stringify(rr));
			S_.caption_range = 5;
			ok('bad caption_range warned', parseDream('x', 'tile a top grass caption_range -1\nmap:\na\nend\n', pics).warnings.some(x => x.msg.includes('caption_range must be')));
			S_.caption = 'not yet'; S_.capDirty = true;
			let r = diff(ORIG.garden, serializeDream(g));
			ok('caption edited in place', r.removed.length === 1 && r.added.length === 1 && r.added[0] === 'caption S not yet', JSON.stringify(r));
			const T = g.tiles.find(t => t.ch === 'T');
			T.caption = 'up'; T.capDirty = true;
			const s = serializeDream(g);
			ok('new caption right after its tile', /\ntile T [^\n]*\ncaption T up\n/.test(s));
			const p = parseDream('garden', s, pics);
			ok('and read back', p.tiles.find(t => t.ch === 'T').caption === 'up' && p.warnings.length === 0, JSON.stringify(p.warnings));
			const g2 = parseDream('garden', ORIG.garden, pics);
			const s2 = g2.tiles.find(t => t.ch === 'S');
			g2.deletedLines.push(s2.line, s2.capLine);
			g2.tiles.splice(g2.tiles.indexOf(s2), 1);
			for (const row of g2.grid) for (let i = 0; i < row.length; i++) if (row[i] === 'S') row[i] = 'P';
			ok('deleting the kind deletes its caption', !/^caption S/m.test(serializeDream(g2)));
			const orphan = parseDream('x', 'tile a top grass\ncaption z hello\ncaption a hi\ncaption a again\nmap:\na\nend\n', pics);
			ok('caption problems warned', orphan.warnings.some(x => x.msg.includes("no tile 'z'")) && orphan.warnings.some(x => x.msg.includes('two captions')), JSON.stringify(orphan.warnings));
		}
		{   // d6. chat boxes: read, written after their tile, the tile words, edited, deleted with the kind, problems
			const src = 'tile a top grass spawn\ntile S top boards object stranger chat_name Tall_Man chat_range 2 chat_auto   # him\n' +
				'chat S Hello there. | Second page.   # the words\nmap:\naS\nend\n';
			const d = parseDream('x', src, pics);
			const S_ = d.tiles.find(t => t.ch === 'S');
			ok('chat read with its tile words', S_.chat === 'Hello there. | Second page.' && S_.chat_name === 'Tall_Man' && S_.chat_range === 2 &&
				S_.chat_auto && S_.chatComment === '# the words' && d.warnings.length === 0, JSON.stringify([S_, d.warnings]));
			ok('chat round-trips untouched', serializeDream(d) === src);
			S_.chat = 'Changed.'; S_.chatDirty = true;
			ok('chat edited in place, comment kept', serializeDream(d).includes('\nchat S Changed.   # the words\n'), serializeDream(d));
			S_.chat_range = 0; S_.chat_auto = false; S_.chat_name = 'Someone'; S_.dirty = true;
			ok('chat tile words written', /tile S .*chat_name Someone +# him/.test(serializeDream(d)) && !/chat_range|chat_auto/.test(serializeDream(d)), serializeDream(d));
			const g = parseDream('garden', ORIG.garden, pics);
			const T = g.tiles.find(t => t.ch === 'T');
			T.caption = 'up'; T.capDirty = true; T.chat = 'One | Two'; T.chatDirty = true;
			const s = serializeDream(g);
			ok('new chat right after its tile (and caption)', /\ntile T [^\n]*\ncaption T up\nchat T One \| Two\n/.test(s), s.split('\n').filter(l => /^(tile T|caption T|chat T)/.test(l)).join(' / '));
			const p = parseDream('garden', s, pics);
			ok('and read back', p.tiles.find(t => t.ch === 'T').chat === 'One | Two' && p.warnings.length === 0, JSON.stringify(p.warnings));
			const d2 = parseDream('x', src, pics), s2 = d2.tiles.find(t => t.ch === 'S');
			d2.deletedLines.push(s2.line, s2.chatLine);
			d2.tiles.splice(d2.tiles.indexOf(s2), 1);
			ok('deleting the kind deletes its chat', !/^chat S/m.test(serializeDream(d2)));
			const bad = parseDream('x', 'tile a top grass spawn chat_range -1 chat_name\nchat z hello\nchat a hi\nchat a again\nchat b\nmap:\na\nend\n', pics);
			ok('chat problems warned', ["no tile 'z'", 'two chat lines', 'chat needs words', 'chat_range must be', 'chat_name needs'].every(k => bad.warnings.some(x => x.msg.includes(k))),
				JSON.stringify(bad.warnings));
		}
		{   // e. a new tile kind
			const d = parseDream('pier', ORIG.pier, pics);
			d.tiles.push(Object.assign({}, d.tiles[0], { ch: 'q', line: -1, links: ['any'], object: 'flower', ghost: true, dirty: true }));
			d.grid[0][5] = 'q';
			const s = serializeDream(d), p = parseDream('pier', s, pics);
			const lastTile = ORIG.pier.split(/\r?\n/).filter(l => /^tile /.test(l)).pop();   // the user's pier may change
			ok('new tile line goes after the last tile', s.includes(lastTile + '\ntile q  height 0  top boards  object flower  ghost  link any\n'), s);
			ok('new tile re-parses clean', p.warnings.length === 0, JSON.stringify(p.warnings));
		}
		{   // f. deleting a tile kind
			const d = parseDream('garden', ORIG.garden, pics);
			const t = d.tiles.find(t => t.ch === 'c');
			for (const r of d.grid) for (let i = 0; i < r.length; i++) if (r[i] === 'c') r[i] = ' ';
			d.deletedLines.push(t.line);
			d.tiles.splice(d.tiles.indexOf(t), 1);
			const s = serializeDream(d), p = parseDream('garden', s, pics);
			ok('delete tile kind', !s.includes('tile c ') && p.warnings.length === 0 && s.split(String.fromCharCode(10)).length === ORIG.garden.split(String.fromCharCode(10)).length - 1 && p.grid.every(r => !r.includes('c')), JSON.stringify(p.warnings));
		}
		{   // g. resizing through the UI, then undo
			DM.openDream('garden');
			DM.resizeMap('top+');
			DM.resizeMap('left+');
			const p = parseDream('garden', serializeDream(S.cur), pics);
			ok('resize top and left', p.h === 21 && p.w === 27 && p.warnings.length === 0, `${p.w}x${p.h}`);
			DM.undo(); DM.undo();
			ok('undo twice restores the file', serializeDream(S.cur) === ORIG.garden);
		}
		{   // h. a new dream from the template
			const t = DM.newDreamText('test', 'A Test', pics);
			const d = parseDream('test', t, pics);
			ok('new dream template is clean', d.warnings.length === 0 && d.spawnCells === 1 && serializeDream(d) === t, JSON.stringify(d.warnings));
		}
		{   // i. problems the editor catches
			const bad = 'name = Bad\ntile .  height 0  top nosuch\ntile L  height 0  top grass  link nowhere,any\nwibble\nmap:\n..L.?\nend\n';
			const d = parseDream('bad', bad, pics);
			const msgs = checkDream(d).map(p => p.msg).join(' | ');
			ok('problems: unknown picture', /no picture "nosuch"/.test(msgs), msgs);
			ok('problems: missing link target', /leads to "nowhere"/.test(msgs), msgs);
			ok('problems: undefined map letter', /no tile defined for '\?'/.test(msgs), msgs);
			ok('problems: no spawn', /no spawn/.test(msgs), msgs);
			ok('problems: line not understood', /line 4: not understood/.test(msgs), msgs);
		}
		{   // i2. "wake" is a link target, not a missing dream; the pier's water uses it
			const d = parseDream('pier', ORIG.pier, pics);
			const water = d.tiles.find(t => t.links.includes('wake'));
			const msgs = checkDream(d).map(p => p.msg).join(' | ');
			ok('wake link: no problem', !!water && !/leads to "wake"/.test(msgs), msgs);
			const g = graphData();
			ok('wake link: graph node', g.nodes.has('*wake') && g.nodes.get('*wake').kind === 'wake' && [...g.edges.values()].some(e => e.from === 'pier' && e.to === '*wake'), [...g.nodes.keys()].join());
		}
		{   // j. rename pier -> pier_two, save, and check every file
			window.prompt = () => 'pier_two';
			DM.openDream('pier');
			DM.renameDream();
			await DM.saveAll();
			const g = F['romfs/dreams/garden.txt'], h = F['romfs/dreams/hallway.txt'];
			ok('rename: new file written', 'romfs/dreams/pier_two.txt' in F && F['romfs/dreams/pier_two.txt'] === ORIG.pier);
			ok('rename: old file removed', !('romfs/dreams/pier.txt' in F));
			const rg = diff(ORIG.garden, g), rh = diff(ORIG.hallway, h);
			// Only the lines that led to the pier change, and only in that word (the garden may have several).
			const toPier = ORIG.garden.split(/\r?\n/).filter(l => /^tile\s.*\blink\s+(\S+,)*pier(,|\s|$)/.test(l));
			const gl = g.split(/\r?\n/), ol = ORIG.garden.split(/\r?\n/);
			const changed = gl.map((l, i) => [ol[i], l]).filter(([a, b]) => a !== b);
			ok('rename: garden links updated, only those lines', gl.length === ol.length && toPier.length > 0 && changed.length === toPier.length &&
				changed.every(([a, b]) => b === a.replace(/\bpier\b(?!_)/, 'pier_two')), JSON.stringify(changed));
			ok('rename: hallway link updated, one line', rh.added.length === 1 && rh.added[0].includes('link pier_two'), JSON.stringify(rh));
			ok('rename: nothing else dirty', ![...S.dreams.values()].some(d => d.isNew || d.renamedFrom));
		}
		{   // k. rename the first dream: game.txt follows, comment kept
			const before = F['romfs/game.txt'];
			window.prompt = () => 'garden_b';
			DM.openDream('garden');
			DM.renameDream();
			await DM.saveAll();
			const r = diff(before, F['romfs/game.txt']);
			ok('rename first dream updates game.txt only on that line', r.added.length === 1 && /^first_dream = garden_b +# the dream/.test(r.added[0]), JSON.stringify(r));
			const p = parseDream('pier_two', F['romfs/dreams/pier_two.txt'], pics);
			const was = parseDream('pier', ORIG.pier, pics).tiles.find(t => t.ch === 'S').links;   // the user's pier may change
			ok('pier_two now links to garden_b', p.tiles.find(t => t.ch === 'S').links.join() === was.map(l => l === 'garden' ? 'garden_b' : l).join(),
				p.tiles.find(t => t.ch === 'S').links.join());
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
