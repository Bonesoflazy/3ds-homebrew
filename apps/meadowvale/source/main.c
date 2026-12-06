// Meadowvale - farm in a little colony on Earth's Moon and win over the locals.
//
//   title.c  main menu (world slots: play / delete)
//   play.c   gameplay (movement, NPCs, dialogue, world clock, pause menu, autosave)
//   gfx.c    sprite sheets, text, tiles, day/night lighting
//   save.c   save files on the SD card
//   map.c    the tile map + signs        npcs.c  villagers, shops, reputation tiers
//   content.c  romfs/*.txt (dialogue, items, gifts, tuning)   forage.c / fishing.c / farm.c / home.c
#include <stdio.h>
#include <stdlib.h>
#include "game.h"

typedef enum { STATE_TITLE, STATE_PLAY } State;

static void fatal(const char* msg)
{
	consoleInit(GFX_TOP, NULL);
	printf("\x1b[2;2HMeadowvale failed to start:\n\n  %s\n\n  Press START to exit.", msg);
	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
	}
}

int main(int argc, char* argv[])
{
	romfsInit();
	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	C3D_RenderTarget* top    = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	srand(osGetTime());
	hidSetRepeatParameters(24, 4);   // held buttons repeat after 0.4 s, then 15 times a second (sell amounts)

	if (!gfx_load()) {
		gfx_free();
		C2D_Fini(); C3D_Fini();
		fatal("Could not load romfs:/gfx/*.t3x");
		gfxExit(); romfsExit();
		return 0;
	}

	content_load();   // romfs/*.txt: dialogue, items, gifts, tuning

	State state = STATE_TITLE;
	title_enter();

	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();
		bool quit = false;

		if (state == STATE_TITLE) {
			int slot = 0;
			TitleResult r = title_update(down, &slot);
			if (r == TITLE_QUIT) quit = true;
			if (r == TITLE_PLAY) {
				static SaveData s;   // ~34 KB: keep it off the stack
				if (!save_load(slot, &s)) { save_new(&s); save_write(slot, &s); }   // new world
				play_start(slot, &s);
				state = STATE_PLAY;
			}
		} else {
			PlayResult r = play_update(down, held);
			if (r == PLAY_QUIT) quit = true;
			if (r == PLAY_TO_TITLE) { title_enter(); state = STATE_TITLE; }
		}
		if (quit) break;

		gfx_begin_frame();
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C2D_TargetClear(top, C2D_Color32(20, 24, 20, 255));
		C2D_SceneBegin(top);
		if (state == STATE_TITLE) title_draw_top(); else play_draw_top();
		C2D_TargetClear(bottom, COL_BOTTOM);
		C2D_SceneBegin(bottom);
		if (state == STATE_TITLE) title_draw_bottom(); else play_draw_bottom();
		C3D_FrameEnd(0);
	}

	// Closed from the HOME Menu (or quit) mid-game: don't lose progress
	if (state == STATE_PLAY) play_save_now();
	save_shutdown();

	gfx_free();
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	romfsExit();
	return 0;
}
