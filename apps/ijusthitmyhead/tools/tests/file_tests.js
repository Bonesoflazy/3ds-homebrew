// Headless checks for the Dream Maker. Results go into <pre id="out">; the title becomes "done".
(async () => {
	const out = [];
	const ok = (name, cond, info) => out.push((cond ? 'PASS ' : 'FAIL ') + name + (!cond && info ? '  :: ' + info : ''));
	try {
		while (document.title !== 'ready') await new Promise(r => setTimeout(r, 50));
		const { parseDream, serializeDream, checkDream, S } = DM;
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
			ok(`${f}: no warnings (as on the 3DS)`, d.warnings.length === 0, JSON.stringify(d.warnings));
			ok(`${f}: no problems in the editor`, checkDream(d).length === 0, JSON.stringify(checkDream(d)));
		}
		ok('pictures loaded', S.pics.size === 14, S.pics.size);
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
			ok('new setting goes after the last one', r.removed.length === 0 && r.added.length === 1 && s.includes('mood   = -4 -5\nedges  = fall\n'), JSON.stringify(r));
		}
		{   // e. a new tile kind
			const d = parseDream('pier', ORIG.pier, pics);
			d.tiles.push(Object.assign({}, d.tiles[0], { ch: 'x', line: -1, links: ['any'], object: 'flower', ghost: true, dirty: true }));
			d.grid[0][5] = 'x';
			const s = serializeDream(d), p = parseDream('pier', s, pics);
			ok('new tile line goes after the last tile', s.includes('link garden,hallway\ntile x  height 0  top boards  object flower  ghost  link any\n'), s);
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
		{   // j. rename pier -> pier_two, save, and check every file
			window.prompt = () => 'pier_two';
			DM.openDream('pier');
			DM.renameDream();
			await DM.saveAll();
			const g = F['romfs/dreams/garden.txt'], h = F['romfs/dreams/hallway.txt'];
			ok('rename: new file written', 'romfs/dreams/pier_two.txt' in F && F['romfs/dreams/pier_two.txt'] === ORIG.pier);
			ok('rename: old file removed', !('romfs/dreams/pier.txt' in F));
			const rg = diff(ORIG.garden, g), rh = diff(ORIG.hallway, h);
			ok('rename: garden link updated, one line', rg.added.length === 1 && rg.added[0].includes('link pier_two'), JSON.stringify(rg));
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
			ok('pier_two now links to garden_b', p.tiles.find(t => t.ch === 'S').links.join() === 'garden_b,hallway');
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
