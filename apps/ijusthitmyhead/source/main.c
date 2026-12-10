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
typedef enum { PHASE_WALK, PHASE_LINK_OUT, PHASE_LOADING, PHASE_FADE_IN, PHASE_DAY_END, PHASE_WAKE, PHASE_MENU } Phase;

// Clips (the user's request, 2026-12-09): now and then one plays instead of the loading picture between dreams, or
// instead of the photo on the wake screen. game.txt: link_video_chance / wake_video_chance (0..1) and which clips
// (link_videos / wake_videos: a comma list, "any" or none).
static float  s_linkChance = 0.12f, s_wakeChance = 0.25f;
static char   s_linkVids[128] = "any", s_wakeVids[128] = "any";
static Video  s_clip;               // the one playing between dreams or on the wake screen
static void clip_setting(const char* key, char* val)
{
	float f;
	if (!strcmp(key, "link_videos")) snprintf(s_linkVids, sizeof(s_linkVids), "%s", val);
	else if (!strcmp(key, "wake_videos")) snprintf(s_wakeVids, sizeof(s_wakeVids), "%s", val);
	else if (!strcmp(key, "link_video_chance") && text_float(val, &f)) s_linkChance = f;
	else if (!strcmp(key, "wake_video_chance") && text_float(val, &f)) s_wakeChance = f;
}
// Starts a clip from a list with a chance (0..1); false if none plays. Remembered by the save (its flashbacks).
static bool clip_start(const char* list, float chance, bool loop)
{
	video_close(&s_clip);
	if (rand() / (float)RAND_MAX >= chance) return false;
	const char* name = video_pick(list);
	if (!name || !video_open(&s_clip, name, loop)) return false;
	audio_clip(name);
	save_saw(name);
	return true;
}
static void clip_stop(void)
{
	if (s_clip.file) audio_clip(NULL);
	video_close(&s_clip);
	hud_wake_clip(NULL);
}

static Dream  s_dreams[2];   // the current dream and the one being linked to (big, so not on the stack)

CpuSplit cpu_split;
// Adds one frame's time (CPU ticks) to a running average in ms (about the last 20 frames).
void cpu_time(float* avg, u64 ticks)
{
	*avg += (ticks / CPU_TICKS_PER_MSEC - *avg) * 0.05f;
}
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

// Picks where a touched tile (or thing: THING_TOUCHED + its kind) leads. "any" means any dream except this one; "wake"
// (returned as it is) ends the night.
static const char* pick_link(const Dream* d, int touched)
{
	const char* name;
	if (touched >= THING_TOUCHED) {
		const ThingDef* k = &d->thing_defs[touched - THING_TOUCHED];
		name = k->links[rand() % k->num_links];
	} else {
		const TileDef* t = &d->tiles[touched];
		name = t->links[rand() % t->num_links];
	}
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
		save_init();
		menu_init();
		text_settings("romfs:/game.txt", clip_setting);
		if (!in_wants_menu()) {   // a test script without "menu": straight into a night in save 1
			save_use_slot(1);
			ok = start_night(err, sizeof(err), true);
		}
	}

	if (ok) {
		Phase phase = in_wants_menu() ? PHASE_MENU : PHASE_FADE_IN;
		Phase resume = PHASE_WALK;          // where START left the night, for the menu's "Back to the dream"
		if (phase == PHASE_MENU) menu_open(false);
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
			if ((down & KEY_SELECT) && phase != PHASE_MENU) hud_mode = hud_mode == HUD_CHART ? HUD_MAP : HUD_CHART;

			u64 now = osGetTime();
			float dt = (now - last) / 1000.0f;
			last = now;
			if (dt > 0.1f) dt = 0.1f;   // after a pause (HOME Menu, sleep), don't jump

			render_commit_look();   // the Settings page's look: outside a frame (it may make new eye pictures)
			// Begin the frame first: it waits for the GPU to finish the last one, so swapping dreams below can
			// safely free the old mesh.
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
			in_frame_start();

			// START opens the main menu (it quit the game before the menu). From a night you can go back to it.
			if ((down & KEY_START) && phase != PHASE_MENU && phase != PHASE_LINK_OUT && phase != PHASE_LOADING) {
				bool can_resume = phase == PHASE_WALK || phase == PHASE_FADE_IN;
				resume = phase;
				chat_close();
				clip_stop();
				audio_dream(NULL);
				phase = PHASE_MENU;
				menu_open(can_resume);
				down = 0;
			}
			if (phase == PHASE_MENU) {
				int r = menu_update(down, in_held(), dt);
				if (r == MENU_QUIT) { C3D_FrameEnd(0); break; }
				if (r == MENU_RESUME) {
					menu_close();
					phase = resume;
					audio_dream(&s_dreams[s_cur]);
				} else if (r == MENU_PLAY) {   // menu.c has picked the save (save_use_slot)
					menu_close();
					if (!start_night(err, sizeof(err), true)) { ok = false; C3D_FrameEnd(0); break; }
					phase = PHASE_FADE_IN;
					fade = 1.0f; fade_rgb = 0x000000; fade_time = SLEEP_IN_TIME;
					cooldown = LINK_COOLDOWN;
					day_time = 0.0f;
					snapped = false;
					load_alpha = 0.0f; load_fading = false;
				} else {
					menu_draw(render_top_target(0), render_top_target(1), bottom);
					C3D_FrameEnd(0);
					continue;
				}
			}
			u64 tick0 = svcGetSystemTick();   // ui.txt `readout = timings`: where the CPU time goes

			Dream* d = &s_dreams[s_cur];
			float tx, tz, tyaw;
			if (in_take_tp(&tx, &tz, &tyaw)) {   // a test script moving you
				const TileDef* t = dream_tile(d, (int)tx, (int)tz);
				s_player.x = tx; s_player.z = tz; s_player.yaw = tyaw;
				s_player.y = s_player.cam_y = t ? dream_floor(d, (int)tx, (int)tz) : 0.0f;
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
					const char* target = pick_link(d, touched);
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

			if (phase != PHASE_LOADING) things_update(d, &s_player, dt);   // after the player, who they avoid

			if (phase == PHASE_LINK_OUT) {
				fade += dt / fade_time;
				if (fade >= 1.0f) {
					fade = 1.0f;
					phase = PHASE_LOADING;
					load_t = 0.0f;
					load_frames = 0;
					load_fading = false;
					clip_start(s_linkVids, s_linkChance, false);   // now and then a clip instead of the picture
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
				bool done = load_t >= loading_hold();
				if (s_clip.file) {   // a clip plays to its end (A skips it after half a second)
					video_update(&s_clip, dt);
					done = done && (s_clip.ended || ((down & KEY_A) && load_t > 0.5f));
					if (done && !s_clip.ended) audio_clip(NULL);
				}
				if (load_frames > 1 && done) {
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
				if (load_alpha <= 0.0f || phase != PHASE_FADE_IN) { load_alpha = 0.0f; load_fading = false; video_close(&s_clip); }
			}
			if (phase == PHASE_DAY_END) {
				fade += dt / fade_time;
				if (fade >= 1.0f) {
					fade = 1.0f;
					// Tonight's photo goes into the save (its flashbacks), from the picture render_photo took.
					static u16 px[PIC_W * PIC_H];
					if (render_photo_pixels(px)) save_photo(day_number(), day_live_point(), px);
					day_finish(fell);
					phase = PHASE_WAKE;
					wake_time = 0.0f;
					if (clip_start(s_wakeVids, s_wakeChance, true)) hud_wake_clip(&s_clip.img);
				}
			} else if (phase == PHASE_WAKE) {
				wake_time += dt;
				if (s_clip.file) {
					video_update(&s_clip, dt);
					if (s_clip.wrapped) { s_clip.wrapped = false; audio_clip(s_clip.name); }   // its sound again, with it
				}
				if ((down & KEY_A) && wake_time > 1.0f) {
					clip_stop();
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

			u64 tick1 = svcGetSystemTick(), tick2 = tick1;
			if (phase == PHASE_WAKE) {
				hud_draw_wake(render_top_target(0), render_top_target(1), bottom, wake_time);
			} else {
				if (photo) { render_photo(d, &s_player); photo = false; }   // the wake screen's picture of this moment
				render_world(d, &s_player, fade, fade_rgb);
				chat_draw(d);
				if (load_alpha > 0.0f) {
					if (s_clip.file) video_draw_top(&s_clip, load_alpha);
					else loading_draw(load_alpha, load_t);
				}
				hud_draw_lids();
				tick2 = svcGetSystemTick();
				hud_draw(bottom, d, &s_player, hud_mode);
			}
			u64 tick3 = svcGetSystemTick();
			cpu_time(&cpu_split.game, tick1 - tick0);
			cpu_time(&cpu_split.world, tick2 - tick1);
			cpu_time(&cpu_split.hud, tick3 - tick2);
			C3D_FrameEnd(0);
		}
	}

	video_close(&s_clip);
	menu_exit();
	audio_exit();
	day_shutdown();   // let a chart save finish
	save_exit();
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
