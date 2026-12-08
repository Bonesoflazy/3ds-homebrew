// Crappy Crafty: start-up, the title screen, and the main loop of a world.
//
// Start-up loads everything that doesn't depend on the world (pictures, blocks, items, recipes, loot, sound), then
// the title screen (title.c) picks a world; play_world runs it until START, which saves it and goes back to the
// title (START there quits). Each frame: C3D_FrameBegin first (it waits for the GPU, so meshes can be swapped and
// freed safely), then the world's streaming and job results, looking, the 20-a-second ticks (movement, the clock,
// liquids, crops), breaking and placing, and drawing. A world autosaves every 2 minutes and on leaving it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "game.h"

#define AUTOSAVE_SECONDS 120.0f

static void fatal(const char* msg)
{
	consoleInit(GFX_BOTTOM, NULL);
	printf("\n  Crappy Crafty couldn't start:\n\n  %s\n\n  Press START to quit.\n", msg);
	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
	}
}

// Plays one world until START (or the system asks the app to close: then false).
static bool play_world(const char* name, u32 seed, char* err, size_t errlen)
{
	player_init();
	ents_clear();
	be_clear();
	map_reset();
	if (!world_init(name, seed ? seed : ((u32)osGetTime() ^ 0x5DEECE66u), err, errlen)) return false;
	save_start();
	worker_start();
	C3D_FrameRate(settings.frame_rate);
	if (!player.spawned) player_spawn();

	bool running = true;
	u64 last = osGetTime();
	float tick_acc = 0, save_timer = 0;
	while ((running = aptMainLoop())) {
		in_scan();
		if (in_down() & KEY_START) break;
		u64 now = osGetTime();
		float dt = (now - last) / 1000.0f;
		last = now;
		if (dt > 0.25f) dt = 0.25f;

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		in_frame_start();
		world_update((float)player.x, (float)player.z);
		map_update();
		ui_update();
		player_input(dt);
		tick_acc += dt;
		int ticks = 0;
		while (tick_acc >= 1.0f / TICKS_PER_SEC && ticks < 5) {
			player_tick();
			if (world_ready_at((int)floor(player.x), (int)floor(player.z))) {
				ents_tick();
				be_tick();
				fluid_tick();
				farm_tick();
				world.time++;
			}
			tick_acc -= 1.0f / TICKS_PER_SEC;
			ticks++;
		}
		if (ticks == 5) tick_acc = 0;
		player_actions(dt);
		audio_update(dt, player.spawned && !player.dead && world_ready_at((int)floor(player.x), (int)floor(player.z)));

		float slider = osGet3DSliderState();
		float iod = slider / 3.0f;
		render_frame(tick_acc * TICKS_PER_SEC, iod);
		hud_prepare_2d();
		hud_draw_top(top_left, 0);
		if (iod > 0) hud_draw_top(top_right, 0);
		hud_draw_bottom(C3D_GetProcessingTime(), C3D_GetDrawingTime());
		C3D_FrameEnd(0);

		save_timer += dt;
		if (save_timer >= AUTOSAVE_SECONDS) { save_timer = 0; world_save_all(); hud_message("World saved"); }
	}

	ui_close();                    // what's in the hand and the crafting grid goes back into the inventory first
	player.sleep = 0;
	world_shutdown();
	return running;
}

int main(int argc, char* argv[])
{
	(void)argc; (void)argv;
	romfsInit();
	gfxInitDefault();
	gfxSet3D(true);
	osSetSpeedupEnable(true);              // New 3DS: the faster clock and cache
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 4);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 2);
	C2D_Prepare();

	char err[160] = "";
	settings_load();
	in_init();
	bool ok = render_init(err, sizeof(err)) && blocks_init(err, sizeof(err)) && items_init(err, sizeof(err)) &&
	          recipes_init(err, sizeof(err)) && loot_init(err, sizeof(err));
	srand((unsigned)osGetTime());
	if (!ok) {
		C2D_Fini(); C3D_Fini(); gfxExit();
		gfxInitDefault();
		fatal(err);
		gfxExit(); romfsExit();
		return 0;
	}
	hud_init();
	map_init();
	audio_init();
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/crappycrafty", 0777);
	mkdir("sdmc:/3ds/crappycrafty/worlds", 0777);

	// The title screen, then a world, until the title screen quits. A test script skips the title (unless it
	// asks for it) and plays settings.txt's world.
	char name[32];
	snprintf(name, sizeof(name), "%s", settings.world);
	bool first = true;
	err[0] = '\0';
	for (;;) {
		u32 seed = 0;
		bool play = (first && in_autotest() && !in_title_test()) || title_run(name, sizeof(name), &seed);
		first = false;
		if (!play || !play_world(name, seed, err, sizeof(err))) break;
	}

	audio_exit();
	map_exit();
	hud_exit();
	bool autotest = in_autotest();
	render_exit();
	in_exit();
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	if (err[0]) {                          // a world couldn't start (out of memory)
		gfxInitDefault();
		fatal(err);
		gfxExit();
	}
	romfsExit();
	// A test script has ended: stay alive (the PC side closes the emulator), because an app that exits makes
	// Azahar bring its window back to the front, over whatever the user is doing.
	if (autotest) for (;;) svcSleepThread(1000000000LL);
	return 0;
}
