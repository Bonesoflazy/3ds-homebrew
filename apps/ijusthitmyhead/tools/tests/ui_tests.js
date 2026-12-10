// Drives the Dream Maker's page with mouse and input events. Results go into <pre id="out">; the title becomes "done".
(async () => {
	const out = [];
	const ok = (name, cond, info) => out.push((cond ? 'PASS ' : 'FAIL ') + name + (!cond && info !== undefined ? '  :: ' + info : ''));
	const sleep = ms => new Promise(r => setTimeout(r, ms));
	try {
		while (document.title !== 'ready') await sleep(50);
		const { S, serializeDream } = DM;
		const alerts = [];
		window.alert = m => alerts.push(m);
		window.confirm = () => true;
		const $ = id => document.getElementById(id);
		const count = ch => S.cur.grid.flat().filter(c => c === ch).length;
		const mouse = (target, type, x, y, button = 0) => target.dispatchEvent(new MouseEvent(type, { bubbles: true, clientX: x, clientY: y, button, buttons: type === 'mouseup' ? 0 : 1 }));
		const cell = (type, cx, cz, button) => { const r = $('map').getBoundingClientRect(); mouse($('map'), type, r.left + (cx + 0.5) * S.zoom, r.top + (cz + 0.5) * S.zoom, button); };
		const clickTile = ch => [...document.querySelectorAll('#palette .tile')].find(t => t.querySelector('.ch').textContent === ch).click();
		const change = (input, value) => { input.value = value; input.dispatchEvent(new Event('change', { bubbles: true })); };

		DM.openDream('hallway');
		const orig = serializeDream(S.cur);

		clickTile('c');
		ok('palette click picks brush and opens the editor', S.brush === 'c' && S.sel === 'c' && $('tileEditor').textContent.includes("Tile kind 'c'"));

		cell('mousedown', 2, 1); cell('mousemove', 3, 1); cell('mousemove', 5, 1); cell('mouseup', 5, 1);
		ok('brush drag paints a line', S.cur.grid[1].slice(2, 6).join('') === 'cccc', S.cur.grid[1].join(''));
		ok('one undo step per stroke', S.cur.undo.length === 1, S.cur.undo.length);
		ok('Save button lights up', !$('saveBtn').disabled && $('saveState').textContent === 'unsaved changes');
		$('undoBtn').click();
		ok('undo button restores', serializeDream(S.cur) === orig && $('saveBtn').disabled);

		document.querySelector('[data-tool=rect]').click();
		clickTile('#');
		cell('mousedown', 2, 2); cell('mousemove', 4, 4); cell('mouseup', 4, 4);
		ok('rectangle fills 3x3', [2, 3, 4].every(z => S.cur.grid[z].slice(2, 5).join('') === '###'));

		document.querySelector('[data-tool=fill]').click();
		clickTile('c');
		cell('mousedown', 3, 10); cell('mouseup', 3, 10);
		ok('flood fill replaces the connected floor', count('=') < 10 && count('c') > 50, `= ${count('=')}, c ${count('c')}`);

		document.querySelector('[data-tool=brush]').click();
		cell('mousedown', 0, 0, 2); cell('mouseup', 0, 0, 2);
		ok('right-click picks up a tile', S.brush === '#' && S.sel === '#');

		while (S.cur.undo.length) $('undoBtn').click();
		ok('undo all the way back', serializeDream(S.cur) === orig);

		// The tile editor.
		clickTile('a');
		const lamps = count('a');
		change($('tileEditor').querySelector('input[type=number]'), '1.5');
		let t = S.cur.tiles.find(t => t.ch === 'a');
		ok('height field', t.height === 1.5 && /tile a  height 1.5  top boards  ceiling 2 plaster  object lamp  size 0.5  object_frames lamp,lamp,lamp_dim,lamp,lamp_dim  fps 8  glow 12 +# little lamps/.test(serializeDream(S.cur)),
			serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile a')).join());
		change($('chEdit'), 'Q');
		ok('changing the letter renames the map cells', S.cur.tiles.some(t => t.ch === 'Q') && count('a') === 0 && count('Q') === lamps && lamps > 0, count('Q'));
		const sel = [...$('tileEditor').querySelectorAll('select')].pop();
		change(sel, 'garden');
		t = S.cur.tiles.find(t => t.ch === 'Q');
		ok('adding a destination', t.links.join() === 'garden');
		const box = text => [...$('tileEditor').querySelectorAll('label')].find(l => l.textContent.includes(text)).querySelector('input');
		const spawnBox = box('you arrive here');
		spawnBox.checked = true; spawnBox.dispatchEvent(new Event('change'));
		ok('"you arrive here" moves to this tile kind', S.cur.tiles.filter(t => t.spawn).map(t => t.ch).join() === 'Q');
		const startBox = box('a night starts here');
		startBox.checked = true; startBox.dispatchEvent(new Event('change'));
		ok('"a night starts here" sets start, spawn kept', S.cur.tiles.filter(t => t.start).map(t => t.ch).join() === 'Q' &&
			S.cur.tiles.find(t => t.ch === 'Q').spawn && /tile Q .*spawn  start/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile Q')).join());
		const probs = $('problems').textContent;
		ok('no problems after those edits', probs.startsWith('None'), probs);
		while (S.cur.undo.length) $('undoBtn').click();
		ok('undo tile edits', serializeDream(S.cur) === orig);

		// Moving pictures, captions and strange objects.
		clickTile('=');
		change($('moveMode'), 'scroll');
		t = S.cur.tiles.find(t => t.ch === '=');
		ok('"slides along" sets scroll', t.scroll && t.scroll.join() === '0.1,0' && /tile = .*scroll 0\.1 0/.test(serializeDream(S.cur)));
		change($('moveMode'), 'frames');
		ok('"takes turns" swaps scroll for frames', !t.scroll && t.frames.length === 1);
		t.frames.push('lamp'); t.dirty = true; DM.refreshAll();
		ok('a frame of the wrong size is a problem', $('problems').textContent.includes('same size as the top picture'), $('problems').textContent);
		change($('capEdit'), 'the floor # remembers');
		ok('caption added after its tile line', /\ntile = [^\n]*\ncaption = the floor  remembers\n/.test(serializeDream(S.cur)) || /\ntile = [^\n]*\ncaption = the floor remembers\n/.test(serializeDream(S.cur)),
			serializeDream(S.cur).split('\n').filter(l => l.startsWith('caption')).join());
		change($('capRange'), '4');
		ok('"Seen within" sets caption_range', /tile = .*caption_range 4/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile =')).join());
		change($('chatEdit'), 'First page | still first\n\nSecond # page');
		ok('chat box: one page per line, | and # removed', /\ncaption = [^\n]*\nchat = First page  still first \| Second  page\n/.test(serializeDream(S.cur)),
			serializeDream(S.cur).split('\n').filter(l => l.startsWith('chat')).join());
		change($('chatName'), 'Old  Woman');
		change($('chatRange'), '3');
		$('chatAuto').click();
		ok('chat name, range and auto', /tile = .*chat_range 3  chat_auto  chat_name Old_Woman/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile =')).join());
		change($('chEdit'), 'W');
		ok('the caption follows a new letter', /\ncaption W the floor/.test(serializeDream(S.cur)) && !/\ncaption =/.test(serializeDream(S.cur)));
		ok('so does the chat', /\nchat W First/.test(serializeDream(S.cur)) && !/\nchat =/.test(serializeDream(S.cur)));
		while (S.cur.undo.length) $('undoBtn').click();
		clickTile('a');
		change($('tileEditor').querySelector('[data-key=bob]'), '0.2');
		ok('bob field', /tile a .*object_frames lamp,lamp,lamp_dim,lamp,lamp_dim  bob 0\.2  fps 8/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile a')).join());
		clickTile('#');
		change($('tileEditor').querySelector('[data-key=wall_bob]'), '0.3');
		change($('wallFadeAmt'), '1');
		change($('wallFadeTime'), '2');
		ok('tile bob and fade fields', /tile # .*wall_bob 0\.3  wall_fade 1 2/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile #')).join());
		change($('wallFadeAmt'), '0');
		ok('fade 0 takes wall_fade off', !/tile # .*wall_fade/.test(serializeDream(S.cur)) && /tile # .*wall_bob 0\.3/.test(serializeDream(S.cur)));
		clickTile('c');
		change($('glowEdit'), '9');
		ok('glow field', /tile c .*glow 9/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile c')).join());
		change($('darknessEdit'), '0.4');
		ok('darkness field adds the setting', /\ndarkness = 0\.4\n/.test(serializeDream(S.cur)));
		change($('darknessEdit'), '0');
		ok('darkness 0 removes it again', !/\ndarkness/.test(serializeDream(S.cur)));
		change($('musicPick'), 'music_box');
		ok('music picker adds the setting', /\nmusic += music_box\n/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('music')).join());
		change($('musicVol'), '0.5');
		change($('ambientPick'), 'pier_water');   // not the hallway's own (the user gave it hallway_hum)
		ok('music volume and ambient', /\nmusic += music_box 0\.5\n/.test(serializeDream(S.cur)) && /\nambient += pier_water( [0-9.]+)?\n/.test(serializeDream(S.cur)),
			serializeDream(S.cur).split('\n').filter(l => /^(music|ambient)/.test(l)).join(' | '));
		change($('musicPick'), '');
		ok('music none removes its line', !/\nmusic/.test(serializeDream(S.cur)) && /\nambient/.test(serializeDream(S.cur)));
		change($('stepsAdd'), 'wood1');
		change($('stepsAdd'), 'wood2');
		ok('footsteps added from the list', /tile c .*steps wood1,wood2/.test(serializeDream(S.cur)), serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile c')).join());
		ok('the hint says what the floor would give', $('tileEditor').textContent.includes('Its own footsteps'));
		change($('stepsEdit'), '');
		ok('emptying footsteps goes back to the floor', !/tile c .*steps/.test(serializeDream(S.cur)) && $('tileEditor').textContent.includes('By its floor picture'));
		change($('breatheAmt'), '0');
		ok('breathe 0 removes the line', !/^breathe/m.test(serializeDream(S.cur)));
		while (S.cur.undo.length) $('undoBtn').click();
		ok('undo back to the file again', serializeDream(S.cur) === orig);

		// Settings.
		change([...$('settings').querySelectorAll('input')].find(i => i.value === '120A14'), '204060');
		ok('sky text field', S.cur.set.sky === '204060' && serializeDream(S.cur).includes('sky    = 204060'));
		const mc = $('moodChart'), r = mc.getBoundingClientRect();
		mouse(mc, 'mousedown', r.left + r.width / 2 + 40, r.top + r.height / 2 - 40); mouse(mc, 'mouseup', 0, 0);
		ok('mood chart click', S.cur.set.mood[0] > 0 && S.cur.set.mood[1] > 0, S.cur.set.mood.join());
		while (S.cur.undo.length) $('undoBtn').click();

		// Middle-button drag moves the map view and paints nothing.
		{
			const wrap = $('mapWrap'), z0 = S.zoom, before = serializeDream(S.cur);
			DM.setZoom(48);
			wrap.scrollLeft = 0; wrap.scrollTop = 0;
			const r = $('map').getBoundingClientRect(), x = r.left + 40, y = r.top + 40;
			mouse($('map'), 'mousedown', x, y, 1);
			mouse(window, 'mousemove', x - 60, y - 50, 1);
			mouse(window, 'mouseup', x - 60, y - 50, 1);
			ok('middle drag pans the map', wrap.scrollLeft === Math.min(60, wrap.scrollWidth - wrap.clientWidth) && wrap.scrollTop === Math.min(50, wrap.scrollHeight - wrap.clientHeight) && wrap.scrollTop > 0 && serializeDream(S.cur) === before && !S.cur.undo.length,
				`${wrap.scrollLeft},${wrap.scrollTop} undo ${S.cur.undo.length}`);
			DM.setZoom(z0);
		}

		// New tile kind, then the map size.
		$('newTileBtn').click();
		ok('new tile kind', S.cur.tiles.length === 9 && S.sel && S.brush === S.sel);
		document.querySelector('[data-resize="right+"]').click();
		ok('add a column', S.cur.w === 10);
		while (S.cur.undo.length) $('undoBtn').click();
		ok('undo back to the file', serializeDream(S.cur) === orig);

		// The links page: clicking a dream opens it.
		$('tabGraph').click();
		await sleep(50);
		const pier = S.graphHits.nodes.find(n => n.id === 'pier');
		const gr = $('graph').getBoundingClientRect();
		mouse($('graph'), 'mousedown', gr.left + pier.x, gr.top + pier.y); mouse($('graph'), 'mouseup', gr.left + pier.x, gr.top + pier.y);
		ok('clicking a dream on the links page opens it', S.cur.file === 'pier' && S.view === 'map');
		$('tabGraph').click();
		await sleep(50);
		const lab = S.graphHits.labels.find(l => l.from === 'garden' && l.ch === 'T');
		mouse($('graph'), 'mousedown', gr.left + lab.x + 5, gr.top + lab.y + 5); mouse($('graph'), 'mouseup', 0, 0);
		ok('clicking an arrow label opens that tile', S.cur.file === 'garden' && S.sel === 'T' && S.view === 'map');
		// Middle-drag moves the whole graph; a click then finds the box where it was drawn.
		$('tabGraph').click();
		await sleep(50);
		const before = { ...S.gpan };
		mouse($('graph'), 'mousedown', gr.left + 30, gr.top + 30, 1); mouse($('graph'), 'mousemove', gr.left + 110, gr.top + 70, 1);
		mouse($('graph'), 'mouseup', gr.left + 110, gr.top + 70, 1);
		ok('middle-drag moves the links page', S.gpan.x === before.x + 80 && S.gpan.y === before.y + 40 && S.view === 'graph');
		const pier2 = S.graphHits.nodes.find(n => n.id === 'pier');
		mouse($('graph'), 'mousedown', gr.left + pier2.x + S.gpan.x, gr.top + pier2.y + S.gpan.y);
		mouse($('graph'), 'mouseup', gr.left + pier2.x + S.gpan.x, gr.top + pier2.y + S.gpan.y);
		ok('after moving it, clicking a dream still opens it', S.cur.file === 'pier' && S.view === 'map');
		S.gpan = before; localStorage.setItem('ijhh-dm-graph-pan', JSON.stringify(before));
		DM.openDream('garden'); S.sel = S.brush = 'T';

		// Adding a picture from the PC: the name is cleaned up, the PNG is copied in, and the tile can use it at once.
		const pc = document.createElement('canvas');
		pc.width = 32; pc.height = 64;
		const pg = pc.getContext('2d'); pg.fillStyle = '#c04080'; pg.fillRect(0, 0, 32, 64);
		const blob = await new Promise(r => pc.toBlob(r, 'image/png'));
		window.prompt = (q, suggestion) => suggestion;
		const name = await DM.importPicture(new File([blob], 'My Tall Wall!.png', { type: 'image/png' }), 'textures');
		ok('import: name cleaned up', name === 'my_tall_wall', name);
		ok('import: copied into gfx/textures', /^data:image\/png/.test(window.DM_FILES['gfx/textures/my_tall_wall.png'] || ''));
		ok('import: usable right away', S.pics.get('my_tall_wall') && S.pics.get('my_tall_wall').h === 64);
		let asks = 0;
		window.prompt = (q, suggestion) => (asks++ ? null : suggestion);   // the second ask means it was refused
		const name2 = await DM.importPicture(new File([blob], 'grass.png', { type: 'image/png' }), 'objects');
		ok('import: a name used in the other folder is refused', name2 === null && asks === 2 && !('gfx/objects/grass.png' in window.DM_FILES) &&
			alerts.some(a => a.includes('already a picture called "grass"')), alerts.join(' | '));
		S.pics.set('bad name', { w: 32, h: 32, folder: 'textures' });
		ok('a picture name with a space is flagged', DM.globalProblems().some(p => p.bad && p.msg.includes('breaks the build')));
		S.pics.delete('bad name');
		ok('no picture problems otherwise', !DM.globalProblems().length, JSON.stringify(DM.globalProblems()));

		// Adding a sound from the PC: whatever the browser can read becomes a 16-bit WAV in romfs/audio (steps: 22 kHz mono).
		const rate = 44100, nf = rate / 20, wb = new DataView(new ArrayBuffer(44 + nf * 4));   // 50 ms: headless Chrome decodes it in time
		[[0, 'RIFF'], [8, 'WAVE'], [12, 'fmt '], [36, 'data']].forEach(([o, s]) => { for (let i = 0; i < 4; i++) wb.setUint8(o + i, s.charCodeAt(i)); });
		wb.setUint32(4, 36 + nf * 4, true); wb.setUint32(16, 16, true); wb.setUint16(20, 1, true); wb.setUint16(22, 2, true);
		wb.setUint32(24, rate, true); wb.setUint32(28, rate * 4, true); wb.setUint16(32, 4, true); wb.setUint16(34, 16, true); wb.setUint32(40, nf * 4, true);
		for (let i = 0; i < nf; i++) { const v = Math.round(Math.sin(i / 10) * 8000); wb.setInt16(44 + i * 4, v, true); wb.setInt16(46 + i * 4, v, true); }
		window.prompt = (q, suggestion) => suggestion;
		const sn = await DM.importSound(new File([wb.buffer], 'My Step!.wav', { type: 'audio/wav' }), 'steps');
		ok('sound import: name cleaned up', sn === 'my_step', String(sn) + ' ' + alerts.join(' | '));
		const wurl = window.DM_FILES['romfs/audio/steps/my_step.wav'] || '';
		const wbytes = wurl.includes(',') ? Uint8Array.from(atob(wurl.split(',')[1]), c => c.charCodeAt(0)) : new Uint8Array(44), hv = new DataView(wbytes.buffer);
		ok('sound import: a 22050 Hz mono 16-bit WAV, 50 ms long', String.fromCharCode(...wbytes.slice(0, 4)) === 'RIFF' && hv.getUint16(22, true) === 1 &&
			hv.getUint32(24, true) === 22050 && hv.getUint16(34, true) === 16 && Math.abs(hv.getUint32(40, true) - 2205) < 20,
			[hv.getUint16(22, true), hv.getUint32(24, true), hv.getUint32(40, true)].join());
		ok('sound import: usable right away', DM.S.sounds.steps.has('my_step'));
		// Music and ambient: Ogg Vorbis is copied as it is; anything else goes in as a WAV only if you agree.
		const oggBytes = Uint8Array.from(atob(window.TEST_OGG), c => c.charCodeAt(0));
		const on = await DM.importSound(new File([oggBytes], 'Tiny Loop.ogg', { type: 'audio/ogg' }), 'ambient');
		const oggUrl = window.DM_FILES['romfs/audio/ambient/tiny_loop.ogg'] || '';
		ok('ogg import: copied as it is', on === 'tiny_loop' && atob(oggUrl.split(',')[1] || '').length === oggBytes.length && DM.S.sounds.ambient.get('tiny_loop') === 'ogg', String(on) + ' ' + alerts.join(' | '));
		window.confirm = () => false;
		const refused = await DM.importSound(new File([wb.buffer], 'song.wav', { type: 'audio/wav' }), 'music');
		window.confirm = () => true;
		ok('a non-Ogg song needs a yes to go in as a WAV', refused === null && !('romfs/audio/music/song.wav' in window.DM_FILES));
		const fakeOpus = new Uint8Array(64); fakeOpus.set([79, 103, 103, 83]); 'OpusHead'.split('').forEach((c, i) => { fakeOpus[28 + i] = c.charCodeAt(0); });
		ok('Ogg Opus is refused', await DM.importSound(new File([fakeOpus], 'x.opus.ogg'), 'music') === null && alerts.some(a => a.includes('Opus')));

		// Ctrl+S while still typing in a box saves what was typed (the box's change event hadn't fired yet).
		DM.openDream('hallway');
		clickTile('c');
		const capBox = $('capEdit');
		capBox.focus();
		capBox.value = 'sit down';
		window.dispatchEvent(new KeyboardEvent('keydown', { key: 's', ctrlKey: true, bubbles: true }));
		await sleep(300);
		ok('Ctrl+S while typing keeps the typed caption', /\ncaption c sit down\n/.test(window.DM_FILES['romfs/dreams/hallway.txt'] || ''),
			(window.DM_FILES['romfs/dreams/hallway.txt'] || '').split('\n').filter(l => l.startsWith('caption')).join() || 'no caption line');

		// Dismissing a yellow problem: an "ignore" line in the dream, undoable, and it can be brought back.
		DM.openDream('pier');
		const pierText = serializeDream(S.cur);
		for (const t of S.cur.tiles.filter(t => !t.spawn).slice(0, 2)) { t.spawn = true; t.dirty = true; }
		DM.refreshAll();
		const twoSpawns = 'Several tile kinds say "you arrive here"';
		const dismissBtn = [...document.querySelectorAll('#problems li')].find(li => li.textContent.includes(twoSpawns)).querySelector('button.dismiss');
		ok('a yellow problem has a dismiss button', !!dismissBtn);
		const redHasNone = [...document.querySelectorAll('#problems li.bad')].every(li => !li.querySelector('button'));
		ok('red problems have none', redHasNone);
		dismissBtn.click();
		const pierNow = serializeDream(S.cur);
		ok('dismissing hides it and counts it', !$('problems').textContent.includes(twoSpawns) && $('problems').textContent.includes('1 dismissed'), $('problems').textContent);
		ok('it is saved as an ignore line', /\nignore Several tile kinds say "you arrive here"; only the last one, '.', counts\n/.test(pierNow),
			pierNow.split('\n').filter(l => l.startsWith('ignore')).join() || 'no ignore line');
		const reread = DM.checkDream(DM.parseDream('pier', pierNow, null));
		ok('the ignore line reads back as dismissed', reread.some(p => p.msg.includes(twoSpawns) && p.dismissed), JSON.stringify(reread));
		ok('it doesn\'t count in the dream list', !$('dreamSelect').selectedOptions[0].textContent.includes('problem'), $('dreamSelect').selectedOptions[0].textContent);
		$('undoBtn').click();
		ok('undo brings it back', $('problems').textContent.includes(twoSpawns) && !/\nignore /.test(serializeDream(S.cur)));
		$('redoBtn').click();
		[...document.querySelectorAll('#problems li')].find(li => li.textContent.includes('1 dismissed')).click();
		const back = [...document.querySelectorAll('#problems li.dismissed')].find(li => li.textContent.includes(twoSpawns));
		ok('"show them" lists the dismissed ones', !!back);
		back.querySelector('button.dismiss').click();
		ok('bringing it back removes the ignore line', $('problems').textContent.includes(twoSpawns) && !/\nignore /.test(serializeDream(S.cur)));
		ok('pier otherwise unchanged by the test so far', serializeDream(DM.parseDream('pier', pierText, null)) === pierText);
	} catch (e) {
		out.push('ERROR ' + e.stack);
	}
	const pre = document.createElement('pre');
	pre.id = 'out';
	pre.textContent = out.join('\n');
	document.body.append(pre);
	document.title = 'done';
})();
