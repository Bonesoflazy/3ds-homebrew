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
		ok('height field', t.height === 1.5 && /tile a  height 1.5  top boards  ceiling 2 plaster  object lamp  size 0.5 +# little lamps/.test(serializeDream(S.cur)),
			serializeDream(S.cur).split('\n').filter(l => l.startsWith('tile a')).join());
		change($('chEdit'), 'Q');
		ok('changing the letter renames the map cells', S.cur.tiles.some(t => t.ch === 'Q') && count('a') === 0 && count('Q') === lamps && lamps > 0, count('Q'));
		const sel = [...$('tileEditor').querySelectorAll('select')].pop();
		change(sel, 'garden');
		t = S.cur.tiles.find(t => t.ch === 'Q');
		ok('adding a destination', t.links.join() === 'garden');
		const spawnBox = [...$('tileEditor').querySelectorAll('input[type=checkbox]')].pop();
		spawnBox.checked = true; spawnBox.dispatchEvent(new Event('change'));
		ok('"you arrive here" moves to this tile kind', S.cur.tiles.filter(t => t.spawn).map(t => t.ch).join() === 'Q');
		const probs = $('problems').textContent;
		ok('no problems after those edits', probs.startsWith('None'), probs);
		while (S.cur.undo.length) $('undoBtn').click();
		ok('undo tile edits', serializeDream(S.cur) === orig);

		// Settings.
		change([...$('settings').querySelectorAll('input')].find(i => i.value === '120A14'), '204060');
		ok('sky text field', S.cur.set.sky === '204060' && serializeDream(S.cur).includes('sky    = 204060'));
		const mc = $('moodChart'), r = mc.getBoundingClientRect();
		mouse(mc, 'mousedown', r.left + r.width / 2 + 40, r.top + r.height / 2 - 40); mouse(mc, 'mouseup', 0, 0);
		ok('mood chart click', S.cur.set.mood[0] > 0 && S.cur.set.mood[1] > 0, S.cur.set.mood.join());
		while (S.cur.undo.length) $('undoBtn').click();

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
	} catch (e) {
		out.push('ERROR ' + e.stack);
	}
	const pre = document.createElement('pre');
	pre.id = 'out';
	pre.textContent = out.join('\n');
	document.body.append(pre);
	document.title = 'done';
})();
