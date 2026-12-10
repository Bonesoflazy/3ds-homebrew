// Things and box models (update 2, 2026-12-08): the thing / place lines and model files (read, written back, the
// game's warnings), the Things panel and map clicks, the model maker, and things in the 3DS view (moving, models
// drawn, bumping, links). Results go into <pre id="out">. With ?shots=1 it also prints IMG lines (pictures to look at).
(async () => {
	const out = [];
	const ok = (name, cond, info) => out.push((cond ? 'PASS ' : 'FAIL ') + name + (!cond && info !== undefined ? '  :: ' + info : ''));
	const shots = new URLSearchParams(location.search).get('shots');
	const sleep = ms => new Promise(r => setTimeout(r, ms));
	try {
		while (document.title !== 'ready') await sleep(50);
		const { S, parseDream, serializeDream, checkDream } = DM, V = DV.state, $ = id => document.getElementById(id);
		window.alert = () => {};
		window.confirm = () => true;
		const picSet = () => new Set(S.pics.keys());
		const msgs = d => d.warnings.map(w => w.msg);
		const mouse = (target, type, x, y, button = 0, extra = {}) => target.dispatchEvent(new MouseEvent(type, Object.assign({ bubbles: true, clientX: x, clientY: y, button, buttons: type === 'mouseup' ? 0 : 1 }, extra)));
		const at = (type, x, z, button, extra) => { const r = $('map').getBoundingClientRect(); mouse($('map'), type, r.left + x * S.zoom, r.top + z * S.zoom, button, extra); };
		const change = (input, value) => { input.value = value; input.dispatchEvent(new Event('change', { bubbles: true })); };
		const shot = (name, cv) => { if (shots) out.push(`IMG ${name} ${cv.toDataURL('image/png')}`); };

		// ---- the file format ----
		const base = 'name = T\nsky = 000000\nfog = 20 30\nfacing = north\ntile .  height 0  top grass  spawn\n';
		const text = base + 'thing walker  picture stranger  size 0.8  ghost  face  move pace 3 0  speed 1.5  bob 0.1  link garden,wake   # a note\n' +
			'thing box  model table  move wander 2  spin 30\nplace walker  1.5 1.5\nplace box  2.5 2.5 90\nmap:\n.....\n.....\n.....\n.....\nend\n';
		const d = parseDream('t', text, picSet());
		ok('things: read with no warnings', d.warnings.length === 0, JSON.stringify(msgs(d)));
		const w = d.things[0];
		ok('things: picture, size, ghost, face, pace, speed, bob, links, note', w.pic === 'stranger' && w.size === 0.8 && w.ghost && w.face && w.move === 'pace' &&
			w.mx === 3 && w.mz === 0 && w.speed === 1.5 && w.bob === 0.1 && w.links.join() === 'garden,wake' && w.comment === '# a note', JSON.stringify(w));
		ok('things: a model thing, wander 2, spin', d.things[1].model === 'table' && d.things[1].move === 'wander' && d.things[1].range === 2 && d.things[1].spin === 30);
		ok('places: read', d.places.length === 2 && d.places[1].x === 2.5 && d.places[1].turn === 90, JSON.stringify(d.places));
		ok('things: written back byte for byte', serializeDream(d) === text);
		d.things[0].move = 'circle'; d.things[0].range = 1.5; d.things[0].dirty = true;
		const t2 = serializeDream(d).split('\n');
		ok('things: an edit rewrites only its line', t2[5] === 'thing walker  picture stranger  size 0.8  ghost  face  move circle 1.5  speed 1.5  bob 0.1  link garden,wake   # a note' &&
			t2.filter((l, i) => l !== text.split('\n')[i]).length === 1, t2[5]);
		d.places[0].x = 3; d.places[0].dirty = true;
		ok('places: a moved copy rewrites its line', serializeDream(d).split('\n')[7] === 'place walker  3 1.5');
		const g = parseDream('g', base + 'map:\n...\nend\n', picSet());
		g.things.push(Object.assign(JSON.parse(JSON.stringify(w)), { name: 'n1', line: -1, comment: '', counted: true }));
		g.places.push({ name: 'n1', x: 1, z: 0.5, turn: 0, comment: '', line: -1, dirty: true });
		const gt = serializeDream(g);
		ok('things: new ones go after the tiles, then their places', /tile \.[^\n]*\n\nthing n1 [^\n]*\nplace n1  1 0\.5\nmap:/.test(gt), gt);
		ok('things: what is written reads back the same', JSON.stringify(parseDream('g', gt, picSet()).things.map(k => [k.name, k.move, k.range])) === JSON.stringify([['n1', 'circle', 1.5]]));
		const bad = s => msgs(parseDream('b', base + s + '\nmap:\n...\nend\n', picSet()));
		ok('warn: no picture or model', bad('thing a  size 2').includes('thing "a" needs a picture, a model or a video'));
		// Clips (2026-12-09): the video word on tiles and things (romfs/video/fan.ijv, the placeholder clip).
		const vt = base + 'tile v  height 0  top grass  video fan  size 2\nthing tv  video fan  move pace 2 0\nplace tv  1.5 0.5\nmap:\n.v.\nend\n';
		const vd = parseDream('v', vt, picSet());
		ok('clips: a tile and a thing with a video read with no warnings', vd.warnings.length === 0 && vd.tiles[1].video === 'fan' && vd.things[0].video === 'fan', JSON.stringify(msgs(vd)));
		ok('clips: written back byte for byte', serializeDream(vd) === vt);
		vd.tiles[1].size = 3; vd.tiles[1].dirty = true;
		ok('clips: an edited tile keeps its video', serializeDream(vd).split('\n')[5] === 'tile v  height 0  top grass  video fan  size 3', serializeDream(vd).split('\n')[5]);
		ok('clips: a clip thing is 1 tile wide x size, shaped like the clip', DM.thingSize(vd.things[0]).w === 1 && Math.abs(DM.thingSize(vd.things[0]).h - 0.6) < 1e-6, JSON.stringify(DM.thingSize(vd.things[0])));
		ok('warn: a missing clip', bad('tile w  height 0  top grass  video nosuch').includes('no clip "nosuch" in video/'));
		ok('warn: a missing clip on a thing', bad('thing a  video nosuch').includes('no clip "nosuch" in video/'));
		ok('warn: video and model', bad('thing a  video fan  model table').includes('thing "a" has a video and a model; the video is left out'));
		ok('clips: the placeholder clip is known', S.videos.has('fan') && S.videos.get('fan').length > 1000);
		ok('warn: a missing picture', bad('thing a  picture nosuch').includes('no picture "nosuch"'));
		ok('warn: a missing model', bad('thing a  model nosuch\nplace a 1 0.5').includes('thing "a": no model "nosuch"'));
		ok('warn: a bad move', bad('thing a  picture eye  move hop 2').includes('move needs still, pace X Z, wander R, follow R, flee R, fly X Z or circle R'));
		ok('warn: pace 0 0', bad('thing a  picture eye  move pace 0 0').includes('pace needs X and Z, not both 0'));
		ok('warn: wander 0', bad('thing a  picture eye  move wander 0').includes('wander needs a distance above 0'));
		ok('warn: defined twice', bad('thing a  picture eye\nthing a  picture eye').includes('thing "a" is defined twice'));
		ok('warn: place of no thing', bad('place nobody 1 0.5').includes('no thing "nobody"'));
		ok('warn: place outside the map', bad('thing a  picture eye\nplace a 9 0.5').includes('place 9 0.5 is outside the map'));
		ok('warn: place without where', bad('thing a  picture eye\nplace a 1').includes("place needs a thing's name and where (X Z)"));
		ok('warn: picture and model', bad('thing a  picture eye  model table').includes('thing "a" has a picture and a model; the picture is left out'));
		const cd = parseDream('c', base + 'thing a  picture eye  link nowhere\nthing b  picture eye\nplace a 1 0.5\nmap:\n...\nend\n', picSet());
		const cp = checkDream(cd).map(p => p.msg);
		ok('problems: a thing leading to a missing dream', cp.some(m => /Thing "a" leads to "nowhere"/.test(m)), JSON.stringify(cp));
		ok('problems: a thing never placed', cp.some(m => /Thing "b" isn't placed anywhere/.test(m)));

		// ---- models.js ----
		const tableText = S.models.get('table').savedText;
		const tm = MD.parseModel('table', tableText, picSet());
		ok('model: the example table reads with no warnings', tm.warnings.length === 0 && tm.boxes.length === 5, JSON.stringify(tm.warnings));
		ok('model: written back byte for byte', MD.serializeModel(tm) === tableText);
		tm.boxes[0].size[1] = 3; tm.boxes[0].faces.top = 'stone'; tm.boxes[0].dirty = true;
		const tl = MD.serializeModel(tm).split(/\r?\n/), ol = tableText.split(/\r?\n/);
		ok('model: an edited box rewrites only its line', tl.filter((l, i) => l !== ol[i]).length === 1 && tl.includes('box -8 10 -8  16 3 16  all boards  top stone'), tl.join('|'));
		const e = MD.extent(tm);
		ok('model: its height and reach', Math.abs(e.height - 13 / 16) < 1e-6 && Math.abs(e.radius - Math.hypot(0.5, 0.5)) < 1e-6, JSON.stringify(e));
		const rb = MD.parseModel('r', 'box 0 0 0  16 16 16  rotate 0 90 0  all stone\n', picSet()).boxes[0];
		const c1 = MD.boxCorner(rb, 1);   // the east-north-bottom corner, a quarter turn about y (right-handed: east goes north) -> north-west
		ok('model: turning about y matches model.c', Math.abs(c1[0]) < 1e-6 && Math.abs(c1[1]) < 1e-6 && Math.abs(c1[2]) < 1e-6, JSON.stringify(c1));
		const mw = MD.parseModel('w', 'box 1 2\nbox 0 0 0 1 1 1 all nosuch wobble\nfrog\n', picSet()).warnings;
		ok('model: its warnings, as model.c words them', mw.includes('model w line 1: box needs a corner and a size (6 numbers)') && mw.includes('model w line 2: no picture "nosuch"') &&
			mw.includes('model w line 2: unknown word "wobble"') && mw.includes('model w line 3: unknown word "frog"'), JSON.stringify(mw));

		// ---- the Things panel and the map ----
		// On a copy of the garden without the things it may have (the user's own; the file isn't touched).
		const plain = ORIG.garden.split(/(?<=\n)/).filter(l => !/^(thing|place)\s/.test(l)).join('');
		S.dreams.set('garden', Object.assign(parseDream('garden', plain, picSet()), { mtime: S.dreams.get('garden').mtime }));
		DM.openDream('garden');
		const before = serializeDream(S.cur);
		$('modeThings').click();
		ok('things panel opens', $('thingsPane').style.display === '' && $('tilesPane').style.display === 'none');
		$('newThingBtn').click();
		const k = S.cur.things[S.cur.things.length - 1];
		ok('new thing made and picked', k && k.name === 'thing1' && S.thingSel === 'thing1' && k.pic === 'stranger', JSON.stringify(k));
		at('mousedown', 5.3, 9.6); at('mouseup', 5.3, 9.6);
		ok('a click on the map puts a copy there, on the half tile', S.cur.places.length === 1 && S.cur.places[0].x === 5.5 && S.cur.places[0].z === 9.5, JSON.stringify(S.cur.places));
		at('mousedown', 5.5, 9.5); at('mousemove', 7.6, 9.4); at('mouseup', 7.6, 9.4);
		ok('dragging a copy moves it', S.cur.places[0].x === 7.5 && S.cur.places[0].z === 9.5, JSON.stringify(S.cur.places[0]));
		const keyR = shift => window.dispatchEvent(new KeyboardEvent('keydown', { key: shift ? 'R' : 'r', shiftKey: shift, bubbles: true }));
		keyR(false); keyR(false);
		ok('R turns the picked copy 45 degrees (twice: 90)', S.cur.places[0].turn === 90 && /place thing1  7\.5 9\.5 90/.test(serializeDream(S.cur)), S.cur.places[0].turn);
		keyR(true);
		ok('Shift+R turns it back', S.cur.places[0].turn === 45 && S.tool !== 'rect', `${S.cur.places[0].turn} ${S.tool}`);
		S.cur.places[0].turn = 0; S.cur.places[0].dirty = true;
		change($('thingMove'), 'pace');
		ok('choosing back and forth writes move pace 3 0', /\nthing thing1  picture stranger  move pace 3 0\n/.test(serializeDream(S.cur)), serializeDream(S.cur).match(/thing thing1.*/)[0]);
		change($('thingSpeed'), '2');
		change($('thingName'), 'walker');
		ok('renaming a thing renames its copies', S.cur.places[0].name === 'walker' && /place walker  7\.5 9\.5/.test(serializeDream(S.cur)));
		const canvasPx = () => { const c = $('map').getContext('2d').getImageData(Math.round(7.5 * S.zoom), Math.round(9.5 * S.zoom) - 2, 1, 1).data; return [...c].join(); };
		ok('the copy is drawn on the map', canvasPx() !== '', canvasPx());
		at('mousedown', 7.5, 9.5, 2); at('mouseup', 7.5, 9.5, 2);
		ok('right-click takes the copy away', S.cur.places.length === 0);
		DM.undo();
		ok('undo brings it back', S.cur.places.length === 1);
		change($('thingLooks'), 'model');
		change($('thingModel'), 'table');
		ok('a thing can be a model', S.cur.things.find(x => x.name === 'walker').model === 'table');
		ok('the links page shows a thing\'s links', (() => { $('thingLink').value = 'pier'; $('thingLink').dispatchEvent(new Event('change')); return DM.graphData().edges.some(e => e.from === 'garden' && e.labels.some(l => l.thing === 'walker')); })());
		shot('map_things', $('map'));

		// ---- the 3DS view: the table walks, blocks you, and its link would fire ----
		DV.setOn(true);
		V.time = 1.0;
		DV.sync();
		const W = V.world;
		ok('view: the thing is there, with its model', W.things.length === 1 && W.models.has('table') && W.models.get('table').batches.length > 0);
		const th = W.things[0], x0 = th.x;
		for (let i = 0; i < 60; i++) DV.step(1 / 60);
		ok('view: it paces east (speed 2: two tiles in a second)', Math.abs(th.x - x0 - 2) < 0.1, th.x - x0);
		const wk = S.cur.things.find(x => x.name === 'walker');
		wk.move = 'still';
		Object.assign(S.cur.places[0], { x: 6.5, z: 9.5 });
		DV.sync();
		const th2 = V.world.things[0];
		DV.standAt(3, 9);
		V.player.yaw = Math.PI / 2;
		V.keys = new Set(['KeyW']);
		for (let i = 0; i < 120; i++) DV.step(1 / 60);
		V.keys = new Set();
		const stop = 6.5 + th2.foot[0] - 0.2;
		ok('view: the table stops you at its flat side (its outline, not a circle)', Math.abs(V.player.x - stop) < 0.02, `${V.player.x} vs ${stop}`);
		ok('view: touching it says where it would take you', /"walker" would take you to pier/.test(V.touched), V.touched);
		V.player.yaw = Math.PI / 2;
		DV.render(1.0);
		const cv = $('view3d'), g2 = document.createElement('canvas').getContext('2d');
		g2.canvas.width = cv.width; g2.canvas.height = cv.height; g2.drawImage(cv, 0, 0);
		const mid = g2.getImageData(cv.width / 2 - 10, cv.height / 2, 20, 30).data;
		let brown = 0;
		for (let i = 0; i < mid.length; i += 4) if (mid[i] > mid[i + 2] + 20 && mid[i + 1] > mid[i + 2]) brown++;
		ok('view: the table is drawn in front of you (boards)', brown > 100, brown);
		shot('view_table', cv);
		// The same thing as a clip: it plays in front of you (the placeholder fan, decoded as video.c does).
		change($('thingLooks'), 'video');
		change($('thingVideo'), 'fan');   // the test clip (the first in the list is whatever the user's is)
		ok('a thing can be a video clip', S.cur.things.find(x => x.name === 'walker').video === 'fan' && !!$('thingVideo'));
		DV.sync();
		DV.render(1.0);
		g2.drawImage(cv, 0, 0);
		const vmid = g2.getImageData(cv.width / 2 - 10, cv.height / 2 - 10, 20, 20).data;
		let notMagenta = 0;
		for (let i = 0; i < vmid.length; i += 4) if (!(vmid[i] > 200 && vmid[i + 2] > 200 && vmid[i + 1] < 60)) notMagenta++;
		ok('view: the clip is decoded and drawn (not the missing-picture magenta)', V.clips.has('@fan') && V.clips.get('@fan').frame > 0 && notMagenta === 400, JSON.stringify([notMagenta, [...V.clips.keys()]]));
		shot('view_clip', cv);
		change($('thingLooks'), 'model');
		change($('thingModel'), 'table');
		// Walking past it close to its side, and into its corner: you slide by instead of catching (the user, 2026-12-08).
		for (const [off, what] of [[0.72, 'along its side'], [0.6, 'into its corner'], [-0.6, 'into its other corner']]) {
			DV.standAt(3, 9);
			V.player.z = 9.5 + off; V.player.x = 4; V.player.yaw = Math.PI / 2;
			V.keys = new Set(['KeyW']);
			for (let i = 0; i < 150; i++) DV.step(1 / 60);
			V.keys = new Set();
			ok(`view: walking ${what} slides you past the table`, V.player.x > 7.5, `${V.player.x} ${V.player.z}`);
		}
		wk.ghost = true;
		ok('view: a ghost thing lets you through', (() => { V.keys = new Set(['KeyW']); for (let i = 0; i < 60; i++) DV.step(1 / 60); V.keys = new Set(); return V.player.x > 6.5; })(), V.player.x);
		// Follow: comes to you, stops short.
		DM.openDream('garden');
		S.cur.things.find(x => x.name === 'walker').move = 'follow';
		S.cur.things.find(x => x.name === 'walker').range = 5;
		S.cur.things.find(x => x.name === 'walker').ghost = false;
		DV.sync();
		DV.standAt(3, 9);
		const f = V.world.things[0];
		for (let i = 0; i < 240; i++) DV.step(1 / 60);
		const fd = Math.hypot(f.x - V.player.x, f.z - V.player.z);
		ok('view: a follower comes to you and stops just short', fd < f.r + 0.2 + 0.25 && fd > f.r + 0.2, fd);

		// ---- the model maker ----
		MM.open('table');
		DM.setView('models');
		ok('models tab opens with the table', $('modelLeft').style.display === '' && MM.state.name === 'table' && $('boxList').children.length === 5);
		await sleep(50);
		MM.draw();
		const C = MM.camera(), mv = $('modelView');
		ok('model maker: its view has a size', mv.width > 200 && mv.height > 150, `${mv.width}x${mv.height}`);
		const rc = mv.getBoundingClientRect();
		// Where a point of the model lands in the model maker's view.
		const proj = (Cm, p) => { const d = [p[0] - Cm.eye[0], p[1] - Cm.eye[1], p[2] - Cm.eye[2]], z = d[0] * Cm.f[0] + d[1] * Cm.f[1] + d[2] * Cm.f[2], t = Math.tan(22.5 * Math.PI / 180);
			return [((d[0] * Cm.r[0] + d[1] * Cm.r[1] + d[2] * Cm.r[2]) / (z * t * Cm.aspect) + 1) / 2 * Cm.w, (1 - (d[0] * Cm.u[0] + d[1] * Cm.u[1] + d[2] * Cm.u[2]) / (z * t)) / 2 * Cm.h]; };
		const top = proj(C, [0, 11, 0]);   // inside the table top
		MM.state.sel = 3;
		mouse(mv, 'mousedown', rc.left + top[0], rc.top + top[1]); mouse(mv, 'mouseup', rc.left + top[0], rc.top + top[1]);
		ok('model maker: clicking the table top picks that box', MM.state.sel === 0, MM.state.sel);
		$('addBoxBtn').click();
		const tbl = S.models.get('table');
		ok('model maker: a new box goes on top of the picked one', tbl.boxes.length === 6 && tbl.boxes[5].from[1] === 12, JSON.stringify(tbl.boxes[5]));
		change($('boxSizeY'), '4');
		ok('model maker: typing a size', tbl.boxes[5].size[1] === 4 && /\nbox -8 12 -8  16 4 16  all boards$/m.test(MD.serializeModel(tbl)), MD.serializeModel(tbl));
		MM.setTool('paint');
		MM.state.brush = 'stone';
		MM.draw();
		const C2 = MM.camera(), top2 = proj(C2, [0, 16, 0]);   // the middle of the new box's top
		const hit = MM.pick(MM.ray(C2, top2[0], top2[1]));
		ok('model maker: the ray finds the new box\'s top', hit && hit.i === 5 && hit.face === 'top', JSON.stringify(hit));
		mouse(mv, 'mousedown', rc.left + top2[0], rc.top + top2[1]);
		ok('model maker: painting a face', tbl.boxes[5].faces.top === 'stone' && tbl.boxes[5].faces.north === 'boards');
		ok('model maker: the Save button knows', !$('saveBtn').disabled);
		DM.undo();
		ok('model maker: undo', tbl.boxes[5].faces.top === 'boards');
		// Rotate: drag the y ring a quarter of the way round.
		MM.state.sel = 0;
		MM.setTool('rotate');
		MM.draw();
		const C3 = MM.camera(), ringY = MM.rings()[1], scr = i => proj(C3, ringY.pts[i]);
		ok('model maker: the rotate tool shows three rings round the box', MM.rings().length === 3);
		// (Grabbed at 45 degrees round: where the rings cross, the nearest one is taken.)
		mouse(mv, 'mousedown', rc.left + scr(8)[0], rc.top + scr(8)[1]);
		for (const i of [12, 16, 20, 24]) mouse(mv, 'mousemove', rc.left + scr(i)[0], rc.top + scr(i)[1]);
		mouse(mv, 'mouseup', rc.left + scr(24)[0], rc.top + scr(24)[1]);
		ok('model maker: dragging the y ring a quarter round turns the box 90 degrees', tbl.boxes[0].rot.join() === '0,90,0' &&
			/\nbox -8 10 -8  16 2 16  rotate 0 90 0  all boards/.test(MD.serializeModel(tbl)), tbl.boxes[0].rot.join());
		MM.draw();
		const C4 = MM.camera(), ringY2 = MM.rings()[1], scr2 = i => proj(C4, ringY2.pts[i]);
		mouse(mv, 'mousedown', rc.left + scr2(8)[0], rc.top + scr2(8)[1]);
		mouse(mv, 'mousemove', rc.left + scr2(9)[0], rc.top + scr2(9)[1], 0, { shiftKey: true });
		mouse(mv, 'mouseup', rc.left + scr2(9)[0], rc.top + scr2(9)[1]);
		ok('model maker: with Shift it turns in 1 degree steps', Math.abs(tbl.boxes[0].rot[1] - 95.625) < 0.6 && Number.isInteger(tbl.boxes[0].rot[1]), tbl.boxes[0].rot.join());
		DM.undo(); DM.undo();
		ok('model maker: undo turns it back', tbl.boxes[0].rot.join() === '0,0,0', tbl.boxes[0].rot.join());
		MM.setTool('move');
		MM.draw();
		shot('model_maker', mv);
		const icon = document.createElement('canvas'); icon.width = icon.height = 64;
		DM.drawModelIcon(icon.getContext('2d'), tbl, 0, 0, 64, 64);
		shot('model_icon', icon);
		void before;
	} catch (e) {
		out.push('ERROR ' + e.stack);
	}
	const pre = document.createElement('pre');
	pre.id = 'out';
	pre.textContent = out.join('\n');
	document.body.append(pre);
	document.title = 'done';
})();
