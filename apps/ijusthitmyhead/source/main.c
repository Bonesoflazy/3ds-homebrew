// I Just Hit My Head - wander strange places in first person.
// See game.h for the source map.
//
// Each night: fade in from black into a dream picked by your recent moods, wander and link between dreams until the
// day runs out (your eyelids close over the dream; ui.c) or you fall out of a dream or touch something that leads to
// "wake" (fade to white), then wake up to the chart. A sleeps again.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"

#define FADE_OUT_TIME 0.9f    // seconds to fade into the next dream's sky colour
#define FADE_IN_TIME  1.1f
#define SLEEP_IN_TIME 2.0f    // fading in from black at the start of a night
#define DAY_OUT_TIME  3.0f    // the dream dissolving to black when the day runs out (ui.txt lids = off)
#define LIDS_OUT_TIME 0.6f    // with lids on: a moment of dark behind the shut eyelids before waking
#define FALL_OUT_TIME 1.0f    // jolting awake (to white) after falling
#define FALL_DEPTH    1.5f    // how far below the dream's lowest floor you fall before waking
#define LINK_COOLDOWN 1.0f    // after arriving, touching things does nothing for this long
#define LOAD_IN_TIME  0.25f   // the loading picture fading in...
#define LOAD_OUT_TIME 0.4f    // ...and out, as the next dream fades in

// A link: LINK_OUT (fade to the next sky) -> LOADING (the loading picture; the dream is built) -> FADE_IN.
typedef enum { PHASE_WALK, PHASE_LINK_OUT, PHASE_LOADING, PHASE_FADE_IN, PHASE_DAY_END, PHASE_WAKE } Phase;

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

// Picks where a touched tile leads. "any" means any dream except this one; "wake" (returned as it is) ends the night.
static const char* pick_link(const Dream* d, const TileDef* t)
{
	const char* name = t->links[rand() % t->num_links];
	if (strcmp(name, "any")) return name;
	int choices[MAX_DREAMS], n = 0;
	for (int i = 0; i < s_numAll; i++) if (strcmp(s_all[i], d->file)) choices[n++] = i;
	return n ? s_all[choices[rand() % n]] : NULL;
}

// Loads and enters tonight's first dream. Only call between C3D_FrameBegin and C3D_FrameEnd (or before the loop).
// Opening the game always starts in first_dream (the user's wish: quitting sends you back to the pavilion); nights
// after waking up do too with game.txt's night_start = first_dream (the user's wish, 2026-12-07), else they start
// in a dream picked by mood.
static bool start_night(char* err, size_t errlen, bool opening)
{
	day_begin();
	heart_reset();
	ui_new_night();
	const char* name = day_start_dream(opening);
	if (!dream_load(&s_dreams[s_cur], name, err, errlen)) return false;
	audio_dream(&s_dreams[s_cur]);
	if (opening && !audio_on()) dream_warn(&s_dreams[s_cur], "No sound: sd:/3ds/dspfirm.cdc is missing (run DSP1)");
	if (!render_build(&s_dreams[s_cur])) { snprintf(err, errlen, "Out of memory building %s", name); return false; }
	player_spawn(&s_player, &s_dreams[s_cur], true);
	chat_dream(&s_dreams[s_cur]);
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
	in_init(&s_player);

	char err[160] = "";
	bool ok = render_init(err, sizeof(err));
	if (ok) {
		chat_init();
		loading_init();
		day_init();
		heart_init();
		audio_init();
		ok = start_night(err, sizeof(err), true);
	}

	if (ok) {
		Phase phase = PHASE_FADE_IN;
		float fade = 1.0f, fade_time = SLEEP_IN_TIME, cooldown = LINK_COOLDOWN;
		u32 fade_rgb = 0x000000;
		float day_time = 0.0f, wake_time = 0.0f;
		bool fell = false, photo = false, snapped = false;   // snapped: tonight's wake photo is taken
		float load_t = 0.0f, load_alpha = 0.0f;   // the loading picture: seconds shown, how visible
		int   load_frames = 0;
		bool  load_fading = false;                // it fades out during the fade in after a link
		HudMode hud_mode = HUD_CHART;

		u64 last = osGetTime();
		while (aptMainLoop()) {
			in_scan();
			u32 down = in_down();
			if (down & KEY_START) break;
			if (down & KEY_SELECT) hud_mode = hud_mode == HUD_CHART ? HUD_MAP : HUD_CHART;

			u64 now = osGetTime();
			float dt = (now - last) / 1000.0f;
			last = now;
			if (dt > 0.1f) dt = 0.1f;   // after a pause (HOME Menu, sleep), don't jump

			// Begin the frame first: it waits for the GPU to finish the last one, so swapping dreams below can
			// safely free the old mesh.
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
			in_frame_start();

			Dream* d = &s_dreams[s_cur];
			float tx, tz, tyaw;
			if (in_take_tp(&tx, &tz, &tyaw)) {   // a test script moving you
				const TileDef* t = dream_tile(d, (int)tx, (int)tz);
				s_player.x = tx; s_player.z = tz; s_player.yaw = tyaw;
				s_player.y = s_player.cam_y = t ? t->height : 0.0f;
				s_player.vy = 0.0f;
			}
			if (phase == PHASE_WALK || phase == PHASE_FADE_IN) {
				// A chat box holds you still and stops the night's clock while you read.
				bool chatting = chat_update(d, &s_player, down, phase == PHASE_WALK, dt);
				circlePosition pad = { 0, 0 };
				if (!chatting) in_circle(&pad);
				int touched = player_update(&s_player, d, chatting ? 0 : in_held(), pad, dt);
				if (chatting) touched = -1;
				else {
					day_track(d, dt);
					day_time += dt;
				}
				// The wake photo: the last steady view, just before the world starts to shake.
				if (ui.lids && !snapped && day_length() - day_time <= fmaxf(ui.shake_secs, 0.5f)) { photo = true; snapped = true; }

				if (d->fall_edges && s_player.y < d->min_h - FALL_DEPTH) {
					phase = PHASE_DAY_END; fell = true; fade_rgb = 0xFFFFFF; fade_time = FALL_OUT_TIME; photo = true;
					audio_dream(NULL);
				} else if (day_time >= day_length()) {
					phase = PHASE_DAY_END; fell = false; fade_rgb = 0x000000;
					fade_time = ui.lids ? LIDS_OUT_TIME : DAY_OUT_TIME;   // with lids, they have just shut
					photo = !snapped;
					audio_dream(NULL);
				} else if (cooldown > 0.0f) {
					cooldown -= dt;
				} else if (touched >= 0 && phase == PHASE_WALK) {
					const char* target = pick_link(d, &d->tiles[touched]);
					Dream* next = &s_dreams[1 - s_cur];
					char lerr[96];
					if (target && !strcmp(target, "wake")) {
						// Touching it jolts you awake, like a fall (the user's request, 2026-12-06: landing on
						// the pier's water should end the night).
						phase = PHASE_DAY_END; fell = true; fade_rgb = 0xFFFFFF; fade_time = FALL_OUT_TIME; photo = true;
						heart_jolt();
						audio_dream(NULL);
					} else if (target && dream_load(next, target, lerr, sizeof(lerr))) {
						phase = PHASE_LINK_OUT;
						heart_jolt();
						audio_dream(next);   // a different song fades out with the picture
						fade_rgb = loading_back(next->sky);   // the next sky, or ui.txt's loading_back
						fade_time = FADE_OUT_TIME;
					} else {
						dream_warn(d, "link: %s", target ? lerr : "no other dreams for \"any\"");
						cooldown = LINK_COOLDOWN;
					}
				}
			} else {
				chat_update(d, &s_player, 0, false, dt);   // closes the box
				if (phase == PHASE_DAY_END) {
					// No control, but a fall keeps falling.
					circlePosition still = { 0, 0 };
					player_update(&s_player, d, 0, still, dt);
				}
			}

			if (phase == PHASE_LINK_OUT) {
				fade += dt / fade_time;
				if (fade >= 1.0f) {
					fade = 1.0f;
					phase = PHASE_LOADING;
					load_t = 0.0f;
					load_frames = 0;
					load_fading = false;
				}
			} else if (phase == PHASE_LOADING) {
				// The loading picture is on screen from this phase's first frame; the next dream is built on the
				// second, behind it. It stays up for at least loading_hold seconds (ui.txt), counting the build.
				if (load_frames++ == 1) {
					s_cur = 1 - s_cur;
					d = &s_dreams[s_cur];
					if (!render_build(d)) {
						snprintf(err, sizeof(err), "Out of memory building %s", d->file);
						ok = false;
						C3D_FrameEnd(0);
						break;
					}
					player_spawn(&s_player, d, false);
					chat_dream(d);
				}
				load_t += dt;
				load_alpha = fminf(1.0f, load_t / LOAD_IN_TIME);
				if (load_frames > 1 && load_t >= loading_hold()) {
					phase = PHASE_FADE_IN;
					fade_time = FADE_IN_TIME;
					cooldown = LINK_COOLDOWN;
					load_fading = true;
				}
			} else if (phase == PHASE_FADE_IN) {
				fade -= dt / fade_time;
				if (fade <= 0.0f) { fade = 0.0f; phase = PHASE_WALK; }
			}
			if (load_fading) {
				load_t += dt;
				load_alpha -= dt / LOAD_OUT_TIME;
				if (load_alpha <= 0.0f || phase != PHASE_FADE_IN) { load_alpha = 0.0f; load_fading = false; }
			}
			if (phase == PHASE_DAY_END) {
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
					if (!start_night(err, sizeof(err), false)) { ok = false; C3D_FrameEnd(0); break; }
					d = &s_dreams[s_cur];
					phase = PHASE_FADE_IN;
					fade = 1.0f; fade_rgb = 0x000000; fade_time = SLEEP_IN_TIME;
					cooldown = LINK_COOLDOWN;
					day_time = 0.0f;
					snapped = false;
				}
			}

			if (phase != PHASE_WAKE) {
				heart_update(d, &s_player, dt);
				ui_sleep_update(day_time, day_length());   // the drooping corner eye, the lids, the drain, the shake
			}
			bool walking = phase == PHASE_WALK || phase == PHASE_FADE_IN;
			audio_update(walking ? d : NULL, walking ? &s_player : NULL, dt);   // footsteps only while you can walk

			if (phase == PHASE_WAKE) {
				hud_draw_wake(render_top_target(0), render_top_target(1), bottom, wake_time);
			} else {
				if (photo) { render_photo(d, &s_player); photo = false; }   // the wake screen's picture of this moment
				render_world(d, &s_player, fade, fade_rgb);
				chat_draw(d);
				if (load_alpha > 0.0f) loading_draw(load_alpha, load_t);
				hud_draw_lids();
				hud_draw(bottom, d, &s_player, hud_mode);
			}
			C3D_FrameEnd(0);
		}
	}

	audio_exit();
	day_shutdown();   // let a chart save finish
	loading_exit();
	chat_exit();
	bool autotest = in_autotest();
	in_exit();
	render_exit();
	hud_exit();
	C2D_Fini();
	C3D_Fini();
	if (!ok) fatal(err);
	gfxExit();
	romfsExit();
	// A test script never gets here (it carries on with nothing pressed), but just in case: an app that exits makes
	// Azahar bring its window to the front, over whatever the user is doing.
	if (autotest) for (;;) svcSleepThread(1000000000LL);
	return 0;
}
