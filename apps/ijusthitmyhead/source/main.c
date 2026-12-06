// I Just Hit My Head - wander strange places in first person.
// See game.h for the source map.
//
// Each night: fade in from black into a dream picked by your recent moods, wander and link between dreams until the
// day runs out (fade to black) or you fall out of a dream (fade to white), then wake up to the chart. A sleeps again.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#define FADE_OUT_TIME 0.9f    // seconds to fade into the next dream's sky colour
#define FADE_IN_TIME  1.1f
#define SLEEP_IN_TIME 2.0f    // fading in from black at the start of a night
#define DAY_OUT_TIME  3.0f    // the dream dissolving to black when the day runs out
#define FALL_OUT_TIME 1.0f    // jolting awake (to white) after falling
#define FALL_DEPTH    1.5f    // how far below the dream's lowest floor you fall before waking
#define LINK_COOLDOWN 1.0f    // after arriving, touching things does nothing for this long

typedef enum { PHASE_WALK, PHASE_LINK_OUT, PHASE_FADE_IN, PHASE_DAY_END, PHASE_WAKE } Phase;

static Dream  s_dreams[2];   // the current dream and the one being linked to (big, so not on the stack)
static int    s_cur;
static Player s_player;
static char   s_all[MAX_DREAMS][NAME_LEN];
static int    s_numAll;

static void fatal(const char* msg)
{
	gfxSet3D(false);
	consoleInit(GFX_TOP, NULL);
	printf("\x1b[2;2HI Just Hit My Head couldn't start:\n\n%s\n\n  Press START to exit.", msg);
	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
	}
}

// Picks where a touched tile leads. "any" means any dream except this one.
static const char* pick_link(const Dream* d, const TileDef* t)
{
	const char* name = t->links[rand() % t->num_links];
	if (strcmp(name, "any")) return name;
	int choices[MAX_DREAMS], n = 0;
	for (int i = 0; i < s_numAll; i++) if (strcmp(s_all[i], d->file)) choices[n++] = i;
	return n ? s_all[choices[rand() % n]] : NULL;
}

// Loads and enters tonight's first dream. Only call between C3D_FrameBegin and C3D_FrameEnd (or before the loop).
static bool start_night(char* err, size_t errlen)
{
	day_begin();
	const char* name = day_start_dream();
	if (!dream_load(&s_dreams[s_cur], name, err, errlen)) return false;
	if (!render_build(&s_dreams[s_cur])) { snprintf(err, errlen, "Out of memory building %s", name); return false; }
	player_spawn(&s_player, &s_dreams[s_cur]);
	heart_reset();
	return true;
}

int main(int argc, char* argv[])
{
	romfsInit();
	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	hud_init();
	srand((unsigned)osGetTime());
	s_numAll = dream_list(s_all, MAX_DREAMS);

	char err[160] = "";
	bool ok = render_init(err, sizeof(err));
	if (ok) {
		day_init();
		heart_init();
		ok = start_night(err, sizeof(err));
	}

	if (ok) {
		Phase phase = PHASE_FADE_IN;
		float fade = 1.0f, fade_time = SLEEP_IN_TIME, cooldown = LINK_COOLDOWN;
		u32 fade_rgb = 0x000000;
		float day_time = 0.0f, wake_time = 0.0f;
		bool fell = false;
		HudMode hud_mode = HUD_CHART;

		u64 last = osGetTime();
		while (aptMainLoop()) {
			hidScanInput();
			u32 down = hidKeysDown();
			if (down & KEY_START) break;
			if (down & KEY_SELECT) hud_mode = hud_mode == HUD_CHART ? HUD_MAP : HUD_CHART;

			u64 now = osGetTime();
			float dt = (now - last) / 1000.0f;
			last = now;
			if (dt > 0.1f) dt = 0.1f;   // after a pause (HOME Menu, sleep), don't jump

			// Begin the frame first: it waits for the GPU to finish the last one, so swapping dreams below can
			// safely free the old mesh.
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

			Dream* d = &s_dreams[s_cur];
			if (phase == PHASE_WALK || phase == PHASE_FADE_IN) {
				circlePosition pad;
				hidCircleRead(&pad);
				int touched = player_update(&s_player, d, hidKeysHeld(), pad, dt);
				day_track(d, dt);
				day_time += dt;

				if (d->fall_edges && s_player.y < d->min_h - FALL_DEPTH) {
					phase = PHASE_DAY_END; fell = true; fade_rgb = 0xFFFFFF; fade_time = FALL_OUT_TIME;
				} else if (day_time >= day_length()) {
					phase = PHASE_DAY_END; fell = false; fade_rgb = 0x000000; fade_time = DAY_OUT_TIME;
				} else if (cooldown > 0.0f) {
					cooldown -= dt;
				} else if (touched >= 0 && phase == PHASE_WALK) {
					const char* target = pick_link(d, &d->tiles[touched]);
					Dream* next = &s_dreams[1 - s_cur];
					char lerr[96];
					if (target && dream_load(next, target, lerr, sizeof(lerr))) {
						phase = PHASE_LINK_OUT;
						heart_jolt();
						fade_rgb = next->sky;
						fade_time = FADE_OUT_TIME;
					} else {
						dream_warn(d, "link: %s", target ? lerr : "no other dreams for \"any\"");
						cooldown = LINK_COOLDOWN;
					}
				}
			} else if (phase == PHASE_DAY_END) {
				// No control, but a fall keeps falling.
				circlePosition still = { 0, 0 };
				player_update(&s_player, d, 0, still, dt);
			}

			if (phase == PHASE_LINK_OUT) {
				fade += dt / fade_time;
				if (fade >= 1.0f) {
					fade = 1.0f;
					s_cur = 1 - s_cur;
					d = &s_dreams[s_cur];
					if (!render_build(d)) {
						snprintf(err, sizeof(err), "Out of memory building %s", d->file);
						ok = false;
						C3D_FrameEnd(0);
						break;
					}
					player_spawn(&s_player, d);
					phase = PHASE_FADE_IN;
					fade_time = FADE_IN_TIME;
					cooldown = LINK_COOLDOWN;
				}
			} else if (phase == PHASE_FADE_IN) {
				fade -= dt / fade_time;
				if (fade <= 0.0f) { fade = 0.0f; phase = PHASE_WALK; }
			} else if (phase == PHASE_DAY_END) {
				fade += dt / fade_time;
				if (fade >= 1.0f) {
					fade = 1.0f;
					day_finish(fell);
					phase = PHASE_WAKE;
					wake_time = 0.0f;
				}
			} else if (phase == PHASE_WAKE) {
				wake_time += dt;
				if ((down & KEY_A) && wake_time > 1.0f) {
					if (!start_night(err, sizeof(err))) { ok = false; C3D_FrameEnd(0); break; }
					d = &s_dreams[s_cur];
					phase = PHASE_FADE_IN;
					fade = 1.0f; fade_rgb = 0x000000; fade_time = SLEEP_IN_TIME;
					cooldown = LINK_COOLDOWN;
					day_time = 0.0f;
				}
			}

			if (phase != PHASE_WAKE) heart_update(d, &s_player, dt);

			if (phase == PHASE_WAKE) {
				hud_draw_wake(render_top_target(0), render_top_target(1), bottom, wake_time);
			} else {
				render_world(d, &s_player, fade, fade_rgb);
				hud_draw(bottom, d, &s_player, hud_mode);
			}
			C3D_FrameEnd(0);
		}
	}

	day_shutdown();   // let a chart save finish
	render_exit();
	hud_exit();
	C2D_Fini();
	C3D_Fini();
	if (!ok) fatal(err);
	gfxExit();
	romfsExit();
	return 0;
}
